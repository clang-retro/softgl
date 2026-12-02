/* i810.c - the tests of the i810 Glide driver for DOS
 * (backends/glide/glide_i810.c) on a fake card (tests/fake/nv.h). No
 * emulator has the i810 graphics, thus these tests examine the register
 * writes, the GTT and the commands in the ring buffer.
 *
 * The fake gives the aperture as PCI region 0 (the video memory of the
 * fake) and the registers as PCI region 1. The XMS blocks are in the
 * fake system memory. The head of the fake ring follows the tail: the
 * fake card does each command at once.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

/* Records the write, and moves the head of the ring to a new tail. */
static void i810_store(volatile void *addr, uint32_t value);

#define SGL_I810_STORE(addr, value) i810_store((addr), (value))

#include "../backends/glide/glide_i810.c"

/* The video memory that VBE gives, the GTT of the BIOS, and the number
 * of BIOS pages that the fake GTT holds. */
#define MEMORY 0x400000u
#define BIOS_GTT 0x0F000000u
#define BIOS_PAGES 1024u

static int failures;

/* Records the write, and moves the head of the ring to a new tail. */
static void i810_store(volatile void *addr, uint32_t value) {
  fake_store(addr, value);
  if ((uint8_t *)(uintptr_t)addr == fake.regs + R_LP_RING + RING_TAIL)
    memcpy(fake.regs + R_LP_RING + RING_HEAD, &value, 4);
}

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL i810 %s\n", what);
    failures++;
  }
}

/* Gives the dwords that the driver wrote to the ring at or after log
 * entry from in out (at most max), in order. Gives the number. */
static size_t ring_dwords(size_t from, uint32_t *out, size_t max) {
  size_t i, n = 0;
  for (i = from; i < fake.count && n < max; i++)
    if (fake.log[i].region == 1 && fake.log[i].offset >= i8.ring && fake.log[i].offset < i8.ring + RING_BYTES)
      out[n++] = fake.log[i].value;
  return n;
}

/* Gives the index of the first dword value in d[0..n), or n. */
static size_t find(const uint32_t *d, size_t n, uint32_t value) {
  size_t i;
  for (i = 0; i < n; i++)
    if (d[i] == value) break;
  return i;
}

/* Gives 1 when the n dwords of want are in d[0..count) one after the
 * other. */
static int has_run(const uint32_t *d, size_t count, const uint32_t *want, size_t n) {
  size_t i;
  for (i = 0; i + n <= count; i++)
    if (!memcmp(d + i, want, n * 4u)) return 1;
  return 0;
}

/* Gives 1 when a dword with the bits of top in mask is in d[0..n), and
 * puts it in *value. */
static int find_op(const uint32_t *d, size_t n, uint32_t mask, uint32_t top, uint32_t *value) {
  size_t i;
  for (i = 0; i < n; i++)
    if ((d[i] & mask) == top) {
      *value = d[i];
      return 1;
    }
  return 0;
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

/* Sets a new fake card with the device ID device: the aperture in
 * region 0, the registers in region 1, and a GTT of the BIOS that maps
 * BIOS_PAGES pages. */
static void reset_card(uint16_t device) {
  uint32_t i, v = BIOS_GTT | 1u;
  fake_reset(device, MEMORY);
  fake.regs_bar = 1;
  fake.vram_bar = 0;
  memcpy(fake.regs + R_PGETBL_CTL, &v, 4);
  for (i = 0; i < BIOS_PAGES; i++) {
    v = (0x01000000u + 4096u * i) | 1u;
    memcpy(fake.regs + R_PTE_BASE + 4u * i, &v, 4);
  }
}

/* Opens the driver on a fake card: 640 x 480, lower left origin. Gives
 * 1 on success. */
static int open_card(sgl_glide_api *api, uint16_t device) {
  reset_card(device);
  sgl_glide_i810(api);
  api->GlideInit();
  return api->SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1);
}

/* Tests that the driver finds the i810 and i815 graphics devices, and
 * no other device. */
static void test_detect(void) {
  static const uint16_t ids[] = {0x7121, 0x7123, 0x7125, 0x1132};
  sgl_glide_api api;
  int32_t hw[64];
  size_t i;
  sgl_glide_i810(&api);
  for (i = 0; i < sizeof ids / sizeof ids[0]; i++) {
    reset_card(ids[i]);
    api.GlideInit();
    memset(hw, 0, sizeof hw);
    check("card", api.SstQueryHardware(hw) && hw[0] == 1);
    check("registers", i8.mmio == fake.regs && i8.aperture_phys == FAKE_BAR1);
    api.GlideShutdown();
  }
  reset_card(0x7120); /* the host bridge of the i810 */
  api.GlideInit();
  memset(hw, 0, sizeof hw);
  check("no card", !api.SstQueryHardware(hw));
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Tests grSstWinOpen: the layout of the buffers, the copy of the GTT,
 * the new page entries, the ring, and the 3D state that does not
 * change. Then tests that grSstWinClose gives back the GTT of the BIOS
 * and frees the memory. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t v = 0, d[64], buffer = 2048u * 480u, first = MEMORY >> 12;
  size_t n;
  check("open", open_card(&api, 0x7121));
  check("mode", fake.mode == 0x111);
  check("buffers", i8.front == 0 && i8.back == MEMORY && i8.zbuffer == MEMORY + buffer &&
                       i8.ring == MEMORY + 2u * buffer && i8.tex_min == i8.ring + RING_BYTES &&
                       i8.tex_max == i8.tex_min + TEX_BYTES);
  check("blocks", fake.phys_blocks == 2 && i8.memory_block.size >= 2u * buffer + RING_BYTES + TEX_BYTES);
  check("table copy", i8.table[0] == (0x01000000u | 1u) && i8.table[BIOS_PAGES - 1] == ((0x01000000u + 4096u * (BIOS_PAGES - 1)) | 1u));
  check("new table", last_write(0, R_PGETBL_CTL, &v) && v == (i8.table_block.phys | 1u));
  check("first page", last_write(0, R_PTE_BASE + 4u * first, &v) && v == (i8.memory_block.phys | 1u));
  check("ring page", last_write(0, R_PTE_BASE + 4u * (i8.ring >> 12), &v) &&
                         v == ((i8.memory_block.phys + i8.ring - MEMORY) | 1u));
  check("ring start", last_write(0, R_LP_RING + RING_START, &v) && v == i8.ring);
  check("ring length", last_write(0, R_LP_RING + RING_LEN, &v) && v == ((RING_BYTES - 4096u) | 1u));
  n = ring_dwords(0, d, 64);
  {
    const uint32_t buffers[] = {CMD_OP_DESTBUFFER_INFO, MEMORY | 2u, CMD_OP_Z_BUFFER_INFO, (MEMORY + buffer) | 2u,
                                GFX_OP_DESTBUFFER_VARS, DV_PF_565};
    const uint32_t rect[] = {GFX_OP_DRAWRECT_INFO, 0, 0, (479u << 16) | 639u, 0};
    check("buffer state", n >= 6 && !memcmp(d, buffers, sizeof buffers));
    check("drawing rectangle", has_run(d, n, rect, 5));
  }
  check("pixelization", find(d, n, GFX_OP_PV_RULE | PV_DEFAULT) < n);
  check("tail", last_write(0, R_LP_RING + RING_TAIL, &v) && v == i8.tail && (v & 7u) == 0);
  api.SstWinClose();
  check("old table", last_write(0, R_PGETBL_CTL, &v) && v == (BIOS_GTT | 1u));
  check("freed", fake.phys_blocks == 0);
  api.GlideShutdown();
  check("text mode", fake.mode == 3);
  check("unmapped", fake.maps == 0);
}

/* Tests a triangle without a texture: the state words, the vertex
 * format, the primitive command and the vertices. Then tests that the
 * same state is not written again. */
static void test_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  uint32_t d[128], w = 0;
  size_t from, n, k;
  int i;
  check("open", open_card(&api, 0x1132));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[0].r = 255.0f, v[0].ooz = 65535.0f;
  v[1].x = 100.0f, v[2].y = 100.0f;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DepthBufferFunction(GR_CMP_LESS);
  api.ClipWindow(10, 20, 600, 400);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("bool 1", find(d, n, GFX_OP_BOOL_1 | B1_UPDATE_ALL | B1_ALPHA_SETUP | B1_Z_TEST) < n);
  check("bool 2", find(d, n, GFX_OP_BOOL_2 | B2_UPDATE_ALL | B2_MAP_CACHE | B2_RGB_DITHER | B2_FB_WRITE | B2_ZB_WRITE) < n);
  check("z compare", find_op(d, n, 0xFF000000u, GFX_OP_LINEWIDTH_CULL_SHADE_MODE, &w) &&
                         ((w >> LCS_Z_SHIFT) & 0xFu) == (uint32_t)GR_CMP_LESS + 1u);
  check("no blend", find(d, n, GFX_OP_SRC_DEST_MONO | SDM_UPDATE_ALL | (2u << SDM_SRC_SHIFT) | 1u) < n);
  check("color stage", find(d, n, GFX_OP_MAP_COLOR_STAGES | MC_UPDATE_ALL | (MC_ARG_ITERATED << MC_ARG1_SHIFT) | OP_ARG1) < n);
  check("no texel", find(d, n, GFX_OP_MAP_TEXELS | MT_UPDATE_ALL | MT_TEXEL1_DEFAULT) < n);
  {
    /* The lower left origin: the clip rows 20 to 399 are the screen rows
     * 80 to 459. */
    const uint32_t scissor[] = {GFX_OP_SCISSOR_INFO, (80u << 16) | 10u, (459u << 16) | 599u};
    check("scissor", has_run(d, n, scissor, 3));
  }
  k = find(d, n, GFX_OP_VERTEX_FMT | VF_SPEC_FOG | VF_RGBA | VF_XYZW);
  check("vertex format", k + 19 < n);
  if (k + 19 < n) {
    check("primitive", d[k + 1] == (GFX_OP_PRIMITIVE | PR_TRIANGLES | 17u));
    check("x", fake_float(d[k + 2]) == -0.5f);
    check("y", fake_float(d[k + 3]) == 479.5f);
    check("z", fake_float(d[k + 4]) == 1.0f);
    check("w", fake_float(d[k + 5]) == 1.0f);
    check("color", d[k + 6] == 0xFFFF0000u);
    check("no fog", d[k + 7] == 0xFF000000u);
    check("x 1", fake_float(d[k + 8]) == 99.5f);
    check("y 2", fake_float(d[k + 15]) == 379.5f);
  }
  /* A second triangle with the same state writes no state. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("no state", n >= 2 && d[0] == (GFX_OP_VERTEX_FMT | VF_SPEC_FOG | VF_RGBA | VF_XYZW));
  /* The blend and the alpha test. */
  from = fake.count;
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(130);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("blend", find(d, n, GFX_OP_SRC_DEST_MONO | SDM_UPDATE_ALL | (5u << SDM_SRC_SHIFT) | 6u) < n);
  check("alpha test", find(d, n, GFX_OP_ZBIAS_ALPHAFUNC | ZA_UPDATE_ALL | (((uint32_t)GR_CMP_GREATER + 1u) << ZA_ALPHA_SHIFT) | 128u) < n);
  check("bool 1 blend", find(d, n, GFX_OP_BOOL_1 | B1_UPDATE_ALL | B1_ALPHA_SETUP | B1_Z_TEST | B1_BLEND | B1_ALPHA_TEST) < n);
  api.GlideShutdown();
}

/* Tests a textured triangle: the download through the aperture, the
 * flush of the map cache, the map state, the stages and the texture
 * coordinates. */
static void test_texture(void) {
  sgl_glide_api api;
  sgl_gr_texinfo info;
  sgl_gr_vertex v[3];
  uint16_t texels[64 * 32];
  uint32_t d[128];
  unsigned long start;
  size_t from, n, k;
  int i;
  for (i = 0; i < 64 * 32; i++) texels[i] = (uint16_t)i;
  memset(&info, 0, sizeof info);
  info.large_lod = info.small_lod = GR_LOD_256 + 2; /* 64 x 32 */
  info.aspect = GR_ASPECT_1x1 - 1;                  /* 2 x 1 */
  info.format = GR_TEXFMT_RGB_565;
  info.data = texels;
  check("open", open_card(&api, 0x7125));
  start = api.TexMinAddress(0);
  check("mem required", api.TexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info) == 32ul * 128ul);
  api.TexDownloadMipMap(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  /* Linear rows at a pitch of 128 bytes. */
  check("texel 4", fake_vram16((uint32_t)start + 8u) == 4u);
  check("texel row 1", fake_vram16((uint32_t)start + 128u) == 64u);
  api.TexSource(0, start, GR_MIPMAPLEVELMASK_BOTH, &info);
  api.TexFilterMode(0, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  api.TexClampMode(0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_LOCAL, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = v[i].tmu[0].oow = 1.0f;
  v[1].x = 64.0f, v[1].tmu[0].sow = 256.0f, v[2].y = 64.0f, v[2].tmu[0].tow = 128.0f;
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("flush", n > 0 && d[0] == CMD_FLUSH);
  {
    const uint32_t map[] = {GFX_OP_MAP_INFO, MI1_FMT_16BPP | MI1_PF_RGB565 | 4u, MI2_LOG2 | (5u << 16) | 6u,
                            (uint32_t)start};
    check("map info", has_run(d, n, map, 4));
  }
  check("texel on", find(d, n, GFX_OP_MAP_TEXELS | MT_UPDATE_ALL | MT_TEXEL1_DEFAULT | MT_TEXEL0_ENABLE) < n);
  check("filter", find(d, n, GFX_OP_MAP_FILTER | MF_UPDATE_ALL | MF_MAG_LINEAR | MF_MIN_LINEAR) < n);
  check("clamp", find(d, n, GFX_OP_MAP_COORD_SETS | MCS_UPDATE_ALL | MCS_U_CLAMP) < n);
  check("modulate", find(d, n, GFX_OP_MAP_COLOR_STAGES | MC_UPDATE_ALL | (MC_ARG_TEX0 << MC_ARG1_SHIFT) |
                                   (MC_ARG_ITERATED << MC_ARG2_SHIFT) | OP_MODULATE) < n);
  k = find(d, n, GFX_OP_VERTEX_FMT | VF_SPEC_FOG | VF_RGBA | VF_XYZW | VF_TEX1);
  check("vertex format", k + 25 < n);
  if (k + 25 < n) {
    check("primitive", d[k + 1] == (GFX_OP_PRIMITIVE | PR_TRIANGLES | 23u));
    /* Glide S of 256 is the long side: U is 1. T of 128 is V of 1. */
    check("u", fake_float(d[k + 2 + 8 + 6]) == 1.0f);
    check("v", fake_float(d[k + 2 + 16 + 7]) == 1.0f);
  }
  api.GlideShutdown();
}

/* Tests grBufferClear (two COLOR_BLT commands) and grBufferSwap (a
 * SRC_COPY_BLT from the back buffer to the screen). */
static void test_clear_swap(void) {
  sgl_glide_api api;
  uint32_t d[128];
  size_t from, n;
  check("open", open_card(&api, 0x7123));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0x1234);
  n = ring_dwords(from, d, 128);
  {
    const uint32_t color[] = {BR00_COLOR_BLT, BR13_SOLID_PATTERN | (ROP_PAT_COPY << 16) | 2048u,
                              (480u << 16) | 1280u, i8.back, 0xF800u, 0};
    const uint32_t depth[] = {BR00_COLOR_BLT, BR13_SOLID_PATTERN | (ROP_PAT_COPY << 16) | 2048u,
                              (480u << 16) | 1280u, i8.zbuffer, 0x1234u, 0};
    check("clear color", has_run(d, n, color, 6));
    check("clear depth", has_run(d, n, depth, 6));
  }
  from = fake.count;
  api.BufferSwap(0);
  n = ring_dwords(from, d, 128);
  {
    const uint32_t copy[] = {BR00_SRC_COPY_BLT, (ROP_SRC_COPY << 16) | 1280u, (480u << 16) | 1280u, 0, 2048u,
                             i8.back};
    check("swap", has_run(d, n, copy, 6));
  }
  api.GlideShutdown();
}

/* Tests that grSstWinOpen fails, and gives back all, when there is no
 * XMS memory or the BIOS uses no GTT. */
static void test_no_memory(void) {
  sgl_glide_api api;
  uint32_t zero = 0;
  reset_card(0x7121);
  fake.ram_used = FAKE_RAM_SIZE;
  sgl_glide_i810(&api);
  api.GlideInit();
  check("no xms", !api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  check("no xms text mode", fake.mode == 3 && fake.phys_blocks == 0);
  api.GlideShutdown();
  reset_card(0x7121);
  memcpy(fake.regs + R_PGETBL_CTL, &zero, 4);
  api.GlideInit();
  check("no gtt", !api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  check("no gtt freed", fake.phys_blocks == 0);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_triangle();
  test_texture();
  test_clear_swap();
  test_no_memory();
  if (failures) return 1;
  printf("i810: ok\n");
  return 0;
}
