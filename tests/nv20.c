/* nv20.c - the tests of the GeForce3, GeForce4 Ti and GeForce FX Glide
 * driver for DOS (backends/glide/glide_nv20.c) on a fake card (tests/fake/nv.h). No
 * emulator has these cards, thus these tests examine the writes of the driver: the
 * objects and the PGRAPH context in instance memory, the methods of a
 * triangle, the textures and the LFB.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#include "../backends/glide/glide_nv20.c"

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL nv20 %s\n", what);
    failures++;
  }
}

/* Records a failure when the last write of method mthd of the Kelvin
 * object at or after log entry from is not want. With no such write,
 * the value that the driver wrote before (its shadow) must be want. */
static void check_method(const char *what, size_t from, uint32_t mthd, uint32_t want) {
  uint32_t got = 0;
  int found = fake_method(from, SUB_3D, mthd, &got);
  if (!found && mthd < 4u * SHADOW && gf.known[mthd / 4]) got = gf.shadow[mthd / 4], found = 1;
  if (!found || got != want) {
    printf("FAIL nv20 %s: method %03x is %08x, not %08x\n", what, (unsigned)mthd, (unsigned)got, (unsigned)want);
    failures++;
  }
}

/* Records a failure when the float a is not near b. */
static void check_float(const char *what, float a, float b) {
  if (fabsf(a - b) > 1e-4f * (1.0f + fabsf(b))) {
    printf("FAIL nv20 %s: %g, not %g\n", what, (double)a, (double)b);
    failures++;
  }
}

/* Opens the driver on a fake card with device ID device: 640 x 480,
 * upper left origin. Gives 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  fake_reset(device, 0x2000000ul);
  sgl_glide_nv20(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_UPPER_LEFT, 2, 1);
}

/* Gives the 32-bit value at the byte offset offset of instance memory
 * (from the instance base 0x700000). */
static uint32_t ramin_at(uint32_t offset) { return fake_reg(0x700000u + offset); }

/* Tests that the driver finds only its cards, and that it reports two
 * TMUs. */
static void test_detect(void) {
  sgl_glide_api api;
  int32_t hw[64];
  fake_reset(0x0110, 0x2000000ul); /* a GeForce2 MX */
  sgl_glide_nv20(&api);
  api.GlideInit();
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  fake_reset(0x0202, 0x2000000ul);
  api.GlideInit();
  memset(hw, 0, sizeof hw);
  check("card", api.SstQueryHardware(hw));
  check("voodoo2", hw[1] == GR_SSTTYPE_VOODOO2);
  check("two tmus", hw[4] == 2);
  check("no limits", api.limits == 0);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests the objects, the hash entries, the PGRAPH context and the
 * render target that grSstWinOpen sets. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t mthd = 0, value = 0, frame = (640u * 2u * 480u + 0xFFFu) & ~0xFFFu;
  check("open", open_card(&api, 0x0200));
  check("mode", fake.mode == 0x111);
  check("kelvin", ramin_at(RAMIN_KELVIN) == 0x97);
  check("dma class", ramin_at(RAMIN_DMA) == 0x303D);
  check("dma limit", ramin_at(RAMIN_DMA + 4) == 0x1FFFFFFu);
  check("hash kelvin", ramin_at(0x10000 + 8 * 0x08) == 0x80000018u && ramin_at(0x10000 + 8 * 0x08 + 4) == 0x80011221u);
  check("hash dma", ramin_at(0x10000 + 8 * 0x09) == 0x80000019u && ramin_at(0x10000 + 8 * 0x09 + 4) == 0x80001220u);
  check("context table", ramin_at(RAMIN_CTXTAB) == RAMIN_GRCTX >> 4 && ramin_at(RAMIN_CTXTAB + 4) == 0);
  check("context table register", fake_reg(U_PGRAPH + 0x780) == RAMIN_CTXTAB >> 4);
  check("context valid", ramin_at(RAMIN_GRCTX) == 1);
  check("context value", ramin_at(RAMIN_GRCTX + 0x5A4) == 0x4B7FFFFFu);
  check("context repeat", ramin_at(RAMIN_GRCTX + 0x248C) == 0x10700FF9u);
  check("auto context switch", fake_reg(U_PGRAPH + 0x8C) == 0xF3CE0475u);
  check("no channel", fake_reg(U_PGRAPH + 0x148) == 0x1F000000u);
  check("pio fifo", fake_reg(U_PFIFO + 4 * 0x481) == 0);
  check("first method", fake_fifo_at(0, SUB_3D, 0, &mthd, &value) && mthd == M_OBJECT && value == H_KELVIN);
  check_method("engine", 0, M_ENGINE, 4);
  check_method("rt format", 0, M_RT_FORMAT, RT_LINEAR_Z16_R5G6B5);
  check_method("rt pitch", 0, M_RT_PITCH, (1280u << 16) | 1280u);
  check_method("color offset", 0, M_COLOR_OFFSET, frame);
  check_method("zeta offset", 0, M_ZETA_OFFSET, 2 * frame);
  check_method("viewport clip", 0, M_VIEWPORT_CLIP_HORIZ, 639u << 16);
  check_method("rt horiz", 0, M_RT_HORIZ, 640u << 16);
  check_method("rt vert", 0, M_RT_VERT, 480u << 16);
  check_method("projection", 0, M_PROJECTION_MATRIX + 20, 0x3F800000u);
  check_method("translate", 0, M_VIEWPORT_TRANSLATE, 0);
  check("tmu0 min", api.TexMinAddress(0) == 3 * frame);
  check("tmu1 after tmu0", api.TexMinAddress(1) == api.TexMaxAddress(0));
  check("tmu1 below instance memory", api.TexMaxAddress(1) <= 0x2000000ul - 0x100000ul);
  api.GlideShutdown();
  check("text mode", fake.mode == 3);
  check("unmapped", fake.maps == 0);
}

/* Tests the differences of the GeForce4 Ti (NV25): the class, the
 * context, the PGRAPH values of the chip and the hierarchical Z
 * buffer. */
static void test_nv25(void) {
  sgl_glide_api api;
  uint32_t value = 0, frame = (640u * 2u * 480u + 0xFFFu) & ~0xFFFu, hierz = (640u * 480u + 0xFFFu) & ~0xFFFu;
  check("open nv25", open_card(&api, 0x0253));
  check("kelvin nv25", ramin_at(RAMIN_KELVIN) == 0x597);
  check("context valid nv25", ramin_at(RAMIN_GRCTX + 0x28) == 1 && ramin_at(RAMIN_GRCTX) == 0);
  check("context value nv25", ramin_at(RAMIN_GRCTX + 0x5E0) == 0x4B7FFFFFu);
  check("context repeat nv25", ramin_at(RAMIN_GRCTX + 0x2374) == 0x10700FF9u);
  check("pgraph nv25", fake_reg(U_PGRAPH + 0x890) == 0x00A8CFFFu && fake_reg(U_PGRAPH + 0x880) == 0);
  check_method("hierz pitch", 0, M_HIERZ_PITCH, 640);
  check_method("hierz offset", 0, M_HIERZ_OFFSET, 3 * frame);
  check_method("dma hierz", 0, M_DMA_HIERZ, H_DMA_VRAM);
  check_method("rcomp nv25", 0, M_TEX_RCOMP, 0xDB6);
  check("no 1e68", !fake_method(0, SUB_3D, M_SUB_1E68, &value));
  check("textures after hierz", api.TexMinAddress(0) == 3 * frame + hierz);
  api.GlideShutdown();
  check("open nv28", open_card(&api, 0x0281));
  check("kelvin nv28", ramin_at(RAMIN_KELVIN) == 0x597);
  api.GlideShutdown();
  check("open nv20", open_card(&api, 0x0200));
  check("no hierz on nv20", !fake_method(0, SUB_3D, M_HIERZ_OFFSET, &value));
  check("pgraph nv20", fake_reg(U_PGRAPH + 0x880) == 0x0008C7DFu);
  api.GlideShutdown();
}

/* Tests the method stream of a triangle with the vertex color: the
 * begin, three vertices of 13 methods, and the end. The position is
 * (x w, y w, z w, w). */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i;
  check("open", open_card(&api, 0x0201));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) {
    v[i].x = 10.0f + 20.0f * (float)i, v[i].y = 20.0f + 10.0f * (float)(i & 1);
    v[i].r = 255.0f, v[i].g = 0.0f, v[i].b = 51.0f, v[i].a = 255.0f;
    v[i].ooz = 1000.0f, v[i].oow = 0.5f;
  }
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DepthBufferFunction(GR_CMP_LEQUAL);
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("depth on", mark, M_DEPTH_TEST_ENABLE, 1);
  check_method("depth func", mark, M_DEPTH_FUNC, 0x203);
  check_method("depth write", mark, M_DEPTH_WRITE_ENABLE, 1);
  check_method("combiner 1 rgb", mark, M_RC_IN_RGB + 4, (RC_PRIMARY << 24) | (RC_ONE << 16));
  check_method("tex 0 off", mark, M_TEX_ENABLE, 0);
  n = fake_fifo_writes(mark, SUB_3D);
  check("triangle methods", n >= 53);
  /* The last 53 writes: begin, 3 x 17, end. */
  check("begin", fake_fifo_at(mark, SUB_3D, n - 53, &mthd, &value) && mthd == M_VERTEX_BEGIN_END && value == 5);
  check("end", fake_fifo_at(mark, SUB_3D, n - 1, &mthd, &value) && mthd == M_VERTEX_BEGIN_END && value == 0);
  check("red", fake_fifo_at(mark, SUB_3D, n - 52, &mthd, &value) && mthd == M_VERTEX_COL_4F);
  check_float("red value", fake_float(value), 1.0f);
  check("blue", fake_fifo_at(mark, SUB_3D, n - 50, &mthd, &value) && mthd == M_VERTEX_COL_4F + 8);
  check_float("blue value", fake_float(value), 0.2f);
  check("x", fake_fifo_at(mark, SUB_3D, n - 39, &mthd, &value) && mthd == M_VERTEX_POS_4F);
  check_float("x value", fake_float(value), 20.0f);
  check("y", fake_fifo_at(mark, SUB_3D, n - 38, &mthd, &value) && mthd == M_VERTEX_POS_4F + 4);
  check_float("y value", fake_float(value), 40.0f);
  check("z", fake_fifo_at(mark, SUB_3D, n - 37, &mthd, &value) && mthd == M_VERTEX_POS_4F + 8);
  check_float("z value", fake_float(value), 2000.0f);
  check("w", fake_fifo_at(mark, SUB_3D, n - 36, &mthd, &value) && mthd == M_VERTEX_POS_4F + 12);
  check_float("w value", fake_float(value), 2.0f);
  /* The same state again: only the vertices go to the FIFO. */
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("state once", fake_fifo_writes(mark, SUB_3D) == 53);
  /* A triangle out of the range of the card is not drawn. */
  mark = fake.count;
  v[1].x = 5000.0f;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("far triangle", fake_fifo_writes(mark, SUB_3D) == 0);
  api.GlideShutdown();
}

/* Tests a texture of 8 x 8 texels with 4 levels: the offsets of the
 * levels, the swizzled order, the texture methods, the combiners and
 * the texture coordinates. */
static void test_texture(void) {
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  uint16_t texels[64 + 16 + 4 + 1];
  unsigned long start;
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i, wl = 0, hl = 0;
  check("open", open_card(&api, 0x0203));
  for (i = 0; i < (int)(sizeof texels / sizeof texels[0]); i++) texels[i] = (uint16_t)(0x1000 + i);
  info.large_lod = 5, info.small_lod = GR_LOD_1, info.aspect = GR_ASPECT_1x1, info.format = GR_TEXFMT_RGB_565;
  info.data = texels;
  check("level 1", level_offset(3, 3, 1, &wl, &hl) == 128 && wl == 2 && hl == 2);
  check("level 2", level_offset(3, 3, 2, &wl, &hl) == 160 && wl == 1);
  check("level 3", level_offset(3, 3, 3, &wl, &hl) == 168 && wl == 0);
  check("memory", api.TexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info) == 256);
  check("swizzle wide", swizzle(5, 1, 3, 1) == 0x0B);
  start = api.TexMinAddress(1);
  api.TexDownloadMipMap(1, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  check("texel 0,0", fake_vram16((uint32_t)start) == 0x1000);
  check("texel 1,0", fake_vram16((uint32_t)start + 2) == 0x1001);
  check("texel 0,1", fake_vram16((uint32_t)start + 4) == 0x1008);
  check("texel 1,1", fake_vram16((uint32_t)start + 6) == 0x1009);
  check("texel 2,0", fake_vram16((uint32_t)start + 8) == 0x1002);
  check("level 1 texel", fake_vram16((uint32_t)start + 128) == 0x1040);
  check("level 2 texel", fake_vram16((uint32_t)start + 160) == 0x1050);
  check("level 3 texel", fake_vram16((uint32_t)start + 168) == 0x1054);
  /* TMU 1 only (the combine of TMU 0 is OTHER), GL_MODULATE. */
  api.TexSource(1, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexMipMapMode(1, GR_MIPMAP_NEAREST, 0);
  api.TexFilterMode(1, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(1, GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_CLAMP);
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_ONE, 0, 0);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) {
    v[i].x = 100.0f + 50.0f * (float)i, v[i].y = 100.0f + 30.0f * (float)(i & 1), v[i].oow = 0.25f;
    v[i].tmu[1].sow = 128.0f * 0.25f, v[i].tmu[1].tow = 64.0f * 0.25f;
  }
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("tex 0 off", mark, M_TEX_ENABLE, 0);
  check_method("tex 1 offset", mark, M_TEX_OFFSET + 0x40, (uint32_t)start);
  check_method("tex 1 format", mark, M_TEX_FORMAT + 0x40, 0x00010029u | 0x500u | (3u << 20) | (3u << 24) | 0x80000u);
  check_method("tex 1 wrap", mark, M_TEX_WRAP + 0x40, 0x00010301u);
  check_method("tex 1 enable", mark, M_TEX_ENABLE + 0x40, 0x40000000u | (3u << 14));
  check_method("tex 1 filter", mark, M_TEX_FILTER + 0x40, (2u << 24) | (4u << 16) | 0x2000u);
  check_method("shader", mark, M_TEX_SHADER_OP, 0x20);
  check_method("stages", mark, M_RC_ENABLE, 2);
  check_method("combiner 0", mark, M_RC_IN_RGB, (RC_TEXTURE1 << 24) | (RC_ONE << 16));
  check_method("modulate", mark, M_RC_IN_RGB + 4, (RC_SPARE0 << 24) | (RC_PRIMARY << 16));
  check_method("no fog", mark, M_RC_FINAL0, (RC_ONE << 24) | (RC_SPARE0 << 16) | (RC_ONE << 8));
  n = fake_fifo_writes(mark, SUB_3D);
  /* The first vertex: TX1 (s, t, 0, 1) after the color and TX0. */
  check("tx1 s", fake_fifo_at(mark, SUB_3D, n - 44, &mthd, &value) && mthd == M_VERTEX_TX1_4F);
  check_float("s value", fake_float(value), 0.5f);
  check("tx1 t", fake_fifo_at(mark, SUB_3D, n - 43, &mthd, &value) && mthd == M_VERTEX_TX1_4F + 4);
  check_float("t value", fake_float(value), 0.25f);
  check("tx1 q", fake_fifo_at(mark, SUB_3D, n - 41, &mthd, &value) && mthd == M_VERTEX_TX1_4F + 12);
  check_float("q value", fake_float(value), 1.0f);
  /* A download out of the range of the TMU is not done. */
  mark = fake.count;
  texels[0] = 0x7777;
  api.TexDownloadMipMap(1, api.TexMaxAddress(1) - 0x80, GR_MIPMAPLEVELMASK_BOTH, &info);
  check("far download", fake_vram16((uint32_t)api.TexMaxAddress(1) - 0x80) == 0);
  api.GlideShutdown();
}

/* Tests the fog combiner, the fog coordinate, the blend and the alpha
 * test. */
static void test_fog_blend(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  unsigned char table[GR_FOG_TABLE_SIZE];
  size_t mark, n;
  uint32_t mthd = 0, value = 0;
  int i;
  check("open", open_card(&api, 0x0200));
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) table[i] = 255;
  api.FogTable(table);
  api.FogMode(GR_FOG_WITH_TABLE);
  api.FogColorValue(0x102030);
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(16);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].x = 10.0f * (float)i, v[i].y = 5.0f * (float)(i & 1), v[i].oow = 1.0f;
  mark = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_method("fog on", mark, M_FOG_ENABLE, 1);
  check_method("fog color", mark, M_FOG_COLOR, 0xFF302010u);
  check_method("fog final", mark, M_RC_FINAL0,
               ((RC_FOG | RC_ALPHA) << 24) | (RC_SPARE0 << 16) | (RC_FOG << 8));
  check_method("blend on", mark, M_BLEND_FUNC_ENABLE, 1);
  check_method("blend src", mark, M_BLEND_FUNC_SRC, 0x302);
  check_method("blend dst", mark, M_BLEND_FUNC_DST, 0x303);
  check_method("alpha test", mark, M_ALPHA_FUNC_ENABLE, 1);
  check_method("alpha func", mark, M_ALPHA_FUNC_FUNC, 0x204);
  check_method("alpha ref", mark, M_ALPHA_FUNC_REF, 16);
  n = fake_fifo_writes(mark, SUB_3D);
  check("fog coordinate", fake_fifo_at(mark, SUB_3D, n - 40, &mthd, &value) && mthd == M_VERTEX_FOG_1F);
  check_float("full fog", fake_float(value), 1.0f);
  api.GlideShutdown();
}

/* Tests the clip window with the two origins, the swap of the buffers,
 * and the clear. */
static void test_clip_swap(void) {
  sgl_glide_api api;
  size_t mark;
  uint32_t frame = (640u * 2u * 480u + 0xFFFu) & ~0xFFFu, value = 0;
  check("open", open_card(&api, 0x0200));
  mark = fake.count;
  api.ClipWindow(10, 20, 110, 220);
  check_method("clip horiz", mark, M_RT_HORIZ, (100u << 16) | 10u);
  check_method("clip vert", mark, M_RT_VERT, (200u << 16) | 20u);
  api.SstWinClose();
  fake_reset(0x0200, 0x2000000ul);
  api.GlideInit();
  check("open lower left", api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  mark = fake.count;
  api.ClipWindow(10, 20, 110, 220);
  check_method("clip vert lower left", mark, M_RT_VERT, (200u << 16) | 260u);
  mark = fake.count;
  api.BufferSwap(1);
  check_method("swap", mark, M_COLOR_OFFSET, 0);
  mark = fake.count;
  api.BufferSwap(0);
  check_method("swap again", mark, M_COLOR_OFFSET, frame);
  mark = fake.count;
  api.ColorMask(0, 0);
  api.DepthMask(0);
  api.BufferClear(0, 0, 0);
  check("clear with no writes", fake_fifo_writes(mark, SUB_3D) == 0);
  api.ColorMask(1, 0);
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.BufferClear(0xFF0000, 0, 0xFFFF);
  check_method("clear depth off", mark, M_DEPTH_TEST_ENABLE, 0);
  check("clear quad", fake_method(mark, SUB_3D, M_VERTEX_BEGIN_END, &value));
  api.GlideShutdown();
}

/* Tests the copies of the LFB lock: a read of the Z buffer and a write
 * to the back buffer, with the lower left origin. */
static void test_lfb(void) {
  sgl_glide_api api;
  sgl_gr_lfbinfo info;
  uint32_t frame = (640u * 2u * 480u + 0xFFFu) & ~0xFFFu;
  uint16_t z = 0xABCD;
  check("open", open_card(&api, 0x0200));
  memcpy(fake.vram + 2 * frame + 1280u * 479u + 6u, &z, 2);
  check("read lock", api.LfbLock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER, GR_LFBWRITEMODE_ANY, GR_ORIGIN_LOWER_LEFT, 0,
                                 &info));
  check("read z", ((const uint16_t *)info.ptr)[3] == 0xABCD);
  check("read stride", info.stride == 1280);
  api.LfbUnlock(GR_LFB_READ_ONLY, GR_BUFFER_AUXBUFFER);
  check("write lock", api.LfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_565, GR_ORIGIN_UPPER_LEFT,
                                  0, &info));
  memset(info.ptr, 0, 640u * 480u * 2u);
  ((uint16_t *)info.ptr)[640 * 2 + 5] = 0xF800;
  api.LfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER);
  check("write back buffer", fake_vram16(frame + 1280u * 2u + 10u) == 0xF800);
  api.GlideShutdown();
}

/* Gives 1 when a write of value to the register reg is in the log. */
static int wrote(uint32_t reg, uint32_t value) {
  size_t i;
  for (i = 0; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == reg && fake.log[i].value == value) return 1;
  return 0;
}

/* Gives 1 when the log has a write to the register reg. */
static int wrote_any(uint32_t reg) {
  size_t i;
  for (i = 0; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == reg) return 1;
  return 0;
}

/* Tests the GeForce FX: the Kelvin class of the NV25, the PGRAPH
 * context and the PGRAPH values of each family (NV30, NV34, NV35), the
 * RDI values of the NV34, and the memory timings of the NV30, the NV31
 * and the NV35. */
static void test_fx(void) {
  static const struct {
    uint16_t device;
    int chipset;
    uint32_t value_at, repeat_at; /* 0x4B7FFFFF and the last 0x10700FF9 of the context */
  } cards[] = {{0x0301, 0x30, 0x550, 0x3088}, {0x0312, 0x31, 0x550, 0x3088}, {0x0322, 0x34, 0x544, 0x271C},
               {0x0331, 0x35, 0x54C, 0x308C}, {0x0333, 0x35, 0x54C, 0x308C}, {0x0342, 0x36, 0x54C, 0x308C}};
  sgl_glide_api api;
  int32_t hw[64];
  size_t i;
  for (i = 0; i < sizeof cards / sizeof cards[0]; i++) {
    int c = cards[i].chipset, timed = c == 0x30 || c == 0x31 || c == 0x35;
    check("open fx", open_card(&api, cards[i].device));
    check("chipset fx", gf.chipset == c && gf.nv25);
    memset(hw, 0, sizeof hw);
    check("two tmus fx", api.SstQueryHardware(hw) && hw[4] == 2);
    check("kelvin fx", ramin_at(RAMIN_KELVIN) == 0x597);
    check("context valid fx", ramin_at(RAMIN_GRCTX + 0x28) == 1 && ramin_at(RAMIN_GRCTX) == 0);
    check("context value fx", ramin_at(RAMIN_GRCTX + cards[i].value_at) == 0x4B7FFFFFu);
    check("context repeat fx", ramin_at(RAMIN_GRCTX + cards[i].repeat_at) == 0x10700FF9u &&
                                   ramin_at(RAMIN_GRCTX + cards[i].repeat_at + 16) == 0);
    check("context table fx", fake_reg(U_PGRAPH + 0x780) == RAMIN_CTXTAB >> 4);
    check("pgraph fx", fake_reg(U_PGRAPH + 0x8C) == 0xF2DE0475u && fake_reg(U_PGRAPH + 0x890) == 0x01B463FFu);
    check("ctx control fx", wrote(U_PGRAPH + 0x144, 0x10000100u));
    check("no channel fx", fake_reg(U_PGRAPH + 0x148) == 0x1F000000u);
    check("no nv20 pgraph", !wrote_any(U_PGRAPH + 0x9A0));
    check("rdi nv34", wrote(U_PGRAPH + 0x750, 0x00E00004u) == (c == 0x34));
    check("ram config", wrote(U_PGRAPH + 0x750, 0x00EA0004u));
    check("timings", wrote_any(U_PFB + 0x37C) == timed);
    check("rop count", wrote_any(U_PFB + 0x37C + 0xC * 2) == (timed && c != 0x31));
    {
      uint32_t object = 0;
      check("first method fx", fake_method(0, SUB_3D, M_OBJECT, &object) && object == H_KELVIN);
    }
    check_method("rcomp fx", 0, M_TEX_RCOMP, 0xDB6);
    api.GlideShutdown();
  }
  /* The refresh values of the NV35: no bias gives 0x80 in each byte;
   * a bias of 1 (bits 4 to 7 of 0x122C for byte 0) adds 2. */
  fake_reset(0x0331, 0x2000000ul);
  sgl_glide_nv20(&api);
  api.GlideInit();
  *(uint32_t *)(fake.regs + 0x122C) = 0x10;
  check("open nv35", api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_UPPER_LEFT, 2, 1));
  check("refresh bias", fake_reg(U_PFB + 0x37C) == 0x80808082u && fake_reg(U_PFB + 0x380) == 0x80808080u);
  api.GlideShutdown();
  check("unmapped fx", fake.maps == 0);
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_nv25();
  test_fx();
  test_triangle();
  test_texture();
  test_fog_blend();
  test_clip_swap();
  test_lfb();
  if (failures) {
    printf("nv20: %d failures\n", failures);
    return 1;
  }
  printf("nv20: ok\n");
  return 0;
}
