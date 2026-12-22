/* glslparse.c - the parser of the GLSL 1.10 compiler of the software
 * OpenGL (see glsl.h).
 *
 * The parser reads the tokens of the preprocessor and makes the syntax
 * tree. It also finds the symbols and the types of the expressions,
 * gives the errors of the language, and computes the values of the
 * constant expressions.
 *
 * The built-in variables, structures, constants and functions come
 * from a prelude: a text in GLSL that the parser reads before each
 * shader, with the names that start with "gl_" permitted.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glsl.h"

/* ---- Types ---- */

/* Gives a type of base with rows and cols. */
static glsl_type mk_type(int base, int rows, int cols) {
  glsl_type t;
  memset(&t, 0, sizeof t);
  t.base = (unsigned char)base;
  t.rows = (unsigned char)rows;
  t.cols = (unsigned char)cols;
  return t;
}

/* Gives the registers of one element of type t (not of the array). */
int glsl_elem_regs(const glsl_type *t) {
  switch (t->base) {
    case B_STRUCT: return t->st->regs;
    case B_SAMPLER: return 1;
    case B_VOID: case B_ERROR: return 0;
    default: return t->cols;
  }
}

/* Gives the registers of a value of type t. */
int glsl_regs(const glsl_type *t) { return glsl_elem_regs(t) * (t->array ? t->array : 1); }

/* Gives the components of a scalar, vector or matrix type, else 0. */
int glsl_components(const glsl_type *t) {
  if (t->array || t->base == B_STRUCT || t->base == B_SAMPLER || t->base == B_VOID || t->base == B_ERROR)
    return 0;
  return t->rows * t->cols;
}

/* Tells if the types a and b are the same. */
int glsl_same_type(const glsl_type *a, const glsl_type *b) {
  if (a->base != b->base || a->rows != b->rows || a->cols != b->cols || a->array != b->array) return 0;
  if (a->base == B_SAMPLER) return a->sampler == b->sampler && a->shadow == b->shadow && a->sint == b->sint;
  if (a->base == B_STRUCT) return a->st == b->st;
  return 1;
}

/* Writes the name of type t into buf. */
void glsl_type_name(const glsl_type *t, char *buf, size_t n) {
  static const char *const samplers[] = {"sampler1D",     "sampler2D",      "sampler3D",     "samplerCube",
                                         "sampler2DRect", "sampler1DArray", "sampler2DArray"};
  char base[64];
  const char *pre = t->sint == B_INT ? "i" : t->sint == B_UINT ? "u" : "";
  switch (t->base) {
    case B_VOID: strcpy(base, "void"); break;
    case B_ERROR: strcpy(base, "<error>"); break;
    case B_STRUCT: snprintf(base, sizeof base, "%s", t->st->name); break;
    case B_SAMPLER:
      snprintf(base, sizeof base, "%s%s%s", pre, samplers[t->sampler < SGL_TT_COUNT ? t->sampler : 0],
               t->shadow ? "Shadow" : "");
      break;
    default:
      if (t->cols > 1 && t->cols == t->rows)
        snprintf(base, sizeof base, "mat%d", t->cols);
      else if (t->cols > 1) /* GLSL 1.20: matCxR, C columns of R rows */
        snprintf(base, sizeof base, "mat%dx%d", t->cols, t->rows);
      else if (t->rows > 1)
        snprintf(base, sizeof base, "%svec%d",
                 t->base == B_BOOL ? "b" : t->base == B_INT ? "i" : t->base == B_UINT ? "u" : "", t->rows);
      else
        strcpy(base, t->base == B_BOOL ? "bool" : t->base == B_INT ? "int" : t->base == B_UINT ? "uint" : "float");
      break;
  }
  if (t->array)
    snprintf(buf, n, "%s[%d]", base, t->array);
  else
    snprintf(buf, n, "%s", base);
}

/* Tells if t is a scalar of base. */
static int is_scalar(const glsl_type *t, int base) {
  return t->base == base && t->rows == 1 && t->cols == 1 && !t->array;
}

/* Tells if t is a scalar, a vector or a matrix of int, uint or float. */
static int is_numeric(const glsl_type *t) {
  return (t->base == B_INT || t->base == B_UINT || t->base == B_FLOAT) && !t->array;
}

/* Tells if t is a scalar or a vector of int or uint (GLSL 1.30). */
static int is_integer(const glsl_type *t) {
  return (t->base == B_INT || t->base == B_UINT) && !t->array && t->cols == 1;
}

/* ---- The parser ---- */

/* The state of the parser. */
typedef struct parser {
  glsl_arena *a;
  sgl_strbuf *log;
  glsl_unit *u;
  glsl_token *t;
  int n, pos;
  int errors;
  int prelude;                /* reading the prelude: "gl_" names are permitted */
  int es;                     /* GLSL ES 1.00: the precision qualifiers are words */
  glsl_symbol *scope;         /* the symbols, the innermost first */
  int depth;                  /* the depth of the scopes: 0 is the outer level */
  glsl_symbol *func;          /* the function being defined */
  int loops;                  /* the loops around the statement */
  glsl_node *inits_tail;
  int interp;                 /* the INTERP_ of the declaration that is parsed */
  int switches;               /* the switch statements around the statement */
} parser;

/* Writes an error at line. */
static void error(parser *p, int line, const char *fmt, ...) {
  char buf[400];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (p->errors < 50) glsl_log(p->log, "ERROR", line, "%s", buf);
  p->errors++;
}

/* Gives the current token. */
static glsl_token *peek(parser *p) { return &p->t[p->pos]; }

/* Gives the token n places on. */
static glsl_token *peek_at(parser *p, int n) {
  int i = p->pos + n;
  return &p->t[i < p->n ? i : p->n - 1];
}

/* Gives the current token and goes to the next. */
static glsl_token *next(parser *p) {
  glsl_token *t = &p->t[p->pos];
  if (t->kind != TK_EOF) p->pos++;
  return t;
}

/* Goes past a token of kind when it is the current token. */
static int accept(parser *p, int kind) {
  if (peek(p)->kind == kind) {
    next(p);
    return 1;
  }
  return 0;
}

/* Gives a readable form of token t. */
static const char *tok_text(const glsl_token *t) {
  static const char *const names[] = {
      "end of shader", NULL, NULL, NULL, NULL, "(", ")", "[", "]", "{", "}", ".", ",", ":", ";", "?", "+", "-",
      "*", "/", "%", "++", "--", "!", "~", "<", ">", "<=", ">=", "==", "!=", "&&", "||", "^^", "&", "|", "^",
      "<<", ">>", "=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "^=", "|=", "#", "end of line", NULL};
  if (t->text) return t->text;
  if (t->kind >= 0 && t->kind < (int)(sizeof names / sizeof names[0]) && names[t->kind]) return names[t->kind];
  return "?";
}

/* Goes past a token of kind, or writes an error. */
static int expect(parser *p, int kind, const char *what) {
  if (accept(p, kind)) return 1;
  error(p, peek(p)->line, "'%s' expected, not '%s'", what, tok_text(peek(p)));
  return 0;
}

/* Tells if the current token is the identifier name. */
static int is_word(parser *p, const char *name) {
  return peek(p)->kind == TK_IDENT && strcmp(peek(p)->text, name) == 0;
}

/* Makes a node of kind at line. */
static glsl_node *mk_node(parser *p, int kind, int line) {
  glsl_node *n = (glsl_node *)glsl_alloc(p->a, sizeof *n);
  if (!n) {
    static glsl_node dummy;
    memset(&dummy, 0, sizeof dummy);
    dummy.type.base = B_ERROR;
    return &dummy;
  }
  n->kind = kind;
  n->line = line;
  return n;
}

/* The type of an expression with an error. */
static glsl_type err_type(void) { return mk_type(B_ERROR, 1, 1); }

/* ---- Symbols ---- */

/* Gives the symbol named name in the scopes, or NULL. */
static glsl_symbol *lookup(parser *p, const char *name) {
  glsl_symbol *s;
  for (s = p->scope; s; s = s->next)
    if (strcmp(s->name, name) == 0) return s;
  return NULL;
}

/* Adds a symbol to the innermost scope. */
static glsl_symbol *add_symbol(parser *p, const char *name, int kind) {
  glsl_symbol *s = (glsl_symbol *)glsl_alloc(p->a, sizeof *s);
  if (!s) return NULL;
  s->name = name;
  s->kind = kind;
  s->global = p->depth == 0;
  s->depth = p->depth;
  s->stage = p->u->stage;
  s->next = p->scope;
  p->scope = s;
  return s;
}

/* The words that GLSL 1.10 keeps for later use. */
static const char *const reserved[] = {
    "asm", "class", "union", "enum", "typedef", "template", "this", "packed", "goto", "switch", "default",
    "inline", "noinline", "volatile", "public", "static", "extern", "external", "interface", "long",
    "short", "double", "half", "fixed", "unsigned", "input", "output", "hvec2", "hvec3", "hvec4",
    "dvec2", "dvec3", "dvec4", "fvec2", "fvec3", "fvec4", "sampler2DRect", "sampler3DRect",
    "sampler2DRectShadow", "sizeof", "cast", "namespace", "using", "lowp", "mediump", "highp",
    "precision", "case", "flat", "smooth", NULL};

/* The words of the language. */
static const char *const keywords[] = {
    "attribute", "const", "uniform", "varying", "break", "continue", "do", "for", "while", "if", "else",
    "in", "out", "inout", "float", "int", "void", "bool", "true", "false", "discard", "return", "mat2",
    "mat3", "mat4", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4", "bvec2", "bvec3", "bvec4",
    "sampler1D", "sampler2D", "sampler3D", "samplerCube", "sampler1DShadow", "sampler2DShadow", "struct",
    "sampler1DArray", "sampler2DArray",
    "mat2x2", "mat2x3", "mat2x4", "mat3x2", "mat3x3", "mat3x4", "mat4x2", "mat4x3", "mat4x4", "invariant",
    "centroid", NULL};

/* The words that GLSL 1.30 adds (the sampler types are found by
 * basic_type). */
static const char *const keywords130[] = {"uint", "uvec2", "uvec3", "uvec4", "switch", "case", "default", "flat",
                                          "smooth", "noperspective", "lowp", "mediump", "highp", "precision",
                                          NULL};

/* Tells if name is a word of list. */
static int in_list(const char *const *list, const char *name) {
  int i;
  for (i = 0; list[i]; i++)
    if (strcmp(list[i], name) == 0) return 1;
  return 0;
}

static glsl_type basic_type(const char *w, int version);

/* Checks that name can be the name of a new symbol at line. */
static int check_name(parser *p, const char *name, int line) {
  if (in_list(keywords, name) || in_list(reserved, name) ||
      (p->u->version >= 130 && (in_list(keywords130, name) || basic_type(name, 130).rows))) {
    error(p, line, "'%s' is a reserved word", name);
    return 0;
  }
  if (!p->prelude && strncmp(name, "gl_", 3) == 0) {
    error(p, line, "names that start with 'gl_' are reserved");
    return 0;
  }
  if (strstr(name, "__")) {
    /* Reserved for the implementation; permitted with a warning in
     * some implementations, an error here. */
    error(p, line, "names with '__' are reserved");
    return 0;
  }
  return 1;
}

/* ---- Constant values ---- */

/* Makes a constant node of type t with the values v. */
static glsl_node *mk_const(parser *p, int line, glsl_type t, const GLfloat *v) {
  glsl_node *n = mk_node(p, N_CONST, line);
  int k = glsl_components(&t);
  n->type = t;
  n->is_const = 1;
  n->value = (GLfloat *)glsl_alloc(p->a, (size_t)(k ? k : 1) * sizeof(GLfloat));
  if (n->value && v) memcpy(n->value, v, (size_t)k * sizeof(GLfloat));
  return n;
}

/* A component of an int or a uint constant holds the 32 bits of the
 * value, as the registers of the interpreter do (see IOP_ in progir.h).
 * A float or a bool holds the float value. The bits move with memcpy
 * only, because a float load can change the bits of a signaling NaN. */

/* Tells if base is int or uint. */
static int is_int_base(int base) { return base == B_INT || base == B_UINT; }

/* Writes the bits u into the component *out. */
static void put_bits(uint32_t u, GLfloat *out) { memcpy(out, &u, sizeof u); }

/* Gives the bits of component i of a constant node (a scalar gives its
 * value for each i). */
static uint32_t cbits(const glsl_node *n, int i) {
  int k = glsl_components(&n->type);
  uint32_t u;
  memcpy(&u, &n->value[k == 1 ? 0 : (i < k ? i : k - 1)], sizeof u);
  return u;
}

/* Gives component i of a constant node as a number. */
static double cnum(const glsl_node *n, int i) {
  uint32_t u = cbits(n, i);
  GLfloat f;
  if (n->type.base == B_INT) return (double)(int32_t)u;
  if (n->type.base == B_UINT) return (double)u;
  memcpy(&f, &u, sizeof f);
  return (double)f;
}

/* Writes the number x as a component of base into *out: an int or a
 * uint is cut toward 0 and clamped, and a bool is 1 or 0. */
static void put_num(int base, double x, GLfloat *out) {
  switch (base) {
    case B_INT:
      put_bits((uint32_t)(x != x ? 0 : x <= -2147483648.0 ? INT32_MIN : x >= 2147483647.0 ? INT32_MAX : (int32_t)x),
               out);
      break;
    case B_UINT: put_bits(!(x > 0.0) ? 0u : x >= 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)x, out); break;
    case B_BOOL: *out = x != 0.0 ? 1.0f : 0.0f; break;
    default: *out = (GLfloat)x; break;
  }
}

/* Writes component i of constant node n as a component of base into
 * *out. An int and a uint keep their bits (GLSL 1.30). */
static void convert_comp(int base, const glsl_node *n, int i, GLfloat *out) {
  if (is_int_base(base) && is_int_base(n->type.base))
    put_bits(cbits(n, i), out);
  else
    put_num(base, cnum(n, i), out);
}

/* Gives component i of the constant node n as an int (see glsl.h). */
int glsl_const_int(const glsl_node *n, int i) {
  double x = cnum(n, i);
  return x != x ? 0 : x <= -2147483648.0 ? INT32_MIN : x >= 2147483647.0 ? INT32_MAX : (int)x;
}

/* Gives the IOP_ function of the binary operator op on values of base
 * (see glsl.h). */
int glsl_int_iop(int op, int base) {
  int u = base == B_UINT;
  switch (op) {
    case TK_PLUS: return IOP_ADD;
    case TK_MINUS: return IOP_SUB;
    case TK_STAR: return IOP_MUL;
    case TK_SLASH: return u ? IOP_UDIV : IOP_DIV;
    case TK_PERCENT: return u ? IOP_UREM : IOP_REM;
    case TK_AMP: return IOP_AND;
    case TK_BAR: return IOP_OR;
    case TK_CARET: return IOP_XOR;
    case TK_SHL: return IOP_SHL;
    default: /* TK_SHR */ return u ? IOP_USHR : IOP_SHR;
  }
}

/* Makes node n a constant with the value v (of its type), when the
 * type has components. */
static void set_const(parser *p, glsl_node *n, const GLfloat *v) {
  int k = glsl_components(&n->type);
  if (!k) return;
  n->value = (GLfloat *)glsl_alloc(p->a, (size_t)k * sizeof(GLfloat));
  if (!n->value) return;
  memcpy(n->value, v, (size_t)k * sizeof(GLfloat));
  n->is_const = 1;
}

/* Gives component i of a constant node (a scalar gives its value for
 * each i). */
static GLfloat cval(const glsl_node *n, int i) {
  int k = glsl_components(&n->type);
  return k == 1 ? n->value[0] : n->value[i < k ? i : k - 1];
}

/* ---- Types of the declarations ---- */

static glsl_node *parse_expr(parser *p);
static glsl_node *parse_assign(parser *p);
static glsl_node *parse_cond(parser *p);
static glsl_node *parse_statement(parser *p);
static glsl_node *parse_block(parser *p, int new_scope);
static void append_statement(glsl_node *b, glsl_node **tail, glsl_node *s);

/* Gives the basic type named by word in a shader of version (the types
 * of GLSL 1.30 only from version 130), or a type of base B_VOID with
 * rows 0 when it is not a type name. */
static glsl_type basic_type(const char *w, int version) {
  static const struct {
    const char *name;
    int base, rows, cols, sampler, shadow;
  } types[] = {
      {"void", B_VOID, 1, 1, 0, 0}, {"float", B_FLOAT, 1, 1, 0, 0}, {"int", B_INT, 1, 1, 0, 0},
      {"bool", B_BOOL, 1, 1, 0, 0}, {"vec2", B_FLOAT, 2, 1, 0, 0}, {"vec3", B_FLOAT, 3, 1, 0, 0},
      {"vec4", B_FLOAT, 4, 1, 0, 0}, {"ivec2", B_INT, 2, 1, 0, 0}, {"ivec3", B_INT, 3, 1, 0, 0},
      {"ivec4", B_INT, 4, 1, 0, 0}, {"bvec2", B_BOOL, 2, 1, 0, 0}, {"bvec3", B_BOOL, 3, 1, 0, 0},
      {"bvec4", B_BOOL, 4, 1, 0, 0}, {"mat2", B_FLOAT, 2, 2, 0, 0}, {"mat3", B_FLOAT, 3, 3, 0, 0},
      {"mat4", B_FLOAT, 4, 4, 0, 0}, {"sampler1D", B_SAMPLER, 1, 1, SGL_TT_1D, 0},
      {"sampler2D", B_SAMPLER, 1, 1, SGL_TT_2D, 0}, {"sampler3D", B_SAMPLER, 1, 1, SGL_TT_3D, 0},
      {"samplerCube", B_SAMPLER, 1, 1, SGL_TT_CUBE, 0}, {"sampler1DShadow", B_SAMPLER, 1, 1, SGL_TT_1D, 1},
      {"sampler2DShadow", B_SAMPLER, 1, 1, SGL_TT_2D, 1},
      /* GL_EXT_texture_array and GLSL 1.30. */
      {"sampler1DArray", B_SAMPLER, 1, 1, SGL_TT_1D_ARRAY, 0}, {"sampler2DArray", B_SAMPLER, 1, 1, SGL_TT_2D_ARRAY, 0},
      /* GLSL 1.20: matCxR has C columns of R rows. */
      {"mat2x2", B_FLOAT, 2, 2, 0, 0}, {"mat2x3", B_FLOAT, 3, 2, 0, 0}, {"mat2x4", B_FLOAT, 4, 2, 0, 0},
      {"mat3x2", B_FLOAT, 2, 3, 0, 0}, {"mat3x3", B_FLOAT, 3, 3, 0, 0}, {"mat3x4", B_FLOAT, 4, 3, 0, 0},
      {"mat4x2", B_FLOAT, 2, 4, 0, 0}, {"mat4x3", B_FLOAT, 3, 4, 0, 0}, {"mat4x4", B_FLOAT, 4, 4, 0, 0},
  };
  /* GLSL 1.30: the unsigned types, and the samplers of the integer
   * textures (prefix i or u) and of the shadow arrays and cube maps. */
  static const struct {
    const char *name;
    int sampler, shadow;
  } samplers130[] = {
      {"sampler1D", SGL_TT_1D, 0},           {"sampler2D", SGL_TT_2D, 0},
      {"sampler3D", SGL_TT_3D, 0},           {"samplerCube", SGL_TT_CUBE, 0},
      {"sampler1DArray", SGL_TT_1D_ARRAY, 0}, {"sampler2DArray", SGL_TT_2D_ARRAY, 0},
  };
  size_t i;
  glsl_type t = mk_type(B_VOID, 0, 0);
  for (i = 0; i < sizeof types / sizeof types[0]; i++)
    if (strcmp(types[i].name, w) == 0) {
      t = mk_type(types[i].base, types[i].rows, types[i].cols);
      t.sampler = (unsigned char)types[i].sampler;
      t.shadow = (unsigned char)types[i].shadow;
      return t;
    }
  if (version < 130) return t;
  if (strcmp(w, "uint") == 0) return mk_type(B_UINT, 1, 1);
  if (strncmp(w, "uvec", 4) == 0 && w[4] >= '2' && w[4] <= '4' && !w[5]) return mk_type(B_UINT, w[4] - '0', 1);
  if (strcmp(w, "sampler1DArrayShadow") == 0 || strcmp(w, "sampler2DArrayShadow") == 0 ||
      strcmp(w, "samplerCubeShadow") == 0) {
    t = mk_type(B_SAMPLER, 1, 1);
    t.sampler = w[7] == 'C' ? SGL_TT_CUBE : w[7] == '1' ? SGL_TT_1D_ARRAY : SGL_TT_2D_ARRAY;
    t.shadow = 1;
    return t;
  }
  if (w[0] == 'i' || w[0] == 'u')
    for (i = 0; i < sizeof samplers130 / sizeof samplers130[0]; i++)
      if (strcmp(w + 1, samplers130[i].name) == 0) {
        t = mk_type(B_SAMPLER, 1, 1);
        t.sampler = (unsigned char)samplers130[i].sampler;
        t.sint = (unsigned char)(w[0] == 'i' ? B_INT : B_UINT);
        return t;
      }
  return t;
}

/* Tells if the current token starts a type: a basic type, "struct" or
 * the name of a structure. */
static int at_type(parser *p) {
  glsl_token *t = peek(p);
  glsl_symbol *s;
  if (t->kind != TK_IDENT) return 0;
  if (basic_type(t->text, p->u->version).rows) return 1;
  if (strcmp(t->text, "struct") == 0) return 1;
  s = lookup(p, t->text);
  return s && s->kind == SYM_STRUCT;
}

/* Tells if the current token is a precision qualifier of GLSL ES. The
 * precision qualifiers change nothing: all values are floats of 32
 * bits. */
static int at_precision(parser *p) {
  return (p->es || p->u->version >= 130) && (is_word(p, "lowp") || is_word(p, "mediump") || is_word(p, "highp"));
}

/* Tells if the current token is a qualifier. GLSL 1.30 adds "in" and
 * "out" at the outer level, and the interpolation qualifiers. */
static int at_qualifier(parser *p) {
  if (is_word(p, "const") || is_word(p, "attribute") || is_word(p, "uniform") || is_word(p, "varying")) return 1;
  return p->u->version >= 130 && (is_word(p, "flat") || is_word(p, "smooth") || is_word(p, "noperspective") ||
                                  (p->depth == 0 && (is_word(p, "in") || is_word(p, "out") ||
                                                     is_word(p, "centroid") || is_word(p, "invariant"))));
}

/* Parses a constant integer expression for the size of an array. Gives
 * the size, or 0 after an error. */
static int parse_array_size(parser *p) {
  int line = peek(p)->line;
  glsl_node *e = parse_cond(p);
  if (e->type.base == B_ERROR) return 0;
  if ((!is_scalar(&e->type, B_INT) && !is_scalar(&e->type, B_UINT)) || !e->is_const) {
    error(p, line, "the size of an array must be a constant integer expression");
    return 0;
  }
  if (glsl_const_int(e, 0) < 1) {
    error(p, line, "the size of an array must be more than 0");
    return 0;
  }
  return glsl_const_int(e, 0);
}

static glsl_type parse_type(parser *p);

/* Parses a structure after "struct": its name (optional) and its
 * members. */
static glsl_type parse_struct(parser *p) {
  glsl_struct *st = (glsl_struct *)glsl_alloc(p->a, sizeof *st);
  glsl_member *members = (glsl_member *)glsl_alloc(p->a, 64 * sizeof *members);
  int line = peek(p)->line, n = 0, reg = 0;
  glsl_type t = err_type();
  if (!st || !members) return t;
  st->name = "";
  if (peek(p)->kind == TK_IDENT) {
    glsl_token *nt = next(p);
    st->name = nt->text;
  }
  if (!expect(p, TK_LBRACE, "{")) return t;
  while (peek(p)->kind != TK_RBRACE && peek(p)->kind != TK_EOF) {
    glsl_type mt;
    int mline = peek(p)->line;
    if (at_qualifier(p)) error(p, mline, "a member of a structure cannot have a qualifier");
    mt = parse_type(p);
    if (mt.base == B_VOID) error(p, mline, "a member cannot be void");
    if (mt.base == B_SAMPLER) error(p, mline, "a sampler in a structure is not supported");
    do {
      glsl_token *name = peek(p);
      glsl_type it = mt;
      int i;
      if (!expect(p, TK_IDENT, "member name")) return t;
      if (accept(p, TK_LBRACKET)) {
        it.array = parse_array_size(p);
        expect(p, TK_RBRACKET, "]");
      }
      for (i = 0; i < n; i++)
        if (strcmp(members[i].name, name->text) == 0) error(p, name->line, "member '%s' is there two times", name->text);
      if (n == 64) {
        error(p, name->line, "too many members");
        return t;
      }
      members[n].name = name->text;
      members[n].type = it;
      members[n].reg = reg;
      members[n].comp = 0;
      reg += glsl_regs(&it);
      n++;
    } while (accept(p, TK_COMMA));
    expect(p, TK_SEMI, ";");
  }
  expect(p, TK_RBRACE, "}");
  if (n == 0) error(p, line, "a structure needs a member");
  st->n = n;
  st->m = members;
  st->regs = reg;
  t = mk_type(B_STRUCT, 1, 1);
  t.st = st;
  if (st->name[0] && check_name(p, st->name, line)) {
    glsl_symbol *old = lookup(p, st->name), *s;
    if (old && old->depth == p->depth)
      error(p, line, "'%s' is declared two times", st->name);
    else if ((s = add_symbol(p, st->name, SYM_STRUCT)) != NULL)
      s->type = t;
  }
  return t;
}

/* Parses a type: a basic type, a structure or the name of a structure. */
static glsl_type parse_type(parser *p) {
  glsl_token *t;
  glsl_type ty;
  if (at_precision(p)) next(p);
  t = peek(p);
  if (t->kind != TK_IDENT) {
    error(p, t->line, "type expected, not '%s'", tok_text(t));
    return err_type();
  }
  if (strcmp(t->text, "struct") == 0) {
    next(p);
    return parse_struct(p);
  }
  ty = basic_type(t->text, p->u->version);
  if (ty.rows) {
    next(p);
    return ty;
  }
  {
    glsl_symbol *s = lookup(p, t->text);
    if (s && s->kind == SYM_STRUCT) {
      next(p);
      return s->type;
    }
  }
  error(p, t->line, "'%s' is not a type", t->text);
  next(p);
  return err_type();
}

/* ---- Expressions ---- */

/* Tells if node n can be the left side of an assignment, and writes an
 * error when it cannot. whole is 0 when n is a part of the left side
 * (the array of an element, for example). */
static int lvalue(parser *p, glsl_node *n, int whole) {
  switch (n->kind) {
    case N_VAR: {
      glsl_symbol *s = n->sym;
      if (s->readonly || s->qual == Q_CONST || s->qual == Q_UNIFORM || s->qual == Q_ATTRIBUTE ||
          (s->qual == Q_VARYING && s->stage == 1)) {
        error(p, n->line, "'%s' cannot change", s->name);
        return 0;
      }
      (void)whole; /* GLSL 1.20: arrays can be assigned */
      return 1;
    }
    case N_FIELD: case N_INDEX: return lvalue(p, n->a, 0);
    case N_SWIZZLE: {
      int i, k;
      for (i = 0; i < n->nswz; i++)
        for (k = 0; k < i; k++)
          if (n->swz[i] == n->swz[k]) {
            error(p, n->line, "a swizzle with a component two times cannot be assigned");
            return 0;
          }
      return lvalue(p, n->a, 0);
    }
    default:
      if (n->type.base != B_ERROR) error(p, n->line, "the left side cannot be assigned");
      return 0;
  }
}

/* Tells if node n can be the left side of an assignment. */
static int check_lvalue(parser *p, glsl_node *n) { return lvalue(p, n, 1); }

/* Makes the node of a variable. */
static glsl_node *var_node(parser *p, glsl_symbol *s, int line) {
  glsl_node *n = mk_node(p, N_VAR, line);
  n->sym = s;
  n->type = s->type;
  if (s->has_value && s->value) set_const(p, n, s->value);
  return n;
}

/* Makes the node of a[b]. */
static glsl_node *index_node(parser *p, glsl_node *a, glsl_node *b, int line) {
  glsl_node *n = mk_node(p, N_INDEX, line);
  int size = 0;
  n->a = a;
  n->b = b;
  if (a->type.base == B_ERROR || b->type.base == B_ERROR) {
    n->type = err_type();
    return n;
  }
  if (!is_scalar(&b->type, B_INT) && !is_scalar(&b->type, B_UINT)) {
    error(p, line, "an index must be an int");
    n->type = err_type();
    return n;
  }
  if (a->type.array) {
    n->type = a->type;
    n->type.array = 0;
    size = a->type.array;
  } else if (a->type.cols > 1 && (a->type.base == B_FLOAT)) {
    n->type = mk_type(B_FLOAT, a->type.rows, 1);
    size = a->type.cols;
  } else if (a->type.rows > 1 && a->type.cols == 1 && a->type.base != B_STRUCT && a->type.base != B_SAMPLER) {
    n->type = mk_type(a->type.base, 1, 1);
    size = a->type.rows;
  } else {
    error(p, line, "only an array, a matrix or a vector can have an index");
    n->type = err_type();
    return n;
  }
  if (b->is_const) {
    int i = glsl_const_int(b, 0);
    if (i < 0 || i >= size) {
      error(p, line, "index %d is out of range", i);
      n->type = err_type();
      return n;
    }
    if (a->is_const && glsl_components(&n->type)) {
      int k = glsl_components(&n->type);
      set_const(p, n, a->value + i * k);
    }
  }
  return n;
}

/* Gives the component of swizzle letter c, or -1, and its set in *set
 * (0: xyzw, 1: rgba, 2: stpq). */
static int swizzle_comp(char c, int *set) {
  static const char *const sets[3] = {"xyzw", "rgba", "stpq"};
  int s;
  for (s = 0; s < 3; s++) {
    const char *f = strchr(sets[s], c);
    if (f && c) {
      *set = s;
      return (int)(f - sets[s]);
    }
  }
  return -1;
}

/* Makes the node of a.name: a member of a structure or a swizzle. */
static glsl_node *field_node(parser *p, glsl_node *a, const char *name, int line) {
  glsl_node *n;
  if (a->type.base == B_ERROR) return a;
  if (a->type.base == B_STRUCT && !a->type.array) {
    int i;
    glsl_struct *st = a->type.st;
    for (i = 0; i < st->n; i++)
      if (strcmp(st->m[i].name, name) == 0) break;
    if (i == st->n) {
      error(p, line, "'%s' has no member '%s'", st->name, name);
      return mk_const(p, line, err_type(), NULL);
    }
    n = mk_node(p, N_FIELD, line);
    n->a = a;
    n->member = i;
    n->type = st->m[i].type;
    return n;
  }
  if ((a->type.base == B_FLOAT || a->type.base == B_INT || a->type.base == B_UINT || a->type.base == B_BOOL) &&
      a->type.cols == 1 &&
      !a->type.array && a->type.rows > 1) {
    int i, set0 = -1, len = (int)strlen(name);
    n = mk_node(p, N_SWIZZLE, line);
    n->a = a;
    if (len > 4) {
      error(p, line, "a swizzle has 4 components or less");
      n->type = err_type();
      return n;
    }
    for (i = 0; i < len; i++) {
      int set, c = swizzle_comp(name[i], &set);
      if (c < 0 || c >= a->type.rows || (set0 >= 0 && set != set0)) {
        error(p, line, "bad swizzle '%s'", name);
        n->type = err_type();
        return n;
      }
      set0 = set;
      n->swz[i] = (unsigned char)c;
    }
    n->nswz = len;
    n->type = mk_type(a->type.base, len, 1);
    if (a->is_const) {
      GLfloat v[4];
      for (i = 0; i < len; i++) memcpy(&v[i], &a->value[n->swz[i]], sizeof v[i]);
      set_const(p, n, v);
    }
    return n;
  }
  error(p, line, "'.%s' needs a structure or a vector", name);
  return mk_const(p, line, err_type(), NULL);
}

/* Gives the result type of the arithmetic a op b (op: TK_PLUS,
 * TK_MINUS, TK_STAR or TK_SLASH), or an error type. */
static glsl_type arith_type(parser *p, int op, const glsl_type *a, const glsl_type *b, int line) {
  if (a->base == B_ERROR || b->base == B_ERROR) return err_type();
  if (!is_numeric(a) || !is_numeric(b) || a->base != b->base) {
    char x[64], y[64];
    glsl_type_name(a, x, sizeof x);
    glsl_type_name(b, y, sizeof y);
    error(p, line, "no operation '%s' for %s and %s", op == TK_PLUS ? "+" : op == TK_MINUS ? "-" : op == TK_STAR ? "*" : "/",
          x, y);
    return err_type();
  }
  if (a->rows == 1 && a->cols == 1) return *b;
  if (b->rows == 1 && b->cols == 1) return *a;
  if (op == TK_STAR && (a->cols > 1 || b->cols > 1)) {
    /* The products of linear algebra. */
    if (a->cols > 1 && b->cols > 1 && a->cols == b->rows) return mk_type(B_FLOAT, a->rows, b->cols);
    if (a->cols > 1 && b->cols == 1 && b->rows == a->cols) return mk_type(B_FLOAT, a->rows, 1);
    if (a->cols == 1 && b->cols > 1 && a->rows == b->rows) return mk_type(B_FLOAT, b->cols, 1);
  } else if (a->rows == b->rows && a->cols == b->cols) {
    return *a;
  }
  error(p, line, "the sizes of the operands do not agree");
  return err_type();
}

/* Folds the constant int or uint operation of node n (a op b), when
 * both are known. */
static void fold_int(parser *p, glsl_node *n) {
  GLfloat v[4];
  int i, k = glsl_components(&n->type), iop = glsl_int_iop(n->op, n->type.base);
  if (!n->a->is_const || !n->b->is_const) return;
  for (i = 0; i < k; i++) put_bits(sgl_iop_eval(iop, cbits(n->a, i), cbits(n->b, i)), &v[i]);
  set_const(p, n, v);
}

/* Folds the constant arithmetic of node n (a op b) when both are known
 * and the operation is for each component. */
static void fold_arith(parser *p, glsl_node *n) {
  glsl_node *a = n->a, *b = n->b;
  GLfloat v[16];
  int i, k = glsl_components(&n->type);
  if (!a->is_const || !b->is_const || !k) return;
  if (is_int_base(n->type.base)) {
    fold_int(p, n);
    return;
  }
  if (n->op == TK_STAR && (a->type.cols > 1 || b->type.cols > 1) &&
      !(a->type.rows == 1 && a->type.cols == 1) && !(b->type.rows == 1 && b->type.cols == 1))
    return; /* linear algebra: not folded */
  for (i = 0; i < k; i++) {
    GLfloat x = cval(a, i), y = cval(b, i);
    switch (n->op) {
      case TK_PLUS: v[i] = x + y; break;
      case TK_MINUS: v[i] = x - y; break;
      case TK_STAR: v[i] = x * y; break;
      default:
        if (y == 0.0f) return; /* left for the run */
        v[i] = x / y;
        break;
    }
  }
  set_const(p, n, v);
}


/* GLSL 1.30: gives the result type of the integer operation a op b (%,
 * &, |, ^, << or >>), or an error type. The shifts take any int or uint
 * on the right; the others take the same base on the two sides. */
static glsl_type int_op_type(parser *p, int op, const glsl_type *a, const glsl_type *b, int line) {
  glsl_token t;
  int shift = op == TK_SHL || op == TK_SHR;
  memset(&t, 0, sizeof t);
  t.kind = op;
  if (a->base == B_ERROR || b->base == B_ERROR) return err_type();
  if (p->u->version < 130) {
    error(p, line, "operator '%s' is reserved", tok_text(&t));
    return err_type();
  }
  if (!is_integer(a) || !is_integer(b) || (!shift && a->base != b->base)) {
    error(p, line, "operator '%s' needs int or uint values", tok_text(&t));
    return err_type();
  }
  if (b->rows == 1) return *a;
  if (a->rows == b->rows) return *a;
  if (!shift && a->rows == 1) return *b;
  error(p, line, "the sizes of the operands do not agree");
  return err_type();
}


static glsl_node *ctor_node(parser *p, glsl_type t, glsl_node *args, int nargs, int line);

/* GLSL 1.20: gives the int value n (a scalar, a vector) as a float value
 * of the same size: an implicit conversion. Gives n for other types. n
 * must not be in a list. */
static glsl_node *to_float(parser *p, glsl_node *n) {
  glsl_type t = n->type;
  if ((t.base != B_INT && t.base != B_UINT) || t.array) return n;
  t.base = B_FLOAT;
  return ctor_node(p, t, n, 1, n->line);
}

/* GLSL 1.20: gives n as a value of type want when an implicit conversion
 * (int to float) makes the types the same, else n. */
static glsl_node *to_type(parser *p, glsl_node *n, const glsl_type *want) {
  if (!n || (n->type.base != B_INT && n->type.base != B_UINT) || want->base != B_FLOAT || n->type.array ||
      want->array ||
      n->type.rows != want->rows || n->type.cols != want->cols)
    return n;
  return to_float(p, n);
}

/* GLSL 1.20: changes the int one of *a and *b to float when the other is
 * float, so that an operation has the same base on both sides. */
static void balance(parser *p, glsl_node **a, glsl_node **b) {
  int x = (*a)->type.base, y = (*b)->type.base;
  if ((x == B_INT || x == B_UINT) && y == B_FLOAT)
    *a = to_float(p, *a);
  else if (x == B_FLOAT && (y == B_INT || y == B_UINT))
    *b = to_float(p, *b);
}

/* Makes the node of a op b for the arithmetic, the comparisons and the
 * logical operations. */
static glsl_node *binary_node(parser *p, int op, glsl_node *a, glsl_node *b, int line) {
  glsl_node *n = mk_node(p, N_BINARY, line);
  int intop = op == TK_PERCENT || op == TK_AMP || op == TK_BAR || op == TK_CARET || op == TK_SHL || op == TK_SHR;
  if (!intop && op != TK_AND && op != TK_OR && op != TK_XOR && a->type.base != B_ERROR && b->type.base != B_ERROR)
    balance(p, &a, &b);
  n->op = op;
  n->a = a;
  n->b = b;
  if (a->type.base == B_ERROR || b->type.base == B_ERROR) {
    n->type = err_type();
    return n;
  }
  switch (op) {
    case TK_PLUS: case TK_MINUS: case TK_STAR: case TK_SLASH:
      n->type = arith_type(p, op, &a->type, &b->type, line);
      if (n->type.base != B_ERROR) fold_arith(p, n);
      break;
    case TK_PERCENT: case TK_AMP: case TK_BAR: case TK_CARET: case TK_SHL: case TK_SHR:
      n->type = int_op_type(p, op, &a->type, &b->type, line);
      if (n->type.base != B_ERROR) fold_int(p, n);
      break;
    case TK_LT: case TK_GT: case TK_LE: case TK_GE:
      if (!((is_scalar(&a->type, B_FLOAT) && is_scalar(&b->type, B_FLOAT)) ||
            (is_scalar(&a->type, B_INT) && is_scalar(&b->type, B_INT)) ||
            (is_scalar(&a->type, B_UINT) && is_scalar(&b->type, B_UINT)))) {
        error(p, line, "a comparison needs two int, two uint or two float scalars");
        n->type = err_type();
        break;
      }
      n->type = mk_type(B_BOOL, 1, 1);
      if (a->is_const && b->is_const) {
        double x = cnum(a, 0), y = cnum(b, 0);
        GLfloat v = (GLfloat)(op == TK_LT ? x < y : op == TK_GT ? x > y : op == TK_LE ? x <= y : x >= y);
        set_const(p, n, &v);
      }
      break;
    case TK_EQ: case TK_NE:
      /* GLSL 1.20: arrays can be compared. */
      if (!glsl_same_type(&a->type, &b->type) || a->type.base == B_SAMPLER || a->type.base == B_VOID) {
        error(p, line, "'%s' needs two values of the same type", op == TK_EQ ? "==" : "!=");
        n->type = err_type();
        break;
      }
      n->type = mk_type(B_BOOL, 1, 1);
      if (a->is_const && b->is_const && !a->type.array) {
        int i, k = glsl_components(&a->type), eq = 1;
        GLfloat v;
        /* An int, a uint or a structure compares the bits. */
        for (i = 0; i < k; i++)
          if (a->type.base == B_FLOAT || a->type.base == B_BOOL ? a->value[i] != b->value[i]
                                                                 : cbits(a, i) != cbits(b, i))
            eq = 0;
        v = (GLfloat)(op == TK_EQ ? eq : !eq);
        set_const(p, n, &v);
      }
      break;
    case TK_XOR:
      if (!is_scalar(&a->type, B_BOOL) || !is_scalar(&b->type, B_BOOL)) {
        error(p, line, "'^^' needs two bool values");
        n->type = err_type();
        break;
      }
      n->type = mk_type(B_BOOL, 1, 1);
      if (a->is_const && b->is_const) {
        GLfloat v = (GLfloat)((a->value[0] != 0.0f) != (b->value[0] != 0.0f));
        set_const(p, n, &v);
      }
      break;
    default:
      {
        glsl_token t;
        memset(&t, 0, sizeof t);
        t.kind = op;
        error(p, line, "operator '%s' is reserved", tok_text(&t));
      }
      n->type = err_type();
      break;
  }
  return n;
}

/* Makes the node of a && b or a || b. */
static glsl_node *logic_node(parser *p, int kind, glsl_node *a, glsl_node *b, int line) {
  glsl_node *n = mk_node(p, kind, line);
  n->a = a;
  n->b = b;
  n->type = mk_type(B_BOOL, 1, 1);
  if (a->type.base == B_ERROR || b->type.base == B_ERROR) {
    n->type = err_type();
    return n;
  }
  if (!is_scalar(&a->type, B_BOOL) || !is_scalar(&b->type, B_BOOL)) {
    error(p, line, "'%s' needs two bool values", kind == N_AND ? "&&" : "||");
    n->type = err_type();
    return n;
  }
  if (a->is_const && b->is_const) {
    GLfloat v = (GLfloat)(kind == N_AND ? (a->value[0] != 0.0f && b->value[0] != 0.0f)
                                        : (a->value[0] != 0.0f || b->value[0] != 0.0f));
    set_const(p, n, &v);
  }
  return n;
}

/* Parses the arguments of a call after '(' up to ')': a list of nodes
 * in *list; gives the count. "f(void)" has no arguments. */
static int parse_args(parser *p, glsl_node **list) {
  glsl_node *tail = NULL;
  int n = 0;
  *list = NULL;
  if (accept(p, TK_RPAREN)) return 0;
  if (is_word(p, "void") && peek_at(p, 1)->kind == TK_RPAREN) {
    next(p);
    next(p);
    return 0;
  }
  do {
    glsl_node *e = parse_assign(p);
    if (tail)
      tail->next = e;
    else
      *list = e;
    tail = e;
    n++;
  } while (accept(p, TK_COMMA));
  expect(p, TK_RPAREN, ")");
  return n;
}

/* Makes the node of a constructor of type t with the arguments args (n
 * of them), and checks them. */
static glsl_node *ctor_node(parser *p, glsl_type t, glsl_node *args, int nargs, int line) {
  glsl_node *n = mk_node(p, N_CTOR, line);
  glsl_node *x;
  int need, have = 0, i, known = 1;
  n->type = t;
  n->list = args;
  for (x = args; x; x = x->next)
    if (x->type.base == B_ERROR) {
      n->type = err_type();
      return n;
    }
  if (t.array) {
    error(p, line, "arrays have no constructors in GLSL 1.10");
    n->type = err_type();
    return n;
  }
  if (t.base == B_STRUCT) {
    glsl_struct *st = t.st;
    if (nargs != st->n) {
      error(p, line, "constructor of '%s' needs %d arguments", st->name, st->n);
      n->type = err_type();
      return n;
    }
    for (i = 0, x = args; x; x = x->next, i++)
      if (!glsl_same_type(&x->type, &st->m[i].type)) {
        error(p, line, "argument %d of the constructor of '%s' has the wrong type", i + 1, st->name);
        n->type = err_type();
        return n;
      }
    return n;
  }
  if (t.base == B_SAMPLER || t.base == B_VOID) {
    error(p, line, "no constructor for this type");
    n->type = err_type();
    return n;
  }
  if (nargs == 0) {
    error(p, line, "a constructor needs arguments");
    n->type = err_type();
    return n;
  }
  for (x = args; x; x = x->next) {
    int k = glsl_components(&x->type);
    if (!k || x->type.base == B_VOID) {
      error(p, line, "bad argument of a constructor");
      n->type = err_type();
      return n;
    }
    if (!x->is_const) known = 0;
  }
  need = glsl_components(&t);
  if (nargs == 1 && glsl_components(&args->type) == 1) {
    /* One scalar: all the components, or the diagonal of a matrix. */
    if (known) {
      GLfloat v[16];
      GLfloat s, zero = 0.0f;
      convert_comp(t.base, args, 0, &s);
      /* Component i of a matrix is row i % rows of column i / rows. */
      for (i = 0; i < need; i++) memcpy(&v[i], t.cols > 1 && i % t.rows != i / t.rows ? &zero : &s, sizeof s);
      set_const(p, n, v);
    }
    return n;
  }
  if (nargs == 1 && args->type.cols > 1 && t.cols > 1) {
    /* GLSL 1.20: a matrix from a matrix. Each component comes from the
     * same row and column of the argument, else from the identity. */
    if (known) {
      GLfloat v[16];
      const glsl_type *at = &args->type;
      int c, r;
      for (c = 0; c < t.cols; c++)
        for (r = 0; r < t.rows; r++)
          v[c * t.rows + r] = c < at->cols && r < at->rows ? args->value[c * at->rows + r] : (c == r ? 1.0f : 0.0f);
      set_const(p, n, v);
    }
    return n;
  }
  /* The components of the arguments, in order. All of an argument must
   * be used, except the last. */
  for (x = args; x; x = x->next) {
    if (have >= need) {
      error(p, line, "too many arguments for the constructor");
      n->type = err_type();
      return n;
    }
    have += glsl_components(&x->type);
  }
  if (have < need && !(need == 1)) {
    error(p, line, "not enough arguments for the constructor");
    n->type = err_type();
    return n;
  }
  if (known) {
    GLfloat v[16];
    int j = 0;
    for (x = args; x && j < need; x = x->next) {
      int k = glsl_components(&x->type);
      for (i = 0; i < k && j < need; i++) convert_comp(t.base, x, i, &v[j++]);
    }
    set_const(p, n, v);
  }
  return n;
}

/* GLSL 1.20: gives the list args with element i changed to want[i] by
 * an implicit conversion (to_type) where it is needed. */
static glsl_node *convert_args(parser *p, glsl_node *args, const glsl_type *want) {
  glsl_node *first = NULL, *tail = NULL, *x, *nx;
  int i = 0;
  for (x = args; x; x = nx, i++) {
    nx = x->next;
    x->next = NULL;
    x = to_type(p, x, &want[i]);
    if (tail)
      tail->next = x;
    else
      first = x;
    tail = x;
  }
  return first;
}

/* GLSL 1.20: makes the node of the array constructor type[size](args).
 * A size of 0 takes the number of arguments. Each argument has the type
 * of an element, after an implicit conversion. */
static glsl_node *array_ctor_node(parser *p, glsl_type t, int size, glsl_node *args, int nargs, int line) {
  glsl_node *n = mk_node(p, N_CTOR, line), *x;
  glsl_type want[64];
  int i;
  n->type = err_type();
  if (t.array || t.base == B_VOID || t.base == B_SAMPLER) {
    error(p, line, "no array constructor for this type");
    return n;
  }
  if (size == 0) size = nargs;
  if (nargs != size || nargs > 64) {
    error(p, line, "the array constructor needs %d arguments", size);
    return n;
  }
  for (i = 0; i < nargs; i++) want[i] = t;
  args = convert_args(p, args, want);
  for (i = 0, x = args; x; x = x->next, i++)
    if (x->type.base == B_ERROR) {
      return n;
    } else if (!glsl_same_type(&x->type, &t)) {
      error(p, line, "argument %d of the array constructor has the wrong type", i + 1);
      return n;
    }
  n->list = args;
  n->type = t;
  n->type.array = size;
  return n;
}

/* Makes the mangled name of a function: its name and the types of its
 * parameters. */
static const char *mangle(parser *p, const char *name, const glsl_type *types, int n) {
  char buf[512];
  size_t len;
  int i;
  snprintf(buf, sizeof buf, "%s(", name);
  for (i = 0; i < n; i++) {
    char tn[64];
    glsl_type_name(&types[i], tn, sizeof tn);
    len = strlen(buf);
    snprintf(buf + len, sizeof buf - len, "%s%s", i ? "," : "", tn);
  }
  len = strlen(buf);
  snprintf(buf + len, sizeof buf - len, ")");
  return glsl_strdup(p->a, buf, strlen(buf));
}

/* Makes the node of a call of the function named name with the
 * arguments args. */
static glsl_node *call_node(parser *p, const char *name, glsl_node *args, int nargs, int line) {
  glsl_type types[32];
  glsl_node *x, *n;
  glsl_symbol *s, *found = NULL;
  const char *m;
  int i = 0, any = 0;
  for (x = args; x; x = x->next) {
    if (x->type.base == B_ERROR) return mk_const(p, line, err_type(), NULL);
    if (i < 32) types[i++] = x->type;
  }
  if (nargs > 32) {
    error(p, line, "too many arguments");
    return mk_const(p, line, err_type(), NULL);
  }
  m = mangle(p, name, types, nargs);
  for (s = p->scope; s; s = s->next) {
    if (strcmp(s->name, name) != 0) continue;
    if (s->kind != SYM_FUNC) {
      if (!any) {
        error(p, line, "'%s' is not a function", name);
        return mk_const(p, line, err_type(), NULL);
      }
      break;
    }
    any = 1;
    if (strcmp(s->mangled, m) == 0) {
      found = s;
      break;
    }
  }
  if (!found && any) {
    /* GLSL 1.20: a function whose parameters take the arguments after
     * implicit conversions (int to float, for in parameters). */
    for (s = p->scope; s && !found; s = s->next) {
      int ok = s->kind == SYM_FUNC && strcmp(s->name, name) == 0 && s->nparams == nargs;
      for (i = 0, x = args; ok && x; x = x->next, i++) {
        const glsl_type *pt = &s->params[i].type;
        if (glsl_same_type(&x->type, pt)) continue;
        ok = s->params[i].qual == Q_IN && (x->type.base == B_INT || x->type.base == B_UINT) &&
             pt->base == B_FLOAT && !x->type.array &&
             !pt->array && x->type.rows == pt->rows && x->type.cols == pt->cols;
      }
      if (ok) found = s;
    }
    if (found) {
      for (i = 0; i < nargs; i++) types[i] = found->params[i].type;
      args = convert_args(p, args, types);
    }
  }
  if (!found) {
    if (any)
      error(p, line, "no function %s", m);
    else
      error(p, line, "'%s' is not declared", name);
    return mk_const(p, line, err_type(), NULL);
  }
  /* The arguments of out and inout parameters must be able to change. */
  for (i = 0, x = args; x; x = x->next, i++)
    if (found->params[i].qual != Q_IN && !check_lvalue(p, x)) return mk_const(p, line, err_type(), NULL);
  n = mk_node(p, found->builtin ? N_BUILTIN : N_CALL, line);
  n->sym = found;
  n->op = found->builtin;
  n->list = args;
  n->type = found->type;
  return n;
}

/* Parses a primary expression: a name, a constant, a constructor, a
 * call or an expression in parentheses. */
static glsl_node *parse_primary(parser *p) {
  glsl_token *t = peek(p);
  int line = t->line;
  switch (t->kind) {
    case TK_INTCONST: {
      /* GLSL 1.30: a constant with the suffix u is a uint. */
      GLfloat v;
      int u = t->is_uint;
      put_bits((uint32_t)((unsigned long)t->ival & 0xFFFFFFFFul), &v);
      if (u && p->u->version < 130) error(p, line, "the suffix 'u' needs GLSL 1.30");
      next(p);
      return mk_const(p, line, mk_type(u ? B_UINT : B_INT, 1, 1), &v);
    }
    case TK_FLOATCONST: {
      GLfloat v = (GLfloat)t->fval;
      next(p);
      return mk_const(p, line, mk_type(B_FLOAT, 1, 1), &v);
    }
    case TK_LPAREN: {
      glsl_node *e;
      next(p);
      e = parse_expr(p);
      expect(p, TK_RPAREN, ")");
      return e;
    }
    case TK_IDENT: break;
    default:
      error(p, line, "expression expected, not '%s'", tok_text(t));
      next(p);
      return mk_const(p, line, err_type(), NULL);
  }
  if (strcmp(t->text, "true") == 0 || strcmp(t->text, "false") == 0) {
    GLfloat v = t->text[0] == 't' ? 1.0f : 0.0f;
    next(p);
    return mk_const(p, line, mk_type(B_BOOL, 1, 1), &v);
  }
  if (at_type(p) && !is_word(p, "struct")) {
    /* A constructor. */
    glsl_type ty = parse_type(p);
    glsl_node *args;
    int nargs;
    if (accept(p, TK_LBRACKET)) {
      /* GLSL 1.20: an array constructor, type[size](...) or type[](...). */
      int size = peek(p)->kind == TK_RBRACKET ? 0 : parse_array_size(p);
      expect(p, TK_RBRACKET, "]");
      if (!expect(p, TK_LPAREN, "(")) return mk_const(p, line, err_type(), NULL);
      nargs = parse_args(p, &args);
      return array_ctor_node(p, ty, size, args, nargs, line);
    }
    if (!expect(p, TK_LPAREN, "(")) return mk_const(p, line, err_type(), NULL);
    nargs = parse_args(p, &args);
    return ctor_node(p, ty, args, nargs, line);
  }
  next(p);
  if (peek(p)->kind == TK_LPAREN) {
    glsl_node *args;
    int nargs;
    next(p);
    nargs = parse_args(p, &args);
    return call_node(p, t->text, args, nargs, line);
  }
  {
    glsl_symbol *s = lookup(p, t->text);
    if (!s) {
      error(p, line, "'%s' is not declared", t->text);
      return mk_const(p, line, err_type(), NULL);
    }
    if (s->kind != SYM_VAR) {
      error(p, line, "'%s' is not a variable", t->text);
      return mk_const(p, line, err_type(), NULL);
    }
    return var_node(p, s, line);
  }
}

/* Makes the node of ++ or -- (kind) on a. */
static glsl_node *incdec_node(parser *p, int kind, glsl_node *a, int line) {
  glsl_node *n = mk_node(p, kind, line);
  n->a = a;
  n->type = a->type;
  if (a->type.base == B_ERROR) return n;
  if (!is_numeric(&a->type)) {
    error(p, line, "'++' and '--' need an int or float value");
    n->type = err_type();
    return n;
  }
  if (!check_lvalue(p, a)) n->type = err_type();
  return n;
}

/* Parses a postfix expression: [index], .field, ++ and --. */
static glsl_node *parse_postfix(parser *p) {
  glsl_node *e = parse_primary(p);
  for (;;) {
    int line = peek(p)->line;
    if (accept(p, TK_LBRACKET)) {
      glsl_node *i = parse_expr(p);
      expect(p, TK_RBRACKET, "]");
      e = index_node(p, e, i, line);
    } else if (accept(p, TK_DOT)) {
      glsl_token *f = peek(p);
      if (!expect(p, TK_IDENT, "name")) return mk_const(p, line, err_type(), NULL);
      if (peek(p)->kind == TK_LPAREN) {
        /* GLSL 1.20: the length of an array, a constant. */
        if (strcmp(f->text, "length") == 0 && e->type.array && peek_at(p, 1)->kind == TK_RPAREN) {
          GLfloat v;
          put_bits((uint32_t)e->type.array, &v);
          next(p);
          next(p);
          e = mk_const(p, line, mk_type(B_INT, 1, 1), &v);
          continue;
        }
        error(p, line, "the only method is length() of an array");
        return mk_const(p, line, err_type(), NULL);
      }
      e = field_node(p, e, f->text, line);
    } else if (accept(p, TK_INC)) {
      e = incdec_node(p, N_POSTINC, e, line);
    } else if (accept(p, TK_DEC)) {
      e = incdec_node(p, N_POSTDEC, e, line);
    } else {
      return e;
    }
  }
}

/* Parses a unary expression: + - ! ++ -- and the postfix forms. */
static glsl_node *parse_unary(parser *p) {
  glsl_token *t = peek(p);
  int line = t->line;
  glsl_node *a, *n;
  switch (t->kind) {
    case TK_INC: next(p); return incdec_node(p, N_PREINC, parse_unary(p), line);
    case TK_DEC: next(p); return incdec_node(p, N_PREDEC, parse_unary(p), line);
    case TK_PLUS: case TK_MINUS: case TK_BANG: case TK_TILDE: break;
    default: return parse_postfix(p);
  }
  next(p);
  a = parse_unary(p);
  if (t->kind == TK_PLUS) {
    if (a->type.base != B_ERROR && !is_numeric(&a->type)) error(p, line, "'+' needs an int or float value");
    return a;
  }
  n = mk_node(p, N_UNARY, line);
  n->op = t->kind;
  n->a = a;
  n->type = a->type;
  if (a->type.base == B_ERROR) return n;
  if (t->kind == TK_TILDE) {
    /* GLSL 1.30: the bits of an int or a uint. */
    if (p->u->version < 130) {
      error(p, line, "operator '~' is reserved");
      n->type = err_type();
    } else if (!is_integer(&a->type)) {
      error(p, line, "'~' needs an int or uint value");
      n->type = err_type();
    } else if (a->is_const) {
      GLfloat v[4];
      int i, k = glsl_components(&a->type);
      for (i = 0; i < k; i++) put_bits(~cbits(a, i), &v[i]);
      set_const(p, n, v);
    }
  } else if (t->kind == TK_MINUS) {
    if (!is_numeric(&a->type)) {
      error(p, line, "'-' needs an int or float value");
      n->type = err_type();
    } else if (a->is_const) {
      GLfloat v[16];
      int i, k = glsl_components(&a->type);
      for (i = 0; i < k; i++)
        if (is_int_base(a->type.base))
          put_bits(0u - cbits(a, i), &v[i]);
        else
          v[i] = -a->value[i];
      set_const(p, n, v);
    }
  } else {
    if (!is_scalar(&a->type, B_BOOL)) {
      error(p, line, "'!' needs a bool value");
      n->type = err_type();
    } else if (a->is_const) {
      GLfloat v = a->value[0] != 0.0f ? 0.0f : 1.0f;
      set_const(p, n, &v);
    }
  }
  return n;
}

/* Gives the precedence of a binary operator (higher binds tighter), or
 * 0. */
static int bin_prec(int kind) {
  switch (kind) {
    case TK_OR: return 1;
    case TK_XOR: return 2;
    case TK_AND: return 3;
    case TK_BAR: return 4;
    case TK_CARET: return 5;
    case TK_AMP: return 6;
    case TK_EQ: case TK_NE: return 7;
    case TK_LT: case TK_GT: case TK_LE: case TK_GE: return 8;
    case TK_SHL: case TK_SHR: return 9;
    case TK_PLUS: case TK_MINUS: return 10;
    case TK_STAR: case TK_SLASH: case TK_PERCENT: return 11;
    default: return 0;
  }
}

/* Parses the binary operators of precedence above prec. */
static glsl_node *parse_binary(parser *p, int prec) {
  glsl_node *a = parse_unary(p);
  for (;;) {
    glsl_token *t = peek(p);
    int op = t->kind, q = bin_prec(op), line = t->line;
    glsl_node *b;
    if (!q || q <= prec) return a;
    next(p);
    b = parse_binary(p, q);
    if (op == TK_AND)
      a = logic_node(p, N_AND, a, b, line);
    else if (op == TK_OR)
      a = logic_node(p, N_OR, a, b, line);
    else
      a = binary_node(p, op, a, b, line);
  }
}

/* Parses a ? b : c. */
static glsl_node *parse_cond(parser *p) {
  glsl_node *c = parse_binary(p, 0), *n, *a, *b;
  int line = peek(p)->line;
  if (!accept(p, TK_QUESTION)) return c;
  a = parse_expr(p);
  expect(p, TK_COLON, ":");
  b = parse_assign(p);
  if (a->type.base != B_ERROR && b->type.base != B_ERROR) balance(p, &a, &b);
  n = mk_node(p, N_COND, line);
  n->a = c;
  n->b = a;
  n->c = b;
  n->type = a->type;
  if (c->type.base == B_ERROR || a->type.base == B_ERROR || b->type.base == B_ERROR) {
    n->type = err_type();
    return n;
  }
  if (!is_scalar(&c->type, B_BOOL)) {
    error(p, line, "the condition of '?:' must be a bool");
    n->type = err_type();
  } else if (!glsl_same_type(&a->type, &b->type) || a->type.array) {
    error(p, line, "the two values of '?:' must have the same type");
    n->type = err_type();
  } else if (c->is_const && a->is_const && b->is_const) {
    set_const(p, n, c->value[0] != 0.0f ? a->value : b->value);
  }
  return n;
}

/* Parses an assignment, or a conditional expression. */
static glsl_node *parse_assign(parser *p) {
  glsl_node *a = parse_cond(p), *b, *n;
  glsl_token *t = peek(p);
  int op, line = t->line;
  switch (t->kind) {
    case TK_ASSIGN: op = TK_ASSIGN; break;
    case TK_ADD_ASSIGN: op = TK_PLUS; break;
    case TK_SUB_ASSIGN: op = TK_MINUS; break;
    case TK_MUL_ASSIGN: op = TK_STAR; break;
    case TK_DIV_ASSIGN: op = TK_SLASH; break;
    /* GLSL 1.30 (int_op_type checks the version). */
    case TK_MOD_ASSIGN: op = TK_PERCENT; break;
    case TK_SHL_ASSIGN: op = TK_SHL; break;
    case TK_SHR_ASSIGN: op = TK_SHR; break;
    case TK_AND_ASSIGN: op = TK_AMP; break;
    case TK_XOR_ASSIGN: op = TK_CARET; break;
    case TK_OR_ASSIGN: op = TK_BAR; break;
    default: return a;
  }
  next(p);
  b = parse_assign(p);
  /* GLSL 1.20: an int value goes into a float place. */
  if (a->type.base == B_FLOAT && (b->type.base == B_INT || b->type.base == B_UINT))
    b = op == TK_ASSIGN ? to_type(p, b, &a->type) : to_float(p, b);
  n = mk_node(p, N_ASSIGN, line);
  n->op = op;
  n->a = a;
  n->b = b;
  n->type = a->type;
  if (a->type.base == B_ERROR || b->type.base == B_ERROR) {
    n->type = err_type();
    return n;
  }
  if (!check_lvalue(p, a)) {
    n->type = err_type();
    return n;
  }
  if (op == TK_ASSIGN) {
    if (!glsl_same_type(&a->type, &b->type)) {
      char x[64], y[64];
      glsl_type_name(&a->type, x, sizeof x);
      glsl_type_name(&b->type, y, sizeof y);
      error(p, line, "cannot assign %s to %s", y, x);
      n->type = err_type();
    }
  } else {
    glsl_type r = op == TK_PLUS || op == TK_MINUS || op == TK_STAR || op == TK_SLASH
                      ? arith_type(p, op, &a->type, &b->type, line)
                      : int_op_type(p, op, &a->type, &b->type, line);
    if (r.base != B_ERROR && !glsl_same_type(&r, &a->type)) {
      error(p, line, "the result of the operation does not fit the left side");
      n->type = err_type();
    }
  }
  return n;
}

/* Parses an expression with commas. */
static glsl_node *parse_expr(parser *p) {
  glsl_node *a = parse_assign(p);
  while (peek(p)->kind == TK_COMMA) {
    int line = next(p)->line;
    glsl_node *n = mk_node(p, N_SEQ, line);
    n->a = a;
    n->b = parse_assign(p);
    n->type = n->b->type;
    a = n;
  }
  return a;
}

/* ---- Declarations ---- */

/* Parses the qualifier of a declaration (or Q_NONE), and sets the
 * interpolation of the declaration in p->interp. */
static int parse_qualifier(parser *p) {
  int line = peek(p)->line, interp = -1, aux = 0;
  p->interp = INTERP_SMOOTH;
  /* GLSL 1.20: "invariant" and "centroid" go before "varying". softgl
   * gives the same result for the same computation, and samples the
   * varyings at the center of the pixel, so they change nothing. GLSL
   * 1.30: the interpolation qualifier goes before "centroid", and the
   * storage can be "in" or "out". */
  if (is_word(p, "invariant")) {
    next(p);
    aux = 1;
  }
  if (p->u->version >= 130) {
    if (is_word(p, "smooth")) interp = INTERP_SMOOTH;
    if (is_word(p, "flat")) interp = INTERP_FLAT;
    if (is_word(p, "noperspective")) interp = INTERP_NOPERSPECTIVE;
    if (interp >= 0) {
      next(p);
      p->interp = interp;
      aux = 1;
    }
  }
  if (is_word(p, "centroid")) {
    next(p);
    aux = 1;
  }
  if (p->u->version >= 130 && p->depth == 0 && (is_word(p, "in") || is_word(p, "out"))) {
    int out = is_word(p, "out"), q;
    next(p);
    /* In the vertex shader, "in" is an attribute and "out" a varying;
     * in the fragment shader, "in" is a varying and "out" an output. */
    if (p->u->stage == 0)
      q = out ? Q_VARYING : Q_ATTRIBUTE;
    else
      q = out ? Q_FRAGOUT : Q_VARYING;
    if (aux && q != Q_VARYING) error(p, line, "this qualifier is only for the varyings");
    return q;
  }
  if (aux && !is_word(p, "varying")) error(p, line, "'invariant' and 'centroid' must come before 'varying'");
  if (is_word(p, "const")) {
    next(p);
    return Q_CONST;
  }
  if (is_word(p, "attribute")) {
    next(p);
    return Q_ATTRIBUTE;
  }
  if (is_word(p, "uniform")) {
    next(p);
    return Q_UNIFORM;
  }
  if (is_word(p, "varying")) {
    next(p);
    return Q_VARYING;
  }
  return Q_NONE;
}

/* Checks the type t and the qualifier q of a variable at line. GLSL
 * 1.30 permits int and uint attributes, varyings and fragment outputs;
 * an integer varying must be flat. */
static void check_storage(parser *p, int q, const glsl_type *t, int line) {
  int v130 = p->u->version >= 130, integer = t->base == B_INT || t->base == B_UINT;
  if (p->prelude) return;
  if (t->base == B_VOID) error(p, line, "a variable cannot be void");
  if (q == Q_ATTRIBUTE) {
    if (p->depth > 0) error(p, line, "attributes must be global");
    if (p->u->stage != 0) error(p, line, "attributes are for vertex shaders");
    if (t->array || !(t->base == B_FLOAT || (v130 && integer && t->cols == 1)))
      error(p, line, "an attribute must be float, a vector or a matrix");
  }
  if (q == Q_VARYING) {
    if (p->depth > 0) error(p, line, "varyings must be global");
    if (t->base != B_FLOAT && !(v130 && integer && t->cols == 1))
      error(p, line, "a varying must be float, a vector, a matrix or an array of these");
    if (integer && p->interp != INTERP_FLAT) error(p, line, "an int or uint varying must be flat");
  }
  if (q == Q_FRAGOUT && (t->cols > 1 || !(t->base == B_FLOAT || integer)))
    error(p, line, "a fragment output must be float, int, uint, a vector or an array of these");
  if (q == Q_UNIFORM && p->depth > 0) error(p, line, "uniforms must be global");
  if (t->base == B_SAMPLER && q != Q_UNIFORM) error(p, line, "a sampler must be a uniform");
}

/* Parses the declarators after the type: names, array sizes and
 * initializers. Gives the N_DECL nodes as a list. */
static glsl_node *parse_declarators(parser *p, int q, glsl_type t, int line0) {
  glsl_node *first = NULL, *tail = NULL;
  check_storage(p, q, &t, line0);
  do {
    glsl_token *name = peek(p);
    glsl_type vt = t;
    glsl_node *d, *init = NULL;
    glsl_symbol *s;
    int line = name->line, unsized = 0;
    if (!expect(p, TK_IDENT, "variable name")) return first;
    if (accept(p, TK_LBRACKET)) {
      if (t.array) error(p, line, "arrays of arrays are not in GLSL");
      if (peek(p)->kind == TK_RBRACKET) {
        /* GLSL 1.20: the initializer can give the size. */
        unsized = 1;
        vt.array = 1;
      } else {
        vt.array = parse_array_size(p);
        if (!vt.array) vt.array = 1;
      }
      expect(p, TK_RBRACKET, "]");
    }
    if (accept(p, TK_ASSIGN)) {
      init = parse_assign(p);
      if (unsized && init->type.array) vt.array = init->type.array;
      init = to_type(p, init, &vt);
      if (q == Q_ATTRIBUTE || q == Q_VARYING)
        error(p, line, "a %s cannot have an initializer", q == Q_ATTRIBUTE ? "attribute" : "varying");
      else if (q == Q_UNIFORM && (!init->is_const || vt.array || vt.base == B_SAMPLER || vt.base == B_STRUCT))
        error(p, line, "the initializer of uniform '%s' must be a constant value that is not an array", name->text);
      else if (init->type.base != B_ERROR && !glsl_same_type(&init->type, &vt))
        error(p, line, "the initializer of '%s' has the wrong type", name->text);
    } else if (q == Q_CONST) {
      error(p, line, "a constant needs an initializer");
    }
    if (unsized && !init) error(p, line, "an array needs a size");
    if (!check_name(p, name->text, line)) continue;
    {
      /* A name can be declared one time in a scope. */
      glsl_symbol *old = lookup(p, name->text);
      if (old && old->depth == p->depth && !p->prelude) {
        error(p, line, "'%s' is declared two times", name->text);
      }
    }
    s = add_symbol(p, name->text, SYM_VAR);
    if (!s) return first;
    s->type = vt;
    s->qual = q;
    s->interp = q == Q_VARYING ? p->interp : INTERP_SMOOTH;
    if (q == Q_CONST && init && init->is_const && glsl_same_type(&init->type, &vt)) {
      s->has_value = 1;
      s->value = init->value;
    }
    /* GLSL 1.20: the value of a uniform until the application sets it. */
    if (q == Q_UNIFORM && init && init->is_const && glsl_same_type(&init->type, &vt)) {
      s->init = init->value;
      init = NULL;
    }
    d = mk_node(p, N_DECL, line);
    d->sym = s;
    d->a = init;
    d->type = vt;
    if (tail)
      tail->next = d;
    else
      first = d;
    tail = d;
  } while (accept(p, TK_COMMA));
  return first;
}

/* Parses the parameters of a function after '(' up to ')'. */
static int parse_params(parser *p, glsl_param *params, int max) {
  int n = 0;
  if (accept(p, TK_RPAREN)) return 0;
  if (is_word(p, "void") && peek_at(p, 1)->kind == TK_RPAREN) {
    next(p);
    next(p);
    return 0;
  }
  do {
    int line = peek(p)->line, q = Q_IN, is_const = 0;
    glsl_type t;
    glsl_param prm;
    memset(&prm, 0, sizeof prm);
    if (is_word(p, "const")) {
      next(p);
      is_const = 1;
    }
    if (is_word(p, "in")) {
      next(p);
    } else if (is_word(p, "out")) {
      next(p);
      q = Q_OUT;
    } else if (is_word(p, "inout")) {
      next(p);
      q = Q_INOUT;
    }
    if (is_const && q != Q_IN) error(p, line, "'const' is only for 'in' parameters");
    t = parse_type(p);
    if (t.base == B_VOID) error(p, line, "a parameter cannot be void");
    if (peek(p)->kind == TK_IDENT) {
      glsl_token *name = next(p);
      prm.sym = (glsl_symbol *)glsl_alloc(p->a, sizeof *prm.sym);
      if (prm.sym) {
        prm.sym->name = name->text;
        prm.sym->kind = SYM_VAR;
        prm.sym->qual = Q_NONE;
        prm.sym->readonly = is_const;
        prm.sym->stage = p->u->stage;
      }
    }
    if (accept(p, TK_LBRACKET)) {
      t.array = parse_array_size(p);
      expect(p, TK_RBRACKET, "]");
    }
    if (prm.sym) prm.sym->type = t;
    prm.type = t;
    prm.qual = q;
    if (n < max) params[n] = prm;
    n++;
  } while (accept(p, TK_COMMA));
  expect(p, TK_RPAREN, ")");
  if (n > max) error(p, peek(p)->line, "too many parameters");
  return n < max ? n : max;
}

/* The names of the built-in functions and their numbers. */
static const struct {
  const char *name;
  int bf;
} builtin_names[] = {
    {"radians", BF_RADIANS}, {"degrees", BF_DEGREES}, {"sin", BF_SIN}, {"cos", BF_COS}, {"tan", BF_TAN},
    {"asin", BF_ASIN}, {"acos", BF_ACOS}, {"atan", BF_ATAN}, {"pow", BF_POW}, {"exp", BF_EXP},
    {"log", BF_LOG}, {"exp2", BF_EXP2}, {"log2", BF_LOG2}, {"sqrt", BF_SQRT},
    {"inversesqrt", BF_INVERSESQRT}, {"abs", BF_ABS}, {"sign", BF_SIGN}, {"floor", BF_FLOOR},
    {"ceil", BF_CEIL}, {"fract", BF_FRACT}, {"mod", BF_MOD}, {"min", BF_MIN}, {"max", BF_MAX},
    {"clamp", BF_CLAMP}, {"mix", BF_MIX}, {"step", BF_STEP}, {"smoothstep", BF_SMOOTHSTEP},
    {"length", BF_LENGTH}, {"distance", BF_DISTANCE}, {"dot", BF_DOT}, {"cross", BF_CROSS},
    {"normalize", BF_NORMALIZE}, {"ftransform", BF_FTRANSFORM}, {"faceforward", BF_FACEFORWARD},
    {"reflect", BF_REFLECT}, {"refract", BF_REFRACT}, {"matrixCompMult", BF_MATRIXCOMPMULT},
    {"lessThan", BF_LESSTHAN}, {"lessThanEqual", BF_LESSTHANEQUAL}, {"greaterThan", BF_GREATERTHAN},
    {"greaterThanEqual", BF_GREATERTHANEQUAL}, {"equal", BF_EQUAL}, {"notEqual", BF_NOTEQUAL},
    {"any", BF_ANY}, {"all", BF_ALL}, {"not", BF_NOT}, {"texture1D", BF_TEXTURE1D},
    {"texture1DProj", BF_TEXTURE1DPROJ}, {"texture1DLod", BF_TEXTURE1DLOD},
    {"texture1DProjLod", BF_TEXTURE1DPROJLOD}, {"texture2D", BF_TEXTURE2D},
    {"texture2DProj", BF_TEXTURE2DPROJ}, {"texture2DLod", BF_TEXTURE2DLOD},
    {"texture2DProjLod", BF_TEXTURE2DPROJLOD}, {"texture3D", BF_TEXTURE3D},
    {"texture3DProj", BF_TEXTURE3DPROJ}, {"texture3DLod", BF_TEXTURE3DLOD},
    {"texture3DProjLod", BF_TEXTURE3DPROJLOD}, {"textureCube", BF_TEXTURECUBE},
    {"textureCubeLod", BF_TEXTURECUBELOD}, {"shadow1D", BF_SHADOW1D}, {"shadow1DProj", BF_SHADOW1DPROJ},
    {"shadow1DLod", BF_SHADOW1DLOD}, {"shadow1DProjLod", BF_SHADOW1DPROJLOD}, {"shadow2D", BF_SHADOW2D},
    {"shadow2DProj", BF_SHADOW2DPROJ}, {"shadow2DLod", BF_SHADOW2DLOD},
    {"shadow2DProjLod", BF_SHADOW2DPROJLOD}, {"texture1DArray", BF_TEXTURE1DARRAY},
    {"texture1DArrayLod", BF_TEXTURE1DARRAYLOD}, {"texture2DArray", BF_TEXTURE2DARRAY},
    {"texture2DArrayLod", BF_TEXTURE2DARRAYLOD}, {"texture", BF_TEXTURE}, {"textureProj", BF_TEXTUREPROJ},
    {"textureLod", BF_TEXTURELOD}, {"textureProjLod", BF_TEXTUREPROJLOD}, {"texelFetch", BF_TEXELFETCH},
    {"textureOffset", BF_TEXTUREOFFSET}, {"textureProjOffset", BF_TEXTUREPROJOFFSET},
    {"textureLodOffset", BF_TEXTURELODOFFSET}, {"textureProjLodOffset", BF_TEXTUREPROJLODOFFSET},
    {"texelFetchOffset", BF_TEXELFETCHOFFSET}, {"textureGrad", BF_TEXTUREGRAD},
    {"textureProjGrad", BF_TEXTUREPROJGRAD}, {"textureGradOffset", BF_TEXTUREGRADOFFSET},
    {"textureProjGradOffset", BF_TEXTUREPROJGRADOFFSET},
    {"textureSize", BF_TEXTURESIZE}, {"sinh", BF_SINH}, {"cosh", BF_COSH}, {"tanh", BF_TANH},
    {"asinh", BF_ASINH}, {"acosh", BF_ACOSH}, {"atanh", BF_ATANH}, {"trunc", BF_TRUNC}, {"round", BF_ROUND},
    {"roundEven", BF_ROUNDEVEN}, {"isnan", BF_ISNAN}, {"isinf", BF_ISINF}, {"modf", BF_MODF}, {"dFdx", BF_DFDX}, {"dFdy", BF_DFDY}, {"fwidth", BF_FWIDTH},
    {"noise1", BF_NOISE1}, {"noise2", BF_NOISE2}, {"noise3", BF_NOISE3}, {"noise4", BF_NOISE4},
    {"transpose", BF_TRANSPOSE}, {"outerProduct", BF_OUTERPRODUCT},
};

/* Gives the BF_ number of a built-in function name, or 0. */
static int builtin_of(const char *name) {
  size_t i;
  for (i = 0; i < sizeof builtin_names / sizeof builtin_names[0]; i++)
    if (strcmp(builtin_names[i].name, name) == 0) return builtin_names[i].bf;
  return 0;
}

/* Parses a function prototype or definition after its return type and
 * name. */
static void parse_function(parser *p, glsl_type ret, const char *name, int line) {
  glsl_param params[32];
  glsl_type types[32];
  glsl_symbol *f = NULL, *s;
  const char *m;
  int n, i;
  if (p->depth > 0) error(p, line, "functions must be global");
  n = parse_params(p, params, 32);
  for (i = 0; i < n; i++) types[i] = params[i].type;
  m = mangle(p, name, types, n);
  if (ret.array) error(p, line, "a function cannot give an array");
  if (strcmp(name, "main") == 0 && (n != 0 || ret.base != B_VOID)) error(p, line, "main must be 'void main()'");
  /* Find an earlier declaration with the same parameters. */
  for (s = p->scope; s; s = s->next) {
    if (strcmp(s->name, name) != 0) continue;
    if (s->kind != SYM_FUNC) {
      if (s->depth == 0) error(p, line, "'%s' is declared two times", name);
      break;
    }
    if (strcmp(s->mangled, m) == 0) {
      f = s;
      break;
    }
  }
  if (f) {
    if (!glsl_same_type(&f->type, &ret)) error(p, line, "'%s' is declared again with another return type", name);
    for (i = 0; i < n; i++)
      if (f->params[i].qual != params[i].qual) error(p, line, "'%s' is declared again with other qualifiers", name);
    if (f->builtin && !p->prelude) {
      error(p, line, "built-in function %s cannot be declared again", m);
      f = NULL;
    }
  }
  if (!f) {
    if (!p->prelude && !check_name(p, name, line)) return;
    f = add_symbol(p, name, SYM_FUNC);
    if (!f) return;
    f->type = ret;
    f->nparams = n;
    f->params = (glsl_param *)glsl_alloc(p->a, (size_t)(n ? n : 1) * sizeof *f->params);
    if (f->params) memcpy(f->params, params, (size_t)n * sizeof *f->params);
    f->mangled = m;
    if (p->prelude) f->builtin = builtin_of(name);
  }
  if (accept(p, TK_SEMI)) return;
  if (peek(p)->kind != TK_LBRACE) {
    error(p, peek(p)->line, "'{' or ';' expected after the parameters");
    return;
  }
  if (f->body) {
    error(p, line, "function %s is defined two times", m);
  }
  {
    glsl_symbol *save = p->scope, *old_func = p->func;
    glsl_node *body;
    p->depth++;
    /* The parameters of this definition. */
    for (i = 0; i < n; i++) {
      f->params[i] = params[i];
      if (params[i].sym) {
        glsl_symbol *ps = params[i].sym;
        if (check_name(p, ps->name, line)) {
          ps->depth = p->depth;
          ps->next = p->scope;
          p->scope = ps;
        }
      }
    }
    p->func = f;
    body = parse_block(p, 0);
    p->func = old_func;
    p->scope = save;
    p->depth--;
    f->body = body;
  }
}

/* Parses a declaration or a function at the outer level, or a
 * declaration statement in a function. Gives the N_DECL list (or
 * NULL). */
static glsl_node *parse_declaration(parser *p) {
  int line = peek(p)->line, q;
  glsl_type t;
  static const char *const after_invariant[] = {"varying", "centroid", "out", "in", "flat", "smooth",
                                                "noperspective", NULL};
  if (is_word(p, "invariant") && peek_at(p, 1)->kind == TK_IDENT &&
      !basic_type(peek_at(p, 1)->text, p->u->version).rows && !in_list(after_invariant, peek_at(p, 1)->text)) {
    /* GLSL 1.20: "invariant name, ...;" for varyings that are declared.
     * It changes nothing (see parse_qualifier). */
    next(p);
    do {
      glsl_token *name = peek(p);
      glsl_symbol *s;
      if (!expect(p, TK_IDENT, "name")) break;
      s = lookup(p, name->text);
      if (p->depth > 0 || !s || s->kind != SYM_VAR || (s->qual != Q_VARYING && !s->builtin))
        error(p, name->line, "'invariant' needs a varying at the outer level, not '%s'", name->text);
    } while (accept(p, TK_COMMA));
    expect(p, TK_SEMI, ";");
    return NULL;
  }
  if ((p->es || p->u->version >= 130) && is_word(p, "precision")) {
    /* GLSL ES and GLSL 1.30: "precision highp float;" sets the default
     * precision of a type, which changes nothing. */
    next(p);
    if (!at_precision(p)) error(p, line, "'precision' needs lowp, mediump or highp");
    t = parse_type(p);
    if (t.base != B_ERROR && !is_scalar(&t, B_FLOAT) && !is_scalar(&t, B_INT) && !is_scalar(&t, B_UINT) &&
        t.base != B_SAMPLER)
      error(p, line, "a precision is only for float, int and the samplers");
    expect(p, TK_SEMI, ";");
    return NULL;
  }
  q = parse_qualifier(p);
  t = parse_type(p);
  if (t.base == B_ERROR) {
    /* Go to the next ';' to find more errors. */
    while (peek(p)->kind != TK_SEMI && peek(p)->kind != TK_EOF) next(p);
    accept(p, TK_SEMI);
    return NULL;
  }
  if (accept(p, TK_SEMI)) {
    /* "struct S { ... };" or a type with no name. */
    if (t.base != B_STRUCT) error(p, line, "a declaration needs a name");
    return NULL;
  }
  if (peek(p)->kind == TK_IDENT && peek_at(p, 1)->kind == TK_LPAREN) {
    glsl_token *name = next(p);
    next(p);
    if (q != Q_NONE) error(p, line, "a function cannot have a qualifier");
    parse_function(p, t, name->text, line);
    return NULL;
  }
  {
    glsl_node *d = parse_declarators(p, q, t, line);
    expect(p, TK_SEMI, ";");
    return d;
  }
}

/* ---- Statements ---- */

/* Parses a block of statements in braces. With new_scope, the block
 * has its own scope. */
static glsl_node *parse_block(parser *p, int new_scope) {
  glsl_node *b = mk_node(p, N_BLOCK, peek(p)->line), *tail = NULL;
  glsl_symbol *save = p->scope;
  expect(p, TK_LBRACE, "{");
  if (new_scope) p->depth++;
  while (peek(p)->kind != TK_RBRACE && peek(p)->kind != TK_EOF) append_statement(b, &tail, parse_statement(p));
  expect(p, TK_RBRACE, "}");
  if (new_scope) {
    p->depth--;
    p->scope = save;
  }
  return b;
}

/* Tells if the statement starts a declaration. */
static int at_declaration(parser *p) {
  if (at_qualifier(p) || at_precision(p) || ((p->es || p->u->version >= 130) && is_word(p, "precision"))) return 1;
  if (!at_type(p)) return 0;
  if (is_word(p, "struct")) return 1;
  /* "vec4(...)" is a constructor; "vec4 v" and "S s" are declarations. */
  return peek_at(p, 1)->kind == TK_IDENT || peek_at(p, 1)->kind == TK_LBRACKET;
}

/* Parses the condition of if, while or for: a bool expression. */
static glsl_node *parse_condition(parser *p) {
  int line = peek(p)->line;
  glsl_node *c;
  if (at_type(p) && peek_at(p, 1)->kind == TK_IDENT && peek_at(p, 2)->kind == TK_ASSIGN) {
    /* "while (bool b = x)": a declaration with a value. */
    glsl_type t = parse_type(p);
    glsl_node *d = parse_declarators(p, Q_NONE, t, line), *seq;
    if (!d) return mk_const(p, line, err_type(), NULL);
    seq = mk_node(p, N_SEQ, line);
    seq->a = d;
    seq->b = var_node(p, d->sym, line);
    seq->type = d->sym->type;
    c = seq;
  } else {
    c = parse_expr(p);
  }
  if (c->type.base != B_ERROR && !is_scalar(&c->type, B_BOOL)) error(p, line, "a condition must be a bool");
  return c;
}

/* Adds statement s (and the declarations that follow it in its list)
 * to block b after *tail. */
static void append_statement(glsl_node *b, glsl_node **tail, glsl_node *s) {
  while (s) {
    glsl_node *nx = s->next;
    s->next = NULL;
    if (*tail)
      (*tail)->next = s;
    else
      b->list = s;
    *tail = s;
    if (s->kind != N_DECL) break;
    s = nx;
  }
}

/* GLSL 1.30: parses "switch (a) { ... }" after the word switch. The
 * block has the statements and the N_CASE labels in order. */
static glsl_node *parse_switch(parser *p) {
  int line = next(p)->line, base = B_ERROR;
  glsl_symbol *save = p->scope;
  glsl_node *n = mk_node(p, N_SWITCH, line), *body, *tail = NULL, *x;
  expect(p, TK_LPAREN, "(");
  n->a = parse_expr(p);
  expect(p, TK_RPAREN, ")");
  if (is_scalar(&n->a->type, B_INT) || is_scalar(&n->a->type, B_UINT))
    base = n->a->type.base;
  else if (n->a->type.base != B_ERROR)
    error(p, line, "the value of a switch must be an int or a uint");
  body = mk_node(p, N_BLOCK, peek(p)->line);
  expect(p, TK_LBRACE, "{");
  p->depth++;
  p->switches++;
  while (peek(p)->kind != TK_RBRACE && peek(p)->kind != TK_EOF) {
    glsl_node *s;
    int sline = peek(p)->line;
    if (is_word(p, "case") || is_word(p, "default")) {
      int dflt = is_word(p, "default");
      next(p);
      s = mk_node(p, N_CASE, sline);
      if (!dflt) {
        s->a = parse_cond(p);
        if (s->a->type.base != B_ERROR && (!s->a->is_const || !is_scalar(&s->a->type, s->a->type.base) ||
                                           (base != B_ERROR && s->a->type.base != base)))
          error(p, sline, "a case label must be a constant of the type of the switch");
      }
      expect(p, TK_COLON, ":");
      /* Each value and default one time. */
      for (x = body->list; x; x = x->next)
        if (x->kind == N_CASE && ((!x->a && !s->a) || (x->a && s->a && x->a->is_const && s->a->is_const &&
                                                       cbits(x->a, 0) == cbits(s->a, 0))))
          error(p, sline, dflt ? "two default labels in a switch" : "two case labels with the same value");
    } else {
      if (!tail) error(p, sline, "a statement of a switch must come after a case label");
      s = parse_statement(p);
    }
    append_statement(body, &tail, s);
  }
  expect(p, TK_RBRACE, "}");
  p->switches--;
  p->depth--;
  p->scope = save;
  n->b = body;
  return n;
}

/* Parses a statement. */
static glsl_node *parse_statement(parser *p) {
  glsl_token *t = peek(p);
  int line = t->line;
  glsl_node *n;
  if (t->kind == TK_LBRACE) return parse_block(p, 1);
  if (t->kind == TK_SEMI) {
    next(p);
    return mk_node(p, N_EMPTY, line);
  }
  if (t->kind == TK_IDENT) {
    if (is_word(p, "if")) {
      glsl_symbol *save = p->scope;
      next(p);
      n = mk_node(p, N_IF, line);
      expect(p, TK_LPAREN, "(");
      n->a = parse_condition(p);
      expect(p, TK_RPAREN, ")");
      p->depth++;
      n->b = parse_statement(p);
      p->scope = save;
      if (is_word(p, "else")) {
        next(p);
        n->c = parse_statement(p);
        p->scope = save;
      }
      p->depth--;
      return n;
    }
    if (is_word(p, "while")) {
      glsl_symbol *save = p->scope;
      next(p);
      n = mk_node(p, N_WHILE, line);
      expect(p, TK_LPAREN, "(");
      p->depth++;
      n->a = parse_condition(p);
      expect(p, TK_RPAREN, ")");
      p->loops++;
      n->b = parse_statement(p);
      p->loops--;
      p->depth--;
      p->scope = save;
      return n;
    }
    if (is_word(p, "do")) {
      next(p);
      n = mk_node(p, N_DO, line);
      p->loops++;
      p->depth++;
      n->b = parse_statement(p);
      p->depth--;
      p->loops--;
      if (!is_word(p, "while")) error(p, peek(p)->line, "'while' expected after 'do'");
      next(p);
      expect(p, TK_LPAREN, "(");
      n->a = parse_expr(p);
      if (n->a->type.base != B_ERROR && !is_scalar(&n->a->type, B_BOOL)) error(p, line, "a condition must be a bool");
      expect(p, TK_RPAREN, ")");
      expect(p, TK_SEMI, ";");
      return n;
    }
    if (is_word(p, "for")) {
      glsl_symbol *save = p->scope;
      next(p);
      n = mk_node(p, N_FOR, line);
      expect(p, TK_LPAREN, "(");
      p->depth++;
      if (at_declaration(p)) {
        glsl_node *d = parse_declaration(p);
        glsl_node *blk = mk_node(p, N_BLOCK, line);
        blk->list = d;
        n->c = blk;
      } else {
        if (peek(p)->kind != TK_SEMI) {
          glsl_node *e = mk_node(p, N_EXPR, line);
          e->a = parse_expr(p);
          n->c = e;
        }
        expect(p, TK_SEMI, ";");
      }
      if (peek(p)->kind != TK_SEMI) n->a = parse_condition(p);
      expect(p, TK_SEMI, ";");
      if (peek(p)->kind != TK_RPAREN) n->d = parse_expr(p);
      expect(p, TK_RPAREN, ")");
      p->loops++;
      n->b = parse_statement(p);
      p->loops--;
      p->depth--;
      p->scope = save;
      return n;
    }
    if (p->u->version >= 130 && is_word(p, "switch")) return parse_switch(p);
    if (is_word(p, "case") || is_word(p, "default")) {
      if (p->u->version >= 130) error(p, line, "'%s' must be in the block of a switch", t->text);
    }
    if (is_word(p, "break") || is_word(p, "continue")) {
      int brk = t->text[0] == 'b';
      next(p);
      if (!p->loops && !(brk && p->switches))
        error(p, line, brk ? "'break' must be in a loop or a switch" : "'continue' must be in a loop");
      expect(p, TK_SEMI, ";");
      return mk_node(p, brk ? N_BREAK : N_CONTINUE, line);
    }
    if (is_word(p, "discard")) {
      next(p);
      if (p->u->stage != 1) error(p, line, "'discard' is for fragment shaders");
      expect(p, TK_SEMI, ";");
      return mk_node(p, N_DISCARD, line);
    }
    if (is_word(p, "return")) {
      next(p);
      n = mk_node(p, N_RETURN, line);
      if (peek(p)->kind != TK_SEMI) n->a = parse_expr(p);
      expect(p, TK_SEMI, ";");
      if (p->func) {
        glsl_type r = p->func->type;
        n->a = to_type(p, n->a, &r);
        if (n->a && n->a->type.base != B_ERROR) {
          if (r.base == B_VOID)
            error(p, line, "a void function cannot give a value");
          else if (!glsl_same_type(&n->a->type, &r))
            error(p, line, "the value of 'return' has the wrong type");
        } else if (!n->a && r.base != B_VOID) {
          error(p, line, "'return' needs a value");
        }
      }
      return n;
    }
    if (is_word(p, "else")) {
      error(p, line, "'else' with no 'if'");
      next(p);
      return mk_node(p, N_EMPTY, line);
    }
    if (at_declaration(p)) {
      glsl_node *d = parse_declaration(p);
      return d ? d : mk_node(p, N_EMPTY, line);
    }
  }
  n = mk_node(p, N_EXPR, line);
  n->a = parse_expr(p);
  expect(p, TK_SEMI, ";");
  return n;
}

/* Parses the outer level of a shader. */
static void parse_unit(parser *p) {
  while (peek(p)->kind != TK_EOF) {
    int before = p->pos;
    glsl_node *d = parse_declaration(p);
    while (d) {
      glsl_node *nx = d->next;
      d->next = NULL;
      d->sym->global = 1;
      if (!p->prelude) {
        if (p->inits_tail)
          p->inits_tail->next = d;
        else
          p->u->inits = d;
        p->inits_tail = d;
      }
      d = nx;
    }
    if (p->pos == before) next(p); /* no progress: go past the token */
  }
}

/* ---- The prelude ---- */

/* Adds the prototypes of the built-in functions to b. */
static void builtin_protos(sgl_strbuf *b, int stage, int version) {
  static const char *const gen[] = {"float", "vec2", "vec3", "vec4"};
  static const char *const unary[] = {"radians", "degrees", "sin", "cos", "tan", "asin", "acos", "atan",
                                      "exp", "log", "exp2", "log2", "sqrt", "inversesqrt", "abs", "sign",
                                      "floor", "ceil", "fract", "normalize", NULL};
  int i, k;
  for (i = 0; i < 4; i++) {
    const char *g = gen[i];
    for (k = 0; unary[k]; k++) sgl_strbuf_printf(b, "%s %s(%s);", g, unary[k], g);
    sgl_strbuf_printf(b, "%s atan(%s,%s);%s pow(%s,%s);", g, g, g, g, g, g);
    sgl_strbuf_printf(b, "%s mod(%s,%s);%s min(%s,%s);%s max(%s,%s);", g, g, g, g, g, g, g, g, g);
    sgl_strbuf_printf(b, "%s clamp(%s,%s,%s);%s mix(%s,%s,%s);", g, g, g, g, g, g, g, g);
    sgl_strbuf_printf(b, "%s step(%s,%s);%s smoothstep(%s,%s,%s);", g, g, g, g, g, g, g);
    sgl_strbuf_printf(b, "float length(%s);float distance(%s,%s);float dot(%s,%s);", g, g, g, g, g);
    sgl_strbuf_printf(b, "%s faceforward(%s,%s,%s);%s reflect(%s,%s);%s refract(%s,%s,float);", g, g, g, g, g,
                      g, g, g, g, g);
    sgl_strbuf_printf(b, "float noise1(%s);vec2 noise2(%s);vec3 noise3(%s);vec4 noise4(%s);", g, g, g, g);
    if (stage == 1) sgl_strbuf_printf(b, "%s dFdx(%s);%s dFdy(%s);%s fwidth(%s);", g, g, g, g, g, g);
    if (i > 0) {
      sgl_strbuf_printf(b, "%s mod(%s,float);%s min(%s,float);%s max(%s,float);", g, g, g, g, g, g);
      sgl_strbuf_printf(b, "%s clamp(%s,float,float);%s mix(%s,%s,float);", g, g, g, g, g);
      sgl_strbuf_printf(b, "%s step(float,%s);%s smoothstep(float,float,%s);", g, g, g, g);
    }
  }
  sgl_strbuf_printf(b, "vec3 cross(vec3,vec3);");
  if (stage == 0) sgl_strbuf_printf(b, "vec4 ftransform();");
  /* The matrix functions of all the shapes (GLSL 1.20 for the matrices
   * that are not square). matCxR has C columns of R rows. */
  for (i = 2; i <= 4; i++)
    for (k = 2; k <= 4; k++) {
      sgl_strbuf_printf(b, "mat%dx%d matrixCompMult(mat%dx%d,mat%dx%d);", i, k, i, k, i, k);
      sgl_strbuf_printf(b, "mat%dx%d transpose(mat%dx%d);", k, i, i, k);
      sgl_strbuf_printf(b, "mat%dx%d outerProduct(vec%d,vec%d);", i, k, k, i);
    }
  for (i = 2; i <= 4; i++) {
    sgl_strbuf_printf(b, "bvec%d lessThan(vec%d,vec%d);bvec%d lessThan(ivec%d,ivec%d);", i, i, i, i, i, i);
    sgl_strbuf_printf(b, "bvec%d lessThanEqual(vec%d,vec%d);bvec%d lessThanEqual(ivec%d,ivec%d);", i, i, i, i, i, i);
    sgl_strbuf_printf(b, "bvec%d greaterThan(vec%d,vec%d);bvec%d greaterThan(ivec%d,ivec%d);", i, i, i, i, i, i);
    sgl_strbuf_printf(b, "bvec%d greaterThanEqual(vec%d,vec%d);bvec%d greaterThanEqual(ivec%d,ivec%d);", i, i, i,
                      i, i, i);
    sgl_strbuf_printf(b, "bvec%d equal(vec%d,vec%d);bvec%d equal(ivec%d,ivec%d);bvec%d equal(bvec%d,bvec%d);", i,
                      i, i, i, i, i, i, i, i);
    sgl_strbuf_printf(b,
                      "bvec%d notEqual(vec%d,vec%d);bvec%d notEqual(ivec%d,ivec%d);bvec%d notEqual(bvec%d,bvec%d);",
                      i, i, i, i, i, i, i, i, i);
    sgl_strbuf_printf(b, "bool any(bvec%d);bool all(bvec%d);bvec%d not(bvec%d);", i, i, i, i);
  }
  {
    /* The texture functions: the plain form, the bias (fragment) and the
     * level of detail (vertex, and fragment as in
     * GL_ARB_shader_texture_lod). */
    static const struct {
      const char *name, *sampler, *coord;
    } tex[] = {
        {"texture1D", "sampler1D", "float"}, {"texture1DProj", "sampler1D", "vec2"},
        {"texture1DProj", "sampler1D", "vec4"}, {"texture2D", "sampler2D", "vec2"},
        {"texture2DProj", "sampler2D", "vec3"}, {"texture2DProj", "sampler2D", "vec4"},
        {"texture3D", "sampler3D", "vec3"}, {"texture3DProj", "sampler3D", "vec4"},
        {"textureCube", "samplerCube", "vec3"}, {"shadow1D", "sampler1DShadow", "vec3"},
        {"shadow1DProj", "sampler1DShadow", "vec4"}, {"shadow2D", "sampler2DShadow", "vec3"},
        {"shadow2DProj", "sampler2DShadow", "vec4"},
        /* GL_EXT_texture_array: the last coordinate is the layer. */
        {"texture1DArray", "sampler1DArray", "vec2"}, {"texture2DArray", "sampler2DArray", "vec3"},
    };
    size_t t;
    for (t = 0; t < sizeof tex / sizeof tex[0]; t++) {
      const char *name = tex[t].name;
      size_t len = strlen(name);
      int proj = len > 4 && strcmp(name + len - 4, "Proj") == 0;
      sgl_strbuf_printf(b, "vec4 %s(%s,%s);", name, tex[t].sampler, tex[t].coord);
      if (stage == 1) sgl_strbuf_printf(b, "vec4 %s(%s,%s,float);", name, tex[t].sampler, tex[t].coord);
      {
        if (proj)
          sgl_strbuf_printf(b, "vec4 %.*sProjLod(%s,%s,float);", (int)(len - 4), name, tex[t].sampler, tex[t].coord);
        else
          sgl_strbuf_printf(b, "vec4 %sLod(%s,%s,float);", name, tex[t].sampler, tex[t].coord);
      }
    }
  }
}

/* GLSL 1.30: adds the prototypes of the new built-in functions to b:
 * the hyperbolic and rounding functions, isnan, isinf and modf, the int
 * and uint forms of abs, sign, min, max and clamp, mix with a bool
 * selector and the uvec comparisons. */
static void builtin130_protos(sgl_strbuf *b) {
  static const char *const gen[] = {"float", "vec2", "vec3", "vec4"}, *const gi[] = {"int", "ivec2", "ivec3", "ivec4"},
                           *const gu[] = {"uint", "uvec2", "uvec3", "uvec4"},
                           *const gb[] = {"bool", "bvec2", "bvec3", "bvec4"};
  static const char *const unary[] = {"sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "trunc", "round",
                                      "roundEven", NULL};
  static const char *const cmp[] = {"lessThan", "lessThanEqual", "greaterThan", "greaterThanEqual", "equal",
                                    "notEqual", NULL};
  int i, k;
  for (i = 0; i < 4; i++) {
    const char *g = gen[i], *n = gi[i], *u = gu[i], *bo = gb[i];
    for (k = 0; unary[k]; k++) sgl_strbuf_printf(b, "%s %s(%s);", g, unary[k], g);
    sgl_strbuf_printf(b, "%s isnan(%s);%s isinf(%s);%s modf(%s,out %s);", bo, g, bo, g, g, g, g);
    sgl_strbuf_printf(b, "%s mix(%s,%s,%s);", g, g, g, bo);
    sgl_strbuf_printf(b, "%s abs(%s);%s sign(%s);", n, n, n, n);
    sgl_strbuf_printf(b, "%s min(%s,%s);%s max(%s,%s);%s clamp(%s,%s,%s);", n, n, n, n, n, n, n, n, n, n);
    sgl_strbuf_printf(b, "%s min(%s,%s);%s max(%s,%s);%s clamp(%s,%s,%s);", u, u, u, u, u, u, u, u, u, u);
    if (i > 0) {
      sgl_strbuf_printf(b, "%s min(%s,int);%s max(%s,int);%s clamp(%s,int,int);", n, n, n, n, n, n);
      sgl_strbuf_printf(b, "%s min(%s,uint);%s max(%s,uint);%s clamp(%s,uint,uint);", u, u, u, u, u, u);
      for (k = 0; cmp[k]; k++) sgl_strbuf_printf(b, "%s %s(%s,%s);", bo, cmp[k], u, u);
    }
  }
}

/* GLSL 1.30: adds the prototypes of the texture functions of all the
 * samplers to b (bias forms in the fragment stage only). */
static void texture130_protos(sgl_strbuf *b, int stage) {
  /* Each sampler: its name, the coordinates, the coordinates of the
   * projective forms ("" for none, else one or two types), the texel
   * coordinates of texelFetch ("" for none), the size type, the type of
   * the derivatives of textureGrad and the type of the offsets ("" for
   * none). A shadow sampler (shadow 1 or more) gives a float and has no
   * isampler or usampler form. The shadow samplers of cube maps and
   * arrays (shadow 2) have no textureLod of a cube map; shadow 3 (a 2D
   * array) has only texture, textureGrad, textureGradOffset and
   * textureSize. */
  static const struct {
    const char *name, *coord, *proj1, *proj2, *fetch, *size, *grad, *off;
    int shadow;
  } s[] = {
      {"sampler1D", "float", "vec2", "vec4", "int", "int", "float", "int", 0},
      {"sampler2D", "vec2", "vec3", "vec4", "ivec2", "ivec2", "vec2", "ivec2", 0},
      {"sampler3D", "vec3", "vec4", "", "ivec3", "ivec3", "vec3", "ivec3", 0},
      {"samplerCube", "vec3", "", "", "", "ivec2", "vec3", "", 0},
      {"sampler1DArray", "vec2", "", "", "ivec2", "ivec2", "float", "int", 0},
      {"sampler2DArray", "vec3", "", "", "ivec3", "ivec3", "vec2", "ivec2", 0},
      {"sampler1DShadow", "vec3", "vec4", "", "", "int", "float", "int", 1},
      {"sampler2DShadow", "vec3", "vec4", "", "", "ivec2", "vec2", "ivec2", 1},
      {"samplerCubeShadow", "vec4", "", "", "", "ivec2", "vec3", "", 2},
      {"sampler1DArrayShadow", "vec3", "", "", "", "ivec2", "float", "int", 2},
      {"sampler2DArrayShadow", "vec4", "", "", "", "ivec3", "vec2", "ivec2", 3},
  };
  static const char *const prefix[3] = {"", "i", "u"};
  size_t i, k;
  int pr;
  for (i = 0; i < sizeof s / sizeof s[0]; i++)
    for (pr = 0; pr < (s[i].shadow ? 1 : 3); pr++) {
      const char *g = prefix[pr], *proj[2], *d = s[i].grad, *o = s[i].off;
      char ret[8], smp[24];
      int all = s[i].shadow < 3, lod = all && strcmp(s[i].name, "samplerCubeShadow") != 0;
      /* The return type and the sampler type of this form. */
      snprintf(ret, sizeof ret, "%s", s[i].shadow ? "float" : pr == 1 ? "ivec4" : pr == 2 ? "uvec4" : "vec4");
      snprintf(smp, sizeof smp, "%s%s", g, s[i].name);
      proj[0] = s[i].proj1;
      proj[1] = s[i].proj2;
      sgl_strbuf_printf(b, "%s texture(%s,%s);", ret, smp, s[i].coord);
      sgl_strbuf_printf(b, "%s textureGrad(%s,%s,%s,%s);", ret, smp, s[i].coord, d, d);
      sgl_strbuf_printf(b, "%s textureSize(%s,int);", s[i].size, smp);
      if (lod) sgl_strbuf_printf(b, "%s textureLod(%s,%s,float);", ret, smp, s[i].coord);
      if (stage == 1 && all) sgl_strbuf_printf(b, "%s texture(%s,%s,float);", ret, smp, s[i].coord);
      if (*s[i].fetch) sgl_strbuf_printf(b, "%s texelFetch(%s,%s,int);", ret, smp, s[i].fetch);
      if (*o) sgl_strbuf_printf(b, "%s textureGradOffset(%s,%s,%s,%s,%s);", ret, smp, s[i].coord, d, d, o);
      if (*o && all) {
        sgl_strbuf_printf(b, "%s textureOffset(%s,%s,%s);", ret, smp, s[i].coord, o);
        sgl_strbuf_printf(b, "%s textureLodOffset(%s,%s,float,%s);", ret, smp, s[i].coord, o);
        if (stage == 1) sgl_strbuf_printf(b, "%s textureOffset(%s,%s,%s,float);", ret, smp, s[i].coord, o);
        if (*s[i].fetch) sgl_strbuf_printf(b, "%s texelFetchOffset(%s,%s,int,%s);", ret, smp, s[i].fetch, o);
      }
      for (k = 0; k < 2; k++) {
        if (!*proj[k]) continue;
        sgl_strbuf_printf(b, "%s textureProj(%s,%s);", ret, smp, proj[k]);
        sgl_strbuf_printf(b, "%s textureProjLod(%s,%s,float);", ret, smp, proj[k]);
        sgl_strbuf_printf(b, "%s textureProjGrad(%s,%s,%s,%s);", ret, smp, proj[k], d, d);
        if (stage == 1) sgl_strbuf_printf(b, "%s textureProj(%s,%s,float);", ret, smp, proj[k]);
        if (*o) {
          sgl_strbuf_printf(b, "%s textureProjOffset(%s,%s,%s);", ret, smp, proj[k], o);
          sgl_strbuf_printf(b, "%s textureProjLodOffset(%s,%s,float,%s);", ret, smp, proj[k], o);
          sgl_strbuf_printf(b, "%s textureProjGradOffset(%s,%s,%s,%s,%s);", ret, smp, proj[k], d, d, o);
          if (stage == 1) sgl_strbuf_printf(b, "%s textureProjOffset(%s,%s,%s,float);", ret, smp, proj[k], o);
        }
      }
    }
}

/* Makes the text of the prelude of stage. */
static void prelude_text(sgl_strbuf *b, int stage, int version) {
  int units = SGL_MAX_TEXTURE_UNITS;
  sgl_strbuf_printf(b,
                    "const int gl_MaxLights=%d;const int gl_MaxClipPlanes=%d;const int gl_MaxTextureUnits=%d;"
                    "const int gl_MaxTextureCoords=%d;const int gl_MaxVertexAttribs=%d;"
                    "const int gl_MaxVertexUniformComponents=%d;const int gl_MaxVaryingFloats=%d;"
                    "const int gl_MaxVertexTextureImageUnits=%d;const int gl_MaxCombinedTextureImageUnits=%d;"
                    "const int gl_MaxTextureImageUnits=%d;const int gl_MaxFragmentUniformComponents=%d;"
                    "const int gl_MaxDrawBuffers=%d;"
                    /* GLSL ES 1.00 gives the limits in vectors. */
                    "const int gl_MaxVertexUniformVectors=%d;const int gl_MaxFragmentUniformVectors=%d;"
                    "const int gl_MaxVaryingVectors=%d;",
                    SGL_MAX_LIGHTS, SGL_MAX_CLIP_PLANES, units, units, SGL_MAX_VERTEX_ATTRIBS,
                    SGL_MAX_GLSL_UNIFORMS * 4, SGL_MAX_VARYINGS * 4, units, units, units, SGL_MAX_GLSL_UNIFORMS * 4,
                    SGL_MAX_DRAW_BUFFERS, SGL_MAX_GLSL_UNIFORMS, SGL_MAX_GLSL_UNIFORMS, SGL_MAX_VARYINGS);
  sgl_strbuf_printf(b,
                    "uniform mat4 gl_ModelViewMatrix;uniform mat4 gl_ProjectionMatrix;"
                    "uniform mat4 gl_ModelViewProjectionMatrix;uniform mat4 gl_TextureMatrix[gl_MaxTextureCoords];"
                    "uniform mat4 gl_ModelViewMatrixInverse;uniform mat4 gl_ProjectionMatrixInverse;"
                    "uniform mat4 gl_ModelViewProjectionMatrixInverse;"
                    "uniform mat4 gl_TextureMatrixInverse[gl_MaxTextureCoords];"
                    "uniform mat4 gl_ModelViewMatrixTranspose;uniform mat4 gl_ProjectionMatrixTranspose;"
                    "uniform mat4 gl_ModelViewProjectionMatrixTranspose;"
                    "uniform mat4 gl_TextureMatrixTranspose[gl_MaxTextureCoords];"
                    "uniform mat4 gl_ModelViewMatrixInverseTranspose;uniform mat4 gl_ProjectionMatrixInverseTranspose;"
                    "uniform mat4 gl_ModelViewProjectionMatrixInverseTranspose;"
                    "uniform mat4 gl_TextureMatrixInverseTranspose[gl_MaxTextureCoords];"
                    "uniform mat3 gl_NormalMatrix;uniform float gl_NormalScale;"
                    "struct gl_DepthRangeParameters{float near;float far;float diff;};"
                    "uniform gl_DepthRangeParameters gl_DepthRange;"
                    "uniform vec4 gl_ClipPlane[gl_MaxClipPlanes];"
                    "struct gl_PointParameters{float size;float sizeMin;float sizeMax;float fadeThresholdSize;"
                    "float distanceConstantAttenuation;float distanceLinearAttenuation;"
                    "float distanceQuadraticAttenuation;};"
                    "uniform gl_PointParameters gl_Point;"
                    "struct gl_MaterialParameters{vec4 emission;vec4 ambient;vec4 diffuse;vec4 specular;"
                    "float shininess;};"
                    "uniform gl_MaterialParameters gl_FrontMaterial;uniform gl_MaterialParameters gl_BackMaterial;"
                    "struct gl_LightSourceParameters{vec4 ambient;vec4 diffuse;vec4 specular;vec4 position;"
                    "vec4 halfVector;vec3 spotDirection;float spotExponent;float spotCutoff;float spotCosCutoff;"
                    "float constantAttenuation;float linearAttenuation;float quadraticAttenuation;};"
                    "uniform gl_LightSourceParameters gl_LightSource[gl_MaxLights];"
                    "struct gl_LightModelParameters{vec4 ambient;};"
                    "uniform gl_LightModelParameters gl_LightModel;"
                    "struct gl_LightModelProducts{vec4 sceneColor;};"
                    "uniform gl_LightModelProducts gl_FrontLightModelProduct;"
                    "uniform gl_LightModelProducts gl_BackLightModelProduct;"
                    "struct gl_LightProducts{vec4 ambient;vec4 diffuse;vec4 specular;};"
                    "uniform gl_LightProducts gl_FrontLightProduct[gl_MaxLights];"
                    "uniform gl_LightProducts gl_BackLightProduct[gl_MaxLights];"
                    "uniform vec4 gl_TextureEnvColor[gl_MaxTextureUnits];"
                    "uniform vec4 gl_EyePlaneS[gl_MaxTextureCoords];uniform vec4 gl_EyePlaneT[gl_MaxTextureCoords];"
                    "uniform vec4 gl_EyePlaneR[gl_MaxTextureCoords];uniform vec4 gl_EyePlaneQ[gl_MaxTextureCoords];"
                    "uniform vec4 gl_ObjectPlaneS[gl_MaxTextureCoords];"
                    "uniform vec4 gl_ObjectPlaneT[gl_MaxTextureCoords];"
                    "uniform vec4 gl_ObjectPlaneR[gl_MaxTextureCoords];"
                    "uniform vec4 gl_ObjectPlaneQ[gl_MaxTextureCoords];"
                    "struct gl_FogParameters{vec4 color;float density;float start;float end;float scale;};"
                    "uniform gl_FogParameters gl_Fog;");
  if (stage == 0) {
    sgl_strbuf_printf(b,
                      "vec4 gl_Position;float gl_PointSize;vec4 gl_ClipVertex;"
                      "attribute vec4 gl_Color;attribute vec4 gl_SecondaryColor;attribute vec3 gl_Normal;"
                      "attribute vec4 gl_Vertex;attribute vec4 gl_MultiTexCoord0;attribute vec4 gl_MultiTexCoord1;"
                      "attribute vec4 gl_MultiTexCoord2;attribute vec4 gl_MultiTexCoord3;"
                      "attribute vec4 gl_MultiTexCoord4;attribute vec4 gl_MultiTexCoord5;"
                      "attribute vec4 gl_MultiTexCoord6;attribute vec4 gl_MultiTexCoord7;"
                      "attribute float gl_FogCoord;"
                      "varying vec4 gl_FrontColor;varying vec4 gl_BackColor;varying vec4 gl_FrontSecondaryColor;"
                      "varying vec4 gl_BackSecondaryColor;varying vec4 gl_TexCoord[gl_MaxTextureCoords];"
                      "varying float gl_FogFragCoord;");
  } else {
    sgl_strbuf_printf(b,
                      "varying vec4 gl_FragCoord;varying bool gl_FrontFacing;vec4 gl_FragColor;"
                      "vec4 gl_FragData[gl_MaxDrawBuffers];float gl_FragDepth;"
                      "varying vec4 gl_Color;varying vec4 gl_SecondaryColor;"
                      "varying vec4 gl_TexCoord[gl_MaxTextureCoords];varying float gl_FogFragCoord;"
                      "varying vec2 gl_PointCoord;");
  }
  if (version >= 130) sgl_strbuf_printf(b, "const int gl_MaxClipDistances=%d;", SGL_MAX_CLIP_PLANES);
  if (version >= 130 && stage == 0)
    sgl_strbuf_printf(b, "attribute int gl_VertexID;float gl_ClipDistance[gl_MaxClipDistances];");
  builtin_protos(b, stage, version);
  if (version >= 130) {
    builtin130_protos(b);
    texture130_protos(b, stage);
  }
}

/* The built-in variables and their numbers. */
static const struct {
  const char *name;
  int bv;
} builtin_vars[] = {
    {"gl_Position", BV_POSITION}, {"gl_PointSize", BV_POINTSIZE}, {"gl_ClipVertex", BV_CLIPVERTEX},
    {"gl_VertexID", BV_VERTEXID}, {"gl_ClipDistance", BV_CLIPDISTANCE},
    {"gl_Vertex", BV_VERTEX}, {"gl_Normal", BV_NORMAL}, {"gl_FogCoord", BV_FOGCOORD},
    {"gl_MultiTexCoord0", BV_MULTITEXCOORD0}, {"gl_MultiTexCoord1", BV_MULTITEXCOORD0 + 1},
    {"gl_MultiTexCoord2", BV_MULTITEXCOORD0 + 2}, {"gl_MultiTexCoord3", BV_MULTITEXCOORD0 + 3},
    {"gl_MultiTexCoord4", BV_MULTITEXCOORD0 + 4}, {"gl_MultiTexCoord5", BV_MULTITEXCOORD0 + 5},
    {"gl_MultiTexCoord6", BV_MULTITEXCOORD0 + 6}, {"gl_MultiTexCoord7", BV_MULTITEXCOORD0 + 7},
    {"gl_FrontColor", BV_FRONTCOLOR}, {"gl_BackColor", BV_BACKCOLOR},
    {"gl_FrontSecondaryColor", BV_FRONTSECONDARYCOLOR}, {"gl_BackSecondaryColor", BV_BACKSECONDARYCOLOR},
    {"gl_TexCoord", BV_TEXCOORD}, {"gl_FogFragCoord", BV_FOGFRAGCOORD}, {"gl_FragCoord", BV_FRAGCOORD},
    {"gl_FrontFacing", BV_FRONTFACING}, {"gl_PointCoord", BV_POINTCOORD}, {"gl_FragColor", BV_FRAGCOLOR},
    {"gl_FragData", BV_FRAGDATA}, {"gl_FragDepth", BV_FRAGDEPTH},
    {"gl_ModelViewMatrix", BV_MODELVIEW}, {"gl_ProjectionMatrix", BV_PROJECTION},
    {"gl_ModelViewProjectionMatrix", BV_MVP}, {"gl_TextureMatrix", BV_TEXTUREMATRIX},
    {"gl_ModelViewMatrixInverse", BV_MODELVIEW + 4}, {"gl_ProjectionMatrixInverse", BV_PROJECTION + 4},
    {"gl_ModelViewProjectionMatrixInverse", BV_MVP + 4}, {"gl_TextureMatrixInverse", BV_TEXTUREMATRIX + 4},
    {"gl_ModelViewMatrixTranspose", BV_MODELVIEW + 8}, {"gl_ProjectionMatrixTranspose", BV_PROJECTION + 8},
    {"gl_ModelViewProjectionMatrixTranspose", BV_MVP + 8},
    {"gl_TextureMatrixTranspose", BV_TEXTUREMATRIX + 8},
    {"gl_ModelViewMatrixInverseTranspose", BV_MODELVIEW + 12},
    {"gl_ProjectionMatrixInverseTranspose", BV_PROJECTION + 12},
    {"gl_ModelViewProjectionMatrixInverseTranspose", BV_MVP + 12},
    {"gl_TextureMatrixInverseTranspose", BV_TEXTUREMATRIX + 12}, {"gl_NormalMatrix", BV_NORMALMATRIX},
    {"gl_NormalScale", BV_NORMALSCALE}, {"gl_DepthRange", BV_DEPTHRANGE}, {"gl_ClipPlane", BV_CLIPPLANE},
    {"gl_Point", BV_POINT}, {"gl_FrontMaterial", BV_FRONTMATERIAL}, {"gl_BackMaterial", BV_BACKMATERIAL},
    {"gl_LightSource", BV_LIGHTSOURCE}, {"gl_LightModel", BV_LIGHTMODEL},
    {"gl_FrontLightModelProduct", BV_FRONTLIGHTMODELPRODUCT},
    {"gl_BackLightModelProduct", BV_BACKLIGHTMODELPRODUCT}, {"gl_FrontLightProduct", BV_FRONTLIGHTPRODUCT},
    {"gl_BackLightProduct", BV_BACKLIGHTPRODUCT}, {"gl_TextureEnvColor", BV_TEXTUREENVCOLOR},
    {"gl_EyePlaneS", BV_EYEPLANES}, {"gl_EyePlaneT", BV_EYEPLANET}, {"gl_EyePlaneR", BV_EYEPLANER},
    {"gl_EyePlaneQ", BV_EYEPLANEQ}, {"gl_ObjectPlaneS", BV_OBJECTPLANES}, {"gl_ObjectPlaneT", BV_OBJECTPLANET},
    {"gl_ObjectPlaneR", BV_OBJECTPLANER}, {"gl_ObjectPlaneQ", BV_OBJECTPLANEQ}, {"gl_Fog", BV_FOG},
};

/* The layout of the members of the built-in structures in the
 * registers of the OpenGL state: the structure, the member, the
 * register and the component. */
static const struct {
  const char *st, *member;
  int reg, comp;
} builtin_layout[] = {
    {"gl_DepthRangeParameters", "near", 0, 0}, {"gl_DepthRangeParameters", "far", 0, 1},
    {"gl_DepthRangeParameters", "diff", 0, 2},
    {"gl_PointParameters", "size", 0, 0}, {"gl_PointParameters", "sizeMin", 0, 1},
    {"gl_PointParameters", "sizeMax", 0, 2}, {"gl_PointParameters", "fadeThresholdSize", 0, 3},
    {"gl_PointParameters", "distanceConstantAttenuation", 1, 0},
    {"gl_PointParameters", "distanceLinearAttenuation", 1, 1},
    {"gl_PointParameters", "distanceQuadraticAttenuation", 1, 2},
    {"gl_MaterialParameters", "emission", 0, 0}, {"gl_MaterialParameters", "ambient", 1, 0},
    {"gl_MaterialParameters", "diffuse", 2, 0}, {"gl_MaterialParameters", "specular", 3, 0},
    {"gl_MaterialParameters", "shininess", 4, 0},
    {"gl_LightSourceParameters", "ambient", 0, 0}, {"gl_LightSourceParameters", "diffuse", 1, 0},
    {"gl_LightSourceParameters", "specular", 2, 0}, {"gl_LightSourceParameters", "position", 3, 0},
    {"gl_LightSourceParameters", "halfVector", 4, 0}, {"gl_LightSourceParameters", "spotDirection", 5, 0},
    {"gl_LightSourceParameters", "spotCosCutoff", 5, 3}, {"gl_LightSourceParameters", "constantAttenuation", 6, 0},
    {"gl_LightSourceParameters", "linearAttenuation", 6, 1},
    {"gl_LightSourceParameters", "quadraticAttenuation", 6, 2},
    {"gl_LightSourceParameters", "spotExponent", 6, 3}, {"gl_LightSourceParameters", "spotCutoff", 7, 0},
    {"gl_FogParameters", "color", 0, 0}, {"gl_FogParameters", "density", 1, 0},
    {"gl_FogParameters", "start", 1, 1}, {"gl_FogParameters", "end", 1, 2},
    {"gl_FogParameters", "scale", 1, 3},
};

/* Gives the built-in structures the layout of the OpenGL state, and the
 * built-in variables their numbers. */
static void mark_builtins(parser *p) {
  glsl_symbol *s;
  size_t i;
  for (s = p->scope; s; s = s->next) {
    if (s->kind == SYM_STRUCT) {
      glsl_struct *st = s->type.st;
      int regs = 0, k;
      for (k = 0; k < st->n; k++)
        for (i = 0; i < sizeof builtin_layout / sizeof builtin_layout[0]; i++)
          if (strcmp(builtin_layout[i].st, st->name) == 0 && strcmp(builtin_layout[i].member, st->m[k].name) == 0) {
            st->m[k].reg = builtin_layout[i].reg;
            st->m[k].comp = builtin_layout[i].comp;
            if (builtin_layout[i].reg + 1 > regs) regs = builtin_layout[i].reg + 1;
          }
      if (regs) st->regs = regs;
    } else if (s->kind == SYM_VAR) {
      for (i = 0; i < sizeof builtin_vars / sizeof builtin_vars[0]; i++)
        if (strcmp(builtin_vars[i].name, s->name) == 0) {
          s->builtin = builtin_vars[i].bv;
          break;
        }
      /* gl_Color and gl_SecondaryColor are attributes of the vertex
       * shader and varyings of the fragment shader. */
      if (strcmp(s->name, "gl_Color") == 0) s->builtin = p->u->stage == 0 ? BV_COLOR_IN : BV_COLOR;
      if (strcmp(s->name, "gl_SecondaryColor") == 0)
        s->builtin = p->u->stage == 0 ? BV_SECONDARYCOLOR_IN : BV_SECONDARYCOLOR;
      if (s->builtin == BV_FRAGCOORD || s->builtin == BV_FRONTFACING || s->builtin == BV_POINTCOORD ||
          s->builtin == BV_VERTEXID)
        s->readonly = 1;
    }
  }
}

/* Compiles a shader (see glsl.h). */
glsl_unit *glsl_compile(int stage, const char *src, int es, sgl_strbuf *log) {
  glsl_unit *u = (glsl_unit *)calloc(1, sizeof *u);
  parser p;
  sgl_strbuf pre;
  glsl_token *src_tokens;
  int ok = 1, src_n;
  if (!u) {
    glsl_log(log, "ERROR", 0, "out of memory");
    return NULL;
  }
  u->stage = stage;
  memset(&p, 0, sizeof p);
  p.a = &u->arena;
  p.log = log;
  p.u = u;
  /* The shader text first: its version selects the prelude. */
  {
    int n, version = es ? 100 : 110;
    src_tokens = glsl_preprocess(p.a, src, log, &n, &version);
    if (!src_tokens) {
      glsl_unit_free(u);
      return NULL;
    }
    src_n = n;
    u->version = version;
    p.es = version == 100;
  }
  /* The prelude. */
  memset(&pre, 0, sizeof pre);
  prelude_text(&pre, stage, u->version);
  if (pre.fail) {
    glsl_log(log, "ERROR", 0, "out of memory");
    free(pre.s);
    glsl_unit_free(u);
    return NULL;
  }
  {
    int n, version = 110;
    glsl_token *t = glsl_preprocess(p.a, pre.s, log, &n, &version);
    free(pre.s);
    if (!t) {
      glsl_unit_free(u);
      return NULL;
    }
    p.t = t;
    p.n = n;
    p.prelude = 1;
    parse_unit(&p);
    p.prelude = 0;
    mark_builtins(&p);
    u->builtins = p.scope;
    if (p.errors) {
      glsl_log(log, "ERROR", 0, "the prelude has errors");
      glsl_unit_free(u);
      return NULL;
    }
  }
  p.t = src_tokens;
  p.n = src_n;
  p.pos = 0;
  parse_unit(&p);
  if (p.errors || u->arena.fail) ok = 0;
  if (u->arena.fail) glsl_log(log, "ERROR", 0, "out of memory");
  if (!ok) {
    glsl_unit_free(u);
    return NULL;
  }
  u->globals = p.scope;
  return u;
}

/* Frees a compiled shader. */
void glsl_unit_free(glsl_unit *u) {
  if (!u) return;
  glsl_arena_free(&u->arena);
  free(u);
}
