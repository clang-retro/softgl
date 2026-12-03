/* atifs.c - the ATI fragment shaders of the software OpenGL
 * (GL_ATI_fragment_shader).
 *
 * Between glBeginFragmentShaderATI and glEndFragmentShaderATI, softgl
 * keeps the instructions of the shader in a list. Before a primitive,
 * it writes the text of an ARB fragment program that does the work of
 * the shader, and compiles it with the parser of program.c. The program
 * changes only when the shader, the enabled texture targets or the fog
 * mode change. The constants CON_0_ATI to CON_7_ATI go to the local
 * parameters 0 to 7 of the program.
 *
 * - The registers REG_0_ATI to REG_5_ATI are temporaries r0 to r5.
 * - The color instruction and the alpha instruction of a pair read the
 *   registers before the pair writes them.
 * - The fog of OpenGL comes after the shader (an ARB_fog option). The
 *   shader replaces the texture functions and the color sum.
 *
 * The shaders are shared objects. The shader of name 0 is the default
 * shader.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

#define NREGS 6         /* REG_0_ATI to REG_5_ATI */
#define NCONSTS 8       /* CON_0_ATI to CON_7_ATI */
#define NPASSES 2
#define PAIRS_PER_PASS 8
#define MAX_OPS (NPASSES * (NREGS + 2 * PAIRS_PER_PASS))

typedef struct sgl_atifs sgl_atifs;

/* The kinds of the instructions of a shader. */
enum { K_PASS, K_SAMPLE, K_COLOR, K_ALPHA };

/* An instruction of a shader. */
typedef struct ati_op {
  int kind, pass;
  GLenum op;
  int dst;               /* the register */
  GLuint mask, mod;      /* the write mask (color) and the destination modifier */
  int nargs;
  GLuint arg[3], rep[3], amod[3];
  GLuint coord;          /* K_PASS and K_SAMPLE: TEXTUREi_ARB or REG_i_ATI */
  GLenum swizzle;
} ati_op;

/* A fragment shader object. */
struct sgl_atifs {
  struct sgl_atifs *next;
  GLuint name;
  int refs;               /* the list and the bindings */
  int valid;              /* the definition ended without an error */
  int bad;                /* an error happened in the definition */
  int nops;
  ati_op ops[MAX_OPS];
  int npasses;
  int pass_ops;           /* the current pass has color or alpha instructions */
  int pairs[NPASSES];
  int last_color;         /* the last instruction is a color instruction without an alpha instruction */
  GLuint coord_family[NPASSES][NREGS + SGL_MAX_TEXTURE_UNITS]; /* 0, or 1 + the swizzle family */
  unsigned set[NPASSES];  /* the registers that the setup of each pass writes */
  GLfloat consts[NCONSTS][4];
  unsigned const_set;     /* the constants that the shader sets */
  /* The program, and the state that made it. */
  sgl_program *prog;
  GLint tex[SGL_MAX_TEXTURE_UNITS];
  GLint fog;
};

/* Lets go of a reference to shader s, and frees it at the last. */
static void release(sgl_atifs *s) {
  if (!s || --s->refs > 0) return;
  sgl_program_unref(s->prog);
  free(s);
}

/* Frees the shaders of shared state s. */
void sgl_atifs_free_shared(sgl_shared *s) {
  while (s->ati_shaders) {
    sgl_atifs *n = s->ati_shaders->next;
    release(s->ati_shaders);
    s->ati_shaders = n;
  }
}

/* Frees the shader state of context c. */
void sgl_atifs_free(sgl_context *c) {
  release(c->ati_bound);
  c->ati_bound = NULL;
  c->ati_open = NULL;
}

/* Gives a value of glGet for the fragment shaders (see sgl.h), or 0. */
int sgl_atifs_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind) {
  (void)c;
  *kind = SGL_GET_INT;
  switch (pname) {
    case GL_NUM_FRAGMENT_REGISTERS_ATI: v[0] = NREGS; return 1;
    case GL_NUM_FRAGMENT_CONSTANTS_ATI: v[0] = NCONSTS; return 1;
    case GL_NUM_PASSES_ATI: v[0] = NPASSES; return 1;
    case GL_NUM_INSTRUCTIONS_PER_PASS_ATI: v[0] = PAIRS_PER_PASS; return 1;
    case GL_NUM_INSTRUCTIONS_TOTAL_ATI: v[0] = NPASSES * PAIRS_PER_PASS; return 1;
    case GL_NUM_INPUT_INTERPOLATOR_COMPONENTS_ATI: v[0] = 3; return 1;
    case GL_NUM_LOOPBACK_COMPONENTS_ATI: v[0] = 3; return 1;
    case GL_COLOR_ALPHA_PAIRING_ATI: v[0] = 1; *kind = SGL_GET_BOOL; return 1;
    default: return 0;
  }
}

/* ---- The API ---- */

/* Gives the shader of name in the shared state, or NULL. */
static sgl_atifs *find(sgl_context *c, GLuint name) {
  sgl_atifs *s = c->shared->ati_shaders;
  while (s && s->name != name) s = s->next;
  return s;
}

/* Makes the shader of name, in the shared state. */
static sgl_atifs *make(sgl_context *c, GLuint name) {
  sgl_atifs *s = (sgl_atifs *)calloc(1, sizeof *s);
  if (!s) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  s->name = name;
  s->refs = 1;
  s->next = c->shared->ati_shaders;
  c->shared->ati_shaders = s;
  return s;
}

/* Gives the current context outside glBegin and glEnd and outside the
 * definition of a shader, or records GL_INVALID_OPERATION and gives
 * NULL. */
static sgl_context *outside_def(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM || c->ati_open) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* Gives the shader that is defined now, or records GL_INVALID_OPERATION
 * and gives NULL. */
static sgl_atifs *open_shader(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM || !c->ati_open) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c->ati_open;
}

/* Records error e in the definition of shader s: the shader is then not
 * valid. */
static void def_error(sgl_atifs *s, GLenum e) {
  s->bad = 1;
  sgl_error(e);
}

/* glGenFragmentShadersATI: makes range shaders with names that follow
 * one another, and gives the first name. */
GLuint APIENTRY sgl_GenFragmentShadersATI(GLuint range) {
  sgl_context *c = outside_def();
  sgl_atifs *s;
  GLuint first = 1, i;
  if (!c) return 0;
  if (range == 0) {
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  for (s = c->shared->ati_shaders; s; s = s->next)
    if (s->name >= first) first = s->name + 1;
  if (first + range < first) return 0; /* no names */
  for (i = 0; i < range; i++)
    if (!make(c, first + i)) return 0;
  return first;
}

/* glBindFragmentShaderATI: binds a shader. A new name makes a shader. */
void APIENTRY sgl_BindFragmentShaderATI(GLuint id) {
  sgl_context *c = outside_def();
  sgl_atifs *s;
  if (!c) return;
  s = find(c, id);
  if (!s && !(s = make(c, id))) return;
  if (c->ati_bound == s) return;
  s->refs++;
  release(c->ati_bound);
  c->ati_bound = s;
}

/* glDeleteFragmentShaderATI: deletes a shader. A bound shader is
 * unbound: the default shader becomes bound. */
void APIENTRY sgl_DeleteFragmentShaderATI(GLuint id) {
  sgl_context *c = outside_def();
  sgl_atifs **pp, *s;
  if (!c || id == 0) return;
  for (pp = &c->shared->ati_shaders; *pp && (*pp)->name != id; pp = &(*pp)->next) {
  }
  s = *pp;
  if (!s) return;
  *pp = s->next;
  if (c->ati_bound == s) {
    c->ati_bound = NULL;
    release(s);
  }
  release(s);
}

/* glBeginFragmentShaderATI: starts the definition of the bound shader.
 * Its old instructions and constants are gone. */
void APIENTRY sgl_BeginFragmentShaderATI(void) {
  sgl_context *c = outside_def();
  sgl_atifs *s;
  if (!c) return;
  s = c->ati_bound;
  if (!s) {
    s = find(c, 0);
    if (!s && !(s = make(c, 0))) return;
    s->refs++;
    c->ati_bound = s;
  }
  s->valid = s->bad = 0;
  s->nops = 0;
  s->npasses = 0;
  s->pass_ops = 0;
  memset(s->pairs, 0, sizeof s->pairs);
  memset(s->coord_family, 0, sizeof s->coord_family);
  memset(s->set, 0, sizeof s->set);
  s->last_color = 0;
  s->const_set = 0;
  sgl_program_unref(s->prog);
  s->prog = NULL;
  c->ati_open = s;
}

/* glEndFragmentShaderATI: ends the definition of the shader. The shader
 * is valid when no error happened. */
void APIENTRY sgl_EndFragmentShaderATI(void) {
  sgl_atifs *s = open_shader();
  int i, j;
  if (!s) return;
  sgl_ctx->ati_open = NULL;
  /* The colors are not available in the first pass of two passes. */
  if (s->npasses == 2)
    for (i = 0; i < s->nops; i++) {
      const ati_op *o = &s->ops[i];
      if (o->pass != 0 || (o->kind != K_COLOR && o->kind != K_ALPHA)) continue;
      for (j = 0; j < o->nargs; j++)
        if (o->arg[j] == GL_PRIMARY_COLOR || o->arg[j] == GL_SECONDARY_INTERPOLATOR_ATI) {
          def_error(s, GL_INVALID_OPERATION);
          return;
        }
    }
  s->valid = !s->bad;
}

/* Starts a new pass of shader s for a setup instruction when the
 * current pass has color or alpha instructions. Gives 0 after an
 * error. */
static int setup_pass(sgl_atifs *s) {
  if (s->npasses == 0 || s->pass_ops) {
    if (s->npasses == NPASSES) {
      def_error(s, GL_INVALID_OPERATION);
      return 0;
    }
    s->npasses++;
    s->pass_ops = 0;
    s->last_color = 0;
  }
  return 1;
}

/* Records a setup instruction (glPassTexCoordATI or glSampleMapATI). */
static void setup(int kind, GLuint dst, GLuint coord, GLenum swizzle) {
  sgl_atifs *s = open_shader();
  int d, pass, src;
  ati_op *o;
  if (!s) return;
  d = (int)dst - GL_REG_0_ATI;
  if (d < 0 || d >= NREGS || d >= SGL_MAX_TEXTURE_UNITS) {
    def_error(s, GL_INVALID_ENUM);
    return;
  }
  if (coord >= GL_TEXTURE0 && coord < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) {
    src = NREGS + (int)(coord - GL_TEXTURE0);
  } else if (coord >= GL_REG_0_ATI && coord < GL_REG_0_ATI + NREGS &&
             coord - GL_REG_0_ATI < SGL_MAX_TEXTURE_UNITS) {
    src = (int)(coord - GL_REG_0_ATI);
  } else {
    def_error(s, GL_INVALID_ENUM);
    return;
  }
  if (swizzle < GL_SWIZZLE_STR_ATI || swizzle > GL_SWIZZLE_STQ_DQ_ATI) {
    def_error(s, GL_INVALID_ENUM);
    return;
  }
  if (!setup_pass(s)) return;
  pass = s->npasses - 1;
  if (src < NREGS && (pass == 0 || swizzle == GL_SWIZZLE_STQ_ATI || swizzle == GL_SWIZZLE_STQ_DQ_ATI)) {
    def_error(s, GL_INVALID_OPERATION);
    return;
  }
  if (s->set[pass] & (1u << d)) {
    def_error(s, GL_INVALID_OPERATION);
    return;
  }
  {
    GLuint fam = 1 + (swizzle == GL_SWIZZLE_STQ_ATI || swizzle == GL_SWIZZLE_STQ_DQ_ATI);
    if (s->coord_family[pass][src] && s->coord_family[pass][src] != fam) {
      def_error(s, GL_INVALID_OPERATION);
      return;
    }
    s->coord_family[pass][src] = fam;
  }
  s->set[pass] |= 1u << d;
  o = &s->ops[s->nops++];
  memset(o, 0, sizeof *o);
  o->kind = kind;
  o->pass = pass;
  o->dst = d;
  o->coord = coord;
  o->swizzle = swizzle;
}

/* glPassTexCoordATI: puts texture coordinates or a register of the
 * first pass into a register. */
void APIENTRY sgl_PassTexCoordATI(GLuint dst, GLuint coord, GLenum swizzle) { setup(K_PASS, dst, coord, swizzle); }

/* glSampleMapATI: samples the texture of the unit of dst at texture
 * coordinates or a register of the first pass. */
void APIENTRY sgl_SampleMapATI(GLuint dst, GLuint interp, GLenum swizzle) { setup(K_SAMPLE, dst, interp, swizzle); }

/* Gives the number of arguments that op uses, or 0 when op is not an
 * operation. */
static int op_args(GLenum op) {
  switch (op) {
    case GL_MOV_ATI: return 1;
    case GL_ADD_ATI: case GL_MUL_ATI: case GL_SUB_ATI: case GL_DOT3_ATI: case GL_DOT4_ATI: return 2;
    case GL_MAD_ATI: case GL_LERP_ATI: case GL_CND_ATI: case GL_CND0_ATI: case GL_DOT2_ADD_ATI: return 3;
    default: return 0;
  }
}

/* Tells if a is an argument of an instruction. */
static int arg_ok(GLuint a) {
  return (a >= GL_REG_0_ATI && a < GL_REG_0_ATI + NREGS) || (a >= GL_CON_0_ATI && a < GL_CON_0_ATI + NCONSTS) ||
         a == GL_ZERO || a == GL_ONE || a == GL_PRIMARY_COLOR || a == GL_SECONDARY_INTERPOLATOR_ATI;
}

/* Records a color (alpha 0) or alpha (alpha 1) instruction. */
static void arith(int alpha, GLenum op, GLuint dst, GLuint mask, GLuint mod, int nargs, const GLuint *args) {
  sgl_atifs *s = open_shader();
  const ati_op *prev;
  ati_op *o;
  int i, need = op_args(op), scale;
  if (!s) return;
  if (!need || need > nargs || dst < GL_REG_0_ATI || dst >= GL_REG_0_ATI + NREGS ||
      (mask & ~(GLuint)(GL_RED_BIT_ATI | GL_GREEN_BIT_ATI | GL_BLUE_BIT_ATI)) ||
      (mod & ~(GLuint)0x7F)) {
    def_error(s, GL_INVALID_ENUM);
    return;
  }
  scale = (int)(mod & 0x3F);
  if (scale & (scale - 1)) {
    def_error(s, GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < nargs; i++) {
    GLuint a = args[i * 3], r = args[i * 3 + 1], m = args[i * 3 + 2];
    if (!arg_ok(a) || (r != GL_NONE && r != GL_RED && r != GL_GREEN && r != GL_BLUE && r != GL_ALPHA) ||
        (m & ~(GLuint)(GL_2X_BIT_ATI | GL_COMP_BIT_ATI | GL_NEGATE_BIT_ATI | GL_BIAS_BIT_ATI))) {
      def_error(s, GL_INVALID_ENUM);
      return;
    }
    if (a == GL_SECONDARY_INTERPOLATOR_ATI &&
        (r == GL_ALPHA || ((alpha || op == GL_DOT4_ATI) && r == GL_NONE))) {
      def_error(s, GL_INVALID_OPERATION);
      return;
    }
  }
  if (nargs == 3 && args[0] >= GL_CON_0_ATI && args[0] < GL_CON_0_ATI + NCONSTS && args[3] >= GL_CON_0_ATI &&
      args[3] < GL_CON_0_ATI + NCONSTS && args[6] >= GL_CON_0_ATI && args[6] < GL_CON_0_ATI + NCONSTS &&
      args[0] != args[3] && args[0] != args[6] && args[3] != args[6]) {
    def_error(s, GL_INVALID_OPERATION);
    return;
  }
  if (s->npasses == 0) s->npasses = 1;
  prev = s->last_color ? &s->ops[s->nops - 1] : NULL;
  if (alpha) {
    if ((op == GL_DOT3_ATI || op == GL_DOT4_ATI || op == GL_DOT2_ADD_ATI) && (!prev || prev->op != op)) {
      def_error(s, GL_INVALID_OPERATION);
      return;
    }
    if (prev && prev->op == GL_DOT4_ATI && op != GL_DOT4_ATI) {
      def_error(s, GL_INVALID_OPERATION);
      return;
    }
  }
  if (!(alpha && prev)) {
    /* A new pair. */
    if (s->pairs[s->npasses - 1] == PAIRS_PER_PASS) {
      def_error(s, GL_INVALID_OPERATION);
      return;
    }
    s->pairs[s->npasses - 1]++;
  }
  o = &s->ops[s->nops++];
  memset(o, 0, sizeof *o);
  o->kind = alpha ? K_ALPHA : K_COLOR;
  o->pass = s->npasses - 1;
  o->op = op;
  o->dst = (int)(dst - GL_REG_0_ATI);
  o->mask = mask;
  o->mod = mod;
  o->nargs = nargs;
  for (i = 0; i < nargs; i++) {
    o->arg[i] = args[i * 3];
    o->rep[i] = args[i * 3 + 1];
    o->amod[i] = args[i * 3 + 2];
  }
  s->pass_ops = 1;
  s->last_color = !alpha;
}

/* glColorFragmentOp1ATI: records a color instruction with one
 * argument. */
void APIENTRY sgl_ColorFragmentOp1ATI(GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1,
                                      GLuint arg1Rep, GLuint arg1Mod) {
  GLuint a[3];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  arith(0, op, dst, dstMask, dstMod, 1, a);
}

/* glColorFragmentOp2ATI: records a color instruction with two
 * arguments. */
void APIENTRY sgl_ColorFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1,
                                      GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod) {
  GLuint a[6];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  a[3] = arg2;
  a[4] = arg2Rep;
  a[5] = arg2Mod;
  arith(0, op, dst, dstMask, dstMod, 2, a);
}

/* glColorFragmentOp3ATI: records a color instruction with three
 * arguments. */
void APIENTRY sgl_ColorFragmentOp3ATI(GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1,
                                      GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod,
                                      GLuint arg3, GLuint arg3Rep, GLuint arg3Mod) {
  GLuint a[9];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  a[3] = arg2;
  a[4] = arg2Rep;
  a[5] = arg2Mod;
  a[6] = arg3;
  a[7] = arg3Rep;
  a[8] = arg3Mod;
  arith(0, op, dst, dstMask, dstMod, 3, a);
}

/* glAlphaFragmentOp1ATI: records an alpha instruction with one
 * argument. */
void APIENTRY sgl_AlphaFragmentOp1ATI(GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep,
                                      GLuint arg1Mod) {
  GLuint a[3];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  arith(1, op, dst, 0, dstMod, 1, a);
}

/* glAlphaFragmentOp2ATI: records an alpha instruction with two
 * arguments. */
void APIENTRY sgl_AlphaFragmentOp2ATI(GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep,
                                      GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod) {
  GLuint a[6];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  a[3] = arg2;
  a[4] = arg2Rep;
  a[5] = arg2Mod;
  arith(1, op, dst, 0, dstMod, 2, a);
}

/* glAlphaFragmentOp3ATI: records an alpha instruction with three
 * arguments. */
void APIENTRY sgl_AlphaFragmentOp3ATI(GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep,
                                      GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod, GLuint arg3,
                                      GLuint arg3Rep, GLuint arg3Mod) {
  GLuint a[9];
  a[0] = arg1;
  a[1] = arg1Rep;
  a[2] = arg1Mod;
  a[3] = arg2;
  a[4] = arg2Rep;
  a[5] = arg2Mod;
  a[6] = arg3;
  a[7] = arg3Rep;
  a[8] = arg3Mod;
  arith(1, op, dst, 0, dstMod, 3, a);
}

/* glSetFragmentShaderConstantATI: sets a constant. In the definition of
 * a shader, the constant is that of the shader; else it is global. */
void APIENTRY sgl_SetFragmentShaderConstantATI(GLuint dst, const GLfloat *value) {
  sgl_context *c = sgl_ctx;
  int i = (int)dst - GL_CON_0_ATI;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (i < 0 || i >= NCONSTS) {
    if (c->ati_open) c->ati_open->bad = 1;
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (c->ati_open) {
    memcpy(c->ati_open->consts[i], value, 16);
    c->ati_open->const_set |= 1u << i;
  } else {
    memcpy(c->ati_const[i], value, 16);
  }
}

/* ---- The program ---- */

/* The names of the texture targets (SGL_TT_) in a program. */
static const char *const target_name[] = {"1D", "2D", "3D", "CUBE", "RECT"};

/* Writes the name of argument a of an instruction to out. */
static void arg_name(char *out, GLuint a) {
  if (a >= GL_REG_0_ATI && a < GL_REG_0_ATI + NREGS)
    sprintf(out, "r%d", (int)(a - GL_REG_0_ATI));
  else if (a >= GL_CON_0_ATI && a < GL_CON_0_ATI + NCONSTS)
    sprintf(out, "L[%d]", (int)(a - GL_CON_0_ATI));
  else if (a == GL_ONE)
    strcpy(out, "K.y");
  else if (a == GL_PRIMARY_COLOR)
    strcpy(out, "fragment.color.primary");
  else if (a == GL_SECONDARY_INTERPOLATOR_ATI)
    strcpy(out, "fragment.color.secondary");
  else
    strcpy(out, "K.x");
}

/* Writes the instructions of a setup instruction o. */
static void emit_setup(sgl_strbuf *b, const sgl_atifs *s, const ati_op *o) {
  char src[32];
  int t;
  if (o->coord >= GL_TEXTURE0 && o->coord < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS)
    sprintf(src, "fragment.texcoord[%d]", (int)(o->coord - GL_TEXTURE0));
  else
    sprintf(src, "r%d", (int)(o->coord - GL_REG_0_ATI));
  switch (o->swizzle) {
    case GL_SWIZZLE_STR_ATI: sgl_strbuf_printf(b, "MOV q, %s;\n", src); break;
    case GL_SWIZZLE_STQ_ATI: sgl_strbuf_printf(b, "MOV q, %s.xywz;\n", src); break;
    case GL_SWIZZLE_STR_DR_ATI:
      sgl_strbuf_printf(b, "RCP q.w, %s.z;\nMUL q.xy, %s, q.w;\nMOV q.z, q.w;\n", src, src);
      break;
    default: sgl_strbuf_printf(b, "RCP q.w, %s.w;\nMUL q.xy, %s, q.w;\nMOV q.z, q.w;\n", src, src); break;
  }
  if (o->kind == K_PASS) {
    sgl_strbuf_printf(b, "MOV q.w, K.y;\nMOV r%d, q;\n", o->dst);
    return;
  }
  t = s->tex[o->dst] - 1;
  if (t < 0)
    sgl_strbuf_printf(b, "MOV r%d, K.x;\n", o->dst);
  else
    sgl_strbuf_printf(b, "TEX r%d, q, texture[%d], %s;\n", o->dst, o->dst, target_name[t]);
}

/* Writes the instructions that compute instruction o into temporary d,
 * without the destination modifier. */
static void emit_arith(sgl_strbuf *b, const ati_op *o, const char *d) {
  static const char *const comp[] = {"", ".x", ".y", ".z", ".w"};
  int i;
  for (i = 0; i < o->nargs; i++) {
    char name[32];
    const char *sw;
    switch (o->rep[i]) {
      case GL_RED: sw = comp[1]; break;
      case GL_GREEN: sw = comp[2]; break;
      case GL_BLUE: sw = comp[3]; break;
      case GL_ALPHA: sw = comp[4]; break;
      default: sw = o->kind == K_ALPHA ? comp[4] : comp[0]; break;
    }
    arg_name(name, o->arg[i]);
    if (o->arg[i] == GL_ZERO || o->arg[i] == GL_ONE) sw = "";
    sgl_strbuf_printf(b, "MOV a%d, %s%s;\n", i, name, sw);
    if (o->amod[i] & GL_COMP_BIT_ATI) sgl_strbuf_printf(b, "ADD a%d, K.y, -a%d;\n", i, i);
    if (o->amod[i] & GL_BIAS_BIT_ATI) sgl_strbuf_printf(b, "ADD a%d, a%d, -K.z;\n", i, i);
    if (o->amod[i] & GL_2X_BIT_ATI) sgl_strbuf_printf(b, "MUL a%d, a%d, K.w;\n", i, i);
    if (o->amod[i] & GL_NEGATE_BIT_ATI) sgl_strbuf_printf(b, "MOV a%d, -a%d;\n", i, i);
  }
  switch (o->op) {
    case GL_MOV_ATI: sgl_strbuf_printf(b, "MOV %s, a0;\n", d); break;
    case GL_ADD_ATI: sgl_strbuf_printf(b, "ADD %s, a0, a1;\n", d); break;
    case GL_SUB_ATI: sgl_strbuf_printf(b, "SUB %s, a0, a1;\n", d); break;
    case GL_MUL_ATI: sgl_strbuf_printf(b, "MUL %s, a0, a1;\n", d); break;
    case GL_MAD_ATI: sgl_strbuf_printf(b, "MAD %s, a0, a1, a2;\n", d); break;
    case GL_LERP_ATI: sgl_strbuf_printf(b, "LRP %s, a0, a1, a2;\n", d); break;
    case GL_CND_ATI: sgl_strbuf_printf(b, "ADD q, K.z, -a2;\nCMP %s, q, a0, a1;\n", d); break;
    case GL_CND0_ATI: sgl_strbuf_printf(b, "CMP %s, a2, a1, a0;\n", d); break;
    case GL_DOT2_ADD_ATI: sgl_strbuf_printf(b, "MUL q, a0, a1;\nADD q.x, q.x, q.y;\nADD %s, q.x, a2.z;\n", d); break;
    case GL_DOT3_ATI: sgl_strbuf_printf(b, "DP3 %s, a0, a1;\n", d); break;
    default: sgl_strbuf_printf(b, "DP4 %s, a0, a1;\n", d); break;
  }
}

/* Writes the instructions that apply destination modifier mod to
 * temporary d. */
static void emit_mod(sgl_strbuf *b, GLuint mod, const char *d) {
  static const char *const scale[] = {"K.w", "S.x", "S.y", "K.z", "S.z", "S.w"};
  int i;
  for (i = 0; i < 6; i++)
    if (mod & (1u << i)) sgl_strbuf_printf(b, "MUL %s, %s, %s;\n", d, d, scale[i]);
  if (mod & GL_SATURATE_BIT_ATI) sgl_strbuf_printf(b, "MOV_SAT %s, %s;\n", d, d);
  /* The range of the registers is [-8, 8]. */
  sgl_strbuf_printf(b, "MIN %s, %s, S.y;\nMAX %s, %s, -S.y;\n", d, d, d, d);
}

/* Writes the text of the program of shader s to b. */
static void emit_program(sgl_strbuf *b, const sgl_atifs *s) {
  int i;
  sgl_strbuf_printf(b, "!!ARBfp1.0\n");
  switch (s->fog) {
    case GL_LINEAR: sgl_strbuf_printf(b, "OPTION ARB_fog_linear;\n"); break;
    case GL_EXP: sgl_strbuf_printf(b, "OPTION ARB_fog_exp;\n"); break;
    case GL_EXP2: sgl_strbuf_printf(b, "OPTION ARB_fog_exp2;\n"); break;
    default: break;
  }
  sgl_strbuf_printf(b, "PARAM K = {0, 1, 0.5, 2};\nPARAM S = {4, 8, 0.25, 0.125};\n");
  sgl_strbuf_printf(b, "PARAM L[%d] = { program.local[0..%d] };\n", NCONSTS, NCONSTS - 1);
  sgl_strbuf_printf(b, "TEMP r0, r1, r2, r3, r4, r5, a0, a1, a2, rc, ra, q;\n");
  for (i = 0; i < NREGS; i++) sgl_strbuf_printf(b, "MOV r%d, K.x;\n", i);
  for (i = 0; i < s->nops; i++) {
    const ati_op *o = &s->ops[i];
    const ati_op *a = NULL;
    static const char *const masks[] = {".xyz", ".x", ".y", ".xy", ".z", ".xz", ".yz", ".xyz"};
    if (o->kind == K_PASS || o->kind == K_SAMPLE) {
      emit_setup(b, s, o);
      continue;
    }
    /* A pair: a color instruction and the alpha instruction after it,
     * or one of them. Both read the registers before the pair. */
    if (o->kind == K_COLOR && i + 1 < s->nops && s->ops[i + 1].kind == K_ALPHA) a = &s->ops[++i];
    if (o->kind == K_ALPHA) {
      a = o;
      o = NULL;
    }
    if (o) emit_arith(b, o, "rc");
    if (a) {
      if (a->op == GL_DOT2_ADD_ATI || a->op == GL_DOT3_ATI || a->op == GL_DOT4_ATI)
        sgl_strbuf_printf(b, "MOV ra, rc;\n");
      else
        emit_arith(b, a, "ra");
    }
    if (o) {
      emit_mod(b, o->mod, "rc");
      sgl_strbuf_printf(b, "MOV r%d%s, rc;\n", o->dst, masks[o->mask & 7]);
    }
    if (a) {
      emit_mod(b, a->mod, "ra");
      sgl_strbuf_printf(b, "MOV r%d.w, ra;\n", a->dst);
    }
  }
  sgl_strbuf_printf(b, "MOV result.color, r0;\nEND\n");
}

/* Gives the fragment program of the bound shader of c, made again when
 * the state changed, with its constants in the local parameters. Gives
 * NULL when no valid shader is bound. */
sgl_program *sgl_atifs_program(sgl_context *c) {
  sgl_atifs *s = c->ati_bound;
  GLint tex[SGL_MAX_TEXTURE_UNITS], fog;
  int u, i;
  if (!s || !s->valid || c->ati_open == s) return NULL;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) tex[u] = sgl_unit_tt(c, u);
  fog = c->a.enabled[SGL_FOG] ? (GLint)c->a.fog_mode : 0;
  if (!s->prog || memcmp(tex, s->tex, sizeof tex) != 0 || fog != s->fog) {
    sgl_strbuf b;
    sgl_program_unref(s->prog);
    s->prog = NULL;
    memcpy(s->tex, tex, sizeof tex);
    s->fog = fog;
    memset(&b, 0, sizeof b);
    emit_program(&b, s);
    if (b.fail) {
      free(b.s);
      sgl_error(GL_OUT_OF_MEMORY);
      return NULL;
    }
    s->prog = sgl_program_make(c, GL_FRAGMENT_PROGRAM_ARB, b.s);
    free(b.s);
    if (!s->prog) return NULL;
  }
  for (i = 0; i < NCONSTS; i++)
    sgl_program_set_local(s->prog, i, (s->const_set >> i) & 1 ? s->consts[i] : c->ati_const[i]);
  return s->prog;
}
