/* fboblit.c - the tests of the read and draw framebuffers, of
 * glBlitFramebuffer and of the multisample renderbuffers of softgl
 * (OpenGL 3.0).
 *
 *     fboblit [prefix]
 *
 * With a prefix, the window is also written as prefix-blit.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <math.h>

#include "harness.h"

/* The size of the framebuffer objects of the tests. */
#define SIZE 8

/* Makes a framebuffer with a SIZE x SIZE texture of internal format
 * internal as color attachment 0. Gives the texture in *tex. The
 * framebuffer stays bound to GL_FRAMEBUFFER. */
static GLuint texture_fb(GLenum internal, GLenum format, GLenum type, GLuint *tex) {
  GLuint fb;
  glGenTextures(1, tex);
  glBindTexture(GL_TEXTURE_2D, *tex);
  glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, SIZE, SIZE, 0, format, type, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
  return fb;
}

/* Clears the rectangle x, y, w, h of the bound draw framebuffer to the
 * color r, g, b. */
static void clear_rect(int x, int y, int w, int h, GLfloat r, GLfloat g, GLfloat b) {
  glEnable(GL_SCISSOR_TEST);
  glScissor(x, y, w, h);
  glClearColor(r, g, b, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_SCISSOR_TEST);
}

/* Gives the 0xRRGGBB color of the pixel at x, y of the read
 * framebuffer. */
static uint32_t read_rgb(int x, int y) {
  GLubyte p[4];
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

/* The read framebuffer and the draw framebuffer are separate bindings:
 * glReadPixels, glCopyTexSubImage2D and glReadBuffer use the read
 * framebuffer, and glClear the draw framebuffer. */
static void test_bindings(void) {
  GLuint ta, tb, tc, fa, fb;
  GLint v = -1;
  fa = texture_fb(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, &ta);
  glViewport(0, 0, SIZE, SIZE);
  clear_rect(0, 0, SIZE, SIZE, 1, 0, 0);
  fb = texture_fb(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, &tb);
  clear_rect(0, 0, SIZE, SIZE, 0, 1, 0);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fa);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &v);
  check("GL_READ_FRAMEBUFFER_BINDING", v == (GLint)fa);
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &v);
  check("GL_DRAW_FRAMEBUFFER_BINDING", v == (GLint)fb);
  check("glReadPixels reads the read framebuffer", read_rgb(2, 2) == 0xFF0000);
  clear_rect(0, 0, SIZE, SIZE, 0, 0, 1);
  check("glClear does not change the read framebuffer", read_rgb(2, 2) == 0xFF0000);
  /* glReadBuffer changes the read framebuffer only. */
  glReadBuffer(GL_NONE);
  glGetIntegerv(GL_READ_BUFFER, &v);
  check("glReadBuffer sets the read buffer of the read framebuffer", v == GL_NONE);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
  glGetIntegerv(GL_READ_BUFFER, &v);
  check("the draw framebuffer keeps its read buffer", v == GL_COLOR_ATTACHMENT0);
  check("the draw framebuffer has the clear color", read_rgb(2, 2) == 0x0000FF);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fa);
  glReadBuffer(GL_COLOR_ATTACHMENT0);
  check("the status of the read framebuffer",
        glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  /* A copy into a texture reads the read framebuffer. */
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glGenTextures(1, &tc);
  glBindTexture(GL_TEXTURE_2D, tc);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SIZE, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, SIZE, SIZE);
  {
    GLubyte t[SIZE * SIZE * 4];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
    check("glCopyTexSubImage2D reads the read framebuffer", t[0] == 255 && t[1] == 0 && t[2] == 0);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &v);
  check("GL_FRAMEBUFFER binds the read framebuffer too", v == 0);
  glDeleteFramebuffers(1, &fa);
  glDeleteFramebuffers(1, &fb);
  glDeleteTextures(1, &ta);
  glDeleteTextures(1, &tb);
  glDeleteTextures(1, &tc);
  check("no error after the bindings", glGetError() == GL_NO_ERROR);
}

/* glBlitFramebuffer into the window: a copy, a copy with a change of
 * size that turns the image over, the scissor test, and GL_LINEAR. */
static void test_blit(void) {
  GLuint ta, fa;
  fa = texture_fb(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, &ta);
  glViewport(0, 0, SIZE, SIZE);
  /* The left half is red, the right half is blue. */
  clear_rect(0, 0, SIZE / 2, SIZE, 1, 0, 0);
  clear_rect(SIZE / 2, 0, SIZE / 2, SIZE, 0, 0, 1);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glViewport(0, 0, W, H);
  reset();
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  expect("a blit copies the left half", 1, 1, 0xFF0000, 0);
  expect("a blit copies the right half", SIZE - 1, 1, 0x0000FF, 0);
  expect("a blit stays in its rectangle", SIZE + 1, 1, 0x000000, 0);
  /* Four times the size, turned over from left to right. */
  glBlitFramebuffer(0, 0, SIZE, SIZE, 16 + 4 * SIZE, 16, 16, 16 + 4 * SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  expect("a blit turned over: blue at the left", 17, 20, 0x0000FF, 0);
  expect("a blit turned over: red at the right", 16 + 4 * SIZE - 1, 20, 0xFF0000, 0);
  expect("a blit with a change of size: the top row", 17, 16 + 4 * SIZE - 1, 0x0000FF, 0);
  /* The scissor test applies. */
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_SCISSOR_TEST);
  glScissor(0, 0, 2, SIZE);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glDisable(GL_SCISSOR_TEST);
  expect("a blit in the scissor box", 1, 1, 0xFF0000, 0);
  expect("a blit out of the scissor box", 3, 1, 0x000000, 0);
  /* GL_LINEAR: 8 pixels become 32. Near the edge of red and blue, the
   * colors mix; far from it, they do not. */
  glBlitFramebuffer(0, 0, SIZE, 1, 0, 40, 4 * SIZE, 41, GL_COLOR_BUFFER_BIT, GL_LINEAR);
  expect("GL_LINEAR far from the edge", 2, 40, 0xFF0000, 0);
  expect("GL_LINEAR at the edge mixes the colors", 2 * SIZE, 40, 0x800080, 40);
  expect("GL_LINEAR far from the edge, blue", 4 * SIZE - 2, 40, 0x0000FF, 0);
  glBlitFramebuffer(0, 0, SIZE, 1, 0, 42, 4 * SIZE, 43, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  expect("GL_NEAREST at the edge does not mix", 2 * SIZE - 1, 42, 0xFF0000, 0);
  dump("blit");
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fa);
  glDeleteTextures(1, &ta);
  check("no error after the blits", glGetError() == GL_NO_ERROR);
}

/* Makes a renderbuffer of internal format internal, with samples
 * samples, and attaches it to attachment of the bound framebuffer. */
static GLuint attach_rb(GLenum attachment, GLenum internal, int samples) {
  GLuint rb;
  glGenRenderbuffers(1, &rb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, internal, SIZE, SIZE);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, rb);
  return rb;
}

/* A blit of the depth and the stencil buffers, a blit of floats, and
 * the errors of glBlitFramebuffer. */
static void test_depth_float_errors(void) {
  GLuint fa, fb, ra[2], rb[2], ta, tb, ti, fi;
  GLfloat z = 0, f[4];
  GLint s = 0;
  glGenFramebuffers(1, &fa);
  glBindFramebuffer(GL_FRAMEBUFFER, fa);
  ra[0] = attach_rb(GL_COLOR_ATTACHMENT0, GL_RGBA8, 0);
  ra[1] = attach_rb(GL_DEPTH_STENCIL_ATTACHMENT, GL_DEPTH24_STENCIL8, 0);
  glViewport(0, 0, SIZE, SIZE);
  glClearDepth(0.25);
  glClearStencil(7);
  glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  rb[0] = attach_rb(GL_COLOR_ATTACHMENT0, GL_RGBA8, 0);
  rb[1] = attach_rb(GL_DEPTH_STENCIL_ATTACHMENT, GL_DEPTH24_STENCIL8, 0);
  glClearDepth(1.0);
  glClearStencil(0);
  glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fa);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
  glReadPixels(3, 3, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
  glReadPixels(3, 3, 1, 1, GL_STENCIL_INDEX, GL_INT, &s);
  check("a blit copies the depth", fabsf(z - 0.25f) < 1e-4f);
  check("a blit copies the stencil", s == 7);
  /* The errors. */
  glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_DEPTH_BUFFER_BIT, GL_LINEAR);
  check("GL_LINEAR with the depth is GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_ACCUM_BUFFER_BIT, GL_NEAREST);
  check("a bad mask is GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);
  glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST_MIPMAP_NEAREST);
  check("a bad filter is GL_INVALID_ENUM", glGetError() == GL_INVALID_ENUM);
  /* Floats keep their values, and become 8 bits in the window. */
  fa = texture_fb(GL_RGBA32F, GL_RGBA, GL_FLOAT, &ta);
  glClearColor(2.5f, -1.0f, 0.5f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  fb = texture_fb(GL_RGBA16F, GL_RGBA, GL_FLOAT, &tb);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fa);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
  glReadPixels(1, 1, 1, 1, GL_RGBA, GL_FLOAT, f);
  check("a blit keeps the floats", f[0] == 2.5f && f[1] == -1.0f && f[2] == 0.5f);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  expect("floats become 8 bits in the window", 1, 1, 0xFF0080, 1);
  /* Integers go only to integer buffers. */
  fi = texture_fb(GL_RGBA32I, GL_RGBA_INTEGER, GL_INT, &ti);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fi);
  glBlitFramebuffer(0, 0, 1, 1, 0, 0, 1, 1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  check("integers into floats are GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fa);
  glDeleteFramebuffers(1, &fb);
  glDeleteFramebuffers(1, &fi);
  glDeleteRenderbuffers(2, ra);
  glDeleteRenderbuffers(2, rb);
  glDeleteTextures(1, &ta);
  glDeleteTextures(1, &tb);
  glDeleteTextures(1, &ti);
  check("no error after the depth and float blits", glGetError() == GL_NO_ERROR);
}

/* Multisample renderbuffers: the limits, the status, drawing with
 * samples, and the resolve with glBlitFramebuffer. */
static void test_multisample(void) {
  GLuint fm, fr, rm[2], tr, rd;
  GLint v = 0;
  GLubyte p[4];
  glGetIntegerv(GL_MAX_SAMPLES, &v);
  check("GL_MAX_SAMPLES is 4", v == 4);
  glGenFramebuffers(1, &fm);
  glBindFramebuffer(GL_FRAMEBUFFER, fm);
  rm[0] = attach_rb(GL_COLOR_ATTACHMENT0, GL_RGBA8, 2);
  glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES, &v);
  check("a renderbuffer gets at least the samples", v == 4);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, 5, GL_RGBA8, SIZE, SIZE);
  check("more than GL_MAX_SAMPLES is GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);
  /* A depth buffer with no samples: the samples do not agree. */
  rd = attach_rb(GL_DEPTH_ATTACHMENT, GL_DEPTH_COMPONENT24, 0);
  check("images with different samples are not complete",
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE);
  rm[1] = attach_rb(GL_DEPTH_ATTACHMENT, GL_DEPTH_COMPONENT24, 4);
  check("a multisample framebuffer is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glGetIntegerv(GL_SAMPLES, &v);
  check("GL_SAMPLES of a multisample framebuffer", v == 4);
  glGetIntegerv(GL_SAMPLE_BUFFERS, &v);
  check("GL_SAMPLE_BUFFERS of a multisample framebuffer", v == 1);
  /* A white triangle on black, with an edge on the diagonal. */
  glViewport(0, 0, SIZE, SIZE);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_MULTISAMPLE);
  glColor3f(1, 1, 1);
  glBegin(GL_TRIANGLES);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glEnd();
  glDisable(GL_DEPTH_TEST);
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  check("glReadPixels of samples is GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  /* The resolve: the average of the samples. */
  fr = texture_fb(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, &tr);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fm);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, 2 * SIZE, 2 * SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  check("a resolve with a change of size is GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, fr);
  {
    uint32_t inside = read_rgb(SIZE - 1, 1), outside = read_rgb(0, SIZE - 1), edge = read_rgb(3, 3);
    check("a resolve: inside the triangle", inside == 0xFFFFFF);
    check("a resolve: outside the triangle", outside == 0x000000);
    check("a resolve: the edge has a part of the samples", edge != 0xFFFFFF && edge != 0 &&
                                                               ((edge >> 16) & 0xFF) == (edge & 0xFF));
  }
  /* A blit into samples is not permitted. */
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fm);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 0, 0, SIZE, SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  check("a blit into samples is GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glGetIntegerv(GL_SAMPLES, &v);
  check("the window has no samples", v == 0);
  glDeleteFramebuffers(1, &fm);
  glDeleteFramebuffers(1, &fr);
  glDeleteRenderbuffers(2, rm);
  glDeleteRenderbuffers(1, &rd);
  glDeleteTextures(1, &tr);
  check("no error after multisample", glGetError() == GL_NO_ERROR);
}

/* glBlitFramebuffer goes into a display list. */
static void test_list(void) {
  GLuint ta, fa, list = glGenLists(1);
  fa = texture_fb(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, &ta);
  glViewport(0, 0, SIZE, SIZE);
  clear_rect(0, 0, SIZE, SIZE, 0, 1, 0);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glViewport(0, 0, W, H);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glNewList(list, GL_COMPILE);
  glBlitFramebuffer(0, 0, SIZE, SIZE, 50, 50, 50 + SIZE, 50 + SIZE, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  glEndList();
  expect("GL_COMPILE does not blit", 52, 52, 0x000000, 0);
  glCallList(list);
  expect("glCallList blits", 52, 52, 0x00FF00, 0);
  glDeleteLists(list, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fa);
  glDeleteTextures(1, &ta);
  check("no error after the list", glGetError() == GL_NO_ERROR);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_bindings();
  test_blit();
  test_depth_float_errors();
  test_multisample();
  test_list();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl fboblit\n");
  return 0;
}
