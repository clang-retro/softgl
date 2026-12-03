/* combiners.c - the register combiners of the software OpenGL
 * (GL_NV_register_combiners and GL_NV_register_combiners2).
 *
 * The state of the combiners is in sgl_attrib.rc. Before a primitive,
 * softgl writes the text of an ARB fragment program that does the work
 * of the combiners, and compiles it with the parser of program.c. The
 * program changes only when the state of the combiners, the enabled
 * texture targets or the fog mode change. The constant colors go to
 * the local parameters of the program:
 *
 *   - local 0 and 1: the constant colors CONSTANT_COLOR0_NV and
 *     CONSTANT_COLOR1_NV.
 *   - local 2 + 2 * s and 3 + 2 * s: the constant colors of general
 *     stage s (GL_PER_STAGE_CONSTANTS_NV).
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

/* The program of the combiners and the state that made it. */
struct sgl_rc_cache {
  sgl_rc rc;                          /* the constant colors are not used */
  GLint tex[SGL_MAX_TEXTURE_UNITS];   /* the texture target (SGL_TT_) + 1, or 0 */
  GLint fog;                          /* the fog mode, or 0 */
  GLint perstage;
  sgl_program *prog;
};

/* Sets the first state of the combiners. */
void sgl_rc_init(sgl_rc *rc) {
  int s, p, i;
  memset(rc, 0, sizeof *rc);
  for (s = 0; s < SGL_MAX_COMBINERS; s++) {
    sgl_rc_stage *st = &rc->stage[s];
    for (p = 0; p < 2; p++) {
      for (i = 0; i < 4; i++) {
        st->var[p][i].input = i == 0 ? GL_PRIMARY_COLOR_NV : GL_ZERO;
        st->var[p][i].mapping = i == 1 ? GL_UNSIGNED_INVERT_NV : GL_UNSIGNED_IDENTITY_NV;
        st->var[p][i].usage = p ? GL_ALPHA : GL_RGB;
      }
      st->ab[p] = st->cd[p] = GL_DISCARD_NV;
      st->sum[p] = GL_SPARE0_NV;
      st->scale[p] = st->bias[p] = GL_NONE;
    }
  }
  for (i = 0; i < 7; i++) {
    rc->final[i].input = GL_ZERO;
    rc->final[i].mapping = GL_UNSIGNED_IDENTITY_NV;
    rc->final[i].usage = GL_RGB;
  }
  rc->final[0].input = GL_FOG;
  rc->final[0].usage = GL_ALPHA;
  rc->final[1].input = GL_SPARE0_PLUS_SECONDARY_COLOR_NV;
  rc->final[2].input = GL_FOG;
  rc->final[6].input = GL_SPARE0_NV;
  rc->final[6].usage = GL_ALPHA;
  rc->ngc = 1;
  rc->clamp = 1;
}

/* Gives the number of values of parameter pname of
 * glCombinerParameterfvNV. */
int sgl_combiner_pname_count(GLenum pname) {
  return pname == GL_CONSTANT_COLOR0_NV || pname == GL_CONSTANT_COLOR1_NV ? 4 : 1;
}

/* Frees the program of the combiners. */
void sgl_rc_free(sgl_context *c) {
  if (!c->rc_cache) return;
  sgl_program_unref(c->rc_cache->prog);
  free(c->rc_cache);
  c->rc_cache = NULL;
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

/* Tells if r is a register that a combiner can read. */
static int readable(GLenum r) {
  if (r >= GL_TEXTURE0 && r < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) return 1;
  switch (r) {
    case GL_ZERO: case GL_CONSTANT_COLOR0_NV: case GL_CONSTANT_COLOR1_NV: case GL_FOG:
    case GL_PRIMARY_COLOR_NV: case GL_SECONDARY_COLOR_NV: case GL_SPARE0_NV: case GL_SPARE1_NV:
      return 1;
    default: return 0;
  }
}

/* Tells if r is a register that a general combiner can write, or
 * GL_DISCARD_NV. */
static int writable(GLenum r) {
  if (r >= GL_TEXTURE0 && r < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) return 1;
  switch (r) {
    case GL_DISCARD_NV: case GL_PRIMARY_COLOR_NV: case GL_SECONDARY_COLOR_NV: case GL_SPARE0_NV:
    case GL_SPARE1_NV:
      return 1;
    default: return 0;
  }
}

/* Tells if m is a mapping of an input. */
static int mapping_ok(GLenum m) { return m >= GL_UNSIGNED_IDENTITY_NV && m <= GL_SIGNED_NEGATE_NV; }

/* Gives the stage of stage (GL_COMBINERi_NV) and the portion of portion
 * (GL_RGB or GL_ALPHA), or NULL with GL_INVALID_ENUM. */
static sgl_rc_stage *stage_of(sgl_context *c, GLenum stage, GLenum portion, int *p) {
  if (stage < GL_COMBINER0_NV || stage >= GL_COMBINER0_NV + SGL_MAX_COMBINERS ||
      (portion != GL_RGB && portion != GL_ALPHA)) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  *p = portion == GL_ALPHA;
  return &c->a.rc.stage[stage - GL_COMBINER0_NV];
}

/* glCombinerParameterfvNV: sets a constant color, the number of general
 * stages or the clamp of the color sum. The other forms come here. */
void APIENTRY sgl_CombinerParameterfvNV(GLenum pname, const GLfloat *params) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  switch (pname) {
    case GL_CONSTANT_COLOR0_NV:
    case GL_CONSTANT_COLOR1_NV:
      for (i = 0; i < 4; i++) c->a.rc.constant[pname - GL_CONSTANT_COLOR0_NV][i] = sgl_clamp01(params[i]);
      break;
    case GL_NUM_GENERAL_COMBINERS_NV:
      if (params[0] < 1.0f || params[0] > (GLfloat)SGL_MAX_COMBINERS) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      c->a.rc.ngc = (GLint)params[0];
      break;
    case GL_COLOR_SUM_CLAMP_NV: c->a.rc.clamp = params[0] != 0.0f; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glCombinerStageParameterfvNV: sets a constant color of a general
 * stage (GL_NV_register_combiners2). */
void APIENTRY sgl_CombinerStageParameterfvNV(GLenum stage, GLenum pname, const GLfloat *params) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (stage < GL_COMBINER0_NV || stage >= GL_COMBINER0_NV + SGL_MAX_COMBINERS ||
      (pname != GL_CONSTANT_COLOR0_NV && pname != GL_CONSTANT_COLOR1_NV)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < 4; i++)
    c->a.rc.stage[stage - GL_COMBINER0_NV].constant[pname - GL_CONSTANT_COLOR0_NV][i] = sgl_clamp01(params[i]);
}

/* glGetCombinerStageParameterfvNV: gives a constant color of a general
 * stage. */
void APIENTRY sgl_GetCombinerStageParameterfvNV(GLenum stage, GLenum pname, GLfloat *params) {
  sgl_context *c = outside();
  if (!c) return;
  if (stage < GL_COMBINER0_NV || stage >= GL_COMBINER0_NV + SGL_MAX_COMBINERS ||
      (pname != GL_CONSTANT_COLOR0_NV && pname != GL_CONSTANT_COLOR1_NV)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  memcpy(params, c->a.rc.stage[stage - GL_COMBINER0_NV].constant[pname - GL_CONSTANT_COLOR0_NV], 16);
}

/* glCombinerInputNV: sets an input variable of a general stage. */
void APIENTRY sgl_CombinerInputNV(GLenum stage, GLenum portion, GLenum variable, GLenum input, GLenum mapping,
                                  GLenum usage) {
  sgl_context *c = outside();
  sgl_rc_stage *st;
  int p;
  if (!c) return;
  st = stage_of(c, stage, portion, &p);
  if (!st) return;
  if (variable < GL_VARIABLE_A_NV || variable > GL_VARIABLE_D_NV || !readable(input) || !mapping_ok(mapping) ||
      (usage != GL_RGB && usage != GL_ALPHA && usage != GL_BLUE)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if ((p && usage == GL_RGB) || (!p && usage == GL_BLUE) || (usage == GL_ALPHA && input == GL_FOG)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  st->var[p][variable - GL_VARIABLE_A_NV].input = input;
  st->var[p][variable - GL_VARIABLE_A_NV].mapping = mapping;
  st->var[p][variable - GL_VARIABLE_A_NV].usage = usage;
}

/* glCombinerOutputNV: sets the outputs of a general stage. */
void APIENTRY sgl_CombinerOutputNV(GLenum stage, GLenum portion, GLenum ab, GLenum cd, GLenum sum, GLenum scale,
                                   GLenum bias, GLboolean abdot, GLboolean cddot, GLboolean mux) {
  sgl_context *c = outside();
  sgl_rc_stage *st;
  int p;
  if (!c) return;
  st = stage_of(c, stage, portion, &p);
  if (!st) return;
  if (!writable(ab) || !writable(cd) || !writable(sum) ||
      (scale != GL_NONE && scale != GL_SCALE_BY_TWO_NV && scale != GL_SCALE_BY_FOUR_NV &&
       scale != GL_SCALE_BY_ONE_HALF_NV) ||
      (bias != GL_NONE && bias != GL_BIAS_BY_NEGATIVE_ONE_HALF_NV)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (p && (abdot || cddot)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (bias != GL_NONE && (scale == GL_SCALE_BY_FOUR_NV || scale == GL_SCALE_BY_ONE_HALF_NV)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if ((ab != GL_DISCARD_NV && (ab == cd || ab == sum)) || (cd != GL_DISCARD_NV && cd == sum)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  st->ab[p] = ab;
  st->cd[p] = cd;
  st->sum[p] = sum;
  st->scale[p] = scale;
  st->bias[p] = bias;
  st->abdot[p] = abdot != 0;
  st->cddot[p] = cddot != 0;
  st->mux[p] = mux != 0;
}

/* glFinalCombinerInputNV: sets an input variable of the final stage. */
void APIENTRY sgl_FinalCombinerInputNV(GLenum variable, GLenum input, GLenum mapping, GLenum usage) {
  sgl_context *c = outside();
  int pseudo;
  if (!c) return;
  pseudo = input == GL_E_TIMES_F_NV || input == GL_SPARE0_PLUS_SECONDARY_COLOR_NV;
  if (variable < GL_VARIABLE_A_NV || variable > GL_VARIABLE_G_NV || !(readable(input) || pseudo) ||
      (mapping != GL_UNSIGNED_IDENTITY_NV && mapping != GL_UNSIGNED_INVERT_NV) ||
      (usage != GL_RGB && usage != GL_ALPHA && usage != GL_BLUE)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if ((pseudo && variable >= GL_VARIABLE_E_NV) ||
      (variable == GL_VARIABLE_A_NV && input == GL_SPARE0_PLUS_SECONDARY_COLOR_NV) ||
      (variable == GL_VARIABLE_G_NV && usage == GL_RGB) || (variable != GL_VARIABLE_G_NV && usage == GL_BLUE) ||
      (pseudo && usage != GL_RGB)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->a.rc.final[variable - GL_VARIABLE_A_NV].input = input;
  c->a.rc.final[variable - GL_VARIABLE_A_NV].mapping = mapping;
  c->a.rc.final[variable - GL_VARIABLE_A_NV].usage = usage;
}

/* Gives a value of an input variable for pname of the get functions of
 * the inputs, or -1 with GL_INVALID_ENUM. */
static GLint var_value(const sgl_rc_var *v, GLenum pname) {
  switch (pname) {
    case GL_COMBINER_INPUT_NV: return (GLint)v->input;
    case GL_COMBINER_MAPPING_NV: return (GLint)v->mapping;
    case GL_COMBINER_COMPONENT_USAGE_NV: return (GLint)v->usage;
    default: sgl_error(GL_INVALID_ENUM); return -1;
  }
}

/* glGetCombinerInputParameterivNV: gives the state of an input variable
 * of a general stage. */
void APIENTRY sgl_GetCombinerInputParameterivNV(GLenum stage, GLenum portion, GLenum variable, GLenum pname,
                                                GLint *params) {
  sgl_context *c = outside();
  sgl_rc_stage *st;
  int p;
  GLint v;
  if (!c) return;
  st = stage_of(c, stage, portion, &p);
  if (!st) return;
  if (variable < GL_VARIABLE_A_NV || variable > GL_VARIABLE_D_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  v = var_value(&st->var[p][variable - GL_VARIABLE_A_NV], pname);
  if (v >= 0) params[0] = v;
}

/* glGetCombinerInputParameterfvNV: the float form of
 * glGetCombinerInputParameterivNV. */
void APIENTRY sgl_GetCombinerInputParameterfvNV(GLenum stage, GLenum portion, GLenum variable, GLenum pname,
                                                GLfloat *params) {
  GLint v = -1;
  sgl_GetCombinerInputParameterivNV(stage, portion, variable, pname, &v);
  if (v >= 0) params[0] = (GLfloat)v;
}

/* glGetCombinerOutputParameterivNV: gives the state of the outputs of a
 * general stage. */
void APIENTRY sgl_GetCombinerOutputParameterivNV(GLenum stage, GLenum portion, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  sgl_rc_stage *st;
  int p;
  if (!c) return;
  st = stage_of(c, stage, portion, &p);
  if (!st) return;
  switch (pname) {
    case GL_COMBINER_AB_OUTPUT_NV: params[0] = (GLint)st->ab[p]; break;
    case GL_COMBINER_CD_OUTPUT_NV: params[0] = (GLint)st->cd[p]; break;
    case GL_COMBINER_SUM_OUTPUT_NV: params[0] = (GLint)st->sum[p]; break;
    case GL_COMBINER_SCALE_NV: params[0] = (GLint)st->scale[p]; break;
    case GL_COMBINER_BIAS_NV: params[0] = (GLint)st->bias[p]; break;
    case GL_COMBINER_AB_DOT_PRODUCT_NV: params[0] = st->abdot[p]; break;
    case GL_COMBINER_CD_DOT_PRODUCT_NV: params[0] = st->cddot[p]; break;
    case GL_COMBINER_MUX_SUM_NV: params[0] = st->mux[p]; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetCombinerOutputParameterfvNV: the float form of
 * glGetCombinerOutputParameterivNV. */
void APIENTRY sgl_GetCombinerOutputParameterfvNV(GLenum stage, GLenum portion, GLenum pname, GLfloat *params) {
  GLint v = -1;
  sgl_GetCombinerOutputParameterivNV(stage, portion, pname, &v);
  if (v >= 0) params[0] = (GLfloat)v;
}

/* glGetFinalCombinerInputParameterivNV: gives the state of an input
 * variable of the final stage. */
void APIENTRY sgl_GetFinalCombinerInputParameterivNV(GLenum variable, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  GLint v;
  if (!c) return;
  if (variable < GL_VARIABLE_A_NV || variable > GL_VARIABLE_G_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  v = var_value(&c->a.rc.final[variable - GL_VARIABLE_A_NV], pname);
  if (v >= 0) params[0] = v;
}

/* glGetFinalCombinerInputParameterfvNV: the float form of
 * glGetFinalCombinerInputParameterivNV. */
void APIENTRY sgl_GetFinalCombinerInputParameterfvNV(GLenum variable, GLenum pname, GLfloat *params) {
  GLint v = -1;
  sgl_GetFinalCombinerInputParameterivNV(variable, pname, &v);
  if (v >= 0) params[0] = (GLfloat)v;
}

/* Gives a value of glGet for the combiners (see sgl.h). Gives the
 * number of values, or 0 when pname is not one of them. */
int sgl_rc_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind) {
  switch (pname) {
    case GL_MAX_GENERAL_COMBINERS_NV: v[0] = SGL_MAX_COMBINERS; *kind = SGL_GET_INT; return 1;
    case GL_NUM_GENERAL_COMBINERS_NV: v[0] = (GLfloat)c->a.rc.ngc; *kind = SGL_GET_INT; return 1;
    case GL_COLOR_SUM_CLAMP_NV: v[0] = (GLfloat)c->a.rc.clamp; *kind = SGL_GET_BOOL; return 1;
    case GL_CONSTANT_COLOR0_NV:
    case GL_CONSTANT_COLOR1_NV:
      memcpy(v, c->a.rc.constant[pname - GL_CONSTANT_COLOR0_NV], 16);
      *kind = SGL_GET_FLOAT;
      return 4;
    default: return 0;
  }
}

/* ---- The program ---- */

/* The names of the texture targets (SGL_TT_) in a program. */
static const char *const target_name[] = {"1D", "2D", "3D", "CUBE", "RECT"};

/* Gives the texture target (SGL_TT_) + 1 of the enabled texture of unit
 * u, or 0 when no texture is enabled (see sgl.h). */
int sgl_unit_tt(sgl_context *c, int u) {
  sgl_texture *t = sgl_unit_texture(c, u);
  if (!t) return 0;
  switch (t->target) {
    case GL_TEXTURE_1D: return SGL_TT_1D + 1;
    case GL_TEXTURE_3D: return SGL_TT_3D + 1;
    case GL_TEXTURE_CUBE_MAP: return SGL_TT_CUBE + 1;
    case GL_TEXTURE_RECTANGLE_ARB: return SGL_TT_RECT + 1;
    default: return SGL_TT_2D + 1;
  }
}

/* Writes the name of register r in the program to out. ef and ss are
 * the pseudo registers of the final stage. stage is the general stage
 * (-1 for the final stage), for the constant colors. */
static void reg_name(char *out, GLenum r, int stage, int perstage) {
  if (r >= GL_TEXTURE0 && r < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) {
    sprintf(out, "t%d", (int)(r - GL_TEXTURE0));
    return;
  }
  switch (r) {
    case GL_CONSTANT_COLOR0_NV:
    case GL_CONSTANT_COLOR1_NV:
      sprintf(out, "L[%d]", (int)(r - GL_CONSTANT_COLOR0_NV) + (stage >= 0 && perstage ? 2 + 2 * stage : 0));
      break;
    case GL_FOG: strcpy(out, "fog"); break;
    case GL_PRIMARY_COLOR_NV: strcpy(out, "pri"); break;
    case GL_SECONDARY_COLOR_NV: strcpy(out, "sec"); break;
    case GL_SPARE0_NV: strcpy(out, "s0"); break;
    case GL_SPARE1_NV: strcpy(out, "s1"); break;
    case GL_E_TIMES_F_NV: strcpy(out, "ef"); break;
    case GL_SPARE0_PLUS_SECONDARY_COLOR_NV: strcpy(out, "ss"); break;
    default: strcpy(out, "K.x"); break; /* GL_ZERO */
  }
}

/* Writes the instructions that put input variable v into temporary
 * name with write mask mask: the register, its component usage and the
 * mapping. */
static void emit_var(sgl_strbuf *b, const sgl_rc_var *v, const char *name, const char *mask, int stage,
                     int perstage) {
  char r[16];
  const char *sw = v->usage == GL_ALPHA ? ".w" : v->usage == GL_BLUE ? ".z" : "";
  reg_name(r, v->input, stage, perstage);
  if (v->input == GL_ZERO) sw = "";
  sgl_strbuf_printf(b, "MOV %s%s, %s%s;\n", name, mask, r, sw);
  if (v->mapping == GL_SIGNED_IDENTITY_NV) return;
  if (v->mapping == GL_SIGNED_NEGATE_NV) {
    sgl_strbuf_printf(b, "MOV %s%s, -%s;\n", name, mask, name);
    return;
  }
  if (v->mapping == GL_UNSIGNED_INVERT_NV) {
    sgl_strbuf_printf(b, "MOV_SAT %s%s, %s;\nADD %s%s, K.y, -%s;\n", name, mask, name, name, mask, name);
    return;
  }
  sgl_strbuf_printf(b, "MAX %s%s, %s, K.x;\n", name, mask, name);
  switch (v->mapping) {
    case GL_EXPAND_NORMAL_NV: sgl_strbuf_printf(b, "MAD %s%s, %s, K.z, J.y;\n", name, mask, name); break;
    case GL_EXPAND_NEGATE_NV: sgl_strbuf_printf(b, "MAD %s%s, %s, -K.z, K.y;\n", name, mask, name); break;
    case GL_HALF_BIAS_NORMAL_NV: sgl_strbuf_printf(b, "ADD %s%s, %s, -K.w;\n", name, mask, name); break;
    case GL_HALF_BIAS_NEGATE_NV: sgl_strbuf_printf(b, "ADD %s%s, -%s, K.w;\n", name, mask, name); break;
    default: break; /* GL_UNSIGNED_IDENTITY_NV */
  }
}

/* Writes the instructions of general stage s of key k. */
static void emit_stage(sgl_strbuf *b, const struct sgl_rc_cache *k, int s) {
  static const char *const masks[2] = {".xyz", ".w"};
  static const char *const outs[3] = {"ab", "cd", "sm"};
  const sgl_rc_stage *st = &k->rc.stage[s];
  int p, i;
  char r[16], name[16];
  sgl_strbuf_printf(b, "# general stage %d\n", s);
  for (p = 0; p < 2; p++)
    for (i = 0; i < 4; i++) {
      sprintf(name, "v%d", i);
      emit_var(b, &st->var[p][i], name, masks[p], s, k->perstage);
    }
  if (st->mux[0] || st->mux[1]) sgl_strbuf_printf(b, "SGE m, s0.w, K.w;\n");
  for (p = 0; p < 2; p++) {
    const char *m = masks[p];
    GLenum dst[3];
    dst[0] = st->ab[p];
    dst[1] = st->cd[p];
    dst[2] = st->sum[p];
    sgl_strbuf_printf(b, "%s ab%s, v0, v1;\n", st->abdot[p] ? "DP3" : "MUL", m);
    sgl_strbuf_printf(b, "%s cd%s, v2, v3;\n", st->cddot[p] ? "DP3" : "MUL", m);
    if (st->mux[p])
      sgl_strbuf_printf(b, "LRP sm%s, m, cd, ab;\n", m);
    else
      sgl_strbuf_printf(b, "ADD sm%s, ab, cd;\n", m);
    for (i = 0; i < 3; i++) {
      if (dst[i] == GL_DISCARD_NV) continue;
      if (st->bias[p] != GL_NONE) sgl_strbuf_printf(b, "ADD %s%s, %s, -K.w;\n", outs[i], m, outs[i]);
      switch (st->scale[p]) {
        case GL_SCALE_BY_TWO_NV: sgl_strbuf_printf(b, "MUL %s%s, %s, K.z;\n", outs[i], m, outs[i]); break;
        case GL_SCALE_BY_FOUR_NV: sgl_strbuf_printf(b, "MUL %s%s, %s, J.x;\n", outs[i], m, outs[i]); break;
        case GL_SCALE_BY_ONE_HALF_NV: sgl_strbuf_printf(b, "MUL %s%s, %s, K.w;\n", outs[i], m, outs[i]); break;
        default: break;
      }
      sgl_strbuf_printf(b, "MIN %s%s, %s, K.y;\nMAX %s%s, %s, J.y;\n", outs[i], m, outs[i], outs[i], m, outs[i]);
    }
  }
  /* The outputs are written after the two portions read the registers. */
  for (p = 0; p < 2; p++) {
    GLenum dst[3];
    dst[0] = st->ab[p];
    dst[1] = st->cd[p];
    dst[2] = st->sum[p];
    for (i = 0; i < 3; i++) {
      if (dst[i] == GL_DISCARD_NV) continue;
      reg_name(r, dst[i], s, 0);
      sgl_strbuf_printf(b, "MOV %s%s, %s;\n", r, masks[p], outs[i]);
    }
  }
}

/* Writes the text of the program of key k to b. */
static void emit_program(sgl_strbuf *b, const struct sgl_rc_cache *k) {
  const sgl_rc *rc = &k->rc;
  int u, s;
  sgl_strbuf_printf(b, "!!ARBfp1.0\n");
  sgl_strbuf_printf(b, "PARAM K = {0, 1, 2, 0.5};\nPARAM J = {4, -1, 1.4426950408889634, 0};\n");
  sgl_strbuf_printf(b, "PARAM L[%d] = { program.local[0..%d] };\n", 2 + 2 * SGL_MAX_COMBINERS,
                    1 + 2 * SGL_MAX_COMBINERS);
  sgl_strbuf_printf(b, "PARAM F = state.fog.params;\n");
  sgl_strbuf_printf(b, "TEMP pri, sec, s0, s1, fog, v0, v1, v2, v3, ab, cd, sm, m, x, ef, ss;\n");
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) sgl_strbuf_printf(b, "TEMP t%d;\n", u);
  sgl_strbuf_printf(b, "MOV pri, fragment.color.primary;\nMOV sec, fragment.color.secondary;\n");
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    int t = k->tex[u] - 1;
    if (t < 0)
      sgl_strbuf_printf(b, "MOV t%d, K.x;\n", u);
    else
      sgl_strbuf_printf(b, "%s t%d, fragment.texcoord[%d], texture[%d], %s;\n", t == SGL_TT_CUBE ? "TEX" : "TXP",
                        u, u, u, target_name[t]);
  }
  sgl_strbuf_printf(b, "MOV s0, K.x;\nMOV s1, K.x;\n");
  if (k->tex[0]) sgl_strbuf_printf(b, "MOV s0.w, t0.w;\n");
  /* The fog register: the fog color, and the fog factor in alpha. */
  sgl_strbuf_printf(b, "MOV fog, state.fog.color;\n");
  switch (k->fog) {
    case GL_LINEAR: sgl_strbuf_printf(b, "ADD x, F.z, -fragment.fogcoord.x;\nMUL_SAT fog.w, x, F.w;\n"); break;
    case GL_EXP:
      sgl_strbuf_printf(b, "MUL x, F.x, fragment.fogcoord.x;\nMUL x, x, J.z;\nEX2_SAT fog.w, -x.x;\n");
      break;
    case GL_EXP2:
      sgl_strbuf_printf(b, "MUL x, F.x, fragment.fogcoord.x;\nMUL x, x, x;\nMUL x, x, J.z;\n"
                           "EX2_SAT fog.w, -x.x;\n");
      break;
    default: sgl_strbuf_printf(b, "MOV fog.w, K.y;\n"); break;
  }
  for (s = 0; s < rc->ngc; s++) emit_stage(b, k, s);
  /* The final stage. */
  sgl_strbuf_printf(b, "# final stage\n");
  emit_var(b, &rc->final[4], "v0", ".xyz", -1, 0);
  emit_var(b, &rc->final[5], "v1", ".xyz", -1, 0);
  sgl_strbuf_printf(b, "MUL ef, v0, v1;\nMOV ef.w, K.x;\n");
  sgl_strbuf_printf(b, "MAX x, s0, K.x;\nMAX ss, sec, K.x;\nADD ss, x, ss;\n");
  if (rc->clamp) sgl_strbuf_printf(b, "MIN ss, ss, K.y;\n");
  sgl_strbuf_printf(b, "MOV ss.w, K.x;\n");
  emit_var(b, &rc->final[0], "v0", ".xyz", -1, 0);
  emit_var(b, &rc->final[1], "v1", ".xyz", -1, 0);
  emit_var(b, &rc->final[2], "v2", ".xyz", -1, 0);
  emit_var(b, &rc->final[3], "v3", ".xyz", -1, 0);
  emit_var(b, &rc->final[6], "x", ".w", -1, 0);
  sgl_strbuf_printf(b, "LRP ab.xyz, v0, v1, v2;\nADD ab.xyz, ab, v3;\n");
  sgl_strbuf_printf(b, "MIN result.color.xyz, ab, K.y;\nMOV result.color.w, x.w;\nEND\n");
}

/* Tells if the combiners a and b make the same program: all their
 * state other than the constant colors is the same. */
static int same_rc(const sgl_rc *a, const sgl_rc *b) {
  int s;
  for (s = 0; s < SGL_MAX_COMBINERS; s++)
    if (memcmp(&a->stage[s], &b->stage[s], offsetof(sgl_rc_stage, constant)) != 0) return 0;
  return memcmp(a->final, b->final, sizeof a->final) == 0 && a->ngc == b->ngc && a->clamp == b->clamp;
}

/* Gives the fragment program of the combiners of c, made again when the
 * state changed, with its constant colors in the local parameters.
 * Gives NULL when there is no memory. */
sgl_program *sgl_rc_program(sgl_context *c) {
  struct sgl_rc_cache *k = c->rc_cache;
  GLint tex[SGL_MAX_TEXTURE_UNITS], fog, perstage;
  int u, s;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) tex[u] = sgl_unit_tt(c, u);
  fog = c->a.enabled[SGL_FOG] ? (GLint)c->a.fog_mode : 0;
  perstage = c->a.enabled[SGL_PER_STAGE_CONSTANTS];
  if (!k || !k->prog || !same_rc(&c->a.rc, &k->rc) || memcmp(tex, k->tex, sizeof tex) != 0 || fog != k->fog ||
      perstage != k->perstage) {
    sgl_strbuf b;
    if (!k) {
      k = (struct sgl_rc_cache *)calloc(1, sizeof *k);
      if (!k) {
        sgl_error(GL_OUT_OF_MEMORY);
        return NULL;
      }
      c->rc_cache = k;
    }
    sgl_program_unref(k->prog);
    k->prog = NULL;
    k->rc = c->a.rc;
    memcpy(k->tex, tex, sizeof tex);
    k->fog = fog;
    k->perstage = perstage;
    memset(&b, 0, sizeof b);
    emit_program(&b, k);
    if (b.fail) {
      free(b.s);
      sgl_error(GL_OUT_OF_MEMORY);
      return NULL;
    }
    k->prog = sgl_program_make(c, GL_FRAGMENT_PROGRAM_ARB, b.s);
    free(b.s);
    if (!k->prog) return NULL;
  }
  sgl_program_set_local(k->prog, 0, c->a.rc.constant[0]);
  sgl_program_set_local(k->prog, 1, c->a.rc.constant[1]);
  for (s = 0; s < SGL_MAX_COMBINERS; s++) {
    sgl_program_set_local(k->prog, 2 + 2 * s, c->a.rc.stage[s].constant[0]);
    sgl_program_set_local(k->prog, 3 + 2 * s, c->a.rc.stage[s].constant[1]);
  }
  return k->prog;
}
