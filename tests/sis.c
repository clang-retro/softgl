/* sis.c - the tests of the SiS Glide driver for DOS
 * (backends/glide/glide_sis.c) on a fake card (tests/fake/nv.h). The
 * driver is tested on the SiS 530 graphics of 86Box; these tests
 * examine the parts that 86Box does not have: the detection of the SiS
 * 6326 and of the SiS 300 family, the fills of the first 2D engine of
 * the 6326, and the engine setup, the fills, the triangles and the two
 * texture units of the SiS 300 family.
 *
 * The fake gives video memory as PCI region 0 and the registers as PCI
 * region 1. The 2D and 3D engines of the fake are always idle.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#include <dos.h>

/* The port writes of the driver, as (port << 8) | value. */
static uint32_t ports[64];
static int port_count;

/* Records the port write of value to port. */
static void record_port(unsigned port, unsigned value) {
  if (port_count < 64) ports[port_count++] = ((uint32_t)port << 8) | (value & 0xFFu);
}

/* Records the writes of 8 and 16 bits as writes of 32 bits. */
#define SGL_SIS_STORE(addr, value) fake_store((addr), (value))
#define SGL_SIS_STORE16(addr, value) fake_store((addr), (uint32_t)(value))
#define SGL_SIS_STORE8(addr, value) fake_store((addr), (uint32_t)(value))
#define SGL_SIS_OUTB(port, value) record_port((port), (value))

#include "../backends/glide/glide_sis.c"

#define MEMORY 0x400000u

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL sis %s\n", what);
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

/* Opens the driver on a fake card with the device ID device: 640 x 480,
 * lower left origin, with idle engines. Gives 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  uint32_t idle3d = STATUS_3D_IDLE | 0xFFFF0000u, idle2d = STATUS_2D_IDLE | QUEUE_FREE;
  fake_reset(device, MEMORY);
  fake.regs_bar = 1;
  fake.vram_bar = 0;
  port_count = 0;
  memcpy(fake.regs + R_FIRE, &idle3d, 4);
  memcpy(fake.regs + R_2D_STATUS, &idle2d, 4);
  sgl_glide_sis(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* Tests that the driver finds the SiS 6306 and the SiS 6326, and no
 * other device. */
static void test_detect(void) {
  sgl_glide_api api;
  int32_t hw[64];
  static const uint16_t sis300[3] = {0x0300, 0x5300, 0x6300};
  int i;
  check("open 6306", open_card(&api, 0x6306) && ss.chip == CHIP_6306);
  api.GlideShutdown();
  check("open 6326", open_card(&api, 0x6326) && ss.chip == CHIP_6326);
  memset(hw, 0, sizeof hw);
  check("one tmu", api.SstQueryHardware(hw) && hw[0] == 1 && hw[1] == GR_SSTTYPE_VOODOO && hw[4] == 1);
  check("6306 limits", api.limits == (SGL_GLIDE_LIMIT_COLOR_MASK | SGL_GLIDE_LIMIT_DECAL));
  api.GlideShutdown();
  for (i = 0; i < 3; i++) {
    check("open 300", open_card(&api, sis300[i]) && ss.chip == CHIP_300);
    check("two tmus", api.SstQueryHardware(hw) && hw[1] == GR_SSTTYPE_VOODOO2 && hw[4] == 2);
    check("300 limits", api.limits == (SGL_GLIDE_LIMIT_NO_FOG | SGL_GLIDE_LIMIT_DECAL));
    api.GlideShutdown();
  }
  fake_reset(0x5597, MEMORY);
  sgl_glide_sis(&api);
  api.GlideInit();
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests grBufferClear on the SiS 6326: the fill of the first 2D engine,
 * as the X.Org driver writes it, for the clip window of the back buffer
 * and of the Z buffer. The new 2D registers stay unused. */
static void test_fill_6326(void) {
  sgl_glide_api api;
  uint32_t v = 0, pitch = 1280u;
  size_t from;
  check("open", open_card(&api, 0x6326));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.ClipWindow(10, 20, 600, 400);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0x1234);
  /* The lower left origin: the clip rows 20 to 399 are the screen rows
   * 80 to 459. The last fill is of the Z buffer (15 bits). */
  check("background", last_write(from, R6326_BG, &v) && v == (ROP6326_PAT_COPY | 0x091Au));
  check("foreground", last_write(from, R6326_FG, &v) && v == (ROP6326_PAT_COPY | 0x091Au));
  check("pitch", last_write(from, R6326_PITCH, &v) && v == ((pitch << 16) | pitch));
  check("size", last_write(from, R6326_SIZE, &v) && v == ((379u << 16) | 1179u));
  check("address", last_write(from, R6326_DST_ADDR, &v) && v == ss.zbuffer + 80u * pitch + 20u);
  check("command", last_write(from, R6326_CMD, &v) && v == CMD6326_FILL);
  check("no new 2D", !last_write(from, R_CMD, &v) && !last_write(from, R_DST_ADDR, &v));
  /* The color fill comes first. */
  {
    size_t i;
    int colors = 0;
    for (i = from; i < fake.count; i++)
      if (fake.log[i].region == 0 && fake.log[i].offset == R6326_FG &&
          fake.log[i].value == (ROP6326_PAT_COPY | 0xF800u))
        colors++;
    check("color fill", colors == 1);
  }
  api.GlideShutdown();
}

/* Tests that the SiS 6306 keeps the new 2D engine. */
static void test_fill_6306(void) {
  sgl_glide_api api;
  uint32_t v = 0;
  size_t from;
  check("open", open_card(&api, 0x6306));
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0);
  check("new 2D", last_write(from, R_CMD, &v) && v == CMD_FILL && last_write(from, R_PAT_FG, &v) && v == 0xF800u);
  check("no first 2D", !last_write(from, R6326_CMD, &v));
  api.GlideShutdown();
}

/* Gives 1 when the driver wrote value to the port 3C5h after it wrote
 * index to the port 3C4h. */
static int wrote_sr(uint8_t index, uint8_t value) {
  int i;
  for (i = 0; i + 1 < port_count; i++)
    if (ports[i] == ((0x3C4u << 8) | index) && ports[i + 1] == ((0x3C5u << 8) | value)) return 1;
  return 0;
}

/* Tests the setup of a SiS 300: the engine enables and the command
 * queue (512 KB at the end of the 4 MB of video memory, SR26 and
 * SR27), the fixed 3D state, and the texture memory of each TMU. */
static void test_open_300(void) {
  sgl_glide_api api;
  uint32_t v = 0;
  check("open", open_card(&api, 0x6300));
  /* The fake ports read 8: SR20 and SR27 keep bit 3. */
  check("sr unlock", wrote_sr(0x05, 0x86));
  check("sr mmio", wrote_sr(0x20, 0xA9));
  check("sr engines", wrote_sr(0x1E, 0x5A));
  check("sr queue", wrote_sr(0x26, 56) && wrote_sr(0x27, 0xF8));
  check("primitive", last_write(0, R3_PRIMITIVE, &v) && v == 0x04061102u);
  check("z address", last_write(0, R3_Z_ADDR, &v) && v == ss.zbuffer);
  check("dst set", last_write(0, R3_DST_SET, &v) && v == (1280u | 0x00110000u | 0x0C000000u));
  check("no 6306 state", !last_write(0, R_TEX3, &v));
  check("tmu 0 memory", api.TexMinAddress(0) == ss.tex_min && api.TexMaxAddress(0) == ss.tex_split);
  check("tmu 1 memory", api.TexMinAddress(1) == ss.tex_split && api.TexMaxAddress(1) == MEMORY - 0x80000u);
  check("split", ss.tex_split > ss.tex_min && (ss.tex_split & 63u) == 0);
  api.GlideShutdown();
}

/* Tests grBufferClear on a SiS 300: the color depth, the fill command
 * and the write that starts it, and the Z value of 16 bits. */
static void test_fill_300(void) {
  sgl_glide_api api;
  uint32_t v = 0;
  size_t from;
  check("open", open_card(&api, 0x0300));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0x1234);
  check("depth", last_write(from, R_SRC_PITCH, &v) && v == DEPTH_16);
  check("command", last_write(from, R_CMD, &v) && v == 0x3F000u);
  check("fire", last_write(from, R_2D_STATUS, &v) && v == 0xFFFFFFFFu);
  check("z value", last_write(from, R_PAT_FG, &v) && v == 0x1234u);
  check("z address", last_write(from, R_DST_ADDR, &v) && v == ss.zbuffer);
  api.GlideShutdown();
}

/* Gives the index of the last write to reg at or after from, or -1. */
static long write_index(size_t from, uint32_t reg) {
  size_t i;
  long found = -1;
  for (i = from; i < fake.count; i++)
    if (fake.log[i].region == 0 && fake.log[i].offset == reg) found = (long)i;
  return found;
}

/* Gives the float of the last write to reg at or after from. */
static float float_write(size_t from, uint32_t reg) {
  uint32_t v = 0;
  float f;
  last_write(from, reg, &v);
  memcpy(&f, &v, sizeof f);
  return f;
}

/* Tests a triangle of the vertex color on a SiS 300: the vertex
 * registers, the color of the third vertex as the last write, the
 * state, the color mask, and the end of the list before an idle. */
static void test_triangle_300(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  uint32_t r = 0;
  size_t from;
  int i;
  check("open", open_card(&api, 0x0300));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[0].x = 10.0f, v[0].y = 20.0f, v[0].r = 255.0f;
  v[1].x = 100.0f, v[1].y = 20.0f, v[1].ooz = 65535.0f;
  v[2].x = 10.0f, v[2].y = 200.0f, v[2].b = 255.0f;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.ColorMask(0, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("last write", fake.log[fake.count - 1].offset == R3_VERTEX + 2u * 0x30u + V3_ARGB &&
                          fake.log[fake.count - 1].value == 0xFF0000FFu);
  check("x", float_write(from, R3_VERTEX + V3_X) == 9.5f);
  check("y", float_write(from, R3_VERTEX + V3_Y) == 480.0f - 20.0f - 0.5f);
  check("z", float_write(from, R3_VERTEX + 0x30u + V3_Z) == 1.0f);
  check("argb", last_write(from, R3_VERTEX + V3_ARGB, &r) && r == 0xFFFF0000u);
  check("enable", last_write(from, R3_ENABLE, &r) && r == (EN3_TEX_CACHE | EN3_DITHER | EN3_Z_TEST | EN3_Z_WRITE));
  check("mask on", last_write(from, R3_ENABLE2, &r) && r == (EN3_MIP_BIAS | EN3_COLOR_MASK | EN3_ALPHA_MASK));
  check("mask", last_write(from, R3_DST_MASK, &r) && r == 0);
  check("target", last_write(from, R3_DST_ADDR, &r) && r == ss.buffer[ss.back]);
  check("z set", last_write(from, R3_Z_SET, &r) && r == (1280u | (GR_CMP_LESS << 16)));
  check("clip", last_write(from, R3_CLIP_LR, &r) && r == 639u && last_write(from, R3_CLIP_TB, &r) && r == 479u);
  check("no 6306 fire", !last_write(from, R_FIRE, &r));
  from = fake.count;
  api.SstIdle();
  check("end list", last_write(from, R3_END_LIST, &r) && r == 0xFFu && last_write(from, R3_END_LIST2, &r));
  from = fake.count;
  api.SstIdle();
  check("one end", !last_write(from, R3_END_LIST, &r));
  api.GlideShutdown();
}

/* Loads a texture of 2^large texels on the long side with levels
 * levels into the memory of tmu, and selects it. Gives its start. */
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

/* Tests the two texture units of a SiS 300: the addresses and the
 * pitches of the levels, the texture state of each unit, the blend
 * stages of the product, the cache clear, and the coordinates of each
 * unit. Then tests the texture of TMU 1 alone, in unit 0. */
static void test_texture_300(void) {
  static uint16_t texels[64 * 64 + 64 * 32];
  sgl_glide_api api;
  sgl_gr_texinfo info0, info1;
  sgl_gr_vertex v[3];
  unsigned long s0, s1;
  uint32_t r = 0;
  size_t from;
  long clear;
  int i;
  check("open", open_card(&api, 0x0300));
  s0 = load_texture(&api, 0, &info0, GR_LOD_256 + 2, GR_ASPECT_1x1, 3, texels); /* 64 x 64, 3 levels */
  s1 = load_texture(&api, 1, &info1, GR_LOD_256 + 2, GR_ASPECT_1x1 - 1, 1, texels); /* 64 x 32 */
  check("tmu 1 start", s1 == ss.tex_split);
  api.TexMipMapMode(0, GR_MIPMAP_NEAREST, 0);
  api.TexFilterMode(1, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(1, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_LOCAL, 0, 0);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = v[i].tmu[0].oow = v[i].tmu[1].oow = 1.0f;
  v[1].x = 64.0f, v[1].tmu[0].sow = 256.0f, v[1].tmu[1].sow = 128.0f;
  v[2].y = 64.0f, v[2].tmu[1].tow = 128.0f;
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  /* Unit 0: levels of 128, 64 and 32 bytes a row. */
  check("unit 0 level 0", last_write(from, R3_TEX_ADDR, &r) && r == s0);
  check("unit 0 level 1", last_write(from, R3_TEX_ADDR + 4u, &r) && r == s0 + 64u * 128u);
  check("unit 0 level 2", last_write(from, R3_TEX_ADDR + 8u, &r) && r == s0 + 64u * 128u + 32u * 64u);
  check("unit 0 pitch", last_write(from, R3_TEX_PITCH, &r) && r == ((1u | (7u << 9)) << 16 | (1u | (6u << 9))) &&
                            last_write(from, R3_TEX_PITCH + 4u, &r) && r == ((1u | (5u << 9)) << 16));
  check("unit 0 set", last_write(from, R3_TEX_SET, &r) && r == (TEX3_565 | TEX3_WRAP_U | TEX3_WRAP_V | (2u << 8) | 0x66u));
  check("unit 0 mip", last_write(from, R3_TEX_MIP, &r) && r == MIP3_MIN_MIP_NEAREST);
  check("unit 1 level 0", last_write(from, R3_TEX_ADDR + R3_TEX_UNIT, &r) && r == s1);
  check("unit 1 set", last_write(from, R3_TEX_SET + R3_TEX_UNIT, &r) &&
                          r == (TEX3_565 | TEX3_CLAMP_U | TEX3_WRAP_V | 0x65u));
  check("unit 1 mip", last_write(from, R3_TEX_MIP + R3_TEX_UNIT, &r) && r == (MIP3_MAG_LINEAR | MIP3_MIN_LINEAR));
  check("stages", last_write(from, R3_COLOR_STAGE0, &r) && r == STAGE0_C_CFCS && last_write(from, R3_COLOR_STAGE1, &r) &&
                      r == STAGE1_C_CFCS && last_write(from, R3_ALPHA_STAGE1, &r) && r == STAGE1_A_AF);
  clear = -1;
  for (i = (int)from; i < (int)fake.count; i++)
    if (fake.log[i].offset == R3_ENABLE && (fake.log[i].value & EN3_TEX_CACHE_CLEAR)) clear = i;
  check("cache clear", clear >= 0 && write_index(from, R3_ENABLE) > clear);
  check("two units", last_write(from, R3_ENABLE, &r) && (r & 0xF000u) == 0x2000u && (r & EN3_TEXTURE));
  /* Unit 0: U is s / 256 of 64 texels; unit 1: s / 256 of the long
   * side of 64 texels, V / 256 of it on 32 texels. */
  check("u0", float_write(from, R3_VERTEX + 0x30u + V3_U0) == 1.0f);
  check("u1", float_write(from, R3_VERTEX + 0x30u + V3_U0 + V3_UNIT) == 0.5f);
  check("v1", float_write(from, R3_VERTEX + 0x60u + V3_V0 + V3_UNIT) == 1.0f);
  /* The same textures again: no new addresses and no cache clear. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("kept", !last_write(from, R3_TEX_ADDR, &r) && !last_write(from, R3_ENABLE, &r));
  /* TMU 1 alone goes to unit 0. */
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_ONE, 0, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  check("tmu 1 in unit 0", last_write(from, R3_TEX_ADDR, &r) && r == s1);
  check("one unit", last_write(from, R3_ENABLE, &r) && (r & 0xF000u) == 0x1000u);
  check("stage 1 keeps", last_write(from, R3_COLOR_STAGE1, &r) && r == STAGE1_C_CF);
  check("u of tmu 1", float_write(from, R3_VERTEX + 0x30u + V3_U0) == 0.5f);
  api.GlideShutdown();
}

/* Tests the LFB lock of the Z buffer of a SiS 300: 16 bits, without a
 * shift. */
static void test_lfb_300(void) {
  sgl_glide_api api;
  sgl_gr_lfbinfo info;
  check("open", open_card(&api, 0x0300));
  fake.vram[ss.zbuffer] = 0x34, fake.vram[ss.zbuffer + 1] = 0x92;
  check("lock", api.LfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER, 0, GR_ORIGIN_UPPER_LEFT, 0, &info));
  check("read", ((uint16_t *)info.ptr)[0] == 0x9234u);
  ((uint16_t *)info.ptr)[0] = 0xABCDu;
  api.LfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_AUXBUFFER);
  check("write", fake_vram16(ss.zbuffer) == 0xABCDu);
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_fill_6326();
  test_fill_6306();
  test_open_300();
  test_fill_300();
  test_triangle_300();
  test_texture_300();
  test_lfb_300();
  if (failures) return 1;
  printf("sis: ok\n");
  return 0;
}
