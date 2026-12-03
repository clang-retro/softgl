/* pbo.c - the tests of the pixel buffer objects of softgl
 * (GL_ARB_pixel_buffer_object): the bindings, the images that the pixel
 * commands read from a buffer or write to a buffer, the errors, the
 * display lists and the client attribute stack.
 *
 *     pbo [prefix]
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The offset of a pixel command into the bound buffer, as a pointer. */
#define OFFSET(n) ((void *)(uintptr_t)(n))

/* Records a failure named what when the error is not want. */
static void expect_error(const char *what, GLenum want) {
  GLenum e = glGetError();
  if (e != want) {
    printf("FAIL %s: error %04x, not %04x\n", what, e, want);
    failures++;
  }
  while (glGetError() != GL_NO_ERROR) {
  }
}

/* Records a failure named what when the integer value of pname is not
 * want. */
static void expect_int(const char *what, GLenum pname, GLint want) {
  GLint v = -1;
  glGetIntegerv(pname, &v);
  if (v != want) {
    printf("FAIL %s: %d, not %d\n", what, v, want);
    failures++;
  }
}

/* Fills n RGBA pixels at p with one color. */
static void fill(GLubyte *p, int n, GLubyte r, GLubyte g, GLubyte b) {
  int i;
  for (i = 0; i < n; i++) {
    p[i * 4] = r;
    p[i * 4 + 1] = g;
    p[i * 4 + 2] = b;
    p[i * 4 + 3] = 255;
  }
}

/* Draws 4 x 4 pixels of the bound unpack buffer (at offset off) at
 * window position x, y. */
static void draw_at(int x, int y, uintptr_t off) {
  glWindowPos2i(x, y);
  glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(off));
}

/* The bindings and the images from the unpack buffer. */
static void test_unpack(void) {
  GLuint buf, tex;
  GLubyte data[16 + 4 * 4 * 4], img[4 * 4 * 4];
  memset(data, 0, sizeof data);
  fill(data + 16, 16, 255, 0, 0);
  glGenBuffers(1, &buf);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf);
  expect_int("GL_PIXEL_UNPACK_BUFFER_BINDING_ARB", GL_PIXEL_UNPACK_BUFFER_BINDING_ARB, (GLint)buf);
  expect_int("no pack buffer", GL_PIXEL_PACK_BUFFER_BINDING_ARB, 0);
  glBufferData(GL_PIXEL_UNPACK_BUFFER_ARB, sizeof data, data, GL_STATIC_DRAW);

  /* glDrawPixels from the buffer. */
  reset();
  draw_at(10, 10, 16);
  dump("unpack");
  expect("glDrawPixels from the unpack buffer", 12, 12, 0xFF0000, 0);
  expect("glDrawPixels from the unpack buffer: outside", 20, 20, 0x000000, 0);

  /* glTexImage2D and glTexSubImage2D from the buffer. */
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(16));
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage2D from the unpack buffer", img[0] == 255 && img[1] == 0 && img[63] == 255);
  fill(data, 4, 0, 0, 255);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf);
  glBufferSubData(GL_PIXEL_UNPACK_BUFFER_ARB, 0, 16, data);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(0));
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexSubImage2D from the unpack buffer", img[(1 * 4 + 1) * 4 + 2] == 255 && img[0] == 255);

  /* The errors: an image past the end, a mapped buffer. */
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf);
  draw_at(0, 0, 32);
  expect_error("an image past the end of the buffer", GL_INVALID_OPERATION);
  glMapBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, GL_READ_ONLY);
  draw_at(0, 0, 0);
  expect_error("a mapped unpack buffer", GL_INVALID_OPERATION);
  glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER_ARB);

  /* glPolygonStipple and glPixelMapuiv from the buffer. */
  {
    GLubyte stipple[128], got[128];
    GLuint map[4] = {0, 0xFFFFFFFFu, 0, 0xFFFFFFFFu};
    GLfloat fmap[4];
    int i;
    for (i = 0; i < 128; i++) stipple[i] = (GLubyte)(i * 7);
    glBufferData(GL_PIXEL_UNPACK_BUFFER_ARB, 256, NULL, GL_STATIC_DRAW);
    glBufferSubData(GL_PIXEL_UNPACK_BUFFER_ARB, 0, 128, stipple);
    glBufferSubData(GL_PIXEL_UNPACK_BUFFER_ARB, 128, sizeof map, map);
    glPolygonStipple(OFFSET(0));
    glPixelMapuiv(GL_PIXEL_MAP_R_TO_R, 4, OFFSET(128));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
    glGetPolygonStipple(got);
    check("glPolygonStipple from the unpack buffer", memcmp(got, stipple, 128) == 0);
    glGetPixelMapfv(GL_PIXEL_MAP_R_TO_R, fmap);
    check("glPixelMapuiv from the unpack buffer", fmap[0] == 0.0f && fmap[1] == 1.0f && fmap[3] == 1.0f);
    glPixelMapfv(GL_PIXEL_MAP_R_TO_R, 1, fmap);
  }
  glDeleteTextures(1, &tex);
  glDeleteBuffers(1, &buf);
  expect_int("the delete unbinds the buffer", GL_PIXEL_UNPACK_BUFFER_BINDING_ARB, 0);
  expect_error("the unpack buffer", GL_NO_ERROR);
}

/* The images that the pixel commands write into the pack buffer. */
static void test_pack(void) {
  GLuint buf, tex;
  GLubyte got[8 + 4 * 4 * 4], img[4 * 4 * 4];
  GLubyte *map;
  reset();
  glClearColor(0, 1, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glClearColor(0, 0, 0, 1);
  glGenBuffers(1, &buf);
  glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, buf);
  expect_int("GL_PIXEL_PACK_BUFFER_BINDING_ARB", GL_PIXEL_PACK_BUFFER_BINDING_ARB, (GLint)buf);
  glBufferData(GL_PIXEL_PACK_BUFFER_ARB, sizeof got, NULL, GL_STREAM_READ);
  glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(8));
  expect_error("glReadPixels into the pack buffer", GL_NO_ERROR);
  glGetBufferSubData(GL_PIXEL_PACK_BUFFER_ARB, 0, sizeof got, got);
  check("glReadPixels into the pack buffer", got[8] == 0 && got[9] == 255 && got[8 + 63] == 255);
  glReadPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(16));
  expect_error("glReadPixels past the end of the pack buffer", GL_INVALID_OPERATION);

  /* glGetTexImage into the buffer, then the buffer as the image of a
   * texture (the pack buffer as the unpack buffer). */
  fill(img, 16, 0, 0, 255);
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(0));
  map = (GLubyte *)glMapBuffer(GL_PIXEL_PACK_BUFFER_ARB, GL_READ_ONLY);
  check("glGetTexImage into the pack buffer", map && map[2] == 255 && map[1] == 0);
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, OFFSET(0));
  expect_error("a mapped pack buffer", GL_INVALID_OPERATION);
  glUnmapBuffer(GL_PIXEL_PACK_BUFFER_ARB);
  glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf);
  reset();
  draw_at(30, 30, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  expect("the read image drawn again", 31, 31, 0x0000FF, 0);

  /* Without a pack buffer, the pointer is client memory again. */
  memset(got, 0, sizeof got);
  glReadPixels(31, 31, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, got);
  check("glReadPixels into client memory", got[2] == 255);
  glDeleteTextures(1, &tex);
  glDeleteBuffers(1, &buf);
  expect_error("the pack buffer", GL_NO_ERROR);
}

/* A display list keeps a copy of an image from the unpack buffer, and
 * glPopClientAttrib restores the bindings. */
static void test_state(void) {
  GLuint buf[2], list;
  GLubyte data[4 * 4 * 4];
  glGenBuffers(2, buf);
  fill(data, 16, 255, 255, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf[0]);
  glBufferData(GL_PIXEL_UNPACK_BUFFER_ARB, sizeof data, data, GL_STATIC_DRAW);
  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  draw_at(40, 40, 0);
  glEndList();
  /* Other contents and another binding: the list keeps its copy. */
  fill(data, 16, 255, 0, 255);
  glBufferSubData(GL_PIXEL_UNPACK_BUFFER_ARB, 0, sizeof data, data);
  reset();
  glCallList(list);
  expect("the list plays its copy with a buffer bound", 41, 41, 0xFFFF00, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  reset();
  glCallList(list);
  expect("the list plays its copy without a buffer", 41, 41, 0xFFFF00, 0);
  glDeleteLists(list, 1);

  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, buf[0]);
  glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, buf[1]);
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
  glPopClientAttrib();
  expect_int("glPopClientAttrib restores the unpack buffer", GL_PIXEL_UNPACK_BUFFER_BINDING_ARB, (GLint)buf[0]);
  expect_int("glPopClientAttrib restores the pack buffer", GL_PIXEL_PACK_BUFFER_BINDING_ARB, (GLint)buf[1]);
  glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  glPopClientAttrib();
  expect_int("the vertex array bit keeps the unpack buffer", GL_PIXEL_UNPACK_BUFFER_BINDING_ARB, 0);
  /* A pushed buffer that is deleted stays until the pop. */
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glDeleteBuffers(2, buf);
  glPopClientAttrib();
  glBindBuffer(GL_PIXEL_PACK_BUFFER_ARB, 0);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
  expect_error("the state", GL_NO_ERROR);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_ARB_pixel_buffer_object", ext && strstr(ext, "GL_ARB_pixel_buffer_object") != NULL);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  test_unpack();
  test_pack();
  test_state();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl pbo\n");
  return 0;
}
