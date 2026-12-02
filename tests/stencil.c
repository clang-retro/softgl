/* stencil.c - the tests of two-sided stencil in softgl:
 * GL_EXT_stencil_two_side, GL_ATI_separate_stencil and the separate
 * stencil functions of OpenGL 2.0.
 *
 *     stencil [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Draws a quad from x0 to x1 over the full height: counterclockwise
 * (a front face) when ccw is 1, else clockwise (a back face). */
static void quad(GLfloat x0, GLfloat x1, int ccw) {
  glBegin(GL_QUADS);
  if (ccw) {
    glVertex2f(x0, -1);
    glVertex2f(x1, -1);
    glVertex2f(x1, 1);
    glVertex2f(x0, 1);
  } else {
    glVertex2f(x0, -1);
    glVertex2f(x0, 1);
    glVertex2f(x1, 1);
    glVertex2f(x1, -1);
  }
  glEnd();
}

/* Gives the stencil value at x, y. */
static GLubyte stencil_at(int x, int y) {
  GLubyte s = 0;
  glReadPixels(x, y, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
  return s;
}

/* Clears the stencil buffer and starts a stencil pass that does not
 * write color. */
static void start(void) {
  reset();
  glClearStencil(0);
  glClear(GL_STENCIL_BUFFER_BIT);
  glEnable(GL_STENCIL_TEST);
  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
}

/* Ends a stencil pass. */
static void finish(void) {
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDisable(GL_STENCIL_TEST);
  glDisable(GL_STENCIL_TEST_TWO_SIDE_EXT);
  glActiveStencilFaceEXT(GL_FRONT);
  glStencilFunc(GL_ALWAYS, 0, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}

/* GL_EXT_stencil_two_side: front faces increment, back faces decrement,
 * in one pass, as a shadow volume does. */
static void test_two_side(void) {
  GLint face = 0, func = 0;
  start();
  glEnable(GL_STENCIL_TEST_TWO_SIDE_EXT);
  glActiveStencilFaceEXT(GL_BACK);
  glStencilOp(GL_KEEP, GL_KEEP, GL_DECR_WRAP);
  glStencilFunc(GL_EQUAL, 0, 0xFF);
  glGetIntegerv(GL_ACTIVE_STENCIL_FACE_EXT, &face);
  glGetIntegerv(GL_STENCIL_FUNC, &func);
  check("active stencil face", face == GL_BACK);
  check("GL_STENCIL_FUNC of the back face", func == GL_EQUAL);
  glActiveStencilFaceEXT(GL_FRONT);
  glStencilOp(GL_KEEP, GL_KEEP, GL_INCR_WRAP);
  glStencilFunc(GL_ALWAYS, 0, 0xFF);
  glGetIntegerv(GL_STENCIL_FUNC, &func);
  check("GL_STENCIL_FUNC of the front face", func == GL_ALWAYS);
  quad(-1, 0, 1);
  quad(0, 1, 0);
  check("front face increments", stencil_at(10, 32) == 1);
  check("back face decrements", stencil_at(50, 32) == 255);
  /* The back function is GL_EQUAL 0: a second back face fails it. */
  quad(0, 1, 0);
  check("back face function", stencil_at(50, 32) == 255);
  /* With two-sided stencil off, the back faces use the front state. */
  glDisable(GL_STENCIL_TEST_TWO_SIDE_EXT);
  quad(0, 1, 0);
  check("two-side off uses the front state", stencil_at(50, 32) == 0);
  /* Draw red where the stencil value is 1: the left half. */
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  glColor3f(1, 0, 0);
  quad(-1, 1, 1);
  glColor3f(1, 1, 1);
  expect("red where the stencil is 1", 10, 32, 0xFF0000, 0);
  expect("black where the stencil is 0", 50, 32, 0x000000, 0);
  dump("two-side");
  finish();
}

/* GL_ATI_separate_stencil: the back state applies without an enable. */
static void test_ati(void) {
  GLint v = 0;
  start();
  glStencilOpSeparateATI(GL_FRONT, GL_KEEP, GL_KEEP, GL_REPLACE);
  glStencilOpSeparateATI(GL_BACK, GL_KEEP, GL_KEEP, GL_INVERT);
  glStencilFuncSeparateATI(GL_ALWAYS, GL_ALWAYS, 7, 0xFF);
  glGetIntegerv(GL_STENCIL_BACK_PASS_DEPTH_PASS_ATI, &v);
  check("GL_STENCIL_BACK_PASS_DEPTH_PASS_ATI", v == GL_INVERT);
  quad(-1, 0, 1);
  quad(0, 1, 0);
  check("ATI front face", stencil_at(10, 32) == 7);
  check("ATI back face", stencil_at(50, 32) == 255);
  /* glStencilOp sets the two faces again. */
  glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
  quad(0, 1, 0);
  check("glStencilOp sets the back face", stencil_at(50, 32) == 0);
  finish();
}

/* glStencilMaskSeparate and glPushAttrib of the back state. */
static void test_mask_and_attrib(void) {
  GLint v = 0;
  start();
  glPushAttrib(GL_STENCIL_BUFFER_BIT);
  glStencilMaskSeparate(GL_BACK, 0x0F);
  glStencilFuncSeparate(GL_BACK, GL_ALWAYS, 0xFF, 0xFF);
  glStencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_REPLACE);
  quad(0, 1, 0);
  check("back write mask", stencil_at(50, 32) == 0x0F);
  glPopAttrib();
  glGetIntegerv(GL_STENCIL_BACK_PASS_DEPTH_PASS, &v);
  check("glPopAttrib restores the back state", v == GL_KEEP);
  glStencilFuncSeparate(GL_BACK, GL_ALWAYS, 0xFF, 0xFF);
  glStencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_REPLACE);
  quad(0, 1, 0);
  check("glPopAttrib restores the back write mask", stencil_at(50, 32) == 0xFF);
  glStencilFuncSeparate(GL_LEFT, GL_ALWAYS, 0, 0);
  check("invalid face", glGetError() == GL_INVALID_ENUM);
  finish();
}

/* A display list records glActiveStencilFaceEXT. */
static void test_list(void) {
  GLuint list = glGenLists(1);
  GLint face = 0;
  glNewList(list, GL_COMPILE);
  glActiveStencilFaceEXT(GL_BACK);
  glEndList();
  glGetIntegerv(GL_ACTIVE_STENCIL_FACE_EXT, &face);
  check("glActiveStencilFaceEXT is not run while compiled", face == GL_FRONT);
  glCallList(list);
  glGetIntegerv(GL_ACTIVE_STENCIL_FACE_EXT, &face);
  check("glActiveStencilFaceEXT in a list", face == GL_BACK);
  glActiveStencilFaceEXT(GL_FRONT);
  glDeleteLists(list, 1);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  check("glActiveStencilFaceEXT", sgl_get_proc("glActiveStencilFaceEXT") != NULL);
  check("glStencilOpSeparateATI", sgl_get_proc("glStencilOpSeparateATI") != NULL);
  test_two_side();
  test_ati();
  test_mask_and_attrib();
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
  printf("PASS softgl stencil\n");
  return 0;
}
