/* i810.c - the tests of the i810 Glide driver for DOS
 * (backends/glide/glide_i810.c) on a fake card (tests/fake/nv.h), for
 * the i810 and for the i830 family. No emulator has these graphics,
 * thus these tests examine the register writes, the GTT and the
 * commands in the ring buffer.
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

/* Gives the index of the first dword of the run want (n dwords) in
 * d[0..count), or count. */
static size_t find_run(const uint32_t *d, size_t count, const uint32_t *want, size_t n) {
  size_t i;
  for (i = 0; i + n <= count; i++)
    if (!memcmp(d + i, want, n * 4u)) return i;
  return count;
}

/* Tests that the driver finds the four devices of the i830 family, and
 * gives two TMUs for them, as a Voodoo2. */
static void test_i830_detect(void) {
  static const struct {
    uint16_t device;
    int i830;
  } ids[] = {{0x3577, 1}, {0x2562, 1}, {0x3582, 2}, {0x2572, 2}};
  sgl_glide_api api;
  int32_t hw[64];
  size_t i;
  sgl_glide_i810(&api);
  for (i = 0; i < sizeof ids / sizeof ids[0]; i++) {
    reset_card(ids[i].device);
    api.GlideInit();
    memset(hw, 0, sizeof hw);
    check("i830 card", api.SstQueryHardware(hw) && hw[0] == 1 && hw[1] == GR_SSTTYPE_VOODOO2 && hw[4] == 2);
    check("i830 generation", i8.i830 == ids[i].i830);
    api.GlideShutdown();
  }
  check("i830 unmapped", fake.maps == 0);
}

/* Tests grSstWinOpen on the i830 family: the GTT of the BIOS stays, the
 * new entries go into it, the 3D state that does not change, and the
 * old entries come back at grSstWinClose. */
static void test_i830_open(void) {
  sgl_glide_api api;
  uint32_t v = 0, d[96], buffer = 2048u * 480u, first = MEMORY >> 12, old = 0x0ABCD001u;
  size_t n, from;
  reset_card(0x2572);
  memcpy(fake.regs + R_PTE_BASE + 4u * first, &old, 4);
  sgl_glide_i810(&api);
  api.GlideInit();
  from = fake.count;
  check("i830 open", api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  check("i830 one block", fake.phys_blocks == 1 && !i8.table);
  check("i830 bios gtt", !last_write(from, R_PGETBL_CTL, &v));
  check("i830 first page", last_write(from, R_PTE_BASE + 4u * first, &v) && v == (i8.memory_block.phys | 1u));
  check("i830 split", i8.tex_split == i8.tex_min + TEX_BYTES / 2u && api.TexMinAddress(1) == i8.tex_split &&
                          api.TexMaxAddress(0) == i8.tex_split && api.TexMaxAddress(1) == i8.tex_max);
  n = ring_dwords(from, d, 96);
  {
    const uint32_t buffers[] = {I830_BUF_INFO, BI_COLOR_BACK | 2048u, MEMORY, I830_BUF_INFO, BI_DEPTH | 2048u,
                                MEMORY + buffer, GFX_OP_DESTBUFFER_VARS, DV_BIAS | DV_PF_565};
    const uint32_t rect[] = {GFX_OP_DRAWRECT_INFO, 0, 0, (479u << 16) | 639u, 0};
    const uint32_t fog[] = {I830_FOG_MODE, FOG_VERTEX, 0, 0};
    const uint32_t w[] = {I830_W_STATE, W_STATE_MAGIC, 0x3F800000u};
    check("i830 buffers", n >= 8 && !memcmp(d, buffers, sizeof buffers));
    check("i830 rectangle", has_run(d, n, rect, 5));
    check("i830 fog mode", has_run(d, n, fog, 4));
    check("i830 w state", has_run(d, n, w, 3));
  }
  check("i830 stream 1", find(d, n, I830_MAP_TEX_STREAM | (1u << 16) | (1u << 12) | (1u << 7) | (1u << 4) | (1u << 3) | 1u) < n);
  check("i830 no transform", find(d, n, VT_OFF) < n);
  check("i830 scissor on", find(d, n, GFX_OP_SCISSOR | SC_UPDATE_ENABLE) < n);
  check("i830 no old opcodes", find(d, n, GFX_OP_PV_RULE | PV_DEFAULT) == n);
  api.SstWinClose();
  check("i830 old entry", last_write(0, R_PTE_BASE + 4u * first, &v) && v == old);
  check("i830 still bios gtt", !last_write(from, R_PGETBL_CTL, &v));
  check("i830 freed", fake.phys_blocks == 0);
  api.GlideShutdown();
  check("i830 open unmapped", fake.maps == 0);
}

/* Tests a triangle on the i830 family without a texture: the enables,
 * the compare codes, the blend stage of the vertex color, the vertex
 * format and the vertices (no offset: the pixel bias is in the
 * destination state). */
static void test_i830_triangle(void) {
  sgl_glide_api api;
  sgl_gr_vertex v[3];
  uint32_t d[128], value = 0;
  size_t from, n, k;
  int i;
  check("i830 open", open_card(&api, 0x3577));
  memset(v, 0, sizeof v);
  for (i = 0; i < 3; i++) v[i].oow = 1.0f, v[i].a = 255.0f;
  v[0].r = 255.0f, v[0].ooz = 65535.0f;
  v[1].x = 100.0f, v[2].y = 100.0f;
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.DepthBufferFunction(GR_CMP_LESS);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("i830 enables 1", find(d, n, I830_ENABLES_1 | E1_DEFAULT | E1_FOG_OFF | E1_ALPHA_TEST_OFF | E1_BLEND_OFF |
                                         E1_DEPTH_TEST) < n);
  check("i830 enables 2", find(d, n, I830_ENABLES_2 | E2_DEFAULT | E2_DITHER | E2_COLOR_WRITE | E2_DEPTH_WRITE) < n);
  check("i830 depth less", find(d, n, I830_MODES_3 | M3_DEFAULT | (2u << M3_FUNC_SHIFT)) < n);
  check("i830 alpha always", find(d, n, I830_MODES_2 | M2_ALPHA) < n);
  check("i830 no blend", find(d, n, I830_MODES_1 | M1_BLEND | (2u << M1_SRC_SHIFT) | 1u) < n);
  {
    const uint32_t stage[] = {I830_MAP_BLEND_OP(0) | BOP_COLOR | BOP_ARG1 | BOP_LAST,
                              I830_MAP_BLEND_OP(0) | BOP_ALPHA | BOP_ARG1,
                              I830_MAP_BLEND_ARG(0) | BARG_COLOR | BARG_1 | BARG_DIFFUSE,
                              I830_MAP_BLEND_ARG(0) | BARG_ALPHA | BARG_1 | BARG_DIFFUSE};
    const uint32_t bind[] = {I830_MAP_COORD_SETBIND, 0};
    check("i830 vertex color stage", has_run(d, n, stage, 4));
    check("i830 no binds", has_run(d, n, bind, 2));
  }
  check("i830 no map", !find_op(d, n, 0xFFFF0000u, I830_LOAD_STATE_IMMEDIATE_2, &value));
  check("i830 format", find(d, n, I830_VFT0 | VFT0_XYZW | VFT0_DIFFUSE_SPEC) < n && find(d, n, I830_VFT1) < n);
  k = find(d, n, GFX_OP_PRIMITIVE | PR_TRIANGLES | 17u);
  check("i830 primitive", k + 18 < n);
  if (k + 18 < n) {
    check("i830 x", fake_float(d[k + 1]) == 0.0f);
    check("i830 y", fake_float(d[k + 2]) == 480.0f);
    check("i830 z", fake_float(d[k + 3]) == 1.0f);
    check("i830 color", d[k + 5] == 0xFFFF0000u);
    check("i830 x 1", fake_float(d[k + 7]) == 100.0f);
  }
  /* The blend, the alpha test and the depth compare GR_CMP_ALWAYS. */
  from = fake.count;
  api.AlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE, GR_BLEND_ZERO);
  api.AlphaTestFunction(GR_CMP_GREATER);
  api.AlphaTestReferenceValue(130);
  api.DepthBufferFunction(GR_CMP_ALWAYS);
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("i830 blend", find(d, n, I830_MODES_1 | M1_BLEND | (5u << M1_SRC_SHIFT) | 6u) < n);
  check("i830 alpha test", find(d, n, I830_MODES_2 | M2_ALPHA | (5u << M2_FUNC_SHIFT) | 130u) < n);
  check("i830 depth always", find(d, n, I830_MODES_3 | M3_DEFAULT) < n);
  check("i830 enables blend", find(d, n, I830_ENABLES_1 | E1_DEFAULT | E1_FOG_OFF | E1_ALPHA_TEST | E1_BLEND |
                                             E1_DEPTH_TEST) < n);
  /* The same state again: only the primitive. */
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 128);
  check("i830 no state", n >= 1 && d[0] == (GFX_OP_PRIMITIVE | PR_TRIANGLES | 17u));
  api.GlideShutdown();
}

/* Loads a texture of 2^wlog x 2^hlog texels with levels levels into
 * TMU tmu of the i830 family, at the start of its memory. Gives the
 * start. */
static unsigned long load_texture(sgl_glide_api *api, int tmu, sgl_gr_texinfo *info, int large, int aspect,
                                  int levels, uint16_t *texels) {
  unsigned long start = api->TexMinAddress(tmu);
  memset(info, 0, sizeof *info);
  info->large_lod = large;
  info->small_lod = large + levels - 1;
  info->aspect = aspect;
  info->format = GR_TEXFMT_RGB_565;
  info->data = texels;
  api->TexDownloadMipMap(tmu, start, GR_MIPMAPLEVELMASK_BOTH, info);
  api->TexSource(tmu, start, GR_MIPMAPLEVELMASK_BOTH, info);
  return start;
}

/* Tests two textures on the i830 family: the layout of the levels, the
 * map state of each TMU, the coordinate binds, the blend stages of the
 * product, and the coordinates of each map in the vertex. Then tests
 * the texture of TMU 1 alone, and the LOD fields of the 830M and of
 * the 855GM. */
static void test_i830_texture(void) {
  static uint16_t texels[64 * 32 + 64];
  sgl_glide_api api;
  sgl_gr_texinfo info0, info1;
  sgl_gr_vertex v[3];
  uint32_t d[160];
  unsigned long s0, s1;
  size_t from, n, k;
  int i;
  for (i = 0; i < (int)(sizeof texels / 2); i++) texels[i] = (uint16_t)i;
  check("i830 open", open_card(&api, 0x2562));
  /* 8 x 2, 4 x 1, 2 x 1 and 1 x 1: each level has 2 rows of 64 bytes. */
  memset(&info0, 0, sizeof info0);
  info0.large_lod = GR_LOD_256 + 5, info0.small_lod = GR_LOD_256 + 8, info0.aspect = GR_ASPECT_1x1 - 2;
  check("i830 mem required", api.TexTextureMemRequired(GR_MIPMAPLEVELMASK_BOTH, &info0) == 8ul * 64ul);
  s0 = load_texture(&api, 0, &info0, GR_LOD_256 + 5, GR_ASPECT_1x1 - 2, 4, texels);
  check("i830 level 0", fake_vram16((uint32_t)s0 + 2u) == 1u && fake_vram16((uint32_t)s0 + 64u) == 8u);
  check("i830 level 1", fake_vram16((uint32_t)s0 + 128u) == 16u);
  check("i830 level 2", fake_vram16((uint32_t)s0 + 256u) == 20u);
  s1 = load_texture(&api, 1, &info1, GR_LOD_256 + 2, GR_ASPECT_1x1 - 1, 1, texels); /* 64 x 32 */
  check("i830 tmu 1 memory", s1 == i8.tex_split && fake_vram16((uint32_t)s1 + 128u) == 64u);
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
  n = ring_dwords(from, d, 160);
  check("i830 flush", n > 1 && d[0] == CMD_FLUSH);
  {
    const uint32_t map0[] = {I830_LOAD_STATE_IMMEDIATE_2 | LSI_MAP(0) | 4u, (uint32_t)s0,
                             (1u << TM1_HEIGHT_SHIFT) | (7u << TM1_WIDTH_SHIFT) | TM1_RGB565,
                             (15u << TM2_PITCH_SHIFT) | TM2_CUBE_FACES, TM3_MIP_NEAREST | (3u << TM3_MIN_MIP_SHIFT_830),
                             0, I830_MAP_COORD_SET | MCS_I830, I830_MAP_CUBE};
    const uint32_t map1[] = {I830_LOAD_STATE_IMMEDIATE_2 | LSI_MAP(1) | 4u, (uint32_t)s1,
                             (31u << TM1_HEIGHT_SHIFT) | (63u << TM1_WIDTH_SHIFT) | TM1_RGB565,
                             (31u << TM2_PITCH_SHIFT) | TM2_CUBE_FACES, TM3_MAG_LINEAR | TM3_MIN_LINEAR, 0,
                             I830_MAP_COORD_SET | (1u << 16) | MCS_I830 | MODE_CLAMP, I830_MAP_CUBE | (1u << 16)};
    const uint32_t bind[] = {I830_MAP_COORD_SETBIND, 8u | (9u << 4)};
    const uint32_t stage0[] = {I830_MAP_BLEND_OP(0) | BOP_COLOR | BOP_MODULATE,
                               I830_MAP_BLEND_OP(0) | BOP_ALPHA | BOP_MODULATE,
                               I830_MAP_BLEND_ARG(0) | BARG_COLOR | BARG_1 | BARG_TEXEL(0),
                               I830_MAP_BLEND_ARG(0) | BARG_COLOR | BARG_2 | BARG_TEXEL(1),
                               I830_MAP_BLEND_ARG(0) | BARG_ALPHA | BARG_1 | BARG_TEXEL(0),
                               I830_MAP_BLEND_ARG(0) | BARG_ALPHA | BARG_2 | BARG_TEXEL(1)};
    const uint32_t stage1[] = {I830_MAP_BLEND_OP(1) | BOP_COLOR | BOP_MODULATE | BOP_LAST,
                               I830_MAP_BLEND_OP(1) | BOP_ALPHA | BOP_ARG1,
                               I830_MAP_BLEND_ARG(1) | BARG_COLOR | BARG_1 | BARG_CURRENT,
                               I830_MAP_BLEND_ARG(1) | BARG_COLOR | BARG_2 | BARG_DIFFUSE,
                               I830_MAP_BLEND_ARG(1) | BARG_ALPHA | BARG_1 | BARG_DIFFUSE};
    check("i830 map 0", has_run(d, n, map0, 8));
    check("i830 map 1", has_run(d, n, map1, 8));
    check("i830 binds", has_run(d, n, bind, 2));
    check("i830 product stage", has_run(d, n, stage0, 6));
    check("i830 modulate stage", has_run(d, n, stage1, 5));
  }
  check("i830 two sets", find(d, n, I830_VFT0 | VFT0_XYZW | VFT0_DIFFUSE_SPEC | (2u << VFT0_TEX_SHIFT)) < n);
  k = find(d, n, GFX_OP_PRIMITIVE | PR_TRIANGLES | 29u);
  check("i830 primitive two maps", k + 30 < n);
  if (k + 30 < n) {
    /* Vertex 1: S 256 is U 1 on map 0 (8 x 2); S 128 is U 0.5 on map 1. */
    check("i830 u0", fake_float(d[k + 1 + 10 + 6]) == 1.0f);
    check("i830 u1", fake_float(d[k + 1 + 10 + 8]) == 0.5f);
    /* Vertex 2: T 128 is V 1 on map 1 (64 x 32). */
    check("i830 v1", fake_float(d[k + 1 + 20 + 9]) == 1.0f);
  }
  /* TMU 1 alone: map 1 uses the first coordinate set of the vertex. */
  api.TexCombine(GR_TMU0, GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_FUNCTION_SCALE_OTHER,
                 GR_COMBINE_FACTOR_ONE, 0, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 160);
  {
    const uint32_t bind[] = {I830_MAP_COORD_SETBIND, 8u << 4};
    const uint32_t stage0[] = {I830_MAP_BLEND_OP(0) | BOP_COLOR | BOP_ARG1, I830_MAP_BLEND_OP(0) | BOP_ALPHA | BOP_ARG1,
                               I830_MAP_BLEND_ARG(0) | BARG_COLOR | BARG_1 | BARG_TEXEL(1),
                               I830_MAP_BLEND_ARG(0) | BARG_ALPHA | BARG_1 | BARG_TEXEL(1)};
    check("i830 tmu 1 bind", has_run(d, n, bind, 2));
    check("i830 tmu 1 stage", has_run(d, n, stage0, 4));
    check("i830 one set", find(d, n, I830_VFT0 | VFT0_XYZW | VFT0_DIFFUSE_SPEC | (1u << VFT0_TEX_SHIFT)) < n);
    k = find(d, n, GFX_OP_PRIMITIVE | PR_TRIANGLES | 23u);
    check("i830 tmu 1 u", k + 24 < n && fake_float(d[k + 1 + 8 + 6]) == 0.5f);
  }
  api.GlideShutdown();
  /* The 855GM: the max LOD has 2 fraction bits, with the preclamp. */
  check("i855 open", open_card(&api, 0x3582));
  s0 = load_texture(&api, 0, &info0, GR_LOD_256 + 5, GR_ASPECT_1x1 - 2, 4, texels);
  api.TexMipMapMode(0, GR_MIPMAP_NEAREST, 0);
  api.ColorCombine(GR_COMBINE_FUNCTION_SCALE_OTHER, GR_COMBINE_FACTOR_ONE, GR_COMBINE_LOCAL_ITERATED,
                   GR_COMBINE_OTHER_TEXTURE, 0);
  from = fake.count;
  api.DrawTriangle(&v[0], &v[1], &v[2]);
  n = ring_dwords(from, d, 160);
  {
    const uint32_t map0[] = {I830_LOAD_STATE_IMMEDIATE_2 | LSI_MAP(0) | 4u, (uint32_t)s0,
                             (1u << TM1_HEIGHT_SHIFT) | (7u << TM1_WIDTH_SHIFT) | TM1_RGB565,
                             (15u << TM2_PITCH_SHIFT) | TM2_CUBE_FACES | TM2_LOD_PRECLAMP,
                             TM3_MIP_NEAREST | (12u << TM3_MIN_MIP_SHIFT_855)};
    const uint32_t stage1[] = {I830_MAP_BLEND_OP(1) | BOP_COLOR | BOP_ARG1 | BOP_LAST};
    check("i855 lod", has_run(d, n, map0, 5));
    check("i855 replace", find_run(d, n, stage1, 1) < n);
  }
  api.GlideShutdown();
  check("i830 texture unmapped", fake.maps == 0);
}

/* Tests grBufferClear and grBufferSwap on the i830 family: the XY
 * blits of the Mesa driver. */
static void test_i830_clear_swap(void) {
  sgl_glide_api api;
  uint32_t d[128];
  size_t from, n;
  check("i830 open", open_card(&api, 0x2572));
  api.DepthBufferMode(GR_DEPTHBUFFER_ZBUFFER);
  api.ClipWindow(10, 20, 600, 400);
  from = fake.count;
  api.BufferClear(0xFF0000ul, 0, 0x1234);
  n = ring_dwords(from, d, 128);
  {
    const uint32_t color[] = {XY_COLOR_BLT, BR13_565 | (ROP_PAT_COPY << 16) | 2048u, (80u << 16) | 10u,
                              (460u << 16) | 600u, i8.back, 0xF800u};
    const uint32_t depth[] = {XY_COLOR_BLT, BR13_565 | (ROP_PAT_COPY << 16) | 2048u, (80u << 16) | 10u,
                              (460u << 16) | 600u, i8.zbuffer, 0x1234u};
    check("i830 clear color", has_run(d, n, color, 6));
    check("i830 clear depth", has_run(d, n, depth, 6));
  }
  from = fake.count;
  api.BufferSwap(0);
  n = ring_dwords(from, d, 128);
  {
    const uint32_t copy[] = {XY_SRC_COPY_BLT, BR13_565 | (ROP_SRC_COPY << 16) | 1280u, 0, (480u << 16) | 640u, 0,
                             0, 2048u, i8.back};
    check("i830 swap", has_run(d, n, copy, 8));
  }
  api.GlideShutdown();
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  test_triangle();
  test_texture();
  test_clear_swap();
  test_no_memory();
  test_i830_detect();
  test_i830_open();
  test_i830_triangle();
  test_i830_texture();
  test_i830_clear_swap();
  if (failures) return 1;
  printf("i810: ok\n");
  return 0;
}
