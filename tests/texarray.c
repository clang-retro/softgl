/* texarray.c - the tests of the array textures of OpenGL 3.0
 * (GL_EXT_texture_array) in softgl: 1D and 2D arrays, the layer
 * coordinate of the GLSL samplers, the mipmaps, glTexSubImage3D and a
 * layer as a color attachment.
 *
 *     texarray [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Gives a linked program of the fragment shader src (fixed vertex
 * processing), or 0 with a failure. */
static GLuint frag_program(const char *src) {
  GLuint s = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
  GLint ok = 0;
  char log[512];
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    printf("FAIL the shader does not compile: %s\n", log);
    failures++;
    return 0;
  }
  glAttachShader(p, s);
  glDeleteShader(s);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  check("the program links", ok);
  return ok ? p : 0;
}

/* Draws a quad that covers the window with texture coordinates from 0
 * to 1, with program p and the uniform "layer" set to layer. */
static void draw_layer(GLuint p, GLfloat layer) {
  glUseProgram(p);
  glUniform1f(glGetUniformLocation(p, "layer"), layer);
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
  glUseProgram(0);
}

/* Fills n RGBA texels at p with one color. */
static void fill(GLubyte *p, int n, GLubyte r, GLubyte g, GLubyte b) {
  int i;
  for (i = 0; i < n; i++, p += 4) {
    p[0] = r;
    p[1] = g;
    p[2] = b;
    p[3] = 255;
  }
}

/* Sets nearest filters on the bound texture of target. */
static void nearest(GLenum target) {
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

/* Tests a 2D array texture of 3 layers: the layer of the sampler, the
 * limits of the layer, glTexSubImage3D, the mipmaps and a layer as a
 * color attachment. */
static void test_2d_array(void) {
  static const char fs[] =
      "#extension GL_EXT_texture_array : enable\n"
      "uniform sampler2DArray t;\nuniform float layer;\n"
      "void main() { gl_FragColor = texture2DArray(t, vec3(gl_TexCoord[0].xy, layer)); }\n";
  static GLubyte img[4 * 4 * 3 * 4];
  GLuint tex, p, fb;
  GLint v = 0;
  GLenum type = 0;
  GLsizei len, size;
  char name[32];
  reset();
  fill(img, 16, 255, 0, 0);
  fill(img + 64, 16, 0, 255, 0);
  fill(img + 128, 16, 0, 0, 255);
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
  nearest(GL_TEXTURE_2D_ARRAY);
  glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 4, 4, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage3D of GL_TEXTURE_2D_ARRAY", glGetError() == GL_NO_ERROR);
  glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &v);
  check("GL_TEXTURE_BINDING_2D_ARRAY", v == (GLint)tex);
  glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &v);
  check("GL_MAX_ARRAY_TEXTURE_LAYERS", v >= 256);
  p = frag_program(fs);
  if (!p) return;
  glGetActiveUniform(p, 0, sizeof name, &len, &size, &type, name);
  check("the type of a sampler2DArray", type == GL_SAMPLER_2D_ARRAY || strcmp(name, "layer") == 0);
  draw_layer(p, 0.0f);
  expect("layer 0", 32, 32, 0xFF0000, 0);
  draw_layer(p, 1.0f);
  expect("layer 1", 32, 32, 0x00FF00, 0);
  draw_layer(p, 1.6f);
  expect("layer 1.6 is layer 2", 32, 32, 0x0000FF, 0);
  draw_layer(p, 7.0f);
  expect("a layer after the last is the last", 32, 32, 0x0000FF, 0);
  draw_layer(p, -3.0f);
  expect("a layer before 0 is layer 0", 32, 32, 0xFF0000, 0);
  /* Change layer 1 to white. */
  fill(img, 16, 255, 255, 255);
  glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 1, 4, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  draw_layer(p, 1.0f);
  dump("2d-array");
  expect("glTexSubImage3D of a layer", 32, 32, 0xFFFFFF, 0);
  /* The mipmaps keep the layers. */
  glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
  glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 1, GL_TEXTURE_DEPTH, &v);
  check("a level of a 2D array keeps the layers", v == 3);
  glGetTexLevelParameteriv(GL_TEXTURE_2D_ARRAY, 2, GL_TEXTURE_WIDTH, &v);
  check("the last level of a 2D array", v == 1);
  glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
  draw_layer(p, 2.0f);
  expect("a mipmapped 2D array", 32, 32, 0x0000FF, 0);
  nearest(GL_TEXTURE_2D_ARRAY);
  /* Draw into layer 2. */
  glGenFramebuffers(1, &fb);
  glBindFramebuffer(GL_FRAMEBUFFER, fb);
  glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, tex, 0, 2);
  check("a layer attachment is complete", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
  glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER,
                                        &v);
  check("GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER", v == 2);
  glViewport(0, 0, 4, 4);
  glClearColor(1, 1, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fb);
  reset();
  draw_layer(p, 2.0f);
  expect("drawing into a layer", 32, 32, 0xFFFF00, 0);
  draw_layer(p, 0.0f);
  expect("the other layers do not change", 32, 32, 0xFF0000, 0);
  glDeleteProgram(p);
  glDeleteTextures(1, &tex);
}

/* Tests a 1D array texture of 2 layers of 2 texels: the layer is the
 * second coordinate. */
static void test_1d_array(void) {
  static const char fs[] =
      "#extension GL_EXT_texture_array : enable\n"
      "uniform sampler1DArray t;\nuniform float layer;\n"
      "void main() { gl_FragColor = texture1DArray(t, vec2(gl_TexCoord[0].x, layer)); }\n";
  static const GLubyte img[2 * 2 * 4] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
  GLuint tex, p;
  GLint v = 0;
  reset();
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_1D_ARRAY, tex);
  nearest(GL_TEXTURE_1D_ARRAY);
  glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage2D of GL_TEXTURE_1D_ARRAY", glGetError() == GL_NO_ERROR);
  p = frag_program(fs);
  if (!p) return;
  draw_layer(p, 0.0f);
  expect("1D array layer 0, texel 0", 8, 32, 0xFF0000, 0);
  expect("1D array layer 0, texel 1", 56, 32, 0x00FF00, 0);
  draw_layer(p, 1.0f);
  dump("1d-array");
  expect("1D array layer 1, texel 0", 8, 32, 0x0000FF, 0);
  expect("1D array layer 1, texel 1", 56, 32, 0xFFFFFF, 0);
  glGenerateMipmap(GL_TEXTURE_1D_ARRAY);
  glGetTexLevelParameteriv(GL_TEXTURE_1D_ARRAY, 1, GL_TEXTURE_HEIGHT, &v);
  check("a level of a 1D array keeps the layers", v == 2);
  glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA8, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("an array texture has no border", glGetError() == GL_INVALID_VALUE);
  glDeleteProgram(p);
  glDeleteTextures(1, &tex);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_2d_array();
  test_1d_array();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl texarray\n");
  return 0;
}
