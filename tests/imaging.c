/* imaging.c - the tests of the imaging subset of OpenGL 1.2
 * (GL_ARB_imaging) in softgl: the color tables, the convolution, the
 * color matrix, the histogram and the minmax.
 *
 *     imaging [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <math.h>

#include "harness.h"

/* Moves the raster position to the pixel x, y. */
static void raster(int x, int y) { glWindowPos2i(x, y); }

/* Records a failure when a float is not want (within 0.01). */
static void expect_float(const char *what, GLfloat got, GLfloat want) {
  if (fabsf(got - want) > 0.01f) {
    printf("FAIL %s: %g, not %g\n", what, got, want);
    failures++;
  }
}

/* Draws one pixel of color r, g, b at x, y with glDrawPixels. */
static void put(int x, int y, GLubyte r, GLubyte g, GLubyte b) {
  GLubyte p[4];
  p[0] = r;
  p[1] = g;
  p[2] = b;
  p[3] = 255;
  raster(x, y);
  glDrawPixels(1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
}

/* The color table: a table that inverts the components. */
static void test_color_table(void) {
  GLubyte table[256 * 3];
  GLint width = 0, format = 0;
  GLubyte back[4] = {0, 0, 0, 0};
  int i;
  reset();
  for (i = 0; i < 256; i++) table[i * 3] = table[i * 3 + 1] = table[i * 3 + 2] = (GLubyte)(255 - i);
  glColorTable(GL_COLOR_TABLE, GL_RGB, 256, GL_RGB, GL_UNSIGNED_BYTE, table);
  glGetColorTableParameteriv(GL_COLOR_TABLE, GL_COLOR_TABLE_WIDTH, &width);
  glGetColorTableParameteriv(GL_COLOR_TABLE, GL_COLOR_TABLE_FORMAT, &format);
  check("color table width", width == 256);
  check("color table format", format == GL_RGB);
  glEnable(GL_COLOR_TABLE);
  check("GL_COLOR_TABLE is on", glIsEnabled(GL_COLOR_TABLE) == GL_TRUE);
  put(4, 4, 255, 0, 0);
  expect("color table inverts red", 4, 4, 0x00FFFF, 1);
  /* glReadPixels uses the table too: cyan becomes red again. */
  glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, back);
  check("color table in glReadPixels", back[0] == 255 && back[1] == 0 && back[2] == 0);
  glDisable(GL_COLOR_TABLE);
  /* The proxy: a table that is too large has width 0. */
  glColorTable(GL_PROXY_COLOR_TABLE, GL_RGBA, 4096, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGetColorTableParameteriv(GL_PROXY_COLOR_TABLE, GL_COLOR_TABLE_WIDTH, &width);
  check("proxy color table too large", width == 0);
  glColorTable(GL_PROXY_COLOR_TABLE, GL_RGBA, 64, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGetColorTableParameteriv(GL_PROXY_COLOR_TABLE, GL_COLOR_TABLE_WIDTH, &width);
  check("proxy color table", width == 64);
  {
    GLubyte e[3] = {0, 0, 0};
    glColorSubTable(GL_COLOR_TABLE, 0, 1, GL_RGB, GL_UNSIGNED_BYTE, e);
    glGetColorTable(GL_COLOR_TABLE, GL_RGB, GL_UNSIGNED_BYTE, table);
    check("glColorSubTable and glGetColorTable", table[0] == 0 && table[3] == 254);
  }
}

/* The color matrix: a matrix that exchanges red and blue, and the
 * scale after the color matrix. */
static void test_color_matrix(void) {
  static const GLfloat swap[16] = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1};
  GLfloat m[16];
  GLint depth = 0;
  reset();
  glMatrixMode(GL_COLOR);
  glPushMatrix();
  glLoadMatrixf(swap);
  glGetIntegerv(GL_COLOR_MATRIX_STACK_DEPTH, &depth);
  check("color matrix stack depth", depth == 2);
  glGetFloatv(GL_COLOR_MATRIX, m);
  check("GL_COLOR_MATRIX", m[2] == 1.0f && m[0] == 0.0f);
  put(4, 4, 255, 0, 0);
  expect("color matrix makes red blue", 4, 4, 0x0000FF, 1);
  glPixelTransferf(GL_POST_COLOR_MATRIX_BLUE_SCALE, 0.5f);
  put(6, 4, 255, 0, 0);
  expect("post color matrix scale", 6, 4, 0x000080, 1);
  glPixelTransferf(GL_POST_COLOR_MATRIX_BLUE_SCALE, 1.0f);
  glPopMatrix();
  glMatrixMode(GL_MODELVIEW);
  put(8, 4, 255, 0, 0);
  expect("color matrix after glPopMatrix", 8, 4, 0xFF0000, 1);
}

/* The 2D convolution: a box filter of 3 x 3, with the three border
 * modes. */
static void test_convolution(void) {
  GLfloat box[9 * 3], img[3 * 3 * 3], back[9 * 3];
  GLint mode = 0, w = 0;
  int i;
  reset();
  for (i = 0; i < 9 * 3; i++) box[i] = 1.0f / 9.0f;
  for (i = 0; i < 9 * 3; i++) img[i] = 0.0f;
  img[4 * 3] = img[4 * 3 + 1] = img[4 * 3 + 2] = 1.0f; /* white center */
  glConvolutionFilter2D(GL_CONVOLUTION_2D, GL_RGB, 3, 3, GL_RGB, GL_FLOAT, box);
  glGetConvolutionParameteriv(GL_CONVOLUTION_2D, GL_CONVOLUTION_WIDTH, &w);
  glGetConvolutionParameteriv(GL_CONVOLUTION_2D, GL_CONVOLUTION_BORDER_MODE, &mode);
  check("convolution width", w == 3);
  check("default border mode", mode == GL_REDUCE);
  glEnable(GL_CONVOLUTION_2D);
  /* GL_REDUCE: a 3 x 3 image becomes one pixel, the mean. */
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  raster(10, 10);
  glDrawPixels(3, 3, GL_RGB, GL_FLOAT, img);
  expect("GL_REDUCE gives the mean", 10, 10, 0x1C1C1C, 2);
  expect("GL_REDUCE gives one pixel", 11, 10, 0xFF0000, 0);
  /* GL_CONSTANT_BORDER: the size stays, the border is the border color. */
  glConvolutionParameteri(GL_CONVOLUTION_2D, GL_CONVOLUTION_BORDER_MODE, GL_CONSTANT_BORDER);
  raster(20, 20);
  glDrawPixels(3, 3, GL_RGB, GL_FLOAT, img);
  expect("GL_CONSTANT_BORDER corner", 20, 20, 0x1C1C1C, 2);
  expect("GL_CONSTANT_BORDER keeps the size", 22, 22, 0x1C1C1C, 2);
  glDisable(GL_CONVOLUTION_2D);
  /* A filter with negative values gives them back without clamping. */
  box[0] = -2.0f;
  glConvolutionFilter2D(GL_CONVOLUTION_2D, GL_RGB, 3, 3, GL_RGB, GL_FLOAT, box);
  glGetConvolutionFilter(GL_CONVOLUTION_2D, GL_RGB, GL_FLOAT, back);
  expect_float("glGetConvolutionFilter keeps a negative value", back[0], -2.0f);
  glClearColor(0, 0, 0, 1);
}

/* The separable filter: a row and a column that move the image one
 * pixel to the left. */
static void test_separable(void) {
  static const GLfloat row[3 * 3] = {0, 0, 0, 0, 0, 0, 1, 1, 1};
  static const GLfloat col[3 * 3] = {0, 0, 0, 1, 1, 1, 0, 0, 0};
  static const GLubyte img[3 * 4] = {0, 0, 0, 255, 0, 0, 0, 255, 0, 255, 0, 255};
  reset();
  glSeparableFilter2D(GL_SEPARABLE_2D, GL_RGB, 3, 3, GL_RGB, GL_FLOAT, row, col);
  glConvolutionParameteri(GL_SEPARABLE_2D, GL_CONVOLUTION_BORDER_MODE, GL_REPLICATE_BORDER);
  glEnable(GL_SEPARABLE_2D);
  raster(30, 30);
  glDrawPixels(3, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  expect("separable filter moves green left", 31, 30, 0x00FF00, 0);
  expect("separable filter keeps the right pixel", 32, 30, 0x00FF00, 0);
  expect("separable filter left pixel", 30, 30, 0x000000, 0);
  glDisable(GL_SEPARABLE_2D);
}

/* The histogram and the minmax, with and without the sink. */
static void test_histogram_minmax(void) {
  static const GLubyte img[4 * 4] = {0, 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 255, 255, 255, 255, 255};
  GLuint counts[4 * 4];
  GLfloat mm[8];
  GLint width = 0;
  reset();
  glHistogram(GL_HISTOGRAM, 2, GL_RGBA, GL_FALSE);
  glGetHistogramParameteriv(GL_HISTOGRAM, GL_HISTOGRAM_WIDTH, &width);
  check("histogram width", width == 2);
  glMinmax(GL_MINMAX, GL_RGB, GL_FALSE);
  glEnable(GL_HISTOGRAM);
  glEnable(GL_MINMAX);
  raster(40, 40);
  glDrawPixels(4, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  expect("histogram without sink draws", 41, 40, 0xFF0000, 0);
  glGetHistogram(GL_HISTOGRAM, GL_TRUE, GL_RGBA, GL_UNSIGNED_INT, counts);
  /* Red: 0 once, 1 three times. Green: 0 twice, 1 twice. Blue: 0 three
   * times, 1 once. Alpha: 1 four times. */
  check("histogram red", counts[0] == 1 && counts[4] == 3);
  check("histogram green", counts[1] == 2 && counts[5] == 2);
  check("histogram blue", counts[2] == 3 && counts[6] == 1);
  check("histogram alpha", counts[3] == 0 && counts[7] == 4);
  glGetMinmax(GL_MINMAX, GL_TRUE, GL_RGBA, GL_FLOAT, mm);
  expect_float("minmax red min", mm[0], 0.0f);
  expect_float("minmax red max", mm[4], 1.0f);
  /* With the sink, glDrawPixels draws nothing. */
  glHistogram(GL_HISTOGRAM, 2, GL_RGBA, GL_TRUE);
  glDisable(GL_MINMAX);
  raster(40, 44);
  glDrawPixels(4, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  expect("histogram sink draws nothing", 41, 44, 0x000000, 0);
  glGetHistogram(GL_HISTOGRAM, GL_FALSE, GL_RED, GL_UNSIGNED_INT, counts);
  check("histogram sink counts", counts[1] == 3);
  glDisable(GL_HISTOGRAM);
  glHistogram(GL_HISTOGRAM, 3, GL_RGBA, GL_FALSE);
  check("histogram width not a power of two", glGetError() == GL_INVALID_VALUE);
}

/* A texture image goes through the color table. */
static void test_texture(void) {
  static const GLubyte white[4] = {255, 255, 255, 255};
  static const GLubyte table[2 * 4] = {0, 0, 0, 255, 0, 255, 0, 255};
  GLuint t;
  reset();
  glColorTable(GL_COLOR_TABLE, GL_RGBA, 2, GL_RGBA, GL_UNSIGNED_BYTE, table);
  glEnable(GL_COLOR_TABLE);
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
  glDisable(GL_COLOR_TABLE);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_2D);
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
  glDisable(GL_TEXTURE_2D);
  expect("texture image through the color table", 32, 32, 0x00FF00, 0);
  dump("texture");
  glDeleteTextures(1, &t);
}

/* Fills a w x h RGBA image: the red of pixel x, y is 40 x, the green
 * is 40 y. */
static void ramp(GLubyte *img, int w, int h) {
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      GLubyte *p = img + (y * w + x) * 4;
      p[0] = (GLubyte)(40 * x);
      p[1] = (GLubyte)(40 * y);
      p[2] = 0;
      p[3] = 255;
    }
}

/* Gives the width and the height of level 0 of target. */
static void level_size(GLenum target, GLint *w, GLint *h) {
  glGetTexLevelParameteriv(target, 0, GL_TEXTURE_WIDTH, w);
  glGetTexLevelParameteriv(target, 0, GL_TEXTURE_HEIGHT, h);
}

/* GL_REDUCE makes a texture image smaller: the size of the texture is
 * the size after the convolution. The filter is 3 x 3 (3 for 1D), with
 * 1 at the center: the texture is the inside of the image. */
static void test_texture_reduce(void) {
  GLfloat center[9 * 4];
  GLubyte img[6 * 6 * 4], out[6 * 6 * 4];
  GLint w = 0, h = 0;
  GLuint t[2];
  int i;
  reset();
  memset(center, 0, sizeof center);
  for (i = 0; i < 4; i++) center[4 * 4 + i] = 1.0f;
  glConvolutionFilter2D(GL_CONVOLUTION_2D, GL_RGBA, 3, 3, GL_RGBA, GL_FLOAT, center);
  glConvolutionFilter1D(GL_CONVOLUTION_1D, GL_RGBA, 3, GL_RGBA, GL_FLOAT, center + 3 * 4);
  glConvolutionParameteri(GL_CONVOLUTION_2D, GL_CONVOLUTION_BORDER_MODE, GL_REDUCE);
  glConvolutionParameteri(GL_CONVOLUTION_1D, GL_CONVOLUTION_BORDER_MODE, GL_REDUCE);
  glGenTextures(2, t);
  glBindTexture(GL_TEXTURE_2D, t[0]);
  ramp(img, 6, 6);

  glEnable(GL_CONVOLUTION_2D);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 6, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  level_size(GL_TEXTURE_2D, &w, &h);
  check("GL_REDUCE: a 6 x 6 image gives a 4 x 4 texture", w == 4 && h == 4);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("GL_REDUCE: texel 0, 0 is pixel 1, 1", out[0] == 40 && out[1] == 40);
  check("GL_REDUCE: texel 3, 3 is pixel 4, 4", out[15 * 4] == 160 && out[15 * 4 + 1] == 160);

  /* glTexSubImage2D: a 4 x 4 image changes 2 x 2 texels. */
  memset(img, 255, sizeof img);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("GL_REDUCE: glTexSubImage2D changes 2 x 2 texels",
        out[5 * 4] == 255 && out[10 * 4] == 255 && out[15 * 4] == 160 && out[0] == 40);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 3, 3, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("GL_REDUCE: the reduced rectangle must be in the texture", glGetError() == GL_INVALID_VALUE);

  /* glCopyTexImage2D: the copy goes through the convolution. */
  glDisable(GL_CONVOLUTION_2D);
  ramp(img, 6, 6);
  raster(0, 0);
  glDrawPixels(6, 6, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glEnable(GL_CONVOLUTION_2D);
  glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, 6, 6, 0);
  level_size(GL_TEXTURE_2D, &w, &h);
  check("GL_REDUCE: glCopyTexImage2D of 6 x 6 gives 4 x 4", w == 4 && h == 4);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("GL_REDUCE: glCopyTexImage2D texel 0, 0 is pixel 1, 1", out[0] == 40 && out[1] == 40);

  /* Another border mode keeps the size. */
  glConvolutionParameteri(GL_CONVOLUTION_2D, GL_CONVOLUTION_BORDER_MODE, GL_REPLICATE_BORDER);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 6, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  level_size(GL_TEXTURE_2D, &w, &h);
  check("GL_REPLICATE_BORDER keeps the size", w == 6 && h == 6);
  glConvolutionParameteri(GL_CONVOLUTION_2D, GL_CONVOLUTION_BORDER_MODE, GL_REDUCE);
  glDisable(GL_CONVOLUTION_2D);

  /* The 1D filter for a 1D texture. */
  glBindTexture(GL_TEXTURE_1D, t[1]);
  glEnable(GL_CONVOLUTION_1D);
  glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  level_size(GL_TEXTURE_1D, &w, &h);
  check("GL_REDUCE: a 1D image of 6 gives 4 texels", w == 4 && h == 1);
  glGetTexImage(GL_TEXTURE_1D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("GL_REDUCE: 1D texel 0 is pixel 1", out[0] == 40);
  glDisable(GL_CONVOLUTION_1D);

  glBindTexture(GL_TEXTURE_2D, 0);
  glBindTexture(GL_TEXTURE_1D, 0);
  glDeleteTextures(2, t);
}

/* The pixel transfer applies one time to glCopyTexImage2D, and it does
 * not apply to a compressed image. */
static void test_texture_transfer(void) {
  static const GLubyte dxt1_white[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0};
  GLubyte out[4 * 4 * 4];
  GLuint t;
  reset();
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glClearColor(1, 1, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glClearColor(0, 0, 0, 1);
  glPixelTransferf(GL_RED_SCALE, 0.5f);
  glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, 4, 4, 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("glCopyTexImage2D scales the red one time", out[0] >= 127 && out[0] <= 128);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 4, 4, 0, 8, dxt1_white);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("a compressed image does not get the pixel transfer", out[0] == 255);
  glPixelTransferf(GL_RED_SCALE, 1.0f);
  glBindTexture(GL_TEXTURE_2D, 0);
  glDeleteTextures(1, &t);
}

/* A display list records a convolution filter. */
static void test_list(void) {
  static const GLfloat one[3] = {0.5f, 0.5f, 0.5f};
  static const GLubyte px[4] = {255, 255, 255, 255};
  GLuint list;
  GLfloat zero[3] = {0, 0, 0};
  reset();
  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  glConvolutionFilter1D(GL_CONVOLUTION_1D, GL_RGB, 1, GL_RGB, GL_FLOAT, one);
  glEndList();
  glConvolutionFilter1D(GL_CONVOLUTION_1D, GL_RGB, 1, GL_RGB, GL_FLOAT, zero);
  glCallList(list);
  glGetConvolutionFilter(GL_CONVOLUTION_1D, GL_RGB, GL_FLOAT, zero);
  expect_float("display list filter", zero[0], 0.5f);
  /* The 1D filter does not apply to glDrawPixels. */
  glEnable(GL_CONVOLUTION_1D);
  put(50, 50, px[0], px[1], px[2]);
  expect("1D filter does not apply to glDrawPixels", 50, 50, 0xFFFFFF, 0);
  glDisable(GL_CONVOLUTION_1D);
  glDeleteLists(list, 1);
}

/* Tells if the extension string has name. */
static int has_extension(const char *name) {
  const char *s = (const char *)glGetString(GL_EXTENSIONS);
  size_t n = strlen(name);
  while (s && (s = strstr(s, name)) != NULL) {
    if (s[n] == ' ' || s[n] == '\0') return 1;
    s += n;
  }
  return 0;
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  check("GL_ARB_imaging in the extension string", has_extension("GL_ARB_imaging"));
  check("glConvolutionFilter2DEXT", sgl_get_proc("glConvolutionFilter2DEXT") != NULL);
  check("glColorTableSGI", sgl_get_proc("glColorTableSGI") != NULL);
  test_color_table();
  test_color_matrix();
  test_convolution();
  test_separable();
  test_histogram_minmax();
  test_texture();
  test_texture_reduce();
  test_texture_transfer();
  test_list();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl imaging\n");
  return 0;
}
