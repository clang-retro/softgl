/* sc2.c - the tests of the OpenGL SC 2.0 context and header of softgl:
 * the strings, program binaries (glProgramBinary), immutable textures
 * (glTexStorage2D) and the robust functions (glReadnPixels,
 * glGetnUniformfv and glGetGraphicsResetStatus).
 *
 * OpenGL SC 2.0 has no shader compiler: a program comes from a binary.
 * This test makes a binary in the format of softgl, as an offline tool
 * does. The test uses only the header <GLSC2/glsc2.h>, thus it also
 * shows that the header is complete.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GLSC2/glsc2.h>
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

/* A program binary that is made. */
typedef struct blob {
  unsigned char b[2048];
  size_t n;
} blob;

/* Adds the 32-bit value v to the binary. */
static void put_u32(blob *o, uint32_t v) {
  memcpy(o->b + o->n, &v, 4);
  o->n += 4;
}

/* Adds the text s with its length, padded to 4 bytes. */
static void put_text(blob *o, const char *s) {
  size_t n = strlen(s);
  put_u32(o, (uint32_t)n);
  memset(o->b + o->n, 0, (n + 3) & ~(size_t)3);
  memcpy(o->b + o->n, s, n);
  o->n += (n + 3) & ~(size_t)3;
}

/* Makes the binary of a program: attribute 0 is "pos", and the shaders
 * are GLSL ES 1.00 (refer to "Program binaries" in docs/opengl-es.md). */
static void make_blob(blob *o) {
  static const char vs[] = "attribute vec2 pos;\nvoid main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
  static const char fs[] = "precision mediump float;\nuniform vec4 color;\nvoid main() { gl_FragColor = color; }\n";
  o->n = 0;
  put_u32(o, 0x424C4753u); /* "SGLB" */
  put_u32(o, 1);
  put_u32(o, 1);           /* one binding */
  put_u32(o, 0);
  put_text(o, "pos");
  put_u32(o, 2);           /* two shaders */
  put_u32(o, 0);
  put_u32(o, 1);
  put_text(o, vs);
  put_u32(o, 1);
  put_u32(o, 1);
  put_text(o, fs);
}

/* Tests the strings and the queries of an OpenGL SC 2.0 context. */
static void test_strings(void) {
  const char *v = (const char *)glGetString(GL_VERSION);
  const char *sl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
  GLint n = 0, fmt = 0;
  check("GL_VERSION is OpenGL SC 2.0", v && strncmp(v, "OpenGL SC 2.0", 13) == 0);
  check("GL_SHADING_LANGUAGE_VERSION", sl && strstr(sl, "1.00") != NULL);
  glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &n);
  glGetIntegerv(GL_PROGRAM_BINARY_FORMATS, &fmt);
  check("one program binary format", n == 1 && fmt == SGL_PROGRAM_BINARY_FORMAT);
  check("glGetGraphicsResetStatus", glGetGraphicsResetStatus() == GL_NO_ERROR);
}

/* Tests a program from a binary: a draw, the robust reads, and binaries
 * that are not correct. */
static void test_program(void) {
  static const GLfloat quad[8] = {-1, -1, 1, -1, -1, 1, 1, 1};
  blob o;
  GLuint prog = glCreateProgram();
  GLint ok = 0, loc;
  GLubyte px[4] = {0, 0, 0, 0};
  GLfloat got[4] = {0, 0, 0, 0};
  make_blob(&o);
  glProgramBinary(prog, SGL_PROGRAM_BINARY_FORMAT, o.b, (GLsizei)o.n);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  check("glProgramBinary links", ok == GL_TRUE);
  glUseProgram(prog);
  loc = glGetUniformLocation(prog, "color");
  glUniform4f(loc, 0.0f, 1.0f, 0.0f, 1.0f);
  glViewport(0, 0, W, H);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
  glEnableVertexAttribArray(0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glReadnPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, px);
  check("the draw of the binary program", px[0] == 0 && px[1] == 255 && px[2] == 0);
  glReadnPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 3, px);
  check("glReadnPixels with a small buffer", glGetError() == GL_INVALID_OPERATION);
  glGetnUniformfv(prog, loc, sizeof got, got);
  check("glGetnUniformfv", got[1] == 1.0f && glGetError() == GL_NO_ERROR);
  glGetnUniformfv(prog, loc, 8, got);
  check("glGetnUniformfv with a small buffer", glGetError() == GL_INVALID_OPERATION);
  /* A binary that is not correct makes the link fail, with no error. */
  o.b[0] ^= 0xFF;
  glProgramBinary(prog, SGL_PROGRAM_BINARY_FORMAT, o.b, (GLsizei)o.n);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  check("a bad binary does not link", ok == GL_FALSE && glGetError() == GL_NO_ERROR);
  o.b[0] ^= 0xFF;
  glProgramBinary(prog, SGL_PROGRAM_BINARY_FORMAT, o.b, (GLsizei)o.n - 8);
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  check("a short binary does not link", ok == GL_FALSE);
  glProgramBinary(prog, 0x1234, o.b, (GLsizei)o.n);
  check("another format is GL_INVALID_ENUM", glGetError() == GL_INVALID_ENUM);
  glDisableVertexAttribArray(0);
  glUseProgram(0);
}

/* Tests an immutable texture of glTexStorage2D. */
static void test_storage(void) {
  static const GLubyte red[4 * 4 * 4] = {255, 0, 0, 255};
  GLuint tex;
  GLint imm = 0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 4, GL_RGBA8, 4, 4);
  check("glTexStorage2D of 4 levels of 4 x 4 is too many", glGetError() == GL_INVALID_VALUE);
  glTexStorage2D(GL_TEXTURE_2D, 3, GL_RGBA8, 4, 4);
  check("glTexStorage2D", glGetError() == GL_NO_ERROR);
  glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, &imm);
  check("GL_TEXTURE_IMMUTABLE_FORMAT", imm == GL_TRUE);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
  check("glTexSubImage2D of an immutable texture", glGetError() == GL_NO_ERROR);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
  check("glTexStorage2D two times", glGetError() == GL_INVALID_OPERATION);
  /* The R8 and RG8 formats of OpenGL SC 2.0 (it has no glDeleteTextures). */
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, 4, 4);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RED, GL_UNSIGNED_BYTE, red);
  check("glTexStorage2D of GL_R8", glGetError() == GL_NO_ERROR);
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RG8, 4, 4);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 2, GL_RG, GL_UNSIGNED_BYTE, red);
  check("glTexStorage2D of GL_RG8", glGetError() == GL_NO_ERROR);
}

/* Runs the tests on an OpenGL SC 2.0 context. */
int main(void) {
  sgl_context *ctx = sgl_create_sc_context(NULL, 2);
  if (!ctx || !sgl_set_buffer(ctx, W, H, pixels, W) || !sgl_make_current(ctx)) {
    printf("FAIL: no context\n");
    return 1;
  }
  test_strings();
  test_program();
  test_storage();
  sgl_make_current(NULL);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl sc2\n");
  return 0;
}
