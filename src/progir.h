/* progir.h - the machine of the program interpreter of the software
 * OpenGL: the operations, the operands, the instructions, the
 * parameters and the program object. program.c parses ARB programs
 * into this form and runs it; glslgen.c compiles GLSL into it.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_PROGIR_H
#define SGL_PROGIR_H

#include "sgl.h"

/* The register files of an operand. */
enum { RF_NONE, RF_TEMP, RF_INPUT, RF_OUTPUT, RF_PARAM, RF_ADDR };

/* The operations of the machine. */
enum {
  OP_ABS, OP_ADD, OP_ARL, OP_CMP, OP_COS, OP_DP3, OP_DP4, OP_DPH, OP_DST, OP_EX2, OP_EXP, OP_FLR,
  OP_FRC, OP_KIL, OP_LG2, OP_LIT, OP_LOG, OP_LRP, OP_MAD, OP_MAX, OP_MIN, OP_MOV, OP_MUL, OP_POW,
  OP_RCP, OP_RSQ, OP_SCS, OP_SGE, OP_SIN, OP_SLT, OP_SUB, OP_SWZ, OP_TEX, OP_TXB, OP_TXP, OP_XPD,
  /* The operations of GLSL (glslgen.c). They are not in the ARB
   * languages. */
  OP_JMP,  /* go to instruction d.index */
  OP_JZ,   /* go to instruction d.index when s[0].x is 0 */
  OP_DIV,  /* s[0] / s[1], for each component */
  OP_SEQ, OP_SNE, OP_SGT, OP_SLE, /* comparisons for each component: 1 or 0 */
  OP_FN1,  /* the function unit (FN_) of s[0], for each component */
  OP_FN2,  /* the function unit (FN_) of s[0] and s[1], for each component */
  OP_TXL,  /* a texture sample at the level of detail s[0].w */
  OP_DDX,  /* the change of s[0] to the pixel at the right (dFdx) */
  OP_DDY,  /* the change of s[0] to the pixel above (dFdy) */
  OP_NOISE /* noise of the first unit components of s[0]: a value for each component */
};

/* The functions of OP_FN1 and OP_FN2. */
enum {
  FN_TAN, FN_ASIN, FN_ACOS, FN_ATAN, FN_EXP, FN_LOG, FN_EXP2, FN_LOG2, FN_SQRT, FN_RSQ, FN_SIGN,
  FN_CEIL, FN_TRUNC, FN_SIN, FN_COS, FN_RCP,
  /* GLSL 1.30: the functions of one value. The integer functions take
   * and give the values of int (FN_NOT) or uint (FN_UNOT) as floats. */
  FN_SINH, FN_COSH, FN_TANH, FN_ASINH, FN_ACOSH, FN_ATANH, FN_ROUND, FN_ROUNDEVEN, FN_ISNAN, FN_ISINF,
  FN_NOT, FN_UNOT,
  FN_UWRAP,  /* a value of uint: the value modulo 2^32 */
  FN_ITOU,   /* an int as the uint of the same bits */
  FN_UTOI,   /* a uint as the int of the same bits */
  FN_ATAN2, FN_POW, FN_MOD,
  /* GLSL 1.30: the integer functions of two values, of int then of
   * uint (FN_UAND - FN_AND is FN_UNOT - FN_NOT). */
  FN_AND, FN_OR, FN_XOR, FN_SHL, FN_SHR, FN_REM,
  FN_UAND, FN_UOR, FN_UXOR, FN_USHL, FN_USHR, FN_UREM
};

/* Gives function fn (FN_) of a and b (program.c). */
GLfloat sgl_fn_eval(int fn, GLfloat a, GLfloat b);

/* The values of a swizzle component that are not a component. */
#define SWZ_ZERO 4
#define SWZ_ONE 5

/* A source operand. index is the register; for a parameter array (or a
 * temporary array of GLSL) with relative addressing, index is the first
 * register of the array, size its size and offset the constant
 * offset. */
typedef struct src_op {
  uint8_t file, rel, swz[4], neg;   /* neg: a bit for each component */
  int16_t index, size, offset;
} src_op;

/* A destination operand. With rel, the register is index plus the
 * address register (a temporary array of size registers). For OP_JMP
 * and OP_JZ, index is the instruction to go to. */
typedef struct dst_op {
  uint8_t file, mask;               /* mask: a bit for each component */
  uint8_t rel;
  int16_t index, size;
} dst_op;

/* An instruction. */
typedef struct inst {
  uint8_t op, sat, unit, target;
  dst_op d;
  src_op s[3];
} inst;

/* The kinds of parameters. */
enum {
  P_CONST, P_ENV, P_LOCAL, P_STATE,
  P_UNIFORM  /* a GLSL uniform: v holds its value (glUniform) */
};

/* The kinds of state of a parameter. */
enum {
  S_MATERIAL, S_LIGHT, S_LIGHTMODEL_AMBIENT, S_SCENECOLOR, S_LIGHTPROD, S_TEXGEN, S_FOG_COLOR,
  S_FOG_PARAMS, S_CLIP, S_POINT_SIZE, S_POINT_ATTEN, S_MATRIX, S_TEXENV, S_DEPTH_RANGE,
  /* The state of GLSL only. */
  S_NORMAL_SCALE,  /* (the scale of glEnable(GL_RESCALE_NORMAL), 0, 0, 1) */
  S_LIGHT_CUTOFF   /* (the spot cutoff of light a in degrees, 0, 0, 1) */
};

/* The parts of a light, a material and a light product. */
enum { L_AMBIENT, L_DIFFUSE, L_SPECULAR, L_EMISSION, L_SHININESS, L_POSITION, L_ATTEN, L_SPOT, L_HALF };

/* The matrices of a state parameter. */
enum { M_MODELVIEW, M_PROJECTION, M_MVP, M_TEXTURE, M_PROGRAM };

/* The modifiers of a matrix. */
enum { MOD_NONE, MOD_INVERSE, MOD_TRANSPOSE, MOD_INVTRANS };

/* A parameter: a constant, an environment or local parameter, or a
 * vector of OpenGL state. a, b and k are the numbers of the state, such
 * as the light, the face and the part. */
typedef struct sgl_param {
  uint8_t kind, state;
  int16_t a, b, k, row;
  GLfloat v[4];
} sgl_param;

/* A program object. */
struct sgl_program {
  struct sgl_program *next;  /* the next object in the hash chain */
  GLuint name;
  GLenum target;             /* GL_VERTEX_PROGRAM_ARB or GL_FRAGMENT_PROGRAM_ARB */
  int refs;                  /* the name and the bindings */
  int deleted;
  char *string;              /* the text of the program */
  GLsizei length;
  int valid;                 /* the text gave a program */
  inst *code;
  int ncode;
  sgl_param *params;
  int nparams;
  GLfloat (*pv)[4];          /* the values of the parameters */
  GLfloat local[SGL_MAX_PROGRAM_LOCAL][4];
  int ntemps, naddr, nattribs, nalu, ntex, nindirect;
  unsigned inputs, outputs;  /* the input and output registers that the program uses */
  /* GLSL 1.30: the varying slots (bits from slot 0) of a fragment
   * program that are flat or noperspective. */
  unsigned var_flat, var_noperspective;
  int position_invariant;    /* OPTION ARB_position_invariant */
  GLenum fog;                /* OPTION ARB_fog_*: GL_LINEAR, GL_EXP, GL_EXP2 or 0 */
  /* GLSL: the unit of each sampler. With samplers set, the unit of a
   * texture instruction is a sampler: its texture unit is
   * sampler_unit[unit]. */
  int samplers;
  uint8_t sampler_unit[SGL_MAX_SAMPLERS];
  int derivs;                /* GLSL: the code has OP_DDX or OP_DDY */
  int deriv_end;             /* the last instruction that needs the lanes of
                              * the neighbors (sgl_program_run_quad) */
};

#endif
