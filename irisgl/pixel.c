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
  unsigned char *rgba = (unsigned char *)malloc((size_t)n * 4);
  if (!rgba) return 0;
  glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  for (i = 0; i < n; i++)
    parray[i] = IRIS_PACK(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2], rgba[i * 4 + 3]);
  free(rgba);
  return n;
}

void lrectwrite(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, const unsigned long *parray) {
  int x, y, w, h;
  long n = rect_size(x1, y1, x2, y2, &x, &y, &w, &h), i;
  unsigned char *rgba = (unsigned char *)malloc((size_t)n * 4);
  if (!rgba) return;
  for (i = 0; i < n; i++) {
    rgba[i * 4 + 0] = (unsigned char)(parray[i] & 0xFF);
    rgba[i * 4 + 1] = (unsigned char)((parray[i] >> 8) & 0xFF);
    rgba[i * 4 + 2] = (unsigned char)((parray[i] >> 16) & 0xFF);
    rgba[i * 4 + 3] = (unsigned char)((parray[i] >> 24) & 0xFF);
  }
  glWindowPos2i(x, y);
  glDrawPixels(w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  free(rgba);
}

void rectcopy(Screencoord x1, Screencoord y1, Screencoord x2, Screencoord y2, Screencoord newx, Screencoord newy) {
  int x, y, w, h;
  rect_size(x1, y1, x2, y2, &x, &y, &w, &h);
  glWindowPos2i(newx, newy);
  glCopyPixels(x, y, w, h, GL_COLOR);
}

/* softgl draws each window in one color buffer: the reads use it for
 * SRC_AUTO, SRC_FRONT and SRC_BACK. The other sources are not
 * available. */
void readsource(long src) { (void)src; }

void rectzoom(float xfactor, float yfactor) { glPixelZoom(xfactor, yfactor); }
