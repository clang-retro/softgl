/* radeon.c - the tests of the Radeon Glide driver for DOS (backends/
 * glide/glide_radeon.c) on a fake card (tests/fake/nv.h). No emulator
 * has a Radeon, thus these tests examine the register writes of the
 * driver: the state of grSstWinOpen, the vertices of a triangle, the
 * combiners, the texture layout and the fills, for the R100 and for the
 * R200.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#define SGL_RADEON_STORE(addr, value) fake_store((addr), (value))

#include "../backends/glide/glide_radeon.c"

/* The start of video memory for the engine in the fake MC_FB_LOCATION. */
#define FB_LOCATION 0xE0000000u

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL radeon %s\n", what);
    failures++;
  }
}

/* Gives the last value that the driver wrote to reg at or after log
 * entry from in *value. Gives 1 when there is one. */
static int last_write(size_t from, uint32_t reg, uint32_t *value) {
  size_t i;
  int found = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == reg) *value = fake.log[i].value, found = 1;
  return found;
}

/* Records a failure when the register reg does not hold want: the last
 * write at or after from, or else the value that the driver keeps. */
static void check_reg(const char *what, size_t from, uint32_t reg, uint32_t want) {
  uint32_t got = 0;
  int found = last_write(from, reg, &got);
  if (!found && reg < R_REGS_END && rd.known[reg / 4]) got = rd.last[reg / 4], found = 1;
  if (!found || got != want) {
    printf("FAIL radeon %s: register %04x is %08x, not %08x\n", what, (unsigned)reg, (unsigned)got,
           (unsigned)want);
    failures++;
  }
}

/* Records a failure when the float a is not near b. */
static void check_float(const char *what, float a, float b) {
  if (fabsf(a - b) > 1e-4f * (1.0f + fabsf(b))) {
    printf("FAIL radeon %s: %g, not %g\n", what, (double)a, (double)b);
    failures++;
  }
}

/* Gives the n-th write to SE_PORT_DATA0 at or after from. */
static uint32_t port_data(size_t from, size_t n) {
  size_t i;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == R_SE_PORT_DATA0 && n-- == 0) return fake.log[i].value;
  return 0xDEADBEEFu;
}

/* Gives the number of writes to SE_PORT_DATA0 at or after from. */
static size_t port_count(size_t from) {
  size_t i, n = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == R_SE_PORT_DATA0) n++;
  return n;
}

/* Sets a new fake Radeon with the device ID device: the registers in
 * region 2, video memory in region 0, an idle engine with an empty
 * FIFO, and video memory at FB_LOCATION for the engine. */
static void reset_card(uint16_t device) {
  uint32_t status = RBBM_FIFO_SIZE, mc = (FB_LOCATION >> 16) | 0xFFFF0000u;
  fake_reset(device, 0x2000000ul);
  fake.regs_bar = 2;
  fake.vram_bar = 0;
  memcpy(fake.regs + R_RBBM_STATUS, &status, 4);
  memcpy(fake.regs + R_MC_FB_LOCATION, &mc, 4);
}

/* Opens the driver on a fake card: 640 x 480, lower left origin. Gives
 * 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  reset_card(device);
  sgl_glide_radeon(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* Tests that the driver finds the R100 and the R200 chips, and no Rage
 * 128. */
static void test_detect(void) {
  sgl_glide_api api;
  int32_t hw[64];
  reset_card(0x5046); /* a Rage 128 Pro */
  sgl_glide_radeon(&api);
  api.GlideInit();
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  reset_card(0x5144); /* a Radeon (R100) */
  api.GlideInit();
  memset(hw, 0, sizeof hw);
  check("r100", api.SstQueryHardware(hw) && hw[0] == 1 && !rd.r200 && !rd.tcl_bypass);
  check("no limits", api.limits == 0);
  api.GlideShutdown();
  reset_card(0x5159); /* a Radeon VE (RV100): no TCL engine */
  api.GlideInit();
  check("rv100", api.SstQueryHardware(hw) && !rd.r200 && rd.tcl_bypass);
  api.GlideShutdown();
  reset_card(0x5960); /* a Radeon 9200 (RV280) */
  api.GlideInit();
  check("r200", api.SstQueryHardware(hw) && rd.r200);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests the state that grSstWinOpen writes for the R100 and the R200. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t frame = 640u * 2u * 480u;
  check("open r100", open_card(&api, 0x5144));
  check("mode", fake.mode == 0x111);
  check("fb location", rd.fb_location == FB_LOCATION);
  check("buffers", rd.buffers == 3 && rd.buffer[1] == frame && rd.zbuffer == 3u * frame);
  check_reg("color offset", 0, R_RB3D_COLOROFFSET, FB_LOCATION + frame);
  check_reg("color pitch", 0, R_RB3D_COLORPITCH, 640u);
  check_reg("depth offset", 0, R_RB3D_DEPTHOFFSET, FB_LOCATION + 3u * frame);
  check_reg("depth pitch", 0, R_RB3D_DEPTHPITCH, 640u);
  check_reg("r100 vertex format", 0, R1_SE_VTX_FMT, 0x800000C9u);
  check_reg("r100 coord format", 0, R1_SE_COORD_FMT, 3u);
  check_reg("r100 tcl", 0, R_SE_CNTL_STATUS, 0u);
  check_reg("scissor top left", 0, R_RE_TOP_LEFT, 0u);
  check_reg("scissor bottom right", 0, R_RE_WIDTH_HEIGHT, (479u << 16) | 639u);
  api.GlideShutdown();
  check("text mode", fake.mode == 3);
  check("open r200", open_card(&api, 0x4242));
  check_reg("r200 vertex format 0", 0, R2_SE_VTX_FMT_0, 0x2803u);
  check_reg("r200 vertex format 1", 0, R2_SE_VTX_FMT_1, 2u);
  check_reg("r200 vte", 0, R2_SE_VTE_CNTL, 0x300u);
  check_reg("r200 vap", 0, R2_SE_VAP_CNTL, 9u << 18);
  check_reg("r200 perspective", 0, R2_RE_CNTL, 8u);
  check_reg("r200 combiner output", 0, R2_PP_TXCBLEND2_0, 0x11000u);
  api.GlideShutdown();
}

/* Tests the vertices of a smooth triangle: the Y flip of the lower left
 * origin, Z from 0 to 1, the packed colors, the fog factor and the
 * primitive of SE_VF_CNTL. */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  size_t from;
  uint32_t vf = 0;
  int i;
  check("open", open_card(&api, 0x5144));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[0].x = 10.0f, v[0].y = 20.0f, v[0].ooz = 65535.0f, v[0].r = 255.0f;
  v[1].x = 100.0f, v[1].y = 20.0f, v[1].g = 255.0f;
  v[2].x = 10.0f, v[2].y = 200.0f, v[2].ooz = 32767.5f, v[2].b = 255.0f;
  from = fake.count;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("one vf_cntl", last_write(from, R_SE_VF_CNTL, &vf));
  check("triangle list", vf == (VF_TRIANGLES | R1_VF_RADEON_MODE | (3u << VF_COUNT_SHIFT)));
  check("24 dwords", port_count(from) == 24);
  check_float("x0", fake_float(port_data(from, 0)), 10.0f);
  check_float("y0", fake_float(port_data(from, 1)), 460.0f);
  check_float("z0", fake_float(port_data(from, 2)), 1.0f);
  check_float("w0", fake_float(port_data(from, 3)), 1.0f);
  check("color0", port_data(from, 4) == 0xFFFF0000u);
  check("no fog", port_data(from, 5) == 0xFF000000u);
  check("color1", port_data(from, 8 + 4) == 0xFF00FF00u);
  check_float("y2", fake_float(port_data(from, 16 + 1)), 280.0f);
  check_float("z2", fake_float(port_data(from, 16 + 2)), 0.5f);
  check_reg("z test", from, R_RB3D_ZSTENCILCNTL, (1u << ZS_TEST_SHIFT) | ZS_WRITE);
  check_reg("rb3d cntl", from, R_RB3D_CNTL, RB_RGB565 | RB_PLANE_MASK | RB_Z | RB_DITHER);
  check_reg("pp cntl", from, R_PP_CNTL, PP_TEX_BLEND_0);
  check_reg("vertex color", from, R1_PP_TXCBLEND_0, R1_ADD | R1_CLAMP | (R1_C_DIFFUSE_COLOR << ARG_C_SHIFT));
  check_reg("vertex alpha", from, R1_PP_TXABLEND_0, R1_ADD | R1_CLAMP | (R1_A_DIFFUSE_ALPHA << R1_ALPHA_C_SHIFT));
  /* The blend of glide.c for GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, and
   * the alpha test. */
  from = fake.count;
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(128);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_reg("blend", from, R_RB3D_BLENDCNTL, (38u << BLEND_SRC_SHIFT) | (39u << BLEND_DST_SHIFT));
  check_reg("blend on", from, R_RB3D_CNTL, RB_RGB565 | RB_PLANE_MASK | RB_Z | RB_DITHER | RB_BLEND);
  check_reg("alpha test", from, R_PP_MISC, 128u | (5u << ALPHA_TEST_SHIFT));
  check_reg("alpha test on", from, R_PP_CNTL, PP_TEX_BLEND_0 | PP_ALPHA_TEST);
  /* A second triangle with the same state writes no state. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("only the triangle", fake.count - from == 25);
  api.GlideShutdown();
}

/* Tests a textured triangle: the texture registers, the layout of the
 * levels in video memory, the combiners of GL_MODULATE and GL_DECAL on
 * the R100 and the R200, and S and T. */
static void test_texture(void) {
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  uint16_t texels[64 * 32 + 32 * 16 + 16 * 8 + 8 * 4 + 4 * 2 + 2 * 1 + 1];
  unsigned long start, need;
  size_t from;
  int i, r200;
  for (i = 0; i < (int)(sizeof texels / sizeof texels[0]); i++) texels[i] = (uint16_t)i;
  memset(&info, 0, sizeof info);
  info.large_lod = GR_LOD_256 + 2; /* 64 x 32 */
  info.small_lod = GR_LOD_1;
  info.aspect = GR_ASPECT_1x1 - 1; /* 2 x 1 */
  info.format = GR_TEXFMT_ARGB_4444;
  info.data = texels;
  for (r200 = 0; r200 < 2; r200++) {
    check("open", open_card(&api, r200 ? 0x5148 : 0x5157));
    start = api.TexMinAddress(0);
    need = api.TexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info);
    /* The rows: 128, 64, 32, 32 (16 texels), 32 (8), 32 (4), 32 (2)
     * bytes, by 32, 16, 8, 4, 2, 1, 1 rows. */
    check("memory", need == ((128ul * 32 + 64 * 16 + 32 * 8 + 32 * 4 + 32 * 2 + 32 + 32 + 63) & ~63ul));
    api.TexDownloadMipMap(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
    check("level 0 row 1", fake_vram16((uint32_t)start + 128u) == 64u);
    check("level 1", fake_vram16((uint32_t)start + 128u * 32u) == 64u * 32u);
    check("level 3 padding", fake_vram16((uint32_t)start + 128u * 32u + 64u * 16u + 32u * 8u + 32u) ==
                                  64u * 32u + 32u * 16u + 16u * 8u + 8u);
    api.TexSource(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
    api.TexFilterMode(0, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
    api.TexMipMapMode(0, GR_MIPMAP_NEAREST, 0);
    api.TexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
    api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                     GR_COMBINE_OTHER_TEXTURE, 0);
    api.AlphaCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                     GR_COMBINE_OTHER_TEXTURE, 0);
    memset(v, 0, sizeof v);
    for (i = 0; i < 3; i++) v[i].oow = v[i].tmu[0].oow = 0.5f;
    v[1].x = 64.0f;
    v[2].y = 64.0f;
    v[1].tmu[0].sow = 128.0f; /* s = 256 at w = 2: the right edge */
    v[2].tmu[0].tow = 64.0f;  /* t = 128 at w = 2: the bottom edge */
    from = fake.count;
    api.DrawTriangle(&v[0], &v[1], &v[2]);
    check_reg("tex on", from, R_PP_CNTL, PP_TEX_0 | PP_TEX_BLEND_0);
    check_reg("filter", from, r200 ? R2_PP_TXFILTER_0 : R1_PP_TXFILTER_0,
              TF_MAG_LINEAR | TF_MIN_LINEAR_MIP_NEAREST | (6u << TF_MAX_MIP_SHIFT) | TF_CLAMP_S);
    check_reg("format", from, r200 ? R2_PP_TXFORMAT_0 : R1_PP_TXFORMAT_0,
              TX_ARGB4444 | TX_ALPHA_IN_MAP | (6u << TX_WIDTH_SHIFT) | (5u << TX_HEIGHT_SHIFT) |
                  (r200 ? 0u : R1_TX_PERSPECTIVE));
    check_reg("offset", from, r200 ? R2_PP_TXOFFSET_0 : R1_PP_TXOFFSET_0, FB_LOCATION + (uint32_t)start);
    if (r200) {
      check_reg("modulate", from, R2_PP_TXCBLEND_0,
                R2_MADD | (R2_C_R0_COLOR << ARG_A_SHIFT) | (R2_C_DIFFUSE_COLOR << ARG_B_SHIFT));
      check_reg("alpha product", from, R2_PP_TXABLEND_0,
                R2_MADD | (R2_A_R0_ALPHA << ARG_A_SHIFT) | (R2_A_DIFFUSE_ALPHA << ARG_B_SHIFT));
    } else {
      check_reg("modulate", from, R1_PP_TXCBLEND_0,
                R1_ADD | R1_CLAMP | (R1_C_T0_COLOR << ARG_A_SHIFT) | (R1_C_DIFFUSE_COLOR << ARG_B_SHIFT));
      check_reg("alpha product", from, R1_PP_TXABLEND_0,
                R1_ADD | R1_CLAMP | (R1_A_T0_ALPHA << ARG_A_SHIFT) | (R1_A_DIFFUSE_ALPHA << R1_ALPHA_B_SHIFT));
    }
    check_float("w", fake_float(port_data(from, 3)), 0.5f);
    check_float("s1", fake_float(port_data(from, 8 + 6)), 1.0f);
    check_float("t2", fake_float(port_data(from, 16 + 7)), 1.0f);
    from = fake.count;
    api.ColorCombine(GR_COMBINE_FUNCTION_BLEND, GR_COMBINE_FACTOR_TEXTURE_ALPHA, GR_COMBINE_LOCAL_ITERATED,
                     GR_COMBINE_OTHER_TEXTURE, 0);
    api.DrawTriangle(&v[0], &v[1], &v[2]);
    if (r200)
      check_reg("decal", from, R2_PP_TXCBLEND_0,
                R2_LERP | (R2_C_DIFFUSE_COLOR << ARG_A_SHIFT) | (R2_C_R0_COLOR << ARG_B_SHIFT) |
                    (R2_C_R0_ALPHA << ARG_C_SHIFT));
    else
      check_reg("decal", from, R1_PP_TXCBLEND_0,
                R1_BLEND | R1_CLAMP | (R1_C_DIFFUSE_COLOR << ARG_A_SHIFT) | (R1_C_T0_COLOR << ARG_B_SHIFT) |
                    (R1_C_T0_ALPHA << ARG_C_SHIFT));
    api.GlideShutdown();
  }
}

/* Tests grBufferClear (two 2D fills in the clip window), the fog, the
 * clip window and the swap of the buffers. */
static void test_clear_fog_swap(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  unsigned char table[GR_FOG_TABLE_SIZE];
  size_t from;
  uint32_t frame = 640u * 2u * 480u;
  int i;
  check("open", open_card(&api, 0x5144));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.ClipWindow(10, 20, 110, 70);
  check_reg("clip top left", 0, R_RE_TOP_LEFT, ((480u - 70u) << 16) | 10u);
  check_reg("clip bottom right", 0, R_RE_WIDTH_HEIGHT, ((480u - 70u + 49u) << 16) | 109u);
  from = fake.count;
  api.BufferClear(0x00FF0000ul, 0, 0xFFFF);
  check_reg("fill size", from, R_DST_HEIGHT_WIDTH, (50u << 16) | 100u);
  check_reg("fill place", from, R_DST_Y_X, (410u << 16) | 10u);
  check_reg("z fill value", from, R_DP_BRUSH_FRGD_CLR, 0xFFFFu);
  check_reg("z fill target", from, R_DST_PITCH_OFFSET, (20u << 22) | ((FB_LOCATION + 3u * frame) >> 10));
  check_reg("3d waits for 2d", from, R_WAIT_UNTIL, WAIT_2D_IDLECLEAN);
  api.ClipWindow(0, 0, 640, 480);
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) table[i] = (unsigned char)(i * 4);
  api.FogTable(table);
  api.FogColorValue(0x123456);
  api.FogMode(GR_FOG_WITH_TABLE);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f / 8.0f; /* w = 8: entry 12, fog 48 */
  v[1].x = 64.0f;
  v[2].y = 64.0f;
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_reg("fog color", 0, R_PP_FOG_COLOR, 0x123456u | FOG_VERTEX_SPEC_ALPHA);
  check_reg("fog on", from, R_PP_CNTL, PP_TEX_BLEND_0 | PP_FOG);
  check("fog factor", port_data(from, 5) == (255u - 48u) << 24);
  api.BufferSwap(1);
  check("front", rd.front == 1 && rd.back == 2);
  check_reg("new target", 0, R_RB3D_COLOROFFSET, FB_LOCATION + 2u * frame);
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_triangle();
  test_texture();
  test_clear_fog_swap();
  if (failures) return 1;
  printf("radeon: ok\n");
  return 0;
}
