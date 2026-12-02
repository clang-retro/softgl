/* rect.c - the tests of rectangle textures in softgl
 * (GL_ARB_texture_rectangle, GL_NV_texture_rectangle).
 *
 *     rect [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The colors of the columns of the test texture (0xRRGGBB). */
static const uint32_t cols[3] = {0xFF0000, 0x00FF00, 0x0000FF};

/* Draws a quad over the full viewport with s from 0 to sw and t from 0
 * to th. */
static void quad(GLfloat sw, GLfloat th) {
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glTexCoord2f(sw, 0);
  glVertex2f(1, -1);
  glTexCoord2f(sw, th);
  glVertex2f(1, 1);
  glTexCoord2f(0, th);
  glVertex2f(-1, 1);
  glEnd();
}

/* Runs the tests. */
int main(int argc, char **argv) {
  GLubyte img[3 * 5 * 4];
  sgl_context *ctx;
  GLuint name = 0;
  GLint v = 0;
  int x, y;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  check("GL_ARB_texture_rectangle",
        strstr((const char *)glGetString(GL_EXTENSIONS), "GL_ARB_texture_rectangle") != NULL);
  check("GL_NV_texture_rectangle",
        strstr((const char *)glGetString(GL_EXTENSIONS), "GL_NV_texture_rectangle") != NULL);
  glGetIntegerv(GL_MAX_RECTANGLE_TEXTURE_SIZE_ARB, &v);
  check("GL_MAX_RECTANGLE_TEXTURE_SIZE_ARB", v >= 64);

  for (y = 0; y < 5; y++)
    for (x = 0; x < 3; x++) {
      GLubyte *p = img + ((size_t)y * 3 + x) * 4;
      p[0] = (GLubyte)(cols[x] >> 16), p[1] = (GLubyte)(cols[x] >> 8), p[2] = (GLubyte)cols[x], p[3] = 255;
    }
  reset();
  glGenTextures(1, &name);
  glBindTexture(GL_TEXTURE_RECTANGLE_ARB, name);
  glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE_ARB, &v);
  check("GL_TEXTURE_BINDING_RECTANGLE_ARB", v == (GLint)name);
  glGetTexParameteriv(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_S, &v);
  check("the default wrap mode is GL_CLAMP_TO_EDGE", v == GL_CLAMP_TO_EDGE);
  glGetTexParameteriv(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, &v);
  check("the default min filter is GL_LINEAR", v == GL_LINEAR);
  glTexImage2D(GL_TEXTURE_RECTANGLE_ARB, 0, GL_RGBA, 3, 5, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage2D of a rectangle", glGetError() == GL_NO_ERROR);
  glTexImage2D(GL_TEXTURE_RECTANGLE_ARB, 1, GL_RGBA, 1, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("level 1 of a rectangle is an error", glGetError() == GL_INVALID_VALUE);
  glTexParameteri(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_S, GL_REPEAT);
  check("GL_REPEAT of a rectangle is an error", glGetError() == GL_INVALID_ENUM);
  glTexParameteri(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  check("a mipmap filter of a rectangle is an error", glGetError() == GL_INVALID_ENUM);

  glTexParameteri(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_RECTANGLE_ARB);
  check("glIsEnabled(GL_TEXTURE_RECTANGLE_ARB)", glIsEnabled(GL_TEXTURE_RECTANGLE_ARB));
  /* The coordinates are texels: s from 0 to 3 is all of the width. */
  quad(3, 5);
  dump("rect");
  for (x = 0; x < 3; x++) expect("a column of the rectangle", (int)((x + 0.5) * W / 3), H / 2, cols[x], 0);
  /* s from 0 to 6: the right half is the clamped edge. */
  quad(6, 5);
  expect("the edge is clamped", W - 2, H / 2, cols[2], 0);
  expect("the first column", 4, H / 2, cols[0], 0);

  /* The rectangle texture comes before the 2D texture. */
  glEnable(GL_TEXTURE_2D);
  quad(3, 5);
  expect("the rectangle texture comes before the 2D texture", 4, H / 2, cols[0], 0);
  glDisable(GL_TEXTURE_2D);

  /* glPushAttrib(GL_TEXTURE_BIT) keeps the binding. */
  glPushAttrib(GL_TEXTURE_BIT | GL_ENABLE_BIT);
  glBindTexture(GL_TEXTURE_RECTANGLE_ARB, 0);
  glDisable(GL_TEXTURE_RECTANGLE_ARB);
  glPopAttrib();
  glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE_ARB, &v);
  check("glPopAttrib gives back the rectangle binding", v == (GLint)name);
  check("glPopAttrib gives back the rectangle enable", glIsEnabled(GL_TEXTURE_RECTANGLE_ARB));
  glDisable(GL_TEXTURE_RECTANGLE_ARB);
  glDeleteTextures(1, &name);
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl rect\n");
  return 0;
}
