/* c2p.c - the conversion of 32-bit pixels to the screen formats of the
 * Amiga and Atari back ends: pens, bit planes, interleaved bit planes
 * and RGB 565 (see softgl_c2p.h). This file has no hardware code, so the
 * tests use it on any system.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "softgl_c2p.h"

/* The bits of red, green and blue in a pen of 3 to 8 planes. With 1 or
 * 2 planes, the pen is a gray level. */
static const unsigned char split[9][3] = {
    {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {1, 1, 1}, {1, 2, 1}, {2, 2, 1}, {2, 2, 2}, {2, 3, 2}, {3, 3, 2},
};

/* Fills the dither table d for a channel of bits bits: d[v] is v times
 * the highest level, divided by 255, in 16.16 fixed point. */
static void dither_table(uint32_t *d, int bits) {
  uint32_t m = (1u << bits) - 1u;
  int i;
  for (i = 0; i < 256; i++) d[i] = (uint32_t)i * m * 257u;
}

/* Fills the tables for depth planes, or for RGB 565 with depth 16 (see
 * softgl_c2p.h). */
void sgl_c2p_init(sgl_c2p_tables *t, int depth) {
  int i;
  if (depth == 16) {
    for (i = 0; i < 256; i++) {
      t->r[i] = (uint16_t)((i >> 3) << 11);
      t->g[i] = (uint16_t)((i >> 2) << 5);
      t->b[i] = (uint16_t)(i >> 3);
    }
    t->shift = 0;
    t->index_mask = 0xFFFFu;
    dither_table(t->dr, 5);
    dither_table(t->dg, 6);
    dither_table(t->db, 5);
    t->gray = 0;
    t->rshift = 11;
    t->gshift = 5;
    return;
  }
  if (depth < 1) depth = 1;
  if (depth > 8) depth = 8;
  t->index_mask = (1u << depth) - 1u;
  t->gray = depth <= 2;
  if (depth <= 2) {
    dither_table(t->dr, depth);
    t->rshift = t->gshift = 0;
    /* The luminance in 8.8 fixed point: 77 + 151 + 28 = 256. */
    for (i = 0; i < 256; i++) {
      t->r[i] = (uint16_t)(i * 77);
      t->g[i] = (uint16_t)(i * 151);
      t->b[i] = (uint16_t)(i * 28);
    }
    t->shift = 8 + (8 - depth);
    return;
  }
  {
    int rb = split[depth][0], gb = split[depth][1], bb = split[depth][2];
    for (i = 0; i < 256; i++) {
      t->r[i] = (uint16_t)((i >> (8 - rb)) << (gb + bb));
      t->g[i] = (uint16_t)((i >> (8 - gb)) << bb);
      t->b[i] = (uint16_t)(i >> (8 - bb));
    }
    t->shift = 0;
    dither_table(t->dr, rb);
    dither_table(t->dg, gb);
    dither_table(t->db, bb);
    t->rshift = gb + bb;
    t->gshift = bb;
  }
}

/* The thresholds of the ordered dither: a 4 x 4 Bayer matrix. Entry k
 * is (2 k + 1) / 32 in 16.16 fixed point, for the k of the matrix. */
static const uint32_t bayer[4][4] = {
    {1 * 2048, 17 * 2048, 5 * 2048, 21 * 2048},
    {25 * 2048, 9 * 2048, 29 * 2048, 13 * 2048},
    {7 * 2048, 23 * 2048, 3 * 2048, 19 * 2048},
    {31 * 2048, 15 * 2048, 27 * 2048, 11 * 2048},
};

/* Gives the dithered pen of pixel p with the threshold d (see
 * sgl_c2p_pens_dither). */
static unsigned dither_pen(const sgl_c2p_tables *t, uint32_t p, uint32_t d) {
  unsigned r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
  if (t->gray) {
    /* The gray level 0 to 255 (see sgl_c2p_init), then its level. */
    unsigned y = (unsigned)((r * 77u + g * 151u + b * 28u) >> 8);
    return (unsigned)((t->dr[y] + d) >> 16);
  }
  return (unsigned)(((t->dr[r] + d) >> 16) << t->rshift) | (unsigned)(((t->dg[g] + d) >> 16) << t->gshift) |
         (unsigned)((t->db[b] + d) >> 16);
}

/* Changes pixels to pens with the ordered dither (see softgl_c2p.h). */
void sgl_c2p_pens_dither(const sgl_c2p_tables *t, const uint32_t *src, uint8_t *dst, int n, int y) {
  const uint32_t *row = bayer[y & 3];
  int i;
  for (i = 0; i < n; i++) dst[i] = (uint8_t)dither_pen(t, src[i], row[i & 3]);
}

/* Changes pixels to 16-bit pixels with the ordered dither (see
 * softgl_c2p.h). */
void sgl_c2p_pens16_dither(const sgl_c2p_tables *t, const uint32_t *src, uint16_t *dst, int n, int y) {
  const uint32_t *row = bayer[y & 3];
  int i;
  for (i = 0; i < n; i++) dst[i] = (uint16_t)dither_pen(t, src[i], row[i & 3]);
}

/* Gives the 8-bit value of level v of a channel of bits bits. */
static uint8_t expand(int v, int bits) { return (uint8_t)(v * 255 / ((1 << bits) - 1)); }

/* Gives the palette of depth planes (see softgl_c2p.h). */
void sgl_c2p_palette(int depth, uint8_t (*rgb)[3]) {
  int i, n;
  if (depth < 1) depth = 1;
  if (depth > 8) depth = 8;
  n = 1 << depth;
  for (i = 0; i < n; i++) {
    if (depth <= 2) {
      rgb[i][0] = rgb[i][1] = rgb[i][2] = expand(i, depth);
    } else {
      int rb = split[depth][0], gb = split[depth][1], bb = split[depth][2];
      rgb[i][0] = expand((i >> (gb + bb)) & ((1 << rb) - 1), rb);
      rgb[i][1] = expand((i >> bb) & ((1 << gb) - 1), gb);
      rgb[i][2] = expand(i & ((1 << bb) - 1), bb);
    }
  }
}

/* Changes pixels to pens (see softgl_c2p.h). */
void sgl_c2p_pens(const sgl_c2p_tables *t, const uint32_t *src, uint8_t *dst, int n, int index_mode) {
  int i, s = t->shift;
  if (index_mode) {
    for (i = 0; i < n; i++) dst[i] = (uint8_t)(src[i] & t->index_mask);
    return;
  }
  for (i = 0; i < n; i++) {
    uint32_t p = src[i];
    dst[i] = (uint8_t)((t->r[(p >> 16) & 0xFF] + t->g[(p >> 8) & 0xFF] + t->b[p & 0xFF]) >> s);
  }
}

/* Changes pixels to 16-bit pixels with the tables of depth 16 (see
 * softgl_c2p.h). */
void sgl_c2p_pens16(const sgl_c2p_tables *t, const uint32_t *src, uint16_t *dst, int n) {
  int i;
  for (i = 0; i < n; i++) {
    uint32_t p = src[i];
    dst[i] = (uint16_t)(t->r[(p >> 16) & 0xFF] | t->g[(p >> 8) & 0xFF] | t->b[p & 0xFF]);
  }
}

/* Transposes the 8 x 8 matrix of bits of 8 pens: out[k] has bit 7 - k
 * of each pen, with pen 0 in bit 7. The transpose uses 32-bit
 * operations only (Hacker's Delight, 7-3), which suit the 68000. */
static void transpose8(const uint8_t *a, uint8_t out[8]) {
  uint32_t x = ((uint32_t)a[0] << 24) | ((uint32_t)a[1] << 16) | ((uint32_t)a[2] << 8) | a[3];
  uint32_t y = ((uint32_t)a[4] << 24) | ((uint32_t)a[5] << 16) | ((uint32_t)a[6] << 8) | a[7];
  uint32_t t;
  t = (x ^ (x >> 7)) & 0x00AA00AAu;
  x = x ^ t ^ (t << 7);
  t = (y ^ (y >> 7)) & 0x00AA00AAu;
  y = y ^ t ^ (t << 7);
  t = (x ^ (x >> 14)) & 0x0000CCCCu;
  x = x ^ t ^ (t << 14);
  t = (y ^ (y >> 14)) & 0x0000CCCCu;
  y = y ^ t ^ (t << 14);
  t = (x & 0xF0F0F0F0u) | ((y >> 4) & 0x0F0F0F0Fu);
  y = ((x << 4) & 0xF0F0F0F0u) | (y & 0x0F0F0F0Fu);
  x = t;
  out[0] = (uint8_t)(x >> 24);
  out[1] = (uint8_t)(x >> 16);
  out[2] = (uint8_t)(x >> 8);
  out[3] = (uint8_t)x;
  out[4] = (uint8_t)(y >> 24);
  out[5] = (uint8_t)(y >> 16);
  out[6] = (uint8_t)(y >> 8);
  out[7] = (uint8_t)y;
}

/* Writes pens to bit planes (see softgl_c2p.h). Each group of 8 pens
 * gives one byte of each plane: out[7 - p] is plane p. */
void sgl_c2p_planes(const uint8_t *pens, int n, uint8_t *const *planes, int depth) {
  int i, p;
  uint8_t out[8];
  for (i = 0; i < n; i += 8) {
    transpose8(pens + i, out);
    for (p = 0; p < depth; p++) planes[p][i >> 3] = out[7 - p];
  }
}

/* Writes pens to interleaved planes (see softgl_c2p.h). The first 8
 * pens of a group give the high byte of each word, the next 8 pens the
 * low byte. */
void sgl_c2p_interleaved(const uint8_t *pens, int n, uint16_t *dst, int depth) {
  int i, p;
  uint8_t hi[8], lo[8];
  for (i = 0; i < n; i += 16) {
    transpose8(pens + i, hi);
    transpose8(pens + i + 8, lo);
    for (p = 0; p < depth; p++) *dst++ = (uint16_t)((hi[7 - p] << 8) | lo[7 - p]);
  }
}
