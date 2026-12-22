/* pixel.c - the IRIS GL pixel calls: lrectread, lrectwrite, rectcopy,
 * readsource and rectzoom.
 *
 * Each pixel of lrectread and lrectwrite is an unsigned long
 * 0xAABBGGRR, as for cpack. The coordinates are window coordinates,
 * with 0, 0 at the bottom-left pixel.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include "irisgl_int.h"

/* Gives the width and the height of the rectangle x1, y1 to x2, y2 and
 * puts its bottom-left corner in x and y. Gives 0 for an empty one. */
static long rect_size(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, int *x, int *y, int *w,
                      int *h) {
  *x = x1 < x2 ? x1 : x2;
  *y = y1 < y2 ? y1 : y2;
  *w = abs(x2 - x1) + 1;
  *h = abs(y2 - y1) + 1;
  return (long)*w * *h;
}

long lrectread(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, unsigned long *parray) {
  int x, y, w, h;
  long n = rect_size(x1, y1, x2, y2, &x, &y, &w, &h), i;
  unsigned char *rgba;
  if (iris_cur && iris_index_target(iris_cur)) {
    /* Color map mode and the other planes: one index in each long. */
    GLuint *idx = (GLuint *)malloc((size_t)n * sizeof *idx);
    if (!idx) return 0;
    glReadPixels(x, y, w, h, GL_COLOR_INDEX, GL_UNSIGNED_INT, idx);
    for (i = 0; i < n; i++) parray[i] = idx[i];
    free(idx);
    return n;
  }
  rgba = (unsigned char *)malloc((size_t)n * 4);
  if (!rgba) return 0;
  glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  for (i = 0; i < n; i++)
    parray[i] = IRIS_PACK(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2], rgba[i * 4 + 3]);
  free(rgba);
  return n;
}

void lrectwrite(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, const unsigned long *parray) {
  int x, y, w, h;
  long n, i;
  unsigned char *rgba;
  IRIS_ITEM();
  n = rect_size(x1, y1, x2, y2, &x, &y, &w, &h);
  glWindowPos2i(x, y);
  if (iris_cur && iris_index_target(iris_cur)) {
    GLuint *idx = (GLuint *)malloc((size_t)n * sizeof *idx);
    if (!idx) return;
    for (i = 0; i < n; i++) idx[i] = (GLuint)parray[i];
    glDrawPixels(w, h, GL_COLOR_INDEX, GL_UNSIGNED_INT, idx);
    free(idx);
    return;
  }
  rgba = (unsigned char *)malloc((size_t)n * 4);
  if (!rgba) return;
  for (i = 0; i < n; i++) {
    rgba[i * 4 + 0] = (unsigned char)(parray[i] & 0xFF);
    rgba[i * 4 + 1] = (unsigned char)((parray[i] >> 8) & 0xFF);
    rgba[i * 4 + 2] = (unsigned char)((parray[i] >> 16) & 0xFF);
    rgba[i * 4 + 3] = (unsigned char)((parray[i] >> 24) & 0xFF);
  }
  glDrawPixels(w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  free(rgba);
}

/* rectread and rectwrite take one Colorindex for each pixel: the index
 * in color map mode, else the red component. */
long rectread(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, Colorindex *parray) {
  int x, y, w, h;
  long n = rect_size(x1, y1, x2, y2, &x, &y, &w, &h);
  int index = iris_cur && iris_index_target(iris_cur);
  glReadPixels(x, y, w, h, index ? GL_COLOR_INDEX : GL_RED, GL_UNSIGNED_SHORT, parray);
  if (!index) {
    long i;
    for (i = 0; i < n; i++) parray[i] = (Colorindex)(parray[i] >> 8);
  }
  return n;
}

void rectwrite(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, const Colorindex *parray) {
  int x, y, w, h;
  IRIS_ITEM();
  rect_size(x1, y1, x2, y2, &x, &y, &w, &h);
  glWindowPos2i(x, y);
  glDrawPixels(w, h, iris_cur && iris_index_target(iris_cur) ? GL_COLOR_INDEX : GL_LUMINANCE, GL_UNSIGNED_SHORT,
               parray);
}

void rectcopy(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, Screencoord newx, Screencoord newy) {
  IRIS_ITEM();
  int x, y, w, h;
  rect_size(x1, y1, x2, y2, &x, &y, &w, &h);
  glWindowPos2i(newx, newy);
  glCopyPixels(x, y, w, h, GL_COLOR);
}

/* softgl draws each window in one color buffer: the reads use it for
 * SRC_AUTO, SRC_FRONT and SRC_BACK. The other sources are not
 * available. */
void readsource(long src) { (void)src; }

void rectzoom(float xfactor, float yfactor) {
  IRIS_ITEM();
  glPixelZoom(xfactor, yfactor);
}
