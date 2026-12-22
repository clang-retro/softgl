/* glsl130.c - the tests of GLSL 1.30 in softgl: uint and the integer
 * operators, switch, in and out, flat and noperspective varyings, the
 * outputs of the fragment shader, gl_VertexID, the uint uniforms and
 * the errors of the language.
 *
 *     glsl130 [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <stdarg.h>

#include "harness.h"
#include "shaders.h"

/* A vertex shader of GLSL 1.30 that gives the position of the vertex. */
static const char vs_pos[] =
    "#version 130\n"
    "in vec4 pos;\n"
    "void main() { gl_Position = pos; }\n";

/* Draws a quad that covers the window, with attribute 0 as the
 * position. */
static void quad(void) {
  glBegin(GL_QUADS);
  glVertexAttrib2f(0, -1, -1);
  glVertexAttrib2f(0, 1, -1);
  glVertexAttrib2f(0, 1, 1);
  glVertexAttrib2f(0, -1, 1);
  glEnd();
}

/* Links the vertex shader vs and the fragment shader fs, with "pos" at
 * attribute 0.
 * Parameters:
 *   vs, fs  the texts of the shaders.
 *   ...     more attributes to bind: pairs of a name and an int
 *           location, then NULL.
 * Gives the program, or 0 (a test failure). */
static GLuint linked(const char *vs, const char *fs, ...) {
  GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
  GLint ok = 0;
  const char *name;
  va_list ap;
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
  va_start(ap, fs);
  while ((name = va_arg(ap, const char *)) != NULL) glBindAttribLocation(p, (GLuint)va_arg(ap, int), name);
  va_end(ap);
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

/* Links vs_pos with the fragment shader fs (see linked). */
static GLuint frag(const char *fs) { return linked(vs_pos, fs, (const char *)NULL); }

/* Tests uint, the integer operators and the conversions: the shader
 * sets one bit of the red channel for each result that is not correct,
 * and green when all are correct. */
static void test_integers(void) {
  static const char fs[] =
      "#version 130\n"
      "uniform uint u;\n"
      "uniform int s;\n"
      "out vec4 color;\n"
      "void main() {\n"
      "  int bad = 0;\n"
      "  if ((u & 0xF0u) != 0xA0u) bad |= 1;\n"
      "  if (((u >> 4) | 1u) != 11u) bad |= 2;\n"
      "  if (-7 % 3 != -1 || 7 % -3 != 1) bad |= 4;\n"
      "  if ((s << 2) != 12 || (-16 >> 2) != -4) bad |= 8;\n"
      "  if ((~0u >> 28) != 15u || ~5 != -6) bad |= 16;\n"
      "  uint w = 0u - 1u;\n"
      "  if (w != 0xFFFFFFFFu || uint(-1) != w || int(7u) != 7) bad |= 32;\n"
      "  uint x = 6u; x ^= 3u; x <<= 1u; x %= 5u;\n"
      "  if (x != 0u || (u ^ u) != 0u) bad |= 64;\n"
      "  if (uint(3.9) != 3u || float(7u) != 7.0 || 5u / 2u != 2u) bad |= 128;\n"
      "  color = bad == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(float(bad) / 255.0, 0.0, 0.0, 1.0);\n"
      "}\n";
  GLuint p;
  GLuint got = 0;
  GLint size = 0;
  GLenum type = 0;
  char name[16];
  GLuint i;
  int found;
  reset();
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  glUniform1ui(glGetUniformLocation(p, "u"), 0xABu);
  glUniform1i(glGetUniformLocation(p, "s"), 3);
  glUniform1i(glGetUniformLocation(p, "u"), 1);
  check("glUniform1i of a uint", glGetError() == GL_INVALID_OPERATION);
  glGetUniformuiv(p, glGetUniformLocation(p, "u"), &got);
  check("glGetUniformuiv", got == 0xABu);
  /* Find "u" in the active uniforms and check its type. */
  for (i = 0, found = 0; i < 2; i++) {
    glGetActiveUniform(p, i, sizeof name, NULL, &size, &type, name);
    if (!strcmp(name, "u")) found = type == GL_UNSIGNED_INT;
  }
  check("the type of a uint uniform", found);
  quad();
  glUseProgram(0);
  dump("integers");
  expect("the integer operators", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
}

/* Tests that int and uint values are exact on 32 bits: large values,
 * a hash, and an int with the bits of a signaling NaN through a
 * uniform, a flat varying, an array with an index that is not a
 * constant and a function. Green when all are correct. */
static void test_exact(void) {
  static const char vs[] =
      "#version 130\n"
      "in vec4 pos;\n"
      "in int ia;\n"
      "uniform int s;\n"
      "flat out int sv;\n"
      "flat out int iav;\n"
      "void main() { gl_Position = pos; sv = s; iav = ia; }\n";
  static const char fs[] =
      "#version 130\n"
      "uniform int s;\n"
      "uniform uint hash;\n"
      "uniform int k;\n"
      "flat in int sv;\n"
      "flat in int iav;\n"
      "out vec4 color;\n"
      "int same(int x) { return x; }\n"
      "void main() {\n"
      "  int bad = 0;\n"
      "  uint w = 0u - 1u;\n"
      "  if (w != 0xFFFFFFFFu || int(w) != -1 || w - 0xFFFFFFFEu != 1u) bad |= 1;\n"
      "  int big = 16777217;\n"
      "  if (big + 1 != 16777218 || big % 2 != 1 || (big >> 24) != 1) bad |= 2;\n"
      "  uint h = 2166136261u;\n"
      "  for (int i = 0; i < 4; i++) { h ^= uint(65 + i); h *= 16777619u; }\n"
      "  if (h != hash) bad |= 4;\n"
      "  int a[3];\n"
      "  a[0] = 0; a[1] = 0; a[2] = 0;\n"
      "  a[k] = s;\n"
      "  if (sv != s || a[k] != -5000000 || same(s) != -5000000 || s + 1 != -4999999) bad |= 8;\n"
      "  ivec3 iv = ivec3(1, 2, 3);\n"
      "  iv[k - 1] = s;\n"
      "  if (iv[k - 1] != -5000000 || iv[k] != 3 || iv[k - 2] != 1 || iv.y != s) bad |= 32;\n"
      "  if (iav != 123456) bad |= 64;\n"
      "  if (!all(lessThan(ivec2(-3, s), ivec2(-2, 0))) || !all(equal(ivec2(0, -2147483647 - 1), ivec2(0, -2147483647 - 1))) ||\n"
      "      any(equal(ivec2(0), ivec2(-2147483647 - 1))))\n"
      "    bad |= 128;\n"
      "  if (2147483647 + 1 != -2147483647 - 1 || -2147483647 / -1 != 2147483647) bad |= 16;\n"
      "  color = bad == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(float(bad) / 255.0, 0.0, 0.0, 1.0);\n"
      "}\n";
  GLuint p, h = 2166136261u;
  GLint gi = 0;
  GLuint gu = 0;
  int i;
  reset();
  /* The FNV-1a hash of "ABCD". */
  for (i = 0; i < 4; i++) {
    h ^= (GLuint)(65 + i);
    h *= 16777619u;
  }
  if (!(p = linked(vs, fs, "ia", 1, (const char *)NULL))) return;
  /* An int attribute takes the float value of the current attribute. */
  glVertexAttrib1f(1, 123456.0f);
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "s"), -5000000);
  glUniform1ui(glGetUniformLocation(p, "hash"), h);
  glUniform1i(glGetUniformLocation(p, "k"), 2);
  glGetUniformiv(p, glGetUniformLocation(p, "s"), &gi);
  glGetUniformuiv(p, glGetUniformLocation(p, "hash"), &gu);
  check("glGetUniformiv of a large int", gi == -5000000);
  check("glGetUniformuiv of a large uint", gu == h);
  quad();
  glUseProgram(0);
  expect("exact 32-bit integers", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
}

/* Tests the integer attributes of OpenGL 3.0: glVertexAttribI* and
 * glVertexAttribIPointer give values that a float cannot hold to the int
 * and uint inputs without a change, and the queries give them back.
 * Green when all are correct. */
static void test_int_attribs(void) {
  static const char vs[] =
      "#version 130\n"
      "in vec4 pos;\n"
      "in ivec2 ia;\n"
      "in uvec2 ua;\n"
      "flat out int bad;\n"
      "void main() {\n"
      "  gl_Position = pos;\n"
      "  bad = 0;\n"
      "  if (ia != ivec2(-2000000001, 16777217)) bad |= 1;\n"
      "  if (ua != uvec2(0xFFFFFFF1u, 7u)) bad |= 2;\n"
      "}\n";
  static const char fs[] =
      "#version 130\n"
      "flat in int bad;\n"
      "out vec4 color;\n"
      "void main() { color = bad == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(float(bad) / 255.0, 0.0, 0.0, 1.0); }\n";
  static const GLfloat pos[] = {-1, -1, 1, -1, 1, 1, -1, 1};
  static const GLint ia[] = {-2000000001, 16777217, -2000000001, 16777217,
                             -2000000001, 16777217, -2000000001, 16777217};
  GLuint p, gu[4] = {0, 0, 0, 0};
  GLint ok = 0, gi[4] = {0, 0, 0, 0};
  reset();
  if (!(p = linked(vs, fs, "ia", 1, "ua", 6, (const char *)NULL))) return;
  /* The current values. */
  glVertexAttribI2i(1, -2000000001, 16777217);
  glVertexAttribI2ui(6, 0xFFFFFFF1u, 7u);
  glGetVertexAttribIiv(1, GL_CURRENT_VERTEX_ATTRIB, gi);
  glGetVertexAttribIuiv(6, GL_CURRENT_VERTEX_ATTRIB, gu);
  check("glGetVertexAttribIiv keeps the bits", gi[0] == -2000000001 && gi[1] == 16777217 && gi[2] == 0 && gi[3] == 1);
  check("glGetVertexAttribIuiv keeps the bits", gu[0] == 0xFFFFFFF1u && gu[1] == 7u && gu[3] == 1u);
  glUseProgram(p);
  quad();
  expect("int attributes from glVertexAttribI", 32, 32, 0x00FF00, 0);
  /* The arrays: ia from an array of GL_INT values, ua from the current
   * value of glVertexAttribI4uiv. */
  {
    static const GLuint cur[4] = {0xFFFFFFF1u, 7u, 0u, 1u};
    glClear(GL_COLOR_BUFFER_BIT);
    glVertexAttribI4uiv(6, cur);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribIPointer(1, 2, GL_INT, 0, ia);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_QUADS, 0, 4);
    expect("int attributes from glVertexAttribIPointer", 32, 32, 0x00FF00, 0);
  }
  glGetVertexAttribiv(1, GL_VERTEX_ATTRIB_ARRAY_INTEGER, &ok);
  check("GL_VERTEX_ATTRIB_ARRAY_INTEGER", ok == 1);
  glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_INTEGER, &ok);
  check("GL_VERTEX_ATTRIB_ARRAY_INTEGER of a float array", ok == 0);
  glDisableVertexAttribArray(0);
  glDisableVertexAttribArray(1);
  glUseProgram(0);
  check("no error after the integer attributes", glGetError() == GL_NO_ERROR);
  glDeleteProgram(p);
}

/* Tests the texture functions of GLSL 1.30: texture, textureProj,
 * textureLod, texelFetch, textureSize, the offset forms and the
 * textureGrad forms on a mipmapped 2D texture, an
 * isampler2D and a usampler2D on 32-bit integer textures (exact values),
 * a shadow sampler, and texelFetch of a layer of a 2D array. Green when
 * all are correct. */
static void test_textures(void) {
  static const char fs[] =
      "#version 130\n"
      "uniform sampler2D c;\n"
      "uniform isampler2D si;\n"
      "uniform usampler2D su;\n"
      "uniform sampler2DShadow sh;\n"
      "uniform sampler2DArray ar;\n"
      "out vec4 color;\n"
      "const vec4 red = vec4(1.0, 0.0, 0.0, 1.0), green = vec4(0.0, 1.0, 0.0, 1.0), blue = vec4(0.0, 0.0, 1.0, 1.0);\n"
      "void main() {\n"
      "  int bad = 0;\n"
      "  if (textureSize(c, 0) != ivec2(4, 4) || textureSize(c, 1) != ivec2(2, 2) || textureSize(ar, 0) != ivec3(2, 2, 3))\n"
      "    bad |= 1;\n"
      "  if (texelFetch(c, ivec2(3, 1), 0) != vec4(1.0, 0.0, 0.0, 1.0) || texelFetch(c, ivec2(1, 0), 1).g != 1.0)\n"
      "    bad |= 2;\n"
      "  if (texture(c, vec2(0.875, 0.375)).r != 1.0 || textureLod(c, vec2(0.25), 1.0).g != 1.0 ||\n"
      "      textureProj(c, vec3(1.75, 0.75, 2.0)).r != 1.0)\n"
      "    bad |= 4;\n"
      "  ivec4 i = texelFetch(si, ivec2(0, 0), 0);\n"
      "  if (i != ivec4(-5000000, 2147483647, -1, 16777217) || texture(si, vec2(0.5)) != i) bad |= 8;\n"
      "  uvec4 u = texelFetch(su, ivec2(0, 0), 0);\n"
      "  if (u != uvec4(4294967295u, 4294967294u, 0u, 16777217u)) bad |= 16;\n"
      "  if (texture(sh, vec3(0.5, 0.5, 0.25)) != 1.0 || texture(sh, vec3(0.5, 0.5, 0.75)) != 0.0) bad |= 32;\n"
      "  if (texelFetch(ar, ivec3(1, 0, 2), 0) != blue) bad |= 64;\n"
      "  /* Level 1 uses its own size: (1, 0) is green, (1, 1) is blue. */\n"
      "  if (textureLod(c, vec2(0.75, 0.25), 1.0) != green || textureLod(c, vec2(0.75), 1.0) != blue) bad |= 128;\n"
      "  if (textureOffset(c, vec2(0.625, 0.375), ivec2(1, 0)) != red ||\n"
      "      texelFetchOffset(c, ivec2(2, 1), 0, ivec2(1, 0)) != red ||\n"
      "      textureLodOffset(c, vec2(0.25), 1.0, ivec2(1, 1)) != blue ||\n"
      "      textureProjOffset(c, vec3(1.25, 0.75, 2.0), ivec2(1, 0)) != red)\n"
      "    bad |= 256;\n"
      "  if (textureGrad(c, vec2(0.875, 0.375), vec2(0.0625, 0.0), vec2(0.0)) != red ||\n"
      "      textureGrad(c, vec2(0.875, 0.375), vec2(0.0), vec2(0.0, 0.5)) != green ||\n"
      "      textureGradOffset(c, vec2(0.25), vec2(0.5, 0.0), vec2(0.0), ivec2(1, 1)) != blue ||\n"
      "      textureProjGrad(c, vec3(1.75, 0.75, 2.0), vec2(0.0625, 0.0), vec2(0.0)) != red)\n"
      "    bad |= 512;\n"
      "  color = bad == 0 ? green : vec4(float(bad & 255) / 255.0, 0.0, float(bad >> 8) / 255.0, 1.0);\n"
      "}\n";
  static const GLint ints[4] = {-5000000, 2147483647, -1, 16777217};
  static const GLuint uints[4] = {4294967295u, 4294967294u, 0u, 16777217u};
  static const GLfloat depth = 0.5f;
  GLubyte l0[4][4][4], l1[2][2][4], layers[3][2][2][4];
  GLuint tex[5], p;
  GLint units = 0;
  int x, y, z;
  /* The test needs 4 texture units. */
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
  if (units < 4) return;
  reset();
  /* Level 0: black, with red at texel (3, 1). Level 1: green, with blue
   * at texel (1, 1). */
  memset(l0, 0, sizeof l0);
  for (y = 0; y < 4; y++)
    for (x = 0; x < 4; x++) l0[y][x][3] = 255;
  l0[1][3][0] = 255;
  for (y = 0; y < 2; y++)
    for (x = 0; x < 2; x++) {
      l1[y][x][0] = l1[y][x][2] = 0;
      l1[y][x][1] = l1[y][x][3] = 255;
    }
  l1[1][1][1] = 0;
  l1[1][1][2] = 255;
  /* The layers: layer 2 is blue. */
  memset(layers, 0, sizeof layers);
  for (z = 0; z < 3; z++)
    for (y = 0; y < 2; y++)
      for (x = 0; x < 2; x++) {
        layers[z][y][x][z] = 255;
        layers[z][y][x][3] = 255;
      }
  glGenTextures(5, tex);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, l0);
  glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, l1);
  glTexImage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, l1);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, tex[1]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32I, 1, 1, 0, GL_RGBA_INTEGER, GL_INT, ints);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, tex[2]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, 1, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, uints);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, tex[3]);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, 1, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D_ARRAY, tex[4]);
  glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 2, 2, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, layers);
  glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glGetIntegerv(GL_MIN_PROGRAM_TEXEL_OFFSET, &units);
  check("GL_MIN_PROGRAM_TEXEL_OFFSET", units == -8);
  glGetIntegerv(GL_MAX_PROGRAM_TEXEL_OFFSET, &units);
  check("GL_MAX_PROGRAM_TEXEL_OFFSET", units == 7);
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "c"), 0);
  glUniform1i(glGetUniformLocation(p, "si"), 1);
  glUniform1i(glGetUniformLocation(p, "su"), 2);
  glUniform1i(glGetUniformLocation(p, "sh"), 3);
  glUniform1i(glGetUniformLocation(p, "ar"), 0);
  quad();
  glUseProgram(0);
  expect("the texture functions of GLSL 1.30", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
  glDeleteTextures(5, tex);
  glActiveTexture(GL_TEXTURE0);
}

/* Tests the shadow samplers of cube maps and arrays of GLSL 1.30 on
 * depth textures: the reference of the comparison is the last
 * coordinate. Green when all are correct. */
static void test_shadow_samplers(void) {
  static const char fs[] =
      "#version 130\n"
      "uniform samplerCubeShadow cs;\n"
      "uniform sampler2DArrayShadow as;\n"
      "uniform sampler1DArrayShadow a1;\n"
      "out vec4 color;\n"
      "void main() {\n"
      "  int bad = 0;\n"
      "  if (texture(cs, vec4(1.0, 0.0, 0.0, 0.3)) != 0.0 || texture(cs, vec4(0.0, 1.0, 0.0, 0.3)) != 1.0) bad |= 1;\n"
      "  if (texture(as, vec4(0.5, 0.5, 1.0, 0.5)) != 1.0 || texture(as, vec4(0.5, 0.5, 0.0, 0.5)) != 0.0) bad |= 2;\n"
      "  if (texture(a1, vec3(0.5, 1.0, 0.5)) != 1.0 || texture(a1, vec3(0.5, 0.0, 0.5)) != 0.0 ||\n"
      "      textureLod(a1, vec3(0.5, 0.0, 0.1), 0.0) != 1.0)\n"
      "    bad |= 4;\n"
      "  if (textureGrad(as, vec4(0.5, 0.5, 1.0, 0.5), vec2(0.0), vec2(0.0)) != 1.0 ||\n"
      "      textureGrad(cs, vec4(1.0, 0.0, 0.0, 0.2), vec3(0.0), vec3(0.0)) != 1.0)\n"
      "    bad |= 8;\n"
      "  if (textureSize(cs, 0) != ivec2(1, 1) || textureSize(as, 0) != ivec3(1, 1, 2) || textureSize(a1, 0) != ivec2(1, 2))\n"
      "    bad |= 16;\n"
      "  color = bad == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(float(bad) / 255.0, 0.0, 0.0, 1.0);\n"
      "}\n";
  /* The +X face is at 0.25, the others at 0.5. Layer 0 of the arrays is
   * at 0.25, layer 1 at 0.75. */
  static const GLfloat face[2] = {0.25f, 0.5f}, layers[2] = {0.25f, 0.75f};
  static const GLenum targets[3] = {GL_TEXTURE_CUBE_MAP, GL_TEXTURE_2D_ARRAY, GL_TEXTURE_1D_ARRAY};
  GLuint tex[3], p;
  GLint units = 0;
  int i;
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
  if (units < 3) return;
  reset();
  glGenTextures(3, tex);
  for (i = 0; i < 3; i++) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)i);
    glBindTexture(targets[i], tex[i]);
    if (i == 0) {
      int f;
      for (f = 0; f < 6; f++)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f, 0, GL_DEPTH_COMPONENT, 1, 1, 0, GL_DEPTH_COMPONENT,
                     GL_FLOAT, &face[f ? 1 : 0]);
    } else if (i == 1) {
      glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT, 1, 1, 2, 0, GL_DEPTH_COMPONENT, GL_FLOAT, layers);
    } else {
      glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_DEPTH_COMPONENT, 1, 2, 0, GL_DEPTH_COMPONENT, GL_FLOAT, layers);
    }
    glTexParameteri(targets[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(targets[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(targets[i], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glTexParameteri(targets[i], GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  }
  check("depth cube maps and arrays load", glGetError() == GL_NO_ERROR);
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "cs"), 0);
  glUniform1i(glGetUniformLocation(p, "as"), 1);
  glUniform1i(glGetUniformLocation(p, "a1"), 2);
  quad();
  glUseProgram(0);
  expect("the shadow samplers of cube maps and arrays", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
  glDeleteTextures(3, tex);
  glActiveTexture(GL_TEXTURE0);
}

/* Tests the new built-in functions of GLSL 1.30. Green when all are
 * correct. */
static void test_builtins(void) {
  static const char fs[] =
      "#version 130\n"
      "uniform float zero;\n"
      "out vec4 color;\n"
      "bool near(float a, float b) { return abs(a - b) < 0.001; }\n"
      "void main() {\n"
      "  int bad = 0;\n"
      "  if (!near(sinh(1.0), 1.1752) || !near(cosh(1.0), 1.5431) || !near(tanh(0.5), 0.4621) ||\n"
      "      !near(asinh(1.0), 0.8814) || !near(acosh(2.0), 1.3170) || !near(atanh(0.5), 0.5493))\n"
      "    bad |= 1;\n"
      "  if (trunc(-1.5) != -1.0 || round(2.5) != 3.0 || round(-2.5) != -3.0 || roundEven(2.5) != 2.0 ||\n"
      "      roundEven(3.5) != 4.0)\n"
      "    bad |= 2;\n"
      "  float whole;\n"
      "  vec2 parts;\n"
      "  if (!near(modf(-2.75, whole), -0.75) || whole != -2.0 || modf(vec2(1.5, 3.25), parts) != vec2(0.5, 0.25) ||\n"
      "      parts != vec2(1.0, 3.0))\n"
      "    bad |= 4;\n"
      "  float inf = 1.0 / zero;\n"
      "  if (!isnan(inf - inf) || isnan(1.0) || !isinf(inf) || any(isinf(vec2(1.0, 2.0)))) bad |= 8;\n"
      "  if (abs(-2147483647) != 2147483647 || sign(-7) != -1 || sign(ivec2(0, 9)) != ivec2(0, 1)) bad |= 16;\n"
      "  if (min(-3, 2) != -3 || max(ivec2(-3, 5), 0) != ivec2(0, 5) || clamp(-20000000, -16777217, 5) != -16777217 ||\n"
      "      min(4294967295u, 7u) != 7u || max(uvec2(1u, 4294967294u), 2u) != uvec2(2u, 4294967294u) ||\n"
      "      clamp(4000000000u, 1u, 3000000000u) != 3000000000u)\n"
      "    bad |= 32;\n"
      "  if (mix(vec2(1.0, 2.0), vec2(3.0, 4.0), bvec2(true, false)) != vec2(3.0, 2.0)) bad |= 64;\n"
      "  if (!all(lessThan(uvec2(1u, 2u), uvec2(4294967295u, 3u))) || any(notEqual(uvec2(5u), uvec2(5u)))) bad |= 128;\n"
      "  color = bad == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(float(bad) / 255.0, 0.0, 0.0, 1.0);\n"
      "}\n";
  GLuint p;
  reset();
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  glUniform1f(glGetUniformLocation(p, "zero"), 0.0f);
  quad();
  glUseProgram(0);
  expect("the built-in functions of GLSL 1.30", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
}

/* Tests switch: fall through, default, break, and continue in a loop. */
static void test_switch(void) {
  static const char fs[] =
      "#version 130\n"
      "out vec4 color;\n"
      "int f(int k) {\n"
      "  int r = 0;\n"
      "  switch (k) {\n"
      "    case 0: r += 1;\n"
      "    case 1: r += 10; break;\n"
      "    case 5: { r = 50; break; }\n"
      "    default: r = -1;\n"
      "  }\n"
      "  return r;\n"
      "}\n"
      "void main() {\n"
      "  int sum = 0;\n"
      "  for (int i = 0; i < 4; i++) {\n"
      "    switch (uint(i)) { case 2u: continue; default: sum += i; }\n"
      "  }\n"
      "  bool ok = f(0) == 11 && f(1) == 10 && f(5) == 50 && f(9) == -1 && sum == 4;\n"
      "  color = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n"
      "}\n";
  GLuint p;
  reset();
  if (!(p = frag(fs))) return;
  glUseProgram(p);
  quad();
  glUseProgram(0);
  expect("switch", 32, 32, 0x00FF00, 0);
  glDeleteProgram(p);
}

/* Tests a flat int varying (the provoking vertex is the last vertex of
 * a triangle) and a noperspective varying against a smooth one, with
 * a w of 1 on the left and 4 on the right. */
static void test_interpolation(void) {
  static const char vs[] =
      "#version 130\n"
      "in vec4 pos;\n"
      "in float k;\n"
      "flat out int id;\n"
      "noperspective out float np;\n"
      "out float sm;\n"
      "void main() {\n"
      "  float w = pos.x < 0.0 ? 1.0 : 4.0;\n"
      "  gl_Position = vec4(pos.xy * w, 0.0, w);\n"
      "  id = int(k);\n"
      "  np = pos.x < 0.0 ? 0.0 : 1.0;\n"
      "  sm = np;\n"
      "}\n";
  static const char fs[] =
      "#version 130\n"
      "flat in int id;\n"
      "noperspective in float np;\n"
      "in float sm;\n"
      "out vec4 color;\n"
      "void main() { color = vec4(float(id) / 255.0, np, sm, 1.0); }\n";
  GLuint p, v, f;
  GLint ok = 0;
  int i;
  reset();
  p = glCreateProgram();
  v = shader(GL_VERTEX_SHADER, vs);
  f = shader(GL_FRAGMENT_SHADER, fs);
  if (!v || !f) {
    printf("FAIL: shader: %s\n", info);
    failures++;
    return;
  }
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "pos");
  glBindAttribLocation(p, 1, "k");
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  check("a program with flat and noperspective varyings links", ok);
  glUseProgram(p);
  glBegin(GL_TRIANGLES);
  for (i = 0; i < 2; i++) {
    /* Two triangles that cover the window; the last vertex gives id. */
    static const GLfloat xy[2][3][2] = {{{-1, -1}, {1, -1}, {1, 1}}, {{-1, -1}, {1, 1}, {-1, 1}}};
    int k;
    for (k = 0; k < 3; k++) {
      glVertexAttrib1f(1, (GLfloat)(10 + 40 * i + k));
      glVertexAttrib2fv(0, xy[i][k]);
    }
  }
  glEnd();
  glUseProgram(0);
  dump("interpolation");
  /* The lower right triangle has id 12, the upper left 52. */
  check("a flat varying of the first triangle", (at(56, 8) >> 16) == 12);
  check("a flat varying of the second triangle", (at(8, 56) >> 16) == 52);
  /* At the center of the window, noperspective is 0.5 and smooth is
   * near 0.2 (1/w weights of 1 and 1/4). */
  check("noperspective", ((at(32, 32) >> 8) & 0xFF) >= 126 && ((at(32, 32) >> 8) & 0xFF) <= 130);
  check("smooth is perspective", (at(32, 32) & 0xFF) < 70);
  glDeleteShader(v);
  glDeleteShader(f);
  glDeleteProgram(p);
}

/* Tests the outputs of the fragment shader: glBindFragDataLocation,
 * glGetFragDataLocation and two draw buffers. */
static void test_fragouts(void) {
  static const char fs[] =
      "#version 130\n"
      "out vec4 first;\n"
      "out vec4 second;\n"
      "void main() { first = vec4(1.0, 0.0, 0.0, 1.0); second = vec4(0.0, 0.0, 1.0, 1.0); }\n";
  static const GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
  GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vs_pos), f = shader(GL_FRAGMENT_SHADER, fs);
  GLuint fb, rb[2];
  GLubyte px[2][4];
  reset();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glDeleteShader(v);
  glDeleteShader(f);
  glBindAttribLocation(p, 0, "pos");
  glBindFragDataLocation(p, 0, "second");
  glLinkProgram(p);
  check("glGetFragDataLocation of a bound output", glGetFragDataLocation(p, "second") == 0);
  check("glGetFragDataLocation of the other output", glGetFragDataLocation(p, "first") == 1);
  check("glGetFragDataLocation of no output", glGetFragDataLocation(p, "nothing") == -1);
  glBindFragDataLocation(p, 0, "gl_FragColor");
  check("glBindFragDataLocation of gl_", glGetError() == GL_INVALID_OPERATION);
  glGenFramebuffers(1, &fb);
  glGenRenderbuffers(2, rb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glBindRenderbuffer(GL_RENDERBUFFER, rb[0]);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
  glBindRenderbuffer(GL_RENDERBUFFER, rb[1]);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_RENDERBUFFER, rb[1]);
  glDrawBuffers(2, bufs);
  glViewport(0, 0, 4, 4);
  glUseProgram(p);
  quad();
  glUseProgram(0);
  glReadBuffer(GL_COLOR_ATTACHMENT0);
  glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[0]);
  glReadBuffer(GL_COLOR_ATTACHMENT1);
  glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[1]);
  check("the output bound to draw buffer 0", px[0][0] == 0 && px[0][2] == 255);
  check("the output in draw buffer 1", px[1][0] == 255 && px[1][2] == 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  glDeleteRenderbuffers(2, rb);
  glDeleteProgram(p);
}

/* Tests gl_VertexID: 4 points of glDrawArrays from element 2, each with
 * the gray of its index. */
static void test_vertex_id(void) {
  static const char vs[] =
      "#version 130\n"
      "flat out int id;\n"
      "void main() {\n"
      "  gl_Position = vec4(-0.875 + 0.25 * float(gl_VertexID), 0.0, 0.0, 1.0);\n"
      "  id = gl_VertexID;\n"
      "}\n";
  static const char fs[] =
      "#version 130\n"
      "flat in int id;\n"
      "out vec4 color;\n"
      "void main() { color = vec4(vec3(float(id) * 40.0 / 255.0), 1.0); }\n";
  static GLfloat dummy[8][2];
  GLuint p;
  int i, ok = 1;
  reset();
  if (!(p = program(vs, fs))) return;
  glUseProgram(p);
  glVertexPointer(2, GL_FLOAT, 0, dummy);
  glEnableClientState(GL_VERTEX_ARRAY);
  glPointSize(3);
  glDrawArrays(GL_POINTS, 2, 4);
  glDisableClientState(GL_VERTEX_ARRAY);
  glPointSize(1);
  glUseProgram(0);
  dump("vertexid");
  for (i = 2; i < 6; i++) {
    int x = (int)((0.0625f + 0.125f * (GLfloat)i) * W);
    ok &= (at(x, 32) & 0xFF) == (uint32_t)(i * 40);
  }
  check("gl_VertexID", ok);
  glDeleteProgram(p);
}

/* Tests gl_ClipDistance: distance 0 is x, so GL_CLIP_DISTANCE0 cuts
 * the left half of the quad; distance 5 is -1, so GL_CLIP_DISTANCE5
 * cuts all of it. A distance that is not enabled changes nothing. */
static void test_clip_distance(void) {
  static const char vs[] =
      "#version 130\n"
      "in vec4 pos;\n"
      "void main() {\n"
      "  gl_Position = pos;\n"
      "  gl_ClipDistance[0] = pos.x;\n"
      "  gl_ClipDistance[gl_MaxClipDistances - 1] = -1.0;\n"
      "}\n";
  static const char fs[] =
      "#version 130\n"
      "out vec4 color;\n"
      "void main() { color = vec4(0.0, 1.0, 0.0, 1.0); }\n";
  GLuint p;
  GLint max = 0;
  reset();
  glGetIntegerv(GL_MAX_CLIP_DISTANCES, &max);
  check("GL_MAX_CLIP_DISTANCES", max == 6);
  if (!(p = linked(vs, fs, (const char *)NULL))) return;
  glUseProgram(p);
  glEnable(GL_CLIP_DISTANCE0);
  quad();
  dump("clipdistance");
  expect("gl_ClipDistance cuts the left half", 16, 32, 0x000000, 0);
  expect("gl_ClipDistance keeps the right half", 48, 32, 0x00FF00, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_CLIP_DISTANCE5);
  quad();
  expect("a negative gl_ClipDistance cuts all", 48, 32, 0x000000, 0);
  glDisable(GL_CLIP_DISTANCE0);
  glDisable(GL_CLIP_DISTANCE5);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* Tests the errors of GLSL 1.30, and that its words are names in GLSL
 * 1.20. */
static void test_errors(void) {
  static const char *const bad[] = {
      "#version 130\nout int v; void main() {}",                      /* int output of the vertex: not flat */
      "#version 120\nvoid main() { uint x = 1u; }",                   /* uint literal in 1.20 */
      "#version 120\nvoid main() { int x = 1 & 2; }",                 /* bit operator in 1.20 */
      "#version 130\nvoid main() { float x = 1.0 % 2.0; }",           /* % of float */
      "#version 130\nvoid main() { uint x = 1u & 2; }",               /* & of uint and int */
      "#version 130\nvoid main() { switch (1.0) { default: break; } }", /* float switch */
      "#version 130\nvoid main() { switch (1) { case 1: case 1: break; } }", /* two labels */
      "#version 130\nvoid main() { switch (1) { int x; case 1: break; } }",  /* before a label */
      "#version 130\nint uint;",                                      /* a word of 1.30 */
  };
  static const char *const good[] = {
      "#version 120\nint uint; void main() {}",                      /* a name in 1.20 */
      "#version 130\nprecision mediump float; void main() { int x = 0xFF; x >>= 4; }",
  };
  size_t i;
  for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    char what[64];
    GLuint s = shader(GL_VERTEX_SHADER, bad[i]);
    snprintf(what, sizeof what, "GLSL 1.30 compile error %d", (int)i);
    check(what, s == 0);
    if (s) glDeleteShader(s);
  }
  for (i = 0; i < sizeof good / sizeof good[0]; i++) {
    char what[64];
    GLuint s = shader(GL_VERTEX_SHADER, good[i]);
    snprintf(what, sizeof what, "GLSL 1.30 shader %d compiles", (int)i);
    if (!s) printf("%s\n", info);
    check(what, s != 0);
    if (s) glDeleteShader(s);
  }
  /* gl_FragColor and an "out" variable in one program. */
  check("gl_FragColor and an out variable",
        program_q(NULL, "#version 130\nout vec4 c; void main() { c = vec4(1.0); gl_FragColor = c; }", 1) == 0);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_integers();
  test_exact();
  test_int_attribs();
  test_textures();
  test_shadow_samplers();
  test_builtins();
  test_switch();
  test_interpolation();
  test_fragouts();
  test_vertex_id();
  test_clip_distance();
  test_errors();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl glsl130\n");
  return 0;
}
