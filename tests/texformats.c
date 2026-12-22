/* texformats.c - the tests of the texture formats of OpenGL 3.0 in
 * softgl: R and RG textures, RGTC compression, depth-stencil textures,
 * float depth, float and packed float textures, and integer textures.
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

/* Gives a program of a fragment shader that writes the texel of unit 0
 * at the texture coordinates of unit 0 times scale (fixed vertex
 * processing), or 0 with a failure. */
static GLuint scale_program(const char *scale) {
  char src[256];
  const char *p = src;
  GLuint s = glCreateShader(GL_FRAGMENT_SHADER), prog = glCreateProgram();
  GLint ok = 0;
  snprintf(src, sizeof src,
           "uniform sampler2D t;\nvoid main() { gl_FragColor = texture2D(t, gl_TexCoord[0].xy) * %s; }\n", scale);
  glShaderSource(s, 1, &p, NULL);
  glCompileShader(s);
  glAttachShader(prog, s);
  glDeleteShader(s);
  glLinkProgram(prog);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  check("the sampler program links", ok);
  return ok ? prog : 0;
}

/* Draws the bound 2D texture over the window with program prog. */
static void draw_with(GLuint prog) {
  glUseProgram(prog);
  tex_quad();
  glUseProgram(0);
}

/* Tests float textures: the values that glGetTexImage gives back, the
 * precision of the half and packed float formats, the clamped texels of
 * the fixed function, and the values and the linear filter of a GLSL
 * sampler. */
static void test_float(void) {
  static const GLfloat big[4] = {4.0f, 2.0f, 0.5f, 8.0f};
  static const GLfloat ramp[2] = {0.0f, 4.0f};
  static const GLfloat pk[3] = {1.5f, 3.0f, 0.25f};
  GLfloat back[16];
  GLuint packed = 0, prog;
  GLint v = 0;
  reset();
  new_texture();
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, big);
  check("GL_RGBA32F has no error", glGetError() == GL_NO_ERROR);
  check("GL_RGBA32F red size", level_param(GL_TEXTURE_RED_SIZE) == 32);
  check("GL_RGBA32F red type", level_param(GL_TEXTURE_RED_TYPE) == GL_FLOAT);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, back);
  check("GL_RGBA32F keeps the values", back[0] == 4.0f && back[1] == 2.0f && back[2] == 0.5f && back[3] == 8.0f);
  /* The fixed function gets the values clamped to 0 to 1. */
  draw_texture();
  expect("the fixed function clamps a float texel", 32, 32, 0xFFFF80, 1);
  /* A sampler gets the values: 4, 2 and 0.5 times 0.25. */
  prog = scale_program("0.25");
  draw_with(prog);
  dump("float-sampler");
  expect("a sampler of GL_RGBA32F", 32, 32, 0xFF8020, 1);
  /* GL_RGBA16F keeps half floats. */
  back[0] = 0.1f;
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 0, GL_RED, GL_FLOAT, back);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, back + 4);
  check("GL_RGBA16F rounds to a half float", back[4] > 0.09997f && back[4] < 0.09998f && back[7] == 1.0f);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_HALF_FLOAT, &v);
  check("glGetTexImage of GL_HALF_FLOAT", (v & 0xFFFF) == 0x2E66);
  /* The packed float formats. */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, 1, 1, 0, GL_RGB, GL_FLOAT, pk);
  check("GL_R11F_G11F_B10F has no error", glGetError() == GL_NO_ERROR);
  check("GL_R11F_G11F_B10F blue size", level_param(GL_TEXTURE_BLUE_SIZE) == 10);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, &packed);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, 1, 1, 0, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, &packed);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back);
  check("GL_UNSIGNED_INT_10F_11F_11F_REV round trip", back[0] == 1.5f && back[1] == 3.0f && back[2] == 0.25f);
  back[0] = 1.0f;
  back[1] = 2.0f;
  back[2] = 3.0f;
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB9_E5, 1, 1, 0, GL_RGB, GL_FLOAT, back);
  check("GL_TEXTURE_SHARED_SIZE", level_param(GL_TEXTURE_SHARED_SIZE) == 5);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, back + 4);
  check("GL_RGB9_E5 keeps the values", back[4] == 1.0f && back[5] == 2.0f && back[6] == 3.0f);
  /* The linear filter of a sampler mixes the floats: the middle of 0 and
   * 4 is 2 (times 0.25). */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 2, 1, 0, GL_RED, GL_FLOAT, ramp);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  check("GL_R32F green type", level_param(GL_TEXTURE_GREEN_TYPE) == GL_NONE);
  draw_with(prog);
  expect("the linear filter of a float texture", 32, 32, 0x810000, 2);
  /* Render into a half-float texture: the values have 8 bits. */
  {
    GLuint fb;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, W, H, 0, GL_RGBA, GL_FLOAT, NULL);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    {
      GLint name = 0;
      glGetIntegerv(GL_TEXTURE_BINDING_2D, &name);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)name, 0);
    }
    check("a float texture attachment is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glClearColor(1, 0.5f, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fb);
    glClearColor(0, 0, 0, 1);
    {
      static GLfloat img[W * H * 4];
      glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, img);
      check("drawing into a float texture", img[0] == 1.0f && img[1] > 0.49f && img[1] < 0.51f && img[2] == 0.0f);
    }
  }
  glDeleteProgram(prog);
  check("the float tests have no error", glGetError() == GL_NO_ERROR);
}

/* Tests integer textures: the integer pixel formats, the clamp to the
 * size of the format, the errors, and a GLSL sampler that gives the
 * integers. */
static void test_integer(void) {
  static const GLubyte u8[4] = {200, 100, 50, 255};
  static const GLint big[4] = {1000, -1000, -5, 7};
  GLint back[4];
  GLuint prog;
  reset();
  new_texture();
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, u8);
  check("GL_RGBA8UI has no error", glGetError() == GL_NO_ERROR);
  check("GL_RGBA8UI red type", level_param(GL_TEXTURE_RED_TYPE) == GL_UNSIGNED_INT);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, back);
  check("GL_RGBA8UI keeps the integers", back[0] == 200 && back[1] == 100 && back[2] == 50 && back[3] == 255);
  prog = scale_program("(1.0 / 255.0)");
  draw_with(prog);
  dump("integer-sampler");
  expect("a sampler of GL_RGBA8UI", 32, 32, 0xC86432, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, u8);
  check("an integer texture needs integer pixels", glGetError() == GL_INVALID_OPERATION);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, u8);
  check("integer pixels need an integer texture", glGetError() == GL_INVALID_OPERATION);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8I, 1, 1, 0, GL_RGBA_INTEGER, GL_INT, big);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, back);
  check("GL_RGBA8I clamps the integers", back[0] == 127 && back[1] == -128 && back[2] == -5 && back[3] == 7);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32I, 1, 1, 0, GL_RG_INTEGER, GL_INT, big);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_INT, back);
  check("GL_RG32I", back[0] == 1000 && back[1] == -1000 && back[2] == 0 && back[3] == 1);
  {
    static const GLint border[4] = {300, -2, 0, 9};
    GLuint ub[4];
    glTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glGetTexParameterIiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, back);
    check("glTexParameterIiv keeps the integers", back[0] == 300 && back[1] == -2 && back[3] == 9);
    glGetTexParameterIuiv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, ub);
    check("glGetTexParameterIuiv", ub[0] == 300 && ub[1] == 0);
  }
  glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, back);
  check("glReadPixels of integers is GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glDeleteProgram(prog);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_rg();
  test_rgtc();
  test_depth_stencil();
  test_float();
  test_integer();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl texformats\n");
  return 0;
}
