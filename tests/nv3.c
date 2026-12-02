/* nv3.c - the tests of the RIVA 128 Glide driver for DOS (backends/
 * glide/glide_nv3.c) on a fake card (tests/fake/nv.h). No emulator has
 * a RIVA 128, thus these tests examine the writes of the driver: the
 * objects, the clip, the state and the vertices of a triangle, the
 * textures and the LFB in RGB 555.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#include "../backends/glide/glide_nv3.c"

static int failures;

/* The offset of the instance memory in region 1. */
#define PRAMIN PRAMIN_OFFSET

/* The bytes of one 640 x 480 frame of 16 bits, in pages of 4 KB. */
#define FRAME ((640u * 2u * 480u + 0xFFFu) & ~0xFFFu)

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL nv3 %s\n", what);
    failures++;
  }
}

/* Records a failure when the last write of method mthd to subchannel
 * sub at or after log entry from is not want. */
static void check_method(const char *what, size_t from, int sub, uint32_t mthd, uint32_t want) {
  uint32_t got = 0;
  if (!fake_method(from, sub, mthd, &got) || got != want) {
    printf("FAIL nv3 %s: method %d/%04x is %08x, not %08x\n", what, sub, (unsigned)mthd, (unsigned)got,
           (unsigned)want);
    failures++;
  }
}

/* Records a failure when the float a is not near b. */
static void check_float(const char *what, float a, float b) {
  if (fabsf(a - b) > 1e-4f * (1.0f + fabsf(b))) {
    printf("FAIL nv3 %s: %g, not %g\n", what, (double)a, (double)b);
    failures++;
  }
}

/* Opens the driver on a fake RIVA 128 of 4 MB: 640 x 480, upper left
 * origin. Gives 1 on success. */
static int open_card(sgl_glide_api *api) {
  fake_reset(0x0018, 0x400000ul);
  sgl_glide_nv3(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_UPPER_LEFT, 2, 1);
}

/* Tests that the driver finds only its cards, its limits, and the
 * objects, the surfaces and the clip that grSstWinOpen sets. */
static void test_open(void) {
  sgl_glide_api api;
  int32_t hw[64];
  uint32_t mthd = 0, value = 0;
  int i;
  fake_reset(0x0020, 0x400000ul); /* a RIVA TNT */
  sgl_glide_nv3(&api);
  api.GlideInit();
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  check("open", open_card(&api));
  check("limits", api.limits == (SGL_GLIDE_LIMIT_SQUARE | SGL_GLIDE_LIMIT_BLEND | SGL_GLIDE_LIMIT_ONE_ALPHA |
                                 SGL_GLIDE_LIMIT_DECAL));
  check("card", api.SstQueryHardware(hw));
  check("one tmu", hw[4] == 1);
  check("15-bit mode", fake.mode == 0x110);
  check("page table 0", fake_vram32(PRAMIN + 4u * 0x502) == 3);
  check("page table 5", fake_vram32(PRAMIN + 4u * (0x502 + 5)) == ((5u << 12) | 3u));
  check("pitch", fake_reg(U_PGRAPH + 0x650) == 1280);
  for (i = 0; i < 8; i++) {
    check("bind", fake_fifo_at(0, i, 0, &mthd, &value) && mthd == M_OBJECT && value == subchannel_object[i]);
  }
  /* The zeta surface, then the color surface: object, offset, triangle. */
  check("zeta", fake_fifo_at(0, SUB_TRIANGLE, 1, &mthd, &value) && value == H_SURF_ZETA);
  check("zeta offset", fake_fifo_at(0, SUB_TRIANGLE, 2, &mthd, &value) && mthd == M_SURF_OFFSET && value == 2 * FRAME);
  check("rebind", fake_fifo_at(0, SUB_TRIANGLE, 3, &mthd, &value) && value == H_TRIANGLE);
  check("color", fake_fifo_at(0, SUB_TRIANGLE, 4, &mthd, &value) && value == H_SURF_COLOR);
  check("color offset", fake_fifo_at(0, SUB_TRIANGLE, 5, &mthd, &value) && value == FRAME);
  check_method("clip point", 0, SUB_CLIP, M_CLIP_POINT, 0);
  check_method("clip size", 0, SUB_CLIP, M_CLIP_SIZE, (480u << 16) | 640u);
  check("white texel", fake_vram16(3 * FRAME) == 0xFFFF);
  check("textures below 4 MB", api.TexMaxAddress(0) <= 0x3F0000ul && api.TexMinAddress(0) > 3 * FRAME);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
  check("text mode", fake.mode == 3);
}

/* Tests the state and the vertices of a triangle with the vertex
 * color: three vertex slots, and the indices 2, 0, 1 on the third. */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i;
  check("open", open_card(&api));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) {
    v[i].x = 10.0f + 20.0f * (float)i, v[i].y = 20.0f + 10.0f * (float)(i & 1);
    v[i].r = 255.0f, v[i].g = 128.0f, v[i].b = 0.0f, v[i].a = 64.0f;
    v[i].ooz = 32768.0f, v[i].oow = 0.5f;
  }
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DepthBufferFunction(GR_CMP_LEQUAL);
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("config", mark, SUB_TRIANGLE, M_CONFIG,
               CF_CULL_NONE | CF_ALPHA_ONE | (4u << 16) | (CF_WRITE_Z << 20) | (CF_WRITE_Z << 24) | (CF_WRAP << 4) |
                   (CF_WRAP << 6));
  check_method("white texture", mark, SUB_TRIANGLE, M_TEX_OFFSET, 3 * FRAME);
  check_method("alpha", mark, SUB_TRIANGLE, M_ALPHA, 8u << 8);
  n = fake_fifo_writes(mark, SUB_TRIANGLE);
  check("writes", n == S_COUNT + 24);
  check("slot 0", fake_fifo_at(mark, SUB_TRIANGLE, n - 24, &mthd, &value) && mthd == M_TLVERTEX &&
                      value == 0xFF000000u);
  check("slot 1", fake_fifo_at(mark, SUB_TRIANGLE, n - 16, &mthd, &value) && mthd == M_TLVERTEX + 0x20 &&
                      value == 0xFF111111u);
  check("slot 2", fake_fifo_at(mark, SUB_TRIANGLE, n - 8, &mthd, &value) && mthd == M_TLVERTEX + 0x40 &&
                      value == 0xFF222102u);
  check("color", fake_fifo_at(mark, SUB_TRIANGLE, n - 23, &mthd, &value) && value == 0x40FF8000u);
  check("x", fake_fifo_at(mark, SUB_TRIANGLE, n - 22, &mthd, &value) && mthd == M_TLVERTEX + V_X);
  check_float("x value", fake_float(value), 10.0f);
  check("z", fake_fifo_at(mark, SUB_TRIANGLE, n - 20, &mthd, &value) && mthd == M_TLVERTEX + V_Z);
  check_float("z value", fake_float(value), 0.5f);
  check("rhw", fake_fifo_at(mark, SUB_TRIANGLE, n - 19, &mthd, &value) && mthd == M_TLVERTEX + V_RHW);
  check_float("rhw value", fake_float(value), 0.5f);
  /* The same state again: only the vertices go to the FIFO. */
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("state once", fake_fifo_writes(mark, SUB_TRIANGLE) == 24);
  /* The compare NEVER draws nothing. */
  mark = fake.count;
  api.DepthBufferFunction(GR_CMP_NEVER);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("never", fake_fifo_writes(mark, SUB_TRIANGLE) == 0);
  /* The blend and the alpha test. */
  api.DepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(32);
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("blend config", mark, SUB_TRIANGLE, M_CONFIG,
               CF_CULL_NONE | CF_COLOR_NORMAL | (CMP_ALWAYS << 16) | (CF_WRITE_NEVER << 20) |
                   (CF_WRITE_ALPHA << 24) | (CF_WRAP << 4) | (CF_WRAP << 6));
  check_method("alpha test", mark, SUB_TRIANGLE, M_ALPHA, (5u << 8) | 32u);
  api.GlideShutdown();
}

/* Tests a square texture of 8 x 8 texels: the swizzled order, the
 * state, GL_REPLACE and the texture coordinates. */
static void test_texture(void) {
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  uint16_t texels[64];
  unsigned long start;
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i;
  check("open", open_card(&api));
  for (i = 0; i < 64; i++) texels[i] = (uint16_t)(0x2000 + i);
  info.large_lod = 5, info.small_lod = GR_LOD_1, info.aspect = GR_ASPECT_1x1, info.format = GR_TEXFMT_ARGB_4444;
  info.data = texels;
  check("memory", api.TexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info) == 256);
  start = api.TexMinAddress(0);
  api.TexDownloadMipMap(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  check("texel 0,0", fake_vram16((uint32_t)start) == 0x2000);
  check("texel 1,0", fake_vram16((uint32_t)start + 2) == 0x2001);
  check("texel 0,1", fake_vram16((uint32_t)start + 4) == 0x2008);
  check("texel 7,7", fake_vram16((uint32_t)start + 126) == 0x203F);
  info.aspect = GR_ASPECT_8x1;
  texels[0] = 0x1111;
  api.TexDownloadMipMap(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  check("no wide texture", fake_vram16((uint32_t)start) == 0x2000);
  info.aspect = GR_ASPECT_1x1;
  api.TexSource(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexFilterMode(0, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  api.AlphaCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) {
    v[i].x = 100.0f + 50.0f * (float)i, v[i].y = 100.0f + 30.0f * (float)(i & 1), v[i].oow = 0.25f;
    v[i].r = 10.0f, v[i].a = 20.0f;
    v[i].tmu[0].sow = 128.0f * 0.25f, v[i].tmu[0].tow = 64.0f * 0.25f;
  }
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("offset", mark, SUB_TRIANGLE, M_TEX_OFFSET, (uint32_t)start);
  check_method("format", mark, SUB_TRIANGLE, M_TEX_FORMAT, (FMT_A4R4G4B4 << 20) | (3u << 24) | (3u << 28));
  check_method("filter and clamp", mark, SUB_TRIANGLE, M_CONFIG,
               CF_CULL_NONE | CF_ALPHA_ONE | (CMP_ALWAYS << 16) | (CF_WRITE_NEVER << 20) | (CF_WRITE_ALWAYS << 24) |
                   (CF_CLAMP << 4) | (CF_WRAP << 6) | CF_FILTER_LINEAR);
  n = fake_fifo_writes(mark, SUB_TRIANGLE);
  check("replace color", fake_fifo_at(mark, SUB_TRIANGLE, n - 23, &mthd, &value) && value == 0xFFFFFFFFu);
  check("u", fake_fifo_at(mark, SUB_TRIANGLE, n - 18, &mthd, &value) && mthd == M_TLVERTEX + V_U);
  check_float("u value", fake_float(value), 0.5f);
  check("v", fake_fifo_at(mark, SUB_TRIANGLE, n - 17, &mthd, &value) && mthd == M_TLVERTEX + V_V);
  check_float("v value", fake_float(value), 0.25f);
  api.GlideShutdown();
}

/* Tests the clip window with the lower left origin, the swap of the
 * buffers, and the fog. */
static void test_clip_swap_fog(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  unsigned char table[GR_FOG_TABLE_SIZE];
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i;
  fake_reset(0x0019, 0x400000ul);
  sgl_glide_nv3(&api);
  api.GlideInit();
  check("open lower left", api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  mark = fake.count;
  api.ClipWindow(10, 20, 110, 220);
  check_method("clip point", mark, SUB_CLIP, M_CLIP_POINT, (260u << 16) | 10u);
  check_method("clip size", mark, SUB_CLIP, M_CLIP_SIZE, (200u << 16) | 100u);
  mark = fake.count;
  api.BufferSwap(1);
  check_method("swap", mark, SUB_TRIANGLE, M_SURF_OFFSET, 0);
  mark = fake.count;
  api.BufferSwap(0);
  check_method("swap again", mark, SUB_TRIANGLE, M_SURF_OFFSET, FRAME);
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) table[i] = 128;
  api.FogTable(table);
  api.FogMode(GR_FOG_WITH_TABLE);
  api.FogColorValue(0x102030);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].x = 10.0f * (float)i, v[i].y = 5.0f * (float)(i & 1), v[i].oow = 1.0f;
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("fog color", mark, SUB_TRIANGLE, M_FOG_COLOR, 0x102030);
  n = fake_fifo_writes(mark, SUB_TRIANGLE);
  check("fog", fake_fifo_at(mark, SUB_TRIANGLE, n - 24, &mthd, &value) && value >> 24 == 127);
  check("y flipped", fake_fifo_at(mark, SUB_TRIANGLE, n - 21, &mthd, &value) && mthd == M_TLVERTEX + V_Y);
  check_float("y value", fake_float(value), 480.0f);
  api.GlideShutdown();
}

/* Tests the LFB copies: RGB 555 of the card to RGB 565 and back, and
 * the raw Z values. */
static void test_lfb(void) {
  sgl_glide_api api;
  sgl_gr_lfbinfo info;
  uint16_t p = 0x7FFF, z = 0x1234;
  check("from 555 white", from_555(0x7FFF) == 0xFFFF);
  check("from 555 green", from_555(0x03E0) == 0x07E0);
  check("to 555 red", to_555(0xF800) == 0x7C00);
  check("to 555 blue", to_555(0x001F) == 0x001F);
  check("open", open_card(&api));
  memcpy(fake.vram + FRAME + 4u, &p, 2); /* the back buffer: buffer 1 */
  memcpy(fake.vram + 2 * FRAME + 1280u + 2u, &z, 2);
  check("read lock", api.LfbLock(GR_LFB_READ_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_ANY, GR_ORIGIN_UPPER_LEFT, 0,
                                 &info));
  check("read color", ((const uint16_t *)info.ptr)[2] == 0xFFFF);
  api.LfbUnlock(GR_LFB_READ_ONLY, GR_BUFFER_BACKBUFFER);
  check("read z lock", api.LfbLock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER, GR_LFBWRITEMODE_ANY, GR_ORIGIN_UPPER_LEFT,
                                   0, &info));
  check("read z", ((const uint16_t *)info.ptr)[640 + 1] == 0x1234);
  api.LfbUnlock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER);
  check("write lock", api.LfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_565, GR_ORIGIN_LOWER_LEFT,
                                  0, &info));
  memset(info.ptr, 0, 640u * 480u * 2u);
  ((uint16_t *)info.ptr)[0] = 0x07E0;
  api.LfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER);
  check("write green", fake_vram16(FRAME + 1280u * 479u) == 0x03E0);
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_open();
  test_triangle();
  test_texture();
  test_clip_swap_fog();
  test_lfb();
  if (failures) {
    printf("nv3: %d failures\n", failures);
    return 1;
  }
  printf("nv3: ok\n");
  return 0;
}
