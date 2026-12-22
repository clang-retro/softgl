/* irisgl.c - the tests of the IRIS GL calls of softgl, in windows in
 * memory.
 *
 *     irisgl [prefix]
 *
 * With a prefix, some scenes are also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "iristest.h"

/* Colors in the cpack order 0xBBGGRR. */
#define C_BLACK 0x000000UL
#define C_RED 0x0000FFUL
#define C_GREEN 0x00FF00UL
#define C_BLUE 0xFF0000UL
#define C_WHITE 0xFFFFFFUL

/* Draws a filled square from x0, y0 to x1, y1 with v2i. */
static void square(long x0, long y0, long x1, long y1) {
  long v[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
  int i;
  bgnpolygon();
  for (i = 0; i < 4; i++) v2i(v[i]);
  endpolygon();
}

/* Tests the state of a new window: color map mode, single buffered, a
 * unit of one pixel, and the default color map. */
static void test_defaults(void) {
  long gid, x, y;
  prefsize(W, H);
  gid = winopen("defaults");
  check("winopen gives window 1", gid == 1);
  check("winget", winget() == gid);
  check("color map mode", getdisplaymode() == DMSINGLE);
  getsize(&x, &y);
  check("getsize", x == W && y == H);
  color(RED);
  clear();
  check("clear in color map mode gives the index", px(32, 32) == RED);
  mapcolor(100, 0, 0, 255);
  color(100);
  check("getcolor", getcolor() == 100);
  rectfi(0, 0, 9, 9);
  check("rectfi draws the index", px(5, 5) == 100);
  check("rectfi stays in its rectangle", px(10, 10) == RED);
  /* The window shows the colors of the color map. A change of the map
   * changes the pixels that are already drawn. */
  gflush();
  check("the color map color in the window", frame_px(gid, 5, 5) == C_BLUE);
  mapcolor(100, 0, 255, 0);
  gflush();
  check("mapcolor changes drawn pixels", frame_px(gid, 5, 5) == C_GREEN);
  check("named color", frame_px(gid, 32, 32) == C_RED);
  mapcolor(100, 0, 0, 255);
  winclose(gid);
  check("winclose", winget() == 0);
}

/* Tests RGB mode, double buffering and swapbuffers. */
static void test_rgb_double(void) {
  long gid = open_rgb(1);
  const uint32_t *frame;
  int w, h;
  check("RGB double", getdisplaymode() == DMRGBDOUBLE);
  cpack(C_GREEN);
  clear();
  expect("cpack clear", 32, 32, C_GREEN, 0);
  frame = irisgl_mem_frame(gid, &w, &h);
  check("front buffer before swapbuffers", frame && (frame[32 * W + 32] & 0xFFFFFF) == 0);
  swapbuffers();
  frame = irisgl_mem_frame(gid, &w, &h);
  check("front buffer after swapbuffers", frame && (frame[32 * W + 32] & 0xFFFFFF) == 0x00FF00);
  RGBcolor(0, 0, 255);
  square(10, 10, 30, 30);
  expect("polygon inside", 20, 20, C_BLUE, 0);
  expect("polygon edge pixel", 10, 10, C_BLUE, 0);
  expect("polygon outside", 40, 40, C_GREEN, 0);
  swapbuffers();
  dump(gid, "rgb");
  winclose(gid);
}

/* Tests a triangle mesh: a strip and a fan made with swaptmesh. With
 * backface culling, a triangle with the wrong winding would leave a
 * hole. */
static void test_tmesh(void) {
  static float strip[4][2] = {{4, 4}, {60, 4}, {4, 60}, {60, 60}};
  static float fan[6][2] = {{32, 32}, {8, 8}, {56, 8}, {56, 56}, {8, 56}, {8, 8}};
  static float red[3] = {1, 0, 0}, blue[3] = {0, 0, 1};
  long gid = open_rgb(0);
  int i;
  backface(TRUE);
  cpack(C_BLACK);
  clear();
  bgntmesh();
  for (i = 0; i < 4; i++) {
    c3f(i & 1 ? blue : red);
    v2f(strip[i]);
  }
  endtmesh();
  expect("strip, first triangle", 10, 20, C_RED, 120);
  check("strip, first triangle is filled", px(10, 20) != C_BLACK);
  check("strip, second triangle is filled", px(54, 44) != C_BLACK);

  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  bgntmesh();
  v2f(fan[0]);
  v2f(fan[1]);
  for (i = 2; i < 6; i++) {
    swaptmesh();
    v2f(fan[i]);
  }
  endtmesh();
  expect("fan, bottom", 32, 12, C_WHITE, 0);
  expect("fan, right", 52, 32, C_WHITE, 0);
  expect("fan, top", 32, 52, C_WHITE, 0);
  expect("fan, left", 12, 32, C_WHITE, 0);
  expect("fan, outside", 2, 2, C_BLACK, 0);

  /* A strip, then swaptmesh: the mesh changes to separate triangles. */
  {
    static float v[5][2] = {{4, 4}, {60, 4}, {4, 40}, {60, 40}, {32, 60}};
    cpack(C_BLACK);
    clear();
    cpack(C_GREEN);
    bgntmesh();
    for (i = 0; i < 4; i++) v2f(v[i]);
    swaptmesh();
    v2f(v[4]);
    endtmesh();
    expect("strip then swaptmesh, strip", 32, 20, C_GREEN, 0);
    expect("strip then swaptmesh, triangle after the swap", 32, 50, C_GREEN, 0);
  }
  backface(FALSE);
  winclose(gid);
}

/* Tests the matrices, the viewport and the screen mask. */
static void test_matrices(void) {
  static Matrix ident = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
  static float sq[4][3] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
  long gid = open_rgb(0);
  Matrix m;
  Screencoord l, r, b, t;
  int i;

  /* A perspective view of a square at distance 5: the square has half
   * the height of the window at a field of view of 2 * atan(1 / 5). */
  mmode(MVIEWING);
  check("getmmode", getmmode() == MVIEWING);
  perspective(900, 1.0f, 1.0f, 10.0f);
  loadmatrix(ident);
  translate(0, 0, -2);
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  bgnpolygon();
  for (i = 0; i < 4; i++) v3f(sq[i]);
  endpolygon();
  expect("perspective, center", 32, 32, C_WHITE, 0);
  expect("perspective, inside the half size", 18, 18, C_WHITE, 0);
  expect("perspective, outside the half size", 12, 12, C_BLACK, 0);

  pushmatrix();
  scale(2, 2, 2);
  getmatrix(m);
  check("scale", m[0][0] == 2.0f && m[3][2] == -2.0f);
  popmatrix();
  getmatrix(m);
  check("popmatrix", m[0][0] == 1.0f);

  /* rotate turns a thin bar about z by 90 degrees. */
  mmode(MSINGLE);
  ortho2(-0.5f, W - 0.5f, -0.5f, H - 0.5f);
  cpack(C_BLACK);
  clear();
  translate(32, 32, 0);
  rotate(900, 'z');
  cpack(C_RED);
  rectf(-20, -2, 20, 2);
  expect("rotate, along y", 32, 50, C_RED, 0);
  expect("rotate, not along x", 50, 32, C_BLACK, 0);

  /* viewport also sets the screen mask: clear stays in it. */
  viewport(0, 31, 0, 31);
  getviewport(&l, &r, &b, &t);
  check("getviewport", l == 0 && r == 31 && b == 0 && t == 31);
  cpack(C_BLUE);
  clear();
  expect("clear in the viewport", 10, 10, C_BLUE, 0);
  expect("clear not outside the viewport", 50, 10, C_BLACK, 0);
  pushviewport();
  scrmask(0, 9, 0, 9);
  cpack(C_GREEN);
  clear();
  expect("scrmask", 5, 5, C_GREEN, 0);
  expect("scrmask, outside", 15, 15, C_BLUE, 0);
  popviewport();
  getscrmask(&l, &r, &b, &t);
  check("popviewport gives back the mask", r == 31 && t == 31);
  reshapeviewport();
  getviewport(&l, &r, &b, &t);
  check("reshapeviewport", r == W - 1 && t == H - 1);
  winclose(gid);
}

/* Tests the depth buffer: lsetdepth, czclear and zfunction. */
static void test_zbuffer(void) {
  long gid = open_rgb(0);
  zbuffer(TRUE);
  check("getzbuffer", getzbuffer());
  lsetdepth(getgdesc(GD_ZMIN), getgdesc(GD_ZMAX));
  czclear(C_BLACK, getgdesc(GD_ZMAX));
  /* With ortho2, a larger z is nearer. */
  cpack(C_BLUE);
  pmv(10, 10, 0.5f);
  pdr(50, 10, 0.5f);
  pdr(50, 50, 0.5f);
  pdr(10, 50, 0.5f);
  pclos();
  cpack(C_RED);
  pmv(30, 30, -0.5f);
  pdr(60, 30, -0.5f);
  pdr(60, 60, -0.5f);
  pdr(30, 60, -0.5f);
  pclos();
  expect("the nearer polygon stays", 40, 40, C_BLUE, 0);
  expect("the farther polygon where it is alone", 55, 55, C_RED, 0);
  zfunction(ZF_ALWAYS);
  cpack(C_GREEN);
  rectf(35, 35, 45, 45);
  expect("ZF_ALWAYS", 40, 40, C_GREEN, 0);
  zclear();
  zfunction(ZF_LEQUAL);
  zbuffer(FALSE);
  winclose(gid);
}

/* Tests the old drawing calls and text. */
static void test_old_calls(void) {
  static Coord tri[3][2] = {{2, 40}, {20, 40}, {11, 58}};
  long gid = open_rgb(0);
  Screencoord x, y;
  int lit = 0, i, j;
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  move2i(2, 2);
  draw2i(40, 2);
  expect("move and draw", 20, 2, C_WHITE, 0);
  rdr2i(0, 10);
  expect("rdr", 40, 8, C_WHITE, 0);
  pnt2i(60, 60);
  expect("pnt", 60, 60, C_WHITE, 0);
  cpack(C_RED);
  circfi(48, 24, 8);
  expect("circf", 48, 24, C_RED, 0);
  expect("circf edge", 48, 31, C_RED, 0);
  expect("circf outside", 56, 32, C_BLACK, 0);
  cpack(C_GREEN);
  circi(48, 24, 12);
  check("circ", px(35, 27) == C_GREEN || px(36, 27) == C_GREEN || px(37, 27) == C_GREEN);
  expect("circ does not fill", 38, 24, C_BLACK, 0);
  cpack(C_BLUE);
  polf2(3, tri);
  expect("polf2", 11, 44, C_BLUE, 0);
  cpack(C_WHITE);
  arcfi(30, 30, 6, 0, 900);
  expect("arcf, first quadrant", 32, 32, C_WHITE, 0);
  expect("arcf, not in the third quadrant", 27, 27, C_BLACK, 0);

  /* Text: "A" at 4, 16 lights pixels in its cell, and the character
   * position moves 6 pixels for each character. */
  cmov2i(4, 16);
  charstr("AB");
  for (j = 16; j < 16 + 11; j++)
    for (i = 4; i < 10; i++) lit += px(i, j) == C_WHITE;
  check("charstr lights pixels", lit > 6);
  getcpos(&x, &y);
  check("getcpos after charstr", x == 16 && y == 16);
  check("strwidth", strwidth("abc") == 18);
  winclose(gid);
}

/* Tests lrectread, lrectwrite, rectcopy and objects. */
static void test_pixels_objects(void) {
  unsigned long in[4] = {0xFF0000FFUL, 0xFF00FF00UL, 0xFFFF0000UL, 0xFFFFFFFFUL}, out[4];
  long gid = open_rgb(0);
  Object obj;
  cpack(C_BLACK);
  clear();
  lrectwrite(10, 10, 11, 11, in);
  check("lrectread gives the pixels of lrectwrite",
        lrectread(10, 10, 11, 11, out) == 4 && out[0] == in[0] && out[1] == in[1] && out[2] == in[2] &&
            out[3] == in[3]);
  expect("lrectwrite, bottom row first", 11, 10, C_GREEN, 0);
  rectcopy(10, 10, 11, 11, 20, 20);
  expect("rectcopy", 20, 21, C_BLUE, 0);

  obj = genobj();
  makeobj(obj);
  cpack(C_RED);
  rectfi(40, 40, 50, 50);
  closeobj();
  check("isobj", isobj(obj));
  expect("makeobj does not draw", 45, 45, C_BLACK, 0);
  cpack(C_BLACK);
  callobj(obj);
  expect("callobj", 45, 45, C_RED, 0);
  delobj(obj);
  check("delobj", !isobj(obj));
  winclose(gid);
}

/* Tests lmdef and lmbind: a red material lit from the viewer. */
static void test_lighting(void) {
  static float mat[] = {DIFFUSE, 1, 0, 0, AMBIENT, 0, 0, 0, SPECULAR, 0, 0, 0, LMNULL};
  static float lt[] = {LCOLOR, 1, 1, 1, POSITION, 0, 0, 1, 0, LMNULL};
  static float lm[] = {AMBIENT, 0, 0, 0, LMNULL};
  static float green[] = {DIFFUSE, 0, 1, 0, LMNULL};
  static float n[3] = {0, 0, 1};
  long gid = open_rgb(0);
  mmode(MVIEWING);
  ortho2(-0.5f, W - 0.5f, -0.5f, H - 0.5f);
  lmdef(DEFMATERIAL, 1, 0, mat);
  lmdef(DEFLIGHT, 1, 0, lt);
  lmdef(DEFLMODEL, 1, 0, lm);
  lmbind(LIGHT0, 1);
  lmbind(LMODEL, 1);
  lmbind(MATERIAL, 1);
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  n3f(n);
  rectfi(10, 10, 30, 30);
  expect("lit red material", 20, 20, C_RED, 2);
  /* Changing a bound material changes the next primitives. */
  lmdef(DEFMATERIAL, 1, 5, green);
  rectfi(34, 10, 54, 30);
  expect("lmdef of a bound material", 44, 20, C_GREEN, 2);
  /* lmcolor: the color gives the diffuse color. */
  lmcolor(LMC_DIFFUSE);
  cpack(C_BLUE);
  rectfi(10, 34, 30, 54);
  expect("lmcolor LMC_DIFFUSE", 20, 44, C_BLUE, 2);
  lmcolor(LMC_COLOR);
  /* No material: no lighting. */
  lmbind(MATERIAL, 0);
  cpack(C_WHITE);
  rectfi(34, 34, 54, 54);
  expect("no material, no lighting", 44, 44, C_WHITE, 0);
  winclose(gid);
}

/* Tests a texture: a 2 x 2 checkerboard with point sampling. */
static void test_texture(void) {
  static unsigned long img[4] = {0xFF0000FFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFF0000FFUL};
  static float txp[] = {TX_MINFILTER, TX_POINT, TX_MAGFILTER, TX_POINT, TX_NULL};
  static float tvp[] = {TV_MODULATE, TV_NULL};
  static float tc[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  static float vc[4][2] = {{0, 0}, {63, 0}, {63, 63}, {0, 63}};
  long gid = open_rgb(0);
  int i;
  texdef2d(1, 4, 2, 2, img, 0, txp);
  tevdef(1, 0, tvp);
  texbind(TX_TEXTURE_0, 1);
  tevbind(TV_ENV0, 1);
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  bgnpolygon();
  for (i = 0; i < 4; i++) {
    t2f(tc[i]);
    v2f(vc[i]);
  }
  endpolygon();
  expect("texel 0, 0", 16, 16, C_RED, 0);
  expect("texel 1, 0", 48, 16, C_WHITE, 0);
  expect("texel 1, 1", 48, 48, C_RED, 0);
  texbind(TX_TEXTURE_0, 0);
  rectfi(0, 0, 63, 63);
  expect("texbind 0", 16, 16, C_WHITE, 0);
  winclose(gid);
}

/* Tests the event queue. */
static void test_events(void) {
  long gid, dev;
  short val;
  /* The windows of the other tests queued events too. */
  qreset();
  gid = open_rgb(0);
  dev = qread(&val);
  check("winopen queues INPUTCHANGE", dev == INPUTCHANGE && val == gid);
  dev = qread(&val);
  check("winopen queues REDRAW", dev == REDRAW && val == gid);
  check("the queue is empty", qtest() == 0);

  qdevice(KEYBD);
  qdevice(LEFTMOUSE);
  irisgl_mem_post(gid, KEYBD, 'a');
  irisgl_mem_post(gid, MOUSEX, 123);
  irisgl_mem_post(gid, LEFTMOUSE, 1);
  check("qtest", qtest() == KEYBD);
  dev = qread(&val);
  check("qread KEYBD", dev == KEYBD && val == 'a');
  dev = qread(&val);
  check("qread LEFTMOUSE (MOUSEX is not queued)", dev == LEFTMOUSE && val == 1);
  check("getvaluator", getvaluator(MOUSEX) == 123);
  check("getbutton", getbutton(LEFTMOUSE));
  check("isqueued", isqueued(KEYBD) && !isqueued(MOUSEX));

  unqdevice(KEYBD);
  irisgl_mem_post(gid, KEYBD, 'b');
  qenter(WINQUIT, 7);
  dev = qread(&val);
  check("qenter, and an unqueued device is not queued", dev == WINQUIT && val == 7);
  qenter(REDRAW, 1);
  qreset();
  check("qreset", qtest() == 0);
  winclose(gid);
}

/* Tests two windows: each one keeps its own drawing. */
static void test_two_windows(void) {
  long a = open_rgb(0), b = open_rgb(0);
  const uint32_t *fa, *fb;
  int w, h;
  check("second window", b == a + 1 && winget() == b);
  cpack(C_BLUE);
  clear();
  winset(a);
  check("winset", winget() == a);
  cpack(C_RED);
  clear();
  fa = irisgl_mem_frame(a, &w, &h);
  fb = irisgl_mem_frame(b, &w, &h);
  check("window a", fa && (fa[0] & 0xFFFFFF) == 0xFF0000);
  check("window b", fb && (fb[0] & 0xFFFFFF) == 0x0000FF);
  gexit();
  check("gexit closes the windows", winget() == 0 && !irisgl_mem_frame(a, &w, &h));
}

int main(int argc, char **argv) {
  if (argc > 1) prefix = argv[1];
  test_defaults();
  test_rgb_double();
  test_tmesh();
  test_matrices();
  test_zbuffer();
  test_old_calls();
  test_pixels_objects();
  test_lighting();
  test_texture();
  test_events();
  test_two_windows();
  return finish_tests("irisgl");
}
