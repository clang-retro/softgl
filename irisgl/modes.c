/* modes.c - the IRIS GL fog, depthcue, stencil, accumulation and clip
 * plane calls, and the calls of the hardware that softgl does not have.
 *
 * Depthcue gives each vertex a fog coordinate from its depth in the
 * window, so that the color goes from the near color to the far color
 * over the depth range of lRGBrange or lshaderange, as on IRIS
 * hardware.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <string.h>

#include "irisgl_int.h"

/* The depthcue range: the colors (0 to 1) and the depth values. */
static float cue_near[4] = {1, 1, 1, 1}, cue_far[4] = {0, 0, 0, 1};
static long cue_znear, cue_zfar = 0x7FFFFF;
static Colorindex cue_lowindex, cue_highindex = 7; /* the depthcue indices in color map mode */

/* Fog. */

/* The fog definition of fogvertex: the mode and the values. */
static long fog_mode = FG_VTX_EXP;
static float fog_params[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

/* Gives the fog definition to OpenGL. The exponential modes have the
 * density, then r, g and b. The linear modes have the start, the end,
 * then r, g and b. */
static void apply_fog(void) {
  int lin = fog_mode == FG_VTX_LIN || fog_mode == FG_PIX_LIN;
  float color[4] = {0, 0, 0, 1};
  memcpy(color, fog_params + (lin ? 2 : 1), 3 * sizeof(float));
  glFogi(GL_FOG_COORDINATE_SOURCE, GL_FRAGMENT_DEPTH);
  if (lin) {
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, fog_params[0]);
    glFogf(GL_FOG_END, fog_params[1]);
  } else {
    glFogi(GL_FOG_MODE, fog_mode == FG_VTX_EXP2 || fog_mode == FG_PIX_EXP2 ? GL_EXP2 : GL_EXP);
    glFogf(GL_FOG_DENSITY, fog_params[0]);
  }
  glFogfv(GL_FOG_COLOR, color);
  /* The vertex modes are the per-vertex fog of OpenGL. */
  glHint(GL_FOG_HINT, fog_mode == FG_PIX_EXP || fog_mode == FG_PIX_LIN || fog_mode == FG_PIX_EXP2 ? GL_NICEST
                                                                                                    : GL_FASTEST);
}

void fogvertex(long mode, const float *params) {
  IRIS_ITEM();
  switch (mode) {
  case FG_ON:
    if (iris_cur) iris_cur->depthcue = 0;
    apply_fog();
    glEnable(GL_FOG);
    break;
  case FG_OFF: glDisable(GL_FOG); break;
  default:
    fog_mode = mode;
    memcpy(fog_params, params, (mode == FG_VTX_LIN || mode == FG_PIX_LIN ? 5 : 4) * sizeof(float));
    break;
  }
}

/* Depthcue. */

void iris_depthcue_matrix(iris_window *w) {
  GLfloat p[16], m[16];
  int r, c, k;
  glGetFloatv(GL_PROJECTION_MATRIX, p);
  glGetFloatv(GL_MODELVIEW_MATRIX, m);
  for (c = 0; c < 4; c++)
    for (r = 0; r < 4; r++) {
      float v = 0.0f;
      for (k = 0; k < 4; k++) v += p[k * 4 + r] * m[c * 4 + k];
      w->mvp[c * 4 + r] = v;
    }
}

float iris_depthcue_vertex(iris_window *w, float x, float y, float z, float vw) {
  const GLfloat *m = w->mvp;
  float cz = m[2] * x + m[6] * y + m[10] * z + m[14] * vw;
  float cw = m[3] * x + m[7] * y + m[11] * z + m[15] * vw;
  double ndc = cw != 0.0f ? cz / cw : 0.0, d, zi, f;
  /* The window depth of the vertex in the values of lsetdepth. */
  double n01 = iris_depth01(w->znear), f01 = iris_depth01(w->zfar);
  d = n01 + (f01 - n01) * (ndc * 0.5 + 0.5);
  zi = getgdesc(GD_ZMIN) + d * (double)(getgdesc(GD_ZMAX) - getgdesc(GD_ZMIN));
  f = cue_zfar != cue_znear ? (zi - (double)cue_znear) / (double)(cue_zfar - cue_znear) : 0.0;
  f = f < 0.0 ? 0.0 : f > 1.0 ? 1.0 : f;
  glFogCoordf((float)f);
  return (float)f;
}

/* Gives the depthcue state to OpenGL: linear fog over the fog
 * coordinates 0 (near) to 1 (far), with the far color as the fog color.
 * The color of each primitive is the near color. */
static void apply_depthcue(void) {
  glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
  glFogi(GL_FOG_MODE, GL_LINEAR);
  glFogf(GL_FOG_START, 0.0f);
  glFogf(GL_FOG_END, 1.0f);
  glFogfv(GL_FOG_COLOR, cue_far);
  glColor4fv(cue_near);
  /* In color map mode the fog adds (1 - f) x (low - high) to the high
   * index. */
  glFogf(GL_FOG_INDEX, (GLfloat)cue_lowindex - (GLfloat)cue_highindex);
  glIndexi(cue_highindex);
}

void depthcue(Boolean mode) {
  IRIS_ITEM();
  if (!iris_cur) return;
  iris_cur->depthcue = mode != 0;
  if (mode) {
    apply_depthcue();
    glEnable(GL_FOG);
  } else {
    glFogi(GL_FOG_COORDINATE_SOURCE, GL_FRAGMENT_DEPTH);
    glDisable(GL_FOG);
    iris_apply_color(iris_cur);
  }
}

long getdcm(void) { return iris_cur && iris_cur->depthcue; }

/* The color at znear is rmax, gmax, bmax, and the color at zfar is
 * rmin, gmin, bmin. */
void lRGBrange(short rmin, short gmin, short bmin, short rmax, short gmax, short bmax, long znear, long zfar) {
  IRIS_ITEM();
  cue_far[0] = rmin / 255.0f;
  cue_far[1] = gmin / 255.0f;
  cue_far[2] = bmin / 255.0f;
  cue_near[0] = rmax / 255.0f;
  cue_near[1] = gmax / 255.0f;
  cue_near[2] = bmax / 255.0f;
  cue_znear = znear;
  cue_zfar = zfar;
  if (iris_cur && iris_cur->depthcue) apply_depthcue();
}

/* In color map mode, the color at znear is entry highindex and the
 * color at zfar is entry lowindex. */
void lshaderange(Colorindex lowindex, Colorindex highindex, long znear, long zfar) {
  const unsigned char *lo = iris_colormap[lowindex % IRIS_COLORMAP_SIZE];
  const unsigned char *hi = iris_colormap[highindex % IRIS_COLORMAP_SIZE];
  cue_lowindex = lowindex;
  cue_highindex = highindex;
  lRGBrange(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], znear, zfar);
}

/* Stencil. */

/* The ST_ operations in OpenGL. */
static GLenum stencil_op(long op) {
  static const GLenum ops[6] = {GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT};
  return op >= 0 && op < 6 ? ops[op] : GL_KEEP;
}

void stencil(long enable, unsigned long ref, long func, unsigned long mask, long fail, long pass, long zpass) {
  IRIS_ITEM();
  if (!enable) {
    glDisable(GL_STENCIL_TEST);
    return;
  }
  glStencilFunc(GL_NEVER + (GLenum)(func & 7), (GLint)ref, (GLuint)mask);
  glStencilOp(stencil_op(fail), stencil_op(pass), stencil_op(zpass));
  glEnable(GL_STENCIL_TEST);
}

void sclear(unsigned long sval) {
  IRIS_ITEM();
  glClearStencil((GLint)sval);
  glClear(GL_STENCIL_BUFFER_BIT);
}

void swritemask(unsigned long mask) {
  IRIS_ITEM();
  glStencilMask((GLuint)mask);
}

/* Each softgl window has an 8-bit stencil buffer and a 16-bit
 * accumulation buffer: the sizes have no effect. */
void stensize(long planes) { (void)planes; }
void acsize(long planes) { (void)planes; }

/* Accumulation. */

void acbuf(long op, float value) {
  IRIS_ITEM();
  switch (op) {
  case AC_CLEAR:
    glClearAccum(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_ACCUM_BUFFER_BIT);
    break;
  case AC_ACCUMULATE: glAccum(GL_ACCUM, value); break;
  case AC_CLEAR_ACCUMULATE: glAccum(GL_LOAD, value); break;
  case AC_RETURN: glAccum(GL_RETURN, value); break;
  case AC_MULT: glAccum(GL_MULT, value); break;
  case AC_ADD: glAccum(GL_ADD, value); break;
  }
}

/* Clip planes. CP_DEFINE gives the plane in the current object
 * coordinates, as glClipPlane. */
void clipplane(long index, long mode, const float *params) {
  GLenum plane = GL_CLIP_PLANE0 + (GLenum)index;
  IRIS_ITEM();
  if (index < 0 || index > 5) return;
  switch (mode) {
  case CP_DEFINE: {
    GLdouble eq[4] = {params[0], params[1], params[2], params[3]};
    glClipPlane(plane, eq);
    break;
  }
  case CP_ON: glEnable(plane); break;
  case CP_OFF: glDisable(plane); break;
  }
}

void polysmooth(long mode) {
  IRIS_ITEM();
  if (mode == PYSM_OFF)
    glDisable(GL_POLYGON_SMOOTH);
  else
    glEnable(GL_POLYGON_SMOOTH);
}

/* The calls of hardware that softgl does not have, or that need no
 * work in softgl. */
void scrsubdivide(long mode, const float *params) { (void)mode, (void)params; }
void concave(Boolean b) { (void)b; }
void glcompat(long mode, long value) { (void)mode, (void)value; }
void stereobuffer(void) {}
void monobuffer(void) {}
void multisample(Boolean b) { (void)b; }
void blankscreen(Boolean b) { (void)b; }
void blanktime(long count) { (void)count; }
void setmonitor(short type) { (void)type; }
long getmonitor(void) { return 0; }
void ringbell(void) {}
void setbell(char mode) { (void)mode; }

/* The double-buffered frame buffers: one swap for all of them. */
void mswapbuffers(long fbuf) {
  (void)fbuf;
  swapbuffers();
}

void gversion(char v[12]) { strcpy(v, "GL4D-softgl"); }

long getplanes(void) {
  if (!iris_cur) return 0;
  return iris_cur->rgb ? 24 : getgdesc(GD_BITS_NORM_SNG_CMODE);
}
