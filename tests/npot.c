/* npot.c - the tests of textures with sizes that are not powers of two
 * in softgl (GL_ARB_texture_non_power_of_two).
 *
 *     npot [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The colors of the columns of the test textures (0xRRGGBB). */
static const uint32_t cols[3] = {0xFF0000, 0x00FF00, 0x0000FF};

/* Fills an image of w x h RGBA pixels: column x has color cols[x % 3]. */
static void fill(GLubyte *img, int w, int h) {
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      GLubyte *p = img + ((size_t)y * w + x) * 4;
      uint32_t c = cols[x % 3];
      p[0] = (GLubyte)(c >> 16), p[1] = (GLubyte)(c >> 8), p[2] = (GLubyte)c, p[3] = 255;
    }
}

/* Draws a quad over the full viewport with s and t from 0 to hi. */
static void quad(GLfloat hi) {
  glBegin(GL_QUADS);
  glTexCoord3f(0, 0, 0.5f);
  glVertex2f(-1, -1);
  glTexCoord3f(hi, 0, 0.5f);
  glVertex2f(1, -1);
  glTexCoord3f(hi, hi, 0.5f);
  glVertex2f(1, 1);
  glTexCoord3f(0, hi, 0.5f);
  glVertex2f(-1, 1);
  glEnd();
}

/* Sets the filters and the wrap modes of the bound texture of target. */
static void params(GLenum target, GLenum min, GLenum mag, GLenum wrap) {
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, min);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, mag);
  glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
  glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
  glTexParameteri(target, GL_TEXTURE_WRAP_R, wrap);
}

/* Gives the x of the middle pixel of column k of n columns over the
 * viewport. */
static int column(int k, int n) { return (int)(((double)k + 0.5) * W / n); }

/* A 3 x 5 texture with the nearest filter, and the wrap modes. */
static void test_2d(void) {
  GLubyte img[3 * 5 * 4];
  GLint v = 0;
  int k;
  reset();
  fill(img, 3, 5);
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 3, 5, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage2D of 3 x 5", glGetError() == GL_NO_ERROR);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &v);
  check("GL_TEXTURE_WIDTH of 3", v == 3);
  params(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_REPEAT);
  quad(1);
  dump("2d");
  for (k = 0; k < 3; k++) expect("3 x 5: a column", column(k, 3), H / 2, cols[k], 0);

  /* GL_REPEAT: 2 copies, 6 columns. */
  quad(2);
  dump("repeat");
  for (k = 0; k < 6; k++) expect("GL_REPEAT of 3 texels", column(k, 6), H / 2, cols[k % 3], 0);

  /* GL_MIRRORED_REPEAT: the second copy is reversed. */
  params(GL_TEXTURE_2D, GL_NEAREST, GL_NEAREST, GL_MIRRORED_REPEAT);
  quad(2);
  dump("mirror");
  for (k = 0; k < 6; k++)
    expect("GL_MIRRORED_REPEAT of 3 texels", column(k, 6), H / 2, cols[k < 3 ? k : 5 - k], 0);

  /* The linear filter with GL_REPEAT mixes the first and the last
   * column at s = 0. */
  params(GL_TEXTURE_2D, GL_LINEAR, GL_LINEAR, GL_REPEAT);
  quad(1);
  {
    uint32_t p = at(0, H / 2);
    check("GL_REPEAT with the linear filter mixes the last column", (p & 0xFF) > 0x40 && (p >> 16) > 0x40);
  }
  glDisable(GL_TEXTURE_2D);
}

/* A 6 x 6 texture with a generated mipmap of 6 x 6, 3 x 3 and 1 x 1. */
static void test_mipmap(void) {
  GLubyte img[6 * 6 * 4];
  GLint v = 0;
  reset();
  fill(img, 6, 6);
  glEnable(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 6, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &v);
  check("level 1 of 6 x 6 is 3 wide", v == 3);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 2, GL_TEXTURE_WIDTH, &v);
  check("level 2 of 6 x 6 is 1 wide", v == 1);
  params(GL_TEXTURE_2D, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_REPEAT);
  /* Minified 3 times: level 1 or 2. The texture is complete, so the
   * pixels are not white. */
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glTexCoord2f(32, 0);
  glVertex2f(1, -1);
  glTexCoord2f(32, 32);
  glVertex2f(1, 1);
  glTexCoord2f(0, 32);
  glVertex2f(-1, 1);
  glEnd();
  dump("mipmap");
  check("a mipmap of 6 x 6 is complete", at(W / 2, H / 2) != 0xFFFFFF);
  glDisable(GL_TEXTURE_2D);
}

/* A 3 x 3 x 3 3D texture. */
static void test_3d(void) {
  GLubyte img[3 * 3 * 3 * 4];
  int k;
  reset();
  fill(img, 3, 9);
  glEnable(GL_TEXTURE_3D);
  glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA, 3, 3, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage3D of 3 x 3 x 3", glGetError() == GL_NO_ERROR);
  params(GL_TEXTURE_3D, GL_NEAREST, GL_NEAREST, GL_REPEAT);
  quad(2);
  dump("3d");
  for (k = 0; k < 6; k++) expect("3D GL_REPEAT of 3 texels", column(k, 6), H / 2, cols[k % 3], 0);
  glDisable(GL_TEXTURE_3D);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  check("GL_ARB_texture_non_power_of_two",
        strstr((const char *)glGetString(GL_EXTENSIONS), "GL_ARB_texture_non_power_of_two") != NULL);
  test_2d();
  test_mipmap();
  test_3d();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl npot\n");
  return 0;
}
