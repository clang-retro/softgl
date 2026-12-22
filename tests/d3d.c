/* d3d.c - the tests of the softgl features that a Direct3D layer
 * (softgfx) uses: eight texture units, depth and stencil memory of the
 * caller, GL_ATI_texture_env_combine3, GL_EXT_texture_mirror_clamp,
 * GL_EXT_framebuffer_sRGB and the limits of cube maps and 3D textures.
 *
 *     d3d [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Draws a quad that covers the window at object z z. */
static void full_quad(GLfloat z) {
  glBegin(GL_QUADS);
  glVertex3f(-1, -1, z);
  glVertex3f(1, -1, z);
  glVertex3f(1, 1, z);
  glVertex3f(-1, 1, z);
  glEnd();
}

/* Tests eight texture units: each unit adds a 1x1 texture of a
 * different value to the color, through the fixed function and through
 * an ARB fragment program that reads the coordinates of unit 7. */
static void test_units(void) {
  static const char fp[] = "!!ARBfp1.0\n"
                           "TEX result.color, fragment.texcoord[7], texture[7], 2D;\n"
                           "END\n";
  GLuint tex[8], prog;
  GLint n = 0, u;
  reset();
  glGetIntegerv(GL_MAX_TEXTURE_UNITS, &n);
  /* A build for a small machine can have fewer units. */
  check("GL_MAX_TEXTURE_UNITS is 1 or more", n >= 1);
  if (n < 8) return;
  glGenTextures(8, tex);
  for (u = 0; u < 8; u++) {
    /* Unit u adds 0x10 to red for even units, and to green for odd. */
    GLubyte texel[4] = {(GLubyte)(u & 1 ? 0 : 0x10), (GLubyte)(u & 1 ? 0x10 : 0), 0, 0xFF};
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    glBindTexture(GL_TEXTURE_2D, tex[u]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    glEnable(GL_TEXTURE_2D);
  }
  glColor3f(0, 0, 0);
  full_quad(0);
  dump("units");
  expect("eight units add their textures", 32, 32, 0x404000, 1);
  /* Turn off the units and read unit 7 from a fragment program. */
  for (u = 0; u < 8; u++) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    glDisable(GL_TEXTURE_2D);
  }
  glActiveTexture(GL_TEXTURE0);
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)(sizeof fp - 1), fp);
  check("the fragment program with unit 7 loads", glGetError() == GL_NO_ERROR);
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glMultiTexCoord2f(GL_TEXTURE7, 0.5f, 0.5f);
  full_quad(0);
  expect("a fragment program reads unit 7", 32, 32, 0x001000, 1);
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDeleteProgramsARB(1, &prog);
  glDeleteTextures(8, tex);
  check("no error with eight units", glGetError() == GL_NO_ERROR);
}

/* Gives element i of the depth buffer d of sgl_depth_bits() bits as a
 * value from 0 (near) to 1 (far). */
static double depth_at(const void *d, int i) {
  if (sgl_depth_bits() == 16) return (double)((const uint16_t *)d)[i] / 65535.0;
  return (double)((const uint32_t *)d)[i] / 2147483647.0;
}

/* Tests depth and stencil memory of the caller: each of two depth
 * buffers keeps its contents when the context changes between them. */
static void test_depth_memory(sgl_context *ctx) {
  size_t bytes = (size_t)W * H * (size_t)(sgl_depth_bits() / 8);
  void *a = malloc(bytes), *b = malloc(bytes);
  uint8_t *st = (uint8_t *)malloc((size_t)W * H);
  int centre = (H / 2) * W + W / 2;
  reset();
  check("the depth bits are 16 or 32", sgl_depth_bits() == 16 || sgl_depth_bits() == 32);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  /* Buffer a: cleared to 0.25. Buffer b: cleared to 1. */
  check("depth buffer a", sgl_set_depth_buffer(ctx, a, NULL));
  glClearDepth(0.25);
  glClear(GL_DEPTH_BUFFER_BIT);
  check("depth buffer b", sgl_set_depth_buffer(ctx, b, NULL));
  glClearDepth(1.0);
  glClear(GL_DEPTH_BUFFER_BIT);
  check("buffer a keeps 0.25", depth_at(a, centre) > 0.24 && depth_at(a, centre) < 0.26);
  check("buffer b has 1", depth_at(b, centre) > 0.99);
  /* z 0 is window depth 0.5: it passes on b and not on a. */
  glColor3f(1, 0, 0);
  full_quad(0);
  expect("the quad passes on buffer b", 32, 32, 0xFF0000, 0);
  check("buffer b has the depth of the quad", depth_at(b, centre) > 0.49 && depth_at(b, centre) < 0.51);
  sgl_set_depth_buffer(ctx, a, NULL);
  glColor3f(0, 1, 0);
  full_quad(0);
  expect("the quad fails on buffer a", 32, 32, 0xFF0000, 0);
  /* glReadPixels reads the memory of the caller. */
  {
    GLfloat z = 0.0f;
    glReadPixels(32, 32, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
    check("glReadPixels reads buffer a", z > 0.24f && z < 0.26f);
  }
  /* Stencil memory of the caller. */
  memset(st, 0, (size_t)W * H);
  check("stencil memory", sgl_set_depth_buffer(ctx, a, st));
  glClearStencil(5);
  glClear(GL_STENCIL_BUFFER_BIT);
  check("the stencil clear writes the memory of the caller", st[centre] == 5 && st[0] == 5);
  glEnable(GL_STENCIL_TEST);
  glStencilFunc(GL_ALWAYS, 9, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  glDepthFunc(GL_ALWAYS);
  full_quad(0);
  check("the stencil test writes the memory of the caller", st[centre] == 9);
  glDisable(GL_STENCIL_TEST);
  glDepthFunc(GL_LESS);
  /* NULL gives the buffers back to softgl: a new depth buffer is far. */
  check("buffers of softgl again", sgl_set_depth_buffer(ctx, NULL, NULL));
  glColor3f(0, 0, 1);
  full_quad(0.5f);
  expect("the new depth buffer is far", 32, 32, 0x0000FF, 0);
  /* A new size gives the buffers back to softgl, and does not free the
   * memory of the caller. */
  sgl_set_depth_buffer(ctx, b, st);
  check("a new size", sgl_set_buffer(ctx, W / 2, H / 2, pixels, W));
  check("the old size again", sgl_set_buffer(ctx, W, H, pixels, W));
  glDisable(GL_DEPTH_TEST);
  check("no error with depth memory", glGetError() == GL_NO_ERROR);
  free(a);
  free(b);
  free(st);
}

/* Draws a quad that covers the window with s from s0 (left) to s1
 * (right) and t 0.5. */
static void s_quad(GLfloat s0, GLfloat s1) {
  glBegin(GL_QUADS);
  glTexCoord2f(s0, 0.5f);
  glVertex2f(-1, -1);
  glTexCoord2f(s1, 0.5f);
  glVertex2f(1, -1);
  glTexCoord2f(s1, 0.5f);
  glVertex2f(1, 1);
  glTexCoord2f(s0, 0.5f);
  glVertex2f(-1, 1);
  glEnd();
}

/* Makes a texture of w x 1 texels of the colors rgba (bytes) with the
 * nearest filter, and turns on GL_TEXTURE_2D. Gives its name. */
static GLuint row_texture(int w, const GLubyte *rgba) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glEnable(GL_TEXTURE_2D);
  return t;
}

/* Tests GL_ATI_texture_env_combine3: the texture (0x80) times the
 * constant (0x80), with the primary color added or subtracted. */
static void test_combine3(void) {
  static const GLubyte grey[4] = {0x80, 0x80, 0x80, 0xFF};
  static const GLfloat half[4] = {128.0f / 255.0f, 128.0f / 255.0f, 128.0f / 255.0f, 1.0f};
  GLuint t;
  reset();
  t = row_texture(1, grey);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
  glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, half);
  glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
  glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
  glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_CONSTANT);
  glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_COLOR);
  glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE_ADD_ATI);
  check("GL_MODULATE_ADD_ATI is a combine function", glGetError() == GL_NO_ERROR);
  glColor3ub(0x20, 0x20, 0x20);
  s_quad(0, 1);
  expect("GL_MODULATE_ADD_ATI", 32, 32, 0x606060, 1);
  glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE_SIGNED_ADD_ATI);
  glColor3ub(0xA0, 0xA0, 0xA0);
  s_quad(0, 1);
  expect("GL_MODULATE_SIGNED_ADD_ATI", 32, 32, 0x606060, 1);
  glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_MODULATE_SUBTRACT_ATI);
  glColor3ub(0x20, 0x20, 0x20);
  s_quad(0, 1);
  dump("combine3");
  expect("GL_MODULATE_SUBTRACT_ATI", 32, 32, 0x202020, 1);
  glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, GL_MODULATE_ADD_ATI);
  check("GL_MODULATE_ADD_ATI is an alpha function", glGetError() == GL_NO_ERROR);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
  glDeleteTextures(1, &t);
}

/* Tests GL_EXT_texture_mirror_clamp with s from -2 to 2 on a texture of
 * a red texel and a green texel: |s| selects the texel, and then the
 * mode clamps it. */
static void test_mirror_clamp(void) {
  static const GLubyte red_green[8] = {0xFF, 0, 0, 0xFF, 0, 0xFF, 0, 0xFF};
  static const GLfloat blue[4] = {0, 0, 1, 1};
  GLuint t;
  GLint mode = 0;
  reset();
  t = row_texture(2, red_green);
  glColor3f(1, 1, 1);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, blue);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_MIRROR_CLAMP_TO_EDGE_EXT);
  glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &mode);
  check("the wrap mode is GL_MIRROR_CLAMP_TO_EDGE_EXT", mode == GL_MIRROR_CLAMP_TO_EDGE_EXT);
  s_quad(-2, 2);
  dump("mirror-edge");
  /* Pixel x has s = -2 + 4 * (x + 0.5) / 64. */
  expect("mirror to edge: s -1.7 is the edge", 4, 32, 0x00FF00, 0);
  expect("mirror to edge: s -0.7 is green", 20, 32, 0x00FF00, 0);
  expect("mirror to edge: s -0.2 is red", 28, 32, 0xFF0000, 0);
  expect("mirror to edge: s 0.3 is red", 36, 32, 0xFF0000, 0);
  expect("mirror to edge: s 0.8 is green", 44, 32, 0x00FF00, 0);
  expect("mirror to edge: s 1.8 is the edge", 60, 32, 0x00FF00, 0);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_MIRROR_CLAMP_TO_BORDER_EXT);
  s_quad(-2, 2);
  expect("mirror to border: s -1.7 is the border", 4, 32, 0x0000FF, 0);
  expect("mirror to border: s -0.2 is red", 28, 32, 0xFF0000, 0);
  expect("mirror to border: s 1.8 is the border", 60, 32, 0x0000FF, 0);
  /* GL_MIRROR_CLAMP_EXT with the linear filter: the middle mixes the
   * red texel with itself, and far out the border mixes in. */
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_MIRROR_CLAMP_EXT);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  s_quad(-2, 2);
  expect("mirror clamp: s -0.03 and 0.03 are red", 31, 32, 0xFF0000, 0);
  expect("mirror clamp: s 1.8 is the edge mixed with the border", 60, 32, 0x008080, 2);
  /* GL_ATI_texture_mirror_once has the same values. */
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_MIRROR_CLAMP_ATI);
  check("GL_MIRROR_CLAMP_ATI is a wrap mode", glGetError() == GL_NO_ERROR);
  glDisable(GL_TEXTURE_2D);
  glDeleteTextures(1, &t);
}

/* Tests GL_EXT_framebuffer_sRGB: the pixels are sRGB, and blending is
 * linear. */
static void test_srgb(void) {
  GLint capable = 0;
  reset();
  glGetIntegerv(GL_FRAMEBUFFER_SRGB_CAPABLE_EXT, &capable);
  check("the window can have sRGB", capable == 1);
  glEnable(GL_FRAMEBUFFER_SRGB_EXT);
  check("GL_FRAMEBUFFER_SRGB_EXT is on", glIsEnabled(GL_FRAMEBUFFER_SRGB_EXT));
  glColor3f(0.5f, 0.5f, 0.5f);
  full_quad(0);
  dump("srgb");
  expect("linear 0.5 is sRGB 0xBC", 32, 32, 0xBCBCBC, 1);
  /* Black at half alpha over linear 0.5 gives linear 0.25: sRGB 0x89. */
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glColor4f(0, 0, 0, 0.5f);
  full_quad(0);
  expect("blending is linear", 32, 32, 0x898989, 2);
  glDisable(GL_BLEND);
  glDisable(GL_FRAMEBUFFER_SRGB_EXT);
  glColor3f(0.5f, 0.5f, 0.5f);
  full_quad(0);
  expect("without sRGB, 0.5 is 0x80", 32, 32, 0x808080, 1);
}

/* Tests the limits of cube maps and 3D textures with proxy textures. */
static void test_limits(void) {
  GLint cube = 0, three = 0, w = 0;
  glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &cube);
  glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &three);
  check("cube maps of 256 or more", cube >= 256);
  check("3D textures of 64 or more", three >= 64);
  glTexImage2D(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_RGBA, cube, cube, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGetTexLevelParameteriv(GL_PROXY_TEXTURE_CUBE_MAP, 0, GL_TEXTURE_WIDTH, &w);
  check("a proxy cube map of the largest size", w == cube);
  glTexImage3D(GL_PROXY_TEXTURE_3D, 0, GL_RGBA, three, three, three, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glGetTexLevelParameteriv(GL_PROXY_TEXTURE_3D, 0, GL_TEXTURE_WIDTH, &w);
  check("a proxy 3D texture of the largest size", w == three);
  check("no error with the limits", glGetError() == GL_NO_ERROR);
  glTexImage3D(GL_PROXY_TEXTURE_3D, 0, GL_RGBA, three * 2, three, three, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  check("a 3D texture larger than the limit", glGetError() == GL_INVALID_VALUE);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_units();
  test_depth_memory(ctx);
  test_combine3();
  test_mirror_clamp();
  test_srgb();
  test_limits();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl d3d\n");
  return 0;
}
