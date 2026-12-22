/* color.c - the IRIS GL colors, clears, depth buffer and rendering
 * modes, and the default state of a window.
 *
 * Color map mode operates in an RGBA context: color(i) gives OpenGL the
 * color of entry i of the global color map. mapcolor changes the color
 * of the next primitives, not of pixels that are already drawn.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <string.h>

#include "irisgl_int.h"

/* The line styles (deflinestyle) and the patterns (defpattern). Index 0
 * is the solid style and the solid pattern. */
#define MAX_STYLES 256
static unsigned short linestyles[MAX_STYLES];
static unsigned char patterns[MAX_STYLES][32 * 4]; /* 32 x 32 bits for glPolygonStipple */
static unsigned char pattern_defined[MAX_STYLES];

void iris_reset_state(iris_window *w) {
  int i;
  w->color[0] = w->color[1] = w->color[2] = 0.0f;
  w->color[3] = 1.0f;
  w->normal[0] = w->normal[1] = 0.0f;
  w->normal[2] = 1.0f;
  memset(w->tex, 0, sizeof w->tex);
  w->tex[3] = 1.0f;
  w->index = 0;
  w->shade = GOURAUD;
  w->zfunc = ZF_LEQUAL;
  w->znear = getgdesc(GD_ZMIN);
  w->zfar = getgdesc(GD_ZMAX);
  w->mmode = MSINGLE;
  w->vpdepth = 0;
  w->lmc = LMC_COLOR;
  w->lsrepeat = 1;
  w->linestyle = 0;
  w->pattern = 0;
  w->texture = w->tev = 0;
  for (i = 0; i < MAXLIGHTS; i++) w->light[i] = 0;
  w->material = w->backmaterial = w->lmodel = 0;

  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glEnable(GL_SCISSOR_TEST);
  glDisable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glShadeModel(GL_SMOOTH);
  glDisable(GL_DITHER);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  iris_apply_color(w);

  /* The viewport covers the window, and a unit is one pixel, with the
   * centers of the pixels on whole numbers. */
  reshapeviewport();
  {
    long width, height;
    getsize(&width, &height);
    ortho2(-0.5f, (Coord)width - 0.5f, -0.5f, (Coord)height - 0.5f);
  }
}

/* In color map mode and in the other planes, the color is an index.
 * While depthcue is on, the color of each primitive is the near color
 * of the depthcue range, and the color calls have no effect. */
void iris_apply_color(iris_window *w) {
  if (w->depthcue) return;
  if (iris_index_target(w))
    glIndexi(w->index);
  else
    glColor4fv(w->color);
}

/* Sets the current color from r, g, b and a (0 to 1). */
static void set_color(float r, float g, float b, float a) {
  IRIS_ITEM();
  if (!iris_cur) return;
  iris_cur->color[0] = r;
  iris_cur->color[1] = g;
  iris_cur->color[2] = b;
  iris_cur->color[3] = a;
  iris_apply_color(iris_cur);
}

/* Sets the current color from components of 0 to 255. */
static void set_color255(long r, long g, long b, long a) {
  set_color((float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f, (float)a / 255.0f);
}

double iris_depth01(long z) {
  double zmin = (double)getgdesc(GD_ZMIN), zmax = (double)getgdesc(GD_ZMAX);
  double v = ((double)z - zmin) / (zmax - zmin);
  return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v;
}

/* Colors. */

/* In RGB mode, color gives the RGB color of the color map entry. */
void color(Colorindex c) {
  IRIS_ITEM();
  if (!iris_cur) return;
  iris_cur->index = c;
  if (iris_index_target(iris_cur)) {
    iris_apply_color(iris_cur);
    return;
  }
  c %= IRIS_COLORMAP_SIZE;
  set_color255(iris_colormap[c][0], iris_colormap[c][1], iris_colormap[c][2], 255);
}

void colorf(float c) { color((Colorindex)(c + 0.5f)); }

long getcolor(void) { return iris_cur ? iris_cur->index : 0; }

/* Gives the color map entry i of the current drawmode. */
static unsigned char *map_entry(Colorindex i) {
  switch (iris_cur ? iris_cur->drawmode : NORMALDRAW) {
  case OVERDRAW:
  case PUPDRAW: return iris_overmap[i & 255];
  case UNDERDRAW: return iris_undermap[i & 255];
  case CURSORDRAW: return iris_cursormap[i & 3];
  default: return iris_colormap[i % IRIS_COLORMAP_SIZE];
  }
}

void mapcolor(Colorindex i, short r, short g, short b) {
  unsigned char *m = map_entry(i);
  m[0] = (unsigned char)r;
  m[1] = (unsigned char)g;
  m[2] = (unsigned char)b;
}

void getmcolor(Colorindex i, short *r, short *g, short *b) {
  const unsigned char *m = map_entry(i);
  *r = m[0];
  *g = m[1];
  *b = m[2];
}

void getmcolors(Colorindex first, Colorindex last, short *r, short *g, short *b) {
  Colorindex i;
  for (i = first; i <= last; i++) getmcolor(i, r + (i - first), g + (i - first), b + (i - first));
}

void mapcolors(Colorindex first, Colorindex last, const short *r, const short *g, const short *b) {
  Colorindex i;
  for (i = first; i <= last; i++) mapcolor(i, r[i - first], g[i - first], b[i - first]);
}

void RGBcolor(short r, short g, short b) { set_color255(r, g, b, 255); }

void gRGBcolor(short *r, short *g, short *b) {
  float c[4] = {0, 0, 0, 0};
  if (iris_cur) memcpy(c, iris_cur->color, sizeof c);
  *r = (short)(c[0] * 255.0f + 0.5f);
  *g = (short)(c[1] * 255.0f + 0.5f);
  *b = (short)(c[2] * 255.0f + 0.5f);
}

void cpack(unsigned long abgr) {
  set_color255((long)(abgr & 0xFF), (long)((abgr >> 8) & 0xFF), (long)((abgr >> 16) & 0xFF),
               (long)((abgr >> 24) & 0xFF));
}

void c3s(const short c[3]) { set_color255(c[0], c[1], c[2], 255); }
void c3i(const long c[3]) { set_color255(c[0], c[1], c[2], 255); }
void c3f(const float c[3]) { set_color(c[0], c[1], c[2], 1.0f); }
void c4s(const short c[4]) { set_color255(c[0], c[1], c[2], c[3]); }
void c4i(const long c[4]) { set_color255(c[0], c[1], c[2], c[3]); }
void c4f(const float c[4]) { set_color(c[0], c[1], c[2], c[3]); }

void writemask(Colorindex mask) {
  IRIS_ITEM();
  glIndexMask(mask);
}

void RGBwritemask(short r, short g, short b) {
  IRIS_ITEM();
  glColorMask(r != 0, g != 0, b != 0, GL_TRUE);
}

void wmpack(unsigned long abgr) {
  IRIS_ITEM();
  glColorMask((abgr & 0xFF) != 0, (abgr & 0xFF00) != 0, (abgr & 0xFF0000) != 0, (abgr & 0xFF000000) != 0);
}

/* Clears and the depth buffer. */

void clear(void) {
  IRIS_ITEM();
  if (!iris_cur) return;
  if (iris_index_target(iris_cur))
    glClearIndex((GLfloat)iris_cur->index);
  else
    glClearColor(iris_cur->color[0], iris_cur->color[1], iris_cur->color[2], iris_cur->color[3]);
  glClear(GL_COLOR_BUFFER_BIT);
}

/* zclear sets each depth value to the largest value (GD_ZMAX). */
void zclear(void) {
  IRIS_ITEM();
  if (!iris_cur) return;
  glClearDepth(1.0);
  glClear(GL_DEPTH_BUFFER_BIT);
}

void czclear(unsigned long cval, long zval) {
  IRIS_ITEM();
  if (!iris_cur) return;
  if (iris_index_target(iris_cur)) {
    glClearIndex((GLfloat)cval);
  } else if (iris_cur->rgb) {
    glClearColor((float)(cval & 0xFF) / 255.0f, (float)((cval >> 8) & 0xFF) / 255.0f,
                 (float)((cval >> 16) & 0xFF) / 255.0f, (float)((cval >> 24) & 0xFF) / 255.0f);
  } else {
    const unsigned char *m = iris_colormap[cval % IRIS_COLORMAP_SIZE];
    glClearColor(m[0] / 255.0f, m[1] / 255.0f, m[2] / 255.0f, 1.0f);
  }
  glClearDepth(iris_depth01(zval));
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void zbuffer(Boolean b) {
  IRIS_ITEM();
  if (b)
    glEnable(GL_DEPTH_TEST);
  else
    glDisable(GL_DEPTH_TEST);
}

Boolean getzbuffer(void) { return glIsEnabled(GL_DEPTH_TEST) != GL_FALSE; }

void lsetdepth(long near_, long far_) {
  IRIS_ITEM();
  if (!iris_cur) return;
  iris_cur->znear = near_;
  iris_cur->zfar = far_;
  glDepthRange(iris_depth01(near_), iris_depth01(far_));
}

/* The ZF_, AF_ and SF_ values are in the order of GL_NEVER to GL_ALWAYS. */
void zfunction(long func) {
  IRIS_ITEM();
  if (iris_cur) iris_cur->zfunc = func;
  glDepthFunc(GL_NEVER + (GLenum)(func & 7));
}

void zwritemask(unsigned long mask) {
  IRIS_ITEM();
  glDepthMask(mask ? GL_TRUE : GL_FALSE);
}

/* Rendering modes. */

void shademodel(long model) {
  IRIS_ITEM();
  if (iris_cur) iris_cur->shade = model;
  glShadeModel(model == FLAT ? GL_FLAT : GL_SMOOTH);
}

long getsm(void) { return iris_cur ? iris_cur->shade : GOURAUD; }

void backface(Boolean b) {
  IRIS_ITEM();
  if (b) {
    glCullFace(GL_BACK);
    glEnable(GL_CULL_FACE);
  } else {
    glDisable(GL_CULL_FACE);
  }
}

void frontface(Boolean b) {
  IRIS_ITEM();
  if (b) {
    glCullFace(GL_FRONT);
    glEnable(GL_CULL_FACE);
  } else {
    glDisable(GL_CULL_FACE);
  }
}

/* Gives the OpenGL blend factor of a BF_ value. src is 1 for the source
 * factor: BF_SC and BF_DC have the same value and mean the other color. */
static GLenum blend_factor(long f, int src) {
  switch (f) {
  case BF_ZERO: return GL_ZERO;
  case BF_ONE: return GL_ONE;
  case BF_DC: return src ? GL_DST_COLOR : GL_SRC_COLOR;
  case BF_MDC: return src ? GL_ONE_MINUS_DST_COLOR : GL_ONE_MINUS_SRC_COLOR;
  case BF_SA: return GL_SRC_ALPHA;
  case BF_MSA: return GL_ONE_MINUS_SRC_ALPHA;
  case BF_DA: return GL_DST_ALPHA;
  case BF_MDA: return GL_ONE_MINUS_DST_ALPHA;
  case BF_MIN_SA_MDA: return GL_SRC_ALPHA_SATURATE;
  default: return src ? GL_ONE : GL_ZERO;
  }
}

void blendfunction(long sfactor, long dfactor) {
  IRIS_ITEM();
  glBlendFunc(blend_factor(sfactor, 1), blend_factor(dfactor, 0));
  if (sfactor == BF_ONE && dfactor == BF_ZERO)
    glDisable(GL_BLEND);
  else
    glEnable(GL_BLEND);
}

void afunction(long ref, long func) {
  IRIS_ITEM();
  glAlphaFunc(GL_NEVER + (GLenum)(func & 7), (float)ref / 255.0f);
  if (func == AF_ALWAYS)
    glDisable(GL_ALPHA_TEST);
  else
    glEnable(GL_ALPHA_TEST);
}

/* The LO_ values are in the order of GL_CLEAR to GL_SET. */
void logicop(long op) {
  IRIS_ITEM();
  glLogicOp(GL_CLEAR + (GLenum)(op & 15));
  if (op == LO_SRC)
    glDisable(GL_COLOR_LOGIC_OP);
  else
    glEnable(GL_COLOR_LOGIC_OP);
}

void linewidth(short w) {
  IRIS_ITEM();
  glLineWidth((float)w);
}
void linewidthf(float w) {
  IRIS_ITEM();
  glLineWidth(w);
}

long getlwidth(void) {
  GLfloat w = 1.0f;
  glGetFloatv(GL_LINE_WIDTH, &w);
  return (long)(w + 0.5f);
}

void pntsize(short n) {
  IRIS_ITEM();
  glPointSize((float)n);
}
void pntsizef(float n) {
  IRIS_ITEM();
  glPointSize(n);
}

void deflinestyle(short n, unsigned short ls) {
  if (n > 0 && n < MAX_STYLES) linestyles[n] = ls;
}

/* Gives the bound line style and its repeat factor to OpenGL. Style 0
 * and the style 0xFFFF are solid. */
static void apply_linestyle(void) {
  unsigned short ls;
  if (!iris_cur) return;
  ls = linestyles[iris_cur->linestyle];
  if (iris_cur->linestyle == 0 || ls == 0xFFFF) {
    glDisable(GL_LINE_STIPPLE);
    return;
  }
  glLineStipple((GLint)iris_cur->lsrepeat, ls);
  glEnable(GL_LINE_STIPPLE);
}

void setlinestyle(short n) {
  IRIS_ITEM();
  if (!iris_cur || n < 0 || n >= MAX_STYLES) return;
  iris_cur->linestyle = (unsigned short)n;
  apply_linestyle();
}

void lsrepeat(long factor) {
  IRIS_ITEM();
  if (!iris_cur) return;
  iris_cur->lsrepeat = factor < 1 ? 1 : factor > 255 ? 255 : factor;
  apply_linestyle();
}

/* Keeps a 16 x 16 or 32 x 32 pattern as the 32 x 32 bits of
 * glPolygonStipple. The rows of mask are bottom first. Each row of a
 * 16 x 16 pattern is one short, and each row of a 32 x 32 pattern is
 * two shorts, left half first. A 16 x 16 pattern repeats 2 x 2 times. */
void defpattern(short n, short size, const unsigned short *mask) {
  unsigned char *p;
  int y;
  if (n <= 0 || n >= MAX_STYLES || (size != PATTERN_16 && size != PATTERN_32)) return;
  p = patterns[n];
  for (y = 0; y < 32; y++) {
    unsigned short left, right;
    if (size == PATTERN_16) {
      left = right = mask[y & 15];
    } else {
      left = mask[y * 2];
      right = mask[y * 2 + 1];
    }
    p[y * 4 + 0] = (unsigned char)(left >> 8);
    p[y * 4 + 1] = (unsigned char)left;
    p[y * 4 + 2] = (unsigned char)(right >> 8);
    p[y * 4 + 3] = (unsigned char)right;
  }
  pattern_defined[n] = 1;
}

void setpattern(short n) {
  IRIS_ITEM();
  if (!iris_cur || n < 0 || n >= MAX_STYLES) return;
  iris_cur->pattern = n;
  if (n == 0 || !pattern_defined[n]) {
    glDisable(GL_POLYGON_STIPPLE);
    return;
  }
  glPolygonStipple(patterns[n]);
  glEnable(GL_POLYGON_STIPPLE);
}

void pntsmooth(unsigned long mode) {
  IRIS_ITEM();
  if (mode & SMP_ON)
    glEnable(GL_POINT_SMOOTH);
  else
    glDisable(GL_POINT_SMOOTH);
}

void linesmooth(unsigned long mode) {
  IRIS_ITEM();
  if (mode & SML_ON)
    glEnable(GL_LINE_SMOOTH);
  else
    glDisable(GL_LINE_SMOOTH);
}

void polymode(long mode) {
  IRIS_ITEM();
  GLenum m = mode == PYM_POINT ? GL_POINT : (mode == PYM_LINE || mode == PYM_HOLLOW || mode == PYM_LINE_FAST) ? GL_LINE : GL_FILL;
  glPolygonMode(GL_FRONT_AND_BACK, m);
}

void nmode(long mode) {
  IRIS_ITEM();
  if (mode == NNORMALIZE)
    glEnable(GL_NORMALIZE);
  else
    glDisable(GL_NORMALIZE);
}

void subpixel(Boolean b) { (void)b; }

void dither(long mode) {
  IRIS_ITEM();
  if (mode)
    glEnable(GL_DITHER);
  else
    glDisable(GL_DITHER);
}
