/* glide_dos.c - finds the 3D card of a 32-bit DOS computer for the
 * Glide back end: it tries each built-in driver in turn.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#if defined(__MSDOS__) && defined(__i386__)

#include <stdint.h>
#include <string.h>

#include "softgl_glide.h"

/* A built-in driver: its name and its fill function. */
typedef struct {
  const char *name;
  int (*fill)(sgl_glide_api *api);
} driver;

/* The built-in drivers: first the 3D cards without a VGA (the Voodoo
 * and the PowerVR), then the VGA cards with a 3D engine. */
static const driver drivers[] = {{"voodoo", sgl_glide_sst1}, {"powervr", sgl_glide_pvr},
                                 {"virge", sgl_glide_virge},  {"matrox", sgl_glide_mga},
                                 {"ati", sgl_glide_ati},      {"rage128", sgl_glide_r128},
                                 {"sis", sgl_glide_sis},        {"permedia2", sgl_glide_pm2},
                                 {"savage", sgl_glide_savage},      {"tnt", sgl_glide_tnt},
                                 {"geforce3", sgl_glide_nv20},
                                 {"geforce", sgl_glide_nv10},       {"riva128", sgl_glide_nv3}};

/* Gives 1 when the driver in api finds its card. */
static int has_card(const sgl_glide_api *api) {
  int32_t hw[64];
  int ok;
  memset(hw, 0, sizeof hw);
  api->GlideInit();
  ok = api->SstQueryHardware(hw) && hw[0] > 0;
  api->GlideShutdown();
  return ok;
}

/* Fills api with the driver of the first card that is found (see
 * softgl_glide.h). */
const char *sgl_glide_dos(sgl_glide_api *api, const char *name) {
  size_t i;
  for (i = 0; i < sizeof drivers / sizeof drivers[0]; i++) {
    if (name && strcmp(name, drivers[i].name) != 0) continue;
    if (drivers[i].fill(api) && has_card(api)) return drivers[i].name;
  }
  memset(api, 0, sizeof *api);
  return NULL;
}

#endif
