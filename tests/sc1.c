/* sc1.c - the tests of the OpenGL SC 1.0 (safety critical) context and
 * header of softgl: the strings, glBegin and glEnd, the float functions,
 * display lists, glBitmap and paletted textures (GL_EXT_paletted_texture).
 *
 * This test uses only the header <GLSC/gl.h>, thus it also shows that
 * the header is complete.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GLSC/gl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "softgl.h"

#define W 32
#define H 32

static uint32_t pixels[W * H];
static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

/* Gives the RGB value of the pixel at x, y (y up). */
static uint32_t at(int x, int y) { return pixels[(H - 1 - y) * W + x] & 0xFFFFFF; }

/* Tests the strings of an OpenGL SC 1.0 context. */
static void test_strings(void) {
  const char *v = (const char *)glGetString(GL_VERSION);
  const char *e = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_VERSION is OpenGL SC 1.0", v && strncmp(v, "OpenGL SC 1.0", 13) == 0);
  check("GL_EXTENSIONS has GL_EXT_paletted_texture", e && strstr(e, "GL_EXT_paletted_texture") != NULL);
  check("no error after the strings", glGetError() == GL_NO_ERROR);
}

/* Tests glOrthof, a display list with glBegin and glEnd, and glBitmap. */
static void test_list_bitmap(void) {
  static const GLubyte bits[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  GLuint list = glGenLists(1);
  glViewport(0, 0, W, H);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrthof(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glNewList(list, GL_COMPILE);
  glBegin(GL_TRIANGLE_STRIP);
  glVertex2f(0, 0);
  glVertex2f(16, 0);
  glVertex2f(0, 16);
  glVertex2f(16, 16);
  glEnd();
  glEndList();
  glColor4f(0, 1, 0, 1);
  glListBase(list);
  glCallLists(1, GL_UNSIGNED_BYTE, "\0");
  check("the display list draws", at(8, 8) == 0x00FF00);
  glColor4ub(255, 0, 0, 255);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glRasterPos3f(20, 20, 0);
  glBitmap(8, 8, 0, 0, 0, 0, bits);
  check("glBitmap draws", at(24, 24) == 0xFF0000);
  check("no error after the list and the bitmap", glGetError() == GL_NO_ERROR);
}

/* Tests a GL_COLOR_INDEX8_EXT texture with a color table of 2 colors. */
static void test_palette(void) {
  static const GLubyte table[8] = {0, 0, 255, 255, 255, 255, 0, 255};
  static const GLubyte idx[4] = {0, 1, 1, 0};
  GLuint tex;
  GLint width = 0;
  glClear(GL_COLOR_BUFFER_BIT);
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glColorTableEXT(GL_TEXTURE_2D, GL_RGBA, 2, GL_RGBA, GL_UNSIGNED_BYTE, table);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_COLOR_INDEX8_EXT, 2, 2, 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, idx);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glGetColorTableParameterivEXT(GL_TEXTURE_2D, GL_COLOR_TABLE_WIDTH_EXT, &width);
  check("the color table width", width == 2);
  glEnable(GL_TEXTURE_2D);
  glColor4f(1, 1, 1, 1);
  glBegin(GL_TRIANGLE_STRIP);
  glMultiTexCoord2f(GL_TEXTURE0, 0, 0);
  glVertex2f(0, 0);
  glMultiTexCoord2f(GL_TEXTURE0, 1, 0);
  glVertex2f(W, 0);
  glMultiTexCoord2f(GL_TEXTURE0, 0, 1);
  glVertex2f(0, H);
  glMultiTexCoord2f(GL_TEXTURE0, 1, 1);
  glVertex2f(W, H);
  glEnd();
  glDisable(GL_TEXTURE_2D);
  check("palette entry 0", at(8, 8) == 0x0000FF);
  check("palette entry 1", at(24, 8) == 0xFFFF00);
  check("no error after the paletted texture", glGetError() == GL_NO_ERROR);
}

/* Runs the tests on an OpenGL SC 1.0 context. */
int main(void) {
  sgl_context *ctx = sgl_create_sc_context(NULL, 1);
  check("no OpenGL SC 2.0 context yet", sgl_create_sc_context(NULL, 2) == NULL);
  if (!ctx || !sgl_set_buffer(ctx, W, H, pixels, W) || !sgl_make_current(ctx)) {
    printf("FAIL: no context\n");
    return 1;
  }
  test_strings();
  test_list_bitmap();
  test_palette();
  sgl_make_current(NULL);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl sc1\n");
  return 0;
}
