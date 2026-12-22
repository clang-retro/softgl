/* texformats.c - the tests of the texture formats of OpenGL 3.0 in
 * softgl: R and RG textures, RGTC compression, depth-stencil textures,
 * float depth, and float and integer texels.
 *
 *     texformats [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Draws a quad that covers the window with texture coordinates from 0
 * to 1. */
static void tex_quad(void) {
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
}

/* Makes a new 2D texture with nearest filters and binds it. Gives its
 * name. */
static GLuint new_texture(void) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  return t;
}

/* Draws the bound 2D texture over the window with GL_REPLACE. */
static void draw_texture(void) {
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  tex_quad();
  glDisable(GL_TEXTURE_2D);
}

/* Gives a level parameter of level 0 of the bound 2D texture. */
static GLint level_param(GLenum pname) {
  GLint v = -1;
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, pname, &v);
  return v;
}

/* Tests R and RG textures: the components that they do not have read as
 * 0 (alpha as 1), the sizes, glGetTexImage, and an R8 texture as a
 * color attachment that keeps green, blue and alpha. */
static void test_rg(void) {
  static const GLubyte r[4] = {200, 200, 200, 200};
  static const GLubyte rg[8] = {10, 220, 10, 220, 10, 220, 10, 220};
  GLubyte back[8];
  GLuint t, fb;
  reset();
  t = new_texture();
  /* The rows of a 2 x 2 R8 image have 2 bytes. */
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 2, 2, 0, GL_RED, GL_UNSIGNED_BYTE, r);
  check("GL_R8 has no error", glGetError() == GL_NO_ERROR);
  check("GL_R8 internal format", level_param(GL_TEXTURE_INTERNAL_FORMAT) == GL_R8);
  check("GL_R8 red size", level_param(GL_TEXTURE_RED_SIZE) == 8);
  check("GL_R8 green size", level_param(GL_TEXTURE_GREEN_SIZE) == 0);
  check("GL_R8 alpha size", level_param(GL_TEXTURE_ALPHA_SIZE) == 0);
  draw_texture();
  dump("r8");
  expect("an R8 texel is red only", 32, 32, 0xC80000, 0);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, 2, 2, 0, GL_RG, GL_UNSIGNED_BYTE, rg);
  check("GL_RG8 blue size", level_param(GL_TEXTURE_BLUE_SIZE) == 0);
  check("GL_RG8 green size", level_param(GL_TEXTURE_GREEN_SIZE) == 8);
  draw_texture();
  expect("an RG8 texel has no blue", 32, 32, 0x0ADC00, 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RG, GL_UNSIGNED_BYTE, back);
  check("glGetTexImage of GL_RG", back[0] == 10 && back[1] == 220 && back[6] == 10 && back[7] == 220);
  /* Render into an R8 texture. */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, W, H, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
  check("an R8 attachment is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glClearColor(0.2f, 0.4f, 0.6f, 0.8f);
  glClear(GL_COLOR_BUFFER_BIT);
  glColor3f(0.5f, 1, 1);
  glBegin(GL_TRIANGLES);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(-1, 1);
  glEnd();
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  draw_texture();
  dump("r8-render");
  expect("drawing into R8 writes only red", 8, 8, 0x800000, 1);
  expect("glClear of R8 writes only red", 56, 56, 0x330000, 1);
  glDeleteTextures(1, &t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
}

/* Fills an RGTC1 block of 8 bytes at p: two end points and all 16
 * indices 0 (the first end point). */
static void bc4_block(GLubyte *p, int e0, int e1) {
  memset(p, 0, 8);
  p[0] = (GLubyte)e0;
  p[1] = (GLubyte)e1;
}

/* Tests the four RGTC formats with blocks of one value. */
static void test_rgtc(void) {
  GLubyte b[16];
  GLint v = 0;
  reset();
  new_texture();
  bc4_block(b, 255, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RED_RGTC1, 4, 4, 0, 8, b);
  check("RGTC1 has no error", glGetError() == GL_NO_ERROR);
  check("RGTC1 is compressed", level_param(GL_TEXTURE_COMPRESSED) == GL_TRUE);
  check("RGTC1 image size", level_param(GL_TEXTURE_COMPRESSED_IMAGE_SIZE) == 8);
  draw_texture();
  expect("RGTC1 decodes red", 32, 32, 0xFF0000, 0);
  bc4_block(b, 0x80 + 1, 0x7F); /* -127 and 127: index 0 is -127 */
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_SIGNED_RED_RGTC1, 4, 4, 0, 8, b);
  draw_texture();
  expect("a negative SIGNED_RED_RGTC1 value is 0", 32, 32, 0x000000, 0);
  bc4_block(b, 0x7F, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_SIGNED_RED_RGTC1, 4, 4, 0, 8, b);
  draw_texture();
  expect("SIGNED_RED_RGTC1 127 is 1", 32, 32, 0xFF0000, 0);
  bc4_block(b, 64, 0);
  bc4_block(b + 8, 128, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RG_RGTC2, 4, 4, 0, 16, b);
  draw_texture();
  dump("rgtc2");
  expect("RGTC2 decodes red and green", 32, 32, 0x408000, 0);
  bc4_block(b, 0x7F, 0);
  bc4_block(b + 8, 0x7F, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_SIGNED_RG_RGTC2, 4, 4, 0, 16, b);
  draw_texture();
  expect("SIGNED_RG_RGTC2", 32, 32, 0xFFFF00, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RG_RGTC2, 4, 4, 0, 8, b);
  check("a wrong RGTC2 size is GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);
  glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &v);
  check("GL_NUM_COMPRESSED_TEXTURE_FORMATS has RGTC", v >= 4);
}

/* Draws the left half of the window with the stencil test that
 * replaces the stencil value with 1, then the whole window in green
 * where the stencil value is 1. */
static void stencil_scene(void) {
  glClearColor(0, 0, 0, 1);
  glClearStencil(0);
  glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_STENCIL_TEST);
  glStencilFunc(GL_ALWAYS, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glRectf(-1, -1, 0, 1);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glStencilFunc(GL_EQUAL, 1, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  glColor3f(0, 1, 0);
  glRectf(-1, -1, 1, 1);
  glDisable(GL_STENCIL_TEST);
}

/* Tests depth-stencil textures and renderbuffers: the upload and the
 * read back of GL_UNSIGNED_INT_24_8 pixels, GL_DEPTH_STENCIL_ATTACHMENT,
 * the stencil test into a texture and a renderbuffer, glReadPixels of
 * GL_DEPTH_STENCIL, and GL_DEPTH_COMPONENT32F. */
static void test_depth_stencil(void) {
  static GLuint img[4] = {0xFFFFFF05u, 0x80000007u, 0x00000009u, 0x4000000Bu};
  static GLuint back[W * H];
  GLfloat fl[8];
  GLuint tex[2], fb, rb;
  GLint v = 0;
  reset();
  glGenTextures(2, tex);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, 2, 2, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, img);
  check("GL_DEPTH24_STENCIL8 has no error", glGetError() == GL_NO_ERROR);
  check("GL_TEXTURE_STENCIL_SIZE", level_param(GL_TEXTURE_STENCIL_SIZE) == 8);
  check("GL_TEXTURE_DEPTH_SIZE of DEPTH24_STENCIL8", level_param(GL_TEXTURE_DEPTH_SIZE) == 24);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, back);
  check("glGetTexImage of GL_DEPTH_STENCIL", back[0] == img[0] && back[1] == img[1] && back[2] == img[2] &&
                                                 back[3] == img[3]);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, fl);
  check("GL_FLOAT_32_UNSIGNED_INT_24_8_REV", fl[0] == 1.0f && ((GLuint *)fl)[1] == 5 && ((GLuint *)fl)[7] == 11);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 2, 2, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, img);
  check("GL_DEPTH_STENCIL pixels need a depth-stencil format", glGetError() == GL_INVALID_OPERATION);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_INT_24_8, img);
  check("GL_UNSIGNED_INT_24_8 needs GL_DEPTH_STENCIL", glGetError() != GL_NO_ERROR);
  /* Render into a depth-stencil texture. */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, W, H, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, NULL);
  glBindTexture(GL_TEXTURE_2D, tex[1]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[1], 0);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, tex[0], 0);
  check("a depth-stencil texture attachment is complete",
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                                        &v);
  check("GL_DEPTH_STENCIL_ATTACHMENT sets the stencil attachment", v == (GLint)tex[0]);
  glGetIntegerv(GL_STENCIL_BITS, &v);
  check("the framebuffer has stencil bits", v == 8);
  stencil_scene();
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, back);
  check("the stencil test of a texture: left", (back[32 * W + 8] & 0xFFFFFF) == 0x00FF00);
  check("the stencil test of a texture: right", (back[32 * W + 56] & 0xFFFFFF) == 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, back);
  check("the texture keeps the stencil values", (back[32 * W + 8] & 0xFF) == 1 && (back[32 * W + 56] & 0xFF) == 0);
  /* A depth-stencil renderbuffer. */
  glGenRenderbuffers(1, &rb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
  glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_STENCIL_SIZE, &v);
  check("GL_RENDERBUFFER_STENCIL_SIZE", v == 8);
  glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_DEPTH_SIZE, &v);
  check("GL_RENDERBUFFER_DEPTH_SIZE", v > 0);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
  check("a depth-stencil renderbuffer is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  stencil_scene();
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, back);
  check("the stencil test of a renderbuffer", (back[32 * W + 8] & 0xFFFFFF) == 0x00FF00 &&
                                                  (back[32 * W + 56] & 0xFFFFFF) == 0);
  glReadPixels(0, 0, W, H, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, back);
  check("glReadPixels of GL_DEPTH_STENCIL", back[32 * W + 8] == 0xFFFFFF01u && back[32 * W + 56] == 0xFFFFFF00u);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  glDeleteRenderbuffers(1, &rb);
  /* A float depth texture. */
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  fl[0] = fl[1] = fl[2] = fl[3] = 0.5f;
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 2, 2, 0, GL_DEPTH_COMPONENT, GL_FLOAT, fl);
  check("GL_DEPTH_COMPONENT32F has no error", glGetError() == GL_NO_ERROR);
  check("GL_TEXTURE_DEPTH_SIZE of DEPTH_COMPONENT32F", level_param(GL_TEXTURE_DEPTH_SIZE) == 32);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, fl + 4);
  check("GL_DEPTH_COMPONENT32F keeps the depth", fl[4] > 0.4999f && fl[4] < 0.5001f);
  glDeleteTextures(2, tex);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_rg();
  test_rgtc();
  test_depth_stencil();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl texformats\n");
  return 0;
}
