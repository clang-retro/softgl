/* spin.c - a lit cube that turns in an IRIS GL window. It uses only the
 * IRIS GL calls. Press Escape to stop.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <gl/gl.h>
#include <gl/device.h>

/* The material, the light and the lighting model. */
static float mat[] = {DIFFUSE, 0.8f, 0.3f, 0.2f, SPECULAR, 0.6f, 0.6f, 0.6f, SHININESS, 30.0f, LMNULL};
static float light[] = {LCOLOR, 1.0f, 1.0f, 1.0f, POSITION, 1.0f, 1.0f, 2.0f, 0.0f, LMNULL};
static float lmodel[] = {AMBIENT, 0.2f, 0.2f, 0.2f, LMNULL};

/* Makes the cube as an object: six faces, each with its normal. */
static Object make_cube(void) {
  static float v[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                          {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
  static int f[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
  static float n[6][3] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
  Object obj = genobj();
  int i, k;
  makeobj(obj);
  for (i = 0; i < 6; i++) {
    n3f(n[i]);
    bgnpolygon();
    for (k = 0; k < 4; k++) v3f(v[f[i][k]]);
    endpolygon();
  }
  closeobj();
  return obj;
}

/* Sets the projection for the size of the window. */
static void reshape(void) {
  long w, h;
  reshapeviewport();
  getsize(&w, &h);
  perspective(450, h ? (float)w / (float)h : 1.0f, 1.0f, 20.0f);
}

int main(void) {
  Object cube;
  Angle a = 0;
  short val;
  prefsize(320, 240);
  winopen("spin");
  RGBmode();
  doublebuffer();
  gconfig();
  zbuffer(TRUE);
  mmode(MVIEWING);
  reshape();
  lmdef(DEFMATERIAL, 1, 0, mat);
  lmdef(DEFLIGHT, 1, 0, light);
  lmdef(DEFLMODEL, 1, 0, lmodel);
  lmbind(MATERIAL, 1);
  lmbind(LMODEL, 1);
  cube = make_cube();
  qdevice(ESCKEY);
  qdevice(WINQUIT);
  for (;;) {
    /* Take the events without waiting. */
    while (qtest()) {
      long dev = qread(&val);
      if (dev == ESCKEY || dev == WINQUIT) {
        gexit();
        return 0;
      }
      if (dev == REDRAW) reshape();
    }
    czclear(0x00402010UL, getgdesc(GD_ZMAX));
    pushmatrix();
    translate(0.0f, 0.0f, -6.0f);
    lmbind(LIGHT0, 1);
    rotate(a, 'x');
    rotate((Angle)(a * 2 / 3), 'y');
    callobj(cube);
    popmatrix();
    swapbuffers();
    a = (Angle)((a + 20) % 3600);
  }
}
