/* gl30.c - the tests of the OpenGL 3.0 features of softgl: vertex array
 * objects, buffer map ranges, half-float vertex attributes, conditional
 * rendering, the color mask and blending of each draw buffer,
 * glClearBuffer and glGetStringi.
 *
 *     gl30 [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The window color buffers 1 and 2 (sgl_set_color_buffers). */
static uint32_t extra[2][W * H];

/* Gives the pixel at x, y (from the bottom) of window color buffer
 * 1 + k, without alpha. */
static uint32_t extra_at(int k, int x, int y) { return extra[k][(H - 1 - y) * W + x] & 0xFFFFFF; }

/* Draws a quad that covers the window in the current color. */
static void full_quad(void) {
  glBegin(GL_QUADS);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
}

/* Tests vertex array objects: each object keeps its arrays and its
 * element buffer, object 0 keeps its own, and a deleted bound object
 * gives object 0 back. */
static void test_vao(void) {
  static const GLfloat left[8] = {-1, -1, 0, -1, 0, 1, -1, 1};
  static const GLfloat right[8] = {0, -1, 1, -1, 1, 1, 0, 1};
  static const GLubyte idx[4] = {0, 1, 2, 3};
  GLuint vao[2], buf[2];
  GLint v = -1;
  reset();
  glGenVertexArrays(2, vao);
  check("glIsVertexArray of a new object", glIsVertexArray(vao[0]));
  check("glIsVertexArray of 0", !glIsVertexArray(0));
  glGenBuffers(2, buf);
  /* Object 1: the left half, with an element buffer. */
  glBindVertexArray(vao[0]);
  glBindBuffer(GL_ARRAY_BUFFER, buf[0]);
  glBufferData(GL_ARRAY_BUFFER, sizeof left, left, GL_STATIC_DRAW);
  glVertexPointer(2, GL_FLOAT, 0, (const void *)0);
  glEnableClientState(GL_VERTEX_ARRAY);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buf[1]);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof idx, idx, GL_STATIC_DRAW);
  /* Object 0: the right half, from client memory. */
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  check("object 0 has no element buffer", (glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &v), v == 0));
  check("object 0 has the vertex array off", !glIsEnabled(GL_VERTEX_ARRAY));
  glVertexPointer(2, GL_FLOAT, 0, right);
  glEnableClientState(GL_VERTEX_ARRAY);
  /* Draw the left half in red from object 1. */
  glBindVertexArray(vao[0]);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &v);
  check("GL_VERTEX_ARRAY_BINDING", v == (GLint)vao[0]);
  glColor3f(1, 0, 0);
  glDrawElements(GL_QUADS, 4, GL_UNSIGNED_BYTE, (const void *)0);
  /* Draw the right half in green from object 0. */
  glBindVertexArray(0);
  glColor3f(0, 1, 0);
  glDrawArrays(GL_QUADS, 0, 4);
  dump("vao");
  expect("object 1 draws the left half", 16, 32, 0xFF0000, 0);
  expect("object 0 draws the right half", 48, 32, 0x00FF00, 0);
  /* Object 2 has the initial state. */
  glBindVertexArray(vao[1]);
  check("a new object has the vertex array off", !glIsEnabled(GL_VERTEX_ARRAY));
  glGetIntegerv(GL_VERTEX_ARRAY_SIZE, &v);
  check("a new object has the initial size", v == 4);
  /* Deleting the bound object binds object 0. */
  glDeleteVertexArrays(1, &vao[1]);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &v);
  check("deleting the bound object binds 0", v == 0);
  check("object 0 keeps its array", glIsEnabled(GL_VERTEX_ARRAY));
  glBindVertexArray(vao[1]);
  check("a deleted name cannot be bound", glGetError() == GL_INVALID_OPERATION);
  glBindVertexArray(12345);
  check("a name that glGenVertexArrays did not give cannot be bound", glGetError() == GL_INVALID_OPERATION);
  /* The buffers live while the object holds them. */
  glDeleteBuffers(2, buf);
  glBindVertexArray(vao[0]);
  glColor3f(0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glDrawElements(GL_QUADS, 4, GL_UNSIGNED_BYTE, (const void *)0);
  expect("an object keeps a deleted buffer of another binding", 16, 32, 0x0000FF, 0);
  glDeleteVertexArrays(1, &vao[0]);
  glDisableClientState(GL_VERTEX_ARRAY);
  check("no error after the vertex array objects", glGetError() == GL_NO_ERROR);
}

/* Tests glMapBufferRange and glFlushMappedBufferRange. */
static void test_map_range(void) {
  static const GLubyte data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  GLubyte back[8];
  GLubyte *p;
  GLint v = 0;
  void *ptr = NULL;
  GLuint buf;
  glGenBuffers(1, &buf);
  glBindBuffer(GL_ARRAY_BUFFER, buf);
  glBufferData(GL_ARRAY_BUFFER, sizeof data, data, GL_STATIC_DRAW);
  p = (GLubyte *)glMapBufferRange(GL_ARRAY_BUFFER, 2, 4, GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT);
  check("glMapBufferRange gives an address", p != NULL);
  if (p) {
    check("the map starts at the offset", p[0] == 3);
    p[0] = 30;
    p[3] = 60;
  }
  glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_MAP_OFFSET, &v);
  check("GL_BUFFER_MAP_OFFSET", v == 2);
  glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_MAP_LENGTH, &v);
  check("GL_BUFFER_MAP_LENGTH", v == 4);
  glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_ACCESS_FLAGS, &v);
  check("GL_BUFFER_ACCESS_FLAGS", v == (GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT));
  glGetBufferPointerv(GL_ARRAY_BUFFER, GL_BUFFER_MAP_POINTER, &ptr);
  check("GL_BUFFER_MAP_POINTER is the address of the range", ptr == (void *)p);
  glFlushMappedBufferRange(GL_ARRAY_BUFFER, 0, 4);
  check("glFlushMappedBufferRange in the range", glGetError() == GL_NO_ERROR);
  glFlushMappedBufferRange(GL_ARRAY_BUFFER, 2, 4);
  check("glFlushMappedBufferRange past the range", glGetError() == GL_INVALID_VALUE);
  check("glUnmapBuffer", glUnmapBuffer(GL_ARRAY_BUFFER) == GL_TRUE);
  glGetBufferSubData(GL_ARRAY_BUFFER, 0, sizeof back, back);
  check("the writes to the map are in the buffer", back[2] == 30 && back[5] == 60 && back[1] == 2 && back[6] == 7);
  /* The errors. */
  glMapBufferRange(GL_ARRAY_BUFFER, 4, 8, GL_MAP_READ_BIT);
  check("a range past the end", glGetError() == GL_INVALID_VALUE);
  glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
  check("a read that invalidates", glGetError() == GL_INVALID_OPERATION);
  glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_INVALIDATE_RANGE_BIT);
  check("no read and no write", glGetError() == GL_INVALID_OPERATION);
  glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT);
  glFlushMappedBufferRange(GL_ARRAY_BUFFER, 0, 4);
  check("a flush without GL_MAP_FLUSH_EXPLICIT_BIT", glGetError() == GL_INVALID_OPERATION);
  glMapBufferRange(GL_ARRAY_BUFFER, 0, 4, GL_MAP_READ_BIT);
  check("a map of a mapped buffer", glGetError() == GL_INVALID_OPERATION);
  glUnmapBuffer(GL_ARRAY_BUFFER);
  /* glMapBuffer maps all of the buffer. */
  glMapBuffer(GL_ARRAY_BUFFER, GL_READ_ONLY);
  glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_MAP_LENGTH, &v);
  check("glMapBuffer maps all of the buffer", v == 8);
  glUnmapBuffer(GL_ARRAY_BUFFER);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glDeleteBuffers(1, &buf);
  check("no error after the map ranges", glGetError() == GL_NO_ERROR);
}

/* Tests half-float vertex arrays (GL_ARB_half_float_vertex). */
static void test_half_float(void) {
  /* -1, -1, 1, -1, 1, 1, -1, 1 as 16-bit floats; 0.5 and 1. */
  static const GLhalf quad[8] = {0xBC00, 0xBC00, 0x3C00, 0xBC00, 0x3C00, 0x3C00, 0xBC00, 0x3C00};
  static const GLhalf color[3] = {0x3800, 0x3C00, 0x0000};
  GLfloat v[4];
  reset();
  glVertexPointer(2, GL_HALF_FLOAT, 0, quad);
  glEnableClientState(GL_VERTEX_ARRAY);
  glColor3f(1, 1, 1);
  glDrawArrays(GL_QUADS, 0, 4);
  glDisableClientState(GL_VERTEX_ARRAY);
  dump("half");
  expect("a half-float vertex array", 32, 32, 0xFFFFFF, 0);
  check("a half-float vertex array covers the corner", at(1, 62) == 0xFFFFFF);
  glVertexAttribPointer(3, 3, GL_HALF_FLOAT, GL_FALSE, 0, color);
  glEnableVertexAttribArray(3);
  glArrayElement(0);
  glDisableVertexAttribArray(3);
  glGetVertexAttribfv(3, GL_CURRENT_VERTEX_ATTRIB, v);
  check("a half-float attribute", v[0] == 0.5f && v[1] == 1.0f && v[2] == 0.0f);
  glIndexPointer(GL_HALF_FLOAT, 0, quad);
  check("no half-float index array", glGetError() == GL_INVALID_ENUM);
  check("no error after the half floats", glGetError() == GL_NO_ERROR);
}

/* Tests conditional rendering: a query that counted no samples
 * discards the draws and the clears, one that counted samples does
 * not. */
static void test_conditional(void) {
  GLuint q[2];
  reset();
  glGenQueries(2, q);
  /* Query 1 counts nothing: the quad is behind the scissor box. */
  glEnable(GL_SCISSOR_TEST);
  glScissor(0, 0, 0, 0);
  glBeginQuery(GL_SAMPLES_PASSED, q[0]);
  full_quad();
  glEndQuery(GL_SAMPLES_PASSED);
  glDisable(GL_SCISSOR_TEST);
  /* Query 2 counts the quad. */
  glBeginQuery(GL_SAMPLES_PASSED, q[1]);
  glColor3f(0, 0, 1);
  full_quad();
  glEndQuery(GL_SAMPLES_PASSED);
  glBeginConditionalRender(q[0], GL_QUERY_WAIT);
  glColor3f(1, 0, 0);
  full_quad();
  glClearColor(1, 1, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glEndConditionalRender();
  expect("a query of no samples discards the draws and the clears", 32, 32, 0x0000FF, 0);
  glBeginConditionalRender(q[1], GL_QUERY_NO_WAIT);
  glColor3f(0, 1, 0);
  full_quad();
  glEndConditionalRender();
  dump("conditional");
  expect("a query of samples draws", 32, 32, 0x00FF00, 0);
  /* The errors. */
  glBeginConditionalRender(999, GL_QUERY_WAIT);
  check("an unknown query", glGetError() == GL_INVALID_VALUE);
  glBeginConditionalRender(q[0], GL_RGBA);
  check("an unknown mode", glGetError() == GL_INVALID_ENUM);
  glEndConditionalRender();
  check("an end without a begin", glGetError() == GL_INVALID_OPERATION);
  glBeginQuery(GL_SAMPLES_PASSED, q[0]);
  glBeginConditionalRender(q[0], GL_QUERY_WAIT);
  check("the active query", glGetError() == GL_INVALID_OPERATION);
  glEndQuery(GL_SAMPLES_PASSED);
  /* A display list records the commands. */
  {
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBeginConditionalRender(q[0], GL_QUERY_WAIT);
    glColor3f(1, 0, 1);
    full_quad();
    glEndConditionalRender();
    glEndList();
    /* q[0] has no samples again: the quad above was in no scissor box,
     * but the query counted it. Make it count nothing. */
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 0, 0);
    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    full_quad();
    glEndQuery(GL_SAMPLES_PASSED);
    glDisable(GL_SCISSOR_TEST);
    glCallList(list);
    expect("a display list keeps the conditional rendering", 32, 32, 0x00FF00, 0);
    glDeleteLists(list, 1);
  }
  glDeleteQueries(2, q);
  check("no error after the conditional rendering", glGetError() == GL_NO_ERROR);
}

/* Tests the color mask and blending of each draw buffer, and
 * glClearBuffer, with the window color buffers 0 to 2. */
static void test_draw_buffers(sgl_context *ctx) {
  void *mem[2] = {extra[0], extra[1]};
  long rows[2] = {W, W};
  GLboolean m[4];
  GLint v[4];
  const GLfloat red[4] = {1, 0, 0, 1}, half_blue[4] = {0, 0, 0.5f, 1};
  const GLint ones[4] = {0, 1, 0, 1};
  reset();
  glGetIntegerv(GL_MAX_DRAW_BUFFERS, v);
  if (v[0] < 3) return; /* a build with fewer draw buffers */
  check("two window color buffers", sgl_set_color_buffers(ctx, 2, mem, rows));
  /* glClearBuffer of each color buffer. */
  glClearBufferfv(GL_COLOR, 0, red);
  glClearBufferfv(GL_COLOR, 1, half_blue);
  glClearBufferiv(GL_COLOR, 2, ones);
  expect("glClearBufferfv of buffer 0", 8, 8, 0xFF0000, 0);
  check("glClearBufferfv of buffer 1", extra_at(0, 8, 8) == 0x000080);
  check("glClearBufferiv of buffer 2", extra_at(1, 8, 8) == 0x00FF00);
  /* The mask of buffer 1 keeps red and blue; buffer 2 blends. */
  glColorMaski(1, GL_FALSE, GL_TRUE, GL_FALSE, GL_TRUE);
  glEnablei(GL_BLEND, 2);
  glBlendFunc(GL_ONE, GL_ONE);
  glGetBooleani_v(GL_COLOR_WRITEMASK, 1, m);
  check("glGetBooleani_v of the mask of buffer 1", !m[0] && m[1] && !m[2] && m[3]);
  glGetIntegeri_v(GL_COLOR_WRITEMASK, 0, v);
  check("glGetIntegeri_v of the mask of buffer 0", v[0] && v[1] && v[2] && v[3]);
  check("glIsEnabledi of buffer 2", glIsEnabledi(GL_BLEND, 2));
  check("glIsEnabledi of buffer 0", !glIsEnabledi(GL_BLEND, 0));
  check("glIsEnabled is that of buffer 0", !glIsEnabled(GL_BLEND));
  glColor3f(0, 0.5f, 1);
  full_quad();
  dump("drawbuffers");
  expect("buffer 0 has no mask and no blending", 8, 8, 0x0080FF, 1);
  check("buffer 1 keeps red and blue", (extra_at(0, 8, 8) & 0xFFFFFF) == 0x008080 ||
                                           (extra_at(0, 8, 8) & 0xFFFFFF) == 0x007F80);
  check("buffer 2 blends", extra_at(1, 8, 8) == 0x00FFFF);
  /* glColorMask and glEnable are for all the buffers. */
  glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
  glGetBooleani_v(GL_COLOR_WRITEMASK, 2, m);
  check("glColorMask sets the mask of buffer 2", m[0] && !m[1] && m[2] && m[3]);
  glEnable(GL_BLEND);
  check("glEnable(GL_BLEND) is for buffer 1", glIsEnabledi(GL_BLEND, 1));
  glDisable(GL_BLEND);
  check("glDisable(GL_BLEND) is for buffer 2", !glIsEnabledi(GL_BLEND, 2));
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  /* glPushAttrib keeps the masks of the buffers. */
  glPushAttrib(GL_COLOR_BUFFER_BIT);
  glColorMaski(2, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glEnablei(GL_BLEND, 1);
  glPopAttrib();
  glGetBooleani_v(GL_COLOR_WRITEMASK, 2, m);
  check("glPopAttrib gives the mask of buffer 2 back", m[0] && m[1] && m[2] && m[3]);
  check("glPopAttrib gives the blending of buffer 1 back", !glIsEnabledi(GL_BLEND, 1));
  /* The mask applies to glClearBuffer. */
  glColorMaski(2, GL_TRUE, GL_FALSE, GL_TRUE, GL_TRUE);
  glClearBufferfv(GL_COLOR, 2, red);
  check("glClearBuffer obeys the mask of the buffer", extra_at(1, 8, 8) == 0xFF00FF ||
                                                          extra_at(1, 8, 8) == 0xFFFF00);
  glColorMaski(2, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  /* The errors. */
  glGetIntegerv(GL_MAX_DRAW_BUFFERS, v);
  glColorMaski((GLuint)v[0], GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  check("glColorMaski past the last buffer", glGetError() == GL_INVALID_VALUE);
  glEnablei(GL_DEPTH_TEST, 0);
  check("glEnablei of a capability without an index", glGetError() == GL_INVALID_ENUM);
  glClearBufferfv(GL_STENCIL, 0, red);
  check("glClearBufferfv of the stencil buffer", glGetError() == GL_INVALID_ENUM);
  glClearBufferfv(GL_DEPTH, 1, red);
  check("glClearBufferfv of depth buffer 1", glGetError() == GL_INVALID_VALUE);
  sgl_set_color_buffers(ctx, 0, NULL, NULL);
  check("no error after the draw buffers", glGetError() == GL_NO_ERROR);
}

/* Tests glClearBuffer of the depth and the stencil buffers. */
static void test_clear_depth_stencil(void) {
  GLfloat d = 0.0f;
  GLint s = 0;
  const GLfloat quarter = 0.25f;
  const GLint seven = 7;
  reset();
  glClearBufferfv(GL_DEPTH, 0, &quarter);
  glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
  check("glClearBufferfv of the depth buffer", d > 0.249f && d < 0.251f);
  glClearBufferiv(GL_STENCIL, 0, &seven);
  glReadPixels(4, 4, 1, 1, GL_STENCIL_INDEX, GL_INT, &s);
  check("glClearBufferiv of the stencil buffer", s == 7);
  glClearBufferfi(GL_DEPTH_STENCIL, 0, 0.75f, 3);
  glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
  glReadPixels(4, 4, 1, 1, GL_STENCIL_INDEX, GL_INT, &s);
  check("glClearBufferfi of the depth and the stencil buffers", d > 0.749f && d < 0.751f && s == 3);
  check("no error after the depth and stencil clears", glGetError() == GL_NO_ERROR);
}

/* Tests glGetStringi and the version numbers. */
static void test_strings(void) {
  const char *ext = (const char *)glGetString(GL_EXTENSIONS);
  GLint n = 0, i, found = 0, total = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &n);
  check("GL_NUM_EXTENSIONS", n > 50);
  for (i = 0; i < n; i++) {
    const char *name = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
    if (!name || !*name || strchr(name, ' ')) break;
    if (!strcmp(name, "GL_ARB_vertex_array_object")) found = 1;
    total += (int)strlen(name) + 1;
  }
  check("each glGetStringi is a name", i == n);
  check("glGetStringi gives GL_ARB_vertex_array_object", found);
  check("the names of glGetStringi are the extension string", ext && total == (int)strlen(ext) + 1);
  glGetStringi(GL_EXTENSIONS, (GLuint)n);
  check("glGetStringi past the last name", glGetError() == GL_INVALID_VALUE);
  glGetStringi(GL_VENDOR, 0);
  check("glGetStringi of the vendor", glGetError() == GL_INVALID_ENUM);
  check("GL_EXT_draw_buffers2 is in the extension string", strstr(ext, "GL_EXT_draw_buffers2") != NULL);
  check("GL_NV_conditional_render is in the extension string", strstr(ext, "GL_NV_conditional_render") != NULL);
  check("glBeginConditionalRenderNV has an address",
        sgl_get_proc("glBeginConditionalRenderNV") != NULL);
  check("glMapBufferRange has an address", sgl_get_proc("glMapBufferRange") != NULL);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_vao();
  test_map_range();
  test_half_float();
  test_conditional();
  test_draw_buffers(ctx);
  test_clear_depth_stencil();
  test_strings();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl gl30\n");
  return 0;
}
