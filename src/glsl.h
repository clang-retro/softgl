/* glsl.h - the internal interface of the GLSL 1.10 compiler of the
 * software OpenGL. The compiler has three parts:
 *
 * - glslpp.c: the lexer and the preprocessor. They change the text of
 *   a shader into a list of tokens.
 * - glslparse.c: the parser. It makes the syntax tree of a shader and
 *   finds its types and names.
 * - glslgen.c: the linker. It changes the trees of the shaders of a
 *   program into a vertex program and a fragment program for the
 *   interpreter of program.c (progir.h), with the tables of the
 *   uniforms and the attributes.
 *
 * shader.c has the shader and program objects and their functions.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_GLSL_H
#define SGL_GLSL_H

#include <stddef.h>

#include "progir.h"
#include "sgl.h"

/* The uniform registers of each stage (gl_MaxVertexUniformComponents
 * is four times this). 512 holds the 256 float, 16 integer and 16
 * boolean constants of a Direct3D 9 vertex shader. */
#ifndef SGL_MAX_GLSL_UNIFORMS
#define SGL_MAX_GLSL_UNIFORMS 512
#endif

/* ---- Memory ---- */

/* An arena: memory that is freed all at one time. */
typedef struct glsl_arena {
  struct glsl_block *first;
  int fail;                   /* there was no memory */
} glsl_arena;

void *glsl_alloc(glsl_arena *a, size_t n);
char *glsl_strdup(glsl_arena *a, const char *s, size_t n);
void glsl_arena_free(glsl_arena *a);

/* The info log of a shader or a program. */
void glsl_log(sgl_strbuf *log, const char *kind, int line, const char *fmt, ...);

/* ---- Tokens (glslpp.c) ---- */

enum {
  TK_EOF, TK_IDENT, TK_INTCONST, TK_FLOATCONST, TK_BOOLCONST,
  /* Punctuation: the text of each is in glsl_punct. */
  TK_LPAREN, TK_RPAREN, TK_LBRACKET, TK_RBRACKET, TK_LBRACE, TK_RBRACE, TK_DOT, TK_COMMA,
  TK_COLON, TK_SEMI, TK_QUESTION, TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT, TK_INC, TK_DEC,
  TK_BANG, TK_TILDE, TK_LT, TK_GT, TK_LE, TK_GE, TK_EQ, TK_NE, TK_AND, TK_OR, TK_XOR, TK_AMP,
  TK_BAR, TK_CARET, TK_SHL, TK_SHR, TK_ASSIGN, TK_ADD_ASSIGN, TK_SUB_ASSIGN, TK_MUL_ASSIGN,
  TK_DIV_ASSIGN, TK_MOD_ASSIGN, TK_SHL_ASSIGN, TK_SHR_ASSIGN, TK_AND_ASSIGN, TK_XOR_ASSIGN,
  TK_OR_ASSIGN, TK_HASH,
  TK_NEWLINE, /* only in the preprocessor */
  TK_OTHER    /* a character that is not in the language */
};

/* A token. */
typedef struct glsl_token {
  int kind;
  int line;
  const char *text;           /* the text, for identifiers and numbers */
  double fval;                /* the value of TK_FLOATCONST */
  long ival;                  /* the value of TK_INTCONST and TK_BOOLCONST */
  int is_uint;                /* GLSL 1.30: a TK_INTCONST with the suffix u */
  int noexpand;               /* a macro name that must not expand again */
  int space;                  /* a space or a comment came before it */
} glsl_token;

/* The tokens of a shader after the preprocessor. Gives NULL (and writes
 * the log) when there is an error. n is the number of tokens; the last
 * is TK_EOF. version is the version of a shader with no #version (100
 * for an OpenGL ES context, else 110); it gets the version of the
 * shader. Version 100 is GLSL ES 1.00. */
glsl_token *glsl_preprocess(glsl_arena *a, const char *src, sgl_strbuf *log, int *n, int *version);

/* ---- Types ---- */

enum {
  B_VOID, B_BOOL, B_INT, B_FLOAT, B_SAMPLER, B_STRUCT,
  B_ERROR,  /* the type of an expression with an error */
  B_UINT    /* GLSL 1.30 */
};

typedef struct glsl_struct glsl_struct;

/* A type. rows is the size of a vector (1 for a scalar), or the rows of
 * a matrix; cols is 1, or the columns of a matrix. array is 0 for a
 * value that is not an array. */
typedef struct glsl_type {
  unsigned char base, rows, cols;
  unsigned char sampler;      /* B_SAMPLER: the SGL_TT_ target */
  unsigned char shadow;       /* B_SAMPLER: a shadow sampler */
  unsigned char sint;         /* B_SAMPLER (GLSL 1.30): B_INT for isampler, B_UINT for
                               * usampler, else 0 */
  int array;
  glsl_struct *st;
} glsl_type;

/* A member of a structure. reg and comp place it in the registers of
 * the structure: comp is not 0 only in the built-in structures of the
 * OpenGL state, which put some scalars in a component of a register. */
typedef struct glsl_member {
  const char *name;
  glsl_type type;
  int reg, comp;
} glsl_member;

struct glsl_struct {
  const char *name;
  int n;
  glsl_member *m;
  int regs;                   /* the registers of one value */
};

int glsl_regs(const glsl_type *t);
int glsl_elem_regs(const glsl_type *t);
int glsl_same_type(const glsl_type *a, const glsl_type *b);
void glsl_type_name(const glsl_type *t, char *buf, size_t n);
int glsl_components(const glsl_type *t);

/* ---- The syntax tree (glslparse.c) ---- */

/* The qualifiers of a variable. */
enum {
  Q_NONE, Q_CONST, Q_ATTRIBUTE, Q_UNIFORM, Q_VARYING, /* storage */
  Q_IN, Q_OUT, Q_INOUT,                                /* parameters */
  Q_BUILTIN,                                           /* a built-in variable */
  Q_FRAGOUT                                            /* GLSL 1.30: "out" of a fragment shader */
};

/* The interpolation of a varying (GLSL 1.30). */
enum { INTERP_SMOOTH, INTERP_FLAT, INTERP_NOPERSPECTIVE };

/* The kinds of symbols. */
enum { SYM_VAR, SYM_FUNC, SYM_STRUCT };

typedef struct glsl_node glsl_node;
typedef struct glsl_symbol glsl_symbol;

/* A parameter of a function. */
typedef struct glsl_param {
  glsl_symbol *sym;           /* the variable in the body (NULL in a prototype) */
  glsl_type type;
  int qual;                   /* Q_IN, Q_OUT or Q_INOUT */
} glsl_param;

/* A symbol: a variable, a function or a structure. */
struct glsl_symbol {
  const char *name;
  int kind;
  glsl_type type;             /* a variable: its type; a function: the return type */
  int qual;
  int builtin;                /* a built-in variable: its BV_ number, else 0 */
  int readonly;               /* a variable that cannot change */
  int global;                 /* a variable at the outer level of a shader */
  int stage;                  /* the stage of the shader (0 vertex, 1 fragment) */
  int depth;                  /* the depth of its scope: 0 is the outer level */
  int interp;                 /* a varying: INTERP_ */
  /* A constant variable with a known value. */
  int has_value;
  GLfloat *value;
  GLfloat *init;              /* GLSL 1.20: the constant initializer of a uniform, or NULL */
  /* A function. */
  int nparams;
  glsl_param *params;
  glsl_node *body;            /* the definition, or NULL for a prototype */
  const char *mangled;        /* the name with the types of the parameters */
  /* The place of a variable in the code of the linker. */
  int gen, file, index;
  glsl_symbol *link;          /* a global: the symbol that has the storage in the stage */
  glsl_symbol *next;          /* the next symbol of the scope */
};

/* The kinds of nodes. */
enum {
  N_CONST,      /* a constant: value */
  N_VAR,        /* a variable: sym */
  N_FIELD,      /* a member of a structure: a, member */
  N_SWIZZLE,    /* a swizzle: a, swz, nswz */
  N_INDEX,      /* an element of an array, a matrix or a vector: a[b] */
  N_CALL,       /* a call of a function: sym, args in list */
  N_BUILTIN,    /* a call of a built-in function: op (BF_), args in list */
  N_CTOR,       /* a constructor: type, args in list */
  N_UNARY,      /* op a */
  N_BINARY,     /* a op b */
  N_ASSIGN,     /* a op= b (op is TK_ASSIGN or the operation) */
  N_PREINC, N_PREDEC, N_POSTINC, N_POSTDEC,
  N_AND, N_OR,  /* a && b, a || b */
  N_COND,       /* a ? b : c */
  N_SEQ,        /* a, b */
  /* Statements. */
  N_DECL,       /* a declaration of sym with the initializer a */
  N_EXPR,       /* an expression a */
  N_BLOCK,      /* the statements in list */
  N_IF,         /* if (a) b else c */
  N_WHILE,      /* while (a) b */
  N_DO,         /* do b while (a) */
  N_FOR,        /* for (c; a; d) b */
  N_BREAK, N_CONTINUE, N_RETURN, N_DISCARD,
  N_EMPTY,
  N_SWITCH,     /* GLSL 1.30: switch (a) b; b is a block */
  N_CASE        /* a label in the block of a switch: case a, or default (no a) */
};

struct glsl_node {
  int kind;
  int line;
  int op;
  glsl_type type;             /* the type of an expression */
  glsl_node *a, *b, *c, *d;
  glsl_node *list;            /* the first argument or statement */
  glsl_node *next;            /* the next in a list */
  glsl_symbol *sym;
  int member;                 /* N_FIELD: the member */
  unsigned char swz[4];
  int nswz;
  int is_const;               /* the value is known */
  GLfloat *value;             /* the value of a constant: glsl_components floats */
};

/* A shader after the parser. */
typedef struct glsl_unit {
  glsl_arena arena;
  int stage;                  /* 0: vertex, 1: fragment */
  int version;                /* 100 (GLSL ES 1.00), 110, 120 or 130 */
  glsl_symbol *globals;       /* the outer symbols, the last declared first; the
                               * built-in symbols come after `builtins` */
  glsl_symbol *builtins;      /* the first built-in symbol in globals */
  glsl_node *inits;           /* the declarations of the global variables, in order */
} glsl_unit;

/* Compiles the text of a shader of stage (0 vertex, 1 fragment). es is
 * 1 for an OpenGL ES context, where a shader with no #version is GLSL ES
 * 1.00 and only #version 100 is permitted. Gives NULL when it has an
 * error; the log gets the messages. */
glsl_unit *glsl_compile(int stage, const char *src, int es, sgl_strbuf *log);
void glsl_unit_free(glsl_unit *u);

/* The built-in functions (BF_). */
enum {
  BF_NONE,
  BF_RADIANS, BF_DEGREES, BF_SIN, BF_COS, BF_TAN, BF_ASIN, BF_ACOS, BF_ATAN,
  BF_POW, BF_EXP, BF_LOG, BF_EXP2, BF_LOG2, BF_SQRT, BF_INVERSESQRT,
  BF_ABS, BF_SIGN, BF_FLOOR, BF_CEIL, BF_FRACT, BF_MOD, BF_MIN, BF_MAX, BF_CLAMP, BF_MIX,
  BF_STEP, BF_SMOOTHSTEP,
  BF_LENGTH, BF_DISTANCE, BF_DOT, BF_CROSS, BF_NORMALIZE, BF_FTRANSFORM, BF_FACEFORWARD,
  BF_REFLECT, BF_REFRACT,
  BF_MATRIXCOMPMULT,
  BF_LESSTHAN, BF_LESSTHANEQUAL, BF_GREATERTHAN, BF_GREATERTHANEQUAL, BF_EQUAL, BF_NOTEQUAL,
  BF_ANY, BF_ALL, BF_NOT,
  BF_TEXTURE1D, BF_TEXTURE1DPROJ, BF_TEXTURE1DLOD, BF_TEXTURE1DPROJLOD,
  BF_TEXTURE2D, BF_TEXTURE2DPROJ, BF_TEXTURE2DLOD, BF_TEXTURE2DPROJLOD,
  BF_TEXTURE3D, BF_TEXTURE3DPROJ, BF_TEXTURE3DLOD, BF_TEXTURE3DPROJLOD,
  BF_TEXTURECUBE, BF_TEXTURECUBELOD,
  BF_SHADOW1D, BF_SHADOW1DPROJ, BF_SHADOW1DLOD, BF_SHADOW1DPROJLOD,
  BF_TEXTURE1DARRAY, BF_TEXTURE1DARRAYLOD, BF_TEXTURE2DARRAY, BF_TEXTURE2DARRAYLOD, /* GL_EXT_texture_array */
  BF_SHADOW2D, BF_SHADOW2DPROJ, BF_SHADOW2DLOD, BF_SHADOW2DPROJLOD,
  /* GLSL 1.30: the texture functions of all the samplers. */
  BF_TEXTURE, BF_TEXTUREPROJ, BF_TEXTURELOD, BF_TEXTUREPROJLOD, BF_TEXELFETCH,
  BF_TEXTUREOFFSET, BF_TEXTUREPROJOFFSET, BF_TEXTURELODOFFSET, BF_TEXTUREPROJLODOFFSET, BF_TEXELFETCHOFFSET,
  BF_TEXTUREGRAD, BF_TEXTUREPROJGRAD, BF_TEXTUREGRADOFFSET, BF_TEXTUREPROJGRADOFFSET,
  BF_TEXTURESIZE, /* the last texture function */
  BF_DFDX, BF_DFDY, BF_FWIDTH,
  BF_NOISE1, BF_NOISE2, BF_NOISE3, BF_NOISE4,
  BF_TRANSPOSE, BF_OUTERPRODUCT, /* GLSL 1.20 */
  /* GLSL 1.30 */
  BF_SINH, BF_COSH, BF_TANH, BF_ASINH, BF_ACOSH, BF_ATANH, BF_TRUNC, BF_ROUND, BF_ROUNDEVEN, BF_ISNAN, BF_ISINF,
  BF_MODF,
  BF_COUNT
};

/* The built-in variables (BV_). */
enum {
  BV_NONE,
  /* Vertex shader outputs. */
  BV_POSITION, BV_POINTSIZE, BV_CLIPVERTEX,
  BV_VERTEXID, /* GLSL 1.30: an input of the vertex shader */
  BV_CLIPDISTANCE, /* GLSL 1.30: an output of the vertex shader */
  /* Vertex shader attributes. */
  BV_VERTEX, BV_NORMAL, BV_COLOR_IN, BV_SECONDARYCOLOR_IN, BV_FOGCOORD,
  BV_MULTITEXCOORD0, /* to BV_MULTITEXCOORD0 + 7 */
  /* Varyings: outputs of the vertex shader. */
  BV_FRONTCOLOR = BV_MULTITEXCOORD0 + 8, BV_BACKCOLOR, BV_FRONTSECONDARYCOLOR,
  BV_BACKSECONDARYCOLOR, BV_TEXCOORD, BV_FOGFRAGCOORD,
  /* Fragment shader inputs. */
  BV_FRAGCOORD, BV_FRONTFACING, BV_COLOR, BV_SECONDARYCOLOR, BV_POINTCOORD,
  /* Fragment shader outputs. */
  BV_FRAGCOLOR, BV_FRAGDATA, BV_FRAGDEPTH,
  /* Uniforms of the OpenGL state. */
  BV_MODELVIEW, BV_PROJECTION, BV_MVP, BV_TEXTUREMATRIX, /* each has 4 forms: plain, inverse,
                                                         * transpose, inverse transpose */
  BV_NORMALMATRIX = BV_MODELVIEW + 16, BV_NORMALSCALE, BV_DEPTHRANGE, BV_CLIPPLANE, BV_POINT,
  BV_FRONTMATERIAL, BV_BACKMATERIAL, BV_LIGHTSOURCE, BV_LIGHTMODEL, BV_FRONTLIGHTMODELPRODUCT,
  BV_BACKLIGHTMODELPRODUCT, BV_FRONTLIGHTPRODUCT, BV_BACKLIGHTPRODUCT, BV_TEXTUREENVCOLOR,
  BV_EYEPLANES, BV_EYEPLANET, BV_EYEPLANER, BV_EYEPLANEQ, BV_OBJECTPLANES, BV_OBJECTPLANET,
  BV_OBJECTPLANER, BV_OBJECTPLANEQ, BV_FOG,
  BV_COUNT
};

/* ---- The linker (glslgen.c) ---- */

/* An active uniform of a linked program: a value of a basic type, or an
 * array of it. Each element has its own location. */
typedef struct glsl_uniform {
  char *name;                 /* the name, such as "light[2].color" or "colors" */
  glsl_type type;             /* the type of one element */
  int size;                   /* 1, or the elements of an array */
  int location;               /* the location of element 0 */
  /* The first parameter of element 0 in each stage, or -1. The elements
   * follow, each glsl_elem_regs registers. For a sampler, the first
   * sampler of each stage, or -1. */
  int param[2];
  int sampler[2];
} glsl_uniform;

/* An active attribute of a linked program. */
typedef struct glsl_attrib {
  char *name;
  glsl_type type;
  int location;
} glsl_attrib;

/* A binding of glBindAttribLocation. */
typedef struct glsl_binding {
  char *name;
  int index;
  struct glsl_binding *next;
} glsl_binding;

/* The varyings of glTransformFeedbackVaryings for a link: their names,
 * and 1 for GL_SEPARATE_ATTRIBS or 0 for GL_INTERLEAVED_ATTRIBS. */
typedef struct glsl_xfb_request {
  char **names;
  int n;
  int separate;
} glsl_xfb_request;

/* The inputs of a link other than the shaders. */
typedef struct glsl_link_opts {
  const glsl_binding *attribs;    /* glBindAttribLocation */
  const glsl_binding *fragdata;   /* glBindFragDataLocation (GLSL 1.30) */
  const glsl_xfb_request *xfb;    /* glTransformFeedbackVaryings, or NULL */
} glsl_link_opts;

/* The result of a link. */
typedef struct glsl_linked {
  sgl_program *prog[2];       /* the vertex and fragment programs, or NULL */
  glsl_uniform *uniforms;
  int nuniforms;
  int nlocations;             /* the locations of all the uniforms */
  glsl_attrib *attribs;
  int nattribs;
  /* The varyings that transform feedback captures, in the order of the
   * request, and the buffer mode of the request. */
  sgl_xfb_varying *xfb;
  int nxfb, xfb_separate;
  /* GLSL 1.30: the "out" variables of the fragment shader and their
   * draw buffers (location). */
  glsl_attrib *fragouts;
  int nfragouts;
} glsl_linked;

/* Links the vertex shaders vs[0..nvs-1] and the fragment shaders
 * fs[0..nfs-1] with the options o. Gives 1 and fills out on success;
 * gives 0 and writes the log on failure. */
int glsl_link(glsl_unit **vs, int nvs, glsl_unit **fs, int nfs, const glsl_link_opts *o, glsl_linked *out,
              sgl_strbuf *log);
void glsl_linked_free(glsl_linked *l);

/* shader.c: gives the GL type enum of a GLSL type (GL_FLOAT_VEC3 for a
 * vec3). */
GLenum glsl_type_enum(const glsl_type *t);

/* Gives component i of the constant node n as an int: an int or a uint
 * from its bits, a float cut toward 0 (glslparse.c). */
int glsl_const_int(const glsl_node *n, int i);

/* Gives the IOP_ function (see progir.h) of the binary operator op (TK_)
 * on values of base B_INT or B_UINT (glslparse.c). */
int glsl_int_iop(int op, int base);

/* program.c: makes an empty program object for the linker (free it
 * with sgl_program_unref). */
sgl_program *sgl_program_new_glsl(GLenum target);

#endif
