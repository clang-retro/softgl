/* glide_i810.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine of the Intel i810 and i815 chipsets and of the Intel 830M,
 * 845G, 852GM, 855GM and 865G chipsets (the integrated graphics), for
 * 32-bit DOS. sgl_glide_i810 fills an sgl_glide_api, and the Glide back
 * end (glide.c) uses it as it uses a Voodoo (i810) or a Voodoo2 with
 * two TMUs (i830 family).
 *
 * The i810 has no video memory of its own. It reads and writes system
 * memory through the graphics translation table (GTT): a table of 16384
 * page entries that maps the 64 MB graphics aperture (PCI region 0) to
 * pages of system memory. The video BIOS fills the table for the screen.
 * The driver gets a block of physical memory from the XMS driver
 * (sgl_phys_alloc), makes a copy of the table of the BIOS, adds the pages
 * of the block after the pages of the BIOS, and gives the copy to the
 * card. grSstWinClose gives the table of the BIOS back to the card.
 *
 * The block holds the back buffer, the 16-bit Z buffer, the ring buffer
 * and the textures. The driver writes the commands to the low priority
 * ring buffer (LP ring): the 3D state, the triangles (GFX_OP_PRIMITIVE
 * with the vertices in the command), and the 2D blits that clear the
 * buffers and copy the back buffer to the screen. The screen is the VBE
 * mode of 16-bit color (5:6:5).
 *
 * The register and command facts come from the open source i810
 * drivers: the Mesa i810 DRI driver (i810_3d_reg.h, i810state.c,
 * i810tex.c, i810texstate.c, i810vb.c), the X.Org intel driver (the
 * legacy i810 code: i810_reg.h, i810_accel.c, i810_driver.c) and the
 * Linux i810 DRM and intel-agp drivers. No emulator has the i810
 * graphics, and the driver is not tested.
 *
 * The i830 family has the same GTT, LP ring and primitive command, but
 * other 3D state commands, four texture maps, texture blend stages, and
 * the XY blits. The BIOS keeps its GTT in stolen memory: the driver
 * writes the pages of its block into the table of the BIOS (after the
 * memory of the BIOS), and grSstWinClose puts back the old entries. The
 * facts for this family come from the Mesa i915 classic driver (the
 * i830 part: i830_reg.h, i830_state.c, i830_vtbl.c, i830_texstate.c,
 * i830_texblend.c, intel_blit.c, i915_tex_layout.c) and the Linux
 * intel-gtt driver.
 *
 * The driver sets no limits (SGL_GLIDE_LIMIT_). It uses one texture
 * unit on the i810, and two on the i830 family.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#if defined(__MSDOS__) && defined(__i386__)

#include <dos.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "glide_api.h"
#include "softgl_dos.h"
#include "softgl_glide.h"

/* The host tests define SGL_I810_STORE to record each write. */
#ifndef SGL_I810_STORE
#define SGL_I810_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#endif

/* The registers (byte offsets in PCI region 1, 512 KB). */
enum {
  R_PGETBL_CTL = 0x2020, /* the physical address of the GTT, bit 0: on */
  R_LP_RING = 0x2030,    /* the LP ring: tail, head, start, length */
  R_PTE_BASE = 0x10000   /* the window of the GTT entries */
};

/* The offsets of the ring registers from R_LP_RING. */
enum { RING_TAIL = 0x0, RING_HEAD = 0x4, RING_START = 0x8, RING_LEN = 0xC };

#define HEAD_ADDR 0x001FFFFCu
#define RING_VALID 1u
#define PTE_VALID 1u
#define GTT_ENTRIES 16384u /* 64 MB of 4 KB pages */
#define GTT_BYTES (GTT_ENTRIES * 4u)

/* The parser and blit commands (from the X.Org driver). */
#define CMD_FLUSH 0x02000001u /* INST_OP_FLUSH | INST_FLUSH_MAP_CACHE */
#define BR00_COLOR_BLT (0x40000000u | 0x10000000u | 3u)
#define BR00_SRC_COPY_BLT (0x40000000u | 0x10C00000u | 4u)
#define BR13_SOLID_PATTERN 0x80000000u
#define ROP_PAT_COPY 0xF0u
#define ROP_SRC_COPY 0xCCu

/* The 3D commands (from the Mesa driver and the Linux DRM driver). */
#define GFX(op) ((3u << 29) | ((uint32_t)(op) << 24))
#define GFX_OP_PRIMITIVE GFX(0x1F)
#define PR_TRIANGLES 0u
#define GFX_OP_MAP_COLOR_STAGES GFX(0x0)
#define GFX_OP_MAP_ALPHA_STAGES GFX(0x1)
#define GFX_OP_LINEWIDTH_CULL_SHADE_MODE GFX(0x2)
#define GFX_OP_BOOL_1 GFX(0x3)
#define GFX_OP_BOOL_2 GFX(0x4)
#define GFX_OP_VERTEX_FMT GFX(0x5)
#define GFX_OP_ANTIALIAS GFX(0x6)
#define GFX_OP_PV_RULE GFX(0x7)
#define GFX_OP_SRC_DEST_MONO GFX(0x8)
#define GFX_OP_ZBIAS_ALPHAFUNC GFX(0x14)
#define GFX_OP_FOG_COLOR GFX(0x15)
#define GFX_OP_MAP_TEXELS (GFX(0x1C) | (0u << 19))
#define GFX_OP_MAP_COORD_SETS (GFX(0x1C) | (1u << 19))
#define GFX_OP_MAP_FILTER (GFX(0x1C) | (2u << 19))
#define GFX_OP_MAP_LOD_LIMITS (GFX(0x1C) | (3u << 19))
#define GFX_OP_MAP_LOD_CTL (GFX(0x1C) | (4u << 19))
#define GFX_OP_SCISSOR (GFX(0x1C) | (0x10u << 19))
#define GFX_OP_COLOR_FACTOR (GFX(0x1D) | (0x1u << 16))
#define GFX_OP_MAP_INFO (GFX(0x1D) | 2u)
#define GFX_OP_DRAWRECT_INFO (GFX(0x1D) | (0x80u << 16) | 3u)
#define GFX_OP_SCISSOR_INFO (GFX(0x1D) | (0x81u << 16) | 1u)
#define GFX_OP_STIPPLE (GFX(0x1D) | (0x83u << 16))
#define GFX_OP_DESTBUFFER_VARS (GFX(0x1D) | (0x85u << 16))
#define CMD_OP_DESTBUFFER_INFO (0x15u << 23)
#define CMD_OP_Z_BUFFER_INFO (0x16u << 23)

/* The fields of the 3D commands. */
#define B1_UPDATE_ALL 0x000AAAAAu /* the update bits of GFX_OP_BOOL_1 */
#define B1_ALPHA_SETUP (1u << 16)
#define B1_FOG (1u << 6)
#define B1_ALPHA_TEST (1u << 4)
#define B1_BLEND (1u << 2)
#define B1_Z_TEST (1u << 0)
#define B2_UPDATE_ALL 0x0002AA0Au /* the update bits of GFX_OP_BOOL_2 */
#define B2_MAP_CACHE (1u << 16)
#define B2_RGB_DITHER (1u << 8)
#define B2_FB_WRITE (1u << 2)
#define B2_ZB_WRITE (1u << 0)
#define LCS_UPDATE_ALL 0x0010AAA8u /* Z mode, line width, interpolation, cull */
#define LCS_Z_SHIFT 16
#define LCS_LINEWIDTH_1 (2u << 12)
#define LCS_CULL_DISABLE 1u
#define SDM_UPDATE_ALL ((1u << 13) | (1u << 11) | (1u << 5))
#define SDM_SRC_SHIFT 6
#define ZA_UPDATE_ALL ((1u << 22) | (1u << 13) | (1u << 8))
#define ZA_ALPHA_SHIFT 9
#define FOG_RESERVED ((7u << 16) | (3u << 8) | 3u)
#define MC_UPDATE_ALL ((1u << 19) | (1u << 17) | (1u << 11) | (1u << 5))
#define MA_UPDATE_ALL ((1u << 18) | (1u << 12) | (1u << 5))
#define MC_ARG1_SHIFT 12
#define MC_ARG2_SHIFT 6
#define MA_ARG1_SHIFT 13
#define MA_ARG2_SHIFT 6
#define MC_ARG_ONE 0u
#define MC_ARG_ITERATED (3u << 2)
#define MC_ARG_CURRENT (5u << 2)
#define MC_ARG_TEX0 (6u << 2)
#define MC_REPLICATE_ALPHA (1u << 1)
#define MA_ARG_ITERATED (3u << 2)
#define MA_ARG_CURRENT (5u << 2)
#define MA_ARG_TEX0 (6u << 2)
#define OP_DISABLE 0u
#define OP_ARG1 1u
#define OP_MODULATE 3u
#define OP_BLEND_TEX0_ALPHA 0x10u
#define MT_UPDATE_ALL ((1u << 15) | (1u << 7))
#define MT_TEXEL1_DEFAULT ((1u << 11) | (1u << 8)) /* coord 1, map 1, off */
#define MT_TEXEL0_ENABLE (1u << 6)
#define VF_TEX1 (1u << 8)
#define VF_SPEC_FOG (1u << 7)
#define VF_RGBA (1u << 6)
#define VF_XYZW (2u << 1)
#define MI1_FMT_16BPP (2u << 24)
#define MI1_PF_RGB565 (0u << 21)
#define MI1_PF_ARGB4444 (2u << 21)
#define MI2_LOG2 (1u << 31)
#define MLL_UPDATE_ALL ((1u << 13) | (1u << 4))
#define MLC_DEFAULT ((3u << 8) | (1u << 10) | (1u << 7)) /* dither weight 1/8, LOD bias 0 */
#define MCS_UPDATE_ALL ((1u << 15) | (1u << 14) | (1u << 7) | (1u << 3)) /* normalized */
#define MCS_U_CLAMP 2u
#define MCS_V_CLAMP (2u << 4)
#define MF_UPDATE_ALL ((1u << 12) | (1u << 9) | (1u << 5) | (1u << 2))
#define MF_MIP_NEAREST (1u << 6)
#define MF_MAG_LINEAR (1u << 3)
#define MF_MIN_LINEAR 1u
#define SC_UPDATE_ENABLE 3u
#define DB_PITCH_2K 2u
#define DV_PF_565 (2u << 8)
#define PV_DEFAULT 0x00000F2Au /* the pixelization rule of the Mesa driver */
#define AA_DEFAULT 0x00002AAAu /* no anti-aliasing, widths of 0.5 */

/* The 3D commands of the i830 family (from the Mesa i915 classic
 * driver, i830_reg.h and intel_reg.h). */
#define I830_ENABLES_1 GFX(0x03)
#define I830_ENABLES_2 GFX(0x04)
#define I830_VFT0 GFX(0x05)
#define I830_AA GFX(0x06)
#define I830_RASTER_RULES GFX(0x07)
#define I830_MODES_1 GFX(0x08)
#define I830_STENCIL_TEST GFX(0x09)
#define I830_VFT1 GFX(0x0A)
#define I830_INDPT_ALPHA_BLEND GFX(0x0B)
#define I830_MODES_5 GFX(0x0C)
#define I830_MAP_BLEND_OP(stage) (GFX(0x0D) | ((uint32_t)(stage) << 20))
#define I830_MAP_BLEND_ARG(stage) (GFX(0x0E) | ((uint32_t)(stage) << 20))
#define I830_MODES_2 GFX(0x0F)
#define I830_MODES_3 GFX(0x02)
#define I830_MODES_4 GFX(0x16)
#define I830_MAP_COORD_SET (GFX(0x1C) | (0x01u << 19))
#define I830_MAP_TEX_STREAM (GFX(0x1C) | (0x05u << 19))
#define I830_MAP_CUBE (GFX(0x1C) | (0x0Au << 19))
#define I830_MAP_COORD_SETBIND (GFX(0x1D) | (0x02u << 16))
#define I830_LOAD_STATE_IMMEDIATE_2 (GFX(0x1D) | (0x03u << 16))
#define I830_CONST_BLEND_COLOR (GFX(0x1D) | (0x88u << 16))
#define I830_FOG_MODE (GFX(0x1D) | (0x89u << 16) | 2u)
#define I830_VERTEX_TRANSFORM (GFX(0x1D) | (0x8Bu << 16))
#define I830_MAP_COORD_TRANSFORM (GFX(0x1D) | (0x8Cu << 16))
#define I830_W_STATE (GFX(0x1D) | (0x8Du << 16) | 1u)
#define I830_BUF_INFO (GFX(0x1D) | (0x8Eu << 16) | 1u)
#define I830_DFLT_Z (GFX(0x1D) | (0x98u << 16))
#define I830_DFLT_DIFFUSE (GFX(0x1D) | (0x99u << 16))
#define I830_DFLT_SPEC (GFX(0x1D) | (0x9Au << 16))

/* The fields of the 3D commands of the i830 family. An enable bit
 * (the high bit of each pair) lets the command change the field. */
#define E1_DEFAULT ((1u << 23) | (1u << 21) | (1u << 11) | (1u << 9)) /* no logic op, stencil, bias, spec add */
#define E1_FOG ((1u << 7) | (1u << 6))
#define E1_FOG_OFF (1u << 7)
#define E1_ALPHA_TEST ((1u << 5) | (1u << 4))
#define E1_ALPHA_TEST_OFF (1u << 5)
#define E1_BLEND ((1u << 3) | (1u << 2))
#define E1_BLEND_OFF (1u << 3)
#define E1_DEPTH_TEST ((1u << 1) | 1u)
#define E1_DEPTH_TEST_OFF (1u << 1)
#define E2_DEFAULT ((1u << 21) | (1u << 17) | (1u << 16) | (1u << 10)) /* no stencil write, texture cache */
#define E2_DITHER ((1u << 9) | (1u << 8))
#define E2_DITHER_OFF (1u << 9)
#define E2_COLOR_WRITE ((1u << 3) | (1u << 2))
#define E2_COLOR_WRITE_OFF (1u << 3)
#define E2_DEPTH_WRITE ((1u << 1) | 1u)
#define E2_DEPTH_WRITE_OFF (1u << 1)
#define M1_BLEND ((1u << 21) | (1u << 11) | (1u << 5)) /* add, source and destination factors */
#define M1_SRC_SHIFT 6
#define M2_ALPHA ((1u << 22) | (1u << 13) | (1u << 8)) /* no depth bias, alpha func and reference */
#define M2_FUNC_SHIFT 9
#define M3_DEFAULT ((1u << 20) | 0xAA0u | (1u << 3) | 1u) /* Gouraud shading, no cull */
#define M3_FUNC_SHIFT 16
#define M4_DEFAULT ((1u << 23) | (0xCu << 18) | (1u << 17) | 0xFF00u | (1u << 16) | 0xFFu)
#define M5_DEFAULT ((1u << 16) | (1u << 23) | (1u << 15) | (2u << 10) | (1u << 9) | 1u)
#define ST_DEFAULT ((1u << 23) | (1u << 13) | (1u << 8)) /* keep, always, reference 0 */
#define IAB_DEFAULT ((1u << 23) | (1u << 21))         /* no separate alpha blend, add */
#define AA_I830 ((1u << 16) | (1u << 14) | (1u << 8) | (1u << 6) | (1u << 1))
#define RR_DEFAULT ((1u << 15) | (1u << 13) | (1u << 8) | (1u << 5) | (1u << 2) | (1u << 6) | (2u << 3) | 2u)
#define FOG_VERTEX ((1u << 31) | (1u << 24) | (1u << 27) | (1u << 23)) /* the fog factor of the vertex */
#define TS_UNIT(u) (((uint32_t)(u) << 16) | (1u << 12) | (1u << 7) | ((uint32_t)(u) << 4) | (1u << 3) | (uint32_t)(u))
#define VT_OFF ((1u << 31) | (1u << 29)) /* no viewport transform, no divide */
#define CT_OFF(u) ((1u << 28) | ((uint32_t)(u) << 29))
#define W_STATE_MAGIC 0x00000008u
#define BI_COLOR_BACK (3u << 24)
#define BI_DEPTH (7u << 24)
#define DV_BIAS ((8u << 20) | (8u << 16)) /* pixel centers at 0.5 */
#define VFT0_DIFFUSE_SPEC ((1u << 7) | (1u << 6))
#define VFT0_XYZW (2u << 1)
#define VFT0_TEX_SHIFT 8
#define BOP_COLOR ((1u << 17) | (1u << 12) | (1u << 8)) /* output to current, no stage control */
#define BOP_ALPHA ((1u << 18) | (1u << 17) | (1u << 8))
#define BOP_LAST (1u << 7)
#define BOP_ARG1 1u
#define BOP_MODULATE 3u
#define BOP_BLEND 8u
#define BARG_COLOR (1u << 6)
#define BARG_ALPHA ((1u << 18) | (1u << 6))
#define BARG_0 0u
#define BARG_1 (1u << 15)
#define BARG_2 (2u << 15)
#define BARG_REPLICATE_ALPHA (1u << 5)
#define BARG_DIFFUSE 3u
#define BARG_CURRENT 5u
#define BARG_TEXEL(u) (6u + (uint32_t)(u))
#define LSI_MAP(u) ((1u << 11) << (u))
#define TM1_HEIGHT_SHIFT 21
#define TM1_WIDTH_SHIFT 10
#define TM1_RGB565 (2u << 6)
#define TM1_ARGB4444 ((2u << 6) | (2u << 3))
#define TM2_PITCH_SHIFT 21
#define TM2_CUBE_FACES (1u << 15)
#define TM2_LOD_PRECLAMP 1u
#define TM3_MIP_NEAREST (1u << 30)
#define TM3_MAG_LINEAR (1u << 28)
#define TM3_MIN_LINEAR (1u << 26)
#define TM3_MIN_MIP_SHIFT_855 3
#define TM3_MIN_MIP_SHIFT_830 5
#define MCS_I830 ((1u << 15) | (1u << 14) | (1u << 7) | (1u << 3)) /* normal, cartesian, U and V modes */
#define MCS_V_SHIFT 4
#define MODE_CLAMP 2u
#define XY_COLOR_BLT ((2u << 29) | (0x50u << 22) | 4u)
#define XY_SRC_COPY_BLT ((2u << 29) | (0x53u << 22) | 6u)
#define BR13_565 (1u << 24)

/* The pitch of the back buffer and of the Z buffer: 1024 pixels. */
#define PITCH 2048u

/* The memory for the textures, and for the ring buffer. */
#define TEX_BYTES 0x200000u
#define RING_BYTES 0x10000u

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE, COMBINE_DECAL };

/* The alpha of a textured triangle. */
enum { ALPHA_VERTEX, ALPHA_TEXTURE, ALPHA_PRODUCT };

/* The texture maps that the triangles use (the bits of the TMUs). */
enum { TMU_0 = 1, TMU_1 = 2 };

/* The state words that the driver keeps: one command each, except
 * S_SCISSOR (3 words), S_MAP_INFO (4 words), and the i830 state of
 * more words (the blend stages, the maps and the coordinate binds). */
enum {
  S_B1, S_B2, S_LCS, S_SDM, S_ZA, S_FOG, S_MC0, S_MA0, S_MT, S_MLL, S_MLC, S_MCS, S_MF, S_SCISSOR, S_MAP_INFO,
  S_COUNT
};
enum {
  S_E1, S_E2, S_M1, S_M2, S_M3, S_FOG_I830, S_VFT0, S_VFT1, S_BIND, S_STAGE0, S_STAGE1, S_MAP0, S_MAP1,
  S_SCISSOR_I830, S_COUNT_I830
};
#define S_WORDS 8
typedef char slot_check[(int)S_COUNT_I830 <= (int)S_COUNT ? 1 : -1]; /* the i830 slots fit */

/* The texture of a TMU, as TexSource and the other texture calls set
 * it. */
typedef struct {
  int on, wlog, hlog, levels, alpha;
  int min_linear, mag_linear, mip_mode, clamp_s, clamp_t;
  float ss, ts; /* the scales from S and T to 0 to 1 */
  uint32_t addr;
} tex_unit;

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *mmio;     /* the registers (region 1) */
  volatile uint8_t *aperture; /* the graphics aperture (region 0) */
  volatile uint32_t *table;   /* the copy of the GTT */
  uint32_t aperture_phys, aperture_size;
  sgl_phys_block table_block, memory_block;
  uint32_t old_pgetbl, old_ring[4];
  int open, width, height, stride, origin;
  uint32_t front, back, zbuffer, ring, tex_min, tex_max; /* offsets in the aperture */
  uint32_t tail;                                         /* the next write to the ring */
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, color_mask, fog, dither, color_combine, alpha_mode;
  int blend_src, blend_dst, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color; /* 0xRRGGBB */
  int clip[4];        /* minx, miny, maxx, maxy (Glide coordinates) */
  /* The textures of the TMUs, and the maps that the texture combine of
   * TMU 0 uses (TMU_0 and TMU_1). */
  tex_unit tex[2];
  int tmu_combine, tex_flush;
  uint32_t tex_split; /* the start of the memory of TMU 1 (i830 family) */
  /* The i830 family: 1, with 2 when the max LOD has 2 fraction bits
   * (the 855GM and the 865G). The GTT entries that the driver replaced. */
  int i830;
  uint32_t *old_pte, first_pte, pte_count;
  int ring_saved;
  /* The values that the driver wrote last for each state word, and 1
   * when the value is known. */
  uint32_t last[S_COUNT][S_WORDS];
  uint8_t known[S_COUNT];
  uint16_t *shadow; /* the copy of a locked buffer */
  int lock_origin;
} i8;

/* The PCI IDs: the i810, the i810-DC100, the i810E and the i815, then
 * the i830 family: the 830M, the 845G, the 852GM and 855GM, and the
 * 865G. */
static const sgl_pci_id i810_ids[] = {{0x8086, 0x7121}, {0x8086, 0x7123}, {0x8086, 0x7125}, {0x8086, 0x1132},
                                      {0x8086, 0x3577}, {0x8086, 0x2562}, {0x8086, 0x3582}, {0x8086, 0x2572},
                                      {0, 0}};

/* Gives the generation of a device: 0 for the i810 and the i815, 1 for
 * the 830M and the 845G, 2 for the 852GM, 855GM and 865G (their max LOD
 * has 2 fraction bits, and they need the LOD preclamp). */
static int i830_of(uint16_t device) {
  switch (device) {
    case 0x3577: case 0x2562: return 1;
    case 0x3582: case 0x2572: return 2;
    default: return 0;
  }
}

/* Reads a 32-bit register. */
static uint32_t rd(uint32_t reg) { return *(volatile uint32_t *)(i8.mmio + reg); }

/* Writes a 32-bit register. */
static void wr(uint32_t reg, uint32_t value) { SGL_I810_STORE(i8.mmio + reg, value); }

/* Gives the free bytes of the ring: the card reads from the head, the
 * driver writes at the tail, and 8 bytes stay free. */
static uint32_t ring_space(void) {
  uint32_t head = rd(R_LP_RING + RING_HEAD) & HEAD_ADDR;
  return (head - (i8.tail + 8u)) & (RING_BYTES - 1u);
}

/* Waits until the ring has n free dwords (and one more for the pad).
 * Stops after about one second. */
static void begin(unsigned n) {
  uint32_t start = sgl_dos_ms();
  while (ring_space() < 4u * (n + 1u) && sgl_dos_ms() - start < 1000) {
  }
}

/* Writes one dword to the ring. The caller made space for it with
 * begin(). */
static void put(uint32_t value) {
  SGL_I810_STORE(i8.aperture + i8.ring + i8.tail, value);
  i8.tail = (i8.tail + 4u) & (RING_BYTES - 1u);
}

/* Gives the commands to the card: a NOOP makes the tail a multiple of 8
 * bytes, then the tail register moves. */
static void advance(void) {
  if (i8.tail & 7u) put(0);
  wr(R_LP_RING + RING_TAIL, i8.tail);
}

/* Waits until the card has done all the commands of the ring: a flush,
 * then the head comes to the tail. Stops after about one second. */
static void idle(void) {
  uint32_t start;
  if (!i8.open) return;
  begin(2);
  put(CMD_FLUSH);
  put(0);
  advance();
  start = sgl_dos_ms();
  while ((rd(R_LP_RING + RING_HEAD) & HEAD_ADDR) != i8.tail && sgl_dos_ms() - start < 1000) {
  }
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return i8.origin == GR_ORIGIN_LOWER_LEFT ? (float)i8.height - y : y; }

/* grGlideInit: finds the graphics device, enables its memory space and
 * bus mastering, and maps the registers (region 1, 512 KB). */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t mmio_phys;
  memset(&i8, 0, sizeof i8);
  if (!sgl_pci_find(i810_ids, 0, &i8.pci)) return;
  i8.i830 = i830_of(i8.pci.device);
  i8.aperture_phys = sgl_pci_bar(&i8.pci, 0);
  mmio_phys = sgl_pci_bar(&i8.pci, 1);
  if (!i8.aperture_phys || !mmio_phys) return;
  sgl_pci_write16(&i8.pci, 0x04, (uint16_t)(sgl_pci_read16(&i8.pci, 0x04) | 0x0006));
  i8.mmio = (volatile uint8_t *)sgl_map_physical(mmio_phys, 0x80000ul);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with one TMU, as a Voodoo Graphics, or
 * with two TMUs on the i830 family, as a Voodoo2 (GrHwConfiguration as
 * 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!i8.mmio) return 0;
  hw[0] = 1;
  hw[1] = i8.i830 ? GR_SSTTYPE_VOODOO2 : GR_SSTTYPE_VOODOO;
  hw[2] = 4;
  hw[3] = 2;
  hw[4] = i8.i830 ? 2 : 1;
  return 1;
}

/* grSstSelect: there is one board. */
static void SGL_GLIDE_CALL gr_sst_select(int which) { (void)which; }

/* Gives the VBE mode of 16-bit color for a Glide resolution, and its
 * size in *w and *h, or -1. The back buffer has a pitch of 1024 pixels,
 * thus the width is 1024 or less. */
static int vbe_mode(int resolution, int *w, int *h) {
  switch (resolution) {
    case GR_RESOLUTION_320x200: *w = 320, *h = 200; return 0x10E;
    case GR_RESOLUTION_640x480: *w = 640, *h = 480; return 0x111;
    case GR_RESOLUTION_800x600: *w = 800, *h = 600; return 0x114;
    case GR_RESOLUTION_1024x768: *w = 1024, *h = 768; return 0x117;
    default: return -1;
  }
}

/* grClipWindow: the clip rectangle (the maxima are not in it). */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  i8.clip[0] = (int)minx, i8.clip[1] = (int)miny, i8.clip[2] = (int)maxx, i8.clip[3] = (int)maxy;
}

/* Gives back the GTT and the ring of the BIOS, and frees the memory. */
static void release_memory(void) {
  uint32_t i;
  if (i8.ring_saved) {
    wr(R_LP_RING + RING_LEN, 0);
    wr(R_LP_RING + RING_TAIL, i8.old_ring[RING_TAIL / 4]);
    wr(R_LP_RING + RING_HEAD, i8.old_ring[RING_HEAD / 4]);
    wr(R_LP_RING + RING_START, i8.old_ring[RING_START / 4]);
    wr(R_LP_RING + RING_LEN, i8.old_ring[RING_LEN / 4]);
    i8.ring_saved = 0;
  }
  if (i8.table) {
    wr(R_PGETBL_CTL, i8.old_pgetbl);
    (void)rd(R_PGETBL_CTL);
    sgl_unmap_physical(i8.table);
    i8.table = NULL;
  }
  if (i8.old_pte) {
    /* The i830 family: the old entries go back into the GTT of the BIOS. */
    for (i = 0; i < i8.pte_count; i++) wr(R_PTE_BASE + 4u * (i8.first_pte + i), i8.old_pte[i]);
    (void)rd(R_PTE_BASE + 4u * (i8.first_pte + i8.pte_count - 1u));
    free(i8.old_pte);
    i8.old_pte = NULL;
  }
  if (i8.aperture) sgl_unmap_physical(i8.aperture);
  i8.aperture = NULL;
  sgl_phys_free(&i8.memory_block);
  sgl_phys_free(&i8.table_block);
}

/* Gets the memory of the driver and gives it to the card, as the Linux
 * intel-agp driver does: a block of XMS memory for the buffers, and its
 * pages in the GTT from the offset i8.back. On the i810, the driver
 * makes a copy of the GTT of the BIOS in a second block, and gives the
 * copy to the card. On the i830 family, the GTT of the BIOS (in stolen
 * memory) stays, and the driver keeps the entries that it replaces.
 * Gives 1 on success. */
static int setup_memory(uint32_t bytes) {
  uint32_t i, first = i8.back >> 12, pages = bytes >> 12;
  i8.old_pgetbl = rd(R_PGETBL_CTL);
  if (!(i8.old_pgetbl & 1u)) return 0; /* the BIOS uses no GTT */
  if (!sgl_phys_alloc(bytes, &i8.memory_block) || i8.memory_block.size < bytes) return 0;
  if (i8.i830) {
    i8.old_pte = (uint32_t *)malloc(pages * 4u);
    if (!i8.old_pte) return 0;
    i8.first_pte = first, i8.pte_count = pages;
    for (i = 0; i < pages; i++) i8.old_pte[i] = rd(R_PTE_BASE + 4u * (first + i));
  } else {
    if (!sgl_phys_alloc(GTT_BYTES, &i8.table_block)) return 0;
    i8.table = (volatile uint32_t *)sgl_map_physical(i8.table_block.phys, GTT_BYTES);
    if (!i8.table) return 0;
    for (i = 0; i < GTT_ENTRIES; i++) i8.table[i] = rd(R_PTE_BASE + 4u * i);
    wr(R_PGETBL_CTL, i8.table_block.phys | 1u);
  }
  for (i = 0; i < 4; i++) i8.old_ring[i] = rd(R_LP_RING + 4u * i);
  i8.ring_saved = 1;
  for (i = 0; i < pages; i++) wr(R_PTE_BASE + 4u * (first + i), (i8.memory_block.phys + 4096u * i) | PTE_VALID);
  (void)rd(R_PTE_BASE + 4u * (first + pages - 1u)); /* the writes reach the table */
  return 1;
}

/* Starts the LP ring in the memory of the driver, as the X.Org driver
 * does: tail and head 0, the start, then the length with the valid bit
 * and no head reports. */
static void setup_ring(void) {
  wr(R_LP_RING + RING_LEN, 0);
  wr(R_LP_RING + RING_TAIL, 0);
  wr(R_LP_RING + RING_HEAD, 0);
  wr(R_LP_RING + RING_START, i8.ring);
  wr(R_LP_RING + RING_LEN, (RING_BYTES - 4096u) | RING_VALID);
  i8.tail = 0;
}

/* Writes the drawing rectangle: the full screen, at the origin. */
static void put_drawrect(void) {
  put(GFX_OP_DRAWRECT_INFO);
  put(0); /* the clip of the drawing rectangle on */
  put(0);
  put(((uint32_t)(i8.height - 1) << 16) | (uint32_t)(i8.width - 1));
  put(0);
}

/* Writes the 3D state of the i830 family that does not change while
 * the screen is open, with the values of the Mesa driver (the
 * invariant state of i830_vtbl.c and the first state of i830_state.c):
 * the color and Z buffers, the drawing rectangle, the defaults, the
 * vertex fog, the texture streams of the four maps, no transforms, the
 * raster rules, no stipple, no anti-aliasing, no stencil, no logic
 * operation, no separate alpha blend, and the scissor on. */
static void setup_3d_i830(void) {
  int u;
  begin(64);
  put(I830_BUF_INFO);
  put(BI_COLOR_BACK | PITCH);
  put(i8.back);
  put(I830_BUF_INFO);
  put(BI_DEPTH | PITCH);
  put(i8.zbuffer);
  put(GFX_OP_DESTBUFFER_VARS);
  put(DV_BIAS | DV_PF_565); /* Z, 16-bit fixed */
  put_drawrect();
  put(I830_DFLT_DIFFUSE);
  put(0);
  put(I830_DFLT_SPEC);
  put(0);
  put(I830_DFLT_Z);
  put(0);
  put(I830_FOG_MODE);
  put(FOG_VERTEX);
  put(0);
  put(0);
  for (u = 0; u < 4; u++) put(I830_MAP_TEX_STREAM | TS_UNIT(u));
  for (u = 0; u < 4; u++) {
    put(I830_MAP_COORD_TRANSFORM);
    put(CT_OFF(u));
  }
  put(I830_VERTEX_TRANSFORM);
  put(VT_OFF);
  put(I830_W_STATE);
  put(W_STATE_MAGIC);
  put(0x3F800000u); /* 1.0 */
  put(GFX_OP_COLOR_FACTOR);
  put(0x80808080u);
  put(I830_RASTER_RULES | RR_DEFAULT);
  put(GFX_OP_STIPPLE);
  put(0);
  put(I830_AA | AA_I830);
  put(I830_MODES_4 | M4_DEFAULT);
  put(I830_STENCIL_TEST | ST_DEFAULT);
  put(I830_MODES_5 | M5_DEFAULT);
  put(I830_INDPT_ALPHA_BLEND | IAB_DEFAULT);
  put(I830_CONST_BLEND_COLOR);
  put(0);
  put(GFX_OP_SCISSOR | SC_UPDATE_ENABLE);
  advance();
}

/* Writes the 3D state that does not change while the screen is open,
 * with the values of the Mesa driver: the destination buffer and the Z
 * buffer, the drawing rectangle, the pixelization rule, no stipple, no
 * anti-aliasing, the color factor, the scissor on, and combine stages 1
 * and 2 off. The i830 family has its own state (setup_3d_i830). */
static void setup_3d(void) {
  memset(i8.known, 0, sizeof i8.known);
  if (i8.i830) {
    setup_3d_i830();
    return;
  }
  begin(32);
  put(CMD_OP_DESTBUFFER_INFO);
  put(i8.back | DB_PITCH_2K);
  put(CMD_OP_Z_BUFFER_INFO);
  put(i8.zbuffer | DB_PITCH_2K);
  put(GFX_OP_DESTBUFFER_VARS);
  put(DV_PF_565);
  put_drawrect();
  put(GFX_OP_PV_RULE | PV_DEFAULT);
  put(GFX_OP_STIPPLE);
  put(0);
  put(GFX_OP_ANTIALIAS | AA_DEFAULT);
  put(GFX_OP_COLOR_FACTOR);
  put(0xFFFFFFFFu);
  put(GFX_OP_SCISSOR | SC_UPDATE_ENABLE);
  put(GFX_OP_MAP_COLOR_STAGES | (1u << 20) | MC_UPDATE_ALL | OP_DISABLE);
  put(GFX_OP_MAP_COLOR_STAGES | (2u << 20) | MC_UPDATE_ALL | OP_DISABLE);
  put(GFX_OP_MAP_ALPHA_STAGES | (1u << 20) | MA_UPDATE_ALL | (MA_ARG_CURRENT << MA_ARG1_SHIFT) |
      (MA_ARG_CURRENT << MA_ARG2_SHIFT) | OP_ARG1);
  put(GFX_OP_MAP_ALPHA_STAGES | (2u << 20) | MA_UPDATE_ALL | (MA_ARG_CURRENT << MA_ARG1_SHIFT) |
      (MA_ARG_CURRENT << MA_ARG2_SHIFT) | OP_ARG1);
  advance();
}

/* grSstWinOpen: sets the VBE mode, gets the memory and gives it to the
 * GTT, starts the ring and writes the 3D state. 16-bit color only; the
 * other arguments are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t front_end, buffer, bytes, base;
  int mode, w, h;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!i8.mmio || i8.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 16) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  /* The screen is in the aperture, where the BIOS put it. The memory of
   * the driver starts at the next MB after the memory of the BIOS. */
  i8.front = info.lfb > i8.aperture_phys ? info.lfb - i8.aperture_phys : 0u;
  front_end = i8.front + (uint32_t)info.stride * (uint32_t)h;
  base = sgl_vbe_memory();
  if (base < front_end) base = front_end;
  base = (base + 0xFFFFFu) & ~0xFFFFFu;
  buffer = (PITCH * (uint32_t)h + 0xFFFu) & ~0xFFFu;
  bytes = 2u * buffer + RING_BYTES + TEX_BYTES;
  i8.back = base;
  i8.zbuffer = i8.back + buffer;
  i8.ring = i8.zbuffer + buffer;
  i8.tex_min = i8.ring + RING_BYTES;
  i8.tex_max = i8.tex_min + TEX_BYTES;
  /* The i830 family: TMU 1 has the second half of the texture memory. */
  i8.tex_split = i8.i830 ? i8.tex_min + TEX_BYTES / 2u : i8.tex_max;
  i8.aperture_size = i8.tex_max;
  if (i8.tex_max > 0x4000000ul || !setup_memory(bytes)) {
    release_memory();
    sgl_vbe_text_mode();
    return 0;
  }
  i8.aperture = (volatile uint8_t *)sgl_map_physical(i8.aperture_phys, i8.aperture_size);
  if (!i8.aperture) {
    release_memory();
    sgl_vbe_text_mode();
    return 0;
  }
  i8.width = w, i8.height = h, i8.stride = info.stride, i8.origin = origin;
  i8.clip[0] = 0, i8.clip[1] = 0, i8.clip[2] = w, i8.clip[3] = h;
  i8.depth_func = GR_CMP_LESS;
  i8.depth_mask = 1;
  i8.color_mask = 1;
  i8.dither = 1;
  i8.blend_src = GR_BLEND_ONE, i8.blend_dst = GR_BLEND_ZERO;
  i8.alpha_func = GR_CMP_ALWAYS;
  i8.tmu_combine = TMU_0;
  i8.open = 1;
  setup_ring();
  setup_3d();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* grSstWinClose: waits for the card, gives back the GTT and the ring of
 * the BIOS, sets the text mode again and frees the memory. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!i8.open) return;
  idle();
  release_memory();
  sgl_vbe_text_mode();
  free(i8.shadow);
  i8.shadow = NULL;
  i8.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (i8.mmio) sgl_unmap_physical(i8.mmio);
  memset(&i8, 0, sizeof i8);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Gives the top screen row of the clip window. */
static int clip_top(void) { return i8.origin == GR_ORIGIN_LOWER_LEFT ? i8.height - i8.clip[3] : i8.clip[1]; }

/* Fills the clip window of the buffer at the offset off (pitch 2048)
 * with the 16-bit value value: a COLOR_BLT with a solid pattern, as the
 * X.Org driver fills a rectangle (an XY_COLOR_BLT on the i830 family). */
static void fill(uint32_t off, uint16_t value) {
  int w = i8.clip[2] - i8.clip[0], h = i8.clip[3] - i8.clip[1];
  uint32_t top = (uint32_t)clip_top();
  if (w <= 0 || h <= 0) return;
  begin(8);
  put(CMD_FLUSH);
  put(0);
  if (i8.i830) {
    /* An XY_COLOR_BLT, as the Mesa driver clears a buffer. */
    put(XY_COLOR_BLT);
    put(BR13_565 | (ROP_PAT_COPY << 16) | PITCH);
    put((top << 16) | (uint32_t)i8.clip[0]);
    put(((top + (uint32_t)h) << 16) | (uint32_t)i8.clip[2]);
    put(off);
    put(value);
    advance();
    return;
  }
  put(BR00_COLOR_BLT);
  put(BR13_SOLID_PATTERN | (ROP_PAT_COPY << 16) | PITCH);
  put(((uint32_t)h << 16) | (uint32_t)(w * 2));
  put(off + (uint32_t)clip_top() * PITCH + (uint32_t)i8.clip[0] * 2u);
  put(value);
  put(0);
  advance();
}

/* Converts a Glide color (0xAARRGGBB) to a 5:6:5 pixel. */
static uint16_t pixel565(unsigned long c) {
  return (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
}

/* grBufferClear: fills the clip window of the back buffer with color,
 * and of the Z buffer with depth when the depth writes are on. */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  (void)alpha;
  if (!i8.open) return;
  if (i8.color_mask) fill(i8.back, pixel565(color));
  if (i8.depth && i8.depth_mask) fill(i8.zbuffer, (uint16_t)(depth & 0xFFFFu));
}

/* Waits for the start of the vertical retrace (bit 3 of port 3DAh).
 * Stops after 100 ms. */
static void retrace(void) {
  uint32_t start = sgl_dos_ms();
  while ((inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
  while (!(inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
}

/* grBufferSwap: copies the back buffer to the screen with a SRC_COPY_BLT
 * (an XY_SRC_COPY_BLT on the i830 family; the destination pitch is the
 * pitch of the VBE mode). With interval 1
 * or more, the copy starts at the vertical retrace. */
static void SGL_GLIDE_CALL gr_buffer_swap(int interval) {
  if (!i8.open) return;
  idle();
  if (interval > 0) retrace();
  begin(10);
  if (i8.i830) {
    /* An XY_SRC_COPY_BLT, as the Mesa driver copies a buffer. */
    put(XY_SRC_COPY_BLT);
    put(BR13_565 | (ROP_SRC_COPY << 16) | (uint32_t)i8.stride);
    put(0);
    put(((uint32_t)i8.height << 16) | (uint32_t)i8.width);
    put(i8.front);
    put(0);
    put(PITCH);
    put(i8.back);
    put(CMD_FLUSH);
    put(0);
    advance();
    return;
  }
  put(BR00_SRC_COPY_BLT);
  put((ROP_SRC_COPY << 16) | (uint32_t)i8.stride);
  put(((uint32_t)i8.height << 16) | (uint32_t)(i8.width * 2));
  put(i8.front);
  put(PITCH);
  put(i8.back);
  put(CMD_FLUSH);
  put(0);
  advance();
}

/* Gives the fog visibility of a vertex (255 is no fog) from the Glide
 * fog table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= i8.fog_w[0]) return 255.0f - i8.fog_table[0];
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < i8.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 255.0f - i8.fog_table[GR_FOG_TABLE_SIZE - 1];
  f = (w - i8.fog_w[i - 1]) / (i8.fog_w[i] - i8.fog_w[i - 1]);
  return 255.0f - ((float)i8.fog_table[i - 1] + f * ((float)i8.fog_table[i] - (float)i8.fog_table[i - 1]));
}

/* Gives v limited to lo to hi. */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Gives a color channel (0 to 255) as an 8-bit value. */
static uint32_t byte(float v) { return (uint32_t)lrintf(clampf(v, 0.0f, 255.0f)); }

/* Gives the 32 bits of the IEEE single float f. */
static uint32_t float_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof u);
  return u;
}

/* The Glide blend factors as the blend codes of the card (SDM_SRC_ and
 * SDM_DST_), for the source and for the destination. The screen has no
 * alpha: the destination alpha is 1. Glide factor 2 is the destination
 * color for the source, and the source color for the destination. */
static const uint8_t blend_src_code[8] = {1, 5, 9, 2, 2, 6, 10, 1};
static const uint8_t blend_dst_code[8] = {1, 5, 3, 2, 2, 6, 4, 1};

/* Writes the state word slot with the n words in v when it changes. The
 * caller made space for the words. */
static void state(int slot, const uint32_t *v, int n) {
  int i;
  if (i8.known[slot] && !memcmp(i8.last[slot], v, (size_t)n * 4u)) return;
  for (i = 0; i < n; i++) put(v[i]);
  memcpy(i8.last[slot], v, (size_t)n * 4u);
  i8.known[slot] = 1;
}

/* Writes the state word slot with the one word v when it changes. */
static void state1(int slot, uint32_t v) { state(slot, &v, 1); }

/* Gives the color stage 0 for the color combine of glide.c: the vertex
 * color, the texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or the mix by the texture alpha (GL_DECAL), as the
 * Mesa driver sets the stages. */
static uint32_t color_stage(int textured) {
  uint32_t op = OP_ARG1, arg1 = MC_ARG_ITERATED, arg2 = MC_ARG_ONE;
  if (textured) switch (i8.color_combine) {
      case COMBINE_MODULATE: op = OP_MODULATE, arg1 = MC_ARG_TEX0, arg2 = MC_ARG_ITERATED; break;
      case COMBINE_DECAL: op = OP_BLEND_TEX0_ALPHA, arg1 = MC_ARG_TEX0, arg2 = MC_ARG_ITERATED; break;
      default: arg1 = MC_ARG_TEX0; break;
    }
  return GFX_OP_MAP_COLOR_STAGES | MC_UPDATE_ALL | (arg1 << MC_ARG1_SHIFT) | (arg2 << MC_ARG2_SHIFT) | op;
}

/* Gives the alpha stage 0: the vertex alpha, the texture alpha, or the
 * product. GL_DECAL keeps the vertex alpha. */
static uint32_t alpha_stage(int textured) {
  uint32_t op = OP_ARG1, arg1 = MA_ARG_ITERATED, arg2 = MA_ARG_CURRENT;
  int mode = textured && i8.color_combine != COMBINE_DECAL ? i8.alpha_mode : ALPHA_VERTEX;
  if (mode == ALPHA_TEXTURE) arg1 = MA_ARG_TEX0;
  if (mode == ALPHA_PRODUCT) op = OP_MODULATE, arg1 = MA_ARG_TEX0, arg2 = MA_ARG_ITERATED;
  return GFX_OP_MAP_ALPHA_STAGES | MA_UPDATE_ALL | (arg1 << MA_ARG1_SHIFT) | (arg2 << MA_ARG2_SHIFT) | op;
}

static int pitch_log(int wlog);

/* Gives 1 when the blend is on (not ONE, ZERO). */
static int blending(void) { return !(i8.blend_src == GR_BLEND_ONE && i8.blend_dst == GR_BLEND_ZERO); }

/* Gives the scissor of the clip window: the top-left and bottom-right
 * pixels (inclusive) in the words 1 and 2 of v, after the command. */
static void scissor_words(uint32_t *v) {
  int top = clip_top(), bottom = top + (i8.clip[3] - i8.clip[1]) - 1;
  v[0] = GFX_OP_SCISSOR_INFO;
  v[1] = ((uint32_t)top << 16) | (uint32_t)i8.clip[0];
  v[2] = ((uint32_t)bottom << 16) | (uint32_t)(i8.clip[2] - 1);
}

/* Writes the changed state of a triangle on the i810: the enables, the
 * Z compare, the blend, the alpha test, the fog color, the combine
 * stages, the scissor and the texture of TMU 0. Needs at most 26 dwords
 * of ring space. */
static void triangle_state_i810(int textured) {
  int blend = blending();
  uint32_t b1 = GFX_OP_BOOL_1 | B1_UPDATE_ALL | B1_ALPHA_SETUP;
  uint32_t b2 = GFX_OP_BOOL_2 | B2_UPDATE_ALL | B2_MAP_CACHE;
  uint32_t scissor[3];
  if (i8.fog) b1 |= B1_FOG;
  if (i8.alpha_func != GR_CMP_ALWAYS) b1 |= B1_ALPHA_TEST;
  if (blend) b1 |= B1_BLEND;
  if (i8.depth) b1 |= B1_Z_TEST;
  if (i8.dither) b2 |= B2_RGB_DITHER;
  if (i8.color_mask) b2 |= B2_FB_WRITE;
  if (i8.depth && i8.depth_mask) b2 |= B2_ZB_WRITE;
  if (i8.tex_flush) {
    put(CMD_FLUSH); /* new texels: flush the map cache */
    i8.tex_flush = 0;
  }
  state1(S_B1, b1);
  state1(S_B2, b2);
  state1(S_LCS, GFX_OP_LINEWIDTH_CULL_SHADE_MODE | LCS_UPDATE_ALL |
                    ((uint32_t)((i8.depth ? i8.depth_func : GR_CMP_ALWAYS) & 7) + 1u) << LCS_Z_SHIFT |
                    LCS_LINEWIDTH_1 | LCS_CULL_DISABLE);
  state1(S_SDM, GFX_OP_SRC_DEST_MONO | SDM_UPDATE_ALL |
                    ((uint32_t)(blend ? blend_src_code[i8.blend_src & 7] : 2u) << SDM_SRC_SHIFT) |
                    (uint32_t)(blend ? blend_dst_code[i8.blend_dst & 7] : 1u));
  state1(S_ZA, GFX_OP_ZBIAS_ALPHAFUNC | ZA_UPDATE_ALL | (((uint32_t)(i8.alpha_func & 7) + 1u) << ZA_ALPHA_SHIFT) |
                   ((uint32_t)i8.alpha_ref & 0xFCu));
  state1(S_FOG, GFX_OP_FOG_COLOR | (i8.fog_color & ~FOG_RESERVED));
  state1(S_MC0, color_stage(textured));
  state1(S_MA0, alpha_stage(textured));
  state1(S_MT, GFX_OP_MAP_TEXELS | MT_UPDATE_ALL | MT_TEXEL1_DEFAULT | (textured ? MT_TEXEL0_ENABLE : 0u));
  scissor_words(scissor);
  state(S_SCISSOR, scissor, 3);
  if (textured) {
    const tex_unit *t = &i8.tex[0];
    uint32_t info[4];
    uint32_t mip = t->mip_mode == GR_MIPMAP_NEAREST ? MF_MIP_NEAREST : 0u;
    if (mip && t->levels < 2) mip = 0;
    info[0] = GFX_OP_MAP_INFO;
    info[1] = MI1_FMT_16BPP | (t->alpha ? MI1_PF_ARGB4444 : MI1_PF_RGB565) | (uint32_t)(pitch_log(t->wlog) - 3);
    info[2] = MI2_LOG2 | ((uint32_t)t->hlog << 16) | (uint32_t)t->wlog;
    info[3] = t->addr;
    state(S_MAP_INFO, info, 4);
    state1(S_MLL, GFX_OP_MAP_LOD_LIMITS | MLL_UPDATE_ALL | (mip ? (uint32_t)(t->levels - 1) : 0u));
    state1(S_MLC, GFX_OP_MAP_LOD_CTL | MLC_DEFAULT);
    state1(S_MCS, GFX_OP_MAP_COORD_SETS | MCS_UPDATE_ALL | (t->clamp_s ? MCS_U_CLAMP : 0u) |
                      (t->clamp_t ? MCS_V_CLAMP : 0u));
    state1(S_MF, GFX_OP_MAP_FILTER | MF_UPDATE_ALL | mip | (t->mag_linear ? MF_MAG_LINEAR : 0u) |
                     (t->min_linear ? MF_MIN_LINEAR : 0u));
  }
}

/* Gives the words of a texture blend argument of the i830 family: the
 * stage, the pipe (BARG_COLOR or BARG_ALPHA), the argument (BARG_0,
 * BARG_1 or BARG_2) and the source. */
static uint32_t blend_arg(int stage, uint32_t pipe, uint32_t arg, uint32_t source) {
  return I830_MAP_BLEND_ARG(stage) | pipe | arg | source;
}

/* Fills v with the texture blend stage stage of the i830 family, as
 * i830SetTexEnvCombine of the Mesa driver makes it: the color
 * operation, the alpha operation, then the arguments. Arguments of 0
 * are not used. On the last stage, the color operation has BOP_LAST.
 * Gives the number of words. */
static int blend_stage(uint32_t *v, int stage, int last, uint32_t cop, const uint32_t *carg, uint32_t aop,
                       const uint32_t *aarg) {
  static const uint32_t order[3] = {BARG_1, BARG_2, BARG_0};
  int n = 0, i;
  v[n++] = I830_MAP_BLEND_OP(stage) | BOP_COLOR | cop | (last ? BOP_LAST : 0u);
  v[n++] = I830_MAP_BLEND_OP(stage) | BOP_ALPHA | aop;
  for (i = 0; i < 3; i++)
    if (carg[i]) v[n++] = blend_arg(stage, BARG_COLOR, order[i], carg[i]);
  for (i = 0; i < 2; i++)
    if (aarg[i]) v[n++] = blend_arg(stage, BARG_ALPHA, order[i], aarg[i]);
  return n;
}

/* Writes the texture blend stages of the i830 family for the maps in
 * maps (TMU_0 and TMU_1): stage 0 gives the texture (one map, or the
 * product of the two), and stage 1 combines it with the vertex color
 * as the color combine and the alpha combine of glide.c ask. With no
 * map, stage 0 gives the vertex color. */
static void blend_stages(int maps) {
  uint32_t v[S_WORDS], carg[3] = {0, 0, 0}, aarg[2] = {0, 0}, cop = BOP_ARG1, aop = BOP_ARG1;
  int n, mode;
  if (!maps) {
    carg[0] = aarg[0] = BARG_DIFFUSE;
    n = blend_stage(v, 0, 1, cop, carg, aop, aarg);
    state(S_STAGE0, v, n);
    return;
  }
  carg[0] = aarg[0] = BARG_TEXEL(maps == TMU_1 ? 1 : 0);
  if (maps == (TMU_0 | TMU_1)) {
    cop = aop = BOP_MODULATE;
    carg[1] = aarg[1] = BARG_TEXEL(1);
  }
  n = blend_stage(v, 0, 0, cop, carg, aop, aarg);
  state(S_STAGE0, v, n);
  /* Stage 1: CURRENT is the texture. */
  carg[0] = BARG_CURRENT, carg[1] = carg[2] = 0, cop = BOP_ARG1;
  if (i8.color_combine == COMBINE_MODULATE) cop = BOP_MODULATE, carg[1] = BARG_DIFFUSE;
  if (i8.color_combine == COMBINE_DECAL) /* CURRENT x its alpha + DIFFUSE x (1 - its alpha) */
    cop = BOP_BLEND, carg[1] = BARG_DIFFUSE, carg[2] = BARG_CURRENT | BARG_REPLICATE_ALPHA;
  mode = i8.color_combine != COMBINE_DECAL ? i8.alpha_mode : ALPHA_VERTEX;
  aarg[0] = mode == ALPHA_VERTEX ? BARG_DIFFUSE : BARG_CURRENT, aarg[1] = 0, aop = BOP_ARG1;
  if (mode == ALPHA_PRODUCT) aop = BOP_MODULATE, aarg[1] = BARG_DIFFUSE;
  n = blend_stage(v, 1, 1, cop, carg, aop, aarg);
  state(S_STAGE1, v, n);
}

/* Writes the state of the map of TMU u of the i830 family, as
 * i830_update_tex_unit of the Mesa driver: the LOAD_STATE_IMMEDIATE_2
 * of the map (the address, the size and the format, the pitch, the
 * filters and the LOD limit, the border color), the coordinate set
 * (normalized, with wrap or clamp), and no cube map. */
static void map_state(int u) {
  const tex_unit *t = &i8.tex[u];
  uint32_t v[8], max_lod = 0;
  int mip = t->mip_mode == GR_MIPMAP_NEAREST && t->levels > 1;
  if (mip) max_lod = i8.i830 == 2 ? (uint32_t)(t->levels - 1) * 4u << TM3_MIN_MIP_SHIFT_855
                                  : (uint32_t)(t->levels - 1) << TM3_MIN_MIP_SHIFT_830;
  v[0] = I830_LOAD_STATE_IMMEDIATE_2 | LSI_MAP(u) | 4u;
  v[1] = t->addr;
  v[2] = ((((uint32_t)1 << t->hlog) - 1u) << TM1_HEIGHT_SHIFT) | ((((uint32_t)1 << t->wlog) - 1u) << TM1_WIDTH_SHIFT) |
         (t->alpha ? TM1_ARGB4444 : TM1_RGB565);
  v[3] = ((((uint32_t)1 << pitch_log(t->wlog)) / 4u - 1u) << TM2_PITCH_SHIFT) | TM2_CUBE_FACES |
         (i8.i830 == 2 ? TM2_LOD_PRECLAMP : 0u);
  v[4] = (mip ? TM3_MIP_NEAREST : 0u) | (t->mag_linear ? TM3_MAG_LINEAR : 0u) | (t->min_linear ? TM3_MIN_LINEAR : 0u) |
         max_lod;
  v[5] = 0; /* the border color */
  v[6] = I830_MAP_COORD_SET | ((uint32_t)u << 16) | MCS_I830 | (t->clamp_t ? MODE_CLAMP << MCS_V_SHIFT : 0u) |
         (t->clamp_s ? MODE_CLAMP : 0u);
  v[7] = I830_MAP_CUBE | ((uint32_t)u << 16);
  state(u ? S_MAP1 : S_MAP0, v, 8);
}

/* Writes the changed state of a triangle on the i830 family, with the
 * values of the Mesa driver: the enables, the blend, the alpha test,
 * the Z compare, the fog color, the vertex format, the coordinate
 * binds, the blend stages, the scissor and the maps in maps. Needs at
 * most 48 dwords of ring space. */
static void triangle_state_i830(int maps) {
  int blend = blending(), count = 0, u;
  uint32_t v[3], bind = 0;
  if (i8.tex_flush) {
    put(CMD_FLUSH); /* new texels: flush the map cache */
    put(0);
    i8.tex_flush = 0;
  }
  state1(S_E1, I830_ENABLES_1 | E1_DEFAULT | (i8.fog ? E1_FOG : E1_FOG_OFF) |
                   (i8.alpha_func != GR_CMP_ALWAYS ? E1_ALPHA_TEST : E1_ALPHA_TEST_OFF) |
                   (blend ? E1_BLEND : E1_BLEND_OFF) | (i8.depth ? E1_DEPTH_TEST : E1_DEPTH_TEST_OFF));
  state1(S_E2, I830_ENABLES_2 | E2_DEFAULT | (i8.dither ? E2_DITHER : E2_DITHER_OFF) |
                   (i8.color_mask ? E2_COLOR_WRITE : E2_COLOR_WRITE_OFF) |
                   (i8.depth && i8.depth_mask ? E2_DEPTH_WRITE : E2_DEPTH_WRITE_OFF));
  state1(S_M1, I830_MODES_1 | M1_BLEND | ((uint32_t)(blend ? blend_src_code[i8.blend_src & 7] : 2u) << M1_SRC_SHIFT) |
                   (uint32_t)(blend ? blend_dst_code[i8.blend_dst & 7] : 1u));
  /* The compare codes of the family are the Glide codes plus 1, and 8
   * (always) is 0. */
  state1(S_M2, I830_MODES_2 | M2_ALPHA | (((uint32_t)(i8.alpha_func + 1) & 7u) << M2_FUNC_SHIFT) |
                   ((uint32_t)i8.alpha_ref & 0xFFu));
  state1(S_M3, I830_MODES_3 | M3_DEFAULT | (((uint32_t)(i8.depth_func + 1) & 7u) << M3_FUNC_SHIFT));
  state1(S_FOG_I830, GFX_OP_FOG_COLOR | (i8.fog_color & ~FOG_RESERVED));
  /* Each map in maps has a coordinate set in the vertex, in order. */
  for (u = 0; u < 2; u++)
    if (maps & (1 << u)) bind |= (uint32_t)(8 + count++) << (4 * u);
  state1(S_VFT0, I830_VFT0 | VFT0_XYZW | VFT0_DIFFUSE_SPEC | ((uint32_t)count << VFT0_TEX_SHIFT));
  state1(S_VFT1, I830_VFT1); /* 2D coordinates */
  v[0] = I830_MAP_COORD_SETBIND, v[1] = bind;
  state(S_BIND, v, 2);
  blend_stages(maps);
  scissor_words(v);
  state(S_SCISSOR_I830, v, 3);
  for (u = 0; u < 2; u++)
    if (maps & (1 << u)) map_state(u);
}

/* Gives the maps that a triangle uses: TMU_0 on the i810 when TMU 0 has
 * a texture, or on the i830 family the maps of the texture combine
 * that have a texture. 0 is the vertex color. */
static int triangle_maps(void) {
  int on = (i8.tex[0].on ? TMU_0 : 0) | (i8.tex[1].on ? TMU_1 : 0);
  if (i8.color_combine == COMBINE_COLOR) return 0;
  if (!i8.i830) return on & TMU_0;
  return (i8.tmu_combine & on) == i8.tmu_combine ? i8.tmu_combine : 0;
}

/* grDrawTriangle: writes the changed state, then a GFX_OP_PRIMITIVE
 * command (PRIM3D_INLINE on the i830 family: the same command) with the
 * three vertices: X, Y, Z (0 to 1), 1/W, the color (A R G B), the
 * specular color with the fog visibility in its alpha, and U and V of
 * each map (0 to 1 across the texture; the card divides by 1/W
 * itself). The X and Y offsets of -0.5 on the i810 are the offsets of
 * the Mesa driver; the i830 family has the pixel bias of 0.5 in the
 * destination state. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int i, u, maps, size;
  float offset = i8.i830 ? 0.0f : 0.5f;
  if (!i8.open || (i8.depth && i8.depth_func == GR_CMP_NEVER) || i8.alpha_func == GR_CMP_NEVER) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -2048.0f && x < 2048.0f && y > -2048.0f && y < 2048.0f)) return;
  }
  maps = triangle_maps();
  size = 6 + 2 * ((maps & 1) + (maps >> 1));
  begin(64 + 2 + 3 * 10);
  if (i8.i830) {
    triangle_state_i830(maps);
  } else {
    triangle_state_i810(maps != 0);
    put(GFX_OP_VERTEX_FMT | VF_SPEC_FOG | VF_RGBA | VF_XYZW | (maps ? VF_TEX1 : 0u));
  }
  put(GFX_OP_PRIMITIVE | PR_TRIANGLES | (uint32_t)(3 * size - 1));
  for (i = 0; i < 3; i++) {
    const sgl_gr_vertex *v = g[i];
    uint32_t vis = i8.fog ? byte(fog_visibility(v->oow)) : 255u;
    float w = v->oow > 0.0f ? v->oow : 1e-6f;
    put(float_bits(v->x - offset));
    put(float_bits(screen_y(v->y) - offset));
    put(float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65535.0f));
    put(float_bits(w));
    put((byte(v->a) << 24) | (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b));
    put(vis << 24);
    for (u = 0; u < 2; u++)
      if (maps & (1 << u)) {
        put(float_bits(v->tmu[u].sow / w * i8.tex[u].ss));
        put(float_bits(v->tmu[u].tow / w * i8.tex[u].ts));
      }
  }
  advance();
}

/* Draws the quad q[0..3] as two triangles. */
static void quad(const sgl_gr_vertex *q) {
  gr_draw_triangle(&q[0], &q[1], &q[2]);
  gr_draw_triangle(&q[0], &q[2], &q[3]);
}

/* grDrawLine: a line of one pixel, as a thin quad. */
static void SGL_GLIDE_CALL gr_draw_line(const sgl_gr_vertex *a, const sgl_gr_vertex *b) {
  sgl_gr_vertex q[4];
  float dx = b->x - a->x, dy = b->y - a->y, ox = 0.0f, oy = 0.0f;
  if (fabsf(dx) >= fabsf(dy))
    oy = 0.5f;
  else
    ox = 0.5f;
  q[0] = *a, q[1] = *b, q[2] = *b, q[3] = *a;
  q[0].x -= ox, q[0].y -= oy, q[1].x -= ox, q[1].y -= oy;
  q[2].x += ox, q[2].y += oy, q[3].x += ox, q[3].y += oy;
  quad(q);
}

/* grDrawPoint: a point of one pixel, as a square. */
static void SGL_GLIDE_CALL gr_draw_point(const sgl_gr_vertex *a) {
  sgl_gr_vertex q[4];
  q[0] = q[1] = q[2] = q[3] = *a;
  q[0].x -= 0.5f, q[0].y -= 0.5f, q[1].x += 0.5f, q[1].y -= 0.5f;
  q[2].x += 0.5f, q[2].y += 0.5f, q[3].x -= 0.5f, q[3].y += 0.5f;
  quad(q);
}

/* grDepthBufferMode: the Z buffer on or off. */
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { i8.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. The compare codes of the card
 * are the Glide codes plus 1. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { i8.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { i8.depth_mask = on != 0; }

/* grColorMask: the color writes on or off (the screen has no alpha). */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  i8.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or GL_DECAL. */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    i8.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_BLEND)
    i8.color_combine = COMBINE_DECAL;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    i8.color_combine = COMBINE_MODULATE;
  else
    i8.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the alpha is the vertex alpha (LOCAL), the texture
 * alpha (SCALE_OTHER by ONE), or the texture alpha times the vertex
 * alpha (SCALE_OTHER by LOCAL). */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  if (func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    i8.alpha_mode = ALPHA_VERTEX;
  else if (factor == GR_COMBINE_FACTOR_LOCAL)
    i8.alpha_mode = ALPHA_PRODUCT;
  else
    i8.alpha_mode = ALPHA_TEXTURE;
}

/* grTexCombine: the combine of TMU 0 selects the maps of the i830
 * family, as glide.c sets it: its texture (LOCAL), the texture of TMU 1
 * (SCALE_OTHER by ONE), or the product of the two (SCALE_OTHER by
 * LOCAL). The i810 uses TMU 0 only. */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)alpha_func, (void)alpha_factor, (void)rgb_invert, (void)alpha_invert;
  if (tmu != GR_TMU0) return;
  if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_LOCAL)
    i8.tmu_combine = TMU_0 | TMU_1;
  else if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_ONE)
    i8.tmu_combine = TMU_1;
  else
    i8.tmu_combine = TMU_0;
}

/* grAlphaBlendFunction: the blend factors of the color. */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  i8.blend_src = rgb_src, i8.blend_dst = rgb_dst;
}

/* grAlphaTestFunction: the alpha test compare. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { i8.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha test reference (0 to 255). The
 * card uses the high 6 bits. */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { i8.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { i8.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB). */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) { i8.fog_color = (uint32_t)color & 0xFFFFFFu; }

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    i8.fog_table[i] = table[i];
    i8.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: the dither of the 16-bit color on or off. */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { i8.dither = mode != GR_DITHER_DISABLE; }

/* grTexMinAddress: the textures start after the ring buffer. On the
 * i830 family, TMU 1 has the second half of the texture memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) { return tmu == GR_TMU1 ? i8.tex_split : i8.tex_min; }

/* grTexMaxAddress: the end of the texture memory of a TMU. */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) { return tmu == GR_TMU1 ? i8.tex_max : i8.tex_split; }

/* Gives the TMU (0 or 1) of a Glide TMU number. */
static int tmu_index(int tmu) { return tmu == GR_TMU1 && i8.i830 ? 1 : 0; }

/* Gives the log2 of the width and of the height of the largest level
 * of a texture in *wlog and *hlog, and the number of levels. */
static int tex_size(const sgl_gr_texinfo *info, int *wlog, int *hlog) {
  int large = 8 - info->large_lod, aspect = info->aspect - GR_ASPECT_1x1;
  *wlog = aspect > 0 ? large - aspect : large;
  *hlog = aspect < 0 ? large + aspect : large;
  if (*wlog < 0) *wlog = 0;
  if (*hlog < 0) *hlog = 0;
  return info->small_lod - info->large_lod + 1;
}

/* Gives the log2 of the pitch of a texture: the smallest power of 2 of
 * 32 bytes or more that holds a row of the largest level, as the Mesa
 * driver selects it. The i830 family needs 64 bytes or more (the pitch
 * alignment of a linear surface). */
static int pitch_log(int wlog) {
  int log = wlog + 1, min = i8.i830 ? 6 : 5; /* 16 bits for each texel */
  return log < min ? min : log;
}

/* Gives the rows of level i of a texture with 2^hlog rows. On the
 * i830 family, each level has an even number of rows
 * (i915_miptree_layout_2d of the Mesa driver). */
static int level_rows(int hlog, int i) {
  int rows = 1 << (hlog - i > 0 ? hlog - i : 0);
  return i8.i830 && rows < 2 ? 2 : rows;
}

/* grTexTextureMemRequired: all the levels at the pitch of the largest
 * level, one below the other (the layout of the Mesa driver), in units
 * of 64 bytes. */
static unsigned long SGL_GLIDE_CALL gr_tex_texture_mem_required(unsigned long even_odd, sgl_gr_texinfo *info) {
  int wlog, hlog, levels = tex_size(info, &wlog, &hlog), i;
  unsigned long rows = 0;
  (void)even_odd;
  for (i = 0; i < levels; i++) rows += (unsigned long)level_rows(hlog, i);
  return ((rows << pitch_log(wlog)) + 63ul) & ~63ul;
}

/* grTexDownloadMipMap: writes the levels through the aperture, each row
 * at the pitch of the largest level. RGB 565 and ARGB 4444 are formats
 * of the card. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int wlog, hlog, levels = tex_size(info, &wlog, &hlog), pitch = 1 << pitch_log(wlog), i, x, y;
  volatile uint8_t *dst;
  (void)even_odd;
  if (!i8.open || start < gr_tex_min_address(tmu) || start + gr_tex_texture_mem_required(0, info) > gr_tex_max_address(tmu))
    return;
  idle();
  dst = i8.aperture + start;
  for (i = 0; i < levels; i++) {
    int w = 1 << (wlog - i > 0 ? wlog - i : 0), h = 1 << (hlog - i > 0 ? hlog - i : 0);
    for (y = 0; y < h; y++, dst += pitch, src += w)
      for (x = 0; x < w; x++) ((volatile uint16_t *)dst)[x] = src[x];
    dst += (size_t)(level_rows(hlog, i) - h) * (size_t)pitch; /* the padding row of the i830 family */
  }
  i8.tex_flush = 1;
}

/* grTexSource: the texture of a TMU. */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  tex_unit *t = &i8.tex[tmu_index(tmu)];
  int wlog, hlog;
  (void)even_odd;
  t->levels = tex_size(info, &wlog, &hlog);
  t->on = 1;
  t->wlog = wlog, t->hlog = hlog;
  /* In Glide, 256 is the long side of the texture (2^(8 - large_lod)
   * texels). U and V go from 0 to 1 across the texture. */
  t->ss = (float)(1 << (8 - info->large_lod)) / ((float)(1 << wlog) * 256.0f);
  t->ts = (float)(1 << (8 - info->large_lod)) / ((float)(1 << hlog) * 256.0f);
  t->alpha = info->format == GR_TEXFMT_ARGB_4444;
  t->addr = (uint32_t)start;
}

/* grTexFilterMode: the bilinear filter for the minification and for the
 * magnification. */
static void SGL_GLIDE_CALL gr_tex_filter_mode(int tmu, int min, int mag) {
  tex_unit *t = &i8.tex[tmu_index(tmu)];
  t->min_linear = min == GR_TEXTUREFILTER_BILINEAR;
  t->mag_linear = mag == GR_TEXTUREFILTER_BILINEAR;
}

/* grTexClampMode: wrap or clamp, for s (U) and for t (V). */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  tex_unit *u = &i8.tex[tmu_index(tmu)];
  u->clamp_s = s == GR_TEXTURECLAMP_CLAMP;
  u->clamp_t = t == GR_TEXTURECLAMP_CLAMP;
}

/* grTexMipMapMode: no mipmaps, or the nearest level. */
static void SGL_GLIDE_CALL gr_tex_mip_map_mode(int tmu, int mode, int lod_blend) {
  (void)lod_blend;
  i8.tex[tmu_index(tmu)].mip_mode = mode;
}

/* Gives the address of the row row of the buffer of a lock: the screen
 * (at the pitch of the VBE mode), or the back buffer or the Z buffer
 * (pitch 2048). */
static volatile uint16_t *lock_row(int buffer, int row) {
  if (buffer == GR_BUFFER_BACKBUFFER) return (volatile uint16_t *)(i8.aperture + i8.back + (uint32_t)row * PITCH);
  if (buffer == GR_BUFFER_AUXBUFFER) return (volatile uint16_t *)(i8.aperture + i8.zbuffer + (uint32_t)row * PITCH);
  return (volatile uint16_t *)(i8.aperture + i8.front + (uint32_t)row * (uint32_t)i8.stride);
}

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values of 16 bits), rows in the order of origin. A write
 * lock copies the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int x, y;
  (void)type, (void)pixel_pipeline;
  if (!i8.open) return 0;
  if (!i8.shadow) i8.shadow = (uint16_t *)malloc((size_t)i8.width * (size_t)i8.height * 2u);
  if (!i8.shadow) return 0;
  idle();
  i8.lock_origin = origin;
  for (y = 0; y < i8.height; y++) {
    const volatile uint16_t *p = lock_row(buffer, origin == GR_ORIGIN_LOWER_LEFT ? i8.height - 1 - y : y);
    uint16_t *q = i8.shadow + (long)y * i8.width;
    for (x = 0; x < i8.width; x++) q[x] = p[x];
  }
  info->ptr = i8.shadow;
  info->stride = (unsigned long)i8.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int x, y;
  if (!i8.open || !i8.shadow || type != GR_LFB_WRITE_ONLY) return 1;
  for (y = 0; y < i8.height; y++) {
    volatile uint16_t *p = lock_row(buffer, i8.lock_origin == GR_ORIGIN_LOWER_LEFT ? i8.height - 1 - y : y);
    const uint16_t *q = i8.shadow + (long)y * i8.width;
    for (x = 0; x < i8.width; x++) p[x] = q[x];
  }
  return 1;
}

/* Fills api with the i810 driver, which also drives the i830 family
 * (see softgl_glide.h). */
int sgl_glide_i810(sgl_glide_api *api) {
  memset(api, 0, sizeof *api);
  api->GlideInit = gr_glide_init;
  api->GlideShutdown = gr_glide_shutdown;
  api->SstQueryHardware = gr_sst_query_hardware;
  api->SstSelect = gr_sst_select;
  api->SstWinOpen = gr_sst_win_open;
  api->SstWinClose = gr_sst_win_close;
  api->SstIdle = gr_sst_idle;
  api->BufferClear = gr_buffer_clear;
  api->BufferSwap = gr_buffer_swap;
  api->DrawTriangle = gr_draw_triangle;
  api->DrawLine = gr_draw_line;
  api->DrawPoint = gr_draw_point;
  api->DepthBufferMode = gr_depth_buffer_mode;
  api->DepthBufferFunction = gr_depth_buffer_function;
  api->DepthMask = gr_depth_mask;
  api->ColorMask = gr_color_mask;
  api->ColorCombine = gr_color_combine;
  api->AlphaCombine = gr_alpha_combine;
  api->TexCombine = gr_tex_combine;
  api->AlphaBlendFunction = gr_alpha_blend_function;
  api->AlphaTestFunction = gr_alpha_test_function;
  api->AlphaTestReferenceValue = gr_alpha_test_reference_value;
  api->FogMode = gr_fog_mode;
  api->FogColorValue = gr_fog_color_value;
  api->FogTable = gr_fog_table;
  api->ClipWindow = gr_clip_window;
  api->CullMode = gr_cull_mode;
  api->DitherMode = gr_dither_mode;
  api->TexMinAddress = gr_tex_min_address;
  api->TexMaxAddress = gr_tex_max_address;
  api->TexTextureMemRequired = gr_tex_texture_mem_required;
  api->TexDownloadMipMap = gr_tex_download_mip_map;
  api->TexSource = gr_tex_source;
  api->TexFilterMode = gr_tex_filter_mode;
  api->TexClampMode = gr_tex_clamp_mode;
  api->TexMipMapMode = gr_tex_mip_map_mode;
  api->LfbLock = gr_lfb_lock;
  api->LfbUnlock = gr_lfb_unlock;
  api->limits = 0;
  return 1;
}

#endif
