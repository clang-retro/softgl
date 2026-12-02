/* aniso.c - the tests of the anisotropic filter in softgl
 * (GL_EXT_texture_filter_anisotropic).
 *
 *     aniso [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

#define TS 64 /* the size of the texture */

/* Draws a quad that is W pixels wide and 4 pixels high with all of the
 * texture: the texture is minified 16 times along t only. */
static void flat_quad(void) {
  GLfloat top = -1.0f + 8.0f / (GLfloat)H;
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glTexCoord2f(1, 0);
  glVertex2f(1, -1);
  glTexCoord2f(1, 1);
  glVertex2f(1, top);
  glTexCoord2f(0, 1);
  glVertex2f(-1, top);
  glEnd();
}

/* Gives the difference between the brightest and the darkest green in
 * row y. */
static int contrast(int y) {
  int x, lo = 255, hi = 0;
  for (x = 0; x < W; x++) {
    int g = (int)((at(x, y) >> 8) & 0xFF);
    if (g < lo) lo = g;
    if (g > hi) hi = g;
  }
  return hi - lo;
}

/* Runs the tests. */
int main(int argc, char **argv) {
  static GLubyte img[TS * TS * 4];
  sgl_context *ctx;
  GLfloat v = 0;
  int x, y, plain, aniso;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  check("GL_EXT_texture_filter_anisotropic",
        strstr((const char *)glGetString(GL_EXTENSIONS), "GL_EXT_texture_filter_anisotropic") != NULL);
  glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &v);
  check("GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT", v >= 2.0f);

  /* Stripes of 2 texels along s: they are gray at level 2 and more. */
  for (y = 0; y < TS; y++)
    for (x = 0; x < TS; x++) {
      GLubyte g = (x / 2) & 1 ? 255 : 0;
      GLubyte *p = img + ((size_t)y * TS + x) * 4;
      p[0] = 0, p[1] = g, p[2] = 0, p[3] = 255;
    }
  reset();
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TS, TS, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

  glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &v);
  check("GL_TEXTURE_MAX_ANISOTROPY_EXT is 1 at first", v == 1.0f);
  glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 0.5f);
  check("GL_TEXTURE_MAX_ANISOTROPY_EXT below 1 is an error", glGetError() == GL_INVALID_VALUE);

  flat_quad();
  dump("plain");
  plain = contrast(1);

  glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 16.0f);
  glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &v);
  check("GL_TEXTURE_MAX_ANISOTROPY_EXT", v == 16.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  flat_quad();
  dump("aniso");
  aniso = contrast(1);
  if (plain > 0x40) {
    printf("FAIL without the anisotropic filter, the stripes stay (contrast %d)\n", plain);
    failures++;
  }
  if (aniso < 0xC0) {
    printf("FAIL with the anisotropic filter, the stripes are lost (contrast %d)\n", aniso);
    failures++;
  }

  /* A square footprint does not use more than one sample. */
  glClear(GL_COLOR_BUFFER_BIT);
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glTexCoord2f(1, 0);
  glVertex2f(1, -1);
  glTexCoord2f(1, 1);
  glVertex2f(1, 1);
  glTexCoord2f(0, 1);
  glVertex2f(-1, 1);
  glEnd();
  check("a square footprint keeps the stripes", contrast(H / 2) > 0xC0);
  expect("a square footprint: a green stripe", 2, H / 2, 0x00FF00, 8);
  glDisable(GL_TEXTURE_2D);
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl aniso\n");
  return 0;
}
