/* glide_radeon.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine of an ATI Radeon card of the R100 or R200 family, for 32-bit
 * DOS. sgl_glide_radeon fills an sgl_glide_api, and the Glide back end
 * (glide.c) uses it as it uses a Voodoo.
 *
 * The cards are the R100 family (the Radeon, the Radeon 7000/VE, the
 * Radeon 7500, the Mobility M6 and M7, and the IGP 320 and 340), and
 * the R200 family (the Radeon 8500, 9000, 9100 and 9200, the Mobility
 * M9, and the IGP 9100).
 *
 * The driver writes the registers of the engine with the processor
 * (MMIO). It does not use the command processor (the CP), thus it needs
 * no microcode. A write of SE_VF_CNTL starts a list of triangles, and
 * the vertices go to SE_PORT_DATA0, one dword at a time. The setup
 * engine calculates the edges, the gradients and the perspective
 * division. Each register write uses an entry of the FIFO of the
 * engine (64 entries); the driver waits for free entries in
 * RBBM_STATUS. The X.Org "ati" driver uses the same MMIO path for its
 * Render acceleration.
 *
 * The screen is a VBE mode of 16-bit color (5:6:5) with its linear
 * frame buffer. Video memory holds three color buffers (two when the
 * memory is small), the 16-bit Z buffer, and then the textures with
 * their mipmaps. The engine addresses video memory from the start that
 * MC_FB_LOCATION gives, and the driver adds this start to each offset.
 *
 * The register facts come from the open Radeon drivers: the radeon and
 * r200 drivers of Mesa and the X.Org "ati" driver (radeon_reg.h,
 * r200_reg.h, the swtcl vertex formats and the Render code). The X.Org
 * and Mesa code is under the MIT license; this file has no code of
 * them. No emulator has a Radeon: the driver is tested only with the
 * fake card of tests/radeon.c.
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

/* The host tests define SGL_RADEON_STORE to record each register write. */
#ifndef SGL_RADEON_STORE
#define SGL_RADEON_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#endif

/* The registers (byte offsets in the register window). The registers
 * from PP_MISC to RE_TOP_LEFT are the same on the R100 and the R200,
 * unless the name starts with R1_ or R2_. */
enum {
  R_MC_FB_LOCATION = 0x0148,
  R_RBBM_STATUS = 0x0E40,
  R_DST_PITCH_OFFSET = 0x142C,
  R_DST_Y_X = 0x1438,
  R_DST_HEIGHT_WIDTH = 0x143C,
  R_DP_GUI_MASTER_CNTL = 0x146C,
  R_DP_BRUSH_FRGD_CLR = 0x147C,
  R_DP_CNTL = 0x16C0,
  R_DP_WRITE_MASK = 0x16CC,
  R_DEFAULT_SC_BOTTOM_RIGHT = 0x16E8,
  R_WAIT_UNTIL = 0x1720,
  R_PP_MISC = 0x1C14,
  R_PP_FOG_COLOR = 0x1C18,
  R_RB3D_BLENDCNTL = 0x1C20,
  R_RB3D_DEPTHOFFSET = 0x1C24,
  R_RB3D_DEPTHPITCH = 0x1C28,
  R_RB3D_ZSTENCILCNTL = 0x1C2C,
  R_PP_CNTL = 0x1C38,
  R_RB3D_CNTL = 0x1C3C,
  R_RB3D_COLOROFFSET = 0x1C40,
  R_RE_WIDTH_HEIGHT = 0x1C44,
  R_RB3D_COLORPITCH = 0x1C48,
  R_SE_CNTL = 0x1C4C,
  R1_SE_COORD_FMT = 0x1C50,
  R2_RE_CNTL = 0x1C50,
  R1_PP_TXFILTER_0 = 0x1C54,
  R1_PP_TXFORMAT_0 = 0x1C58,
  R1_PP_TXOFFSET_0 = 0x1C5C,
  R1_PP_TXCBLEND_0 = 0x1C60,
  R1_PP_TXABLEND_0 = 0x1C64,
  R_RB3D_STENCILREFMASK = 0x1D7C,
  R_RB3D_ROPCNTL = 0x1D80,
  R_RB3D_PLANEMASK = 0x1D84,
  R_SE_PORT_DATA0 = 0x2000,
  R1_SE_VTX_FMT = 0x2080,
  R2_SE_VAP_CNTL = 0x2080,
  R_SE_VF_CNTL = 0x2084,
  R2_SE_VTX_FMT_0 = 0x2088,
  R2_SE_VTX_FMT_1 = 0x208C,
  R2_SE_VTE_CNTL = 0x20B0,
  R_SE_CNTL_STATUS = 0x2140, /* R200_SE_VAP_CNTL_STATUS on the R200 */
  R2_SE_VTX_STATE_CNTL = 0x2180,
  R_RE_TOP_LEFT = 0x26C0,
  R2_RE_AUX_SCISSOR_CNTL = 0x26F0,
  R2_PP_TXFILTER_0 = 0x2C00,
  R2_PP_TXFORMAT_0 = 0x2C04,
  R2_PP_TXFORMAT_X_0 = 0x2C08,
  R2_PP_TXMULTI_CTL_0 = 0x2C1C,
  R2_PP_CNTL_X = 0x2CC4,
  R2_PP_TXOFFSET_0 = 0x2D00,
  R2_PP_TXCBLEND_0 = 0x2F00,
  R2_PP_TXCBLEND2_0 = 0x2F04,
  R2_PP_TXABLEND_0 = 0x2F08,
  R2_PP_TXABLEND2_0 = 0x2F0C,
  R_RB3D_ZCACHE_CTLSTAT = 0x3254,
  R_RB3D_DSTCACHE_CTLSTAT = 0x325C,
  R_RB2D_DSTCACHE_CTLSTAT = 0x342C,
  R_REGS_END = 0x3430
};

/* The size of the register window (PCI region 2). */
#define REGS_SIZE 0x10000ul

/* RBBM_STATUS: the free FIFO entries, and the engine is busy. */
#define RBBM_FIFOCNT 0x7Fu
#define RBBM_FIFO_SIZE 64u
#define RBBM_ACTIVE (1u << 31)

/* The cache registers: flush and free all, and busy. */
#define DC_FLUSH_ALL 0xFu
#define ZC_FLUSH_ALL 0x5u
#define CACHE_BUSY (1u << 31)

/* WAIT_UNTIL: the engine waits until the 2D or the 3D engine is idle and
 * its caches are clean. */
#define WAIT_2D_IDLECLEAN (1u << 16)
#define WAIT_3D_IDLECLEAN (1u << 17)

/* DP_GUI_MASTER_CNTL of a solid fill: the pitch and offset of
 * DST_PITCH_OFFSET, a solid brush, 16-bit pixels, the ROP "pattern"
 * and no color compare. DP_CNTL: left to right, top to bottom. */
#define GMC_FILL ((1u << 1) | (13u << 4) | (4u << 8) | (3u << 12) | 0x00F00000u | (1u << 28))
#define DP_CNTL_FILL 3u

/* The bits of PP_CNTL. */
#define PP_TEX_0 (1u << 4)
#define PP_TEX_BLEND_0 (1u << 12)
#define PP_FOG (1u << 22)
#define PP_ALPHA_TEST (1u << 23)

/* PP_FOG_COLOR: the fog factor of each vertex, in the alpha of the
 * specular color. */
#define FOG_VERTEX_SPEC_ALPHA (3u << 25)

/* The bits of RB3D_CNTL. */
#define RB_BLEND (1u << 0)
#define RB_PLANE_MASK (1u << 1)
#define RB_DITHER (1u << 2)
#define RB_Z (1u << 8)
#define RB_RGB565 (4u << 10)

/* RB3D_BLENDCNTL: add, clamp; the factors from bit 16 and bit 24. */
#define BLEND_SRC_SHIFT 16
#define BLEND_DST_SHIFT 24

/* RB3D_ZSTENCILCNTL: 16-bit integer Z, the compare from bit 4, the Z
 * write. */
#define ZS_TEST_SHIFT 4
#define ZS_WRITE (1u << 30)

/* PP_MISC: the alpha test compare from bit 8. */
#define ALPHA_TEST_SHIFT 8

/* SE_CNTL: draw the front and back faces, Gouraud shading of the
 * diffuse color, the alpha, the specular color and the fog, the pixel
 * centers of OpenGL, truncation to 1/8 pixel (as the Mesa driver). */
#define SE_CNTL_VALUE ((3u << 1) | (3u << 3) | (2u << 8) | (2u << 10) | (2u << 12) | (2u << 14) | (1u << 27) | \
                       (1u << 30))

/* R100 SE_COORD_FMT: X, Y and Z are divided by W, and W0 is 1/W. */
#define R1_COORD_FMT ((1u << 0) | (1u << 1))

/* R100 SE_CNTL_STATUS: the vertices do not go through the TCL engine. */
#define R1_TCL_BYPASS (1u << 8)

/* The vertex of the driver: X, Y, Z, W0 (1/W), the color (ARGB), the
 * specular color with the fog factor in its alpha, and S and T. */
#define VTX_DWORDS 8
/* R100 SE_VTX_FMT: Z, W0, the packed color, the packed specular color
 * and ST0. */
#define R1_VTX_FMT (0x80000000u | 0x1u | 0x8u | 0x40u | 0x80u)
/* R200 SE_VTX_FMT_0: Z0, W0, color 0 and color 1 packed. SE_VTX_FMT_1:
 * two components of texture 0. */
#define R2_VTX_FMT_0 ((1u << 0) | (1u << 1) | (1u << 11) | (1u << 13))
#define R2_VTX_FMT_1 2u

/* R200 SE_VTE_CNTL: X, Y and Z are in screen space (no viewport
 * transform, no division by W); W0 is 1/W. */
#define R2_VTE_CNTL ((1u << 8) | (1u << 9))
/* R200 SE_VAP_CNTL: no TCL, 9 vertices at most for the vertex fetch. */
#define R2_VAP_CNTL (9u << 18)
/* R200 RE_CNTL: perspective-correct textures. */
#define R2_PERSPECTIVE (1u << 3)

/* SE_VF_CNTL: a list of triangles, the vertices in the data port, and
 * (R100) the Radeon vertex mode; the count from bit 16. */
#define VF_TRIANGLES (4u | (3u << 4))
#define R1_VF_RADEON_MODE (1u << 8)
#define VF_COUNT_SHIFT 16

/* The bits of PP_TXFILTER (the same on the R100 and the R200). */
#define TF_MAG_LINEAR 1u
#define TF_MIN_LINEAR (1u << 1)
#define TF_MIN_NEAREST_MIP_NEAREST (2u << 1)
#define TF_MIN_LINEAR_MIP_NEAREST (6u << 1)
#define TF_MAX_MIP_SHIFT 16
#define TF_CLAMP_S (2u << 23) /* clamp to the last texel */
#define TF_CLAMP_T (2u << 27)

/* The bits of PP_TXFORMAT. */
#define TX_RGB565 4u
#define TX_ARGB4444 5u
#define TX_ALPHA_IN_MAP (1u << 6)
#define TX_WIDTH_SHIFT 8
#define TX_HEIGHT_SHIFT 12
#define R1_TX_PERSPECTIVE (1u << 31)

/* The rows of a texture level are a multiple of 32 bytes. */
#define TEX_ROW_ALIGN 32u

/* The combiner of the R100: (A * B) + C (ADD), or B * C + A * (1 - C)
 * (BLEND). The argument codes of the color and of the alpha. */
#define R1_ADD (0u << 18)
#define R1_BLEND (3u << 18)
#define R1_CLAMP (1u << 23)
#define R1_C_DIFFUSE_COLOR 4u
#define R1_C_T0_COLOR 10u
#define R1_C_T0_ALPHA 11u
#define R1_A_DIFFUSE_ALPHA 2u
#define R1_A_T0_ALPHA 5u

/* The combiner of the R200: (A * B) + C (MADD), or A * (1 - C) + B * C
 * (LERP). The output goes to R0, clamped to 0 to 1. The argument codes
 * of the color and of the alpha. */
#define R2_MADD (0u << 28)
#define R2_LERP (3u << 28)
#define R2_OUTPUT ((1u << 12) | (1u << 16))
#define R2_C_DIFFUSE_COLOR 4u
#define R2_C_R0_COLOR 10u
#define R2_C_R0_ALPHA 11u
#define R2_A_DIFFUSE_ALPHA 4u
#define R2_A_R0_ALPHA 10u

/* The shifts of the arguments A, B and C in the combiner registers. */
#define ARG_A_SHIFT 0
#define ARG_B_SHIFT 5
#define ARG_C_SHIFT 10
#define R1_ALPHA_B_SHIFT 4
#define R1_ALPHA_C_SHIFT 8

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE, COMBINE_DECAL };

/* The alpha of a textured triangle: the vertex alpha, the texture
 * alpha, or the product. */
enum { ALPHA_VERTEX, ALPHA_TEXTURE, ALPHA_PRODUCT };

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *lfb;  /* video memory */
  volatile uint8_t *regs; /* the register window */
  uint32_t lfb_phys, memory;
  uint32_t fb_location; /* the address of video memory for the engine */
  int r200;             /* a chip of the R200 family */
  int tcl_bypass;       /* an R100 chip that needs TCL_BYPASS */
  int open, width, height, pitch, origin; /* pitch: in pixels */
  uint32_t buffer[3]; /* the offsets of the color buffers */
  int buffers;        /* 3, or 2 when video memory is small */
  int back;           /* the color buffer that is drawn */
  int front;          /* the color buffer that is shown */
  uint32_t zbuffer, tex_min;
  uint32_t fifo_free; /* the free FIFO entries that the driver knows of */
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, color_mask, fog, dither, color_combine, alpha_mode;
  int blend_src, blend_dst, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color;
  int clip[4]; /* minx, miny, maxx, maxy (Glide coordinates) */
  /* The texture that TexSource selected. */
  int textured, tex_wlog, tex_hlog, tex_large, tex_small, tex_mipmap, tex_min_linear, tex_mag_linear;
  uint32_t tex_format, tex_clamp, tex_offset;
  /* The values that the driver wrote last to the registers below
   * R_REGS_END, when known[reg / 4] is 1. */
  uint32_t last[R_REGS_END / 4];
  uint8_t known[R_REGS_END / 4];
  uint16_t *shadow; /* the copy of a locked buffer */
  int lock_origin;
} rd;

/* The PCI IDs of the R100 family (vendor 1002h): the Radeon (QD to QG),
 * the Radeon VE and Mobility M6 (QY, QZ, Q^, LY, LZ, ES1000), the IGP
 * 320 (A6, C6) and the IGP 340 (A7, B7, C7, D7), and the Radeon 7500
 * and Mobility M7 (QW, QX, LW, LX). */
static const sgl_pci_id r100_ids[] = {
    {0x1002, 0x5144}, {0x1002, 0x5145}, {0x1002, 0x5146}, {0x1002, 0x5147}, {0x1002, 0x5159}, {0x1002, 0x515A},
    {0x1002, 0x515E}, {0x1002, 0x4C59}, {0x1002, 0x4C5A}, {0x1002, 0x5969}, {0x1002, 0x4136}, {0x1002, 0x4336},
    {0x1002, 0x4137}, {0x1002, 0x4237}, {0x1002, 0x4337}, {0x1002, 0x4437}, {0x1002, 0x5157}, {0x1002, 0x5158},
    {0x1002, 0x4C57}, {0x1002, 0x4C58}, {0, 0}};

/* The PCI IDs of the R200 family: the Radeon 8500 and 9100 (BB, QH, QL,
 * QM), the Radeon 9000 and Mobility M9 (If, Ig, Ld, Lf, Lg), the Radeon
 * 9200 and Mobility M9+ (Ln, Y`, Ya, Yb, Yd, Ye, \a, \c), and the IGP
 * 9100 (X4, X5, x4, x5). */
static const sgl_pci_id r200_ids[] = {
    {0x1002, 0x4242}, {0x1002, 0x5148}, {0x1002, 0x514C}, {0x1002, 0x514D}, {0x1002, 0x4966}, {0x1002, 0x4967},
    {0x1002, 0x4C64}, {0x1002, 0x4C66}, {0x1002, 0x4C67}, {0x1002, 0x4C6E}, {0x1002, 0x5960}, {0x1002, 0x5961},
    {0x1002, 0x5962}, {0x1002, 0x5964}, {0x1002, 0x5965}, {0x1002, 0x5C61}, {0x1002, 0x5C63}, {0x1002, 0x5834},
    {0x1002, 0x5835}, {0x1002, 0x7834}, {0x1002, 0x7835}, {0, 0}};

/* Reads a 32-bit register. */
static uint32_t rd_reg(uint32_t reg) { return *(volatile uint32_t *)(rd.regs + reg); }

/* Waits until the FIFO has n free entries (n is 64 or less). Stops after
 * about one second. */
static void fifo(uint32_t n) {
  uint32_t start;
  if (rd.fifo_free >= n) return;
  start = sgl_dos_ms();
  for (;;) {
    rd.fifo_free = rd_reg(R_RBBM_STATUS) & RBBM_FIFOCNT;
    if (rd.fifo_free >= n || sgl_dos_ms() - start > 1000) break;
  }
  if (rd.fifo_free < n) rd.fifo_free = n; /* the card does not answer */
}

/* Writes a 32-bit register through the FIFO. The caller made space for
 * it with fifo(). */
static void put(uint32_t reg, uint32_t value) {
  SGL_RADEON_STORE(rd.regs + reg, value);
  if (rd.fifo_free) rd.fifo_free--;
  if (reg < R_REGS_END) rd.last[reg / 4] = value, rd.known[reg / 4] = 1;
}

/* Writes a 32-bit register, and waits for a free FIFO entry first. */
static void wr(uint32_t reg, uint32_t value) {
  fifo(1);
  put(reg, value);
}

/* Writes a register when its value changes. */
static void set(uint32_t reg, uint32_t value) {
  if (rd.known[reg / 4] && rd.last[reg / 4] == value) return;
  wr(reg, value);
}

/* Forgets the values that the driver wrote last: each register is
 * written again. */
static void forget(void) { memset(rd.known, 0, sizeof rd.known); }

/* Waits until the engine is idle, and the 2D and 3D caches are in
 * memory. Stops after about one second. */
static void idle(void) {
  uint32_t start;
  if (!rd.regs) return;
  fifo(3);
  put(R_RB3D_DSTCACHE_CTLSTAT, DC_FLUSH_ALL);
  put(R_RB3D_ZCACHE_CTLSTAT, ZC_FLUSH_ALL);
  put(R_RB2D_DSTCACHE_CTLSTAT, DC_FLUSH_ALL);
  start = sgl_dos_ms();
  for (;;) {
    uint32_t s = rd_reg(R_RBBM_STATUS);
    if ((s & RBBM_FIFOCNT) >= RBBM_FIFO_SIZE && !(s & RBBM_ACTIVE)) break;
    if (sgl_dos_ms() - start > 1000) break;
  }
  while (((rd_reg(R_RB3D_DSTCACHE_CTLSTAT) | rd_reg(R_RB2D_DSTCACHE_CTLSTAT)) & CACHE_BUSY) &&
         sgl_dos_ms() - start < 1000) {
  }
  rd.fifo_free = RBBM_FIFO_SIZE;
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return rd.origin == GR_ORIGIN_LOWER_LEFT ? (float)rd.height - y : y; }

/* grGlideInit: finds the card and maps its registers (BAR 2, 64 KB). */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&rd, 0, sizeof rd);
  if (sgl_pci_find(r200_ids, 0, &rd.pci))
    rd.r200 = 1;
  else if (!sgl_pci_find(r100_ids, 0, &rd.pci))
    return;
  /* The R100 and the RV200 use the TCL engine; the other R100 chips
   * (the RV100 and the IGPs) have none, and need TCL_BYPASS, as the
   * X.Org driver does. */
  rd.tcl_bypass = !rd.r200 && !(rd.pci.device >= 0x5144 && rd.pci.device <= 0x5147) &&
                  rd.pci.device != 0x5157 && rd.pci.device != 0x5158 && rd.pci.device != 0x4C57 &&
                  rd.pci.device != 0x4C58;
  rd.lfb_phys = sgl_pci_bar(&rd.pci, 0);
  regs_phys = sgl_pci_bar(&rd.pci, 2);
  if (!rd.lfb_phys || !regs_phys) return;
  sgl_pci_write16(&rd.pci, 0x04, (uint16_t)(sgl_pci_read16(&rd.pci, 0x04) | 0x0006));
  rd.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, REGS_SIZE);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with one TMU, as a Voodoo Graphics
 * (GrHwConfiguration as 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!rd.regs) return 0;
  hw[0] = 1;
  hw[1] = GR_SSTTYPE_VOODOO;
  hw[2] = 4;
  hw[3] = 2;
  hw[4] = 1;
  return 1;
}

/* grSstSelect: there is one board. */
static void SGL_GLIDE_CALL gr_sst_select(int which) { (void)which; }

/* Gives the VBE mode of 16-bit color for a Glide resolution, and its
 * size in *w and *h, or -1. */
static int vbe_mode(int resolution, int *w, int *h) {
  switch (resolution) {
    case GR_RESOLUTION_640x480: *w = 640, *h = 480; return 0x111;
    case GR_RESOLUTION_800x600: *w = 800, *h = 600; return 0x114;
    case GR_RESOLUTION_1024x768: *w = 1024, *h = 768; return 0x117;
    default: return -1;
  }
}

/* Writes the drawing target (the back buffer) and the scissor (the clip
 * window, in screen rows; RE_WIDTH_HEIGHT holds the last pixel). */
static void target(void) {
  int top = rd.origin == GR_ORIGIN_LOWER_LEFT ? rd.height - rd.clip[3] : rd.clip[1];
  int bottom = top + (rd.clip[3] - rd.clip[1]) - 1;
  int left = rd.clip[0], right = rd.clip[2] - 1;
  if (right < left || bottom < top) left = 1, right = 0, top = 1, bottom = 0;
  if (left < 0) left = 0;
  if (top < 0) top = 0;
  set(R_RB3D_COLOROFFSET, rd.fb_location + rd.buffer[rd.back]);
  set(R_RE_TOP_LEFT, ((uint32_t)top << 16) | (uint32_t)left);
  set(R_RE_WIDTH_HEIGHT, ((uint32_t)(bottom < 0 ? 0 : bottom) << 16) | (uint32_t)(right < 0 ? 0 : right));
}

/* grClipWindow: the clip rectangle (the maxima are not in it). */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  rd.clip[0] = (int)minx, rd.clip[1] = (int)miny, rd.clip[2] = (int)maxx, rd.clip[3] = (int)maxy;
  if (rd.open) target();
}

/* Writes the 3D state that does not change: the vertex path, the
 * buffers and the default values, as the X.Org driver sets them for
 * its MMIO Render code. */
static void context(void) {
  idle();
  wr(R_DEFAULT_SC_BOTTOM_RIGHT, (0x1FFFu << 16) | 0x1FFFu);
  wr(R_DP_WRITE_MASK, 0xFFFFFFFFu);
  if (rd.r200) {
    wr(R_SE_CNTL_STATUS, rd.pci.device == 0x5834 || rd.pci.device == 0x5835 || rd.pci.device == 0x7834 ||
                                 rd.pci.device == 0x7835
                             ? R1_TCL_BYPASS
                             : 0u);
    wr(R2_PP_CNTL_X, 0);
    wr(R2_PP_TXMULTI_CTL_0, 0);
    wr(R2_SE_VTX_STATE_CNTL, 0);
    wr(R2_SE_VTE_CNTL, R2_VTE_CNTL);
    wr(R2_SE_VAP_CNTL, R2_VAP_CNTL);
    wr(R2_RE_AUX_SCISSOR_CNTL, 0);
    wr(R2_RE_CNTL, R2_PERSPECTIVE);
    wr(R2_SE_VTX_FMT_0, R2_VTX_FMT_0);
    wr(R2_SE_VTX_FMT_1, R2_VTX_FMT_1);
    wr(R2_PP_TXFORMAT_X_0, 0);
    wr(R2_PP_TXCBLEND2_0, R2_OUTPUT);
    wr(R2_PP_TXABLEND2_0, R2_OUTPUT);
  } else {
    wr(R_SE_CNTL_STATUS, rd.tcl_bypass ? R1_TCL_BYPASS : 0u);
    wr(R1_SE_COORD_FMT, R1_COORD_FMT);
    wr(R1_SE_VTX_FMT, R1_VTX_FMT);
  }
  wr(R_SE_CNTL, SE_CNTL_VALUE);
  wr(R_RB3D_PLANEMASK, 0xFFFFFFFFu);
  wr(R_RB3D_ROPCNTL, 0);
  wr(R_RB3D_STENCILREFMASK, 0);
  wr(R_RB3D_COLORPITCH, (uint32_t)rd.pitch);
  wr(R_RB3D_DEPTHOFFSET, rd.fb_location + rd.zbuffer);
  wr(R_RB3D_DEPTHPITCH, (uint32_t)rd.pitch);
  wr(R_PP_FOG_COLOR, rd.fog_color | FOG_VERTEX_SPEC_ALPHA);
  target();
}

/* grSstWinOpen: sets the VBE mode, maps the frame buffer, divides video
 * memory and sets the engine. 16-bit color only; the other arguments
 * are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t frame, need;
  int mode, w, h, i;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!rd.regs || rd.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 16) return 0;
  /* The engine needs a pitch of a multiple of 8 pixels (and of 64 bytes
   * for the 2D engine), and buffers at multiples of 1 KB. */
  if (info.stride % 64u) return 0;
  frame = ((uint32_t)info.stride * (uint32_t)h + 4095u) & ~4095u;
  rd.memory = sgl_vbe_memory();
  if (!rd.memory) rd.memory = 0x1000000ul;
  need = 3 * frame + 0x40000ul;
  if (need > rd.memory) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  if (info.lfb) rd.lfb_phys = info.lfb;
  rd.lfb = (volatile uint8_t *)sgl_map_physical(rd.lfb_phys, rd.memory);
  if (!rd.lfb) {
    sgl_vbe_text_mode();
    return 0;
  }
  rd.width = w, rd.height = h, rd.pitch = info.stride / 2, rd.origin = origin;
  /* Three color buffers when the textures keep 1 MB. */
  rd.buffers = need + frame + 0xC0000ul <= rd.memory ? 3 : 2;
  for (i = 0; i < rd.buffers; i++) rd.buffer[i] = (uint32_t)i * frame;
  rd.zbuffer = rd.buffer[rd.buffers - 1] + frame;
  rd.tex_min = rd.zbuffer + frame;
  rd.front = 0;
  rd.back = 1;
  /* Bits 0 to 15 of MC_FB_LOCATION: the start of video memory for the
   * engine, in units of 64 KB. */
  rd.fb_location = (rd_reg(R_MC_FB_LOCATION) & 0xFFFFu) << 16;
  rd.clip[0] = 0, rd.clip[1] = 0, rd.clip[2] = w, rd.clip[3] = h;
  rd.depth_func = GR_CMP_LESS;
  rd.depth_mask = 1;
  rd.color_mask = 1;
  rd.dither = 1;
  rd.blend_src = GR_BLEND_ONE, rd.blend_dst = GR_BLEND_ZERO;
  rd.alpha_func = GR_CMP_ALWAYS;
  rd.open = 1;
  forget();
  context();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* grSstWinClose: sets the text mode again and frees the frame buffer. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!rd.open) return;
  idle();
  sgl_vbe_text_mode();
  sgl_unmap_physical(rd.lfb);
  rd.lfb = NULL;
  free(rd.shadow);
  rd.shadow = NULL;
  rd.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (rd.regs) sgl_unmap_physical(rd.regs);
  memset(&rd, 0, sizeof rd);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Fills the clip window of the buffer at the byte offset off with the
 * 16-bit value value, with the 2D engine. The 2D engine waits for the
 * 3D engine, and the 3D engine waits for the fill. */
static void fill(uint32_t off, uint16_t value) {
  int top = rd.origin == GR_ORIGIN_LOWER_LEFT ? rd.height - rd.clip[3] : rd.clip[1];
  int w = rd.clip[2] - rd.clip[0], h = rd.clip[3] - rd.clip[1];
  if (w <= 0 || h <= 0) return;
  fifo(11);
  put(R_RB3D_DSTCACHE_CTLSTAT, DC_FLUSH_ALL);
  put(R_RB3D_ZCACHE_CTLSTAT, ZC_FLUSH_ALL);
  put(R_WAIT_UNTIL, WAIT_3D_IDLECLEAN);
  put(R_DP_GUI_MASTER_CNTL, GMC_FILL);
  put(R_DP_BRUSH_FRGD_CLR, value);
  put(R_DP_CNTL, DP_CNTL_FILL);
  /* The pitch in units of 64 bytes from bit 22, the offset in units of
   * 1 KB. */
  put(R_DST_PITCH_OFFSET, ((uint32_t)rd.pitch * 2u / 64u) << 22 | ((rd.fb_location + off) >> 10));
  put(R_DST_Y_X, ((uint32_t)top << 16) | (uint32_t)rd.clip[0]);
  put(R_DST_HEIGHT_WIDTH, ((uint32_t)h << 16) | (uint32_t)w);
  put(R_RB2D_DSTCACHE_CTLSTAT, DC_FLUSH_ALL);
  put(R_WAIT_UNTIL, WAIT_2D_IDLECLEAN);
}

/* Converts a Glide color (0xAARRGGBB) to a 5:6:5 pixel. */
static uint16_t pixel565(unsigned long c) {
  return (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
}

/* grBufferClear: fills the clip window of the back buffer with color
 * when the color writes are on, and of the Z buffer with depth when
 * the depth writes are on. */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  (void)alpha;
  if (!rd.open) return;
  if (rd.color_mask) fill(rd.buffer[rd.back], pixel565(color));
  if (rd.depth && rd.depth_mask) fill(rd.zbuffer, (uint16_t)depth);
}

/* Waits until the monitor starts the next frame: the end of the
 * vertical retrace (bit 3 of port 3DAh), then the next retrace. */
static void next_frame(void) {
  uint32_t start = sgl_dos_ms();
  while ((inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
  while (!(inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
}

/* grBufferSwap: shows the back buffer. With interval 1 or more, the
 * change waits for the vertical retrace. The next back buffer is a
 * buffer that the monitor does not show. */
static void SGL_GLIDE_CALL gr_buffer_swap(int interval) {
  int old = rd.front;
  if (!rd.open) return;
  idle();
  sgl_vbe_display_start((int)(rd.buffer[rd.back] / ((uint32_t)rd.pitch * 2u)), interval > 0);
  rd.front = rd.back;
  if (rd.buffers == 3) {
    rd.back = 3 - rd.front - old;
  } else {
    if (interval > 0) next_frame();
    rd.back = old;
  }
  target();
}

/* Gives the fog visibility of a vertex (255 is no fog) from the Glide
 * fog table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= rd.fog_w[0]) return 255.0f - rd.fog_table[0];
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < rd.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 255.0f - rd.fog_table[GR_FOG_TABLE_SIZE - 1];
  f = (w - rd.fog_w[i - 1]) / (rd.fog_w[i] - rd.fog_w[i - 1]);
  return 255.0f - ((float)rd.fog_table[i - 1] + f * ((float)rd.fog_table[i] - (float)rd.fog_table[i - 1]));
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

/* The Glide compare functions as the compare codes of the engine: 0
 * never, 1 less, 2 less or equal, 3 equal, 4 greater or equal, 5
 * greater, 6 not equal, 7 always. */
static const uint8_t cmp_code[8] = {0, 1, 3, 2, 5, 6, 4, 7};

/* The Glide blend factors as the blend codes of the engine (the codes
 * of OpenGL: 32 zero, 33 one, 34 source color, 35 one minus source
 * color, 36 destination color, 37 one minus destination color, 38
 * source alpha, 39 one minus source alpha, 40 destination alpha, 41 one
 * minus destination alpha, 42 the saturated source alpha). Glide factor
 * 2 is the destination color for the source, and the source color for
 * the destination. */
static const uint8_t blend_src_code[8] = {32, 38, 36, 40, 33, 39, 37, 41};
static const uint8_t blend_dst_code[8] = {32, 38, 34, 40, 33, 39, 35, 41};

/* Gives the color and the alpha combine of the R100 for the state of
 * glide.c, in *cb and *ab. */
static void r100_combine(int textured, uint32_t *cb, uint32_t *ab) {
  int alpha = textured ? rd.alpha_mode : ALPHA_VERTEX;
  uint32_t c = R1_ADD | R1_CLAMP, a = R1_ADD | R1_CLAMP;
  switch (textured ? rd.color_combine : COMBINE_COLOR) {
    case COMBINE_REPLACE: c |= R1_C_T0_COLOR << ARG_C_SHIFT; break;
    case COMBINE_MODULATE: c |= (R1_C_T0_COLOR << ARG_A_SHIFT) | (R1_C_DIFFUSE_COLOR << ARG_B_SHIFT); break;
    case COMBINE_DECAL:
      /* B * C + A * (1 - C): the texture and the vertex color, mixed by
       * the texture alpha. */
      c = R1_BLEND | R1_CLAMP | (R1_C_DIFFUSE_COLOR << ARG_A_SHIFT) | (R1_C_T0_COLOR << ARG_B_SHIFT) |
          (R1_C_T0_ALPHA << ARG_C_SHIFT);
      alpha = ALPHA_VERTEX;
      break;
    default: c |= R1_C_DIFFUSE_COLOR << ARG_C_SHIFT; break;
  }
  switch (alpha) {
    case ALPHA_TEXTURE: a |= R1_A_T0_ALPHA << R1_ALPHA_C_SHIFT; break;
    case ALPHA_PRODUCT: a |= (R1_A_T0_ALPHA << ARG_A_SHIFT) | (R1_A_DIFFUSE_ALPHA << R1_ALPHA_B_SHIFT); break;
    default: a |= R1_A_DIFFUSE_ALPHA << R1_ALPHA_C_SHIFT; break;
  }
  *cb = c, *ab = a;
}

/* Gives the color and the alpha combine of the R200 for the state of
 * glide.c, in *cb and *ab. */
static void r200_combine(int textured, uint32_t *cb, uint32_t *ab) {
  int alpha = textured ? rd.alpha_mode : ALPHA_VERTEX;
  uint32_t c = R2_MADD, a = R2_MADD;
  switch (textured ? rd.color_combine : COMBINE_COLOR) {
    case COMBINE_REPLACE: c |= R2_C_R0_COLOR << ARG_C_SHIFT; break;
    case COMBINE_MODULATE: c |= (R2_C_R0_COLOR << ARG_A_SHIFT) | (R2_C_DIFFUSE_COLOR << ARG_B_SHIFT); break;
    case COMBINE_DECAL:
      /* A * (1 - C) + B * C. */
      c = R2_LERP | (R2_C_DIFFUSE_COLOR << ARG_A_SHIFT) | (R2_C_R0_COLOR << ARG_B_SHIFT) |
          (R2_C_R0_ALPHA << ARG_C_SHIFT);
      alpha = ALPHA_VERTEX;
      break;
    default: c |= R2_C_DIFFUSE_COLOR << ARG_C_SHIFT; break;
  }
  switch (alpha) {
    case ALPHA_TEXTURE: a |= R2_A_R0_ALPHA << ARG_C_SHIFT; break;
    case ALPHA_PRODUCT: a |= (R2_A_R0_ALPHA << ARG_A_SHIFT) | (R2_A_DIFFUSE_ALPHA << ARG_B_SHIFT); break;
    default: a |= R2_A_DIFFUSE_ALPHA << ARG_C_SHIFT; break;
  }
  *cb = c, *ab = a;
}

/* Writes the state of a triangle that changed: the Z buffer, the
 * texture, the combiner, the fog, the blend and the alpha test. */
static void triangle_state(int textured) {
  int blend = !(rd.blend_src == GR_BLEND_ONE && rd.blend_dst == GR_BLEND_ZERO);
  uint32_t pp = PP_TEX_BLEND_0, rb = RB_RGB565 | RB_PLANE_MASK, cb, ab;
  uint32_t src = rd.blend_src == 0xF ? 42u : blend_src_code[rd.blend_src & 7]; /* 0xF: alpha saturate */
  if (rd.depth) rb |= RB_Z;
  if (rd.dither) rb |= RB_DITHER;
  if (blend) rb |= RB_BLEND;
  if (rd.fog) pp |= PP_FOG;
  if (rd.alpha_func != GR_CMP_ALWAYS) pp |= PP_ALPHA_TEST;
  if (textured) {
    uint32_t filter = rd.tex_clamp, format = rd.tex_format;
    pp |= PP_TEX_0;
    if (rd.tex_mag_linear) filter |= TF_MAG_LINEAR;
    if (rd.tex_mipmap && rd.tex_small < rd.tex_large) {
      filter |= rd.tex_min_linear ? TF_MIN_LINEAR_MIP_NEAREST : TF_MIN_NEAREST_MIP_NEAREST;
      filter |= (uint32_t)(rd.tex_large - rd.tex_small) << TF_MAX_MIP_SHIFT;
    } else if (rd.tex_min_linear) {
      filter |= TF_MIN_LINEAR;
    }
    if (rd.r200) {
      set(R2_PP_TXFILTER_0, filter);
      set(R2_PP_TXFORMAT_0, format);
      set(R2_PP_TXOFFSET_0, rd.fb_location + rd.tex_offset);
    } else {
      set(R1_PP_TXFILTER_0, filter);
      set(R1_PP_TXFORMAT_0, format | R1_TX_PERSPECTIVE);
      set(R1_PP_TXOFFSET_0, rd.fb_location + rd.tex_offset);
    }
  }
  if (rd.r200) {
    r200_combine(textured, &cb, &ab);
    set(R2_PP_TXCBLEND_0, cb);
    set(R2_PP_TXABLEND_0, ab);
  } else {
    r100_combine(textured, &cb, &ab);
    set(R1_PP_TXCBLEND_0, cb);
    set(R1_PP_TXABLEND_0, ab);
  }
  set(R_PP_CNTL, pp);
  set(R_RB3D_CNTL, rb);
  set(R_RB3D_ZSTENCILCNTL, ((uint32_t)cmp_code[rd.depth_func & 7] << ZS_TEST_SHIFT) |
                               (rd.depth && rd.depth_mask ? ZS_WRITE : 0u));
  set(R_RB3D_BLENDCNTL, (src << BLEND_SRC_SHIFT) | ((uint32_t)blend_dst_code[rd.blend_dst & 7] << BLEND_DST_SHIFT));
  set(R_PP_MISC, (uint32_t)(rd.alpha_ref & 0xFF) | ((uint32_t)cmp_code[rd.alpha_func & 7] << ALPHA_TEST_SHIFT));
  set(R_RB3D_PLANEMASK, rd.color_mask ? 0xFFFFFFFFu : 0u);
}

/* grDrawTriangle: writes the state of the triangle, then SE_VF_CNTL and
 * the three vertices to the data port. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int i, textured;
  float ss = 0.0f, ts = 0.0f;
  if (!rd.open || (rd.depth && rd.depth_func == GR_CMP_NEVER) || rd.alpha_func == GR_CMP_NEVER) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -4096.0f && x < 4096.0f && y > -4096.0f && y < 4096.0f)) return;
  }
  textured = rd.textured && rd.color_combine != COMBINE_COLOR;
  triangle_state(textured);
  if (textured) {
    /* S and T go from 0 to 1 across the texture. In Glide, 256 is the
     * long side. */
    ss = (float)(1 << rd.tex_large) / ((float)(1 << rd.tex_wlog) * 256.0f);
    ts = (float)(1 << rd.tex_large) / ((float)(1 << rd.tex_hlog) * 256.0f);
  }
  fifo(1 + 3 * VTX_DWORDS);
  put(R_SE_VF_CNTL, VF_TRIANGLES | (rd.r200 ? 0u : R1_VF_RADEON_MODE) | (3u << VF_COUNT_SHIFT));
  for (i = 0; i < 3; i++) {
    const sgl_gr_vertex *v = g[i];
    float rhw = textured && v->tmu[0].oow > 0.0f ? v->tmu[0].oow : 1.0f;
    uint32_t vis = rd.fog ? byte(fog_visibility(v->oow)) : 255u;
    put(R_SE_PORT_DATA0, float_bits(v->x));
    put(R_SE_PORT_DATA0, float_bits(screen_y(v->y)));
    put(R_SE_PORT_DATA0, float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65535.0f));
    put(R_SE_PORT_DATA0, float_bits(rhw));
    put(R_SE_PORT_DATA0, (byte(v->a) << 24) | (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b));
    put(R_SE_PORT_DATA0, vis << 24);
    /* The engine multiplies S and T by W0 (1/W) for the perspective. */
    put(R_SE_PORT_DATA0, float_bits(textured ? v->tmu[0].sow / rhw * ss : 0.0f));
    put(R_SE_PORT_DATA0, float_bits(textured ? v->tmu[0].tow / rhw * ts : 0.0f));
  }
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
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { rd.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { rd.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { rd.depth_mask = on != 0; }

/* grColorMask: the color writes on or off (RB3D_PLANEMASK). */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  rd.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or the vertex color and the texture mixed by the
 * texture alpha (GL_DECAL). */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    rd.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_BLEND)
    rd.color_combine = COMBINE_DECAL;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    rd.color_combine = COMBINE_MODULATE;
  else
    rd.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the alpha is the vertex alpha (LOCAL), the texture
 * alpha (SCALE_OTHER by ONE), or the texture alpha times the vertex
 * alpha (SCALE_OTHER by LOCAL). */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  if (func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    rd.alpha_mode = ALPHA_VERTEX;
  else if (factor == GR_COMBINE_FACTOR_LOCAL)
    rd.alpha_mode = ALPHA_PRODUCT;
  else
    rd.alpha_mode = ALPHA_TEXTURE;
}

/* grTexCombine: the driver uses one texture unit. */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)tmu, (void)rgb_func, (void)rgb_factor, (void)alpha_func, (void)alpha_factor, (void)rgb_invert,
      (void)alpha_invert;
}

/* grAlphaBlendFunction: the blend factors of the color. */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  rd.blend_src = rgb_src, rd.blend_dst = rgb_dst;
}

/* grAlphaTestFunction: the alpha test. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { rd.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha that the test compares with. */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { rd.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { rd.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB), in PP_FOG_COLOR. */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) {
  rd.fog_color = (uint32_t)color & 0xFFFFFFu;
  if (rd.open) set(R_PP_FOG_COLOR, rd.fog_color | FOG_VERTEX_SPEC_ALPHA);
}

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    rd.fog_table[i] = table[i];
    rd.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: dither the 16-bit pixels, or not. */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { rd.dither = mode != GR_DITHER_DISABLE; }

/* grTexMinAddress: the textures start after the Z buffer. */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) {
  (void)tmu;
  return rd.tex_min;
}

/* grTexMaxAddress: the textures end at the end of video memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) {
  (void)tmu;
  return rd.memory;
}

/* Gives the log2 of the width and of the height of the largest level
 * of a texture in *wlog and *hlog. */
static void tex_size(const sgl_gr_texinfo *info, int *wlog, int *hlog) {
  int large = 8 - info->large_lod, aspect = info->aspect - GR_ASPECT_1x1;
  *wlog = aspect > 0 ? large - aspect : large;
  *hlog = aspect < 0 ? large + aspect : large;
  if (*wlog < 0) *wlog = 0;
  if (*hlog < 0) *hlog = 0;
}

/* Gives the log2 of the width and of the height of the level whose long
 * side is 2^n texels, in *w and *h. wlog and hlog are the sizes of the
 * largest level, whose long side is 2^large texels. */
static void level_size(int n, int large, int wlog, int hlog, int *w, int *h) {
  *w = wlog - (large - n);
  *h = hlog - (large - n);
  if (*w < 0) *w = 0;
  if (*h < 0) *h = 0;
}

/* Gives the bytes in a row of a level that is 2^w texels wide: 2 bytes
 * for each texel, rounded up to 32 bytes, as the engine reads it. */
static unsigned long row_bytes(int w) { return ((2ul << w) + TEX_ROW_ALIGN - 1) & ~(unsigned long)(TEX_ROW_ALIGN - 1); }

/* grTexTextureMemRequired: the bytes of all the levels, the largest
 * first. The engine finds each level after the level before it. */
static unsigned long SGL_GLIDE_CALL gr_tex_texture_mem_required(unsigned long even_odd, sgl_gr_texinfo *info) {
  int wlog, hlog, large = 8 - info->large_lod, small = 8 - info->small_lod, n, w, h;
  unsigned long size = 0;
  (void)even_odd;
  tex_size(info, &wlog, &hlog);
  for (n = large; n >= small; n--) {
    level_size(n, large, wlog, hlog, &w, &h);
    size += row_bytes(w) << h;
  }
  return (size + 63ul) & ~63ul;
}

/* grTexDownloadMipMap: writes all the levels at start, the largest
 * first, with rows of row_bytes. RGB 565 and ARGB 4444 are the formats
 * of the card. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int wlog, hlog, large = 8 - info->large_lod, small = 8 - info->small_lod, n;
  unsigned long off = start;
  (void)tmu, (void)even_odd;
  if (!rd.open || (start & 31ul) || start + gr_tex_texture_mem_required(0, info) > rd.memory) return;
  tex_size(info, &wlog, &hlog);
  idle();
  for (n = large; n >= small; n--) {
    int w, h, x, y;
    unsigned long row;
    level_size(n, large, wlog, hlog, &w, &h);
    row = row_bytes(w);
    for (y = 0; y < 1 << h; y++) {
      volatile uint16_t *dst = (volatile uint16_t *)(rd.lfb + off + (unsigned long)y * row);
      for (x = 0; x < 1 << w; x++) dst[x] = *src++;
    }
    off += row << h;
  }
  /* The texture cache of the engine can keep the old texels: the
   * texture registers are written again before the next triangle. */
  forget();
}

/* grTexSource: the texture that the triangles use. */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  (void)tmu, (void)even_odd;
  rd.textured = 1;
  rd.tex_large = 8 - info->large_lod;
  rd.tex_small = 8 - info->small_lod;
  rd.tex_offset = (uint32_t)start & ~31u;
  tex_size(info, &rd.tex_wlog, &rd.tex_hlog);
  rd.tex_format = (info->format == GR_TEXFMT_ARGB_4444 ? TX_ARGB4444 | TX_ALPHA_IN_MAP : TX_RGB565) |
                  ((uint32_t)rd.tex_wlog << TX_WIDTH_SHIFT) | ((uint32_t)rd.tex_hlog << TX_HEIGHT_SHIFT);
}

/* grTexFilterMode: the filters for the minification and for the
 * magnification. */
static void SGL_GLIDE_CALL gr_tex_filter_mode(int tmu, int min, int mag) {
  (void)tmu;
  rd.tex_min_linear = min == GR_TEXTUREFILTER_BILINEAR;
  rd.tex_mag_linear = mag == GR_TEXTUREFILTER_BILINEAR;
}

/* grTexClampMode: wrap or clamp, for s and for t. */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  (void)tmu;
  rd.tex_clamp = (s == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP_S : 0u) | (t == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP_T : 0u);
}

/* grTexMipMapMode: the nearest mipmap, or the largest level only. */
static void SGL_GLIDE_CALL gr_tex_mip_map_mode(int tmu, int mode, int lod_blend) {
  (void)tmu, (void)lod_blend;
  rd.tex_mipmap = mode != GR_MIPMAP_DISABLE;
}

/* Gives the offset of the buffer of a lock: the front buffer, the back
 * buffer or the Z buffer. The rows have the same pitch. */
static uint32_t lock_buffer(int buffer) {
  if (buffer == GR_BUFFER_AUXBUFFER) return rd.zbuffer;
  return rd.buffer[buffer == GR_BUFFER_BACKBUFFER ? rd.back : rd.front];
}

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values), rows in the order of origin. A write lock copies
 * the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int x, y;
  uint32_t base;
  (void)type, (void)pixel_pipeline;
  if (!rd.open) return 0;
  if (!rd.shadow) rd.shadow = (uint16_t *)malloc((size_t)rd.width * (size_t)rd.height * 2u);
  if (!rd.shadow) return 0;
  idle();
  rd.lock_origin = origin;
  base = lock_buffer(buffer);
  /* A write lock reads the buffer too: grLfbUnlock writes all the rows
   * of the copy back to the card. */
  for (y = 0; y < rd.height; y++) {
    int row = origin == GR_ORIGIN_LOWER_LEFT ? rd.height - 1 - y : y;
    const volatile uint16_t *p = (const volatile uint16_t *)(rd.lfb + base) + (long)row * rd.pitch;
    uint16_t *q = rd.shadow + (long)y * rd.width;
    for (x = 0; x < rd.width; x++) q[x] = p[x];
  }
  info->ptr = rd.shadow;
  info->stride = (unsigned long)rd.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int x, y;
  uint32_t base;
  if (!rd.open || !rd.shadow || type != GR_LFB_WRITE_ONLY) return 1;
  base = lock_buffer(buffer);
  for (y = 0; y < rd.height; y++) {
    int row = rd.lock_origin == GR_ORIGIN_LOWER_LEFT ? rd.height - 1 - y : y;
    volatile uint16_t *p = (volatile uint16_t *)(rd.lfb + base) + (long)row * rd.pitch;
    const uint16_t *q = rd.shadow + (long)y * rd.width;
    for (x = 0; x < rd.width; x++) p[x] = q[x];
  }
  return 1;
}

/* Fills api with the Radeon driver (see softgl_glide.h). The card does
 * all of the Glide state that glide.c uses: no limits. */
int sgl_glide_radeon(sgl_glide_api *api) {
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
