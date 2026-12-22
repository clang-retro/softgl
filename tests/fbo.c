/* fbo.c - the tests of the framebuffer objects of softgl
 * (GL_EXT_framebuffer_object): the objects, the drawing into a texture,
 * the depth and stencil renderbuffers, a depth texture, the status of
 * a framebuffer, glGenerateMipmapEXT and the return to the window.
 *
 *     fbo [prefix]
 *
 * With a prefix, each scene of the window is also written as
 * prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The size of the images of the framebuffers. */
#define S 32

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

/* Records a failure named what when the status of the bound framebuffer
 * is not want. */
static void expect_status(const char *what, GLenum want) {
  GLenum st = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
  if (st != want) {
    printf("FAIL %s: status %04x, not %04x\n", what, st, want);
    failures++;
  }
}

/* Reads the pixel at x, y of the read buffer as 0xRRGGBB. */
static uint32_t read_at(int x, int y) {
  GLubyte p[4] = {0, 0, 0, 0};
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

/* Records a failure named what when the pixel at x, y of the read
 * buffer is not want (within 2 for each component). */
static void expect_read(const char *what, int x, int y, uint32_t want) {
  uint32_t got = read_at(x, y);
  int i;
  for (i = 0; i < 24; i += 8) {
    int a = (int)((got >> i) & 0xFF), b = (int)((want >> i) & 0xFF);
    if (a - b > 2 || b - a > 2) {
      printf("FAIL %s: pixel %d,%d is %06x, not %06x\n", what, x, y, (unsigned)got, (unsigned)want);
      failures++;
      return;
    }
  }
}

/* Draws a rectangle from x0, y0 to x1, y1 (in -1 to 1) at depth z with
 * the current color. */
static void rect(GLfloat x0, GLfloat y0, GLfloat x1, GLfloat y1, GLfloat z) {
  glBegin(GL_QUADS);
  glVertex3f(x0, y0, z);
  glVertex3f(x1, y0, z);
  glVertex3f(x1, y1, z);
  glVertex3f(x0, y1, z);
  glEnd();
}

/* Makes a 2D texture of S x S texels of an internal format, with
 * nearest filters and no mipmap. */
static GLuint make_texture(GLenum internal, GLenum format, GLenum type) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, S, S, 0, format, type, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return t;
}

/* Makes a renderbuffer of S x S of an internal format. */
static GLuint make_rb(GLenum internal) {
  GLuint r;
  glGenRenderbuffersEXT(1, &r);
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, r);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, internal, S, S);
  return r;
}

/* Records a failure named what when the pixel at x, y of color
 * attachment k is not want (within 2 for each component). */
static void expect_att(const char *what, int k, int x, int y, uint32_t want) {
  glReadBuffer(GL_COLOR_ATTACHMENT0_EXT + (GLenum)k);
  expect_read(what, x, y, want);
}

/* Multiple draw buffers: three color textures (attachments 0, 1 and 3)
 * and a depth renderbuffer. The fixed function writes the same color
 * to each draw buffer, and gl_FragData writes a color to each. */
static void test_draw_buffers(void) {
  static const char *vs = "void main() { gl_Position = ftransform(); }\n";
  static const char *fs = "void main() {\n"
                          "  gl_FragData[0] = vec4(1.0, 0.0, 0.0, 1.0);\n"
                          "  gl_FragData[1] = vec4(0.0, 1.0, 0.0, 1.0);\n"
                          "  gl_FragData[2] = vec4(0.0, 0.0, 1.0, 1.0);\n"
                          "}\n";
  static const GLenum three[3] = {GL_COLOR_ATTACHMENT0_EXT, GL_COLOR_ATTACHMENT1_EXT, GL_COLOR_ATTACHMENT3_EXT};
  static const GLenum skip0[2] = {GL_NONE, GL_COLOR_ATTACHMENT1_EXT};
  static const GLenum twice[2] = {GL_COLOR_ATTACHMENT1_EXT, GL_COLOR_ATTACHMENT1_EXT};
  GLuint fb, tex[3], depth, sh[2], prog;
  GLint ok = 0;
  int k;
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  for (k = 0; k < 3; k++) tex[k] = make_texture(GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE);
  depth = make_rb(GL_DEPTH_COMPONENT24);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, tex[0], 0);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT1_EXT, GL_TEXTURE_2D, tex[1], 0);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT3_EXT, GL_TEXTURE_2D, tex[2], 0);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, depth);
  glDrawBuffers(3, three);
  expect_error("glDrawBuffers with three attachments", GL_NO_ERROR);
  expect_status("three draw buffers", GL_FRAMEBUFFER_COMPLETE_EXT);
  expect_int("GL_DRAW_BUFFER1", GL_DRAW_BUFFER1, GL_COLOR_ATTACHMENT1_EXT);
  expect_int("GL_DRAW_BUFFER2", GL_DRAW_BUFFER2, GL_COLOR_ATTACHMENT3_EXT);
  expect_int("GL_DRAW_BUFFER3", GL_DRAW_BUFFER3, GL_NONE);
  glViewport(0, 0, S, S);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  /* glClear clears each draw buffer. */
  glClearColor(0.5f, 0.5f, 0.5f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  expect_att("clear: buffer 0", 0, 2, 2, 0x808080);
  expect_att("clear: buffer 1", 1, 2, 2, 0x808080);
  expect_att("clear: buffer 2 (attachment 3)", 3, 2, 2, 0x808080);
  /* The fixed function writes the same color to each draw buffer. */
  glColor3f(1, 1, 0);
  rect(-1, -1, 0, 1, 0);
  expect_att("fixed function: buffer 0", 0, 2, 2, 0xFFFF00);
  expect_att("fixed function: buffer 1", 1, 2, 2, 0xFFFF00);
  expect_att("fixed function: buffer 2", 3, 2, 2, 0xFFFF00);
  expect_att("fixed function: outside", 1, S - 2, 2, 0x808080);
  /* Blending reads the pixel of each draw buffer. */
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  glColor3f(0, 0, 0.25f);
  rect(0, -1, 1, 1, 0);
  glDisable(GL_BLEND);
  expect_att("blending: buffer 1", 1, S - 2, 2, 0x8080C0);
  /* gl_FragData: a color for each draw buffer. */
  sh[0] = glCreateShader(GL_VERTEX_SHADER);
  sh[1] = glCreateShader(GL_FRAGMENT_SHADER);
  glShaderSource(sh[0], 1, &vs, NULL);
  glShaderSource(sh[1], 1, &fs, NULL);
  glCompileShader(sh[0]);
  glCompileShader(sh[1]);
  prog = glCreateProgram();
  glAttachShader(prog, sh[0]);
  glAttachShader(prog, sh[1]);
  glLinkProgram(prog);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  check("the gl_FragData program links", ok);
  glUseProgram(prog);
  glDepthFunc(GL_ALWAYS);
  rect(-1, -1, 1, 1, 0);
  glUseProgram(0);
  expect_att("gl_FragData[0]", 0, S / 2, S / 2, 0xFF0000);
  expect_att("gl_FragData[1]", 1, S / 2, S / 2, 0x00FF00);
  expect_att("gl_FragData[2]", 3, S / 2, S / 2, 0x0000FF);
  /* Draw buffer 0 is GL_NONE: only attachment 1 changes. */
  glDrawBuffers(2, skip0);
  glColor3f(1, 1, 1);
  rect(-1, -1, 1, 1, 0);
  expect_att("draw buffer 0 is none: attachment 0 keeps", 0, 2, 2, 0xFF0000);
  expect_att("draw buffer 0 is none: attachment 1", 1, 2, 2, 0xFFFFFF);
  /* glPopAttrib gives the draw buffers back. */
  glPushAttrib(GL_COLOR_BUFFER_BIT);
  glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
  glPopAttrib();
  expect_int("glPopAttrib: draw buffer 0", GL_DRAW_BUFFER0, GL_NONE);
  expect_int("glPopAttrib: draw buffer 1", GL_DRAW_BUFFER1, GL_COLOR_ATTACHMENT1_EXT);
  /* The errors and an incomplete framebuffer. */
  glDrawBuffers(2, twice);
  expect_error("the same buffer two times", GL_INVALID_OPERATION);
  glDrawBuffer(GL_COLOR_ATTACHMENT2_EXT);
  expect_status("a draw buffer with no attachment", GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER_EXT);
  glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
  glReadBuffer(GL_COLOR_ATTACHMENT2_EXT);
  expect_status("a read buffer with no attachment", GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER_EXT);
  glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
  expect_status("complete again", GL_FRAMEBUFFER_COMPLETE_EXT);
  glDepthFunc(GL_LESS);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  expect_int("the window: draw buffer 1", GL_DRAW_BUFFER1, GL_NONE);
  glDeleteProgram(prog);
  glDeleteShader(sh[0]);
  glDeleteShader(sh[1]);
  glDeleteFramebuffersEXT(1, &fb);
  glDeleteRenderbuffersEXT(1, &depth);
  glDeleteTextures(3, tex);
  expect_error("no error with draw buffers", GL_NO_ERROR);
}

/* The names, the bindings, the queries and the errors of the objects. */
static void test_objects(void) {
  GLuint fb[2], rb;
  GLint v = 0;
  glGenFramebuffersEXT(2, fb);
  check("two framebuffer names", fb[0] != 0 && fb[1] != 0 && fb[0] != fb[1]);
  check("a framebuffer is not made by glGen", !glIsFramebufferEXT(fb[0]));
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb[0]);
  check("a framebuffer is made by glBind", glIsFramebufferEXT(fb[0]));
  expect_int("GL_FRAMEBUFFER_BINDING_EXT", GL_FRAMEBUFFER_BINDING_EXT, (GLint)fb[0]);
  expect_int("GL_MAX_COLOR_ATTACHMENTS_EXT", GL_MAX_COLOR_ATTACHMENTS_EXT, 4);
  glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE_EXT, &v);
  check("GL_MAX_RENDERBUFFER_SIZE_EXT", v >= 1024);
  expect_status("an empty framebuffer", GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT_EXT);
  expect_int("the draw buffer of a framebuffer", GL_DRAW_BUFFER, GL_COLOR_ATTACHMENT0_EXT);
  glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT + 4);
  expect_error("a color attachment past the last", GL_INVALID_VALUE);
  glDrawBuffer(GL_BACK);
  expect_error("GL_BACK in a framebuffer", GL_INVALID_OPERATION);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, 12345, 0);
  expect_error("an attachment of a texture that is not there", GL_INVALID_OPERATION);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  expect_int("the window again", GL_FRAMEBUFFER_BINDING_EXT, 0);
  expect_int("the draw buffer of the window", GL_DRAW_BUFFER, GL_BACK);
  expect_status("the window is complete", GL_FRAMEBUFFER_COMPLETE_EXT);
  glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
  expect_error("an attachment for the window", GL_INVALID_OPERATION);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, 0);
  expect_error("an attachment to the window", GL_INVALID_OPERATION);
  glBindFramebufferEXT(GL_TEXTURE_2D, fb[0]);
  expect_error("a bad target", GL_INVALID_ENUM);

  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, 0);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, 4, 4);
  expect_error("storage without a renderbuffer", GL_INVALID_OPERATION);
  glGenRenderbuffersEXT(1, &rb);
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, rb);
  check("glIsRenderbufferEXT", glIsRenderbufferEXT(rb));
  expect_int("GL_RENDERBUFFER_BINDING_EXT", GL_RENDERBUFFER_BINDING_EXT, (GLint)rb);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT24, 20, 10);
  glGetRenderbufferParameterivEXT(GL_RENDERBUFFER_EXT, GL_RENDERBUFFER_WIDTH_EXT, &v);
  check("the width of a renderbuffer", v == 20);
  glGetRenderbufferParameterivEXT(GL_RENDERBUFFER_EXT, GL_RENDERBUFFER_HEIGHT_EXT, &v);
  check("the height of a renderbuffer", v == 10);
  glGetRenderbufferParameterivEXT(GL_RENDERBUFFER_EXT, GL_RENDERBUFFER_INTERNAL_FORMAT_EXT, &v);
  check("the format of a renderbuffer", v == GL_DEPTH_COMPONENT24);
  glGetRenderbufferParameterivEXT(GL_RENDERBUFFER_EXT, GL_RENDERBUFFER_DEPTH_SIZE_EXT, &v);
  check("the depth bits of a renderbuffer", v > 0);
  glGetRenderbufferParameterivEXT(GL_RENDERBUFFER_EXT, GL_RENDERBUFFER_RED_SIZE_EXT, &v);
  check("no red bits in a depth renderbuffer", v == 0);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_LUMINANCE, 4, 4);
  expect_error("a format that is not for a renderbuffer", GL_INVALID_ENUM);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA, 1 << 20, 4);
  expect_error("a renderbuffer that is too large", GL_INVALID_VALUE);
  glDeleteRenderbuffersEXT(1, &rb);
  check("a deleted renderbuffer", !glIsRenderbufferEXT(rb));
  expect_int("no renderbuffer bound after the delete", GL_RENDERBUFFER_BINDING_EXT, 0);
  glDeleteFramebuffersEXT(2, fb);
  check("a deleted framebuffer", !glIsFramebufferEXT(fb[0]));
  expect_error("the objects", GL_NO_ERROR);
}

/* Draws into a texture, reads it back and draws it in the window. */
static void test_texture(void) {
  GLuint fb, tex = make_texture(GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
  GLubyte img[S * S * 4];
  GLint v = 0;
  reset();
  glClearColor(0.5f, 0.5f, 0.5f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, tex, 0);
  expect_status("a color texture", GL_FRAMEBUFFER_COMPLETE_EXT);
  glGetFramebufferAttachmentParameterivEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
                                           GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE_EXT, &v);
  check("the type of the attachment", v == GL_TEXTURE);
  glGetFramebufferAttachmentParameterivEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT,
                                           GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME_EXT, &v);
  check("the name of the attachment", v == (GLint)tex);
  expect_int("the red bits of the framebuffer", GL_RED_BITS, 8);
  expect_int("no depth bits in the framebuffer", GL_DEPTH_BITS, 0);
  glViewport(0, 0, S, S);
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  /* Green on the left half, blue on the bottom right quarter. */
  glColor3f(0, 1, 0);
  rect(-1, -1, 0, 1, 0);
  glColor3f(0, 0, 1);
  rect(0, -1, 1, 0, 0);
  /* Depth test on, but no depth buffer: no test. */
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_NEVER);
  glColor3f(1, 1, 0);
  rect(-1, 0.5f, -0.5f, 1, 0);
  glDisable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  expect_read("the left of the texture", 4, 4, 0x00FF00);
  expect_read("the bottom right of the texture", 28, 4, 0x0000FF);
  expect_read("the top right of the texture", 28, 28, 0xFF0000);
  expect_read("no depth test without a depth buffer", 4, 28, 0xFFFF00);
  expect("the window does not change", 40, 40, 0x808080, 2);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  expect("the window after the framebuffer", 40, 40, 0x808080, 2);

  /* Row 0 of the texture is the bottom row. */
  glBindTexture(GL_TEXTURE_2D, tex);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("texel 0, 0 is green", img[0] == 0 && img[1] == 255 && img[2] == 0);
  check("texel 31, 0 is blue", img[31 * 4 + 2] == 255 && img[31 * 4] == 0);
  check("texel 31, 31 is red", img[(31 * S + 31) * 4] == 255 && img[(31 * S + 31) * 4 + 2] == 0);

  /* Draw the texture in the window. */
  reset();
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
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
  glDisable(GL_TEXTURE_2D);
  glFinish();
  dump("texture");
  expect("the texture in the window: left", 8, 8, 0x00FF00, 2);
  expect("the texture in the window: bottom right", 56, 8, 0x0000FF, 2);
  expect("the texture in the window: top right", 56, 56, 0xFF0000, 2);

  /* glGenerateMipmapEXT makes level 1 from the image. */
  glGenerateMipmapEXT(GL_TEXTURE_2D);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &v);
  check("level 1 of glGenerateMipmapEXT", v == S / 2);
  glGetTexImage(GL_TEXTURE_2D, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("texel 0, 0 of level 1 is green", img[0] == 0 && img[1] == 255);
  glGenerateMipmapEXT(GL_TEXTURE_RECTANGLE_ARB);
  expect_error("glGenerateMipmapEXT of a rectangle texture", GL_INVALID_ENUM);

  /* A deleted texture is detached. */
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glDeleteTextures(1, &tex);
  expect_status("the texture was deleted", GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT_EXT);
  glClear(GL_COLOR_BUFFER_BIT);
  expect_error("glClear of an incomplete framebuffer", GL_INVALID_FRAMEBUFFER_OPERATION_EXT);
  /* The bound framebuffer is deleted: the window is current again. */
  glDeleteFramebuffersEXT(1, &fb);
  expect_int("the window after the delete", GL_FRAMEBUFFER_BINDING_EXT, 0);
  reset();
  glColor3f(1, 1, 1);
  rect(-1, -1, 1, 1, 0);
  expect("drawing in the window again", 32, 32, 0xFFFFFF, 0);
  expect_error("the texture", GL_NO_ERROR);
}

/* A color renderbuffer with a depth renderbuffer and a stencil
 * renderbuffer. */
static void test_renderbuffers(void) {
  GLuint fb, color = make_rb(GL_RGBA8), depth = make_rb(GL_DEPTH_COMPONENT16), stencil = make_rb(GL_STENCIL_INDEX8_EXT);
  GLfloat z = 0;
  GLubyte s = 0;
  GLint bits = 0;
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, color);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, depth);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, stencil);
  expect_status("color, depth and stencil renderbuffers", GL_FRAMEBUFFER_COMPLETE_EXT);
  glGetIntegerv(GL_DEPTH_BITS, &bits);
  check("the depth bits of the framebuffer", bits > 0);
  expect_int("the stencil bits of the framebuffer", GL_STENCIL_BITS, 8);
  expect_int("no accumulation buffer in a framebuffer", GL_ACCUM_RED_BITS, 0);
  glViewport(0, 0, S, S);
  glClearColor(0, 0, 0, 1);
  glClearDepth(1);
  glClearStencil(0);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

  /* The depth test: the near quad on the left stays in front. */
  glEnable(GL_DEPTH_TEST);
  glColor3f(0, 1, 0);
  rect(-1, -1, 0, 1, -0.5f);
  glColor3f(1, 0, 0);
  rect(-1, -1, 1, 1, 0.5f);
  glDisable(GL_DEPTH_TEST);
  expect_read("the depth test: near", 8, 16, 0x00FF00);
  expect_read("the depth test: far", 24, 16, 0xFF0000);
  glReadPixels(8, 16, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
  check("the depth of the renderbuffer", z > 0.24f && z < 0.26f);

  /* The stencil test: the bottom half gets 1, then only it is blue. */
  glEnable(GL_STENCIL_TEST);
  glStencilFunc(GL_ALWAYS, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  rect(-1, -1, 1, 0, 0);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  glColor3f(0, 0, 1);
  rect(-1, -1, 1, 1, 0);
  glDisable(GL_STENCIL_TEST);
  expect_read("the stencil test: inside", 24, 8, 0x0000FF);
  expect_read("the stencil test: outside", 24, 24, 0xFF0000);
  glReadPixels(24, 8, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
  check("the stencil value of the renderbuffer", s == 1);

  /* glAccum has no buffer in a framebuffer. */
  glAccum(GL_LOAD, 1);
  expect_error("glAccum in a framebuffer", GL_INVALID_OPERATION);

  /* A renderbuffer of other dimensions makes it incomplete. */
  glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, depth);
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT16, S / 2, S / 2);
  expect_status("other dimensions", GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS_EXT);
  glBegin(GL_TRIANGLES);
  expect_error("glBegin in an incomplete framebuffer", GL_INVALID_FRAMEBUFFER_OPERATION_EXT);
  read_at(0, 0);
  expect_error("glReadPixels in an incomplete framebuffer", GL_INVALID_FRAMEBUFFER_OPERATION_EXT);
  /* A depth renderbuffer at the color attachment. */
  glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT16, S, S);
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, depth);
  expect_status("a depth image at the color attachment", GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT_EXT);

  /* A renderbuffer that is deleted stays while it is attached. */
  glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, color);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glDeleteRenderbuffersEXT(1, &color);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  expect_status("a deleted renderbuffer stays attached", GL_FRAMEBUFFER_COMPLETE_EXT);
  expect_read("the image of the deleted renderbuffer", 24, 8, 0x0000FF);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glDeleteFramebuffersEXT(1, &fb);
  glDeleteRenderbuffersEXT(1, &depth);
  glDeleteRenderbuffersEXT(1, &stencil);
  expect_error("the renderbuffers", GL_NO_ERROR);
}

/* A depth texture without color (a shadow map), then a shadow test with
 * it in the window. */
static void test_depth_texture(void) {
  GLuint fb, tex = make_texture(GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_FLOAT);
  GLfloat d[S * S];
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_TEXTURE_2D, tex, 0);
  expect_status("no color, with the draw buffer", GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER_EXT);
  glDrawBuffer(GL_NONE);
  expect_status("no color, with the read buffer", GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER_EXT);
  glReadBuffer(GL_NONE);
  expect_status("a depth texture", GL_FRAMEBUFFER_COMPLETE_EXT);
  expect_int("no red bits", GL_RED_BITS, 0);
  glViewport(0, 0, S, S);
  glClearDepth(1);
  glClear(GL_DEPTH_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);
  rect(-1, -1, 0, 1, -0.5f);
  glDisable(GL_DEPTH_TEST);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);

  glBindTexture(GL_TEXTURE_2D, tex);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d);
  check("the depth of the left of the texture", d[S + 4] > 0.24f && d[S + 4] < 0.26f);
  check("the depth of the right of the texture", d[S + 28] > 0.99f);

  /* The shadow test: r 0.5 passes (GL_LEQUAL) only where the texture
   * is 1. */
  reset();
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glBegin(GL_QUADS);
  glTexCoord3f(0, 0, 0.5f);
  glVertex2f(-1, -1);
  glTexCoord3f(1, 0, 0.5f);
  glVertex2f(1, -1);
  glTexCoord3f(1, 1, 0.5f);
  glVertex2f(1, 1);
  glTexCoord3f(0, 1, 0.5f);
  glVertex2f(-1, 1);
  glEnd();
  glDisable(GL_TEXTURE_2D);
  glFinish();
  dump("shadow");
  expect("the shadow", 16, 32, 0x000000, 0);
  expect("the light", 48, 32, 0xFFFFFF, 0);

  /* The depth texture is loaded again when the framebuffer is bound: a
   * glClear with a scissor box keeps the rest. */
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glViewport(0, 0, S, S);
  glEnable(GL_SCISSOR_TEST);
  glScissor(0, 0, S, S / 2);
  glClearDepth(0);
  glClear(GL_DEPTH_BUFFER_BIT);
  glDisable(GL_SCISSOR_TEST);
  glClearDepth(1);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, d);
  check("the cleared depth", d[S + 28] < 0.01f);
  check("the depth that was kept", d[(S - 2) * S + 4] > 0.24f && d[(S - 2) * S + 4] < 0.26f);
  glDeleteFramebuffersEXT(1, &fb);
  glDeleteTextures(1, &tex);
  expect_error("the depth texture", GL_NO_ERROR);
}

/* A face of a cube map and an image of a 3D texture. */
static void test_targets(void) {
  GLuint fb, cube, vol;
  GLubyte img[S * S * 4];
  int f;
  glGenTextures(1, &cube);
  glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
  for (f = 0; f < 6; f++)
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, cube, 0);
  expect_status("a face of a cube map", GL_FRAMEBUFFER_COMPLETE_EXT);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, cube, 0);
  expect_error("a cube map as a 2D texture", GL_INVALID_OPERATION);
  glViewport(0, 0, S, S);
  glClearColor(0, 1, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glGetTexImage(GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("the face of the cube map", img[0] == 0 && img[1] == 255 && img[2] == 255);
  glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("another face does not change", !(img[1] == 255 && img[2] == 255));

  glGenTextures(1, &vol);
  glBindTexture(GL_TEXTURE_3D, vol);
  glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA, 8, 8, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferTexture3DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_3D, vol, 0, 2);
  expect_status("an image of a 3D texture", GL_FRAMEBUFFER_COMPLETE_EXT);
  glViewport(0, 0, 8, 8);
  glClearColor(1, 0, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glGetTexImage(GL_TEXTURE_3D, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("image 2 of the 3D texture", img[2 * 64 * 4] == 255 && img[2 * 64 * 4 + 1] == 0);
  check("image 1 of the 3D texture does not change", img[64 * 4] != 255 || img[64 * 4 + 1] != 0);
  glDeleteFramebuffersEXT(1, &fb);
  glDeleteTextures(1, &cube);
  glDeleteTextures(1, &vol);
  glClearColor(0, 0, 0, 1);
  expect_error("the targets", GL_NO_ERROR);
}

/* The window layer changes the window while a framebuffer is bound, and
 * a display list does not keep the functions. */
static void test_window(sgl_context *ctx) {
  GLuint fb, tex = make_texture(GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE), list;
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, tex, 0);
  check("sgl_set_buffer while a framebuffer is bound", sgl_set_buffer(ctx, W, H, pixels, W));
  sgl_present(ctx);
  expect_int("the framebuffer stays bound", GL_FRAMEBUFFER_BINDING_EXT, (GLint)fb);
  glViewport(0, 0, S, S);
  glClearColor(0, 0, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  expect_read("the framebuffer after the window changes", 4, 4, 0x0000FF);

  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
  glEndList();
  expect_int("glBindFramebufferEXT runs at once in a list", GL_FRAMEBUFFER_BINDING_EXT, 0);
  glDeleteLists(list, 1);

  reset();
  glColor3f(1, 1, 0);
  rect(-1, -1, 1, 1, 0);
  expect("the window after the framebuffer", 32, 32, 0xFFFF00, 0);
  glDeleteFramebuffersEXT(1, &fb);
  glDeleteTextures(1, &tex);
  expect_error("the window", GL_NO_ERROR);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx, *idx;
  const char *ext;
  GLuint fb;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_EXT_framebuffer_object", ext && strstr(ext, "GL_EXT_framebuffer_object") != NULL);
  test_objects();
  test_texture();
  test_renderbuffers();
  test_depth_texture();
  test_targets();
  test_draw_buffers();
  test_window(ctx);

  /* A framebuffer that is bound when the context is destroyed. */
  glGenFramebuffersEXT(1, &fb);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
  sgl_destroy_context(ctx);

  /* Color index mode has no framebuffers. */
  idx = make_context(8);
  glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 1);
  expect_error("a framebuffer in color index mode", GL_INVALID_OPERATION);
  sgl_destroy_context(idx);
  if (failures) return 1;
  printf("PASS softgl fbo\n");
  return 0;
}
