/* vsa100.c - the tests of the VSA-100 (Voodoo4 and Voodoo5) part of the
 * Voodoo Glide driver for DOS (backends/glide/glide_sst1.c) on a fake
 * card (tests/fake/nv.h). No emulator has a VSA-100, thus these tests
 * examine the registers that the driver writes.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "fake/nv.h"

#include "../backends/glide/glide_sst1.c"

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL vsa100 %s\n", what);
    failures++;
  }
}

/* Gives the value of the 3D register reg of the fake card. */
static uint32_t reg3d(uint32_t reg) { return fake_reg(H3_3D + reg); }

/* Tests that the driver finds the VSA-100 and that it uses the Voodoo3
 * layout for it. */
static void test_detect(void) {
  sgl_glide_api api;
  int32_t hw[64];
  fake_reset(0x0009, 0x1000000ul);
  sgl_glide_sst1(&api);
  api.GlideInit();
  memset(hw, 0, sizeof hw);
  check("card", api.SstQueryHardware(hw) && hw[0] == 1);
  check("voodoo3 layout", sst.h3 && sst.vsa);
  api.GlideShutdown();
  check("unmapped", fake.maps == 0);
  fake_reset(0x0005, 0x1000000ul);
  api.GlideInit();
  check("voodoo3 is not a vsa-100", sst.h3 && !sst.vsa);
  api.GlideShutdown();
}

/* Tests the state of grSstWinOpen: renderMode with 16-bit color, the
 * write masks and the Y origin, no stencil, no SLI and no
 * anti-aliasing, and the buffers of the Voodoo3 layout. */
static void test_open(void) {
  sgl_glide_api api;
  uint32_t rm;
  fake_reset(0x0009, 0x1000000ul);
  sgl_glide_sst1(&api);
  api.GlideInit();
  /* Values that a program before could leave in the registers. */
  memset(fake.regs + H3_3D + R_RENDERMODE, 0xFF, 8);
  memset(fake.regs + H3_3D + R_SLICTRL, 0xFF, 8);
  check("open", api.SstWinOpen(0, GR_RESOLUTION_640x480, 0, 0, GR_ORIGIN_LOWER_LEFT, 2, 1));
  check("mode", fake.mode == 0x111);
  rm = reg3d(R_RENDERMODE);
  check("16-bit color", (rm & 3u) == 0);
  check("write masks", (rm & RM_RGBA_WRITE) == RM_RGBA_WRITE);
  check("y origin", (rm & RM_YORIGIN_SELECT) && ((rm >> RM_YORIGIN_SHIFT) & 0xFFFu) == 479u);
  check("no stencil", reg3d(R_STENCILMODE) == 0);
  check("no sli", reg3d(R_SLICTRL) == 0);
  check("no aa", reg3d(R_AACTRL) == 0);
  check("stride", reg3d(R_COLBUFFERSTRIDE) == 1280u && reg3d(R_AUXBUFFERSTRIDE) == 1280u);
  check("aux buffer", reg3d(R_AUXBUFFERADDR) == sst.aux && sst.aux != 0);
  check("miscinit0 y origin", ((fake_reg(H3_MISCINIT0) & H3_YORIGIN_MASK) >> H3_YORIGIN_SHIFT) == 479u);
  api.SstWinClose();
  api.GlideShutdown();
  check("unmapped after close", fake.maps == 0);
}

/* Runs the tests. */
int main(void) {
  test_detect();
  test_open();
  if (failures) return 1;
  printf("vsa100: ok\n");
  return 0;
}
