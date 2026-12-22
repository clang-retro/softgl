/* fbowide.c - the tests of the float and integer color buffers of
 * softgl (OpenGL 3.0): a fragment shader that writes values outside
 * [0, 1] into a float texture, float blending, an integer texture with
 * exact 32-bit values, half-float renderbuffers, glClear and
 * glClearBuffer of these buffers, glClampColor, and the fixed function
 * into a float buffer.
 *
 *     fbowide [prefix]
 *
 * With a prefix, the window is also written as prefix-float.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <math.h>

#include "harness.h"
#include "shaders.h"

/* The size of the color buffers of the tests. */
#define SIZE 4

/* A vertex shader that gives the position of the vertex. */
static const char vs_pos[] =
    "#version 130\n"
    "in vec4 pos;\n"
    "void main() { gl_Position = pos; }\n";

/* Draws a quad that covers the viewport, with attribute 0 as the
 * position. */
static void quad(void) {
  glBegin(GL_QUADS);
  glVertexAttrib2f(0, -1, -1);
  glVertexAttrib2f(0, 1, -1);
  glVertexAttrib2f(0, 1, 1);
  glVertexAttrib2f(0, -1, 1);
  glEnd();
}

/* Links vs_pos with the fragment shader fs, with "pos" at attribute 0.
 * Gives the program, or 0 (a test failure). */
static GLuint frag(const char *fs) {
  GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vs_pos), f = shader(GL_FRAGMENT_SHADER, fs);
  GLint ok = 0;
  if (!v || !f) {
    printf("FAIL: shader: %s\n", info);
    failures++;
    return 0;
  }
  glAttachShader(p, v);
  glAttachShader(p, f);
  glDeleteShader(v);
  glDeleteShader(f);
  glBindAttribLocation(p, 0, "pos");
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    glGetProgramInfoLog(p, sizeof info, NULL, info);
    printf("FAIL: link: %s\n", info);
    failures++;
    return 0;
  }
  return p;
}

/* Makes a framebuffer with a SIZE x SIZE texture of internal format
 * internal as color attachment 0, and binds it. Gives the texture in
 * *tex. */
static GLuint texture_fb(GLenum internal, GLenum format, GLenum type, GLuint *tex) {
  GLuint fb;
  glGenTextures(1, tex);
  glBindTexture(GL_TEXTURE_2D, *tex);
  glTexImage2D(GL_TEXTURE_2D, 0, (GLint)internal, SIZE, SIZE, 0, format, type, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
  glViewport(0, 0, SIZE, SIZE);
  return fb;
}

/* Tells if the float a is b within 1e-6. */
static int near(GLfloat a, GLfloat b) { return fabsf(a - b) < 1e-6f; }

/* Tests a float texture as a color buffer: values outside [0, 1], float
 * blending, glClear with a color outside [0, 1], glClampColor, and a
 * quad of the fixed function. */
static void test_float(void) {
  static const char fs[] =
      "#version 130\n"
      "out vec4 color;\n"
      "void main() { color = vec4(2.5, -1.0, 0.125, 1000.0); }\n";
  GLuint tex, fb, p;
  GLfloat v[4], cv[4];
  GLint e = 0;
  reset();
  fb = texture_fb(GL_RGBA32F, GL_RGBA, GL_FLOAT, &tex);
  check("a float color buffer is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glGetIntegerv(GL_CLAMP_FRAGMENT_COLOR, &e);
  check("GL_CLAMP_FRAGMENT_COLOR is GL_FIXED_ONLY", e == GL_FIXED_ONLY);
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  quad();
  glReadPixels(1, 1, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("a float buffer keeps values outside [0, 1]", v[0] == 2.5f && v[1] == -1.0f && v[2] == 0.125f && v[3] == 1000.0f);
  /* GL_ONE, GL_ONE adds the values. */
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  quad();
  glDisable(GL_BLEND);
  glReadPixels(2, 2, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("float blending", v[0] == 5.0f && v[1] == -2.0f && v[2] == 0.25f && v[3] == 2000.0f);
  /* glClampColor clamps the fragment colors. */
  glClampColor(GL_CLAMP_FRAGMENT_COLOR, GL_TRUE);
  quad();
  glClampColor(GL_CLAMP_FRAGMENT_COLOR, GL_FIXED_ONLY);
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("GL_CLAMP_FRAGMENT_COLOR", v[0] == 1.0f && v[1] == 0.0f && v[2] == 0.125f && v[3] == 1.0f);
  glUseProgram(0);
  /* glClear keeps a color outside [0, 1]; glClampColor of the read
   * clamps it. */
  glClearColor(4.0f, 0.5f, -3.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glGetFloatv(GL_COLOR_CLEAR_VALUE, cv);
  check("glClearColor keeps 4.0", cv[0] == 4.0f);
  glReadPixels(3, 3, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("glClear of a float buffer", v[0] == 4.0f && v[1] == 0.5f && v[2] == -3.0f && v[3] == 1.0f);
  glClampColor(GL_CLAMP_READ_COLOR, GL_TRUE);
  glReadPixels(3, 3, 1, 1, GL_RGBA, GL_FLOAT, v);
  glClampColor(GL_CLAMP_READ_COLOR, GL_FIXED_ONLY);
  check("GL_CLAMP_READ_COLOR", v[0] == 1.0f && v[2] == 0.0f);
  /* The fixed function writes 8-bit values. */
  glColor4f(0.5f, 0.25f, 1.0f, 1.0f);
  glBegin(GL_QUADS);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
  glReadPixels(1, 2, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("the fixed function into a float buffer", near(v[0], 128.0f / 255.0f) && near(v[1], 64.0f / 255.0f) &&
                                                      v[2] == 1.0f);
  glClearColor(0, 0, 0, 1);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  /* The texture keeps the values, and the fixed function draws it
   * clamped to 8 bits. */
  {
    GLfloat t[SIZE * SIZE * 4];
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, t);
    check("the texture has the values", near(t[0], 128.0f / 255.0f));
  }
  glViewport(0, 0, W, H);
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
  dump("float");
  expect("the float texture in the window", 32, 32, 0x8040FF, 1);
  glDeleteTextures(1, &tex);
  glDeleteProgram(p);
  check("no error after the float buffer", glGetError() == GL_NO_ERROR);
}

/* Tests an integer texture as a color buffer: a GLSL ivec4 output keeps
 * all its 32 bits, glClearBufferiv, the color mask, and the errors of
 * glReadPixels. */
static void test_integer(void) {
  static const char fs[] =
      "#version 130\n"
      "out ivec4 color;\n"
      "void main() { color = ivec4(-7, 100000, 16777217, 2147483647); }\n";
  static const GLint clear[4] = {-2000000000, 5, 6, 7};
  GLuint tex, fb, p;
  GLint v[4];
  GLfloat f[4];
  reset();
  fb = texture_fb(GL_RGBA32I, GL_RGBA_INTEGER, GL_INT, &tex);
  check("an integer color buffer is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glClearBufferiv(GL_COLOR, 0, clear);
  glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, v);
  check("glClearBufferiv of an integer buffer", v[0] == -2000000000 && v[1] == 5 && v[2] == 6 && v[3] == 7);
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
  quad();
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glUseProgram(0);
  glReadPixels(2, 1, 1, 1, GL_RGBA_INTEGER, GL_INT, v);
  check("an integer buffer keeps 32 bits", v[0] == -7 && v[1] == 100000 && v[2] == 16777217 && v[3] == 7);
  glReadPixels(2, 1, 1, 1, GL_RGBA, GL_FLOAT, f);
  check("glReadPixels of floats from an integer buffer", glGetError() == GL_INVALID_OPERATION);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(0, 0, 1, 1, GL_RGBA_INTEGER, GL_INT, v);
  check("glReadPixels of integers from the window", glGetError() == GL_INVALID_OPERATION);
  glDeleteFramebuffers(1, &fb);
  glDeleteTextures(1, &tex);
  glDeleteProgram(p);
}

/* Tests a half-float renderbuffer and an unsigned integer renderbuffer
 * as the two draw buffers of one framebuffer. */
static void test_renderbuffers(void) {
  static const char fs[] =
      "#version 130\n"
      "out vec4 c0;\n"
      "out uvec4 c1;\n"
      "void main() { c0 = vec4(0.1, 3.0, -0.5, 65504.0); c1 = uvec4(4294967295u, 1u, 2u, 3u); }\n";
  static const GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
  GLuint rb[2], fb, p;
  GLfloat v[4];
  GLuint u[4];
  GLint bits = 0;
  reset();
  glGenRenderbuffers(2, rb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA16F, SIZE, SIZE);
  glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_RED_SIZE, &bits);
  check("GL_RENDERBUFFER_RED_SIZE of GL_RGBA16F", bits == 16);
  glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA32UI, SIZE, SIZE);
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_RENDERBUFFER, rb[1]);
  check("float and integer renderbuffers are complete",
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glDrawBuffers(2, bufs);
  glViewport(0, 0, SIZE, SIZE);
  if (!(p = frag(fs))) return;
  glBindFragDataLocation(p, 0, "c0");
  glBindFragDataLocation(p, 1, "c1");
  glLinkProgram(p);
  glUseProgram(p);
  quad();
  glUseProgram(0);
  glReadBuffer(GL_COLOR_ATTACHMENT0);
  glReadPixels(1, 1, 1, 1, GL_RGBA, GL_FLOAT, v);
  check("a half-float buffer rounds to half floats",
        fabsf(v[0] - 0.1f) < 1e-4f && v[0] != 0.1f && v[1] == 3.0f && v[2] == -0.5f && v[3] == 65504.0f);
  glReadBuffer(GL_COLOR_ATTACHMENT1);
  glReadPixels(1, 1, 1, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, u);
  check("an unsigned integer renderbuffer keeps 32 bits", u[0] == 4294967295u && u[1] == 1u && u[3] == 3u);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  glDeleteRenderbuffers(2, rb);
  glDeleteProgram(p);
  check("no error after the renderbuffers", glGetError() == GL_NO_ERROR);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_float();
  test_integer();
  test_renderbuffers();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl fbowide\n");
  return 0;
}
