/* more.c - the tests of the other IRIS GL calls of softgl: fog,
 * depthcue, stencil, accumulation, clip planes, picking, the valuator
 * and timer calls, curves, patches, NURBS, object editing, the font
 * manager, the overlay planes and the pop-up menus.
 *
 *     more [prefix]
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <fmclient.h>

#include "iristest.h"

#define C_BLACK 0x000000UL
#define C_RED 0x0000FFUL
#define C_GREEN 0x00FF00UL
#define C_BLUE 0xFF0000UL
#define C_WHITE 0xFFFFFFUL

/* Gives the red component of the pixel at x, y. */
static int red_at(int x, int y) { return (int)(px(x, y) & 0xFF); }

/* Tests fog, depthcue, stencil, accumulation and clip planes. */
static void test_modes(void) {
  static float fog[] = {0.0f, 1.0f, 1.0f, 1.0f, 1.0f}; /* linear from 0 to 1, white */
  static float plane[4] = {-1.0f, 0.0f, 0.0f, 32.0f};  /* x <= 32 */
  long gid = open_rgb(0);
  int r;

  /* Linear fog of the depth: the far half is lighter than the near. */
  cpack(C_BLACK);
  clear();
  fogvertex(FG_VTX_LIN, fog);
  fogvertex(FG_ON, fog);
  cpack(C_RED);
  pmv(0, 0, 0.0f);
  pdr(63, 0, 0.0f);
  pdr(63, 63, -0.9f);
  pdr(0, 63, -0.9f);
  pclos();
  check("fog: the far side is lighter", (px(32, 60) & 0xFF00) > (px(32, 3) & 0xFF00));
  fogvertex(FG_OFF, fog);

  /* Depthcue: near is the max color, far is the min color. */
  cpack(C_BLACK);
  clear();
  zbuffer(TRUE);
  lsetdepth(getgdesc(GD_ZMIN), getgdesc(GD_ZMAX));
  lRGBrange(0, 0, 0, 255, 255, 255, getgdesc(GD_ZMIN), getgdesc(GD_ZMAX));
  depthcue(TRUE);
  check("getdcm", getdcm() == 1);
  cpack(C_RED);
  pmv(0, 0, 0.9f);
  pdr(63, 0, 0.9f);
  pdr(63, 63, -0.9f);
  pdr(0, 63, -0.9f);
  pclos();
  r = red_at(32, 3);
  check("depthcue: near is light, far is dark, and gray", r > 200 && red_at(32, 60) < 50 && px(32, 3) == (unsigned long)(r * 0x010101));
  depthcue(FALSE);
  zbuffer(FALSE);

  /* Stencil: draw only where a first square set the stencil. */
  cpack(C_BLACK);
  clear();
  sclear(0);
  stencil(TRUE, 1, SF_ALWAYS, 0xFF, ST_KEEP, ST_KEEP, ST_REPLACE);
  RGBwritemask(0, 0, 0);
  rectfi(0, 0, 31, 63);
  RGBwritemask(0xFF, 0xFF, 0xFF);
  stencil(TRUE, 1, SF_EQUAL, 0xFF, ST_KEEP, ST_KEEP, ST_KEEP);
  cpack(C_GREEN);
  rectfi(0, 0, 63, 63);
  stencil(FALSE, 0, 0, 0, 0, 0, 0);
  check("stencil: in", px(16, 32) == C_GREEN);
  check("stencil: out", px(48, 32) == C_BLACK);

  /* Accumulation: the average of red and blue. */
  cpack(C_RED);
  clear();
  acbuf(AC_CLEAR_ACCUMULATE, 0.5f);
  cpack(C_BLUE);
  clear();
  acbuf(AC_ACCUMULATE, 0.5f);
  acbuf(AC_RETURN, 1.0f);
  expect("acbuf average", 32, 32, 0x7F007FUL, 3);

  /* A clip plane keeps x <= 32. */
  cpack(C_BLACK);
  clear();
  clipplane(0, CP_DEFINE, plane);
  clipplane(0, CP_ON, plane);
  cpack(C_WHITE);
  rectfi(0, 0, 63, 63);
  clipplane(0, CP_OFF, plane);
  check("clipplane", px(20, 20) == C_WHITE && px(40, 20) == C_BLACK);
  winclose(gid);
}

/* Tests gselect and pick with names. */
static void test_pick(void) {
  short buf[64];
  long gid = open_rgb(0), hits;
  gselect(buf, 64);
  initnames();
  loadname(1);
  rectfi(0, 0, 10, 10);
  loadname(2);
  pushname(3);
  rectfi(20, 20, 30, 30);
  popname();
  loadname(4);
  rectfi(100, 100, 110, 110); /* outside the view */
  hits = endselect(buf);
  check("gselect hits", hits == 2);
  check("gselect names", buf[0] == 1 && buf[1] == 1 && buf[2] == 2 && buf[3] == 2 && buf[4] == 3);

  /* pick: the region about the cursor at 25, 25 has the second square
   * only. */
  irisgl_mem_post(gid, MOUSEX, 25);
  irisgl_mem_post(gid, MOUSEY, 25);
  picksize(4, 4);
  pick(buf, 64);
  ortho2(-0.5f, W - 0.5f, -0.5f, H - 0.5f);
  initnames();
  pushname(7);
  rectfi(0, 0, 10, 10);
  loadname(8);
  rectfi(20, 20, 30, 30);
  hits = endpick(buf);
  check("pick hits", hits == 1 && buf[0] == 1 && buf[1] == 8);
  winclose(gid);
}

/* Tests setvaluator, noise, tie and a timer. */
static void test_valuators(void) {
  long gid = open_rgb(0), dev;
  short val;
  qreset();
  setvaluator(MOUSEX, 10, 0, 50);
  check("setvaluator init", getvaluator(MOUSEX) == 10);
  irisgl_mem_post(gid, MOUSEX, 80);
  check("setvaluator max", getvaluator(MOUSEX) == 50);
  qdevice(MOUSEY);
  noise(MOUSEY, 5);
  irisgl_mem_post(gid, MOUSEY, 2);
  irisgl_mem_post(gid, MOUSEY, 9);
  dev = qread(&val);
  check("noise drops small moves", dev == MOUSEY && val == 9 && qtest() == 0);
  unqdevice(MOUSEY);

  qdevice(LEFTMOUSE);
  tie(LEFTMOUSE, MOUSEX, MOUSEY);
  irisgl_mem_post(gid, LEFTMOUSE, 1);
  check("tie: the button", qread(&val) == LEFTMOUSE && val == 1);
  check("tie: x", qread(&val) == MOUSEX && val == 50);
  check("tie: y", qread(&val) == MOUSEY && val == 9);
  tie(LEFTMOUSE, 0, 0);
  unqdevice(LEFTMOUSE);

  /* A timer of 6 ticks (0.1 s) gives one event after 0.1 s. */
  qdevice(TIMER0);
  noise(TIMER0, 6);
  check("timer before", qtest() == 0);
  irisgl_mem_advance(100);
  check("timer after 0.1 s", qtest() == TIMER0);
  qreset();
  unqdevice(TIMER0);
  winclose(gid);
}

/* Tests a Bezier curve, a patch and a NURBS surface. */
static void test_curves(void) {
  static Matrix bezier = {{-1, 3, -3, 1}, {3, -6, 3, 0}, {-3, 3, 0, 0}, {1, 0, 0, 0}};
  static Coord geom[4][3] = {{4, 4, 0}, {4, 60, 0}, {60, 60, 0}, {60, 4, 0}};
  static Matrix gx = {{8, 8, 8, 8}, {24, 24, 24, 24}, {40, 40, 40, 40}, {56, 56, 56, 56}};
  static Matrix gy = {{8, 24, 40, 56}, {8, 24, 40, 56}, {8, 24, 40, 56}, {8, 24, 40, 56}};
  static Matrix gz = {{0}};
  static double knots[4] = {0, 0, 1, 1};
  static double ctl[2][2][3] = {{{8, 8, 0}, {8, 56, 0}}, {{56, 8, 0}, {56, 56, 0}}};
  long gid = open_rgb(0);
  int lit = 0, x;

  defbasis(1, bezier);
  curvebasis(1);
  curveprecision(20);
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  crv(geom);
  /* The top of the curve is at y = 4 + 0.75 * 56 = 46. */
  for (x = 0; x < W; x++) lit += px(x, 46) == C_WHITE || px(x, 47) == C_WHITE || px(x, 45) == C_WHITE;
  check("crv reaches its top", lit > 0);
  check("crv starts at the first point", px(4, 4) == C_WHITE);

  cpack(C_BLACK);
  clear();
  cpack(C_GREEN);
  patchbasis(1, 1);
  patchprecision(8, 8);
  patchcurves(4, 4);
  patch(gx, gy, gz);
  check("patch: the curves", px(8, 30) == C_GREEN && px(30, 24) == C_GREEN && px(56, 50) == C_GREEN);
  check("patch: not filled", px(16, 16) == C_BLACK);

  cpack(C_BLACK);
  clear();
  cpack(C_RED);
  bgnsurface();
  nurbssurface(4, knots, 4, knots, 2 * 3 * sizeof(double), 3 * sizeof(double), &ctl[0][0][0], 2, 2, N_V3D);
  endsurface();
  check("nurbssurface fills", px(32, 32) == C_RED && px(2, 2) == C_BLACK);
  winclose(gid);
}

/* Tests the editing of an object with tags. */
static void test_editing(void) {
  long gid = open_rgb(0);
  Object obj = genobj();
  Tag t_color = gentag(), t_end = gentag();
  makeobj(obj);
  maketag(t_color);
  cpack(C_RED);
  rectfi(0, 0, 31, 31);
  maketag(t_end);
  closeobj();
  cpack(C_BLACK);
  clear();
  callobj(obj);
  check("the object draws", px(16, 16) == C_RED);

  /* objreplace changes the color item. */
  editobj(obj);
  objreplace(t_color);
  cpack(C_GREEN);
  closeobj();
  clear();
  callobj(obj);
  check("objreplace", px(16, 16) == C_GREEN);

  /* objinsert puts a second rectangle at the end. */
  editobj(obj);
  objinsert(t_end);
  rectfi(32, 32, 63, 63);
  closeobj();
  cpack(C_BLACK);
  clear();
  callobj(obj);
  check("objinsert", px(48, 48) == C_GREEN && px(16, 16) == C_GREEN);

  /* objdelete removes the color and the first rectangle. */
  editobj(obj);
  check("istag", istag(t_color) && !istag(99));
  objdelete(t_color, t_end);
  closeobj();
  cpack(C_BLUE);
  clear();
  cpack(C_WHITE);
  callobj(obj);
  check("objdelete removes the items", px(16, 16) == C_BLUE);
  check("objdelete keeps the items after the tag", px(48, 48) == C_WHITE);
  winclose(gid);
}

/* Tests the font manager. */
static void test_fm(void) {
  long gid = open_rgb(0);
  fmfonthandle base, big;
  fmfontinfo info;
  int lit = 0, x, y;
  fminit();
  base = fmfindfont("Times-Roman");
  big = fmscalefont(base, 26.0);
  check("fmgetfontinfo", fmgetfontinfo(big, &info) == 0 && info.height == 26 && info.xsize == 12);
  check("fmgetstrwidth", fmgetstrwidth(big, "ab") == 24);
  fmsetfont(big);
  cpack(C_BLACK);
  clear();
  cpack(C_WHITE);
  cmov2i(4, 20);
  fmprstr("H");
  for (y = 16; y < 46; y++)
    for (x = 4; x < 16; x++) lit += px(x, y) == C_WHITE;
  check("fmprstr draws a large character", lit > 40);
  fmfreefont(big);
  fmfreefont(base);
  winclose(gid);
}

/* Tests the overlay planes in RGB mode and in color map mode. */
static void test_overlay(void) {
  long gid;
  prefsize(W, H);
  gid = winopen("overlay");
  RGBmode();
  doublebuffer();
  overlay(2);
  gconfig();
  cpack(C_BLUE);
  clear();
  drawmode(OVERDRAW);
  check("getdrawmode", getdrawmode() == OVERDRAW);
  mapcolor(1, 255, 255, 0);
  color(0);
  clear();
  color(1);
  rectfi(0, 0, 15, 15);
  drawmode(NORMALDRAW);
  swapbuffers();
  check("overlay pixel", frame_px(gid, 8, 8) == 0x00FFFFUL);
  check("normal pixel under a clear overlay", frame_px(gid, 40, 40) == C_BLUE);
  check("the normal planes keep their pixels", px(8, 8) == C_BLUE);
  winclose(gid);

  /* Color map mode with an underlay: the underlay shows where the
   * normal index is 0. */
  prefsize(W, H);
  gid = winopen("underlay");
  underlay(2);
  gconfig();
  color(0);
  clear();
  color(RED);
  rectfi(0, 0, 31, 63);
  drawmode(UNDERDRAW);
  mapcolor(2, 0, 255, 0);
  color(2);
  clear();
  drawmode(NORMALDRAW);
  gflush();
  check("normal over the underlay", frame_px(gid, 16, 16) == C_RED);
  check("underlay where the normal index is 0", frame_px(gid, 48, 16) == C_GREEN);
  winclose(gid);
}

/* Gives a value through a menu function. */
static long times_ten(long v) { return v * 10; }

/* Tests a pop-up menu: the cursor on the second item, then the button
 * goes up. */
static void test_menu(void) {
  long gid = open_rgb(1), menu, sub, v;
  unsigned long before;
  sub = defpup("Sub %t|deep %x77");
  menu = defpup("Menu %t|first|second %f|third %m", times_ten, sub);
  check("defpup", menu > 0 && sub > 0);
  cpack(C_BLUE);
  clear();
  swapbuffers();
  before = frame_px(gid, 10, 50);
  /* The menu goes at the cursor (4, 60): the title row, then one row of
   * 17 pixels for each item. */
  irisgl_mem_post(gid, MOUSEX, 4);
  irisgl_mem_post(gid, MOUSEY, 60);
  (void)getvaluator(MOUSEX);
  irisgl_mem_post(gid, MOUSEY, 60 - 17 - 4 - 17 - 2);
  irisgl_mem_post(gid, RIGHTMOUSE, 0);
  v = dopup(menu);
  check("dopup gives the value through %f", v == 20);
  check("the window pixels come back", frame_px(gid, 10, 50) == before);
  setpup(menu, 2, PUP_GREY);
  irisgl_mem_post(gid, MOUSEY, 60 - 17 - 4 - 17 - 2);
  irisgl_mem_post(gid, RIGHTMOUSE, 0);
  check("a grey item gives -1", dopup(menu) == -1);
  irisgl_mem_post(gid, MOUSEY, 60 - 17 - 4 - 2 * 17 - 2);
  irisgl_mem_post(gid, RIGHTMOUSE, 0);
  irisgl_mem_post(gid, RIGHTMOUSE, 0);
  check("a submenu", dopup(menu) == 77);
  freepup(menu);
  freepup(sub);
  winclose(gid);
}

/* Tests rectread and rectwrite in color map mode. */
static void test_rect_indices(void) {
  Colorindex in[4] = {1, 2, 3, 4}, out[4] = {0, 0, 0, 0};
  long gid;
  prefsize(W, H);
  gid = winopen("rect");
  rectwrite(4, 4, 5, 5, in);
  check("rectread", rectread(4, 4, 5, 5, out) == 4 && out[0] == 1 && out[3] == 4);
  winclose(gid);
}

int main(int argc, char **argv) {
  if (argc > 1) prefix = argv[1];
  test_modes();
  test_pick();
  test_valuators();
  test_curves();
  test_editing();
  test_fm();
  test_overlay();
  test_menu();
  test_rect_indices();
  return finish_tests("more");
}
