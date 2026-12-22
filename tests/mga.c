/* mga.c - the tests of the Matrox Glide driver for DOS
 * (backends/glide/glide_mga.c) on a fake card (tests/fake/nv.h). 86Box
 * has no G400, thus these tests examine the register writes of the two
 * texture units of the G400: the TMU count, the division of texture
 * memory, the registers of map 1 and the texture stages. They also
 * examine that the G100 keeps one texture unit.
 *
 * The fake gives the registers as PCI region 1 and video memory as
 * region 0, as on the G100 and the later cards.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#define SGL_MGA_STORE(addr, value) fake_store((addr), (value))

#include "../backends/glide/glide_mga.c"

/* The video memory that VBE gives. */
#define MEMORY 0x800000u

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL mga %s\n", what);
    failures++;
  }
}

/* Sets a new fake card with the device ID device: the registers in
 * region 1, video memory in region 0, and an engine with a free FIFO. */
static void reset_card(uint16_t device) {
  fake_reset(device, MEMORY);
  fake.regs_bar = 1;
  fake.vram_bar = 0;
  fake.regs[R_FIFOSTATUS] = 0xFF;
}

/* Opens the driver on a fake card: 640 x 480, lower left origin. Gives
 * 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  reset_card(device);
  sgl_glide_mga(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* The texture registers that a triangle wrote for each map, from the
 * log: TEXCTL2 selects the registers of map 1. */
typedef struct {
  int texorg_writes[2];
  uint32_t texorg[2], texctl[2], tmr[2][9];
  uint32_t texctl2, stage0, stage1; /* the last values */
  int texctl2_writes;
} maps_log;

/* Fills *l from the register writes at and after log entry from. */
static void read_maps(size_t from, maps_log *l) {
  size_t i;
  int m = 0;
  memset(l, 0, sizeof *l);
  for (i = from; i < fake.count; i++) {
    uint32_t off = fake.log[i].offset, v = fake.log[i].value;
    if (fake.log[i].region != 0) continue;
    if (off == R_TEXCTL2) m = (v & TC2_MAP1) != 0, l->texctl2 = v, l->texctl2_writes++;
    if (off == R_TEXORG) l->texorg[m] = v, l->texorg_writes[m]++;
    if (off == R_TEXCTL) l->texctl[m] = v;
    if (off >= R_TMR0 && off < R_TMR0 + 36u) l->tmr[m][(off - R_TMR0) / 4u] = v;
    if (off == R_TDUALSTAGE0) l->stage0 = v;
    if (off == R_TDUALSTAGE1) l->stage1 = v;
  }
}

/* Fills a texture of 64 x 64 texels in RGB 565. */
static void texinfo(sgl_gr_texinfo *info, uint16_t *texels) {
  memset(info, 0, sizeof *info);
  info->small_lod = info->large_lod = 2; /* 64 x 64 */
  info->aspect = GR_ASPECT_1x1;
  info->format = GR_TEXFMT_RGB_565;
  info->data = texels;
}

/* Fills three vertices of a triangle with the color (200, 100, 50),
 * and the coordinates of TMU 0. TMU 1 has twice the coordinates of
 * TMU 0. */
static void triangle(sgl_gr_vertex *v) {
  int i;
  memset(v, 0, 3 * sizeof *v);
  v[0].x = 10.0f, v[0].y = 10.0f;
  v[1].x = 200.0f, v[1].y = 20.0f;
  v[2].x = 30.0f, v[2].y = 180.0f;
  for (i = 0; i < 3; i++) {
    v[i].r = 200.0f, v[i].g = 100.0f, v[i].b = 50.0f, v[i].a = 255.0f;
    v[i].oow = 1.0f, v[i].ooz = 1000.0f;
    v[i].tmu[0].oow = v[i].tmu[1].oow = 1.0f;
    v[i].tmu[0].sow = v[i].x * 0.5f, v[i].tmu[0].tow = v[i].y * 0.5f;
    v[i].tmu[1].sow = v[i].x, v[i].tmu[1].tow = v[i].y;
  }
}

/* Sets the combine of glide.c for GL_MODULATE of the textures, and
 * the combine of TMU 0 (func and factor). */
static void combine(sgl_glide_api *api, int func, int factor) {
  api->ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                    GR_COMBINE_OTHER_TEXTURE, 0);
  api->TexCombine(GR_TMU0, func, factor, func, factor, 0, 0);
}

/* Tests the TMU count: one on the G100, two on the G400, G450 and
 * G550. */
static void test_detect(void) {
  static const struct {
    uint16_t device;
    int tmus;
  } cards[] = {{0x1000, 1}, {0x0520, 1}, {0x0521, 1}, {0x0525, 2}, {0x2527, 2}};
  sgl_glide_api api;
  int32_t hw[64];
  size_t i;
  sgl_glide_mga(&api);
  for (i = 0; i < sizeof cards / sizeof cards[0]; i++) {
    reset_card(cards[i].device);
    api.GlideInit();
    memset(hw, 0, sizeof hw);
    check("card", api.SstQueryHardware(hw) && hw[0] == 1 && hw[1] == GR_SSTTYPE_VOODOO);
    check("tmus", hw[4] == cards[i].tmus);
    api.GlideShutdown();
  }
  check("unmapped", fake.maps == 0);
}

/* Tests the texture memory of the TMUs: on the G400 each TMU has one
 * half; on the G100 TMU 0 has all. */
static void test_memory(void) {
  sgl_glide_api api;
  unsigned long min0, max0, min1, max1;
  check("open g400", open_card(&api, 0x0525));
  min0 = api.TexMinAddress(GR_TMU0), max0 = api.TexMaxAddress(GR_TMU0);
  min1 = api.TexMinAddress(GR_TMU1), max1 = api.TexMaxAddress(GR_TMU1);
  check("tmu 0 start", min0 == mg.tex_min && min0 > mg.zbuffer);
  check("halves", max0 == min1 && (min1 & 63u) == 0 && max1 == MEMORY);
  check("equal halves", (long)(max0 - min0) - (long)(max1 - min1) <= 64 && (long)(max1 - min1) - (long)(max0 - min0) <= 64);
  api.GlideShutdown();
  check("open g100", open_card(&api, 0x1000));
  check("g100 memory", api.TexMinAddress(GR_TMU0) == mg.tex_min && api.TexMaxAddress(GR_TMU0) == MEMORY);
  api.GlideShutdown();
}

/* Tests one texture on the G400: map 0 only, no dual texture mode, and
 * the modulate in texture stage 0 (not in TEXCTL). */
static void test_single(void) {
  static uint16_t texels[64 * 64];
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  maps_log l;
  size_t from;
  uint32_t a = 0x300000u;
  check("open", open_card(&api, 0x0525));
  texinfo(&info, texels);
  api.TexSource(GR_TMU0, a, GR_MIPMAPLEVELMASK_BOTH, &info);
  combine(&api, GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE);
  triangle(v);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  read_maps(from, &l);
  check("map 0", l.texorg_writes[0] == 1 && l.texorg[0] == a);
  check("no map 1", l.texorg_writes[1] == 0);
  check("texctl2", l.texctl2 == (TC2_G400 | TC2_CKSTRANSDIS));
  check("no texctl modulate", !(l.texctl[0] & TEX_MODULATE));
  check("stage 0", l.stage0 == (TDS_COLOR_SEL_MUL | TDS_ALPHA_SEL_ARG2));
  check("stage 1", l.stage1 == l.stage0);
  check("s gradient", l.tmr[0][0] != 0);
  api.GlideShutdown();
}

/* Tests two textures on the G400: map 0 has the texture of TMU 0 and
 * map 1 the texture of TMU 1, each with its own coordinates; the dual
 * texture mode; stage 1 multiplies the color of stage 0 by the
 * texture of map 1. */
static void test_dual(void) {
  static uint16_t texels[64 * 64];
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  maps_log l;
  size_t from;
  uint32_t a = 0x300000u, b = 0x600000u;
  int i;
  check("open", open_card(&api, 0x0525));
  texinfo(&info, texels);
  api.TexSource(GR_TMU0, a, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexSource(GR_TMU1, b, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexClampMode(GR_TMU1, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
  combine(&api, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL);
  triangle(v);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  read_maps(from, &l);
  check("map 0", l.texorg_writes[0] == 1 && l.texorg[0] == a);
  check("map 1", l.texorg_writes[1] == 1 && l.texorg[1] == b);
  check("map 0 wraps", !(l.texctl[0] & (TEX_CLAMPU | TEX_CLAMPV)));
  check("map 1 clamps", (l.texctl[1] & (TEX_CLAMPU | TEX_CLAMPV)) == (TEX_CLAMPU | TEX_CLAMPV));
  check("dual mode", l.texctl2 == (TC2_G400 | TC2_CKSTRANSDIS | TC2_DUALTEX));
  check("stage 0", l.stage0 == (TDS_COLOR_SEL_MUL | TDS_ALPHA_SEL_ARG2));
  check("stage 1", l.stage1 == (TDS_COLOR_ARG2_PREV | TDS_COLOR_SEL_MUL | TDS_ALPHA_ARG2_PREV | TDS_ALPHA_SEL_ARG2));
  /* TMU 1 has twice the coordinates: the gradients and the start
   * values of map 1 are two times those of map 0. */
  for (i = 0; i < 4; i++) {
    int32_t g0 = (int32_t)l.tmr[0][i], g1 = (int32_t)l.tmr[1][i];
    check("map 1 gradients", g1 - 2 * g0 <= 2 && 2 * g0 - g1 <= 2);
  }
  check("map 1 gradient", l.tmr[1][0] != 0);
  api.GlideShutdown();
}

/* Tests the texture of TMU 1 alone on the G400 (SCALE_OTHER by ONE):
 * map 0 has the texture and the coordinates of TMU 1. */
static void test_tmu1_only(void) {
  static uint16_t texels[64 * 64];
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  maps_log l, l0;
  size_t from;
  uint32_t a = 0x300000u, b = 0x600000u;
  check("open", open_card(&api, 0x0525));
  texinfo(&info, texels);
  api.TexSource(GR_TMU0, a, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexSource(GR_TMU1, b, GR_MIPMAPLEVELMASK_BOTH, &info);
  triangle(v);
  combine(&api, GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  read_maps(from, &l0);
  combine(&api, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  read_maps(from, &l);
  check("map 0 is tmu 1", l.texorg_writes[0] == 1 && l.texorg[0] == b && l.texorg_writes[1] == 0);
  check("one map", !(l.texctl2 & TC2_DUALTEX));
  check("tmu 1 coordinates", (int32_t)l.tmr[0][0] - 2 * (int32_t)l0.tmr[0][0] <= 2 &&
                                 2 * (int32_t)l0.tmr[0][0] - (int32_t)l.tmr[0][0] <= 2);
  api.GlideShutdown();
}

/* Tests that the G100 keeps one texture unit: no TEXCTL2 and no
 * texture stages, and the modulate in TEXCTL. */
static void test_g100(void) {
  static uint16_t texels[64 * 64];
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  maps_log l;
  size_t from;
  check("open", open_card(&api, 0x1000));
  texinfo(&info, texels);
  api.TexSource(GR_TMU0, 0x300000u, GR_MIPMAPLEVELMASK_BOTH, &info);
  combine(&api, GR_COMBINE_FUNCTION_LOCAL, GR_COMBINE_FACTOR_NONE);
  triangle(v);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  read_maps(from, &l);
  check("g100 map 0", l.texorg_writes[0] == 1);
  check("g100 no texctl2", l.texctl2_writes == 0 && l.stage0 == 0 && l.stage1 == 0);
  check("g100 modulate", (l.texctl[0] & TEX_MODULATE) != 0);
  api.GlideShutdown();
}

int main(void) {
  test_detect();
  test_memory();
  test_single();
  test_dual();
  test_tmu1_only();
  test_g100();
  if (failures) return 1;
  printf("PASS softgl mga\n");
  return 0;
}
