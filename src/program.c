/* program.c - the ARB vertex and fragment programs of the software
 * OpenGL (GL_ARB_vertex_program and GL_ARB_fragment_program): the
 * program objects, the parser of the assembly language, the parameters
 * and an interpreter.
 *
 * The parser changes the text of a program into a list of instructions
 * of a small machine. Each operand names a register file (temporary,
 * input, output, parameter or address) and an index, with a swizzle
 * and a negation. The interpreter runs the list for each vertex (vertex.c)
 * or for each fragment (raster.c).
 *
 * The parameters of a program are constants, environment parameters,
 * local parameters and OpenGL state. glBegin calls sgl_program_begin,
 * which reads the values of all the parameters one time for the
 * primitive.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sgl.h"
#include "progir.h"
#include "glsl.h"

/* Copies the string src into dst of size bytes, cut to fit. */
static void copy_str(char *dst, size_t size, const char *src) {
  size_t n = strlen(src);
  if (size == 0) return;
  if (n >= size) n = size - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

/* The kinds of operands of an operation. */
enum {
  K_V1,   /* one vector source */
  K_V2,   /* two vector sources */
  K_V3,   /* three vector sources */
  K_S1,   /* one scalar source */
  K_S2,   /* two scalar sources */
  K_ARL,  /* an address register and a scalar source */
  K_SWZ,  /* the extended swizzle */
  K_TEX,  /* a texture sample */
  K_KIL   /* a kill: one vector source, no destination */
};

/* An operation: its name, its code, its kind, and the programs that
 * have it (bit 0: vertex, bit 1: fragment). */
typedef struct opinfo {
  const char *name;
  int op, kind, where;
} opinfo;

static const opinfo ops[] = {
    {"ABS", OP_ABS, K_V1, 3}, {"ADD", OP_ADD, K_V2, 3}, {"ARL", OP_ARL, K_ARL, 1},
    {"CMP", OP_CMP, K_V3, 2}, {"COS", OP_COS, K_S1, 2}, {"DP3", OP_DP3, K_V2, 3},
    {"DP4", OP_DP4, K_V2, 3}, {"DPH", OP_DPH, K_V2, 3}, {"DST", OP_DST, K_V2, 3},
    {"EX2", OP_EX2, K_S1, 3}, {"EXP", OP_EXP, K_S1, 1}, {"FLR", OP_FLR, K_V1, 3},
    {"FRC", OP_FRC, K_V1, 3}, {"KIL", OP_KIL, K_KIL, 2}, {"LG2", OP_LG2, K_S1, 3},
    {"LIT", OP_LIT, K_V1, 3}, {"LOG", OP_LOG, K_S1, 1}, {"LRP", OP_LRP, K_V3, 2},
    {"MAD", OP_MAD, K_V3, 3}, {"MAX", OP_MAX, K_V2, 3}, {"MIN", OP_MIN, K_V2, 3},
    {"MOV", OP_MOV, K_V1, 3}, {"MUL", OP_MUL, K_V2, 3}, {"POW", OP_POW, K_S2, 3},
    {"RCP", OP_RCP, K_S1, 3}, {"RSQ", OP_RSQ, K_S1, 3}, {"SCS", OP_SCS, K_S1, 2},
    {"SGE", OP_SGE, K_V2, 3}, {"SIN", OP_SIN, K_S1, 2}, {"SLT", OP_SLT, K_V2, 3},
    {"SUB", OP_SUB, K_V2, 3}, {"SWZ", OP_SWZ, K_SWZ, 3}, {"TEX", OP_TEX, K_TEX, 2},
    {"TXB", OP_TXB, K_TEX, 2}, {"TXP", OP_TXP, K_TEX, 2}, {"XPD", OP_XPD, K_V2, 3},
};

/* The state of the programs of a context, made at the first use. */
typedef struct sgl_progstate {
  GLfloat env[2][SGL_MAX_PROGRAM_ENV][4]; /* 0: vertex, 1: fragment */
  sgl_program *def[2];        /* the objects of name 0 */
  sgl_program *bound[2];
  GLint error_pos;
  char error[128];
} sgl_progstate;

/* Gives 0 for the vertex target, 1 for the fragment target, or -1. */
static int which_of(GLenum target) {
  if (target == GL_VERTEX_PROGRAM_ARB) return 0;
  if (target == GL_FRAGMENT_PROGRAM_ARB) return 1;
  return -1;
}

/* Gives the program state of c, made when it is not there. NULL when
 * there is no memory. */
static sgl_progstate *pstate(sgl_context *c) {
  if (!c->prog) {
    sgl_progstate *s = (sgl_progstate *)calloc(1, sizeof *s);
    if (!s) {
      sgl_error(GL_OUT_OF_MEMORY);
      return NULL;
    }
    s->error_pos = -1;
    c->prog = s;
  }
  return c->prog;
}

/* Makes a program object with name and target. */
static sgl_program *new_program(GLuint name, GLenum target) {
  sgl_program *p = (sgl_program *)calloc(1, sizeof *p);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  p->name = name;
  p->target = target;
  p->refs = 1;
  return p;
}

/* Frees the compiled form of a program. */
static void free_code(sgl_program *p) {
  free(p->code);
  free(p->params);
  free(p->pv);
  p->code = NULL;
  p->params = NULL;
  p->pv = NULL;
  p->ncode = p->nparams = 0;
  p->valid = 0;
}

/* Moves the compiled form of tmp (from compile) into program p, in the
 * place of its old form. */
static void install(sgl_program *p, sgl_program *tmp) {
  free_code(p);
  p->code = tmp->code;
  p->ncode = tmp->ncode;
  p->params = tmp->params;
  p->nparams = tmp->nparams;
  p->pv = tmp->pv;
  p->ntemps = tmp->ntemps;
  p->naddr = tmp->naddr;
  p->nattribs = tmp->nattribs;
  p->nalu = tmp->nalu;
  p->ntex = tmp->ntex;
  p->nindirect = tmp->nindirect;
  p->inputs = tmp->inputs;
  p->outputs = tmp->outputs;
  p->position_invariant = tmp->position_invariant;
  p->fog = tmp->fog;
  p->valid = 1;
}

/* Lets go of a reference to a program, and frees it at the last. */
static void release(sgl_program *p) {
  if (!p || --p->refs > 0) return;
  free_code(p);
  free(p->string);
  free(p);
}

/* Gives the program with name in the shared state, or NULL. */
static sgl_program *find(sgl_shared *s, GLuint name) {
  sgl_program *p = s->programs[name & 63];
  while (p && p->name != name) p = p->next;
  return p;
}

/* Frees the programs of shared state s (the last context let go of it). */
void sgl_program_free_shared(sgl_shared *s) {
  int i;
  for (i = 0; i < 64; i++) {
    sgl_program *p = s->programs[i];
    while (p) {
      sgl_program *n = p->next;
      release(p);
      p = n;
    }
    s->programs[i] = NULL;
  }
}

/* Frees the program state of a context. */
void sgl_program_free(sgl_context *c) {
  sgl_progstate *s = c->prog;
  int i;
  if (!s) return;
  for (i = 0; i < 2; i++) {
    if (s->bound[i] != s->def[i]) release(s->bound[i]);
    release(s->def[i]);
  }
  free(s);
  c->prog = NULL;
}

/* Gives the program bound to target t (0 or 1) of c, or NULL. */
sgl_program *sgl_program_bound(const sgl_context *c, int t) {
  const sgl_progstate *s = c->prog;
  return s ? s->bound[t] : NULL;
}

/* ---- The parser ---- */

/* The kinds of names of a program. */
enum { N_TEMP, N_ATTRIB, N_PARAM, N_OUTPUT, N_ADDRESS };

/* A name of a program. */
typedef struct symbol {
  char name[32];
  int kind;
  int index, size;  /* the register, and the size of a parameter array (0: one) */
} symbol;

/* The state of the parser. */
typedef struct parser {
  sgl_context *c;
  const char *src, *pos, *end;
  int frag;                 /* a fragment program */
  int units;                /* the texture units */
  char tok[64];             /* the last token */
  const char *tok_pos;
  int failed;
  char err[128];
  const char *err_pos;
  symbol *syms;
  int nsyms, maxsyms;
  inst *code;
  int ncode, maxcode;
  sgl_param *params;
  int nparams, maxparams;
  int ntemps, naddr;
  unsigned inputs, outputs;
  int position_invariant;
  GLenum fog;
  int nalu, ntex, nindirect;
  unsigned tex_written;     /* temporaries that a texture instruction wrote */
} parser;

/* Records the first error at the current token. */
static void fail(parser *ps, const char *msg) {
  if (ps->failed) return;
  ps->failed = 1;
  ps->err_pos = ps->tok_pos ? ps->tok_pos : ps->pos;
  copy_str(ps->err, sizeof ps->err, msg);
}

/* Tells if ch can start a name. */
static int name_start(int ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch == '$';
}

/* Tells if ch is a digit. */
static int digit(int ch) { return ch >= '0' && ch <= '9'; }

/* Skips the white space and the comments. */
static void skip(parser *ps) {
  while (ps->pos < ps->end) {
    char ch = *ps->pos;
    if (ch == '#') {
      while (ps->pos < ps->end && *ps->pos != '\n' && *ps->pos != '\r') ps->pos++;
    } else if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v') {
      ps->pos++;
    } else {
      break;
    }
  }
}

/* Reads the next token into ps->tok: a name, a number, "..", or one
 * character. Gives 0 at the end of the text. */
static int next(parser *ps) {
  const char *p;
  size_t n;
  skip(ps);
  ps->tok_pos = ps->pos;
  ps->tok[0] = 0;
  if (ps->pos >= ps->end) return 0;
  p = ps->pos;
  if (name_start(*p)) {
    while (p < ps->end && (name_start(*p) || digit(*p))) p++;
  } else if (digit(*p) || (*p == '.' && p + 1 < ps->end && digit(p[1]))) {
    while (p < ps->end && digit(*p)) p++;
    if (p < ps->end && *p == 'D' && digit(*ps->pos) &&
        !(p + 1 < ps->end && (name_start(p[1]) || digit(p[1])))) {
      /* A texture target: 1D, 2D or 3D. */
      p++;
    } else if (p < ps->end && *p == '.' && !(p + 1 < ps->end && p[1] == '.')) {
      /* A fraction, but not the ".." of a range. */
      p++;
      while (p < ps->end && digit(*p)) p++;
    }
    if (p < ps->end && (*p == 'e' || *p == 'E')) {
      const char *q = p + 1;
      if (q < ps->end && (*q == '+' || *q == '-')) q++;
      if (q < ps->end && digit(*q)) {
        p = q;
        while (p < ps->end && digit(*p)) p++;
      }
    }
  } else if (*p == '.' && p + 1 < ps->end && p[1] == '.') {
    p += 2;
  } else {
    p++;
  }
  n = (size_t)(p - ps->pos);
  if (n >= sizeof ps->tok) {
    fail(ps, "token too long");
    n = sizeof ps->tok - 1;
  }
  memcpy(ps->tok, ps->pos, n);
  ps->tok[n] = 0;
  ps->pos = p;
  return 1;
}

/* Gives the next token without reading it. */
static void peek(parser *ps, char *out, size_t size) {
  const char *pos = ps->pos, *tp = ps->tok_pos;
  char save[64];
  memcpy(save, ps->tok, sizeof save);
  next(ps);
  copy_str(out, size, ps->tok);
  memcpy(ps->tok, save, sizeof save);
  ps->pos = pos;
  ps->tok_pos = tp;
}

/* Tells if the next token is s, and reads it when it is. */
static int accept(parser *ps, const char *s) {
  char t[64];
  peek(ps, t, sizeof t);
  if (strcmp(t, s) != 0) return 0;
  next(ps);
  return 1;
}

/* Reads the token s, or records an error. */
static void expect_tok(parser *ps, const char *s) {
  char msg[64];
  if (ps->failed) return;
  next(ps);
  if (strcmp(ps->tok, s) != 0) {
    snprintf(msg, sizeof msg, "expected '%s'", s);
    fail(ps, msg);
  }
}

/* Reads a name into out (32 bytes). */
static void read_name(parser *ps, char *out) {
  next(ps);
  if (!name_start(ps->tok[0])) {
    fail(ps, "expected a name");
    out[0] = 0;
    return;
  }
  if (strlen(ps->tok) >= 32) fail(ps, "name too long");
  copy_str(out, 32, ps->tok);
}

/* Reads a whole number. */
static int read_int(parser *ps) {
  long v = 0;
  const char *p;
  next(ps);
  if (!digit(ps->tok[0])) {
    fail(ps, "expected an integer");
    return 0;
  }
  for (p = ps->tok; *p; p++) {
    if (!digit(*p)) {
      fail(ps, "expected an integer");
      return 0;
    }
    v = v * 10 + (*p - '0');
    if (v > 100000) v = 100000;
  }
  return (int)v;
}

/* Reads "[n]" when the next token is "[", else gives def. */
static int opt_index(parser *ps, int def) {
  int v;
  if (!accept(ps, "[")) return def;
  v = read_int(ps);
  expect_tok(ps, "]");
  return v;
}

/* Reads a number with an optional sign. */
static GLfloat read_number(parser *ps) {
  GLfloat sign = 1.0f;
  if (accept(ps, "-"))
    sign = -1.0f;
  else
    accept(ps, "+");
  next(ps);
  if (!digit(ps->tok[0]) && ps->tok[0] != '.') {
    fail(ps, "expected a number");
    return 0.0f;
  }
  return sign * (GLfloat)strtod(ps->tok, NULL);
}

/* Gives the symbol with name, or NULL. */
static symbol *lookup(parser *ps, const char *name) {
  int i;
  for (i = 0; i < ps->nsyms; i++)
    if (strcmp(ps->syms[i].name, name) == 0) return &ps->syms[i];
  return NULL;
}

/* The words that a program cannot use as names. */
static const char *const reserved[] = {
    "ABS", "ADD", "ADDRESS", "ALIAS", "ARL", "ATTRIB", "CMP", "COS", "DP3", "DP4", "DPH", "DST", "END",
    "EX2", "EXP", "FLR", "FRC", "KIL", "LG2", "LIT", "LOG", "LRP", "MAD", "MAX", "MIN", "MOV", "MUL",
    "OPTION", "OUTPUT", "PARAM", "POW", "RCP", "RSQ", "SCS", "SGE", "SIN", "SLT", "SUB", "SWZ", "TEMP",
    "TEX", "TXB", "TXP", "XPD", "fragment", "program", "result", "state", "vertex", "texture", "1D", "2D",
    "3D", "CUBE", "RECT", NULL};

/* Adds a name. Gives the symbol, or NULL after an error. */
static symbol *add_symbol(parser *ps, const char *name, int kind, int index, int size) {
  symbol *s;
  int i;
  for (i = 0; reserved[i]; i++)
    if (strcmp(reserved[i], name) == 0) {
      fail(ps, "reserved word");
      return NULL;
    }
  if (lookup(ps, name)) {
    fail(ps, "name already declared");
    return NULL;
  }
  if (ps->nsyms == ps->maxsyms) {
    int n = ps->maxsyms ? ps->maxsyms * 2 : 32;
    symbol *q = (symbol *)realloc(ps->syms, (size_t)n * sizeof *q);
    if (!q) {
      fail(ps, "out of memory");
      return NULL;
    }
    ps->syms = q;
    ps->maxsyms = n;
  }
  s = &ps->syms[ps->nsyms++];
  copy_str(s->name, sizeof s->name, name);
  s->kind = kind;
  s->index = index;
  s->size = size;
  return s;
}

/* Adds a parameter. Gives its index, or -1. */
static int add_param(parser *ps, const sgl_param *p) {
  if (ps->nparams >= SGL_MAX_PROGRAM_PARAMS) {
    fail(ps, "too many parameters");
    return -1;
  }
  if (ps->nparams == ps->maxparams) {
    int n = ps->maxparams ? ps->maxparams * 2 : 32;
    sgl_param *q = (sgl_param *)realloc(ps->params, (size_t)n * sizeof *q);
    if (!q) {
      fail(ps, "out of memory");
      return -1;
    }
    ps->params = q;
    ps->maxparams = n;
  }
  ps->params[ps->nparams] = *p;
  return ps->nparams++;
}

/* Reads the part of a light, a material or a light product. */
static int read_light_part(parser *ps, int light) {
  char n[32];
  read_name(ps, n);
  if (strcmp(n, "ambient") == 0) return L_AMBIENT;
  if (strcmp(n, "diffuse") == 0) return L_DIFFUSE;
  if (strcmp(n, "specular") == 0) return L_SPECULAR;
  if (light == 0 && strcmp(n, "emission") == 0) return L_EMISSION;
  if (light == 0 && strcmp(n, "shininess") == 0) return L_SHININESS;
  if (light == 1 && strcmp(n, "position") == 0) return L_POSITION;
  if (light == 1 && strcmp(n, "attenuation") == 0) return L_ATTEN;
  if (light == 1 && strcmp(n, "half") == 0) return L_HALF;
  if (light == 1 && strcmp(n, "spot") == 0) {
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "direction") == 0) return L_SPOT;
  }
  fail(ps, "invalid state");
  return 0;
}

/* Reads "." and a name when the name is one of the n names in words.
 * Gives the index of the name, or -1 and reads nothing: then the "."
 * can be a swizzle or a write mask. */
static int accept_member(parser *ps, const char *const *words, int n) {
  char t[64];
  const char *pos = ps->pos, *tp = ps->tok_pos;
  int i;
  if (ps->failed || !accept(ps, ".")) return -1;
  peek(ps, t, sizeof t);
  for (i = 0; i < n; i++)
    if (strcmp(t, words[i]) == 0) {
      next(ps);
      return i;
    }
  ps->pos = pos;
  ps->tok_pos = tp;
  return -1;
}

/* Reads ".front" or ".back" when they come, for a material face (0 or 1). */
static int read_face(parser *ps) {
  char t[64];
  const char *pos = ps->pos, *tp = ps->tok_pos;
  if (!accept(ps, ".")) return 0;
  peek(ps, t, sizeof t);
  if (strcmp(t, "front") == 0) {
    next(ps);
    return 0;
  }
  if (strcmp(t, "back") == 0) {
    next(ps);
    return 1;
  }
  /* Not a face: put the "." back. */
  ps->pos = pos;
  ps->tok_pos = tp;
  return 0;
}

/* Reads the rest of a matrix binding after "state.matrix.". Adds the
 * rows to out (up to max). Gives the number of rows, 0 after an error. */
static int read_matrix(parser *ps, sgl_param *out, int max) {
  char n[32];
  int m, idx = 0, mod = MOD_NONE, r0 = 0, r1 = 3, i;
  read_name(ps, n);
  if (strcmp(n, "modelview") == 0) {
    m = M_MODELVIEW;
    idx = opt_index(ps, 0);
    if (idx != 0) fail(ps, "invalid modelview matrix");
  } else if (strcmp(n, "projection") == 0) {
    m = M_PROJECTION;
  } else if (strcmp(n, "mvp") == 0) {
    m = M_MVP;
  } else if (strcmp(n, "texture") == 0) {
    m = M_TEXTURE;
    idx = opt_index(ps, 0);
    if (idx >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
  } else if (strcmp(n, "program") == 0) {
    m = M_PROGRAM;
    expect_tok(ps, "[");
    idx = read_int(ps);
    expect_tok(ps, "]");
    if (idx >= SGL_MAX_PROGRAM_MATRICES) fail(ps, "invalid program matrix");
  } else {
    fail(ps, "invalid matrix");
    return 0;
  }
  for (;;) {
    static const char *const mods[4] = {"inverse", "transpose", "invtrans", "row"};
    int w = accept_member(ps, mods, 4);
    if (w < 0) break;
    if (w < 3 && mod == MOD_NONE) {
      mod = w == 0 ? MOD_INVERSE : w == 1 ? MOD_TRANSPOSE : MOD_INVTRANS;
    } else if (w == 3) {
      expect_tok(ps, "[");
      r0 = r1 = read_int(ps);
      if (accept(ps, "..")) r1 = read_int(ps);
      expect_tok(ps, "]");
      if (r0 > 3 || r1 > 3 || r1 < r0) fail(ps, "invalid row");
      break;
    } else {
      fail(ps, "invalid matrix modifier");
    }
  }
  if (ps->failed) return 0;
  if (r1 - r0 + 1 > max) {
    fail(ps, "a matrix is not one vector");
    return 0;
  }
  for (i = r0; i <= r1; i++) {
    sgl_param *p = &out[i - r0];
    memset(p, 0, sizeof *p);
    p->kind = P_STATE;
    p->state = S_MATRIX;
    p->a = (int16_t)m;
    p->b = (int16_t)idx;
    p->k = (int16_t)mod;
    p->row = (int16_t)i;
  }
  return r1 - r0 + 1;
}

/* Reads a parameter binding after "state.". Adds the parameters to out
 * (up to max). Gives their number, 0 after an error. */
static int read_state(parser *ps, sgl_param *out, int max) {
  char n[32];
  sgl_param *p = out;
  memset(p, 0, sizeof *p);
  p->kind = P_STATE;
  read_name(ps, n);
  if (strcmp(n, "matrix") == 0) {
    expect_tok(ps, ".");
    return read_matrix(ps, out, max);
  }
  if (strcmp(n, "material") == 0) {
    p->state = S_MATERIAL;
    p->b = (int16_t)read_face(ps);
    expect_tok(ps, ".");
    p->k = (int16_t)read_light_part(ps, 0);
  } else if (strcmp(n, "light") == 0) {
    p->state = S_LIGHT;
    expect_tok(ps, "[");
    p->a = (int16_t)read_int(ps);
    expect_tok(ps, "]");
    if (p->a >= SGL_MAX_LIGHTS) fail(ps, "invalid light");
    expect_tok(ps, ".");
    p->k = (int16_t)read_light_part(ps, 1);
  } else if (strcmp(n, "lightmodel") == 0) {
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "ambient") == 0) {
      p->state = S_LIGHTMODEL_AMBIENT;
    } else {
      p->state = S_SCENECOLOR;
      if (strcmp(n, "front") == 0 || strcmp(n, "back") == 0) {
        p->b = n[0] == 'b';
        expect_tok(ps, ".");
        read_name(ps, n);
      }
      if (strcmp(n, "scenecolor") != 0) fail(ps, "invalid state");
    }
  } else if (strcmp(n, "lightprod") == 0) {
    p->state = S_LIGHTPROD;
    expect_tok(ps, "[");
    p->a = (int16_t)read_int(ps);
    expect_tok(ps, "]");
    if (p->a >= SGL_MAX_LIGHTS) fail(ps, "invalid light");
    p->b = (int16_t)read_face(ps);
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "ambient") == 0)
      p->k = L_AMBIENT;
    else if (strcmp(n, "diffuse") == 0)
      p->k = L_DIFFUSE;
    else if (strcmp(n, "specular") == 0)
      p->k = L_SPECULAR;
    else
      fail(ps, "invalid state");
  } else if (strcmp(n, "texgen") == 0) {
    p->state = S_TEXGEN;
    p->a = (int16_t)opt_index(ps, 0);
    if (p->a >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "eye") == 0)
      p->b = 0;
    else if (strcmp(n, "object") == 0)
      p->b = 1;
    else
      fail(ps, "invalid state");
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strlen(n) != 1 || !strchr("strq", n[0])) fail(ps, "invalid state");
    p->k = (int16_t)(n[0] == 's' ? 0 : n[0] == 't' ? 1 : n[0] == 'r' ? 2 : 3);
  } else if (strcmp(n, "fog") == 0) {
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "color") == 0)
      p->state = S_FOG_COLOR;
    else if (strcmp(n, "params") == 0)
      p->state = S_FOG_PARAMS;
    else
      fail(ps, "invalid state");
  } else if (strcmp(n, "clip") == 0) {
    p->state = S_CLIP;
    expect_tok(ps, "[");
    p->a = (int16_t)read_int(ps);
    expect_tok(ps, "]");
    if (p->a >= SGL_MAX_CLIP_PLANES) fail(ps, "invalid clip plane");
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "plane") != 0) fail(ps, "invalid state");
  } else if (strcmp(n, "point") == 0) {
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "size") == 0)
      p->state = S_POINT_SIZE;
    else if (strcmp(n, "attenuation") == 0)
      p->state = S_POINT_ATTEN;
    else
      fail(ps, "invalid state");
  } else if (strcmp(n, "texenv") == 0 && ps->frag) {
    p->state = S_TEXENV;
    p->a = (int16_t)opt_index(ps, 0);
    if (p->a >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "color") != 0) fail(ps, "invalid state");
  } else if (strcmp(n, "depth") == 0) {
    p->state = S_DEPTH_RANGE;
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "range") != 0) fail(ps, "invalid state");
  } else {
    fail(ps, "invalid state");
  }
  return ps->failed ? 0 : 1;
}

/* Reads one item of a parameter binding: a constant, "program.env",
 * "program.local" or "state.". Adds the parameters to out (up to max).
 * multi is 1 when a range or a matrix can give more than one. Gives the
 * number of parameters. */
static int read_param_item(parser *ps, sgl_param *out, int max, int multi) {
  char t[64];
  peek(ps, t, sizeof t);
  memset(out, 0, sizeof *out);
  if (strcmp(t, "{") == 0) {
    int n = 0;
    next(ps);
    out->kind = P_CONST;
    out->v[3] = 1.0f;
    do {
      if (n == 4) {
        fail(ps, "too many components");
        return 0;
      }
      out->v[n++] = read_number(ps);
    } while (!ps->failed && accept(ps, ","));
    expect_tok(ps, "}");
    return ps->failed ? 0 : 1;
  }
  if (digit(t[0]) || t[0] == '.' || t[0] == '-' || t[0] == '+') {
    GLfloat v = read_number(ps);
    out->kind = P_CONST;
    out->v[0] = out->v[1] = out->v[2] = out->v[3] = v;
    return ps->failed ? 0 : 1;
  }
  next(ps);
  if (strcmp(ps->tok, "state") == 0) {
    expect_tok(ps, ".");
    if (ps->failed) return 0;
    return read_state(ps, out, multi ? max : 1);
  }
  if (strcmp(ps->tok, "program") == 0) {
    int a, b, i, local, limit;
    char n[32];
    expect_tok(ps, ".");
    read_name(ps, n);
    if (strcmp(n, "env") == 0)
      local = 0;
    else if (strcmp(n, "local") == 0)
      local = 1;
    else {
      fail(ps, "invalid program parameter");
      return 0;
    }
    limit = local ? SGL_MAX_PROGRAM_LOCAL : SGL_MAX_PROGRAM_ENV;
    expect_tok(ps, "[");
    a = b = read_int(ps);
    if (multi && accept(ps, "..")) b = read_int(ps);
    expect_tok(ps, "]");
    if (ps->failed) return 0;
    if (a >= limit || b >= limit || b < a) {
      fail(ps, "invalid parameter index");
      return 0;
    }
    if (b - a + 1 > max) {
      fail(ps, "too many parameters");
      return 0;
    }
    for (i = a; i <= b; i++) {
      memset(&out[i - a], 0, sizeof *out);
      out[i - a].kind = (uint8_t)(local ? P_LOCAL : P_ENV);
      out[i - a].a = (int16_t)i;
    }
    return b - a + 1;
  }
  fail(ps, "invalid parameter binding");
  return 0;
}

/* Reads an input binding after "vertex." or "fragment.". Gives the
 * input register. */
static int read_input(parser *ps) {
  static const char *const colors[2] = {"primary", "secondary"};
  char n[32];
  int r = -1;
  read_name(ps, n);
  if (!ps->frag) {
    if (strcmp(n, "position") == 0) {
      r = SGL_VP_IN_POS;
    } else if (strcmp(n, "weight") == 0) {
      if (opt_index(ps, 0) != 0) fail(ps, "invalid weight");
      r = SGL_VP_IN_WEIGHT;
    } else if (strcmp(n, "normal") == 0) {
      r = SGL_VP_IN_NORMAL;
    } else if (strcmp(n, "color") == 0) {
      r = SGL_VP_IN_COLOR0;
      if (accept_member(ps, colors, 2) == 1) r = SGL_VP_IN_COLOR1;
    } else if (strcmp(n, "fogcoord") == 0) {
      r = SGL_VP_IN_FOG;
    } else if (strcmp(n, "texcoord") == 0) {
      int u = opt_index(ps, 0);
      if (u >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
      r = SGL_VP_IN_TEX0 + u;
    } else if (strcmp(n, "attrib") == 0) {
      expect_tok(ps, "[");
      r = read_int(ps);
      expect_tok(ps, "]");
      if (r >= SGL_MAX_VERTEX_ATTRIBS) fail(ps, "invalid attribute");
    } else {
      fail(ps, "invalid vertex attribute");
    }
  } else {
    if (strcmp(n, "position") == 0) {
      r = SGL_FP_IN_WPOS;
    } else if (strcmp(n, "color") == 0) {
      r = SGL_FP_IN_COL0;
      if (accept_member(ps, colors, 2) == 1) r = SGL_FP_IN_COL1;
    } else if (strcmp(n, "fogcoord") == 0) {
      r = SGL_FP_IN_FOGC;
    } else if (strcmp(n, "texcoord") == 0) {
      int u = opt_index(ps, 0);
      if (u >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
      r = SGL_FP_IN_TEX0 + u;
    } else {
      fail(ps, "invalid fragment attribute");
    }
  }
  if (ps->failed) return 0;
  ps->inputs |= 1u << r;
  return r;
}

/* Reads an output binding after "result.". Gives the output register. */
static int read_output(parser *ps) {
  char n[32];
  int r = -1;
  read_name(ps, n);
  if (!ps->frag) {
    if (strcmp(n, "position") == 0) {
      r = SGL_VP_OUT_HPOS;
    } else if (strcmp(n, "fogcoord") == 0) {
      r = SGL_VP_OUT_FOGC;
    } else if (strcmp(n, "pointsize") == 0) {
      r = SGL_VP_OUT_PSIZ;
    } else if (strcmp(n, "texcoord") == 0) {
      int u = opt_index(ps, 0);
      if (u >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
      r = SGL_VP_OUT_TEX0 + u;
    } else if (strcmp(n, "color") == 0) {
      static const char *const faces[2] = {"front", "back"}, *const colors[2] = {"primary", "secondary"};
      int back = accept_member(ps, faces, 2), sec = accept_member(ps, colors, 2);
      back = back < 0 ? 0 : back;
      sec = sec < 0 ? 0 : sec;
      r = back ? (sec ? SGL_VP_OUT_BFC1 : SGL_VP_OUT_BFC0) : (sec ? SGL_VP_OUT_COL1 : SGL_VP_OUT_COL0);
    } else {
      fail(ps, "invalid result");
    }
  } else {
    if (strcmp(n, "color") == 0)
      r = SGL_FP_OUT_COLOR;
    else if (strcmp(n, "depth") == 0)
      r = SGL_FP_OUT_DEPTH;
    else
      fail(ps, "invalid result");
  }
  return ps->failed ? 0 : r;
}

/* Reads a PARAM statement. */
static void stmt_param(parser *ps) {
  char name[32];
  sgl_param items[SGL_MAX_PROGRAM_PARAMS > 256 ? 256 : SGL_MAX_PROGRAM_PARAMS];
  int size = -1, n = 0, first = ps->nparams, i;
  read_name(ps, name);
  if (accept(ps, "[")) {
    if (accept(ps, "]")) {
      size = 0;
    } else {
      size = read_int(ps);
      expect_tok(ps, "]");
      if (size < 1) fail(ps, "invalid array size");
    }
  }
  expect_tok(ps, "=");
  if (ps->failed) return;
  if (size < 0) {
    n = read_param_item(ps, items, 1, 0);
  } else {
    expect_tok(ps, "{");
    do {
      int m = read_param_item(ps, items + n, (int)(sizeof items / sizeof items[0]) - n, 1);
      n += m;
      if (m == 0) break;
    } while (!ps->failed && accept(ps, ","));
    expect_tok(ps, "}");
    if (size > 0 && n != size) fail(ps, "wrong number of array items");
  }
  if (ps->failed) return;
  for (i = 0; i < n; i++)
    if (add_param(ps, &items[i]) < 0) return;
  add_symbol(ps, name, N_PARAM, first, size < 0 ? 0 : n);
}

/* Reads a source register into s. */
static void read_src(parser *ps, src_op *s, int scalar) {
  char t[64];
  symbol *sym;
  int i;
  memset(s, 0, sizeof *s);
  s->swz[0] = 0;
  s->swz[1] = 1;
  s->swz[2] = 2;
  s->swz[3] = 3;
  if (accept(ps, "-"))
    s->neg = 15;
  else
    accept(ps, "+");
  peek(ps, t, sizeof t);
  /* A scalar constant needs no swizzle in a scalar operand. */
  if (digit(t[0]) || t[0] == '.') scalar = 0;
  if (strcmp(t, "{") == 0 || digit(t[0]) || t[0] == '.' ||
      strcmp(t, "state") == 0 || strcmp(t, "program") == 0) {
    /* A parameter in the instruction. */
    sgl_param p;
    if (read_param_item(ps, &p, 1, 0) != 1) return;
    s->file = RF_PARAM;
    s->index = (int16_t)add_param(ps, &p);
  } else if (strcmp(t, "vertex") == 0 || strcmp(t, "fragment") == 0) {
    next(ps);
    if ((t[0] == 'v') == (ps->frag != 0)) {
      fail(ps, "invalid attribute");
      return;
    }
    expect_tok(ps, ".");
    s->file = RF_INPUT;
    s->index = (int16_t)read_input(ps);
  } else {
    char name[32];
    read_name(ps, name);
    sym = lookup(ps, name);
    if (!sym) {
      fail(ps, "undeclared name");
      return;
    }
    switch (sym->kind) {
      case N_TEMP: s->file = RF_TEMP; s->index = (int16_t)sym->index; break;
      case N_ATTRIB: s->file = RF_INPUT; s->index = (int16_t)sym->index; break;
      case N_PARAM:
        s->file = RF_PARAM;
        s->index = (int16_t)sym->index;
        if (sym->size > 0) {
          /* An array: an index, or for a vertex program A0.x + n. */
          expect_tok(ps, "[");
          peek(ps, t, sizeof t);
          if (name_start(t[0])) {
            symbol *a;
            read_name(ps, name);
            a = lookup(ps, name);
            if (!a || a->kind != N_ADDRESS || ps->frag) {
              fail(ps, "invalid relative address");
              return;
            }
            expect_tok(ps, ".");
            read_name(ps, name);
            if (strcmp(name, "x") != 0) fail(ps, "invalid relative address");
            s->rel = 1;
            s->size = (int16_t)sym->size;
            if (accept(ps, "+")) {
              s->offset = (int16_t)read_int(ps);
            } else if (accept(ps, "-")) {
              s->offset = (int16_t)-read_int(ps);
            }
            if (s->offset < -64 || s->offset > 63) fail(ps, "invalid relative offset");
          } else {
            int k = read_int(ps);
            if (k >= sym->size) fail(ps, "index out of range");
            s->index = (int16_t)(sym->index + k);
          }
          expect_tok(ps, "]");
        }
        break;
      default: fail(ps, "invalid source register"); return;
    }
  }
  if (ps->failed) return;
  /* The swizzle: one component (replicated) or four. */
  if (accept(ps, ".")) {
    size_t n;
    next(ps);
    n = strlen(ps->tok);
    if (n != 1 && n != 4) {
      fail(ps, "invalid swizzle");
      return;
    }
    for (i = 0; i < 4; i++) {
      char ch = ps->tok[n == 1 ? 0 : i];
      const char *xyzw = "xyzw", *rgba = "rgba", *q;
      if ((q = strchr(xyzw, ch)) != NULL && ch)
        s->swz[i] = (uint8_t)(q - xyzw);
      else if (ps->frag && ch && (q = strchr(rgba, ch)) != NULL)
        s->swz[i] = (uint8_t)(q - rgba);
      else {
        fail(ps, "invalid swizzle");
        return;
      }
    }
  } else if (scalar) {
    fail(ps, "a scalar operand needs a swizzle");
  }
}

/* Reads a write mask after the destination register: the components in
 * the order x, y, z, w (or r, g, b, a). */
static int read_mask(parser *ps) {
  const char *p, *order, *order2 = "rgba";
  int mask = 0, last = -1;
  if (!accept(ps, ".")) return 15;
  next(ps);
  order = "xyzw";
  for (p = ps->tok; *p; p++) {
    const char *q = strchr(order, *p);
    int k;
    if (!q && ps->frag) q = strchr(order2, *p);
    if (!q || !*p) {
      fail(ps, "invalid write mask");
      return 15;
    }
    k = (int)(q - (strchr(order, *p) ? order : order2));
    if (k <= last) {
      fail(ps, "invalid write mask");
      return 15;
    }
    last = k;
    mask |= 1 << k;
  }
  return mask;
}

/* Reads a destination register into d. */
static void read_dst(parser *ps, dst_op *d) {
  char t[64];
  memset(d, 0, sizeof *d);
  peek(ps, t, sizeof t);
  if (strcmp(t, "result") == 0) {
    next(ps);
    expect_tok(ps, ".");
    d->file = RF_OUTPUT;
    d->index = (int16_t)read_output(ps);
  } else {
    char name[32];
    symbol *sym;
    read_name(ps, name);
    sym = lookup(ps, name);
    if (!sym) {
      fail(ps, "undeclared name");
      return;
    }
    if (sym->kind == N_TEMP) {
      d->file = RF_TEMP;
    } else if (sym->kind == N_OUTPUT) {
      d->file = RF_OUTPUT;
    } else {
      fail(ps, "invalid destination register");
      return;
    }
    d->index = (int16_t)sym->index;
  }
  if (ps->failed) return;
  d->mask = (uint8_t)read_mask(ps);
  if (d->file == RF_OUTPUT) ps->outputs |= 1u << d->index;
}

/* Reads the extended swizzle of SWZ: four of 0, 1, x, y, z, w (or r, g,
 * b, a), each with an optional sign. */
static void read_ext_swizzle(parser *ps, src_op *s) {
  int i;
  s->neg = 0;
  for (i = 0; i < 4 && !ps->failed; i++) {
    const char *q, *xyzw = "xyzw", *rgba = "rgba";
    if (i > 0) expect_tok(ps, ",");
    if (accept(ps, "-"))
      s->neg |= (uint8_t)(1 << i);
    else
      accept(ps, "+");
    next(ps);
    if (strcmp(ps->tok, "0") == 0)
      s->swz[i] = SWZ_ZERO;
    else if (strcmp(ps->tok, "1") == 0)
      s->swz[i] = SWZ_ONE;
    else if (strlen(ps->tok) == 1 && (q = strchr(xyzw, ps->tok[0])) != NULL)
      s->swz[i] = (uint8_t)(q - xyzw);
    else if (ps->frag && strlen(ps->tok) == 1 && (q = strchr(rgba, ps->tok[0])) != NULL)
      s->swz[i] = (uint8_t)(q - rgba);
    else
      fail(ps, "invalid extended swizzle");
  }
}

/* Adds an instruction. */
static inst *add_inst(parser *ps) {
  if (ps->ncode >= SGL_MAX_PROGRAM_INSTRUCTIONS) {
    fail(ps, "too many instructions");
    return NULL;
  }
  if (ps->ncode == ps->maxcode) {
    int n = ps->maxcode ? ps->maxcode * 2 : 32;
    inst *q = (inst *)realloc(ps->code, (size_t)n * sizeof *q);
    if (!q) {
      fail(ps, "out of memory");
      return NULL;
    }
    ps->code = q;
    ps->maxcode = n;
  }
  memset(&ps->code[ps->ncode], 0, sizeof(inst));
  return &ps->code[ps->ncode++];
}

/* Tells if a source reads a temporary that a texture instruction wrote:
 * a dependent texture read (a texture indirection). */
static int reads_tex_result(const parser *ps, const src_op *s) {
  return s->file == RF_TEMP && s->index < 32 && (ps->tex_written & (1u << s->index));
}

/* Reads an instruction whose operation is the token in ps->tok. */
static void stmt_inst(parser *ps) {
  char opname[64];
  const opinfo *oi = NULL;
  inst *in;
  size_t i, len;
  int sat = 0;
  copy_str(opname, sizeof opname, ps->tok);
  len = strlen(opname);
  if (ps->frag && len > 4 && strcmp(opname + len - 4, "_SAT") == 0) {
    sat = 1;
    opname[len - 4] = 0;
  }
  for (i = 0; i < sizeof ops / sizeof ops[0]; i++)
    if (strcmp(ops[i].name, opname) == 0) oi = &ops[i];
  if (!oi || !(oi->where & (ps->frag ? 2 : 1))) {
    fail(ps, "invalid instruction");
    return;
  }
  in = add_inst(ps);
  if (!in) return;
  in->op = (uint8_t)oi->op;
  in->sat = (uint8_t)sat;
  switch (oi->kind) {
    case K_ARL: {
      char name[32];
      symbol *a;
      read_name(ps, name);
      a = lookup(ps, name);
      if (!a || a->kind != N_ADDRESS) {
        fail(ps, "expected an address register");
        return;
      }
      in->d.file = RF_ADDR;
      in->d.index = 0;
      expect_tok(ps, ".");
      read_name(ps, name);
      if (strcmp(name, "x") != 0) fail(ps, "invalid write mask");
      in->d.mask = 1;
      expect_tok(ps, ",");
      read_src(ps, &in->s[0], 1);
      break;
    }
    case K_KIL:
      read_src(ps, &in->s[0], 0);
      break;
    case K_TEX: {
      char name[32];
      read_dst(ps, &in->d);
      expect_tok(ps, ",");
      read_src(ps, &in->s[0], 0);
      expect_tok(ps, ",");
      expect_tok(ps, "texture");
      in->unit = (uint8_t)opt_index(ps, 0);
      if (in->unit >= SGL_MAX_TEXTURE_UNITS) fail(ps, "invalid texture unit");
      expect_tok(ps, ",");
      next(ps);
      copy_str(name, sizeof name, ps->tok);
      if (strcmp(name, "1D") == 0)
        in->target = SGL_TT_1D;
      else if (strcmp(name, "2D") == 0)
        in->target = SGL_TT_2D;
      else if (strcmp(name, "3D") == 0)
        in->target = SGL_TT_3D;
      else if (strcmp(name, "CUBE") == 0)
        in->target = SGL_TT_CUBE;
      else if (strcmp(name, "RECT") == 0)
        in->target = SGL_TT_RECT;
      else
        fail(ps, "invalid texture target");
      break;
    }
    case K_SWZ:
      read_dst(ps, &in->d);
      expect_tok(ps, ",");
      read_src(ps, &in->s[0], 0);
      if (ps->failed) return;
      if (in->s[0].swz[0] != 0 || in->s[0].swz[1] != 1 || in->s[0].swz[2] != 2 || in->s[0].swz[3] != 3 ||
          in->s[0].neg) {
        fail(ps, "SWZ takes a register without a swizzle");
        return;
      }
      expect_tok(ps, ",");
      read_ext_swizzle(ps, &in->s[0]);
      break;
    default: {
      int n = oi->kind == K_V1 || oi->kind == K_S1 ? 1 : oi->kind == K_V3 ? 3 : 2;
      int k;
      read_dst(ps, &in->d);
      for (k = 0; k < n && !ps->failed; k++) {
        expect_tok(ps, ",");
        read_src(ps, &in->s[k], oi->kind == K_S1 || oi->kind == K_S2);
      }
      break;
    }
  }
  if (ps->failed) return;
  if (ps->frag) {
    /* The counts of GL_ARB_fragment_program: ALU and texture
     * instructions, and the texture indirections. */
    if (oi->kind == K_TEX) {
      if (reads_tex_result(ps, &in->s[0])) {
        ps->nindirect++;
        ps->tex_written = 0;
      }
      ps->ntex++;
      if (in->d.file == RF_TEMP && in->d.index < 32) ps->tex_written |= 1u << in->d.index;
    } else if (oi->kind == K_KIL) {
      ps->ntex++;
    } else {
      ps->nalu++;
    }
  }
}

/* Reads the statements of the program after the header. */
static void parse_body(parser *ps) {
  while (!ps->failed) {
    char name[32];
    if (!next(ps)) {
      fail(ps, "missing END");
      return;
    }
    if (strcmp(ps->tok, "END") == 0) {
      /* Nothing but white space and comments can follow. */
      skip(ps);
      if (ps->pos < ps->end) {
        ps->tok_pos = ps->pos;
        fail(ps, "text after END");
      }
      return;
    }
    if (strcmp(ps->tok, "OPTION") == 0) {
      read_name(ps, name);
      if (!ps->frag && strcmp(name, "ARB_position_invariant") == 0)
        ps->position_invariant = 1;
      else if (ps->frag && strcmp(name, "ARB_fog_linear") == 0 && !ps->fog)
        ps->fog = GL_LINEAR;
      else if (ps->frag && strcmp(name, "ARB_fog_exp") == 0 && !ps->fog)
        ps->fog = GL_EXP;
      else if (ps->frag && strcmp(name, "ARB_fog_exp2") == 0 && !ps->fog)
        ps->fog = GL_EXP2;
      else if (ps->frag && (strcmp(name, "ARB_precision_hint_fastest") == 0 ||
                            strcmp(name, "ARB_precision_hint_nicest") == 0))
        ;
      else
        fail(ps, "unknown option");
    } else if (strcmp(ps->tok, "ATTRIB") == 0) {
      int r;
      read_name(ps, name);
      expect_tok(ps, "=");
      next(ps);
      if (strcmp(ps->tok, ps->frag ? "fragment" : "vertex") != 0) {
        fail(ps, "invalid attribute binding");
        return;
      }
      expect_tok(ps, ".");
      r = read_input(ps);
      if (!ps->failed) add_symbol(ps, name, N_ATTRIB, r, 0);
    } else if (strcmp(ps->tok, "PARAM") == 0) {
      stmt_param(ps);
    } else if (strcmp(ps->tok, "TEMP") == 0 || (!ps->frag && strcmp(ps->tok, "ADDRESS") == 0)) {
      int addr = ps->tok[0] == 'A';
      do {
        read_name(ps, name);
        if (ps->failed) return;
        if (addr) {
          if (ps->naddr >= 1) {
            fail(ps, "too many address registers");
            return;
          }
          add_symbol(ps, name, N_ADDRESS, ps->naddr++, 0);
        } else {
          if (ps->ntemps >= SGL_MAX_PROGRAM_TEMPS) {
            fail(ps, "too many temporaries");
            return;
          }
          add_symbol(ps, name, N_TEMP, ps->ntemps++, 0);
        }
      } while (!ps->failed && accept(ps, ","));
    } else if (strcmp(ps->tok, "OUTPUT") == 0) {
      int r;
      read_name(ps, name);
      expect_tok(ps, "=");
      expect_tok(ps, "result");
      expect_tok(ps, ".");
      if (ps->failed) return;
      r = read_output(ps);
      if (!ps->failed) add_symbol(ps, name, N_OUTPUT, r, 0);
    } else if (strcmp(ps->tok, "ALIAS") == 0) {
      char target[32];
      symbol *t;
      read_name(ps, name);
      expect_tok(ps, "=");
      read_name(ps, target);
      if (ps->failed) return;
      t = lookup(ps, target);
      if (!t) {
        fail(ps, "undeclared name");
        return;
      }
      {
        symbol copy = *t;
        add_symbol(ps, name, copy.kind, copy.index, copy.size);
      }
    } else if (name_start(ps->tok[0])) {
      stmt_inst(ps);
    } else {
      fail(ps, "syntax error");
    }
    expect_tok(ps, ";");
  }
}

/* Compiles the text of program p. Gives 1 when it is valid, else records
 * the error in s. */
static int compile(sgl_context *c, sgl_progstate *s, sgl_program *p) {
  parser ps;
  const char *hdr = p->target == GL_VERTEX_PROGRAM_ARB ? "!!ARBvp1.0" : "!!ARBfp1.0";
  size_t hl = strlen(hdr);
  memset(&ps, 0, sizeof ps);
  ps.c = c;
  ps.src = p->string;
  ps.end = p->string + p->length;
  ps.frag = p->target == GL_FRAGMENT_PROGRAM_ARB;
  if ((size_t)p->length < hl || memcmp(p->string, hdr, hl) != 0) {
    ps.pos = p->string;
    fail(&ps, "invalid header");
  } else {
    ps.pos = p->string + hl;
    parse_body(&ps);
  }
  if (!ps.failed && !ps.frag && !ps.position_invariant && !(ps.outputs & (1u << SGL_VP_OUT_HPOS)))
    fail(&ps, "the program does not write result.position");
  if (!ps.failed && !ps.frag && ps.position_invariant && (ps.outputs & (1u << SGL_VP_OUT_HPOS)))
    fail(&ps, "ARB_position_invariant with result.position");
  if (ps.failed) {
    s->error_pos = (GLint)(ps.err_pos - p->string);
    {
      /* The error string gives the line, not the byte. */
      int line = 1;
      const char *q;
      for (q = p->string; q < ps.err_pos; q++)
        if (*q == '\n') line++;
      char head[16];
      snprintf(head, sizeof head, "line %d: ", line);
      copy_str(s->error, sizeof s->error, head);
      copy_str(s->error + strlen(head), sizeof s->error - strlen(head), ps.err);
    }
    free(ps.syms);
    free(ps.code);
    free(ps.params);
    return 0;
  }
  free(ps.syms);
  free_code(p);
  p->code = ps.code;
  p->ncode = ps.ncode;
  p->params = ps.params;
  p->nparams = ps.nparams;
  p->pv = (GLfloat(*)[4])calloc((size_t)(ps.nparams ? ps.nparams : 1), sizeof *p->pv);
  if (!p->pv) {
    free_code(p);
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  p->ntemps = ps.ntemps;
  p->naddr = ps.naddr;
  p->inputs = ps.inputs;
  p->outputs = ps.outputs;
  {
    int k, n = 0;
    for (k = 0; k < 32; k++)
      if (ps.inputs & (1u << k)) n++;
    p->nattribs = n;
  }
  p->position_invariant = ps.position_invariant;
  p->fog = ps.fog;
  p->nalu = ps.nalu;
  p->ntex = ps.ntex;
  p->nindirect = ps.nindirect + 1;
  p->valid = 1;
  s->error_pos = -1;
  s->error[0] = 0;
  return 1;
}

/* ---- The values of the parameters ---- */

/* Gives row r of matrix m with modifier mod. */
static void matrix_row(const sgl_matrix *m, int mod, int r, GLfloat out[4]) {
  sgl_matrix inv;
  const GLfloat *a = m->m;
  int i;
  if (mod == MOD_INVERSE || mod == MOD_INVTRANS) {
    if (!sgl_matrix_invert(&inv, m)) sgl_matrix_identity(&inv);
    a = inv.m;
  }
  for (i = 0; i < 4; i++)
    out[i] = (mod == MOD_TRANSPOSE || mod == MOD_INVTRANS) ? a[r * 4 + i] : a[i * 4 + r];
}

/* Gives a part of a material of face. */
static void material_part(const sgl_context *c, int face, int part, GLfloat out[4]) {
  const sgl_material *m = &c->a.material[face];
  switch (part) {
    case L_AMBIENT: memcpy(out, m->ambient, 16); break;
    case L_DIFFUSE: memcpy(out, m->diffuse, 16); break;
    case L_SPECULAR: memcpy(out, m->specular, 16); break;
    case L_EMISSION: memcpy(out, m->emission, 16); break;
    default:
      out[0] = m->shininess;
      out[1] = out[2] = 0.0f;
      out[3] = 1.0f;
      break;
  }
}

/* Gives a part of light n. */
static void light_part(const sgl_context *c, int n, int part, GLfloat out[4]) {
  const sgl_light *l = &c->a.light[n];
  switch (part) {
    case L_AMBIENT: memcpy(out, l->ambient, 16); break;
    case L_DIFFUSE: memcpy(out, l->diffuse, 16); break;
    case L_SPECULAR: memcpy(out, l->specular, 16); break;
    case L_POSITION: memcpy(out, l->position, 16); break;
    case L_ATTEN:
      out[0] = l->attenuation[0];
      out[1] = l->attenuation[1];
      out[2] = l->attenuation[2];
      out[3] = l->spot_exponent;
      break;
    case L_SPOT:
      out[0] = l->spot_dir[0];
      out[1] = l->spot_dir[1];
      out[2] = l->spot_dir[2];
      out[3] = cosf(l->spot_cutoff * 3.14159265f / 180.0f);
      break;
    default: {
      /* The half vector for an infinite viewer: the unit of the unit
       * light direction plus (0, 0, 1). */
      GLfloat d[3], len;
      int i;
      len = sqrtf(l->position[0] * l->position[0] + l->position[1] * l->position[1] +
                  l->position[2] * l->position[2]);
      for (i = 0; i < 3; i++) d[i] = len > 0.0f ? l->position[i] / len : 0.0f;
      d[2] += 1.0f;
      len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
      for (i = 0; i < 3; i++) out[i] = len > 0.0f ? d[i] / len : 0.0f;
      out[3] = 1.0f;
      break;
    }
  }
}

/* Gives the scale of the normals of glEnable(GL_RESCALE_NORMAL): 1
 * divided by the length of the third row of the inverse of the
 * modelview matrix, in its upper left 3 x 3 part (gl_NormalScale). */
static GLfloat normal_scale(const sgl_context *c) {
  sgl_matrix inv;
  GLfloat r[4], len;
  if (!sgl_matrix_invert(&inv, c->modelview.top)) return 1.0f;
  matrix_row(&inv, MOD_NONE, 2, r);
  len = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
  return len > 0.0f ? 1.0f / len : 1.0f;
}

/* Gives the value of a state parameter. */
static void state_value(sgl_context *c, const sgl_param *p, GLfloat out[4]) {
  const sgl_attrib *a = &c->a;
  int i;
  switch (p->state) {
    case S_MATERIAL: material_part(c, p->b, p->k, out); break;
    case S_LIGHT: light_part(c, p->a, p->k, out); break;
    case S_LIGHTMODEL_AMBIENT: memcpy(out, a->model_ambient, 16); break;
    case S_SCENECOLOR: {
      const sgl_material *m = &a->material[p->b];
      for (i = 0; i < 3; i++) out[i] = m->emission[i] + a->model_ambient[i] * m->ambient[i];
      out[3] = m->diffuse[3];
      break;
    }
    case S_LIGHTPROD: {
      GLfloat l[4], m[4];
      light_part(c, p->a, p->k, l);
      material_part(c, p->b, p->k, m);
      for (i = 0; i < 4; i++) out[i] = l[i] * m[i];
      break;
    }
    case S_TEXGEN: memcpy(out, p->b ? a->unit[p->a].gen_object[p->k] : a->unit[p->a].gen_eye[p->k], 16); break;
    case S_FOG_COLOR: memcpy(out, a->fog_color, 16); break;
    case S_FOG_PARAMS:
      out[0] = a->fog_density;
      out[1] = a->fog_start;
      out[2] = a->fog_end;
      out[3] = a->fog_end != a->fog_start ? 1.0f / (a->fog_end - a->fog_start) : 0.0f;
      break;
    case S_CLIP:
      for (i = 0; i < 4; i++) out[i] = (GLfloat)a->clip_plane[p->a][i];
      break;
    case S_POINT_SIZE:
      out[0] = a->point_size;
      out[1] = a->point_min;
      out[2] = a->point_max;
      out[3] = a->point_fade;
      break;
    case S_POINT_ATTEN:
      out[0] = a->point_atten[0];
      out[1] = a->point_atten[1];
      out[2] = a->point_atten[2];
      out[3] = 1.0f;
      break;
    case S_TEXENV: memcpy(out, a->unit[p->a].env_color, 16); break;
    case S_NORMAL_SCALE:
      out[0] = normal_scale(c);
      out[1] = out[2] = 0.0f;
      out[3] = 1.0f;
      break;
    case S_LIGHT_CUTOFF:
      out[0] = a->light[p->a].spot_cutoff;
      out[1] = out[2] = 0.0f;
      out[3] = 1.0f;
      break;
    case S_DEPTH_RANGE:
      out[0] = (GLfloat)a->depth_near;
      out[1] = (GLfloat)a->depth_far;
      out[2] = (GLfloat)(a->depth_far - a->depth_near);
      out[3] = 1.0f;
      break;
    default: {
      const sgl_matrix *m;
      sgl_matrix tmp;
      switch (p->a) {
        case M_MODELVIEW: m = c->modelview.top; break;
        case M_PROJECTION: m = c->projection.top; break;
        case M_MVP:
          sgl_matrix_mul(&tmp, c->projection.top, c->modelview.top);
          m = &tmp;
          break;
        case M_TEXTURE: m = c->texture[p->b].top; break;
        default: m = c->program_matrix[p->b].top; break;
      }
      if (!m) {
        sgl_matrix_identity(&tmp);
        m = &tmp;
      }
      matrix_row(m, p->k, p->row, out);
      break;
    }
  }
}

/* Reads the values of the parameters of program p (t is 0 for a vertex
 * program, 1 for a fragment program). */
static void load_params(sgl_context *c, sgl_program *p, int t) {
  sgl_progstate *s = c->prog;
  int i;
  for (i = 0; i < p->nparams; i++) {
    const sgl_param *q = &p->params[i];
    switch (q->kind) {
      case P_CONST: memcpy(p->pv[i], q->v, 16); break;
      case P_ENV: memcpy(p->pv[i], s->env[t][q->a], 16); break;
      case P_LOCAL: memcpy(p->pv[i], p->local[q->a], 16); break;
      case P_UNIFORM: memcpy(p->pv[i], q->v, 16); break;
      default: state_value(c, q, p->pv[i]); break;
    }
  }
}

/* Gives the program of target t (0 or 1) that is on for a primitive:
 * the bound program when its target is enabled. Gives NULL when it is
 * off, and sets *invalid when it is on but has no valid program. */
static sgl_program *active(sgl_context *c, int t, int *invalid) {
  sgl_program *p;
  if (!c->a.enabled[t ? SGL_FRAGMENT_PROGRAM : SGL_VERTEX_PROGRAM] || c->index_mode) return NULL;
  p = c->prog ? c->prog->bound[t] : NULL;
  if (!p || !p->valid) {
    *invalid = 1;
    return NULL;
  }
  return p;
}

/* Gives the fragment program that softgl made for the ATI fragment
 * shader or the register combiners when one of them is on and no ARB
 * fragment program is on, else NULL. */
static sgl_program *vendor_fp(sgl_context *c) {
  sgl_program *p;
  if (c->index_mode) return NULL;
  if (c->a.enabled[SGL_FRAGMENT_SHADER_ATI] && (p = sgl_atifs_program(c)) != NULL) return p;
  if (c->a.enabled[SGL_REGISTER_COMBINERS]) return sgl_rc_program(c);
  return NULL;
}

/* Finds the programs of a primitive and reads their parameters (see
 * sgl.h). Gives 0 when a program that is on is not valid: then glBegin
 * gives GL_INVALID_OPERATION. */
int sgl_program_begin(sgl_context *c) {
  int invalid = 0;
  /* The shaders of the current GLSL program come first; a stage with no
   * shader uses the ARB program or the fixed functions. */
  sgl_program *gv = sgl_glsl_stage(c, 0), *gf = sgl_glsl_stage(c, 1);
  c->vp = gv ? gv : active(c, 0, &invalid);
  c->fp = gf ? gf : active(c, 1, &invalid);
  if (invalid) {
    c->vp = c->fp = NULL;
    return 0;
  }
  if (!c->fp) c->fp = vendor_fp(c);
  if (c->vp && c->nv_tracks) sgl_nv_track(c);
  if (c->vp) load_params(c, c->vp, 0);
  if (c->fp) load_params(c, c->fp, 1);
  return 1;
}

/* Finds the fragment program of a pixel rectangle (glDrawPixels,
 * glCopyPixels and glBitmap) and reads its parameters. A vertex program
 * does not operate on a pixel rectangle. Gives 0 when the fragment
 * program is on and not valid. The caller sets c->fp to NULL after the
 * rectangle. */
int sgl_program_pixels(sgl_context *c) {
  int invalid = 0;
  c->vp = NULL;
  c->fp = sgl_glsl_stage(c, 1);
  if (!c->fp) c->fp = active(c, 1, &invalid);
  if (invalid) return 0;
  if (!c->fp) c->fp = vendor_fp(c);
  if (c->fp) load_params(c, c->fp, 1);
  return 1;
}

/* Tells if vertex program p has OPTION ARB_position_invariant. */
int sgl_program_invariant(const sgl_program *p) { return p->position_invariant; }

/* Gives the fog option of fragment program p: GL_LINEAR, GL_EXP,
 * GL_EXP2, or 0. */
GLenum sgl_program_fog(const sgl_program *p) { return p->fog; }

/* Tells if program p writes output register r. */
int sgl_program_writes(const sgl_program *p, int r) { return (p->outputs >> r) & 1; }

/* Tells if program p has OP_DDX or OP_DDY: then a fragment needs its
 * neighbors (sgl_program_run_quad). */
int sgl_program_derivs(const sgl_program *p) { return p->derivs; }

/* Tells if vertex program p writes a varying of GLSL. */
int sgl_program_varyings(const sgl_program *p) {
  return (p->outputs >> SGL_VP_OUT_VAR0) & ((1u << SGL_MAX_VARYINGS) - 1u) ? 1 : 0;
}

/* Tells if program p reads input register r. */
int sgl_program_reads(const sgl_program *p, int r) { return (p->inputs >> r) & 1; }

/* ---- The interpreter ---- */

/* Reads source operand s into r. */
static SGL_ALWAYS_INLINE void fetch_src(const sgl_program *p, const src_op *s, const GLfloat (*in)[4],
                             GLfloat (*tmp)[4], int a0, GLfloat r[4]) {
  static const GLfloat zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  const GLfloat *v;
  uint32_t full[6];
  int k;
  switch (s->file) {
    case RF_TEMP:
      if (s->rel) {
        /* GLSL: an element of a temporary array. */
        int i = a0 + s->offset;
        v = i >= 0 && i < s->size ? tmp[s->index + i] : zero;
      } else {
        v = tmp[s->index];
      }
      break;
    case RF_INPUT: v = in[s->index]; break;
    case RF_PARAM:
      if (s->rel) {
        int i = a0 + s->offset;
        v = i >= 0 && i < s->size ? p->pv[s->index + i] : zero;
      } else {
        v = p->pv[s->index];
      }
      break;
    default: v = zero; break;
  }
  /* The copy is of the bits, so an int register does not change (see
   * IOP_ in progir.h). A negation changes the sign bit. */
  /* Each copy is of 4 bytes: a read of 16 bytes after writes of 4
   * bytes stalls the processor (no store forwarding). */
  for (k = 0; k < 4; k++) memcpy(&full[k], &v[k], sizeof full[k]);
  full[SWZ_ZERO] = 0u;
  full[SWZ_ONE] = 0x3F800000u;
  for (k = 0; k < 4; k++) {
    uint32_t w = full[s->swz[k]];
    if (s->neg & (1 << k)) w ^= 0x80000000u;
    memcpy(&r[k], &w, sizeof w);
  }
}

/* Gives 2 to the power x. */
static inline GLfloat ex2(GLfloat x) { return (GLfloat)pow(2.0, (double)x); }

/* Gives the logarithm of base 2 of x. */
static inline GLfloat lg2(GLfloat x) { return x > 0.0f ? (GLfloat)(log((double)x) * 1.4426950408889634) : -HUGE_VALF; }

/* Gives the bits of the float v. */
static inline uint32_t bits_of(GLfloat v) {
  uint32_t u;
  memcpy(&u, &v, sizeof u);
  return u;
}

/* Gives the float of the bits u. */
static inline GLfloat float_of(uint32_t u) {
  GLfloat v;
  memcpy(&v, &u, sizeof v);
  return v;
}

/* The bits of the float values 1 and 0: the bools of the comparisons. */
#define BITS_TRUE 0x3F800000u
#define BITS_FALSE 0u

/* Gives the int32 of the float v, cut toward 0 and clamped (NaN gives
 * 0). */
static int32_t to_i32(GLfloat v) {
  if (!(v > -2147483648.0f)) return v != v ? 0 : INT32_MIN;
  return v >= 2147483647.0f ? INT32_MAX : (int32_t)v;
}

/* Gives the uint32 of the float v, cut toward 0 and clamped. */
static uint32_t to_u32(GLfloat v) {
  if (!(v > 0.0f)) return 0;
  return v >= 4294967295.0f ? 0xFFFFFFFFu : (uint32_t)v;
}

/* Gives the int division a / b of the bits a and b, cut toward 0. A
 * division by 0 gives the largest value of the sign of a. */
static inline uint32_t idiv(uint32_t a, uint32_t b) {
  int32_t sa = (int32_t)a, sb = (int32_t)b;
  if (!b) return sa < 0 ? 0x80000000u : 0x7FFFFFFFu;
  return sb == -1 ? 0u - a : (uint32_t)(sa / sb);
}

/* Gives the int remainder of a / b: its sign is the sign of a. */
static inline uint32_t irem(uint32_t a, uint32_t b) {
  int32_t sb = (int32_t)b;
  return !b || sb == -1 ? 0u : (uint32_t)((int32_t)a % sb);
}

/* Gives the int a shifted right by b modulo 32: the sign bit shifts in. */
static inline uint32_t ishr(uint32_t a, uint32_t b) {
  return (int32_t)a < 0 ? ~(~a >> (b & 31u)) : a >> (b & 31u);
}

/* The bool (a float value) of a test. */
#define IBOOL(test) ((test) ? BITS_TRUE : BITS_FALSE)

/* The integer functions (IOP_, see progir.h): X(iop, value) for each,
 * where value uses the bits a and b and their int values sa and sb.
 * sgl_iop_eval and iop4 make their code from this one list. The
 * arithmetic is on uint32, which wraps; the int results are the same
 * bits. */
#define IOP_LIST                                                            \
  X(IOP_NEG, 0u - a)                                                        \
  X(IOP_NOT, ~a)                                                            \
  X(IOP_ABS, sa < 0 ? 0u - a : a)                                           \
  X(IOP_SIGN, sa > 0 ? 1u : sa < 0 ? 0xFFFFFFFFu : 0u)                      \
  X(IOP_I2F, bits_of((GLfloat)sa))                                          \
  X(IOP_U2F, bits_of((GLfloat)a))                                           \
  X(IOP_F2I, (uint32_t)to_i32(float_of(a)))                                 \
  X(IOP_F2U, to_u32(float_of(a)))                                           \
  X(IOP_I2B, IBOOL(a))                                                      \
  X(IOP_ADD, a + b)                                                         \
  X(IOP_SUB, a - b)                                                         \
  X(IOP_MUL, a * b)                                                         \
  X(IOP_DIV, idiv(a, b))                                                    \
  X(IOP_UDIV, b ? a / b : 0xFFFFFFFFu)                                      \
  X(IOP_REM, irem(a, b))                                                    \
  X(IOP_UREM, b ? a % b : 0u)                                               \
  X(IOP_AND, a & b)                                                         \
  X(IOP_OR, a | b)                                                          \
  X(IOP_XOR, a ^ b)                                                         \
  X(IOP_SHL, a << (b & 31u))                                                \
  X(IOP_SHR, ishr(a, b))                                                    \
  X(IOP_USHR, a >> (b & 31u))                                               \
  X(IOP_LT, IBOOL(sa < sb))                                                 \
  X(IOP_ULT, IBOOL(a < b))                                                  \
  X(IOP_LE, IBOOL(sa <= sb))                                                \
  X(IOP_ULE, IBOOL(a <= b))                                                 \
  X(IOP_GT, IBOOL(sa > sb))                                                 \
  X(IOP_UGT, IBOOL(a > b))                                                  \
  X(IOP_GE, IBOOL(sa >= sb))                                                \
  X(IOP_UGE, IBOOL(a >= b))                                                 \
  X(IOP_EQ, IBOOL(a == b))                                                  \
  X(IOP_NE, IBOOL(a != b))                                                  \
  X(IOP_MIN, sa < sb ? a : b)                                               \
  X(IOP_UMIN, a < b ? a : b)                                                \
  X(IOP_MAX, sa > sb ? a : b)                                               \
  X(IOP_UMAX, a > b ? a : b)

/* Gives the integer function iop of the bits a and b (see progir.h). */
uint32_t sgl_iop_eval(int iop, uint32_t a, uint32_t b) {
  int32_t sa = (int32_t)a, sb = (int32_t)b;
  (void)sb;
  switch (iop) {
#define X(op, value) case op: return value;
    IOP_LIST
#undef X
    default: return 0u;
  }
}

/* Gives in r the integer function iop of each component of ra and rb
 * (registers with bits). One switch serves the four components. Each
 * copy is of 4 bytes (see fetch_src). */
static SGL_ALWAYS_INLINE void iop4(int iop, const GLfloat *ra, const GLfloat *rb, GLfloat *r) {
  int k;
  switch (iop) {
#define X(op, value)                                    \
  case op:                                              \
    for (k = 0; k < 4; k++) {                           \
      uint32_t a, b, v;                                 \
      int32_t sa, sb;                                   \
      memcpy(&a, &ra[k], sizeof a);                     \
      memcpy(&b, &rb[k], sizeof b);                     \
      sa = (int32_t)a;                                  \
      sb = (int32_t)b;                                  \
      (void)b, (void)sa, (void)sb;                      \
      v = value;                                        \
      memcpy(&r[k], &v, sizeof v);                      \
    }                                                   \
    break;
    IOP_LIST
#undef X
    default: memset(r, 0, 4 * sizeof(GLfloat)); break;
  }
}

/* Gives x rounded to the nearest integer; a half goes to the even one. */
static GLfloat round_even(GLfloat x) {
  GLfloat f = floorf(x), d = x - f;
  if (d > 0.5f || (d == 0.5f && fmodf(f, 2.0f) != 0.0f)) f += 1.0f;
  return f;
}

/* Gives function fn (FN_) of a and b. */
static GLfloat function(int fn, GLfloat a, GLfloat b) {
  switch (fn) {
    case FN_SINH: return sinhf(a);
    case FN_COSH: return coshf(a);
    case FN_TANH: return tanhf(a);
    case FN_ASINH: return (GLfloat)log((double)a + sqrt((double)a * a + 1.0));
    case FN_ACOSH: return a >= 1.0f ? (GLfloat)log((double)a + sqrt((double)a * a - 1.0)) : 0.0f;
    case FN_ATANH: return a > -1.0f && a < 1.0f ? (GLfloat)(0.5 * log((1.0 + a) / (1.0 - a))) : 0.0f;
    case FN_ROUND: return a < 0.0f ? -floorf(-a + 0.5f) : floorf(a + 0.5f);
    case FN_ROUNDEVEN: return round_even(a);
    case FN_ISNAN: return a != a ? 1.0f : 0.0f;
    case FN_ISINF: return a == HUGE_VALF || a == -HUGE_VALF ? 1.0f : 0.0f;
    case FN_TAN: return tanf(a);
    case FN_ASIN: return asinf(a < -1.0f ? -1.0f : a > 1.0f ? 1.0f : a);
    case FN_ACOS: return acosf(a < -1.0f ? -1.0f : a > 1.0f ? 1.0f : a);
    case FN_ATAN: return atanf(a);
    case FN_EXP: return expf(a);
    case FN_LOG: return a > 0.0f ? logf(a) : -HUGE_VALF;
    case FN_EXP2: return ex2(a);
    case FN_LOG2: return lg2(a);
    case FN_SQRT: return a > 0.0f ? sqrtf(a) : 0.0f;
    case FN_RSQ: return a > 0.0f ? 1.0f / sqrtf(a) : HUGE_VALF;
    case FN_SIGN: return a > 0.0f ? 1.0f : a < 0.0f ? -1.0f : 0.0f;
    case FN_CEIL: return ceilf(a);
    case FN_TRUNC: return a < 0.0f ? ceilf(a) : floorf(a);
    case FN_SIN: return sinf(a);
    case FN_COS: return cosf(a);
    case FN_RCP: return a != 0.0f ? 1.0f / a : HUGE_VALF;
    case FN_ATAN2: return atan2f(a, b);
    case FN_POW: return (GLfloat)pow((double)a, (double)b);
    default: /* FN_MOD */ return b != 0.0f ? a - b * floorf(a / b) : 0.0f;
  }
}

/* Gives function fn (FN_) of a and b, for the constants of the GLSL
 * compiler (see progir.h). */
GLfloat sgl_fn_eval(int fn, GLfloat a, GLfloat b) { return function(fn, a, b); }

/* Gives a hash of the lattice point p (n coordinates) and seed: a value
 * from 0 to 2^32 - 1. */
static uint32_t noise_hash(const int32_t *p, int n, int seed) {
  uint32_t h = 0x9E3779B9u * (uint32_t)(seed + 1);
  int i;
  for (i = 0; i < n; i++) {
    h ^= (uint32_t)p[i] * 0x85EBCA6Bu;
    h = (h << 13) | (h >> 19);
    h = h * 5u + 0xE6546B64u;
  }
  h ^= h >> 16;
  h *= 0x7FEB352Du;
  h ^= h >> 15;
  h *= 0x846CA68Bu;
  h ^= h >> 16;
  return h;
}

/* Gives GLSL noise (gradient noise) of the first n components of v for
 * the output component seed: a value from -1 to 1 that changes
 * smoothly, that is 0 at each integer point, and that is the same for
 * each run. Each corner of the cell has a gradient from the hash. */
static GLfloat noise(const GLfloat *v, int n, int seed) {
  int32_t base[4], corner[4];
  GLfloat f[4], w[4], sum = 0.0f;
  int i, c;
  if (n < 1) n = 1;
  if (n > 4) n = 4;
  for (i = 0; i < n; i++) {
    GLfloat fl = floorf(v[i]);
    base[i] = (int32_t)fl;
    f[i] = v[i] - fl;
    /* The quintic fade 6t^5 - 15t^4 + 10t^3: the noise is C2. */
    w[i] = f[i] * f[i] * f[i] * (f[i] * (f[i] * 6.0f - 15.0f) + 10.0f);
  }
  for (c = 0; c < (1 << n); c++) {
    GLfloat dot = 0.0f, weight = 1.0f;
    uint32_t h;
    for (i = 0; i < n; i++) corner[i] = base[i] + ((c >> i) & 1);
    h = noise_hash(corner, n, seed);
    for (i = 0; i < n; i++) {
      /* A gradient component from -1 to 1 (8 bits of the hash each). */
      GLfloat g = (GLfloat)((h >> (8 * i)) & 0xFF) * (2.0f / 255.0f) - 1.0f;
      int bit = (c >> i) & 1;
      dot += g * (f[i] - (GLfloat)bit);
      weight *= bit ? w[i] : 1.0f - w[i];
    }
    sum += weight * dot;
  }
  /* The largest value of the sum is less than sqrt(n) / 2: scale it to
   * about [-1, 1], and clamp. */
  sum *= 2.0f / sqrtf((GLfloat)n);
  return sum < -1.0f ? -1.0f : (sum > 1.0f ? 1.0f : sum);
}

/* The most jumps of one run of a GLSL program: a loop that does not end
 * stops here. */
#define MAX_JUMPS 65536L

/* Runs program p (see sgl.h). */
int sgl_program_run(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4], sgl_sampler sample,
                    void *user) {
  GLfloat tmp[SGL_MAX_RUN_TEMPS][4];
  memset(tmp, 0, sizeof(GLfloat) * 4 * (size_t)(p->ntemps ? p->ntemps : 1));
  return sgl_program_run_temps(p, in, out, sample, user, tmp);
}

/* The results of step. */
enum { STEP_NEXT, STEP_JUMP, STEP_KILL };

/* Runs instruction x of program p (not OP_JMP) with the inputs in, the
 * temporaries tmp, the outputs out and the address register *a0. deriv
 * is the value of OP_DDX or OP_DDY, or NULL for 0. Gives STEP_JUMP when
 * OP_JZ jumps, STEP_KILL when OP_KIL kills the fragment, else
 * STEP_NEXT. */
static SGL_ALWAYS_INLINE int step(const sgl_program *p, const inst *x, const GLfloat (*in)[4], GLfloat (*tmp)[4],
                                  GLfloat (*out)[4], int *a0, sgl_sampler sample, void *user,
                                  const GLfloat *deriv) {
  GLfloat a[4], b[4], c[4], r[4];
  GLfloat *dst;
  int k;
  fetch_src(p, &x->s[0], in, tmp, *a0, a);
  switch (x->op) {
    /* Unit 1: the address is an int (GLSL). */
    case OP_ARL: *a0 = x->unit ? (int)(int32_t)bits_of(a[0]) : (int)floorf(a[0]); return STEP_NEXT;
    case OP_IOP1: iop4(x->unit, a, a, r); break;
    case OP_JZ: return a[0] == 0.0f ? STEP_JUMP : STEP_NEXT;
    case OP_FN1: for (k = 0; k < 4; k++) r[k] = function(x->unit, a[k], 0.0f); break;
    case OP_KIL:
      return a[0] < 0.0f || a[1] < 0.0f || a[2] < 0.0f || a[3] < 0.0f ? STEP_KILL : STEP_NEXT;
    case OP_ABS: for (k = 0; k < 4; k++) r[k] = fabsf(a[k]); break;
    /* GLSL dFdx and dFdy: the difference to the next pixel, which the
     * caller gives (0 for one pixel alone). */
    case OP_DDX: case OP_DDY:
      if (deriv)
        memcpy(r, deriv, sizeof r);
      else
        r[0] = r[1] = r[2] = r[3] = 0.0f;
      break;
    case OP_NOISE: for (k = 0; k < 4; k++) r[k] = noise(a, x->unit, k); break;
    case OP_FLR: for (k = 0; k < 4; k++) r[k] = floorf(a[k]); break;
    case OP_FRC: for (k = 0; k < 4; k++) r[k] = a[k] - floorf(a[k]); break;
    case OP_MOV: case OP_SWZ: memcpy(r, a, sizeof r); break;
    case OP_LIT: {
      GLfloat x0 = a[0] > 0.0f ? a[0] : 0.0f, y0 = a[1] > 0.0f ? a[1] : 0.0f, w = a[3];
      if (w < -128.0f) w = -128.0f;
      if (w > 128.0f) w = 128.0f;
      r[0] = 1.0f;
      r[1] = x0;
      r[2] = a[0] > 0.0f ? (y0 > 0.0f ? ex2(w * lg2(y0)) : (w == 0.0f ? 1.0f : 0.0f)) : 0.0f;
      r[3] = 1.0f;
      break;
    }
    case OP_EX2: r[0] = r[1] = r[2] = r[3] = ex2(a[0]); break;
    case OP_LG2: r[0] = r[1] = r[2] = r[3] = lg2(a[0]); break;
    case OP_RCP: r[0] = r[1] = r[2] = r[3] = a[0] != 0.0f ? 1.0f / a[0] : HUGE_VALF; break;
    case OP_RSQ: r[0] = r[1] = r[2] = r[3] = a[0] != 0.0f ? 1.0f / sqrtf(fabsf(a[0])) : HUGE_VALF; break;
    case OP_SIN: r[0] = r[1] = r[2] = r[3] = sinf(a[0]); break;
    case OP_COS: r[0] = r[1] = r[2] = r[3] = cosf(a[0]); break;
    case OP_SCS:
      r[0] = cosf(a[0]);
      r[1] = sinf(a[0]);
      r[2] = r[3] = 0.0f;
      break;
    case OP_EXP: {
      GLfloat f = floorf(a[0]);
      r[0] = ex2(f);
      r[1] = a[0] - f;
      r[2] = ex2(a[0]);
      r[3] = 1.0f;
      break;
    }
    case OP_LOG: {
      GLfloat v = fabsf(a[0]), e = floorf(lg2(v));
      r[0] = e;
      r[1] = v / ex2(e);
      r[2] = lg2(v);
      r[3] = 1.0f;
      break;
    }
    case OP_TEX: case OP_TXB: case OP_TXP: case OP_TXL: case OP_TXQ: {
      GLfloat arg[2][4];
      int op = x->op == OP_TXB ? 1 : x->op == OP_TXP ? 2 : x->op == OP_TXL ? 3 : x->op == OP_TXQ ? SGL_SAMPLE_SIZE : 0;
      if (!sample) {
        r[0] = r[1] = r[2] = 0.0f, r[3] = 1.0f;
        break;
      }
      /* GLSL 1.30: the offset and the reference of a comparison follow
       * the coordinates. */
      memcpy(arg[0], a, sizeof arg[0]);
      if (x->target & (SGL_SAMPLE_OFFSET | SGL_SAMPLE_REF)) fetch_src(p, &x->s[1], in, tmp, *a0, arg[1]);
      sample(user, p->samplers ? p->sampler_unit[x->unit] : x->unit, x->target, op, (const GLfloat(*)[4])arg, r);
      break;
    }
    default:
      fetch_src(p, &x->s[1], in, tmp, *a0, b);
      switch (x->op) {
        case OP_ADD: for (k = 0; k < 4; k++) r[k] = a[k] + b[k]; break;
        case OP_SUB: for (k = 0; k < 4; k++) r[k] = a[k] - b[k]; break;
        case OP_MUL: for (k = 0; k < 4; k++) r[k] = a[k] * b[k]; break;
        case OP_MAX: for (k = 0; k < 4; k++) r[k] = a[k] > b[k] ? a[k] : b[k]; break;
        case OP_MIN: for (k = 0; k < 4; k++) r[k] = a[k] < b[k] ? a[k] : b[k]; break;
        case OP_SGE: for (k = 0; k < 4; k++) r[k] = a[k] >= b[k] ? 1.0f : 0.0f; break;
        case OP_SLT: for (k = 0; k < 4; k++) r[k] = a[k] < b[k] ? 1.0f : 0.0f; break;
        case OP_SEQ: for (k = 0; k < 4; k++) r[k] = a[k] == b[k] ? 1.0f : 0.0f; break;
        case OP_SNE: for (k = 0; k < 4; k++) r[k] = a[k] != b[k] ? 1.0f : 0.0f; break;
        case OP_SGT: for (k = 0; k < 4; k++) r[k] = a[k] > b[k] ? 1.0f : 0.0f; break;
        case OP_SLE: for (k = 0; k < 4; k++) r[k] = a[k] <= b[k] ? 1.0f : 0.0f; break;
        case OP_DIV:
          /* A true division: 49 / 49 must give 1 for an int division. */
          for (k = 0; k < 4; k++) r[k] = b[k] != 0.0f ? a[k] / b[k] : (a[k] < 0.0f ? -HUGE_VALF : HUGE_VALF);
          break;
        case OP_FN2: for (k = 0; k < 4; k++) r[k] = function(x->unit, a[k], b[k]); break;
        case OP_IOP2: iop4(x->unit, a, b, r); break;
        case OP_DP3: r[0] = r[1] = r[2] = r[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; break;
        case OP_DP4: r[0] = r[1] = r[2] = r[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; break;
        case OP_DPH: r[0] = r[1] = r[2] = r[3] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + b[3]; break;
        case OP_DST:
          r[0] = 1.0f;
          r[1] = a[1] * b[1];
          r[2] = a[2];
          r[3] = b[3];
          break;
        case OP_POW: r[0] = r[1] = r[2] = r[3] = (GLfloat)pow((double)a[0], (double)b[0]); break;
        case OP_XPD:
          r[0] = a[1] * b[2] - a[2] * b[1];
          r[1] = a[2] * b[0] - a[0] * b[2];
          r[2] = a[0] * b[1] - a[1] * b[0];
          r[3] = 1.0f;
          break;
        default:
          fetch_src(p, &x->s[2], in, tmp, *a0, c);
          switch (x->op) {
            case OP_MAD: for (k = 0; k < 4; k++) r[k] = a[k] * b[k] + c[k]; break;
            case OP_CMP: for (k = 0; k < 4; k++) r[k] = a[k] < 0.0f ? b[k] : c[k]; break;
            default: /* OP_LRP */
              for (k = 0; k < 4; k++) r[k] = a[k] * b[k] + (1.0f - a[k]) * c[k];
              break;
          }
          break;
      }
      break;
  }
  if (x->d.rel) {
    /* GLSL: an element of a temporary array. */
    int e = *a0;
    if (e < 0 || e >= x->d.size) return STEP_NEXT;
    dst = tmp[x->d.index + e];
  } else {
    dst = x->d.file == RF_TEMP ? tmp[x->d.index] : out[x->d.index];
  }
  if (x->sat)
    for (k = 0; k < 4; k++) r[k] = r[k] < 0.0f ? 0.0f : r[k] > 1.0f ? 1.0f : r[k];
  /* A copy of the bits (see fetch_src). */
  for (k = 0; k < 4; k++)
    if (x->d.mask & (1 << k)) memcpy(&dst[k], &r[k], sizeof dst[k]);
  return STEP_NEXT;
}

static int run_from(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4], sgl_sampler sample,
                    void *user, GLfloat (*tmp)[4], int a0, int first, long jumps);

/* Runs program p as sgl_program_run does, with the temporaries in tmp
 * (p->ntemps registers). The caller sets their first values
 * and reads their last values (a vertex state program of
 * GL_NV_vertex_program). */
int sgl_program_run_temps(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4], sgl_sampler sample,
                          void *user, GLfloat (*tmp)[4]) {
  return run_from(p, in, out, sample, user, tmp, 0, 0, 0);
}

/* Runs program p (see sgl_program_run_temps) from instruction first,
 * with the address register a0 and the count of jumps so far. */
static int run_from(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4], sgl_sampler sample,
                    void *user, GLfloat (*tmp)[4], int a0, int first, long jumps) {
  int i;
  for (i = first; i < p->ncode; i++) {
    const inst *x = &p->code[i];
    if (x->op == OP_JMP) {
      if (++jumps > MAX_JUMPS) return 1;
      i = x->d.index - 1;
      continue;
    }
    switch (step(p, x, in, tmp, out, &a0, sample, user, NULL)) {
      case STEP_JUMP: i = x->d.index - 1; break;
      case STEP_KILL: return 0;
      default: break;
    }
  }
  return 1;
}

/* Runs program p (see sgl.h) for three pixels in lock step: the pixel
 * (lane 0), the pixel to its right (lane 1) and the pixel above it
 * (lane 2), with the inputs in[0], in[1] and in[2]. OP_DDX is lane 1
 * minus lane 0, and OP_DDY is lane 2 minus lane 0. Lane 0 selects the
 * jumps and the kill. Only the outputs of lane 0 go to out. After
 * p->deriv_end, no instruction needs lanes 1 and 2: lane 0 continues
 * alone. */
int sgl_program_run_quad(const sgl_program *p, GLfloat (*const in[3])[4], GLfloat (*out)[4], sgl_sampler sample,
                         void *user) {
  GLfloat tmp[3][SGL_MAX_RUN_TEMPS][4], side[2][SGL_FP_OUTPUTS][4];
  GLfloat (*outs[3])[4];
  size_t used = sizeof(GLfloat) * 4 * (size_t)(p->ntemps ? p->ntemps : 1);
  int a0[3] = {0, 0, 0}, i, l, k;
  long jumps = 0;
  for (l = 0; l < 3; l++) memset(tmp[l], 0, used);
  outs[0] = out;
  outs[1] = side[0];
  outs[2] = side[1];
  for (i = 0; i < p->ncode; i++) {
    const inst *x = &p->code[i];
    GLfloat d[4], v[3][4];
    const GLfloat *deriv = NULL;
    int res;
    if (i > p->deriv_end) return run_from(p, (const GLfloat(*)[4])in[0], out, sample, user, tmp[0], a0[0], i, jumps);
    if (x->op == OP_JMP) {
      if (++jumps > MAX_JUMPS) return 1;
      i = x->d.index - 1;
      continue;
    }
    if (x->op == OP_DDX || x->op == OP_DDY) {
      int other = x->op == OP_DDX ? 1 : 2;
      for (l = 0; l < 3; l++) fetch_src(p, &x->s[0], (const GLfloat(*)[4])in[l], tmp[l], a0[l], v[l]);
      for (k = 0; k < 4; k++) d[k] = v[other][k] - v[0][k];
      deriv = d;
    }
    /* Each lane has its own registers. Lanes 1 and 2 follow the jumps
     * of lane 0. */
    for (l = 1; l < 3; l++) step(p, x, (const GLfloat(*)[4])in[l], tmp[l], outs[l], &a0[l], sample, user, deriv);
    res = step(p, x, (const GLfloat(*)[4])in[0], tmp[0], out, &a0[0], sample, user, deriv);
    if (res == STEP_JUMP) i = x->d.index - 1;
    if (res == STEP_KILL) return 0;
  }
  return 1;
}

/* ---- The API ---- */

/* Gives the current context outside glBegin and glEnd, or records
 * GL_INVALID_OPERATION and gives NULL. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* glGenProgramsARB: gives n names that are not in use. */
void APIENTRY sgl_GenProgramsARB(GLsizei n, GLuint *programs) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    GLuint name = ++c->shared->next_program;
    while (name == 0 || find(c->shared, name)) name = ++c->shared->next_program;
    programs[i] = name;
  }
}

/* Unbinds program p from target t of c when it is bound: the binding
 * goes back to the program of name 0. */
static void unbind(sgl_context *c, int t, sgl_program *p) {
  sgl_progstate *s = c->prog;
  if (!s || s->bound[t] != p) return;
  if (p != s->def[t]) release(p);
  s->bound[t] = s->def[t];
}

/* glDeleteProgramsARB: deletes n programs. */
void APIENTRY sgl_DeleteProgramsARB(GLsizei n, const GLuint *programs) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    sgl_program **pp, *p;
    if (programs[i] == 0) continue;
    pp = &c->shared->programs[programs[i] & 63];
    while (*pp && (*pp)->name != programs[i]) pp = &(*pp)->next;
    p = *pp;
    if (!p) continue;
    *pp = p->next;
    p->next = NULL;
    p->deleted = 1;
    unbind(c, 0, p);
    unbind(c, 1, p);
    release(p);
  }
}

/* Gives the program object of name 0 for target t, made when it is not
 * there. */
static sgl_program *default_program(sgl_context *c, int t) {
  sgl_progstate *s = pstate(c);
  if (!s) return NULL;
  if (!s->def[t]) {
    s->def[t] = new_program(0, t ? GL_FRAGMENT_PROGRAM_ARB : GL_VERTEX_PROGRAM_ARB);
    if (s->bound[t] == NULL) s->bound[t] = s->def[t];
  }
  return s->def[t];
}

/* glBindProgramARB: binds a program to a target. A new name makes a
 * program. */
void APIENTRY sgl_BindProgramARB(GLenum target, GLuint program) {
  sgl_context *c = outside();
  sgl_progstate *s;
  sgl_program *p;
  int t = which_of(target);
  if (!c) return;
  if (t < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!default_program(c, t)) return;
  s = c->prog;
  if (program == 0) {
    p = s->def[t];
  } else {
    p = find(c->shared, program);
    if (!p) {
      p = new_program(program, target);
      if (!p) return;
      p->next = c->shared->programs[program & 63];
      c->shared->programs[program & 63] = p;
    } else if (p->target != target) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  }
  if (s->bound[t] == p) return;
  if (p != s->def[t]) p->refs++;
  if (s->bound[t] != s->def[t]) release(s->bound[t]);
  s->bound[t] = p;
}

/* glIsProgramARB: tells if program is the name of a program. */
GLboolean APIENTRY sgl_IsProgramARB(GLuint program) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return GL_FALSE;
  }
  return program != 0 && find(c->shared, program) ? GL_TRUE : GL_FALSE;
}

/* Gives the program bound to target, or NULL after an error. */
static sgl_program *bound_of(sgl_context *c, GLenum target) {
  int t = which_of(target);
  if (t < 0) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  if (!default_program(c, t)) return NULL;
  return c->prog->bound[t];
}

/* glProgramStringARB: sets the text of the bound program and compiles
 * it. An error leaves the old program, and sets the error position and
 * string. */
void APIENTRY sgl_ProgramStringARB(GLenum target, GLenum format, GLsizei len, const void *string) {
  sgl_context *c = outside();
  sgl_program *p, tmp;
  char *copy;
  if (!c) return;
  if (!(p = bound_of(c, target))) return;
  if (format != GL_PROGRAM_FORMAT_ASCII_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (len < 0 || (len > 0 && !string)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  copy = (char *)malloc((size_t)len + 1);
  if (!copy) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  if (len) memcpy(copy, string, (size_t)len);
  copy[len] = 0;
  /* Compile into a copy, so that an error keeps the old program. */
  memset(&tmp, 0, sizeof tmp);
  tmp.target = p->target;
  tmp.string = copy;
  tmp.length = len;
  if (!compile(c, c->prog, &tmp)) {
    free(copy);
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  free(p->string);
  p->string = copy;
  p->length = len;
  install(p, &tmp);
}

/* ---- The programs that softgl makes ----
 *
 * GL_NV_vertex_program, GL_NV_register_combiners and
 * GL_ATI_fragment_shader are changed into the text of ARB programs,
 * and these functions compile that text. */

/* Adds text to b, in the format of printf. */
void sgl_strbuf_printf(sgl_strbuf *b, const char *fmt, ...) {
  va_list ap;
  int n;
  if (b->fail) return;
  for (;;) {
    size_t room = b->cap - b->n;
    va_start(ap, fmt);
    n = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? room : 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
      b->fail = 1;
      return;
    }
    if (b->s && (size_t)n < room) {
      b->n += (size_t)n;
      return;
    }
    {
      size_t cap = b->cap ? b->cap * 2 : 1024;
      char *s;
      while (cap < b->n + (size_t)n + 1) cap *= 2;
      s = (char *)realloc(b->s, cap);
      if (!s) {
        b->fail = 1;
        return;
      }
      b->s = s;
      b->cap = cap;
    }
  }
}

/* Compiles text (len bytes) as a program of target (GL_VERTEX_PROGRAM_ARB
 * or GL_FRAGMENT_PROGRAM_ARB) into tmp. Gives 1 when it is valid. The
 * error position and string of the context do not change. */
static int compile_text(sgl_context *c, GLenum target, const char *text, size_t len, sgl_program *tmp) {
  sgl_progstate *s = pstate(c), keep;
  int ok;
  if (!s) return 0;
  keep = *s;
  memset(tmp, 0, sizeof *tmp);
  tmp->target = target;
  tmp->string = (char *)text;
  tmp->length = (GLsizei)len;
  ok = compile(c, s, tmp);
  s->error_pos = keep.error_pos;
  memcpy(s->error, keep.error, sizeof s->error);
  tmp->string = NULL;
  return ok;
}

/* Makes a program without a name from the text of an ARB program (see
 * sgl.h). Gives NULL when the text is not valid. */
sgl_program *sgl_program_make(sgl_context *c, GLenum target, const char *text) {
  sgl_program tmp, *p;
  if (!compile_text(c, target, text, strlen(text), &tmp)) return NULL;
  p = new_program(0, target);
  if (!p) {
    free_code(&tmp);
    return NULL;
  }
  install(p, &tmp);
  return p;
}

/* Lets go of a program of sgl_program_make. */
void sgl_program_unref(sgl_program *p) { release(p); }

/* Makes an empty program object for the GLSL linker (see glsl.h). */
sgl_program *sgl_program_new_glsl(GLenum target) { return new_program(0, target); }

/* Sets local parameter i of program p (a program of sgl_program_make
 * reads its changing values from the local parameters). */
void sgl_program_set_local(sgl_program *p, int i, const GLfloat v[4]) { memcpy(p->local[i], v, 16); }

/* Gives the number of temporaries of program p. */
int sgl_program_temps(const sgl_program *p) { return p->ntemps; }

/* Gives the program of name id, or NULL. */
sgl_program *sgl_program_find(sgl_context *c, GLuint id) { return id ? find(c->shared, id) : NULL; }

/* Gives the target of program p. */
GLenum sgl_program_target(const sgl_program *p) { return p->target; }

/* Tells if program p has a valid program. */
int sgl_program_valid(const sgl_program *p) { return p->valid; }

/* Gives the text of program p and its length in *len. */
const char *sgl_program_string(const sgl_program *p, GLsizei *len) {
  *len = p->length;
  return p->string;
}

/* Records an error of a program text at byte pos (see sgl.h). */
void sgl_program_error(sgl_context *c, GLint pos, const char *msg) {
  sgl_progstate *s = pstate(c);
  if (!s) return;
  s->error_pos = pos;
  copy_str(s->error, sizeof s->error, msg);
}

/* Loads program id of target with the text of the program (len bytes,
 * kept for glGetProgramStringNV) and the ARB text arb that has its
 * meaning (glLoadProgramNV). A new name makes a program. Gives 0 with
 * GL_INVALID_OPERATION when the target is not that of the program or
 * when arb is not valid; the old program stays then. */
int sgl_program_load(sgl_context *c, GLuint id, GLenum target, const char *text, GLsizei len, const char *arb) {
  sgl_program tmp, *p = find(c->shared, id);
  char *copy;
  if (p && p->target != target) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  if (!compile_text(c, target == GL_VERTEX_STATE_PROGRAM_NV ? GL_VERTEX_PROGRAM_ARB : target, arb, strlen(arb),
                    &tmp)) {
    sgl_program_error(c, len, "the program is not valid");
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  copy = (char *)malloc((size_t)len + 1);
  if (!copy) {
    free_code(&tmp);
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  memcpy(copy, text, (size_t)len);
  copy[len] = 0;
  if (!p) {
    p = new_program(id, target);
    if (!p) {
      free(copy);
      free_code(&tmp);
      return 0;
    }
    p->next = c->shared->programs[id & 63];
    c->shared->programs[id & 63] = p;
  }
  free(p->string);
  p->string = copy;
  p->length = len;
  install(p, &tmp);
  sgl_program_error(c, -1, "");
  return 1;
}

/* Gives environment parameter i of target t (0: vertex, 1: fragment),
 * or NULL when there is no memory. */
GLfloat *sgl_program_env(sgl_context *c, int t, int i) {
  sgl_progstate *s = pstate(c);
  return s ? s->env[t][i] : NULL;
}

/* Reads the values of the parameters of program p of target t (0 or
 * 1) before a run. */
void sgl_program_load_params(sgl_context *c, sgl_program *p, int t) {
  if (pstate(c)) load_params(c, p, t);
}

/* Gives the parameter index of glProgramEnvParameter or
 * glProgramLocalParameter, the target index in *t, or -1 after an
 * error. */
static int param_target(sgl_context *c, GLenum target, GLuint index, int local, int *t) {
  *t = which_of(target);
  if (*t < 0) {
    sgl_error(GL_INVALID_ENUM);
    return -1;
  }
  if (index >= (GLuint)(local ? SGL_MAX_PROGRAM_LOCAL : SGL_MAX_PROGRAM_ENV)) {
    sgl_error(GL_INVALID_VALUE);
    return -1;
  }
  if (!pstate(c)) return -1;
  return (int)index;
}

/* glProgramEnvParameter4fARB: sets an environment parameter of a target. */
void APIENTRY sgl_ProgramEnvParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z,
                                           GLfloat w) {
  sgl_context *c = outside();
  int t, i;
  if (!c || (i = param_target(c, target, index, 0, &t)) < 0) return;
  c->prog->env[t][i][0] = x;
  c->prog->env[t][i][1] = y;
  c->prog->env[t][i][2] = z;
  c->prog->env[t][i][3] = w;
}

/* glProgramLocalParameter4fARB: sets a local parameter of the bound
 * program of a target. */
void APIENTRY sgl_ProgramLocalParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z,
                                             GLfloat w) {
  sgl_context *c = outside();
  sgl_program *p;
  int t, i;
  if (!c || (i = param_target(c, target, index, 1, &t)) < 0) return;
  if (!(p = bound_of(c, target))) return;
  p->local[i][0] = x;
  p->local[i][1] = y;
  p->local[i][2] = z;
  p->local[i][3] = w;
}

/* glGetProgramEnvParameterfvARB: gives an environment parameter. */
void APIENTRY sgl_GetProgramEnvParameterfvARB(GLenum target, GLuint index, GLfloat *params) {
  sgl_context *c = outside();
  int t, i;
  if (!c || (i = param_target(c, target, index, 0, &t)) < 0) return;
  memcpy(params, c->prog->env[t][i], 16);
}

/* glGetProgramEnvParameterdvARB: as glGetProgramEnvParameterfvARB, as
 * doubles. */
void APIENTRY sgl_GetProgramEnvParameterdvARB(GLenum target, GLuint index, GLdouble *params) {
  GLfloat f[4] = {0, 0, 0, 0};
  int k;
  sgl_GetProgramEnvParameterfvARB(target, index, f);
  for (k = 0; k < 4; k++) params[k] = f[k];
}

/* glGetProgramLocalParameterfvARB: gives a local parameter of the bound
 * program. */
void APIENTRY sgl_GetProgramLocalParameterfvARB(GLenum target, GLuint index, GLfloat *params) {
  sgl_context *c = outside();
  sgl_program *p;
  int t, i;
  if (!c || (i = param_target(c, target, index, 1, &t)) < 0) return;
  if (!(p = bound_of(c, target))) return;
  memcpy(params, p->local[i], 16);
}

/* glGetProgramLocalParameterdvARB: as glGetProgramLocalParameterfvARB,
 * as doubles. */
void APIENTRY sgl_GetProgramLocalParameterdvARB(GLenum target, GLuint index, GLdouble *params) {
  GLfloat f[4] = {0, 0, 0, 0};
  int k;
  sgl_GetProgramLocalParameterfvARB(target, index, f);
  for (k = 0; k < 4; k++) params[k] = f[k];
}

/* glGetProgramivARB: gives a value of the bound program of a target, or
 * a limit of the target. */
void APIENTRY sgl_GetProgramivARB(GLenum target, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  sgl_program *p;
  int frag;
  if (!c || !(p = bound_of(c, target))) return;
  frag = target == GL_FRAGMENT_PROGRAM_ARB;
  switch (pname) {
    case GL_PROGRAM_LENGTH_ARB: *params = p->length; break;
    case GL_PROGRAM_FORMAT_ARB: *params = GL_PROGRAM_FORMAT_ASCII_ARB; break;
    case GL_PROGRAM_BINDING_ARB: *params = (GLint)p->name; break;
    case GL_PROGRAM_INSTRUCTIONS_ARB: case GL_PROGRAM_NATIVE_INSTRUCTIONS_ARB: *params = p->ncode; break;
    case GL_MAX_PROGRAM_INSTRUCTIONS_ARB: case GL_MAX_PROGRAM_NATIVE_INSTRUCTIONS_ARB:
      *params = SGL_MAX_PROGRAM_INSTRUCTIONS;
      break;
    case GL_PROGRAM_TEMPORARIES_ARB: case GL_PROGRAM_NATIVE_TEMPORARIES_ARB: *params = p->ntemps; break;
    case GL_MAX_PROGRAM_TEMPORARIES_ARB: case GL_MAX_PROGRAM_NATIVE_TEMPORARIES_ARB:
      *params = SGL_MAX_PROGRAM_TEMPS;
      break;
    case GL_PROGRAM_PARAMETERS_ARB: case GL_PROGRAM_NATIVE_PARAMETERS_ARB: *params = p->nparams; break;
    case GL_MAX_PROGRAM_PARAMETERS_ARB: case GL_MAX_PROGRAM_NATIVE_PARAMETERS_ARB:
      *params = SGL_MAX_PROGRAM_PARAMS;
      break;
    case GL_PROGRAM_ATTRIBS_ARB: case GL_PROGRAM_NATIVE_ATTRIBS_ARB: *params = p->nattribs; break;
    case GL_MAX_PROGRAM_ATTRIBS_ARB: case GL_MAX_PROGRAM_NATIVE_ATTRIBS_ARB:
      *params = frag ? SGL_FP_IN_TEX0 + SGL_MAX_TEXTURE_UNITS : SGL_MAX_VERTEX_ATTRIBS;
      break;
    case GL_PROGRAM_ADDRESS_REGISTERS_ARB: case GL_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB:
      *params = frag ? 0 : p->naddr;
      break;
    case GL_MAX_PROGRAM_ADDRESS_REGISTERS_ARB: case GL_MAX_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB:
      *params = frag ? 0 : 1;
      break;
    case GL_MAX_PROGRAM_LOCAL_PARAMETERS_ARB: *params = SGL_MAX_PROGRAM_LOCAL; break;
    case GL_MAX_PROGRAM_ENV_PARAMETERS_ARB: *params = SGL_MAX_PROGRAM_ENV; break;
    case GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB: *params = 1; break;
    case GL_PROGRAM_ALU_INSTRUCTIONS_ARB: case GL_PROGRAM_NATIVE_ALU_INSTRUCTIONS_ARB:
    case GL_PROGRAM_TEX_INSTRUCTIONS_ARB: case GL_PROGRAM_NATIVE_TEX_INSTRUCTIONS_ARB:
    case GL_PROGRAM_TEX_INDIRECTIONS_ARB: case GL_PROGRAM_NATIVE_TEX_INDIRECTIONS_ARB:
    case GL_MAX_PROGRAM_ALU_INSTRUCTIONS_ARB: case GL_MAX_PROGRAM_NATIVE_ALU_INSTRUCTIONS_ARB:
    case GL_MAX_PROGRAM_TEX_INSTRUCTIONS_ARB: case GL_MAX_PROGRAM_NATIVE_TEX_INSTRUCTIONS_ARB:
    case GL_MAX_PROGRAM_TEX_INDIRECTIONS_ARB: case GL_MAX_PROGRAM_NATIVE_TEX_INDIRECTIONS_ARB:
      if (!frag) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (pname == GL_PROGRAM_ALU_INSTRUCTIONS_ARB || pname == GL_PROGRAM_NATIVE_ALU_INSTRUCTIONS_ARB)
        *params = p->nalu;
      else if (pname == GL_PROGRAM_TEX_INSTRUCTIONS_ARB || pname == GL_PROGRAM_NATIVE_TEX_INSTRUCTIONS_ARB)
        *params = p->ntex;
      else if (pname == GL_PROGRAM_TEX_INDIRECTIONS_ARB || pname == GL_PROGRAM_NATIVE_TEX_INDIRECTIONS_ARB)
        *params = p->valid ? p->nindirect : 0;
      else
        *params = SGL_MAX_PROGRAM_INSTRUCTIONS;
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetProgramStringARB: gives the text of the bound program. */
void APIENTRY sgl_GetProgramStringARB(GLenum target, GLenum pname, void *string) {
  sgl_context *c = outside();
  sgl_program *p;
  if (!c || !(p = bound_of(c, target))) return;
  if (pname != GL_PROGRAM_STRING_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (p->length) memcpy(string, p->string, (size_t)p->length);
}

/* Gives a value of glGet for the programs (see sgl.h). Gives the number
 * of values, or 0 when pname is not one of them. */
int sgl_program_get(sgl_context *c, GLenum pname, GLfloat *v) {
  switch (pname) {
    case GL_PROGRAM_ERROR_POSITION_ARB: v[0] = c->prog ? (GLfloat)c->prog->error_pos : -1.0f; return 1;
    case GL_MAX_VERTEX_ATTRIBS_ARB: v[0] = SGL_MAX_VERTEX_ATTRIBS; return 1;
    case GL_MAX_PROGRAM_MATRICES_ARB: v[0] = SGL_MAX_PROGRAM_MATRICES; return 1;
    case GL_MAX_PROGRAM_MATRIX_STACK_DEPTH_ARB: v[0] = SGL_PROGRAM_MATRIX_DEPTH; return 1;
    case GL_MAX_TEXTURE_COORDS_ARB: case GL_MAX_TEXTURE_IMAGE_UNITS_ARB:
      v[0] = SGL_MAX_TEXTURE_UNITS;
      return 1;
    case GL_VERTEX_PROGRAM_BINDING_NV: {
      sgl_program *p = sgl_program_bound(c, 0);
      v[0] = p ? (GLfloat)p->name : 0.0f;
      return 1;
    }
    default: return 0;
  }
}

/* Gives the error string of the last glProgramStringARB. */
const char *sgl_program_error_string(sgl_context *c) { return c->prog ? c->prog->error : ""; }

/* ---- The generic vertex attributes ---- */

/* Sets the fixed attribute that generic attribute index aliases (0 the
 * position, 2 the normal, 3 the color, 4 the secondary color, 5 the fog
 * coordinate and 8 and more the texture coordinates). Attribute 0 gives
 * a vertex. Gives 0 when index aliases no fixed attribute. */
static int set_alias_attrib(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  switch (index) {
    case SGL_VP_IN_POS: sgl_Vertex4f(x, y, z, w); return 1;
    case SGL_VP_IN_NORMAL: sgl_Normal3f(x, y, z); return 1;
    case SGL_VP_IN_COLOR0: sgl_Color4f(x, y, z, w); return 1;
    case SGL_VP_IN_COLOR1: sgl_SecondaryColor3f(x, y, z); return 1;
    case SGL_VP_IN_FOG: sgl_FogCoordf(x); return 1;
    default:
      if (index >= SGL_VP_IN_TEX0 && index < SGL_VP_IN_TEX0 + SGL_MAX_TEXTURE_UNITS) {
        sgl_MultiTexCoord4f(GL_TEXTURE0 + (index - SGL_VP_IN_TEX0), x, y, z, w);
        return 1;
      }
      return 0;
  }
}

/* glVertexAttrib4fARB: sets a generic vertex attribute. The attributes
 * that alias the fixed attributes set them (see set_alias_attrib). */
void APIENTRY sgl_VertexAttrib4fARB(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  sgl_context *c = sgl_ctx;
  GLfloat *v;
  if (index >= SGL_MAX_VERTEX_ATTRIBS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (set_alias_attrib(index, x, y, z, w)) return;
  v = c->a.vattrib[index];
  v[0] = x;
  v[1] = y;
  v[2] = z;
  v[3] = w;
  c->a.vattrib_int &= ~(1u << index);
}

/* Sets generic attribute index to the integer bits v (OpenGL 3.0).
 * Parameters:
 *   index   the attribute.
 *   v       the four values, as bits.
 *   is_signed  1 when the values are GLint, 0 when GLuint.
 * An attribute that aliases a fixed attribute keeps floats, because the
 * fixed functions use floats: the values change to float there. */
static void set_int_attrib(GLuint index, const uint32_t v[4], int is_signed) {
  sgl_context *c = sgl_ctx;
  GLfloat f[4];
  int k;
  if (index >= SGL_MAX_VERTEX_ATTRIBS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (k = 0; k < 4; k++) f[k] = is_signed ? (GLfloat)(int32_t)v[k] : (GLfloat)v[k];
  if (set_alias_attrib(index, f[0], f[1], f[2], f[3])) return;
  memcpy(c->a.vattrib[index], v, 16);
  c->a.vattrib_int |= 1u << index;
}

/* glVertexAttribI4i: sets a generic attribute to four signed integers. */
void APIENTRY sgl_VertexAttribI4i(GLuint index, GLint x, GLint y, GLint z, GLint w) {
  uint32_t v[4];
  v[0] = (uint32_t)x;
  v[1] = (uint32_t)y;
  v[2] = (uint32_t)z;
  v[3] = (uint32_t)w;
  set_int_attrib(index, v, 1);
}

/* glVertexAttribI4ui: sets a generic attribute to four unsigned integers. */
void APIENTRY sgl_VertexAttribI4ui(GLuint index, GLuint x, GLuint y, GLuint z, GLuint w) {
  uint32_t v[4];
  v[0] = x;
  v[1] = y;
  v[2] = z;
  v[3] = w;
  set_int_attrib(index, v, 0);
}

/* Gives the current value of generic attribute i in out. */
static void current_attrib(sgl_context *c, int i, GLfloat out[4]) {
  const sgl_attrib *a = &c->a;
  switch (i) {
    case SGL_VP_IN_POS: out[0] = out[1] = out[2] = 0.0f; out[3] = 1.0f; break;
    case SGL_VP_IN_NORMAL: memcpy(out, a->normal, 12); out[3] = 1.0f; break;
    case SGL_VP_IN_COLOR0: memcpy(out, a->color, 16); break;
    case SGL_VP_IN_COLOR1: memcpy(out, a->color2, 16); break;
    case SGL_VP_IN_FOG: out[0] = a->fog_coord; out[1] = out[2] = 0.0f; out[3] = 1.0f; break;
    default:
      if (i >= SGL_VP_IN_TEX0 && i < SGL_VP_IN_TEX0 + SGL_MAX_TEXTURE_UNITS)
        memcpy(out, a->tex[i - SGL_VP_IN_TEX0], 16);
      else
        memcpy(out, a->vattrib[i], 16);
      break;
  }
}

/* Fills the inputs of a vertex program for a vertex at obj from the
 * current attributes (see sgl.h). */
void sgl_program_inputs(sgl_context *c, const GLfloat obj[4], GLfloat (*in)[4]) {
  const sgl_program *p = c->vp;
  int32_t id = c->vertex_id;
  int i, k;
  for (i = 0; i < SGL_MAX_VERTEX_ATTRIBS; i++)
    if (p->inputs & (1u << i)) current_attrib(c, i, in[i]);
  memcpy(in[SGL_VP_IN_POS], obj, 16);
  /* The int inputs hold bits. */
  memcpy(in[SGL_VP_IN_VERTEXID], &id, sizeof id);
  /* An attribute from glVertexAttribI* holds bits; the others change. */
  if ((p->int_inputs | p->uint_inputs) & ~c->a.vattrib_int)
    for (i = 0; i < SGL_MAX_VERTEX_ATTRIBS; i++) {
      int iop = p->int_inputs & (1u << i) ? IOP_F2I : p->uint_inputs & (1u << i) ? IOP_F2U : -1;
      if (iop < 0 || (c->a.vattrib_int & (1u << i))) continue;
      for (k = 0; k < 4; k++) {
        uint32_t w = sgl_iop_eval(iop, bits_of(in[i][k]), 0u);
        memcpy(&in[i][k], &w, sizeof w);
      }
    }
}

/* GLSL 1.30: gives the varying slots of fragment program p that are
 * flat and noperspective (bits from slot 0). */
void sgl_program_interp(const sgl_program *p, unsigned *flat, unsigned *noperspective) {
  *flat = p ? p->var_flat : 0u;
  *noperspective = p ? p->var_noperspective : 0u;
}

/* glVertexAttribPointerARB: sets the array of a generic attribute. */
void APIENTRY sgl_VertexAttribPointerARB(GLuint index, GLint size, GLenum type, GLboolean normalized,
                                         GLsizei stride, const void *pointer) {
  sgl_context *c = sgl_ctx;
  sgl_array *a;
  if (index >= SGL_MAX_VERTEX_ATTRIBS || size < 1 || size > 4 || stride < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  type = sgl_array_type(type);
  switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_INT:
    case GL_UNSIGNED_INT: case GL_FLOAT: case GL_DOUBLE: case GL_HALF_FLOAT: case GL_FIXED: break;
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  a = &c->c.attrib[index];
  a->size = size;
  a->type = type;
  a->stride = stride;
  a->pointer = pointer;
  a->normalized = normalized;
  a->integer = GL_FALSE;
  sgl_buffer_set(&a->buf, c->c.array_buffer);
}

/* glVertexAttribIPointer (OpenGL 3.0): sets an array of integers for a
 * generic attribute. The values go to the int and uint inputs of the
 * shader without a change to float. */
void APIENTRY sgl_VertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride,
                                       const void *pointer) {
  switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_INT:
    case GL_UNSIGNED_INT: break;
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  if (index >= SGL_MAX_VERTEX_ATTRIBS || size < 1 || size > 4 || stride < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  sgl_VertexAttribPointerARB(index, size, type, GL_FALSE, stride, pointer);
  sgl_ctx->c.attrib[index].integer = GL_TRUE;
}

/* Sets the enable of the array of a generic attribute. */
static void enable_attrib(GLuint index, GLboolean on) {
  if (index >= SGL_MAX_VERTEX_ATTRIBS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  sgl_ctx->c.attrib[index].enabled = on;
}

/* glEnableVertexAttribArrayARB: turns on the array of a generic attribute. */
void APIENTRY sgl_EnableVertexAttribArrayARB(GLuint index) { enable_attrib(index, GL_TRUE); }

/* glDisableVertexAttribArrayARB: turns off the array of a generic attribute. */
void APIENTRY sgl_DisableVertexAttribArrayARB(GLuint index) { enable_attrib(index, GL_FALSE); }

/* glGetVertexAttribfvARB: gives a value of a generic attribute. */
void APIENTRY sgl_GetVertexAttribfvARB(GLuint index, GLenum pname, GLfloat *params) {
  sgl_context *c = sgl_ctx;
  const sgl_array *a;
  if (index >= SGL_MAX_VERTEX_ATTRIBS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  a = &c->c.attrib[index];
  switch (pname) {
    case GL_VERTEX_ATTRIB_ARRAY_ENABLED_ARB: params[0] = a->enabled; break;
    case GL_VERTEX_ATTRIB_ARRAY_SIZE_ARB: params[0] = (GLfloat)(a->size ? a->size : 4); break;
    case GL_VERTEX_ATTRIB_ARRAY_STRIDE_ARB: params[0] = (GLfloat)a->stride; break;
    case GL_VERTEX_ATTRIB_ARRAY_TYPE_ARB: params[0] = (GLfloat)(a->type ? a->type : GL_FLOAT); break;
    case GL_VERTEX_ATTRIB_ARRAY_NORMALIZED_ARB: params[0] = a->normalized; break;
    case GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING_ARB: params[0] = a->buf ? (GLfloat)a->buf->name : 0.0f; break;
    case GL_VERTEX_ATTRIB_ARRAY_INTEGER: params[0] = a->integer; break;
    case GL_CURRENT_VERTEX_ATTRIB_ARB: {
      int k;
      if (index == 0) {
        sgl_error(GL_INVALID_OPERATION);
        return;
      }
      current_attrib(c, (int)index, params);
      /* Integer bits from glVertexAttribI* become signed values. */
      if (c->a.vattrib_int & (1u << index))
        for (k = 0; k < 4; k++) params[k] = (GLfloat)(int32_t)bits_of(params[k]);
      break;
    }
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetVertexAttribdvARB: as glGetVertexAttribfvARB, as doubles. */
void APIENTRY sgl_GetVertexAttribdvARB(GLuint index, GLenum pname, GLdouble *params) {
  GLfloat f[4] = {0, 0, 0, 0};
  int k, n = pname == GL_CURRENT_VERTEX_ATTRIB_ARB ? 4 : 1;
  sgl_GetVertexAttribfvARB(index, pname, f);
  for (k = 0; k < n; k++) params[k] = f[k];
}

/* glGetVertexAttribivARB: as glGetVertexAttribfvARB, as integers. */
void APIENTRY sgl_GetVertexAttribivARB(GLuint index, GLenum pname, GLint *params) {
  GLfloat f[4] = {0, 0, 0, 0};
  int k, n = pname == GL_CURRENT_VERTEX_ATTRIB_ARB ? 4 : 1;
  sgl_GetVertexAttribfvARB(index, pname, f);
  for (k = 0; k < n; k++) params[k] = (GLint)f[k];
}

/* Gives a value of generic attribute index as integer bits (for
 * glGetVertexAttribIiv and glGetVertexAttribIuiv). The current value of
 * an attribute from glVertexAttribI* keeps its bits; a float value
 * changes to a signed or unsigned integer as is_signed tells. */
static void get_attrib_bits(GLuint index, GLenum pname, uint32_t *params, int is_signed) {
  sgl_context *c = sgl_ctx;
  GLfloat f[4] = {0, 0, 0, 0};
  int k, n = pname == GL_CURRENT_VERTEX_ATTRIB_ARB ? 4 : 1;
  GLenum before = c->error, now;
  /* Find a new error and keep the first error. */
  c->error = GL_NO_ERROR;
  sgl_GetVertexAttribfvARB(index, pname, f);
  now = c->error;
  if (before != GL_NO_ERROR) c->error = before;
  if (now != GL_NO_ERROR) return;
  if (n == 4 && (c->a.vattrib_int & (1u << index))) {
    memcpy(params, c->a.vattrib[index], 16);
    return;
  }
  for (k = 0; k < n; k++) params[k] = is_signed ? (uint32_t)(GLint)f[k] : (GLuint)f[k];
}

/* glGetVertexAttribIiv (OpenGL 3.0): as glGetVertexAttribivARB; the
 * current value from glVertexAttribI* keeps its bits. */
void APIENTRY sgl_GetVertexAttribIiv(GLuint index, GLenum pname, GLint *params) {
  get_attrib_bits(index, pname, (uint32_t *)params, 1);
}

/* glGetVertexAttribIuiv (OpenGL 3.0): as glGetVertexAttribIiv, unsigned. */
void APIENTRY sgl_GetVertexAttribIuiv(GLuint index, GLenum pname, GLuint *params) {
  get_attrib_bits(index, pname, params, 0);
}

/* glGetVertexAttribPointervARB: gives the pointer of a generic array. */
void APIENTRY sgl_GetVertexAttribPointervARB(GLuint index, GLenum pname, void **pointer) {
  if (index >= SGL_MAX_VERTEX_ATTRIBS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (pname != GL_VERTEX_ATTRIB_ARRAY_POINTER_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  *pointer = (void *)sgl_ctx->c.attrib[index].pointer;
}
