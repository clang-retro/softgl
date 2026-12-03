/* nvprog.c - the NVIDIA vertex programs of the software OpenGL
 * (GL_NV_vertex_program and GL_NV_vertex_program1_1).
 *
 * glLoadProgramNV changes the text of a vertex program (!!VP1.0 or
 * !!VP1.1) or a vertex state program (!!VSP1.0) into the text of an ARB
 * vertex program, and program.c compiles that text. The registers
 * change as follows:
 *
 *   - v[n] and v[NAME] become vertex.attrib[n].
 *   - o[NAME] becomes the result of the same meaning. The texture
 *     coordinates of units that softgl does not have go to a temporary
 *     that nothing reads.
 *   - c[...] is an array of the 96 environment parameters of the vertex
 *     programs: the program parameters of GL_NV_vertex_program are the
 *     environment parameters of GL_ARB_vertex_program.
 *   - R0 to R11 and A0 are temporaries and an address register.
 *
 * A vertex state program writes program parameters. Each parameter that
 * it writes with an absolute address becomes a temporary Cn, which has
 * the value of the parameter at the start. glExecuteProgramNV runs the
 * program and copies these temporaries back to the parameters.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

/* The number of program parameters. */
#define NPARAMS SGL_MAX_PROGRAM_ENV

/* The most instructions of a program of GL_NV_vertex_program. */
#define MAX_INSTRUCTIONS 128

/* The first temporary of the parameters that a vertex state program
 * writes: R0 to R11 and the temporary XT come first. */
#define FIRST_C 13

/* The state of a translation. */
typedef struct nvtr {
  const char *s;
  size_t len, pos;
  int state;          /* a vertex state program */
  int vp11;           /* !!VP1.1 */
  int invariant;      /* OPTION NV_position_invariant */
  int hpos;           /* the program writes o[HPOS] */
  int ninst;
  int nwritten;
  unsigned char written[NPARAMS]; /* a state program writes c[n] */
  sgl_strbuf body;
  int err;
  size_t errpos;
  const char *msg;
} nvtr;

/* Records the first error of a translation at the current position. */
static void tr_fail(nvtr *t, const char *msg) {
  if (t->err) return;
  t->err = 1;
  t->errpos = t->pos;
  t->msg = msg;
}

/* Skips white space and comments. */
static void tr_skip(nvtr *t) {
  while (t->pos < t->len) {
    char ch = t->s[t->pos];
    if (ch == '#') {
      while (t->pos < t->len && t->s[t->pos] != '\n') t->pos++;
    } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      t->pos++;
    } else {
      break;
    }
  }
}

/* Reads a name (letters, digits and _) into out (size bytes). Gives 0
 * when there is no name. */
static int tr_name(nvtr *t, char *out, size_t size) {
  size_t n = 0;
  tr_skip(t);
  while (t->pos < t->len) {
    char ch = t->s[t->pos];
    if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) break;
    if (n + 1 < size) out[n++] = ch;
    t->pos++;
  }
  out[n] = 0;
  return n > 0;
}

/* Reads the character ch, or records an error. */
static int tr_expect(nvtr *t, char ch) {
  tr_skip(t);
  if (t->pos < t->len && t->s[t->pos] == ch) {
    t->pos++;
    return 1;
  }
  tr_fail(t, ch == ';' ? "a ';' is necessary" : ch == ']' ? "a ']' is necessary" : "a character is missing");
  return 0;
}

/* Tells if the next character is ch, and reads it then. */
static int tr_accept(nvtr *t, char ch) {
  tr_skip(t);
  if (t->pos < t->len && t->s[t->pos] == ch) {
    t->pos++;
    return 1;
  }
  return 0;
}

/* Reads a decimal number. Gives -1 when there is none. */
static int tr_int(nvtr *t) {
  int v = 0, n = 0;
  tr_skip(t);
  while (t->pos < t->len && t->s[t->pos] >= '0' && t->s[t->pos] <= '9' && n < 6) {
    v = v * 10 + (t->s[t->pos] - '0');
    t->pos++;
    n++;
  }
  return n ? v : -1;
}

/* Gives the attribute number of the name of a vertex attribute
 * register, or -1. */
static int attrib_index(const char *name) {
  static const char *const names[] = {"OPOS", "WGHT", "NRML", "COL0", "COL1", "FOGC", "6", "7",
                                      "TEX0", "TEX1", "TEX2", "TEX3", "TEX4", "TEX5", "TEX6", "TEX7"};
  int i;
  for (i = 0; i < 16; i++)
    if (strcmp(name, names[i]) == 0) return i;
  if (name[0] >= '0' && name[0] <= '9') {
    i = atoi(name);
    if (i < 16 && (i >= 10 || name[1] == 0)) return i;
  }
  return -1;
}

/* Writes the ARB name of output register name to out. Gives 0 when the
 * name is not an output. */
static int output_name(nvtr *t, const char *name, char *out) {
  if (strcmp(name, "HPOS") == 0) strcpy(out, "result.position");
  else if (strcmp(name, "COL0") == 0) strcpy(out, "result.color.front.primary");
  else if (strcmp(name, "COL1") == 0) strcpy(out, "result.color.front.secondary");
  else if (strcmp(name, "BFC0") == 0) strcpy(out, "result.color.back.primary");
  else if (strcmp(name, "BFC1") == 0) strcpy(out, "result.color.back.secondary");
  else if (strcmp(name, "FOGC") == 0) strcpy(out, "result.fogcoord");
  else if (strcmp(name, "PSIZ") == 0) strcpy(out, "result.pointsize");
  else if (strncmp(name, "TEX", 3) == 0 && name[3] >= '0' && name[3] <= '7' && name[4] == 0) {
    int u = name[3] - '0';
    if (u < SGL_MAX_TEXTURE_UNITS)
      sprintf(out, "result.texcoord[%d]", u);
    else
      strcpy(out, "XT");
  } else {
    return 0;
  }
  if (strcmp(name, "HPOS") == 0) t->hpos = 1;
  return 1;
}

/* Tells if name is a temporary register: R0 to R11. */
static int is_temp(const char *name) {
  if (name[0] != 'R' || name[1] < '0' || name[1] > '9') return 0;
  if (name[2] == 0) return 1;
  return name[1] == '1' && (name[2] == '0' || name[2] == '1') && name[3] == 0;
}

/* Reads an operand and writes its ARB form. dst tells that it is the
 * destination of the instruction. */
static void tr_operand(nvtr *t, int dst) {
  char name[16], reg[48];
  sgl_strbuf *b = &t->body;
  int neg = !dst && tr_accept(t, '-');
  if (!tr_name(t, name, sizeof name)) {
    tr_fail(t, "a register is necessary");
    return;
  }
  if (strcmp(name, "v") == 0 || strcmp(name, "o") == 0) {
    char what[16];
    int is_out = name[0] == 'o';
    if (!tr_expect(t, '[') || !tr_name(t, what, sizeof what)) {
      tr_fail(t, "a register name is necessary");
      return;
    }
    if (is_out) {
      if (t->state || !output_name(t, what, reg)) {
        tr_fail(t, "the output register is not valid");
        return;
      }
    } else {
      int n = attrib_index(what);
      if (n < 0 || (t->state && n != 0)) {
        tr_fail(t, "the attribute register is not valid");
        return;
      }
      sprintf(reg, "vertex.attrib[%d]", n);
    }
    if (!tr_expect(t, ']')) return;
  } else if (strcmp(name, "c") == 0) {
    int n;
    if (!tr_expect(t, '[')) return;
    tr_skip(t);
    if (t->pos < t->len && t->s[t->pos] == 'A') {
      /* A relative address: A0.x, with an offset. */
      char a[8], comp[8];
      int sign = 0, off = 0;
      if (dst || !tr_name(t, a, sizeof a) || strcmp(a, "A0") != 0 || !tr_expect(t, '.') ||
          !tr_name(t, comp, sizeof comp) || strcmp(comp, "x") != 0) {
        tr_fail(t, "the relative address is not valid");
        return;
      }
      if (tr_accept(t, '+')) sign = 1;
      else if (tr_accept(t, '-')) sign = -1;
      if (sign) {
        off = tr_int(t);
        if (off < 0 || (sign > 0 && off > 63) || (sign < 0 && off > 64)) {
          tr_fail(t, "the offset is not valid");
          return;
        }
      }
      if (!tr_expect(t, ']')) return;
      if (sign)
        sprintf(reg, "c[A0.x %c %d]", sign > 0 ? '+' : '-', off);
      else
        strcpy(reg, "c[A0.x]");
    } else {
      n = tr_int(t);
      if (n < 0 || n >= NPARAMS) {
        tr_fail(t, "the parameter is not valid");
        return;
      }
      if (!tr_expect(t, ']')) return;
      if (dst && t->state && !t->written[n]) {
        t->written[n] = 1;
        t->nwritten++;
      }
      if (t->state && t->written[n])
        sprintf(reg, "C%d", n);
      else
        sprintf(reg, "c[%d]", n);
    }
  } else if (is_temp(name) || strcmp(name, "A0") == 0) {
    strcpy(reg, name);
  } else {
    tr_fail(t, "the register is not valid");
    return;
  }
  sgl_strbuf_printf(b, "%s%s", neg ? "-" : "", reg);
  /* The swizzle or the write mask. */
  if (tr_accept(t, '.')) {
    char sw[8];
    if (!tr_name(t, sw, sizeof sw)) {
      tr_fail(t, "a swizzle is necessary");
      return;
    }
    sgl_strbuf_printf(b, ".%s", sw);
  }
}

/* Gives the number of source operands of opcode op, or -1 when op is
 * not an opcode. */
static int opcode_sources(const nvtr *t, const char *op) {
  static const char *const ops[] = {"ARL", "MOV", "LIT", "RCP", "RSQ", "EXP", "LOG", "MUL", "ADD", "DP3", "DP4",
                                    "DST", "MIN", "MAX", "SLT", "SGE", "MAD", "DPH", "RCC", "SUB", "ABS"};
  static const int nsrc[] = {1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 2, 1};
  int i;
  for (i = 0; i < (int)(sizeof ops / sizeof ops[0]); i++)
    if (strcmp(op, ops[i]) == 0) return i >= 17 && !t->vp11 ? -1 : nsrc[i];
  return -1;
}

/* Translates the body of the program after the header. */
static void tr_body(nvtr *t) {
  char op[16];
  for (;;) {
    int nsrc, i;
    if (t->err) return;
    if (!tr_name(t, op, sizeof op)) {
      tr_fail(t, "an instruction is necessary");
      return;
    }
    if (strcmp(op, "END") == 0) return;
    if (strcmp(op, "OPTION") == 0) {
      char opt[32];
      if (!t->vp11 || t->ninst || !tr_name(t, opt, sizeof opt) || strcmp(opt, "NV_position_invariant") != 0) {
        tr_fail(t, "the option is not valid");
        return;
      }
      t->invariant = 1;
      tr_expect(t, ';');
      continue;
    }
    nsrc = opcode_sources(t, op);
    if (nsrc < 0) {
      tr_fail(t, "the instruction is not valid");
      return;
    }
    if (++t->ninst > MAX_INSTRUCTIONS) {
      tr_fail(t, "the program has too many instructions");
      return;
    }
    sgl_strbuf_printf(&t->body, "%s ", strcmp(op, "RCC") == 0 ? "RCP" : op);
    tr_operand(t, 1);
    for (i = 0; i < nsrc; i++) {
      if (!tr_expect(t, ',')) return;
      sgl_strbuf_printf(&t->body, ", ");
      tr_operand(t, 0);
    }
    tr_expect(t, ';');
    sgl_strbuf_printf(&t->body, ";\n");
  }
}

/* Translates text (len bytes) for target. Gives the ARB text, which the
 * caller frees, or NULL after an error in t. */
static char *translate(nvtr *t, GLenum target, const char *text, size_t len) {
  sgl_strbuf out;
  int i, pass;
  memset(t, 0, sizeof *t);
  t->s = text;
  t->len = len;
  if (target == GL_VERTEX_STATE_PROGRAM_NV) {
    if (len < 8 || memcmp(text, "!!VSP1.0", 8) != 0) {
      tr_fail(t, "the program must start with !!VSP1.0");
      return NULL;
    }
    t->pos = 8;
    t->state = 1;
  } else if (len >= 7 && (memcmp(text, "!!VP1.0", 7) == 0 || memcmp(text, "!!VP1.1", 7) == 0)) {
    t->pos = 7;
    t->vp11 = text[6] == '1';
  } else {
    tr_fail(t, "the program must start with !!VP1.0 or !!VP1.1");
    return NULL;
  }
  /* A state program is read two times: the first time finds the
   * parameters that it writes. */
  for (pass = t->state ? 0 : 1; pass < 2; pass++) {
    size_t start = t->pos;
    free(t->body.s);
    memset(&t->body, 0, sizeof t->body);
    t->ninst = 0;
    t->hpos = 0;
    tr_body(t);
    if (pass == 0) t->pos = start;
  }
  if (!t->err && !t->state && !t->invariant && !t->hpos) tr_fail(t, "the program must write o[HPOS]");
  if (!t->err && FIRST_C + t->nwritten > SGL_MAX_PROGRAM_TEMPS)
    tr_fail(t, "the program writes too many parameters");
  if (!t->err && t->body.fail) tr_fail(t, "no memory");
  if (t->err) {
    free(t->body.s);
    t->body.s = NULL;
    return NULL;
  }
  memset(&out, 0, sizeof out);
  sgl_strbuf_printf(&out, "!!ARBvp1.0\n");
  if (t->invariant || t->state) sgl_strbuf_printf(&out, "OPTION ARB_position_invariant;\n");
  sgl_strbuf_printf(&out, "TEMP R0, R1, R2, R3, R4, R5, R6, R7, R8, R9, R10, R11;\nTEMP XT;\nADDRESS A0;\n");
  sgl_strbuf_printf(&out, "PARAM c[%d] = { program.env[0..%d] };\n", NPARAMS, NPARAMS - 1);
  for (i = 0; i < NPARAMS; i++)
    if (t->written[i]) sgl_strbuf_printf(&out, "TEMP C%d;\n", i);
  for (i = 0; i < NPARAMS; i++)
    if (t->written[i]) sgl_strbuf_printf(&out, "MOV C%d, c[%d];\n", i, i);
  sgl_strbuf_printf(&out, "%sEND\n", t->body.s ? t->body.s : "");
  free(t->body.s);
  t->body.s = NULL;
  if (out.fail) {
    free(out.s);
    tr_fail(t, "no memory");
    return NULL;
  }
  return out.s;
}

/* ---- The tracked matrices ---- */

/* Gives the matrix that tracking matrix m names, in *tmp when it is a
 * product. */
static const sgl_matrix *tracked_matrix(sgl_context *c, GLenum m, sgl_matrix *tmp) {
  if (m >= GL_TEXTURE0 && m < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) return c->texture[m - GL_TEXTURE0].top;
  if (m >= GL_MATRIX0_NV && m < GL_MATRIX0_NV + SGL_MAX_PROGRAM_MATRICES)
    return c->program_matrix[m - GL_MATRIX0_NV].top;
  switch (m) {
    case GL_MODELVIEW: return c->modelview.top;
    case GL_PROJECTION: return c->projection.top;
    case GL_TEXTURE: return c->texture[c->a.active_texture].top;
    case GL_COLOR: return c->color_matrix.top;
    default: /* GL_MODELVIEW_PROJECTION_NV */
      sgl_matrix_mul(tmp, c->projection.top, c->modelview.top);
      return tmp;
  }
}

/* Writes the tracked matrices into their program parameters (see
 * sgl.h). */
void sgl_nv_track(sgl_context *c) {
  int g, r, i;
  for (g = 0; g < NPARAMS / 4; g++) {
    sgl_matrix tmp, inv;
    const sgl_matrix *m;
    GLenum x = c->nv_track[g][1];
    if (c->nv_track[g][0] == GL_NONE) continue;
    m = tracked_matrix(c, c->nv_track[g][0], &tmp);
    if (x == GL_INVERSE_NV || x == GL_INVERSE_TRANSPOSE_NV) {
      if (!sgl_matrix_invert(&inv, m)) sgl_matrix_identity(&inv);
      m = &inv;
    }
    for (r = 0; r < 4; r++) {
      GLfloat *p = sgl_program_env(c, 0, g * 4 + r);
      if (!p) return;
      for (i = 0; i < 4; i++) {
        if (x == GL_TRANSPOSE_NV || x == GL_INVERSE_TRANSPOSE_NV)
          p[i] = m->m[r * 4 + i];
        else
          p[i] = m->m[i * 4 + r];
      }
    }
  }
}

/* Gives a value of glGet for the vertex programs of
 * GL_NV_vertex_program (see sgl.h), or 0. */
int sgl_nv_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind) {
  (void)c;
  switch (pname) {
    case GL_MAX_TRACK_MATRICES_NV: v[0] = SGL_MAX_PROGRAM_MATRICES; *kind = SGL_GET_INT; return 1;
    case GL_MAX_TRACK_MATRIX_STACK_DEPTH_NV: v[0] = SGL_PROGRAM_MATRIX_DEPTH; *kind = SGL_GET_INT; return 1;
    default: return 0;
  }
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

/* glLoadProgramNV: loads the text of a vertex program or a vertex state
 * program into program id. */
void APIENTRY sgl_LoadProgramNV(GLenum target, GLuint id, GLsizei len, const GLubyte *program) {
  sgl_context *c = outside();
  nvtr t;
  char *arb;
  if (!c) return;
  if (target != GL_VERTEX_PROGRAM_NV && target != GL_VERTEX_STATE_PROGRAM_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (id == 0 || len < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  arb = translate(&t, target, (const char *)program, (size_t)len);
  if (!arb) {
    sgl_program_error(c, (GLint)t.errpos, t.msg);
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  sgl_program_load(c, id, target, (const char *)program, len, arb);
  free(arb);
}

/* Tells if program parameter index is in a group that tracks a
 * matrix. */
static int tracked(const sgl_context *c, GLuint index) { return c->nv_track[index / 4][0] != GL_NONE; }

/* glExecuteProgramNV: runs vertex state program id with v[0] set to
 * params. */
void APIENTRY sgl_ExecuteProgramNV(GLenum target, GLuint id, const GLfloat *params) {
  sgl_context *c = outside();
  sgl_program *p;
  GLfloat in[SGL_MAX_VERTEX_ATTRIBS][4], out[SGL_VP_OUTPUTS][4], tmp[SGL_MAX_PROGRAM_TEMPS][4];
  const char *text;
  GLsizei len;
  nvtr t;
  char *arb;
  int i, k;
  if (!c) return;
  if (target != GL_VERTEX_STATE_PROGRAM_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  p = sgl_program_find(c, id);
  if (!p || sgl_program_target(p) != GL_VERTEX_STATE_PROGRAM_NV || !sgl_program_valid(p)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  /* The translation tells which parameters the program writes. */
  text = sgl_program_string(p, &len);
  arb = translate(&t, target, text, (size_t)len);
  if (!arb) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  free(arb);
  for (i = 0; i < NPARAMS; i++)
    if (t.written[i] && tracked(c, (GLuint)i)) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  if (c->nv_tracks) sgl_nv_track(c);
  sgl_program_load_params(c, p, 0);
  memset(in, 0, sizeof in);
  memset(out, 0, sizeof out);
  memset(tmp, 0, sizeof tmp);
  memcpy(in[0], params, sizeof in[0]);
  sgl_program_run_temps(p, (const GLfloat(*)[4])in, out, NULL, NULL, tmp);
  for (i = 0, k = FIRST_C; i < NPARAMS; i++)
    if (t.written[i]) {
      GLfloat *e = sgl_program_env(c, 0, i);
      if (e) memcpy(e, tmp[k], sizeof tmp[k]);
      k++;
    }
}

/* glTrackMatrixNV: makes four program parameters track a matrix. */
void APIENTRY sgl_TrackMatrixNV(GLenum target, GLuint address, GLenum matrix, GLenum transform) {
  sgl_context *c = outside();
  int ok;
  if (!c) return;
  ok = (matrix >= GL_TEXTURE0 && matrix < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) ||
       (matrix >= GL_MATRIX0_NV && matrix < GL_MATRIX0_NV + SGL_MAX_PROGRAM_MATRICES);
  switch (matrix) {
    case GL_NONE: case GL_MODELVIEW: case GL_PROJECTION: case GL_TEXTURE: case GL_COLOR:
    case GL_MODELVIEW_PROJECTION_NV:
      ok = 1;
      break;
    default: break;
  }
  if (target != GL_VERTEX_PROGRAM_NV || !ok ||
      (transform != GL_IDENTITY_NV && transform != GL_INVERSE_NV && transform != GL_TRANSPOSE_NV &&
       transform != GL_INVERSE_TRANSPOSE_NV)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (address % 4 != 0 || address >= NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if ((c->nv_track[address / 4][0] != GL_NONE) != (matrix != GL_NONE)) c->nv_tracks += matrix != GL_NONE ? 1 : -1;
  c->nv_track[address / 4][0] = matrix;
  c->nv_track[address / 4][1] = transform;
}

/* glGetTrackMatrixivNV: gives the matrix or the transform that a group
 * of program parameters tracks. */
void APIENTRY sgl_GetTrackMatrixivNV(GLenum target, GLuint address, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  if (!c) return;
  if (target != GL_VERTEX_PROGRAM_NV || (pname != GL_TRACK_MATRIX_NV && pname != GL_TRACK_MATRIX_TRANSFORM_NV)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (address % 4 != 0 || address >= NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (pname == GL_TRACK_MATRIX_NV)
    params[0] = (GLint)c->nv_track[address / 4][0];
  else
    params[0] = c->nv_track[address / 4][0] == GL_NONE ? GL_IDENTITY_NV : (GLint)c->nv_track[address / 4][1];
}

/* glProgramParameter4fNV: sets a program parameter. The other forms come
 * here. */
void APIENTRY sgl_ProgramParameter4fNV(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  sgl_context *c = outside();
  GLfloat *p;
  if (!c) return;
  if (target != GL_VERTEX_PROGRAM_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (index >= NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (tracked(c, index)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  p = sgl_program_env(c, 0, (int)index);
  if (!p) return;
  p[0] = x;
  p[1] = y;
  p[2] = z;
  p[3] = w;
}

/* glProgramParameters4fvNV: sets count program parameters from index. */
void APIENTRY sgl_ProgramParameters4fvNV(GLenum target, GLuint index, GLsizei count, const GLfloat *v) {
  GLsizei i;
  if (count < 0 || index + (GLuint)count > NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < count; i++)
    sgl_ProgramParameter4fNV(target, index + (GLuint)i, v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]);
}

/* glProgramParameters4dvNV: the double form of
 * glProgramParameters4fvNV. */
void APIENTRY sgl_ProgramParameters4dvNV(GLenum target, GLuint index, GLsizei count, const GLdouble *v) {
  GLsizei i;
  if (count < 0 || index + (GLuint)count > NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < count; i++)
    SGL_DISPATCH->ProgramParameter4fNV(target, index + (GLuint)i, (GLfloat)v[i * 4], (GLfloat)v[i * 4 + 1],
                                       (GLfloat)v[i * 4 + 2], (GLfloat)v[i * 4 + 3]);
}

/* Gives program parameter index in v, for the get functions. Gives 0
 * after an error. */
static int get_param(GLenum target, GLuint index, GLenum pname, GLfloat v[4]) {
  sgl_context *c = outside();
  GLfloat *p;
  if (!c) return 0;
  if (target != GL_VERTEX_PROGRAM_NV || pname != GL_PROGRAM_PARAMETER_NV) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  if (index >= NPARAMS) {
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if (c->nv_tracks) sgl_nv_track(c);
  p = sgl_program_env(c, 0, (int)index);
  if (!p) return 0;
  memcpy(v, p, 16);
  return 1;
}

/* glGetProgramParameterfvNV: gives a program parameter. */
void APIENTRY sgl_GetProgramParameterfvNV(GLenum target, GLuint index, GLenum pname, GLfloat *params) {
  get_param(target, index, pname, params);
}

/* glGetProgramParameterdvNV: the double form of
 * glGetProgramParameterfvNV. */
void APIENTRY sgl_GetProgramParameterdvNV(GLenum target, GLuint index, GLenum pname, GLdouble *params) {
  GLfloat f[4];
  int i;
  if (get_param(target, index, pname, f))
    for (i = 0; i < 4; i++) params[i] = f[i];
}

/* Gives program id for the get functions, or NULL with
 * GL_INVALID_OPERATION. */
static sgl_program *program_of(sgl_context *c, GLuint id) {
  sgl_program *p = sgl_program_find(c, id);
  if (!p) sgl_error(GL_INVALID_OPERATION);
  return p;
}

/* glGetProgramivNV: gives the target, the length or the residence of a
 * program. */
void APIENTRY sgl_GetProgramivNV(GLuint id, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  sgl_program *p;
  GLsizei len;
  if (!c) return;
  if (pname != GL_PROGRAM_TARGET_NV && pname != GL_PROGRAM_LENGTH_NV && pname != GL_PROGRAM_RESIDENT_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  p = program_of(c, id);
  if (!p) return;
  sgl_program_string(p, &len);
  if (pname == GL_PROGRAM_TARGET_NV)
    params[0] = (GLint)sgl_program_target(p);
  else if (pname == GL_PROGRAM_LENGTH_NV)
    params[0] = len;
  else
    params[0] = GL_TRUE;
}

/* glGetProgramStringNV: gives the text of a program. */
void APIENTRY sgl_GetProgramStringNV(GLuint id, GLenum pname, GLubyte *program) {
  sgl_context *c = outside();
  sgl_program *p;
  const char *s;
  GLsizei len;
  if (!c) return;
  if (pname != GL_PROGRAM_STRING_NV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  p = program_of(c, id);
  if (!p) return;
  s = sgl_program_string(p, &len);
  if (len > 0 && s) memcpy(program, s, (size_t)len);
}

/* glAreProgramsResidentNV: all the programs are resident. */
GLboolean APIENTRY sgl_AreProgramsResidentNV(GLsizei n, const GLuint *programs, GLboolean *residences) {
  sgl_context *c = outside();
  GLsizei i;
  (void)residences;
  if (!c) return GL_FALSE;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return GL_FALSE;
  }
  for (i = 0; i < n; i++)
    if (programs[i] == 0 || !sgl_program_find(c, programs[i])) {
      sgl_error(GL_INVALID_VALUE);
      return GL_FALSE;
    }
  return GL_TRUE;
}

/* glRequestResidentProgramsNV: does nothing, because all the programs
 * are resident. */
void APIENTRY sgl_RequestResidentProgramsNV(GLsizei n, const GLuint *programs) {
  sgl_context *c = outside();
  (void)programs;
  if (c && n < 0) sgl_error(GL_INVALID_VALUE);
}

/* glVertexAttribPointerNV: sets the array of a vertex attribute. An
 * unsigned byte array is normalized. */
void APIENTRY sgl_VertexAttribPointerNV(GLuint index, GLint size, GLenum type, GLsizei stride,
                                        const void *pointer) {
  if (index >= SGL_MAX_VERTEX_ATTRIBS || size < 1 || size > 4 || stride < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (type != GL_SHORT && type != GL_FLOAT && type != GL_DOUBLE && type != GL_UNSIGNED_BYTE) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (type == GL_UNSIGNED_BYTE && size != 4) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  sgl_VertexAttribPointerARB(index, size, type, type == GL_UNSIGNED_BYTE, stride, pointer);
}

/* Defines glVertexAttribs<n><t>vNV: sets count attributes from index
 * with glVertexAttrib<n><t>vARB. */
#define ATTRIBS(name, arb, type, n)                                              \
  void APIENTRY sgl_##name(GLuint index, GLsizei count, const type *v) {         \
    GLsizei i;                                                                   \
    if (count < 0) {                                                             \
      sgl_error(GL_INVALID_VALUE);                                               \
      return;                                                                    \
    }                                                                            \
    for (i = count - 1; i >= 0; i--) SGL_DISPATCH->arb(index + (GLuint)i, v + i * (n)); \
  }

/* glVertexAttribs1svNV to glVertexAttribs4ubvNV. The attributes are set
 * from the last to the first, so that attribute 0 (the position) comes
 * last. */
ATTRIBS(VertexAttribs1svNV, VertexAttrib1svARB, GLshort, 1)
ATTRIBS(VertexAttribs1fvNV, VertexAttrib1fvARB, GLfloat, 1)
ATTRIBS(VertexAttribs1dvNV, VertexAttrib1dvARB, GLdouble, 1)
ATTRIBS(VertexAttribs2svNV, VertexAttrib2svARB, GLshort, 2)
ATTRIBS(VertexAttribs2fvNV, VertexAttrib2fvARB, GLfloat, 2)
ATTRIBS(VertexAttribs2dvNV, VertexAttrib2dvARB, GLdouble, 2)
ATTRIBS(VertexAttribs3svNV, VertexAttrib3svARB, GLshort, 3)
ATTRIBS(VertexAttribs3fvNV, VertexAttrib3fvARB, GLfloat, 3)
ATTRIBS(VertexAttribs3dvNV, VertexAttrib3dvARB, GLdouble, 3)
ATTRIBS(VertexAttribs4svNV, VertexAttrib4svARB, GLshort, 4)
ATTRIBS(VertexAttribs4fvNV, VertexAttrib4fvARB, GLfloat, 4)
ATTRIBS(VertexAttribs4dvNV, VertexAttrib4dvARB, GLdouble, 4)
ATTRIBS(VertexAttribs4ubvNV, VertexAttrib4NubvARB, GLubyte, 4)
