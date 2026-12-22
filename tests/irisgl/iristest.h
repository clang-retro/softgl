/* iristest.h - the helpers of the IRIS GL tests: a window in memory, the
 * check of a pixel and the dump of a window as a PPM file.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_TEST_H
#define IRISGL_TEST_H

#include <gl/gl.h>
#include <gl/device.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "irisgl_winsys.h"

#define W 64
#define H 64

static int failures;
static const char *prefix;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

/* Opens a W x H window in RGB mode. dbl is 1 for double buffering. */
static long open_rgb(int dbl) {
  long gid;
  prefsize(W, H);
  gid = winopen("test");
  if (gid < 1) {
    printf("FAIL: no window\n");
    exit(1);
  }
  RGBmode();
  if (dbl)
    doublebuffer();
  else
    singlebuffer();
  gconfig();
  return gid;
}

/* Gives the pixel at x, y of the drawing buffer as 0xBBGGRR (cpack
 * order, without alpha). */
static unsigned long px(int x, int y) {
  unsigned long p = 0;
  lrectread((Screencoord)x, (Screencoord)y, (Screencoord)x, (Screencoord)y, &p);
  return p & 0xFFFFFF;
}

/* Records a failure when the pixel at x, y is not want (0xBBGGRR), within
 * tol for each component. */
static void expect(const char *what, int x, int y, unsigned long want, int tol) {
  unsigned long got = px(x, y);
  int i;
  for (i = 0; i < 24; i += 8) {
    int a = (int)((got >> i) & 0xFF), b = (int)((want >> i) & 0xFF);
    if (a - b > tol || b - a > tol) {
      printf("FAIL %s: pixel %d,%d is %06lx, not %06lx\n", what, x, y, got, want);
      failures++;
      return;
    }
  }
}

/* Writes the shown frame of window gid as prefix-name.ppm. */
static void dump(long gid, const char *name) {
  char path[256];
  const uint32_t *p;
  int w, h, i;
  FILE *f;
  if (!prefix || !(p = irisgl_mem_frame(gid, &w, &h))) return;
  snprintf(path, sizeof path, "%s-%s.ppm", prefix, name);
  if (!(f = fopen(path, "wb"))) return;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (i = 0; i < w * h; i++) {
    unsigned char rgb[3] = {(unsigned char)(p[i] >> 16), (unsigned char)(p[i] >> 8), (unsigned char)p[i]};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

/* Prints the result line and gives the exit status. */
static int finish_tests(const char *name) {
  if (failures) {
    printf("%s: %d failures\n", name, failures);
    return 1;
  }
  printf("%s: all ok\n", name);
  return 0;
}

#endif
