/* shaders.h - the GLSL helpers of the tests of softgl: compile a shader
 * and link a program, with the info log of a failure. Include it after
 * harness.h.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_TEST_SHADERS_H
#define SGL_TEST_SHADERS_H

/* The info log of the last shader or program that failed. */
static char info[4096];

/* Compiles a shader of type from src. Gives its name, or 0 (and writes
 * the log in info) when it does not compile. */
static GLuint shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  GLint ok = 0;
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderInfoLog(s, sizeof info, NULL, info);
    glDeleteShader(s);
    return 0;
  }
  return s;
}

/* Links a program from a vertex shader and a fragment shader (either
 * can be NULL). Gives its name, or 0 when it does not link; with quiet
 * 0, a failure is a test failure. */
static GLuint program_q(const char *vs, const char *fs, int quiet) {
  GLuint p = glCreateProgram(), v = 0, f = 0;
  GLint ok = 0;
  if (vs && !(v = shader(GL_VERTEX_SHADER, vs))) goto fail;
  if (fs && !(f = shader(GL_FRAGMENT_SHADER, fs))) goto fail;
  if (v) glAttachShader(p, v);
  if (f) glAttachShader(p, f);
  /* The shaders go with the program. */
  if (v) glDeleteShader(v);
  if (f) glDeleteShader(f);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (ok) return p;
  glGetProgramInfoLog(p, sizeof info, NULL, info);
fail:
  if (!quiet) printf("FAIL: shader or program: %s\n", info);
  if (!quiet) failures++;
  glDeleteProgram(p);
  return 0;
}

/* Links a program; a failure is a test failure. */
static inline GLuint program(const char *vs, const char *fs) { return program_q(vs, fs, 0); }

#endif
