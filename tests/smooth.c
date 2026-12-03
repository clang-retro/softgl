/* smooth.c - the tests of antialiasing in softgl: smooth points, lines
 * and polygons in RGBA and color index mode, with and without a
 * fragment program.
 *
 *     smooth [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

#define RED 0xFF0000
#define HALF_RED 0x800000

/* Sets a window projection and blending by the source alpha, and
 * draws in red. */
static void setup(void) {
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glColor4f(1, 0, 0, 1);
}

/* Gives the sum of the red component of all pixels, divided by 255:
 * the area that the primitives cover, in pixels. */
static double red_area(void) {
  double sum = 0.0;
  int i;
  for (i = 0; i < W * H; i++) sum += (double)((pixels[i] >> 16) & 0xFF);
  return sum / 255.0;
}

/* Records a failure when the red component at x, y is not between lo
 * and hi. */
static void expect_red(const char *what, int x, int y, int lo, int hi) {
  int r = (int)((at(x, y) >> 16) & 0xFF);
  if (r < lo || r > hi) {
    printf("FAIL %s: red at %d,%d is %d, not %d to %d\n", what, x, y, r, lo, hi);
    failures++;
  }
}

/* Records a failure when area is not want within tol. */
static void expect_area(const char *what, double area, double want, double tol) {
  if (area < want - tol || area > want + tol) {
    printf("FAIL %s: area %.2f, not %.2f\n", what, area, want);
    failures++;
  }
}

/* Smooth points: a disc of the point size, not a square. */
static void test_points(void) {
  setup();
  glEnable(GL_POINT_SMOOTH);
  glPointSize(8);
  glBegin(GL_POINTS);
  glVertex2f(32, 32);
  glEnd();
  glFinish();
  dump("point");
  expect("point: center", 31, 31, RED, 0);
  expect("point: center 2", 32, 32, RED, 0);
  expect("point: out of the disc", 36, 32, 0, 0);
  /* The pixel next to the corner of the square of the point is only in
   * part in the disc. */
  expect_red("point: edge", 29, 29, 1, 254);
  /* The area of a disc of radius 4 is 50.27 pixels. */
  expect_area("point: area", red_area(), 50.27, 1.5);
  /* A point sprite is a square: no antialiasing. */
  setup();
  glEnable(GL_POINT_SMOOTH);
  glEnable(GL_POINT_SPRITE_ARB);
  glPointSize(8);
  glBegin(GL_POINTS);
  glVertex2f(32, 32);
  glEnd();
  glFinish();
  expect("point sprite: corner", 28, 28, RED, 0);
  glDisable(GL_POINT_SPRITE_ARB);
  glDisable(GL_POINT_SMOOTH);
}

/* Smooth lines: a rectangle of the line width on the segment. */
static void test_lines(void) {
  /* On the centers of row 20: the row is full, the next rows are
   * empty. */
  setup();
  glEnable(GL_LINE_SMOOTH);
  glBegin(GL_LINES);
  glVertex2f(8, 20.5f);
  glVertex2f(56, 20.5f);
  glEnd();
  glFinish();
  expect("line: row", 30, 20, RED, 0);
  expect("line: row above", 30, 21, 0, 0);
  expect("line: row below", 30, 19, 0, 0);
  /* On the edge of rows 19 and 20: half of each. */
  glClear(GL_COLOR_BUFFER_BIT);
  glBegin(GL_LINES);
  glVertex2f(8, 40);
  glVertex2f(56, 40);
  glEnd();
  glFinish();
  expect("line: half above", 30, 40, HALF_RED, 2);
  expect("line: half below", 30, 39, HALF_RED, 2);
  /* A diagonal line of width 2: the area is the length times the
   * width. */
  glClear(GL_COLOR_BUFFER_BIT);
  glLineWidth(2);
  glBegin(GL_LINES);
  glVertex2f(10, 10);
  glVertex2f(50, 50);
  glEnd();
  glFinish();
  dump("line");
  expect_area("line: area", red_area(), 40.0 * 1.41421356 * 2.0, 4.0);
  expect("line: on the line", 30, 30, RED, 0);
  /* The stipple counts along the line. */
  glClear(GL_COLOR_BUFFER_BIT);
  glLineWidth(1);
  glEnable(GL_LINE_STIPPLE);
  glLineStipple(4, 0x00FF);
  glBegin(GL_LINES);
  glVertex2f(0, 20.5f);
  glVertex2f(64, 20.5f);
  glEnd();
  glFinish();
  expect("line stipple: on", 2, 20, RED, 0);
  expect("line stipple: off", 34, 20, 0, 0);
  glDisable(GL_LINE_STIPPLE);
  glDisable(GL_LINE_SMOOTH);
}

/* Draws the rectangle x0, y0 to x1, y1 as two triangles. */
static void rect(GLfloat x0, GLfloat y0, GLfloat x1, GLfloat y1) {
  glBegin(GL_QUADS);
  glVertex2f(x0, y0);
  glVertex2f(x1, y0);
  glVertex2f(x1, y1);
  glVertex2f(x0, y1);
  glEnd();
  glFinish();
}

/* Sets the blending for smooth polygons: GL_SRC_ALPHA_SATURATE and
 * GL_ONE on a clear alpha of 0. Then the coverages of the triangles of
 * a polygon add up. */
static void setup_polygon(void) {
  setup();
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  glBlendFunc(GL_SRC_ALPHA_SATURATE, GL_ONE);
  glEnable(GL_POLYGON_SMOOTH);
}

/* Smooth polygons: the coverage of each pixel. */
static void test_polygons(void) {
  setup_polygon();
  rect(10.5f, 10, 30.5f, 30);
  dump("polygon");
  expect("polygon: inside", 20, 20, RED, 0);
  expect("polygon: left edge", 10, 20, HALF_RED, 2);
  expect("polygon: right edge", 30, 20, HALF_RED, 2);
  expect("polygon: outside", 31, 20, 0, 0);
  expect("polygon: bottom", 20, 10, RED, 0);
  expect_area("polygon: area", red_area(), 400.0, 1.0);
  /* A triangle: the area is half of the box. */
  glClear(GL_COLOR_BUFFER_BIT);
  glBegin(GL_TRIANGLES);
  glVertex2f(10, 10);
  glVertex2f(50, 10);
  glVertex2f(10, 50);
  glEnd();
  glFinish();
  expect_area("triangle: area", red_area(), 800.0, 6.0);
  expect_red("triangle: diagonal", 30, 29, 1, 254);
  /* The alpha test sees the coverage: the edge pixels go. */
  glClear(GL_COLOR_BUFFER_BIT);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glEnable(GL_ALPHA_TEST);
  glAlphaFunc(GL_GREATER, 0.9f);
  rect(10.5f, 10, 30.5f, 30);
  expect("alpha test: inside", 15, 25, RED, 0);
  expect("alpha test: edge", 10, 20, 0, 0);
  glDisable(GL_ALPHA_TEST);
  glDisable(GL_POLYGON_SMOOTH);
}

/* The antialiasing of a fragment program. */
static void test_program(void) {
  static const char *src = "!!ARBfp1.0\nMOV result.color, fragment.color;\nEND\n";
  GLuint prog;
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(src), src);
  setup_polygon();
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  rect(10.5f, 10, 30.5f, 30);
  expect("program polygon: inside", 20, 20, RED, 0);
  expect("program polygon: edge", 10, 20, HALF_RED, 2);
  expect_area("program polygon: area", red_area(), 400.0, 1.0);
  glDisable(GL_POLYGON_SMOOTH);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_LINE_SMOOTH);
  glBegin(GL_LINES);
  glVertex2f(8, 40);
  glVertex2f(56, 40);
  glEnd();
  glFinish();
  expect("program line: half", 30, 40, HALF_RED, 2);
  glDisable(GL_LINE_SMOOTH);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_POINT_SMOOTH);
  glPointSize(8);
  glBegin(GL_POINTS);
  glVertex2f(32, 32);
  glEnd();
  glFinish();
  expect("program point: center", 31, 31, RED, 0);
  expect_area("program point: area", red_area(), 50.27, 1.5);
  glDisable(GL_POINT_SMOOTH);
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDeleteProgramsARB(1, &prog);
}

/* Color index mode: the coverage sets the 4 low bits of the index. */
static void test_index(void) {
  sgl_context *ctx = make_context(8);
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glClearIndex(0);
  glClear(GL_COLOR_BUFFER_BIT);
  glIndexi(32);
  glEnable(GL_LINE_SMOOTH);
  glBegin(GL_LINES);
  glVertex2f(8, 20.5f);
  glVertex2f(56, 20.5f);
  glVertex2f(8, 40);
  glVertex2f(56, 40);
  glEnd();
  glFinish();
  check("index: full coverage", pixels[(H - 1 - 20) * W + 30] == 47);
  check("index: half coverage", pixels[(H - 1 - 40) * W + 30] == 40);
  check("index: no coverage", pixels[(H - 1 - 22) * W + 30] == 0);
  glDisable(GL_LINE_SMOOTH);
  glEnable(GL_POLYGON_SMOOTH);
  glClear(GL_COLOR_BUFFER_BIT);
  rect(10.5f, 10, 30.5f, 30);
  check("index polygon: inside", pixels[(H - 1 - 25) * W + 15] == 47);
  check("index polygon: edge", pixels[(H - 1 - 20) * W + 10] == 40);
  glDisable(GL_POLYGON_SMOOTH);
  check("index: no error", glGetError() == GL_NO_ERROR);
  sgl_destroy_context(ctx);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_points();
  test_lines();
  test_polygons();
  test_program();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  test_index();
  if (failures) return 1;
  printf("PASS softgl smooth\n");
  return 0;
}
