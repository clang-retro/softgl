/* msaa.c - the tests of multisample (sgl_set_samples): the queries, the
 * coverage of the samples at the edges of triangles, lines and points,
 * the depth test of each sample, GL_SAMPLE_COVERAGE, alpha to coverage,
 * fragment programs, pixel rectangles, glClear and glAccum.
 *
 *     msaa [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Sets a projection of one unit for each pixel, with object z from -1
 * (far) to 1 (near), and clears the color and depth buffers. */
static void pixel_space(void) {
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
}

/* Draws a quad from x0, y0 to x1, y1 with object z z0 at x0 and z1 at
 * x1. */
static void quad(GLfloat x0, GLfloat y0, GLfloat x1, GLfloat y1, GLfloat z0, GLfloat z1) {
  glBegin(GL_QUADS);
  glVertex3f(x0, y0, z0);
  glVertex3f(x1, y0, z1);
  glVertex3f(x1, y1, z1);
  glVertex3f(x0, y1, z0);
  glEnd();
}

/* Gives the value of glGetIntegerv for pname. */
static GLint get(GLenum pname) {
  GLint v = -1;
  glGetIntegerv(pname, &v);
  return v;
}

/* Tests sgl_set_samples and the queries GL_SAMPLE_BUFFERS and
 * GL_SAMPLES. */
static void test_queries(sgl_context *ctx) {
  sgl_context *ix;
  static uint16_t depth[W * H];
  check("no sample buffers at first", get(GL_SAMPLE_BUFFERS) == 0 && get(GL_SAMPLES) == 0);
  check("3 samples are refused", !sgl_set_samples(ctx, 3));
  check("4 samples are accepted", sgl_set_samples(ctx, 4));
  sgl_make_current(ctx);
  check("GL_SAMPLE_BUFFERS is 1", get(GL_SAMPLE_BUFFERS) == 1);
  check("GL_SAMPLES is 4", get(GL_SAMPLES) == 4);
  check("no depth memory of the caller with samples", !sgl_set_depth_buffer(ctx, depth, NULL));
  ix = sgl_create_index_context(NULL, 8);
  check("an index context has no samples", ix && !sgl_set_samples(ix, 4) && sgl_set_samples(ix, 0));
  sgl_destroy_context(ix);
  sgl_make_current(ctx);
  check("no error after the queries", glGetError() == GL_NO_ERROR);
}

/* Tests the coverage of the samples at a vertical edge at x = 32.25:
 * of pixel 32, only the sample at x 32.125 is in the quad. */
static void test_edges(void) {
  pixel_space();
  glColor3f(1, 1, 1);
  quad(0, 0, 32.25f, H, 0, 0);
  dump("edge");
  expect("a pixel in the quad is white", 31, 10, 0xFFFFFF, 0);
  expect("one sample of four is gray", 32, 10, 0x404040, 0);
  expect("a pixel out of the quad is black", 33, 10, 0x000000, 0);
  /* Without GL_MULTISAMPLE, the center of the pixel decides. */
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_MULTISAMPLE);
  quad(0, 0, 32.25f, H, 0, 0);
  expect("without GL_MULTISAMPLE the edge is aliased", 32, 10, 0x000000, 0);
  glEnable(GL_MULTISAMPLE);
  /* Two triangles with a diagonal edge in common: each sample gets
   * one fragment, so additive blending gives the same value on the
   * edge as in the triangles. */
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  glColor3f(0.5f, 0.5f, 0.5f);
  glBegin(GL_TRIANGLES);
  glVertex2f(0, 0);
  glVertex2f(W, 0);
  glVertex2f(W, H);
  glVertex2f(0, 0);
  glVertex2f(W, H);
  glVertex2f(0, H);
  glEnd();
  glDisable(GL_BLEND);
  expect("an edge in common gets each sample once", 20, 20, 0x808080, 0);
  expect("next to the edge", 21, 20, 0x808080, 0);
}

/* Tests the depth test of each sample: a quad whose z goes through
 * that of another quad at x = 32.25 is in front only for the sample of
 * pixel 32 at x 32.125. */
static void test_depth(void) {
  pixel_space();
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  glColor3f(1, 0, 0);
  quad(0, 0, W, H, 0, 0);
  glColor3f(0, 1, 0);
  /* z is (32.25 - x) / 64: in front of z 0 left of x 32.25. */
  quad(0, 0, W, H, 32.25f / 64.0f, (32.25f - (GLfloat)W) / 64.0f);
  glDisable(GL_DEPTH_TEST);
  dump("depth");
  expect("in front", 31, 10, 0x00FF00, 0);
  expect("one sample in front", 32, 10, 0xBF4000, 0);
  expect("behind", 33, 10, 0xFF0000, 0);
}

/* Tests the coverage of lines and points: a horizontal line of width 1
 * on the edge of two rows covers two samples of each, and a point of
 * size 1 at the center of a pixel covers its four samples. */
static void test_lines_points(void) {
  pixel_space();
  glColor3f(1, 1, 1);
  glBegin(GL_LINES);
  glVertex2f(4, 20);
  glVertex2f(60, 20);
  glEnd();
  expect("a line covers two samples of the row below", 30, 19, 0x808080, 0);
  expect("and two samples of the row above", 30, 20, 0x808080, 0);
  glBegin(GL_POINTS);
  glVertex2f(10.5f, 40.5f);
  glEnd();
  expect("a point covers four samples", 10, 40, 0xFFFFFF, 0);
  expect("and not the pixel at its side", 11, 40, 0x000000, 0);
}

/* Tests GL_SAMPLE_COVERAGE and GL_SAMPLE_ALPHA_TO_COVERAGE. */
static void test_coverage(void) {
  pixel_space();
  glColor3f(1, 1, 1);
  glEnable(GL_SAMPLE_COVERAGE);
  glSampleCoverage(0.5f, GL_FALSE);
  quad(0, 0, W, H, 0, 0);
  expect("a coverage of 0.5 gives two samples", 10, 10, 0x808080, 0);
  glColor3f(0, 0, 1);
  glSampleCoverage(0.5f, GL_TRUE);
  quad(0, 0, W, H, 0, 0);
  expect("the inverted coverage gives the other two", 10, 10, 0x8080FF, 0);
  glDisable(GL_SAMPLE_COVERAGE);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  glColor4f(1, 1, 1, 0.25f);
  quad(0, 0, W, H, 0, 0);
  glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  expect("an alpha of 0.25 gives one sample", 10, 10, 0x404040, 0);
  check("no error with the coverage", glGetError() == GL_NO_ERROR);
}

/* Tests the edge of test_edges through a fragment program, and a pixel
 * rectangle, which goes to all the samples. */
static void test_program_pixels(void) {
  static const char fp[] = "!!ARBfp1.0\n"
                           "MOV result.color, fragment.color;\n"
                           "END\n";
  static const GLubyte white[4] = {0xFF, 0xFF, 0xFF, 0xFF};
  GLuint prog;
  pixel_space();
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)(sizeof fp - 1), fp);
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glColor3f(1, 1, 1);
  quad(0, 0, 32.25f, H, 0, 0);
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDeleteProgramsARB(1, &prog);
  expect("a fragment program: one sample of four", 32, 10, 0x404040, 0);
  expect("a fragment program: in the quad", 31, 10, 0xFFFFFF, 0);
  glRasterPos2i(40, 40);
  glDrawPixels(1, 1, GL_RGBA, GL_UNSIGNED_BYTE, white);
  expect("a pixel rectangle goes to all the samples", 40, 40, 0xFFFFFF, 0);
  check("no error with a program", glGetError() == GL_NO_ERROR);
}

/* Tests that glClear and glAccum change the samples: a quad with
 * additive blending after each starts from the new values. */
static void test_clear_accum(void) {
  pixel_space();
  glColor3f(1, 1, 1);
  quad(0, 0, W, H, 0, 0);
  glClearColor(0, 0, 0.25f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glClearColor(0, 0, 0, 1);
  expect("glClear sets the pixels", 10, 10, 0x000040, 0);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  glColor3f(0.25f, 0, 0);
  quad(0, 0, W, H, 0, 0);
  expect("blending after glClear starts from the clear color", 10, 10, 0x400040, 0);
  glAccum(GL_LOAD, 1.0f);
  glAccum(GL_RETURN, 2.0f);
  expect("glAccum sets the pixels", 10, 10, 0x800080, 1);
  quad(0, 0, W, H, 0, 0);
  glDisable(GL_BLEND);
  expect("blending after glAccum starts from its values", 10, 10, 0xC00080, 1);
}

/* Tests that a context with no samples again draws aliased edges. */
static void test_off(sgl_context *ctx) {
  check("0 samples are accepted", sgl_set_samples(ctx, 0));
  check("GL_SAMPLE_BUFFERS is 0 again", get(GL_SAMPLE_BUFFERS) == 0 && get(GL_SAMPLES) == 0);
  pixel_space();
  glColor3f(1, 1, 1);
  quad(0, 0, 32.25f, H, 0, 0);
  expect("no samples: the edge is aliased", 32, 10, 0x000000, 0);
  expect("no samples: in the quad", 31, 10, 0xFFFFFF, 0);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_queries(ctx);
  test_edges();
  test_depth();
  test_lines_points();
  test_coverage();
  test_program_pixels();
  test_clear_accum();
  test_off(ctx);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl msaa\n");
  return 0;
}
