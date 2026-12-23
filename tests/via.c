/* via.c - the tests of the VIA UniChrome Glide driver for DOS
 * (backends/glide/glide_via.c) on a fake card (tests/fake/nv.h): the
 * detection, the reset of the engine, the fills, the state and the
 * vertex commands, the two texture units, and the Z locks.
 *
 * The fake gives video memory as PCI region 0 and the registers as PCI
 * region 1. The engines of the fake are always idle.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#define SGL_VIA_STORE(addr, value) fake_store((addr), (value))

#include "../backends/glide/glide_via.c"

#define MEMORY 0x800000u

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL via %s\n", what);
    failures++;
  }
}

/* Gives the last write to the register reg at or after from in *value.
 * Gives 1 when there is one. */
static int last_write(size_t from, uint32_t reg, uint32_t *value) {
  size_t i;
  int found = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == reg) *value = fake.log[i].value, found = 1;
  return found;
}

/* Copies the data of the last HEADER2 command of the parameter type
 * para at or after from to d (at most max words), and checks that each
 * word goes to the next word of the transfer space. Gives the count,
 * or -1 when there is no such command. */
static int command(size_t from, uint32_t para, uint32_t *d, int max) {
  size_t i, start = 0;
  int n = 0, found = 0;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == R_TRANSET && fake.log[i].value == para) start = i, found = 1;
  if (!found) return -1;
  for (i = start + 1; i < fake.count && n < max; i++) {
    const fake_write *w = &fake.log[i];
    if (w->region != 0 || w->offset == R_TRANSET) break;
    if (w->offset != R_TRANSPACE + (((uint32_t)n * 4u) & 63u)) return -2;
    d[n++] = w->value;
  }
  return n;
}

/* Gives 1 when the words d[0..n-1] have the register sub with the
 * value value. */
static int has(const uint32_t *d, int n, uint32_t sub, uint32_t value) {
  int i;
  for (i = 0; i < n; i++)
    if (d[i] == ((sub << 24) | (value & 0xFFFFFFu))) return 1;
  return 0;
}

/* Gives the float of the word w. */
static float as_float(uint32_t w) {
  float f;
  memcpy(&f, &w, sizeof f);
  return f;
}

/* Opens the driver on a fake card with the device ID device: 640 x 480,
 * lower left origin, with idle engines. Gives 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  uint32_t status = STATUS_QUEUE;
  fake_reset(device, MEMORY);
  fake.regs_bar = 1;
  fake.vram_bar = 0;
  memcpy(fake.regs + R_STATUS, &status, 4);
  sgl_glide_via(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* Tests that the driver finds the five chipsets and no other device,
 * with two TMUs. */
static void test_detect(void) {
  static const uint16_t ids[5] = {0x3122, 0x7205, 0x3108, 0x3118, 0x3344};
  sgl_glide_api api;
  int32_t hw[64];
  int i;
  for (i = 0; i < 5; i++) {
    check("open", open_card(&api, ids[i]));
    memset(hw, 0, sizeof hw);
    check("two tmus", api.SstQueryHardware(hw) && hw[1] == GR_SSTTYPE_VOODOO2 && hw[4] == 2);
    check("limits", api.limits == SGL_GLIDE_LIMIT_DECAL);
    api.GlideShutdown();
  }
  fake_reset(0x3230, MEMORY); /* the K8M890 has another engine */
  sgl_glide_via(&api);
  api.GlideInit();
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests the reset of the engine at grSstWinOpen: the virtual queue of
 * 256 KB at the end of video memory, and the texture memory of each
 * TMU before it. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t vq = MEMORY - 0x40000u, end = MEMORY - 1u, v = 0;
  size_t i;
  int start = 0, low = 0, high = 0, len = 0;
  check("open", open_card(&api, 0x3122));
  for (i = 0; i < fake.count; i++) {
    const fake_write *w = &fake.log[i];
    if (w->offset == R_TRANSET && w->value == PARA_CONTROL) start = 1;
    if (!start || w->offset != R_TRANSPACE) continue;
    if (w->value == (0x50000000u | (vq & 0xFFFFFFu))) low = 1;
    if (w->value == (0x51000000u | (end & 0xFFFFFFu))) high = 1;
    if (w->value == 0x52000000u) len |= 1;
    if (w->value == (0x53000000u | (0x40000u >> 3))) len |= 2;
  }
  check("queue start", low && high && len == 3);
  check("2d reset", last_write(0, R_PITCH, &v) && v == 0);
  check("tmu 0 memory", api.TexMinAddress(0) == vs.tex_min && api.TexMaxAddress(0) == vs.tex_split);
  check("tmu 1 memory", api.TexMinAddress(1) == vs.tex_split && api.TexMaxAddress(1) == vq);
  api.GlideShutdown();
}

/* Tests grBufferClear: the fill of the 2D engine for the clip window
 * of the back buffer and of the Z buffer, and no color fill without
 * the color writes. */
static void test_fill(void) {
  sgl_glide_api api;
  uint32_t v = 0, first;
  size_t from;
  check("open", open_card(&api, 0x7205));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.ClipWindow(10, 20, 600, 400);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0x1234);
  /* The lower left origin: the clip rows 20 to 399 are the screen rows
   * 80 to 459. The last fill is of the Z buffer. */
  first = vs.zbuffer + 80u * 1280u + 20u;
  check("color", last_write(from, R_FGCOLOR, &v) && v == 0x1234u);
  check("base", last_write(from, R_DSTBASE, &v) && v == (first & ~31u) >> 3);
  check("position", last_write(from, R_DSTPOS, &v) && v == (first & 31u) >> 1);
  check("pitch", last_write(from, R_PITCH, &v) && v == (PITCH_ENABLE | 160u | (160u << 16)));
  check("size", last_write(from, R_DIMENSION, &v) && v == ((379u << 16) | 589u));
  check("command", last_write(from, R_GECMD, &v) && v == 0xF0002001u);
  check("mode", last_write(from, R_GEMODE, &v) && v == GEMODE_16BPP);
  api.ColorMask(0, 0);
  api.DepthMask(0);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0);
  check("no fill", !last_write(from, R_GECMD, &v));
  api.GlideShutdown();
}

/* Tests a triangle of the vertex color: the state registers, the
 * vertex command (commands B and A, X, Y, Z, W, the colors, then the
 * fire), the fog factor, and no new state for the same state. */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  uint32_t d[64];
  unsigned char table[GR_FOG_TABLE_SIZE];
  size_t from;
  int n, i;
  check("open", open_card(&api, 0x3108));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[0].x = 10.0f, v[0].y = 20.0f, v[0].r = 255.0f;
  v[1].x = 100.0f, v[1].y = 20.0f, v[1].ooz = 65535.0f;
  v[2].x = 10.0f, v[2].y = 200.0f, v[2].b = 255.0f;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, 0, 0);
  memset(table, 255, sizeof table);
  api.FogTable(table);
  api.FogMode(GR_FOG_WITH_TABLE);
  api.FogColorValue(0x123456);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = command(from, PARA_STATE, d, 64);
  check("state", n > 0);
  check("enable", has(d, n, A_ENABLE, EN_COLOR_WRITE | EN_Z_TEST | EN_Z_WRITE | EN_BLEND | EN_FOG));
  check("z", has(d, n, A_Z_BASE_L, vs.zbuffer) && has(d, n, A_Z_TYPE, Z_TYPE | 1280u) &&
                 has(d, n, A_Z_MODE, GR_CMP_LESS << 16));
  check("target", has(d, n, A_DST_BASE_L, vs.buffer[vs.back]) && has(d, n, A_DST_FORMAT, DST_565 | 1280u));
  check("clip", has(d, n, A_CLIP_TB, 480u) && has(d, n, A_CLIP_LR, 640u));
  check("fog color", has(d, n, A_FOG_COLOR, 0x123456u));
  /* The source alpha and one minus the source alpha. */
  check("blend src", has(d, n, A_BLEND_CSAT, BLEND_SAT | (XC_ASRC << 4)) &&
                         has(d, n, A_BLEND_ASAT, BLEND_SAT | (XA_ASRC << 10) | (XA_ASRC << 4)));
  check("blend dst", has(d, n, A_BLEND_COP, (XC_CDST << 8) | ((XC_ASRC | X_INV) << 2)) &&
                         has(d, n, A_BLEND_AOP, (XA_ADST << 8) | ((XA_ASRC | X_INV) << 2)));
  n = command(from, PARA_VERTEX, d, 64);
  check("vertex count", n == 2 + 3 * 6 + 1);
  if (n == 21) {
    check("command b", d[0] == (CMD_B | VERTEX_XYZW | VERTEX_COLORS));
    check("command a", d[1] == (CMD_A | PRIM_TRIANGLES));
    check("x y", as_float(d[2]) == 10.0f && as_float(d[3]) == 460.0f);
    check("z w", as_float(d[2 + 6 + 2]) == 1.0f && as_float(d[5]) == 1.0f);
    check("color", d[6] == 0xFFFF0000u && d[2 + 12 + 4] == 0xFF0000FFu);
    check("fog", d[7] == 0); /* the table is all fog */
    check("fire", d[20] == (CMD_A | PRIM_TRIANGLES | PRIM_FIRE));
  }
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("state kept", command(from, PARA_STATE, d, 64) == -1 && command(from, PARA_VERTEX, d, 64) == 21);
  api.ColorMask(0, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = command(from, PARA_STATE, d, 64);
  check("color mask", n > 0 && has(d, n, A_COLOR_MASK, 0));
  api.GlideShutdown();
}

/* Loads a texture with levels levels into the memory of tmu, and
 * selects it. Gives its start. */
static unsigned long load_texture(sgl_glide_api *api, int tmu, sgl_gr_texinfo *info, int lod, int aspect, int levels,
                                  uint16_t *texels) {
  unsigned long start = api->TexMinAddress(tmu);
  memset(info, 0, sizeof *info);
  info->large_lod = lod;
  info->small_lod = lod + levels - 1;
  info->aspect = aspect;
  info->format = GR_TEXFMT_RGB_565;
  info->data = texels;
  api->TexDownloadMipMap(tmu, start, GR_MIPMAPLEVELMASK_BOTH, info);
  api->TexSource(tmu, start, GR_MIPMAPLEVELMASK_BOTH, info);
  return start;
}

/* Tests the two texture units: the layout of the levels, the
 * registers of each unit, the blend stages of the product, the general
 * register with the cache clear, and the S and T of each unit. Then
 * tests the texture of TMU 1 alone, in unit 0. */
static void test_texture(void) {
  static uint16_t texels[64 * 64 + 32 * 32 + 16 * 16 + 64 * 32];
  sgl_glide_api api;
  sgl_gr_texinfo info0, info1;
  sgl_gr_vertex v[3];
  uint32_t d[64];
  unsigned long s0, s1;
  size_t from;
  int n, i;
  for (i = 0; i < (int)(sizeof texels / sizeof texels[0]); i++) texels[i] = (uint16_t)i;
  check("open", open_card(&api, 0x3344));
  s0 = load_texture(&api, 0, &info0, GR_LOD_256 + 2, GR_ASPECT_1x1, 3, texels); /* 64 x 64, 3 levels */
  check("level 0", fake_vram16((uint32_t)s0 + 128u) == 64u);
  check("level 1", fake_vram16((uint32_t)s0 + 64u * 128u + 64u) == 64u * 64u + 32u);
  check("level 2", fake_vram16((uint32_t)s0 + 64u * 128u + 32u * 64u + 32u) == 64u * 64u + 32u * 32u + 16u);
  s1 = load_texture(&api, 1, &info1, GR_LOD_256 + 2, GR_ASPECT_1x1 - 1, 1, texels); /* 64 x 32 */
  check("tmu 1 start", s1 == vs.tex_split);
  api.TexMipMapMode(0, GR_MIPMAP_NEAREST, 0);
  api.TexFilterMode(1, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(1, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_LOCAL, 0, 0);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  api.AlphaCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = v[i].tmu[0].oow = v[i].tmu[1].oow = 1.0f;
  v[1].x = 64.0f, v[1].tmu[0].sow = 256.0f, v[1].tmu[1].sow = 128.0f;
  v[2].y = 64.0f, v[2].tmu[1].tow = 128.0f;
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = command(from, PARA_TEX_GENERAL, d, 64);
  check("general", n == 2 && d[0] == (TEX_TWO_UNITS | TEX_CACHE_CLEAR) && d[1] == TEX_TWO_UNITS);
  n = command(from, PARA_TEX, d, 64);
  check("unit 0", n > 0);
  check("unit 0 format", has(d, n, T_FORMAT, TEX_565) && has(d, n, T_LEVELS, 2u << 6));
  check("unit 0 sizes", has(d, n, T_WIDTH, 6u | (5u << 4) | (4u << 8)) && has(d, n, T_HEIGHT, 6u | (5u << 4) | (4u << 8)));
  check("unit 0 bases", has(d, n, T_BASE_L, s0) && has(d, n, T_BASE_L + 1, s0 + 64u * 128u) &&
                            has(d, n, T_BASE_L + 2, s0 + 64u * 128u + 32u * 64u) && has(d, n, T_BASE_H, 0));
  check("unit 0 pitches", has(d, n, T_PITCH, 7u << 20) && has(d, n, T_PITCH + 1, 6u << 20) &&
                              has(d, n, T_PITCH + 2, 5u << 20));
  check("unit 0 filter", has(d, n, T_FILTER, FILTER_MIP_NEAREST) && has(d, n, T_WRAP, WRAP_S_REPEAT | WRAP_T_REPEAT));
  check("stage 0", has(d, n, T_CSAT, CSAT_ON | (XTC_DIF << 14) | (XTC_TEX << 7)) &&
                       has(d, n, T_ASAT, CSAT_ON | (XTA_CONST << 14) | (XTA_CONST << 7) | XTA_CONST) &&
                       has(d, n, T_COP, COP_NO_SHIFT | 0x20u));
  n = command(from, PARA_TEX | (1u << 24), d, 64);
  check("unit 1", n > 0);
  check("unit 1 base", has(d, n, T_BASE_L, s1) && has(d, n, T_LEVELS, 0) && has(d, n, T_WIDTH, 6u) &&
                           has(d, n, T_HEIGHT, 5u));
  check("unit 1 filter", has(d, n, T_FILTER, FILTER_MIN_LINEAR | FILTER_MAG_LINEAR) &&
                             has(d, n, T_WRAP, WRAP_S_CLAMP | WRAP_T_REPEAT));
  check("stage 1", has(d, n, T_CSAT, CSAT_ON | (XTC_CUR << 14) | (XTC_TEX << 7)) &&
                       has(d, n, T_ASAT, CSAT_ON | (XTA_CUR << 14) | (XTA_TEX << 7) | XTA_CONST) &&
                       has(d, n, T_COP, COP_NO_SHIFT | ABIAS_CONST));
  n = command(from, PARA_STATE, d, 64);
  check("tex enable", n > 0 && has(d, n, A_ENABLE, EN_COLOR_WRITE | EN_TEX_MAP | EN_TEX_CACHE | EN_TEX_PERSPECTIVE));
  n = command(from, PARA_VERTEX, d, 64);
  check("vertex size", n == 2 + 3 * 10 + 1);
  if (n == 33) {
    check("st format", d[0] == (CMD_B | VERTEX_XYZW | VERTEX_COLORS | VERTEX_ST));
    check("s0", as_float(d[2 + 10 + 6]) == 1.0f);
    check("s1", as_float(d[2 + 10 + 8]) == 0.5f);
    check("t1", as_float(d[2 + 20 + 9]) == 1.0f);
  }
  /* The same textures again: no texture registers. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("kept", command(from, PARA_TEX, d, 64) == -1 && command(from, PARA_TEX_GENERAL, d, 64) == -1);
  /* TMU 1 alone goes to unit 0. */
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_ONE, 0, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = command(from, PARA_TEX, d, 64);
  check("tmu 1 in unit 0", n > 0 && has(d, n, T_BASE_L, s1));
  n = command(from, PARA_TEX_GENERAL, d, 64);
  check("one unit", n == 2 && d[1] == 0);
  n = command(from, PARA_VERTEX, d, 64);
  check("one st", n == 2 + 3 * 8 + 1 && as_float(d[2 + 8 + 6]) == 0.5f);
  api.GlideShutdown();
}

/* Tests the LFB lock of the Z buffer: 16 bits, without a shift. */
static void test_lfb(void) {
  sgl_glide_api api;
  sgl_gr_lfbinfo info;
  check("open", open_card(&api, 0x3118));
  fake.vram[vs.zbuffer] = 0x34, fake.vram[vs.zbuffer + 1] = 0x92;
  check("lock", api.LfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER, 0, GR_ORIGIN_UPPER_LEFT, 0, &info));
  check("read", ((uint16_t *)info.ptr)[0] == 0x9234u);
  ((uint16_t *)info.ptr)[0] = 0xABCDu;
  api.LfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER);
  check("write", fake_vram16(vs.zbuffer) == 0xABCDu);
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_fill();
  test_triangle();
  test_texture();
  test_lfb();
  if (failures) return 1;
  printf("via: ok\n");
  return 0;
}
