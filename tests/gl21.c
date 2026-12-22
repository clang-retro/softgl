/* gl21.c - the tests of the OpenGL 2.1 features that are not GLSL:
 * the sRGB textures of GL_EXT_texture_sRGB and the secondary color of
 * the raster position.
 *
 *     gl21 [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <math.h>

#include "harness.h"

/* Gives the linear value (0 to 255) of an sRGB value v (0 to 255). */
static int linear_of(int v) {
  float x = (float)v / 255.0f;
  float l = x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f);
  return (int)(l * 255.0f + 0.5f);
}

/* Gives the color c (0xRRGGBB) with each component made linear. */
static uint32_t linear_rgb(uint32_t c) {
  return ((uint32_t)linear_of((int)(c >> 16) & 0xFF) << 16) | ((uint32_t)linear_of((int)(c >> 8) & 0xFF) << 8) |
         (uint32_t)linear_of((int)c & 0xFF);
}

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

/* Makes the bound 2D texture use filter for minification and
 * magnification, and turns on the texture with GL_REPLACE. */
static void use_texture(GLenum filter) {
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_2D);
}

/* Tests the uncompressed sRGB formats: the color of a texel becomes
 * linear, the alpha does not, the filter mixes linear values, and the
 * texture keeps its internal format and its sRGB texels. */
static void test_srgb_formats(void) {
  static const GLubyte rgba[4] = {0x80, 0x40, 0xC0, 0x80};
  static const GLubyte lum[1] = {0x80};
  static const GLubyte ramp[2] = {0x00, 0xBC};
  GLubyte back[4];
  GLint internal = 0;
  GLuint tex;
  reset();
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8_EXT, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  use_texture(GL_NEAREST);
  tex_quad();
  dump("srgb");
  expect("an sRGB texel becomes linear", 32, 32, linear_rgb(0x8040C0), 1);
  check("the alpha of an sRGB texel stays", (pixels[32 * W + 32] >> 24) == 0x80);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &internal);
  check("GL_TEXTURE_INTERNAL_FORMAT is GL_SRGB8_ALPHA8_EXT", internal == GL_SRGB8_ALPHA8_EXT);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
  check("glGetTexImage gives the sRGB texels", memcmp(back, rgba, 4) == 0);
  /* Luminance. */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_SLUMINANCE8_EXT, 1, 1, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, lum);
  tex_quad();
  expect("an sRGB luminance becomes linear", 32, 32, linear_rgb(0x808080), 1);
  /* The linear filter half way between sRGB 0 and 0xBC gives half of
   * the linear value of 0xBC, not linear_of(0x5E). */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_SLUMINANCE_EXT, 2, 1, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, ramp);
  use_texture(GL_LINEAR);
  tex_quad();
  {
    int half = linear_of(0xBC) / 2;
    expect("the filter mixes linear values", 32, 32, (uint32_t)(half * 0x010101), 2);
  }
  /* A plain format with the same texels is not changed. */
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  use_texture(GL_NEAREST);
  tex_quad();
  expect("a plain texel stays", 32, 32, 0x8040C0, 0);
  glDisable(GL_TEXTURE_2D);
  glDeleteTextures(1, &tex);
  check("no error with sRGB textures", glGetError() == GL_NO_ERROR);
}

/* Tests an sRGB S3TC texture: it gives the linear value of the texel
 * of the same S3TC block. */
static void test_srgb_s3tc(void) {
  /* A DXT1 block: color 0 is 0x8410 (RGB 565), and all the indices
   * are 0. */
  static const GLubyte block[8] = {0x10, 0x84, 0x00, 0x00, 0, 0, 0, 0};
  uint32_t plain;
  GLuint tex;
  reset();
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  use_texture(GL_NEAREST);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 4, 4, 0, 8, block);
  tex_quad();
  plain = at(32, 32);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_SRGB_S3TC_DXT1_EXT, 4, 4, 0, 8, block);
  check("the sRGB DXT1 image loads", glGetError() == GL_NO_ERROR);
  tex_quad();
  expect("an sRGB DXT1 texel becomes linear", 32, 32, linear_rgb(plain), 1);
  glDisable(GL_TEXTURE_2D);
  glDeleteTextures(1, &tex);
}

/* Tests GL_CURRENT_RASTER_SECONDARY_COLOR: the secondary color of the
 * raster position. */
static void test_raster_secondary(void) {
  GLfloat v[4] = {9, 9, 9, 9};
  reset();
  glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, v);
  check("the raster secondary color is (0, 0, 0, 1) at first", v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 1);
  glSecondaryColor3f(0.25f, 0.5f, 0.75f);
  glRasterPos2f(0, 0);
  glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, v);
  check("glRasterPos takes the secondary color", v[0] == 0.25f && v[1] == 0.5f && v[2] == 0.75f && v[3] == 1);
  glEnable(GL_LIGHTING);
  glRasterPos2f(0, 0);
  glGetFloatv(GL_CURRENT_RASTER_SECONDARY_COLOR, v);
  check("lighting without a separate specular color gives 0", v[0] == 0 && v[1] == 0 && v[2] == 0 && v[3] == 1);
  glDisable(GL_LIGHTING);
  glSecondaryColor3f(0, 0, 0);
  check("no error with the raster secondary color", glGetError() == GL_NO_ERROR);
}

/* Tests that the extension is in the extension string. */
static void test_strings(void) {
  const char *ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_EXT_texture_sRGB is in the extension string", ext && strstr(ext, "GL_EXT_texture_sRGB") != NULL);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_srgb_formats();
  test_srgb_s3tc();
  test_raster_secondary();
  test_strings();
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl gl21\n");
  return 0;
}
