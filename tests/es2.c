/* es2.c - the tests of OpenGL ES 2.0 in softgl, through EGL: the
 * strings, GLSL ES 1.00 (the precision qualifiers, GL_ES and #version
 * 100), GL_FIXED and half-float attributes, a framebuffer object with
 * the names of OpenGL ES 2.0, vertex array objects, the shader precision
 * formats and the limits.
 *
 * This test uses only the headers <GLES2/gl2ext.h> and <EGL/egl.h>, thus
 * it also shows that those headers are complete.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <EGL/egl.h>
#include <GLES2/gl2ext.h>
#include <stdio.h>
#include <string.h>

#define W 32
#define H 32

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

/* Gives the RGB value of the pixel at x, y of the current framebuffer. */
static unsigned read_rgb(int x, int y) {
  GLubyte p[4] = {0, 0, 0, 0};
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return (unsigned)p[0] << 16 | (unsigned)p[1] << 8 | p[2];
}

/* Compiles a shader of type from src. Gives the shader, or 0 (and
 * writes the log) when the compilation fails and want_ok is 1. */
static GLuint compile(GLenum type, const char *src, int want_ok) {
  GLuint s = glCreateShader(type);
  GLint ok = 0;
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok && want_ok) {
    char log[512];
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    printf("compile log: %s\n", log);
  }
  if (!ok) {
    glDeleteShader(s);
    return 0;
  }
  return s;
}

/* Links a program from a vertex and a fragment shader, with attribute
 * 0 named "pos" and attribute 1 named "col". */
static GLuint link(const char *vs, const char *fs) {
  GLuint p = glCreateProgram(), v = compile(GL_VERTEX_SHADER, vs, 1), f = compile(GL_FRAGMENT_SHADER, fs, 1);
  GLint ok = 0;
  if (!v || !f) return 0;
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "pos");
  glBindAttribLocation(p, 1, "col");
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  return ok ? p : 0;
}

/* A vertex shader of GLSL ES 1.00 with precision qualifiers. */
static const char kVS[] =
    "#version 100\n"
    "attribute highp vec2 pos;\n"
    "attribute mediump vec4 col;\n"
    "varying lowp vec4 v_col;\n"
    "void main() { v_col = col; gl_Position = vec4(pos, 0.0, 1.0); }\n";

/* A fragment shader with a default precision and a uniform. */
static const char kFS[] =
    "precision mediump float;\n"
    "#ifndef GL_ES\n"
    "#error GL_ES is not defined\n"
    "#endif\n"
    "varying lowp vec4 v_col;\n"
    "uniform mediump float scale;\n"
    "highp vec4 shade(in lowp vec4 c) { return c * scale; }\n"
    "void main() { gl_FragColor = shade(v_col); }\n";

/* Tests the strings, the limits and the precision formats of an OpenGL
 * ES 2.0 context. */
static void test_strings(void) {
  const char *v = (const char *)glGetString(GL_VERSION);
  const char *sl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
  const char *e = (const char *)glGetString(GL_EXTENSIONS);
  GLint n = 0, range[2] = {0, 0}, prec = -1;
  GLboolean compiler = GL_FALSE;
  check("GL_VERSION is OpenGL ES 2.0", v && strncmp(v, "OpenGL ES 2.0", 13) == 0);
  check("GL_SHADING_LANGUAGE_VERSION is GLSL ES 1.00", sl && strncmp(sl, "OpenGL ES GLSL ES 1.00", 22) == 0);
  check("GL_EXTENSIONS has GL_OES_vertex_array_object", e && strstr(e, "GL_OES_vertex_array_object") != NULL);
  glGetIntegerv(GL_MAX_VARYING_VECTORS, &n);
  check("GL_MAX_VARYING_VECTORS is 8 or more", n >= 8);
  glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &n);
  check("GL_MAX_FRAGMENT_UNIFORM_VECTORS is 16 or more", n >= 16);
  glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &n);
  check("GL_MAX_VERTEX_UNIFORM_VECTORS is 128 or more", n >= 128);
  glGetBooleanv(GL_SHADER_COMPILER, &compiler);
  check("GL_SHADER_COMPILER", compiler == GL_TRUE);
  glGetIntegerv(GL_NUM_SHADER_BINARY_FORMATS, &n);
  check("GL_NUM_SHADER_BINARY_FORMATS is 0", n == 0);
  glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &prec);
  check("the precision of highp float", range[0] == 127 && range[1] == 127 && prec == 23);
  glGetShaderPrecisionFormat(GL_VERTEX_SHADER, GL_LOW_INT, range, &prec);
  check("the precision of lowp int", range[0] >= 8 && prec == 0);
  glGetShaderPrecisionFormat(GL_VERTEX_SHADER, GL_VERTEX_SHADER, range, &prec);
  check("glGetShaderPrecisionFormat of a bad type", glGetError() == GL_INVALID_ENUM);
  glShaderBinary(0, NULL, 0, NULL, 0);
  check("glShaderBinary has no formats", glGetError() == GL_INVALID_ENUM);
  glReleaseShaderCompiler();
  check("no error after the strings", glGetError() == GL_NO_ERROR);
}

/* Tests the compiler: the versions, the precision statements and the
 * extension of the derivatives. */
static void test_compiler(void) {
  static const char v110[] = "#version 110\nvoid main() { gl_Position = vec4(0.0); }\n";
  static const char badprec[] = "precision highp vec4;\nvoid main() { gl_FragColor = vec4(0.0); }\n";
  static const char deriv[] =
      "#extension GL_OES_standard_derivatives : require\n"
      "precision highp float;\n"
      "varying vec2 t;\n"
      "void main() {\n"
      "#ifdef GL_OES_standard_derivatives\n"
      "  gl_FragColor = vec4(dFdx(t.x), dFdy(t.y), fwidth(t.x), 1.0);\n"
      "#endif\n"
      "}\n";
  static const char limits[] =
      "void main() { gl_Position = vec4(float(gl_MaxVaryingVectors + gl_MaxVertexUniformVectors"
      " + gl_MaxFragmentUniformVectors)); }\n";
  GLuint s;
  check("#version 110 is not GLSL ES", compile(GL_VERTEX_SHADER, v110, 0) == 0);
  check("a precision of vec4 is an error", compile(GL_FRAGMENT_SHADER, badprec, 0) == 0);
  s = compile(GL_FRAGMENT_SHADER, deriv, 1);
  check("GL_OES_standard_derivatives", s != 0);
  glDeleteShader(s);
  s = compile(GL_VERTEX_SHADER, limits, 1);
  check("the GLSL ES limits", s != 0);
  glDeleteShader(s);
}

/* Tests a draw with a GLSL ES program: the positions come from a
 * GL_FIXED array in a vertex array object, the colors from a half-float
 * array. */
static void test_draw(void) {
  static const GLfixed pos[8] = {-0x10000, -0x10000, 0x10000, -0x10000, -0x10000, 0x10000, 0x10000, 0x10000};
  /* 1.0, 0.5, 0.0, 1.0 as 16-bit floats, for each vertex. */
  static const GLushort col[16] = {0x3C00, 0x3800, 0, 0x3C00, 0x3C00, 0x3800, 0, 0x3C00,
                                   0x3C00, 0x3800, 0, 0x3C00, 0x3C00, 0x3800, 0, 0x3C00};
  GLuint prog = link(kVS, kFS), vao = 0;
  GLint bound = -1;
  check("the GLSL ES program links", prog != 0);
  if (!prog) return;
  glGenVertexArraysOES(1, &vao);
  glBindVertexArrayOES(vao);
  glGetIntegerv(GL_VERTEX_ARRAY_BINDING_OES, &bound);
  check("GL_VERTEX_ARRAY_BINDING_OES", bound == (GLint)vao);
  glVertexAttribPointer(0, 2, GL_FIXED, GL_FALSE, 0, pos);
  glVertexAttribPointer(1, 4, GL_HALF_FLOAT_OES, GL_FALSE, 0, col);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glBindVertexArrayOES(0);
  glViewport(0, 0, W, H);
  glClearColor(0, 0, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glUseProgram(prog);
  glUniform1f(glGetUniformLocation(prog, "scale"), 1.0f);
  glBindVertexArrayOES(vao);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  check("the GLSL ES draw", read_rgb(W / 2, H / 2) == 0xFF8000 || read_rgb(W / 2, H / 2) == 0xFF7F00);
  check("no error after the draw", glGetError() == GL_NO_ERROR);
  /* Render to a texture with the names of OpenGL ES 2.0. */
  {
    GLuint fbo, tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    check("the framebuffer is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, 8, 8);
    glUniform1f(glGetUniformLocation(prog, "scale"), 0.5f);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    check("the draw into the texture", (read_rgb(4, 4) >> 16) >= 0x7F && (read_rgb(4, 4) >> 16) <= 0x80);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
  }
  /* A program from the binary of the program. */
  {
    unsigned char bin[4096];
    GLint len = 0, ok = 0;
    GLsizei got = 0;
    GLenum fmt = 0;
    GLuint copy = glCreateProgram();
    glGetProgramiv(prog, GL_PROGRAM_BINARY_LENGTH_OES, &len);
    check("GL_PROGRAM_BINARY_LENGTH_OES", len > 0 && len <= (GLint)sizeof bin);
    glGetProgramBinaryOES(prog, sizeof bin, &got, &fmt, bin);
    check("glGetProgramBinaryOES", got == len);
    glProgramBinaryOES(copy, fmt, bin, got);
    glGetProgramiv(copy, GL_LINK_STATUS, &ok);
    check("glProgramBinaryOES links", ok == GL_TRUE);
    glUseProgram(copy);
    glUniform1f(glGetUniformLocation(copy, "scale"), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(0, 0, W, H);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    check("the draw of the program from the binary", (read_rgb(W / 2, H / 2) >> 16) == 0xFF);
    glGetProgramBinaryOES(prog, 4, &got, &fmt, bin);
    check("glGetProgramBinaryOES with a small buffer", glGetError() == GL_INVALID_OPERATION);
    glUseProgram(0);
    glDeleteProgram(copy);
  }
  glBindVertexArrayOES(0);
  glDeleteVertexArraysOES(1, &vao);
  glUseProgram(0);
  glDeleteProgram(prog);
}

/* Tests #version 100 in an OpenGL context. */
static void test_desktop(EGLDisplay dpy, EGLConfig cfg, EGLSurface pb) {
  GLuint s;
  EGLContext ctx;
  eglBindAPI(EGL_OPENGL_API);
  ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, NULL);
  eglMakeCurrent(dpy, pb, pb, ctx);
  s = compile(GL_FRAGMENT_SHADER, kFS, 0);
  check("a shader with no #version in OpenGL is not GLSL ES", s == 0);
  s = compile(GL_VERTEX_SHADER, kVS, 1);
  check("#version 100 in an OpenGL context", s != 0);
  glDeleteShader(s);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(dpy, ctx);
  eglBindAPI(EGL_OPENGL_ES_API);
}

/* Runs the tests on an OpenGL ES 2.0 context of EGL. */
int main(void) {
  static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                EGL_SAMPLES, 0, EGL_NONE};
  static const EGLint size[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
  static const EGLint es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
  EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLConfig cfg;
  EGLSurface pb;
  EGLContext ctx;
  EGLint n = 0, v = 0;
  eglInitialize(dpy, NULL, NULL);
  check("eglChooseConfig of EGL_OPENGL_ES2_BIT", eglChooseConfig(dpy, want, &cfg, 1, &n) && n == 1);
  pb = eglCreatePbufferSurface(dpy, cfg, size);
  ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, es2);
  check("an OpenGL ES 2.0 context", ctx != EGL_NO_CONTEXT);
  check("EGL_CONTEXT_CLIENT_VERSION is 2", eglQueryContext(dpy, ctx, EGL_CONTEXT_CLIENT_VERSION, &v) && v == 2);
  if (!eglMakeCurrent(dpy, pb, pb, ctx)) {
    printf("FAIL: no context\n");
    return 1;
  }
  test_strings();
  test_compiler();
  test_draw();
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroyContext(dpy, ctx);
  test_desktop(dpy, cfg, pb);
  eglDestroySurface(dpy, pb);
  eglTerminate(dpy);
  eglReleaseThread();
  if (failures) return 1;
  printf("PASS softgl es2\n");
  return 0;
}
