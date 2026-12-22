/* savage3d.c - the tests of the Savage3D series part of the Savage Glide
 * driver for DOS (backends/glide/glide_savage.c) on a fake card
 * (tests/fake/nv.h). No emulator has a Savage3D, a Savage/MX or a
 * Savage/IX, thus these tests examine the register writes and the BCI
 * commands of the driver.
 *
 * The fake gives video memory as PCI region 0. The registers are at 16
 * MB in region 0, thus the fake keeps them in its video memory too.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#define SGL_SAVAGE_STORE(addr, value) fake_store((addr), (value))

#include "../backends/glide/glide_savage.c"

/* The registers of the Savage3D series in the video memory of the fake
 * card, and the video memory that VBE gives. */
#define REGS 0x01000000u
#define MEMORY 0x800000u

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL savage3d %s\n", what);
    failures++;
  }
}

/* Gives 1 when log entry i is a write to the BCI FIFO. */
static int is_bci(size_t i) {
  return fake.log[i].region == 1 && fake.log[i].offset >= REGS + R_BCI && fake.log[i].offset < REGS + R_BCI + 0x8000u;
}

/* Gives the last value of a SetRegister command for the 3D register
 * index at or after log entry from in *value. Gives 1 when there is
 * one. */
static int bci_reg(size_t from, int index, uint32_t *value) {
  size_t i;
  int found = 0;
  for (i = from; i + 1 < fake.count; i++)
    if (is_bci(i) && fake.log[i].value == (CMD_SET_REGISTER | (1u << 16) | (uint32_t)index) && is_bci(i + 1))
      *value = fake.log[i + 1].value, found = 1;
  return found;
}

/* Records a failure when the 3D register index does not hold want. */
static void check_bci(const char *what, size_t from, int index, uint32_t want) {
  uint32_t got = 0;
  if (!bci_reg(from, index, &got) || got != want) {
    printf("FAIL savage3d %s: register %02x is %08x, not %08x\n", what, (unsigned)index, (unsigned)got,
           (unsigned)want);
    failures++;
  }
}

/* Gives the first DrawPrimitive command at or after log entry from, or
 * 0. */
static uint32_t draw_command(size_t from) {
  size_t i;
  for (i = from; i < fake.count; i++)
    if (is_bci(i) && (fake.log[i].value & 0xFF000000u) == CMD_DRAW_PRIM) return fake.log[i].value;
  return 0;
}

/* Gives the last write to the register reg at or after from in *value.
 * Gives 1 when there is one. */
static int last_write(size_t from, uint32_t reg, uint32_t *value) {
  size_t i;
  int found = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 1 && fake.log[i].offset == REGS + reg) *value = fake.log[i].value, found = 1;
  return found;
}

/* Sets a new fake card with the device ID device: video memory in
 * region 0 and an idle engine with an empty FIFO. */
static void reset_card(uint16_t device) {
  uint32_t idle_s3d = 0x00080000u, idle_s4 = 0x00E00000u;
  fake_reset(device, MEMORY);
  fake.regs_bar = 5;
  fake.vram_bar = 0;
  memcpy(fake.vram + REGS + R_STATUS_S3D, &idle_s3d, 4);
  memcpy(fake.vram + REGS + R_STATUS, &idle_s4, 4);
}

/* Opens the driver on a fake card: 640 x 480, lower left origin. Gives
 * 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  reset_card(device);
  sgl_glide_savage(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* Tests that the driver finds the cards of the Savage3D series, and that
 * a Savage4 is not one of them. */
static void test_detect(void) {
  static const uint16_t ids[] = {0x8A20, 0x8A21, 0x8C10, 0x8C11, 0x8C12, 0x8C13};
  sgl_glide_api api;
  int32_t hw[64];
  size_t i;
  sgl_glide_savage(&api);
  for (i = 0; i < sizeof ids / sizeof ids[0]; i++) {
    reset_card(ids[i]);
    api.GlideInit();
    memset(hw, 0, sizeof hw);
    check("card", api.SstQueryHardware(hw) && hw[0] == 1);
    check("series", sv.s3d && !sv.pro && sv.aperture_pitch == 0x2000u);
    check("regions", sv.lfb_phys == FAKE_BAR1 && sv.regs == fake.vram + REGS);
    api.GlideShutdown();
  }
  reset_card(0x8A22); /* a Savage4: registers in region 0 */
  fake.regs_bar = 0;
  fake.vram_bar = 1;
  api.GlideInit();
  check("savage4", sv.regs && !sv.s3d && !sv.pro && !sv.super && sv.aperture_pitch == 0x1000u);
  check("savage4 aperture", sv.aperture_bar == FAKE_BAR1 + 0x02000000ul);
  api.GlideShutdown();
  /* The SuperSavage: the Savage4 3D engine, the destination tile format
   * and the tiled aperture in region 2. */
  reset_card(0x8C2A);
  fake.regs_bar = 0;
  fake.vram_bar = 1;
  api.GlideInit();
  check("supersavage", sv.regs && !sv.s3d && sv.pro && sv.super && sv.aperture_bar == FAKE_BAR2);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests the state of grSstWinOpen: the COB at the end of video memory,
 * the BCI with the COB, the tiled surfaces with the width at bit 24,
 * and the 3D registers that do not change. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t v = 0, cob = MEMORY - COB_SIZE, tiles_w = 10, tiled = 10u * 30u * TILE_BYTES;
  check("open", open_card(&api, 0x8A20));
  check("mode", fake.mode == 0x111);
  check("buffers", sv.back == 640u * 2u * 480u && sv.zbuffer == sv.back + tiled && sv.tex_min == sv.zbuffer + tiled);
  check("cob", sv.cob == cob && sv.tex_max == cob - 0x1000u);
  check("cob register", last_write(0, R_COB, &v) && v == ((cob >> 11) | (7u << 29)));
  check("cob thresholds", last_write(0, R_COB_THRESHOLDS, &v) && v == ((27680u << 16) | 30240u));
  check("bci on", last_write(0, R_BCI_CONTROL, &v) && (v & 0x0Cu) == 0x0Cu);
  check("back surface",
        last_write(0, R_TILED_SURFACE + 4u * SURFACE_BACK, &v) && v == ((tiles_w << 24) | 0x80000000u | sv.back));
  check("depth surface", last_write(0, R_TILED_SURFACE + 4u * SURFACE_DEPTH, &v) &&
                             v == ((tiles_w << 24) | 0x80000000u | sv.zbuffer));
  check_bci("dest", 0, G3_DEST_CTRL, tiles_w | (1u << 7) | ((sv.back >> 11) << 8));
  check_bci("z offset", 0, G3_ZBUF_OFFSET, (sv.zbuffer >> 11) | (tiles_w << 25));
  check_bci("z watermarks", 0, G3_Z_WATERMARKS, 0x18001808u);
  check_bci("dest watermarks", 0, G3_DEST_TEX_WATERMARKS, 0x4F000000u);
  check_bci("color key", 0, G3_TEX_XPR_CLR, COLOR_KEY_S3D);
  check("no savage4 registers", !bci_reg(0, G_DRAW_LOCAL_CTRL, &v) && !bci_reg(0, G_TEX_BLEND1, &v));
  api.SstWinClose();
  check("bci off", last_write(0, R_BCI_CONTROL, &v) && (v & 0x0Cu) == 0);
  api.GlideShutdown();
  check("text mode", fake.mode == 3);
}

/* Tests the state of a triangle without a texture: DrawCtrl, the Z
 * buffer, the scissor and the skip flags of DrawPrimitive; then the
 * blend and the alpha test. */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  size_t from;
  int i;
  check("open", open_card(&api, 0x8C11));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[1].x = 100.0f, v[2].y = 100.0f;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DepthBufferFunction(GR_CMP_LESS);
  api.ClipWindow(10, 20, 600, 400);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  /* Dither, no cull, the source factor one, the flush of the Z writes. */
  check_bci("draw", from, G3_DRAW_CTRL, 1u | (1u << 2) | (1u << 10) | (1u << 30));
  /* GR_CMP_LESS is a greater compare on 1 - z; color writes, Z writes,
   * Z on. */
  check_bci("z", from, G3_ZBUF_CTRL, 4u | (1u << 3) | (1u << 4) | (1u << 5));
  /* The lower left origin: the clip rows 20 to 399 are the screen rows
   * 80 to 459. */
  check_bci("scissor start", from, G3_SCISSOR_START, 10u | (80u << 16));
  check_bci("scissor end", from, G3_SCISSOR_END, 599u | (459u << 16));
  check_bci("no texture", from, G3_TEX_CTRL, TC3_BIAS | TC3_COLOR_KEY);
  check_bci("no fog", from, G3_FOG_CTRL, 0);
  check("draw primitive", draw_command(from) == (CMD_DRAW_PRIM | (3u << 16) | SKIP_ST0));
  from = fake.count;
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(128);
  api.DepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_bci("blend and alpha test", from, G3_DRAW_CTRL,
            1u | (1u << 2) | (5u << 7) | (4u << 10) | (4u << 14) | (1u << 17) | (128u << 18) | (1u << 29) |
                (1u << 30));
  check_bci("no z", from, G3_ZBUF_CTRL, 7u | (1u << 3) | (1u << 16));
  /* A second triangle with the same state writes no state. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("no state", !bci_reg(from, G3_DRAW_CTRL, &(uint32_t){0}) && !bci_reg(from, G3_ZBUF_CTRL, &(uint32_t){0}));
  api.GlideShutdown();
}

/* Tests a textured triangle: TexCtrl, TexDescr, TexAddr, the texture
 * blends of DrawCtrl and the skip flags of DrawPrimitive. */
static void test_texture(void) {
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  uint16_t texels[64 * 32];
  unsigned long start;
  size_t from;
  int i;
  for (i = 0; i < 64 * 32; i++) texels[i] = (uint16_t)i;
  memset(&info, 0, sizeof info);
  info.large_lod = info.small_lod = GR_LOD_256 + 2; /* 64 x 32 */
  info.aspect = GR_ASPECT_1x1 - 1;                  /* 2 x 1 */
  info.format = GR_TEXFMT_RGB_565;
  info.data = texels;
  check("open", open_card(&api, 0x8A21));
  start = api.TexMinAddress(0);
  api.TexDownloadMipMap(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  /* The Savage4 tile layout: subtiles of 4 x 8 texels. */
  check("texel 4", fake_vram16((uint32_t)start + 8u * 4u * 2u) == 4u);
  check("texel row 1", fake_vram16((uint32_t)start + 4u * 2u) == 64u);
  api.TexSource(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexFilterMode(0, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = v[i].tmu[0].oow = 1.0f;
  v[1].x = 64.0f, v[2].y = 64.0f;
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_bci("tex ctrl", from, G3_TEX_CTRL,
            TC3_BILINEAR | TC3_NO_MIPMAP | TC3_BIAS | TC3_CLAMP | TC3_ENABLE | TC3_COLOR_KEY);
  check_bci("tex descr", from, G3_TEX_DESCR, 6u | (5u << 8) | (TFT_RGB565 << 16));
  check_bci("tex addr", from, G3_TEX_ADDR, (uint32_t)start | 2u);
  check_bci("modulate", from, G3_DRAW_CTRL, 1u | (1u << 2) | (1u << 10) | (1u << 30) | (TBC3_MODULATE_ALPHA << 26));
  check("draw primitive", draw_command(from) == (CMD_DRAW_PRIM | (3u << 16)));
  /* GL_REPLACE of an RGB texture: the texture color, the vertex alpha. */
  from = fake.count;
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_bci("replace", from, G3_DRAW_CTRL, 1u | (1u << 2) | (1u << 10) | (1u << 30) | (TBC3_DECAL << 26));
  /* GL_REPLACE of an ARGB 4444 texture with the texture alpha. */
  info.format = GR_TEXFMT_ARGB_4444;
  api.TexSource(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.AlphaCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check_bci("replace alpha", from, G3_DRAW_CTRL, 1u | (1u << 2) | (1u << 10) | (1u << 30) | (TBC3_COPY_ALPHA << 26));
  check_bci("tex descr 4444", from, G3_TEX_DESCR, 6u | (5u << 8) | (TFT_ARGB4444 << 16));
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_triangle();
  test_texture();
  if (failures) return 1;
  printf("savage3d: ok\n");
  return 0;
}
