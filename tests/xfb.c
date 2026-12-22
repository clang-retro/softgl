/* xfb.c - the tests of transform feedback of OpenGL 3.0
 * (GL_EXT_transform_feedback) in softgl: interleaved and separate
 * buffers, the order of the vertices of strips and loops, buffer
 * ranges, a full buffer, the primitive queries, GL_RASTERIZER_DISCARD
 * and the errors.
 *
 *     xfb [prefix]
 *
 * With a prefix, the scene of GL_RASTERIZER_DISCARD is also written as
 * prefix-discard.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>

#include <GL/glext.h>

#include "harness.h"

/* The vertex shader: a captures 2 * xyz of the vertex, b captures x +
 * 10, and gl_TexCoord[1] captures the color. */
static const char vs_src[] =
    "varying vec3 a;\n"
    "varying float b;\n"
    "void main() {\n"
    "  a = gl_Vertex.xyz * 2.0;\n"
    "  b = gl_Vertex.x + 10.0;\n"
    "  gl_TexCoord[1] = gl_Color;\n"
    "  gl_Position = gl_Vertex;\n"
    "}\n";
static const char fs_src[] = "void main() { gl_FragColor = vec4(1.0); }\n";

/* Gives a shader of type from src, or 0. */
static GLuint shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  GLint ok = 0;
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  check("the shader compiles", ok);
  return s;
}

/* Gives a program of the test shaders that captures the n varyings of
 * names with mode, linked. *linked gives the link status. */
static GLuint program(const char *const *names, int n, GLenum mode, GLint *linked) {
  GLuint p = glCreateProgram();
  GLuint vs = shader(GL_VERTEX_SHADER, vs_src), fs = shader(GL_FRAGMENT_SHADER, fs_src);
  glAttachShader(p, vs);
  glAttachShader(p, fs);
  glDeleteShader(vs);
  glDeleteShader(fs);
  glTransformFeedbackVaryings(p, n, names, mode);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, linked);
  return p;
}

/* Gives a buffer of bytes, filled with -1. */
static GLuint buffer(int bytes) {
  GLuint b;
  GLfloat fill[256];
  int i;
  for (i = 0; i < 256; i++) fill[i] = -1.0f;
  glGenBuffers(1, &b);
  glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, b);
  glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, fill, GL_STATIC_READ);
  return b;
}

/* Reads n floats of buffer b from offset (bytes). */
static void read_floats(GLuint b, int offset, int n, GLfloat *out) {
  glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, b);
  glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, offset, n * (int)sizeof(GLfloat), out);
}

/* Tells if the n floats at got are the floats of want. */
static int same(const GLfloat *got, const GLfloat *want, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (fabsf(got[i] - want[i]) > 1e-5f) return 0;
  return 1;
}

/* The 4 vertices of a strip: (x, y) of each. */
static const GLfloat strip[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};

/* Gives the result of query q. */
static GLuint result(GLuint q) {
  GLuint v = 0;
  glGetQueryObjectuiv(q, GL_QUERY_RESULT, &v);
  return v;
}

/* Tests GL_INTERLEAVED_ATTRIBS: gl_Position, a and b of the triangles
 * of a strip, in the order of the strip, and the queries. Then a buffer
 * with space for one triangle. */
static void test_interleaved(void) {
  static const char *const names[] = {"gl_Position", "a", "b"};
  /* The vertices of the triangles of the strip: 0 1 2, then 2 1 3. */
  static const int order[6] = {0, 1, 2, 2, 1, 3};
  GLfloat got[48], want[48];
  GLuint p, buf, q[2];
  GLint linked = 0, v = 0;
  GLsizei len = 0, size = 0;
  GLenum type = 0;
  char name[32];
  int i;
  reset();
  p = program(names, 3, GL_INTERLEAVED_ATTRIBS, &linked);
  check("a program with transform feedback links", linked);
  glGetProgramiv(p, GL_TRANSFORM_FEEDBACK_VARYINGS, &v);
  check("GL_TRANSFORM_FEEDBACK_VARYINGS", v == 3);
  glGetProgramiv(p, GL_TRANSFORM_FEEDBACK_VARYING_MAX_LENGTH, &v);
  check("GL_TRANSFORM_FEEDBACK_VARYING_MAX_LENGTH", v == 12);
  glGetProgramiv(p, GL_TRANSFORM_FEEDBACK_BUFFER_MODE, &v);
  check("GL_TRANSFORM_FEEDBACK_BUFFER_MODE", v == GL_INTERLEAVED_ATTRIBS);
  glGetTransformFeedbackVarying(p, 1, sizeof name, &len, &size, &type, name);
  check("glGetTransformFeedbackVarying", strcmp(name, "a") == 0 && len == 1 && size == 1 && type == GL_FLOAT_VEC3);
  buf = buffer(8 * 6 * 4);
  glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
  glGetIntegeri_v(GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, 0, &v);
  check("GL_TRANSFORM_FEEDBACK_BUFFER_BINDING", v == (GLint)buf);
  glGenQueries(2, q);
  glUseProgram(p);
  glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
  glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[1]);
  glBeginTransformFeedback(GL_TRIANGLES);
  check("glBeginTransformFeedback", glGetError() == GL_NO_ERROR);
  glUseProgram(0);
  check("glUseProgram during transform feedback", glGetError() == GL_INVALID_OPERATION);
  glBegin(GL_LINES);
  check("a mode that does not agree", glGetError() == GL_INVALID_OPERATION);
  glBegin(GL_TRIANGLE_STRIP);
  for (i = 0; i < 4; i++) glVertex2fv(strip[i]);
  glEnd();
  glEndTransformFeedback();
  glEndQuery(GL_PRIMITIVES_GENERATED);
  glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
  check("GL_PRIMITIVES_GENERATED", result(q[0]) == 2);
  check("GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN", result(q[1]) == 2);
  expect("the strip is drawn", 32, 32, 0xFFFFFF, 0);
  for (i = 0; i < 6; i++) {
    const GLfloat *s = strip[order[i]];
    GLfloat *w = want + i * 8;
    w[0] = s[0], w[1] = s[1], w[2] = 0, w[3] = 1;
    w[4] = s[0] * 2, w[5] = s[1] * 2, w[6] = 0;
    w[7] = s[0] + 10;
  }
  read_floats(buf, 0, 48, got);
  check("the interleaved vertices of a strip", same(got, want, 48));
  /* Space for one triangle: the second is not written. */
  glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 8 * 4 * 4, NULL, GL_STATIC_READ);
  glBeginQuery(GL_PRIMITIVES_GENERATED, q[0]);
  glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q[1]);
  glBeginTransformFeedback(GL_TRIANGLES);
  glBegin(GL_TRIANGLE_STRIP);
  for (i = 0; i < 4; i++) glVertex2fv(strip[i]);
  glEnd();
  glEndTransformFeedback();
  glEndQuery(GL_PRIMITIVES_GENERATED);
  glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
  check("a full buffer: GL_PRIMITIVES_GENERATED", result(q[0]) == 2);
  check("a full buffer: GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN", result(q[1]) == 1);
  read_floats(buf, 0, 24, got);
  check("a full buffer keeps the first triangle", same(got, want, 24));
  glUseProgram(0);
  glDeleteQueries(2, q);
  glDeleteBuffers(1, &buf);
  glGetIntegeri_v(GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, 0, &v);
  check("glDeleteBuffers unbinds the buffer", v == 0);
  glDeleteProgram(p);
}

/* Tests GL_SEPARATE_ATTRIBS with a range of a buffer, the lines of a
 * loop, gl_TexCoord[1], and GL_RASTERIZER_DISCARD. */
static void test_separate(void) {
  static const char *const names[] = {"b", "gl_TexCoord[1]"};
  static const GLfloat xs[3] = {-0.5f, 0.5f, 0.0f};
  /* The vertices of the lines of the loop: 0 1, 1 2, 2 0. */
  static const int order[6] = {0, 1, 1, 2, 2, 0};
  GLfloat got[24];
  GLuint p, buf[2], q;
  GLint linked = 0, v = 0;
  int i, ok = 1;
  reset();
  p = program(names, 2, GL_SEPARATE_ATTRIBS, &linked);
  check("a program with separate attributes links", linked);
  buf[0] = buffer(64);
  buf[1] = buffer(256);
  glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf[0]);
  glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 1, buf[1], 16, 96);
  glGetIntegeri_v(GL_TRANSFORM_FEEDBACK_BUFFER_START, 1, &v);
  check("GL_TRANSFORM_FEEDBACK_BUFFER_START", v == 16);
  glGetIntegeri_v(GL_TRANSFORM_FEEDBACK_BUFFER_SIZE, 1, &v);
  check("GL_TRANSFORM_FEEDBACK_BUFFER_SIZE", v == 96);
  glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 1, buf[1], 2, 96);
  check("a range that is not a multiple of 4", glGetError() == GL_INVALID_VALUE);
  glGenQueries(1, &q);
  glUseProgram(p);
  glEnable(GL_RASTERIZER_DISCARD);
  check("glIsEnabled(GL_RASTERIZER_DISCARD)", glIsEnabled(GL_RASTERIZER_DISCARD));
  glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q);
  glBeginTransformFeedback(GL_LINES);
  glBegin(GL_LINE_LOOP);
  for (i = 0; i < 3; i++) {
    glColor4f((GLfloat)i, 0.25f, 0.5f, 0.75f);
    glVertex2f(xs[i], 0.0f);
  }
  glEnd();
  glEndTransformFeedback();
  glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
  glDisable(GL_RASTERIZER_DISCARD);
  dump("discard");
  expect("GL_RASTERIZER_DISCARD draws nothing", 32, 32, 0x000000, 0);
  check("the lines of a loop", result(q) == 3);
  read_floats(buf[0], 0, 6, got);
  for (i = 0; i < 6; i++) ok &= fabsf(got[i] - (xs[order[i]] + 10.0f)) < 1e-5f;
  check("the separate buffer of b", ok);
  read_floats(buf[1], 0, 4, got);
  check("a range starts at its offset", got[0] == -1.0f && got[3] == -1.0f);
  read_floats(buf[1], 16, 24, got);
  for (i = 0, ok = 1; i < 6; i++) {
    GLfloat w[4];
    w[0] = (GLfloat)order[i]; /* the attribute is not clamped */
    w[1] = 0.25f, w[2] = 0.5f, w[3] = 0.75f;
    ok &= same(got + i * 4, w, 4);
  }
  check("the separate buffer of gl_TexCoord[1]", ok);
  glUseProgram(0);
  glDeleteQueries(1, &q);
  glDeleteBuffers(2, buf);
  glDeleteProgram(p);
}

/* Tests the errors of the link and of glBeginTransformFeedback. */
static void test_errors(void) {
  static const char *const bad[] = {"nothing"};
  static const char *const twice[] = {"a", "a"};
  static const char *const five[] = {"a", "b", "gl_Position", "gl_TexCoord[0]", "gl_FrontColor"};
  static const char *const pos[] = {"gl_Position"};
  GLuint p;
  GLint linked = 1, v = 0;
  p = program(bad, 1, GL_INTERLEAVED_ATTRIBS, &linked);
  check("a varying that is not in the shader does not link", !linked);
  glDeleteProgram(p);
  p = program(twice, 2, GL_INTERLEAVED_ATTRIBS, &linked);
  check("a varying two times does not link", !linked);
  glDeleteProgram(p);
  p = glCreateProgram();
  glTransformFeedbackVaryings(p, 5, five, GL_SEPARATE_ATTRIBS);
  check("more than 4 separate attributes", glGetError() == GL_INVALID_VALUE);
  glTransformFeedbackVaryings(p, 1, pos, GL_POINTS);
  check("a buffer mode that is not correct", glGetError() == GL_INVALID_ENUM);
  glDeleteProgram(p);
  glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &v);
  check("GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS", v == 4);
  glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS, &v);
  check("GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS", v == 64);
  p = program(pos, 1, GL_INTERLEAVED_ATTRIBS, &linked);
  glUseProgram(p);
  glBeginTransformFeedback(GL_POINTS);
  check("glBeginTransformFeedback with no buffer", glGetError() == GL_INVALID_OPERATION);
  glBeginTransformFeedback(GL_QUADS);
  check("glBeginTransformFeedback of GL_QUADS", glGetError() == GL_INVALID_ENUM);
  glEndTransformFeedback();
  check("glEndTransformFeedback when it is not active", glGetError() == GL_INVALID_OPERATION);
  glUseProgram(0);
  glBeginTransformFeedback(GL_POINTS);
  check("glBeginTransformFeedback with no program", glGetError() == GL_INVALID_OPERATION);
  glDeleteProgram(p);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_interleaved();
  test_separate();
  test_errors();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl xfb\n");
  return 0;
}
