/* fxt1.c - the tests of FXT1 texture compression in softgl
 * (GL_3DFX_texture_compression_FXT1): the four block modes, the sub
 * image, the kept blocks and the errors.
 *
 *     fxt1 [prefix]
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Writes the n low bits of v into the 128-bit block b from bit pos. */
static void put(GLubyte *b, int pos, int n, unsigned v) {
  int i;
  for (i = 0; i < n; i++, pos++) {
    if ((v >> i) & 1)
      b[pos >> 3] |= (GLubyte)(1u << (pos & 7));
    else
      b[pos >> 3] &= (GLubyte) ~(1u << (pos & 7));
  }
}

/* Writes a 15-bit color (5 bits each of red, green and blue, as blue,
 * green, red from bit pos) into the block b. */
static void put_color(GLubyte *b, int pos, unsigned r, unsigned g, unsigned bl) {
  put(b, pos, 5, bl);
  put(b, pos + 5, 5, g);
  put(b, pos + 10, 5, r);
}

/* Gives the number of the texel x, y (0 to 7, 0 to 3) in a block. */
static int texel_number(int x, int y) { return x < 4 ? y * 4 + x : 16 + y * 4 + (x - 4); }

/* Loads the block b as an 8 x 4 texture of format, and gives its texels
 * in out (8 x 4 RGBA). */
static void load(GLenum format, const GLubyte *b, GLubyte *out) {
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, format, 8, 4, 0, 16, b);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
}

/* Records a failure when the texel x, y of the 8 x 4 texels out is not
 * r, g, b, a (within 1). */
static void texel_is(const char *what, const GLubyte *out, int x, int y, int r, int g, int b, int a) {
  const GLubyte *p = out + (y * 8 + x) * 4;
  int want[4], k;
  want[0] = r;
  want[1] = g;
  want[2] = b;
  want[3] = a;
  for (k = 0; k < 4; k++)
    if (p[k] - want[k] > 1 || want[k] - p[k] > 1) {
      printf("FAIL %s: texel %d,%d is %d %d %d %d, not %d %d %d %d\n", what, x, y, p[0], p[1], p[2], p[3], r,
             g, b, a);
      failures++;
      return;
    }
}

/* CC_HI: 7 colors between two colors, and transparent black. */
static void test_hi(void) {
  GLubyte b[16], out[8 * 4 * 4];
  memset(b, 0, sizeof b);
  put_color(b, 96, 31, 0, 0);  /* red */
  put_color(b, 111, 0, 0, 31); /* blue */
  put(b, 126, 2, 0);           /* mode 00 */
  put(b, texel_number(1, 0) * 3, 3, 6);
  put(b, texel_number(2, 0) * 3, 3, 3);
  put(b, texel_number(3, 0) * 3, 3, 7);
  put(b, texel_number(7, 3) * 3, 3, 6);
  load(GL_COMPRESSED_RGBA_FXT1_3DFX, b, out);
  texel_is("CC_HI index 0", out, 0, 0, 255, 0, 0, 255);
  texel_is("CC_HI index 6", out, 1, 0, 0, 0, 255, 255);
  texel_is("CC_HI index 3", out, 2, 0, 128, 0, 128, 255);
  texel_is("CC_HI index 7", out, 3, 0, 0, 0, 0, 0);
  texel_is("CC_HI right half", out, 7, 3, 0, 0, 255, 255);
  texel_is("CC_HI index 0, right half", out, 4, 0, 255, 0, 0, 255);
}

/* CC_CHROMA: four colors. */
static void test_chroma(void) {
  GLubyte b[16], out[8 * 4 * 4];
  int x, y;
  memset(b, 0, sizeof b);
  put_color(b, 64, 31, 31, 31);
  put_color(b, 79, 31, 0, 0);
  put_color(b, 94, 0, 31, 0);
  put_color(b, 109, 0, 0, 31);
  put(b, 125, 3, 2);
  for (y = 0; y < 4; y++)
    for (x = 0; x < 8; x++) put(b, texel_number(x, y) * 2, 2, (unsigned)(x & 3));
  load(GL_COMPRESSED_RGB_FXT1_3DFX, b, out);
  texel_is("CC_CHROMA color 0", out, 0, 0, 255, 255, 255, 255);
  texel_is("CC_CHROMA color 1", out, 1, 1, 255, 0, 0, 255);
  texel_is("CC_CHROMA color 2", out, 6, 2, 0, 255, 0, 255);
  texel_is("CC_CHROMA color 3", out, 7, 3, 0, 0, 255, 255);
}

/* CC_ALPHA: three colors with alpha, without and with interpolation. */
static void test_alpha(void) {
  GLubyte b[16], out[8 * 4 * 4];
  memset(b, 0, sizeof b);
  put_color(b, 64, 31, 0, 0);
  put_color(b, 79, 0, 31, 0);
  put_color(b, 94, 0, 0, 31);
  put(b, 109, 5, 31);
  put(b, 114, 5, 16);
  put(b, 119, 5, 0);
  put(b, 125, 3, 3);
  put(b, texel_number(1, 0) * 2, 2, 1);
  put(b, texel_number(2, 0) * 2, 2, 2);
  put(b, texel_number(3, 0) * 2, 2, 3);
  load(GL_COMPRESSED_RGBA_FXT1_3DFX, b, out);
  texel_is("CC_ALPHA color 0", out, 0, 0, 255, 0, 0, 255);
  texel_is("CC_ALPHA color 1", out, 1, 0, 0, 255, 0, 132);
  texel_is("CC_ALPHA color 2", out, 2, 0, 0, 0, 255, 0);
  texel_is("CC_ALPHA index 3", out, 3, 0, 0, 0, 0, 0);

  /* Interpolation: color 0 (left) or color 2 (right) to color 1. */
  put(b, 124, 1, 1);
  put(b, 119, 5, 31);
  put(b, texel_number(4, 0) * 2, 2, 0);
  put(b, texel_number(5, 0) * 2, 2, 3);
  put(b, texel_number(6, 0) * 2, 2, 1);
  load(GL_COMPRESSED_RGBA_FXT1_3DFX, b, out);
  texel_is("CC_ALPHA lerp, index 0 of the left half", out, 0, 0, 255, 0, 0, 255);
  texel_is("CC_ALPHA lerp, index 1 of the left half", out, 1, 0, 170, 85, 0, 214);
  texel_is("CC_ALPHA lerp, index 3", out, 3, 0, 0, 255, 0, 132);
  texel_is("CC_ALPHA lerp, index 0 of the right half", out, 4, 0, 0, 0, 255, 255);
  texel_is("CC_ALPHA lerp, index 3 of the right half", out, 5, 0, 0, 255, 0, 132);
  texel_is("CC_ALPHA lerp, index 1 of the right half", out, 6, 0, 0, 85, 170, 214);
}

/* CC_MIXED: two colors for each half, with a 6-bit green. */
static void test_mixed(void) {
  GLubyte b[16], out[8 * 4 * 4];
  memset(b, 0, sizeof b);
  put_color(b, 64, 0, 0, 0);    /* color 0: black */
  put_color(b, 79, 31, 31, 31); /* color 1: white, green lsb 0 */
  put_color(b, 94, 31, 0, 0);   /* color 2: red */
  put_color(b, 109, 0, 0, 31);  /* color 3: blue */
  put(b, 125, 1, 0);            /* glsb of the left half */
  put(b, 126, 1, 1);            /* glsb of the right half */
  put(b, 127, 1, 1);            /* mode 1xx */
  put(b, texel_number(1, 0) * 2, 2, 1);
  put(b, texel_number(2, 0) * 2, 2, 3);
  put(b, texel_number(5, 0) * 2, 2, 3);
  load(GL_COMPRESSED_RGB_FXT1_3DFX, b, out);
  texel_is("CC_MIXED color 0", out, 0, 0, 0, 0, 0, 255);
  texel_is("CC_MIXED index 1", out, 1, 0, 85, 84, 85, 255);
  texel_is("CC_MIXED color 1", out, 2, 0, 255, 251, 255, 255);
  texel_is("CC_MIXED color 2", out, 4, 0, 255, 4, 0, 255);
  texel_is("CC_MIXED color 3", out, 5, 0, 0, 4, 255, 255);

  /* With the alpha bit: index 3 is transparent, index 1 is the mean. */
  put(b, 124, 1, 1);
  load(GL_COMPRESSED_RGBA_FXT1_3DFX, b, out);
  texel_is("CC_MIXED alpha, index 0", out, 0, 0, 0, 0, 0, 255);
  texel_is("CC_MIXED alpha, index 1", out, 1, 0, 127, 125, 127, 255);
  texel_is("CC_MIXED alpha, index 3", out, 2, 0, 0, 0, 0, 0);
}

/* The size, the kept blocks, glCompressedTexSubImage2D and the errors. */
static void test_api(void) {
  GLubyte blocks[2 * 16], back[2 * 16], out[16 * 4 * 4];
  GLint v = 0, formats[16], n = 0, i, found = 0;
  memset(blocks, 0, sizeof blocks);
  put_color(blocks, 96, 31, 0, 0);
  put_color(blocks, 111, 31, 0, 0);
  put_color(blocks + 16, 96, 0, 31, 0);
  put_color(blocks + 16, 111, 0, 31, 0);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_FXT1_3DFX, 16, 4, 0, 32, blocks);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &v);
  check("16 x 4 texels are two blocks", v == 32);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &v);
  check("the internal format", v == GL_COMPRESSED_RGB_FXT1_3DFX);
  glGetCompressedTexImage(GL_TEXTURE_2D, 0, back);
  check("glGetCompressedTexImage", memcmp(back, blocks, 32) == 0);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("block 0 is red", out[0] == 255 && out[1] == 0);
  check("block 1 is green", out[8 * 4] == 0 && out[8 * 4 + 1] == 255);

  /* Replace block 1 with a copy of block 0. */
  glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 8, 0, 8, 4, GL_COMPRESSED_RGB_FXT1_3DFX, 16, blocks);
  glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
  check("glCompressedTexSubImage2D", out[8 * 4] == 255 && out[8 * 4 + 1] == 0);
  glGetCompressedTexImage(GL_TEXTURE_2D, 0, back);
  check("the kept blocks change", memcmp(back + 16, blocks, 16) == 0);

  glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 4, 0, 8, 4, GL_COMPRESSED_RGB_FXT1_3DFX, 16, blocks);
  check("x must be on the edge of a block", glGetError() == GL_INVALID_OPERATION);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_FXT1_3DFX, 16, 4, 0, 16, blocks);
  check("the size must be correct", glGetError() == GL_INVALID_VALUE);
  /* An image smaller than a block takes one block. */
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_FXT1_3DFX, 3, 2, 0, 16, blocks);
  check("a 3 x 2 image is one block", glGetError() == GL_NO_ERROR);

  glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &n);
  check("six compressed formats", n == 6);
  glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats);
  for (i = 0; i < n && i < 16; i++)
    if (formats[i] == GL_COMPRESSED_RGB_FXT1_3DFX || formats[i] == GL_COMPRESSED_RGBA_FXT1_3DFX) found++;
  check("the FXT1 formats are in the list", found == 2);
}

/* Draws a quad with an FXT1 texture, as a program does. */
static void test_draw(void) {
  GLubyte b[16];
  memset(b, 0, sizeof b);
  put_color(b, 64, 0, 31, 0);
  put(b, 125, 3, 2);
  reset();
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_FXT1_3DFX, 8, 4, 0, 16, b);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_2D);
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
  dump("draw");
  expect("an FXT1 texture on a quad", 32, 32, 0x00FF00, 0);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  GLuint t;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_3DFX_texture_compression_FXT1",
        ext && strstr(ext, "GL_3DFX_texture_compression_FXT1 ") != NULL);
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  test_hi();
  test_chroma();
  test_alpha();
  test_mixed();
  test_api();
  test_draw();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  glDeleteTextures(1, &t);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl fxt1\n");
  return 0;
}
