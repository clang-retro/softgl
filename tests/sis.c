/* sis.c - the tests of the SiS Glide driver for DOS
 * (backends/glide/glide_sis.c) on a fake card (tests/fake/nv.h). The
 * driver is tested on the SiS 530 graphics of 86Box; these tests
 * examine the parts that 86Box does not have: the detection of the SiS
 * 6326, and the fills of its first 2D engine.
 *
 * The fake gives video memory as PCI region 0 and the registers as PCI
 * region 1. The 2D and 3D engines of the fake are always idle.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

/* Records the write of 16 bits as a write of 32 bits. */
#define SGL_SIS_STORE(addr, value) fake_store((addr), (value))
#define SGL_SIS_STORE16(addr, value) fake_store((addr), (uint32_t)(value))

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
  uint32_t idle3d = STATUS_3D_IDLE | 0xFFFF0000u, idle2d = STATUS_2D_IDLE;
  fake_reset(device, MEMORY);
  fake.regs_bar = 1;
  fake.vram_bar = 0;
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
  check("open 6306", open_card(&api, 0x6306) && !ss.is6326);
  api.GlideShutdown();
  check("open 6326", open_card(&api, 0x6326) && ss.is6326);
  memset(hw, 0, sizeof hw);
  check("one tmu", api.SstQueryHardware(hw) && hw[0] == 1 && hw[4] == 1);
  api.GlideShutdown();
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

/* Runs the tests. */
int main(void) {
  test_detect();
  test_fill_6326();
  test_fill_6306();
  if (failures) return 1;
  printf("sis: ok\n");
  return 0;
}
