/* gl20.c - the tests of the OpenGL 2.0 functions in softgl that are not
 * of GLSL: the separate blend equations, glDrawBuffers and the core
 * names of the generic vertex attributes.
 *
 *     gl20 [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Gives the integer state pname. */
static GLint get_int(GLenum pname) {
  GLint v = -1;
  glGetIntegerv(pname, &v);
  return v;
}

/* Fills the window with the color r, g, b, a in a window projection. */
static void fill(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  glColor4f(r, g, b, a);
  glRectf(0, 0, W, H);
  glFinish();
}

/* glBlendEquationSeparate: the color and alpha have their own
 * equations. */
static void test_blend_equation(void) {
  uint32_t px;
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  check("blend equation: initial rgb", get_int(GL_BLEND_EQUATION_RGB) == GL_FUNC_ADD);
  check("blend equation: initial alpha", get_int(GL_BLEND_EQUATION_ALPHA) == GL_FUNC_ADD);
  glBlendEquationSeparate(GL_FUNC_ADD, GL_MAX);
  check("blend equation: rgb", get_int(GL_BLEND_EQUATION_RGB) == GL_FUNC_ADD);
  check("blend equation: alpha", get_int(GL_BLEND_EQUATION_ALPHA) == GL_MAX);
  glBlendEquationSeparate(GL_FUNC_ADD, 0x1234);
  check("blend equation: bad enum", glGetError() == GL_INVALID_ENUM);
  /* The destination is (0.25, 0, 0, 0.75); the source is (0.5, 0, 0,
   * 0.25) with the factors 1 and 1: the color adds to 0.75 and alpha is
   * the larger, 0.75. */
  fill(0.25f, 0, 0, 0.75f);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  fill(0.5f, 0, 0, 0.25f);
  px = pixels[(H - 1 - 32) * W + 32];
  dump("blend");
  expect("blend equation: color added", 32, 32, 0xBF0000, 1);
  check("blend equation: alpha max", (px >> 24) >= 190 && (px >> 24) <= 192);
  /* glBlendEquation sets the two. */
  glBlendEquation(GL_FUNC_SUBTRACT);
  check("blend equation: both", get_int(GL_BLEND_EQUATION_ALPHA) == GL_FUNC_SUBTRACT);
  /* glPushAttrib keeps the alpha equation. */
  glBlendEquationSeparate(GL_FUNC_ADD, GL_MIN);
  glPushAttrib(GL_COLOR_BUFFER_BIT);
  glBlendEquation(GL_FUNC_ADD);
  glPopAttrib();
  check("blend equation: pop", get_int(GL_BLEND_EQUATION_ALPHA) == GL_MIN);
  glBlendEquation(GL_FUNC_ADD);
  glDisable(GL_BLEND);
}

/* glDrawBuffers on the window: one buffer. tests/fbo.c tests more than
 * one buffer in a framebuffer object. */
static void test_draw_buffers(void) {
  GLenum two[2] = {GL_BACK_LEFT, GL_FRONT_LEFT}, back = GL_BACK_LEFT, none = GL_NONE, both = GL_BACK;
  GLenum five[5] = {GL_BACK_LEFT, GL_NONE, GL_NONE, GL_NONE, GL_NONE};
  check("draw buffers: max", get_int(GL_MAX_DRAW_BUFFERS) == 4);
  glDrawBuffers(1, &back);
  check("draw buffers: back left", get_int(GL_DRAW_BUFFER0) == GL_BACK_LEFT);
  check("draw buffers: buffer 1", get_int(GL_DRAW_BUFFER1) == GL_NONE);
  glDrawBuffers(5, five);
  check("draw buffers: too many", glGetError() == GL_INVALID_VALUE);
  glDrawBuffers(2, two);
  check("draw buffers: the window has one buffer", glGetError() == GL_INVALID_OPERATION);
  glDrawBuffers(1, &both);
  check("draw buffers: two buffers in one", glGetError() == GL_INVALID_OPERATION);
  glDrawBuffers(1, &none);
  check("draw buffers: none", get_int(GL_DRAW_BUFFER) == GL_NONE);
  /* In a display list. */
  {
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glDrawBuffers(1, &back);
    glEndList();
    check("draw buffers: compiled", get_int(GL_DRAW_BUFFER0) == GL_NONE);
    glCallList(list);
    check("draw buffers: list", get_int(GL_DRAW_BUFFER0) == GL_BACK_LEFT);
    glDeleteLists(list, 1);
  }
  glDrawBuffer(GL_BACK);
}

/* The core names of the generic vertex attributes. */
static void test_attribs(void) {
  GLfloat v[4] = {0, 0, 0, 0};
  GLint i = 0;
  check("attribs: max", get_int(GL_MAX_VERTEX_ATTRIBS) >= 16);
  glVertexAttrib4f(3, 1, 2, 3, 4);
  glGetVertexAttribfv(3, GL_CURRENT_VERTEX_ATTRIB, v);
  check("attribs: current", v[0] == 1 && v[1] == 2 && v[2] == 3 && v[3] == 4);
  glVertexAttrib2f(3, 5, 6);
  glGetVertexAttribfv(3, GL_CURRENT_VERTEX_ATTRIB, v);
  check("attribs: 2f", v[0] == 5 && v[1] == 6 && v[2] == 0 && v[3] == 1);
  glEnableVertexAttribArray(5);
  glGetVertexAttribiv(5, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &i);
  check("attribs: enabled", i == GL_TRUE);
  glDisableVertexAttribArray(5);
  glGetVertexAttribiv(5, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &i);
  check("attribs: disabled", i == GL_FALSE);
  check("attribs: proc", sgl_get_proc("glVertexAttrib4Nub") != NULL && sgl_get_proc("glDrawBuffersARB") != NULL &&
                             sgl_get_proc("glBlendEquationSeparateEXT") != NULL);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_EXT_blend_equation_separate", ext && strstr(ext, "GL_EXT_blend_equation_separate ") != NULL);
  check("GL_ARB_draw_buffers", ext && strstr(ext, "GL_ARB_draw_buffers ") != NULL);
  test_blend_equation();
  test_draw_buffers();
  test_attribs();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl gl20\n");
  return 0;
}
