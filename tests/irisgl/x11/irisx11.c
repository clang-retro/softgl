/* irisx11.c - the test of the X11 window system of the IRIS GL calls.
 * It needs an X server (DISPLAY), for example Xvfb.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <gl/gl.h>
#include <gl/device.h>
#include <stdio.h>

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

int main(void) {
  long gid, w, h, dev;
  unsigned long p = 0;
  short val;
  int redraw = 0, i;
  prefposition(100, 179, 100, 159);
  gid = winopen("irisx11");
  if (gid < 1) {
    printf("FAIL: no window (is DISPLAY set?)\n");
    return 1;
  }
  RGBmode();
  doublebuffer();
  gconfig();
  getsize(&w, &h);
  check("prefposition gives the size", w == 80 && h == 60);
  check("getgdesc gives the screen", getgdesc(GD_XPMAX) > 0 && getgdesc(GD_YPMAX) > 0);
  check("RGB double", getdisplaymode() == DMRGBDOUBLE);
  /* The queue has the REDRAW of winopen, and the X server can add more. */
  for (i = 0; i < 100 && qtest(); i++) {
    dev = qread(&val);
    if (dev == REDRAW && val == gid) redraw = 1;
  }
  check("REDRAW", redraw);
  cpack(0x00FF00UL);
  clear();
  cpack(0x0000FFUL);
  rectfi(10, 10, 20, 20);
  lrectread(15, 15, 15, 15, &p);
  check("rectfi in the window", (p & 0xFFFFFF) == 0x0000FF);
  lrectread(40, 40, 40, 40, &p);
  check("clear in the window", (p & 0xFFFFFF) == 0x00FF00);
  swapbuffers();
  wintitle("irisx11 done");
  winclose(gid);
  if (failures) {
    printf("irisx11: %d failures\n", failures);
    return 1;
  }
  printf("irisx11: all ok\n");
  return 0;
}
