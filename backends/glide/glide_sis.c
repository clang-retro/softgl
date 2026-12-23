/* glide_sis.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine of a SiS 530 or SiS 620 chipset (the SiS 6306 graphics in the
 * north bridge) or of a SiS 6326 card, for 32-bit DOS. sgl_glide_sis fills an sgl_glide_api,
 * and the Glide back end (glide.c) uses it as it uses a Voodoo.
 *
 * The 3D engine draws a triangle from its three vertices. The driver
 * writes the 3D state registers, then the position, Z, the color, the
 * fog factor, and U, V and 1/W of each vertex as IEEE floats. A write of
 * TFIRE starts the triangle. The engine calculates the edges, the
 * gradients and the perspective division.
 *
 * The driver sets the limits of the table (SGL_GLIDE_LIMIT_), and
 * softgl then draws in software what the card cannot do:
 *
 * - No color mask (the SiS 300 family has one).
 * - The texture combine is replace or modulate: no GL_DECAL of an RGBA
 *   texture.
 * - One texture unit (two on the SiS 300 family).
 * - No fog on the SiS 300 family.
 *
 * The screen is a VBE mode of 16-bit color (5:6:5) with its linear
 * frame buffer. Video memory (the shared memory of the chipset) holds
 * three color buffers (two when the memory is small), the Z buffer of
 * 15 bits in each 16-bit word, and then the textures with their
 * mipmaps.
 *
 * The register facts come from the SiS 6306 model of the 86Box
 * emulator, where this driver is tested. That model follows the SiS 530
 * data sheet and the Direct3D driver of SiS.
 *
 * The SiS 6326 has the same 3D registers (sis6326_reg.h of the Mesa sis
 * driver), but the first 2D engine of SiS (the 5597 and 6326 engine of
 * the X.Org sis driver, sis_accel.c and sis_accel.h). Thus the driver
 * fills the buffers of a 6326 with that engine. The driver is not
 * tested on a 6326.
 *
 * The SiS 300, 305, 540, 630 and 730 have a new 3D engine with two
 * texture units, and the 2D engine of the 6306. The register facts of
 * that engine come from the Mesa sis driver (sis_reg.h, sis_state.c,
 * sis_texstate.c and sis_tris.c) and the X.Org sis driver (init.c and
 * sis_driver.c for the engine enables and the command queue). The
 * write of the color of the last vertex starts the triangle. Glide
 * TMU 0 and TMU 1 are the two units; each unit has its half of the
 * texture memory. The engine also has a color write mask and a Z buffer
 * of 16 bits. The driver does not use the fog of the engine (the Mesa
 * driver does not tell how a vertex fog factor works), thus softgl
 * draws the fog in software. The driver is not tested on a SiS 300.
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

/* The registers of the 2D engine (byte offsets in the MMIO window). */
enum {
  R_DST_Y_X = 0x820C,    /* y in bits 0 to 15, x in bits 16 to 31 */
  R_DST_ADDR = 0x8210,
  R_DST_PITCH = 0x8214,  /* the pitch in bytes; the height of the buffer from bit 16 */
  R_RECT = 0x8218,       /* the width in bits 0 to 15, the height in bits 16 to 31 */
  R_PAT_FG = 0x821C,
  R_CMD = 0x823C,        /* a write starts the command */
  R_2D_STATUS = 0x8240   /* bits 29 to 31: idle; bits 0 to 12: free queue entries */
};

/* The registers of the first 2D engine of the SiS 6326 (BR(0) to
 * BR(11) of the X.Org driver). */
enum {
  R6326_DST_ADDR = 0x8284,
  R6326_PITCH = 0x8288,  /* the destination pitch in bits 16 to 31, the source pitch in bits 0 to 15 */
  R6326_SIZE = 0x828C,   /* the height - 1 in bits 16 to 31, the width in bytes - 1 in bits 0 to 15 */
  R6326_FG = 0x8290,     /* the ROP in bits 24 to 31, the color in bits 0 to 23 */
  R6326_BG = 0x8294,
  R6326_CMD = 0x82AA,    /* a 16-bit write starts the command */
  R6326_STATUS = 0x82A8  /* bit 30 is 1 while the engine is busy */
};

/* The fill of the first 2D engine: the background color (with its
 * ROP), left to right and top to bottom. */
#define CMD6326_FILL (0x0010u | 0x0020u)
#define BUSY6326 (1u << 30)
#define ROP6326_PAT_COPY (0xF0u << 24)

/* The registers of the 3D engine. Vertex n (0 to 2) has 8 registers
 * from R_VERTEX + 32 n. */
enum {
  R_VERTEX = 0x8800,
  R_PRIMITIVE = 0x89F8,
  R_FIRE = 0x89FC, /* a write starts the triangle; a read gives the status */
  R_ENABLE = 0x8A00,
  R_Z_CNTL = 0x8A04,
  R_Z_BASE = 0x8A08,
  R_ALPHA = 0x8A0C,
  R_DST_CNTL = 0x8A14,
  R_DST_BASE = 0x8A18,
  R_FOG = 0x8A20,
  R_BLEND = 0x8A28,
  R_CLIP_TB = 0x8A30,
  R_CLIP_LR = 0x8A34,
  R_TEX1 = 0x8A38,
  R_TEX2 = 0x8A3C,
  R_TEX3 = 0x8A40,
  R_TEX_BASE = 0x8A44,  /* level n at R_TEX_BASE + 4 n */
  R_TEX_PITCH = 0x8A6C, /* levels 2 n (bits 16 to 26) and 2 n + 1 (bits 0 to 10) at R_TEX_PITCH + 4 n */
  R_TEX_SIZE = 0x8A80
};
enum { V_FOG = 0x00, V_Z = 0x04, V_X = 0x08, V_Y = 0x0C, V_ARGB = 0x10, V_U = 0x14, V_V = 0x18, V_W = 0x1C };

/* The 2D fill: the pattern foreground color with the ROP P, left to
 * right and top to bottom. */
#define CMD_FILL ((2u << 4) | (0xF0u << 8) | (1u << 16) | (1u << 17))
#define STATUS_2D_IDLE 0xE0000000u

/* R_PRIMITIVE: a triangle with Gouraud shading; a write of R_FIRE
 * starts it. */
#define PRIMITIVE_TRIANGLE (2u | (4u << 18))

/* The bits of R_FIRE (status). */
#define STATUS_3D_IDLE 3u

/* The bits of R_ENABLE. */
#define EN_BLEND (1u << 2)
#define EN_FOG (1u << 3)
#define EN_PERSPECTIVE (1u << 9)
#define EN_TEXTURE (1u << 10)
#define EN_DRAW (1u << 11)
#define EN_ALPHA_TEST (1u << 17)
#define EN_Z_TEST (1u << 20)
#define EN_Z_WRITE (1u << 21)

/* The pixel types. */
#define DST_565 0x11u
#define DST_ROP_COPY 0x0Cu
#define Z_FORMAT_16 1u
#define TEX_565 0x51u
#define TEX_4444 0x53u

/* The bits of R_TEX1. */
#define TEX_MIN_LINEAR 1u
#define TEX_MIN_MIP_NEAREST 2u
#define TEX_MIN_LINEAR_MIP_NEAREST 4u
#define TEX_MAG_LINEAR (1u << 3)
#define TEX_LEVELS_SHIFT 8
#define TEX_WRAP_U (1u << 16)
#define TEX_WRAP_V (2u << 16)
#define TEX_CLAMP_U (0x10u << 16)
#define TEX_CLAMP_V (0x20u << 16)
#define TEX_FORMAT_SHIFT 24

/* The bits of R_TEX2: the color combine (bits 26 to 31) and the alpha
 * combine (bits 24 and 25). */
#define COMBINE_COLOR_REPLACE (0u << 26)
#define COMBINE_COLOR_MODULATE (2u << 26)
#define COMBINE_ALPHA_TEXTURE (0u << 24)
#define COMBINE_ALPHA_VERTEX (1u << 24)
#define COMBINE_ALPHA_PRODUCT (2u << 24)

/* The registers of the 3D engine of the SiS 300 family. Vertex n (0
 * to 2) has 12 registers from R3_VERTEX + 0x30 n. Texture unit u has
 * its registers at R3_TEX_SET + R3_TEX_UNIT u and after. */
enum {
  R3_VERTEX = 0x8800,
  R3_PRIMITIVE = 0x89F8,
  R3_ENABLE = 0x8A00,
  R3_ENABLE2 = 0x8A04,
  R3_Z_SET = 0x8A08,   /* the pitch, the compare from bit 16, the format from bit 20 */
  R3_Z_MASK = 0x8A10,
  R3_Z_ADDR = 0x8A14,
  R3_ALPHA = 0x8A18,   /* the reference from bit 16, the compare from bit 24 */
  R3_DST_SET = 0x8A20, /* the pitch, the format from bit 16, the ROP from bit 24 */
  R3_DST_MASK = 0x8A24,
  R3_DST_ADDR = 0x8A28,
  R3_BLEND = 0x8A50,   /* the source factor in bits 0 to 3, the destination factor in bits 4 to 7 */
  R3_CLIP_TB = 0x8A54,
  R3_CLIP_LR = 0x8A58,
  R3_TEX_SET = 0x8A7C,
  R3_TEX_MIP = 0x8A80,
  R3_TEX_ADDR = 0x8A90,  /* level n at R3_TEX_ADDR + 4 n */
  R3_TEX_PITCH = 0x8AC0, /* levels 2 n (bits 16 to 31) and 2 n + 1 (bits 0 to 15) at R3_TEX_PITCH + 4 n */
  R3_TEX_UNIT = 0x60,
  R3_COLOR_STAGE0 = 0x8B40,
  R3_COLOR_STAGE1 = 0x8B44,
  R3_ALPHA_STAGE0 = 0x8B48,
  R3_ALPHA_STAGE1 = 0x8B4C,
  R3_END_LIST = 0x8B50, /* a byte write ends a list of primitives */
  R3_END_LIST2 = 0x8B60
};
enum { V3_Z = 0x04, V3_X = 0x08, V3_Y = 0x0C, V3_ARGB = 0x10, V3_W = 0x14, V3_U0 = 0x18, V3_V0 = 0x1C };
#define V3_STRIDE 0x30u
#define V3_UNIT 8u /* from the coordinates of unit 0 to those of unit 1 */

/* The 2D engine of the SiS 300 family: the color depth in R_SRC_PITCH,
 * and a write of R_2D_STATUS (the command queue) starts the command. */
#define R_SRC_PITCH 0x8204u
#define DEPTH_16 0x80000000u
#define CMD3_FILL ((0xF0u << 8) | (1u << 16) | (1u << 17))
#define QUEUE_FREE 0xFFFFu
#define QUEUE_BYTES 0x80000ul

/* R3_PRIMITIVE: a triangle with Gouraud shading that the color of
 * vertex C starts; unit 0 takes its coordinates from set A, unit 1
 * from set B. */
#define PRIMITIVE3_TRIANGLE (2u | 0x1100u | 0x04000000u | 0x00040000u | 0x00020000u)

/* The bits of R3_ENABLE and R3_ENABLE2. */
#define EN3_DITHER 0x1u
#define EN3_BLEND 0x2u
#define EN3_TEX_CACHE_CLEAR 0x40u
#define EN3_TEX_CACHE 0x80u
#define EN3_PERSPECTIVE 0x200u
#define EN3_TEXTURE 0x400u
#define EN3_UNITS_SHIFT 12
#define EN3_ALPHA_TEST 0x20000u
#define EN3_Z_TEST 0x80000u
#define EN3_Z_WRITE 0x100000u
#define EN3_MIP_BIAS 0x40u
#define EN3_ALPHA_MASK 0x4000u
#define EN3_COLOR_MASK 0x8000u

/* The pixel types and the texture bits of the SiS 300 family. */
#define DST3_565 0x00110000u
#define ROP3_COPY 0x0C000000u
#define TEX3_565 0x61000000u
#define TEX3_4444 0x63000000u
#define TEX3_WRAP_U 0x10000u
#define TEX3_WRAP_V 0x20000u
#define TEX3_CLAMP_U 0x100000u
#define TEX3_CLAMP_V 0x200000u
#define MIP3_MAG_LINEAR 0x20000u
#define MIP3_MIN_LINEAR 0x4000u
#define MIP3_MIN_MIP_NEAREST 0x8000u
#define MIP3_MIN_LINEAR_MIP_NEAREST 0xC000u

/* The texture blend stages of the SiS 300 family (the STAGE values of
 * the Mesa driver). In stage 0, CF is the vertex color and CS the
 * texel of unit 0; in stage 1, CF is the result of stage 0 and CS the
 * texel of unit 1. */
#define STAGE0_C_CS 0xC1485000u
#define STAGE0_C_CFCS 0xA1705000u
#define STAGE0_A_AF 0x63230000u
#define STAGE0_A_AS 0xC3230000u
#define STAGE0_A_AFAS 0x63C30000u
#define STAGE1_C_CF 0xA1485000u
#define STAGE1_C_CFCS 0xA1785000u
#define STAGE1_A_AF 0xA3230000u
#define STAGE1_A_AFAS 0xA3E30000u

/* The TMUs of a texture combine (bit flags). */
enum { TMU_0 = 1, TMU_1 = 2 };

/* The engine draws a pixel whose center is on an edge for the two
 * triangles of the edge (a blend then does it two times). The driver
 * moves all the vertices by a small offset, thus the edges of a
 * usual model (vertices on whole or half pixels) do not go through the
 * centers of the pixels. */
#define EDGE_X (1.0f / 256.0f)
#define EDGE_Y (1.0f / 512.0f)

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE, COMBINE_DECAL };

/* The alpha of a textured triangle. */
enum { ALPHA_VERTEX, ALPHA_TEXTURE, ALPHA_PRODUCT };

/* The 3D state registers that the driver keeps, in the order of
 * last[]: S_ for the 6306 engine, S3_ for the SiS 300 engine. */
enum { S_ENABLE, S_Z_CNTL, S_ALPHA, S_FOG, S_BLEND, S_CLIP_TB, S_CLIP_LR, S_DST, S_TEX1, S_TEX2, S_COUNT };
static const uint16_t state_reg_6306[S_COUNT] = {R_ENABLE,  R_Z_CNTL,  R_ALPHA,    R_FOG,  R_BLEND,
                                                 R_CLIP_TB, R_CLIP_LR, R_DST_BASE, R_TEX1, R_TEX2};
enum {
  S3_ENABLE, S3_ENABLE2, S3_Z, S3_ALPHA, S3_DST_MASK, S3_DST, S3_BLEND, S3_CLIP_TB, S3_CLIP_LR,
  S3_TEX_SET0, S3_TEX_MIP0, S3_TEX_SET1, S3_TEX_MIP1, S3_COLOR0, S3_ALPHA0, S3_COLOR1, S3_ALPHA1, S3_COUNT
};
static const uint16_t state_reg_300[S3_COUNT] = {
    R3_ENABLE,  R3_ENABLE2, R3_Z_SET, R3_ALPHA, R3_DST_MASK, R3_DST_ADDR, R3_BLEND,
    R3_CLIP_TB, R3_CLIP_LR, R3_TEX_SET, R3_TEX_MIP, R3_TEX_SET + R3_TEX_UNIT, R3_TEX_MIP + R3_TEX_UNIT,
    R3_COLOR_STAGE0, R3_ALPHA_STAGE0, R3_COLOR_STAGE1, R3_ALPHA_STAGE1};
typedef char state_check[(int)S_COUNT <= (int)S3_COUNT ? 1 : -1];

/* The chips: the 6306 (SiS 530 and 620), the 6326, and the SiS 300
 * family. */
enum { CHIP_6306, CHIP_6326, CHIP_300 };

/* The texture that TexSource selected for a TMU. */
typedef struct {
  int on, wlog, hlog, large, small, mipmap, min_linear, mag_linear, clamp_s, clamp_t, alpha;
  uint32_t start;
} tex_unit;

/* The parts of the driver that are different for the two 3D engines. */
typedef struct {
  const uint16_t *state_reg; /* the registers of the state slots */
  int tmus, zshift;          /* zshift: 1 for a Z buffer of 15 bits */
  unsigned limits;           /* SGL_GLIDE_LIMIT_ flags */
  void (*setup)(void);       /* writes the fixed 3D state after the mode set */
  void (*triangle)(const sgl_gr_vertex *const *g);
  void (*source)(int tmu);   /* after a TexSource of tmu */
} sis_engine;

/* The state of the driver. */
static struct {
  const sis_engine *engine;
  sgl_pci_device pci;
  volatile uint8_t *lfb;  /* video memory */
  volatile uint8_t *regs; /* the MMIO window (64 KB) */
  uint32_t lfb_phys, memory;
  int open, width, height, stride, origin;
  uint32_t buffer[3]; /* the offsets of the color buffers */
  int buffers;        /* 3, or 2 when video memory is small */
  int back;           /* the color buffer that is drawn */
  int front;          /* the color buffer that is shown */
  uint32_t zbuffer, tex_min, tex_split; /* tex_split: the start of the memory of TMU 1 */
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, fog, color_combine, alpha_mode, color_mask, dither, tmu_combine;
  int blend_src, blend_dst, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color;
  int clip[4]; /* minx, miny, maxx, maxy (Glide coordinates) */
  tex_unit tex[2]; /* the textures of TMU 0 and TMU 1 */
  int bound[2];    /* the TMU whose texture each unit of a SiS 300 has (-1: none) */
  int tex_flush;   /* 1: clear the texture cache before the next triangle */
  int drawn;       /* 1: the SiS 300 has triangles after the last end of list */
  /* The values that the driver wrote last to the 3D state registers
   * (0xFFFFFFFF: unknown). */
  uint32_t last[S3_COUNT];
  uint16_t *shadow; /* the copy of a locked buffer */
  int lock_origin;
  int chip;
} ss;

/* The api that sgl_glide_sis filled: grGlideInit sets its limits for
 * the chip. */
static sgl_glide_api *sis_api;

/* The PCI IDs of the graphics of the SiS 530 and 620 chipsets, of the
 * SiS 6326, and of the SiS 300 and 305, 540, and 630 and 730. */
static const sgl_pci_id sis_ids[] = {{0x1039, 0x6306}, {0x1039, 0x6326}, {0x1039, 0x0300},
                                     {0x1039, 0x5300}, {0x1039, 0x6300}, {0, 0}};

/* The host tests define SGL_SIS_STORE to record each write. */
#ifndef SGL_SIS_STORE
#define SGL_SIS_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#define SGL_SIS_STORE16(addr, value) (*(volatile uint16_t *)(addr) = (value))
#define SGL_SIS_STORE8(addr, value) (*(volatile uint8_t *)(addr) = (value))
#define SGL_SIS_OUTB(port, value) outportb((port), (value))
#endif

/* Writes a 32-bit register. */
static void wr(uint32_t reg, uint32_t value) { SGL_SIS_STORE(ss.regs + reg, value); }

/* Reads a 32-bit register. */
static uint32_t rd(uint32_t reg) { return *(volatile uint32_t *)(ss.regs + reg); }

/* Writes a 16-bit register. */
static void wr16(uint32_t reg, uint16_t value) { SGL_SIS_STORE16(ss.regs + reg, value); }

/* Writes an 8-bit register. */
static void wr8(uint32_t reg, uint8_t value) { SGL_SIS_STORE8(ss.regs + reg, value); }

/* Waits until the triangle queue of the 6306 engine has a free entry,
 * or until the command queue of a SiS 300 has n free entries (the Mesa
 * driver keeps 20 entries free). Stops after about one second. */
static void slot(int n) {
  uint32_t start = sgl_dos_ms();
  if (ss.chip == CHIP_300) {
    while ((rd(R_2D_STATUS) & QUEUE_FREE) < (uint32_t)n + 20u && sgl_dos_ms() - start < 1000) {
    }
    return;
  }
  while (!(rd(R_FIRE) >> 16) && sgl_dos_ms() - start < 1000) {
  }
}

/* Waits until the 2D and the 3D engines are idle. On a SiS 300, first
 * ends the list of primitives, as mEndPrimitive of the Mesa driver.
 * Stops after about one second. */
static void idle(void) {
  uint32_t start = sgl_dos_ms();
  if (!ss.regs) return;
  if (ss.chip == CHIP_300) {
    if (ss.drawn) {
      wr8(R3_END_LIST, 0xFF);
      wr(R3_END_LIST2, 0xFFFFFFFFu);
      ss.drawn = 0;
    }
    /* The idle bits cover the 2D and the 3D engines. */
    while ((rd(R_2D_STATUS) & STATUS_2D_IDLE) != STATUS_2D_IDLE && sgl_dos_ms() - start < 1000) {
    }
    return;
  }
  while ((rd(R_FIRE) & STATUS_3D_IDLE) != STATUS_3D_IDLE && sgl_dos_ms() - start < 1000) {
  }
  if (ss.chip == CHIP_6326) {
    while ((rd(R6326_STATUS) & BUSY6326) && sgl_dos_ms() - start < 1000) {
    }
    return;
  }
  while ((rd(R_2D_STATUS) & STATUS_2D_IDLE) != STATUS_2D_IDLE && sgl_dos_ms() - start < 1000) {
  }
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return ss.origin == GR_ORIGIN_LOWER_LEFT ? (float)ss.height - y : y; }

static const sis_engine engine_6306, engine_300;

/* grGlideInit: finds the chipset graphics and maps the MMIO window
 * (BAR 1, 64 KB). */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&ss, 0, sizeof ss);
  if (!sgl_pci_find(sis_ids, 0, &ss.pci)) return;
  ss.chip = ss.pci.device == 0x6326 ? CHIP_6326 : ss.pci.device == 0x6306 ? CHIP_6306 : CHIP_300;
  ss.engine = ss.chip == CHIP_300 ? &engine_300 : &engine_6306;
  if (sis_api) sis_api->limits = ss.engine->limits;
  ss.lfb_phys = sgl_pci_bar(&ss.pci, 0);
  regs_phys = sgl_pci_bar(&ss.pci, 1);
  if (!ss.lfb_phys || !regs_phys) return;
  sgl_pci_write16(&ss.pci, 0x04, (uint16_t)(sgl_pci_read16(&ss.pci, 0x04) | 0x0003));
  ss.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, 0x10000ul);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with one TMU, as a Voodoo Graphics, or
 * with two TMUs on a SiS 300, as a Voodoo2 (GrHwConfiguration as
 * 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!ss.regs) return 0;
  hw[0] = 1;
  hw[1] = ss.engine->tmus == 2 ? GR_SSTTYPE_VOODOO2 : GR_SSTTYPE_VOODOO;
  hw[2] = 4;
  hw[3] = 2;
  hw[4] = ss.engine->tmus;
  return 1;
}

/* grSstSelect: there is one board. */
static void SGL_GLIDE_CALL gr_sst_select(int which) { (void)which; }

/* Gives the VBE mode of 16-bit color for a Glide resolution, and its
 * size in *w and *h, or -1. */
static int vbe_mode(int resolution, int *w, int *h) {
  switch (resolution) {
    case GR_RESOLUTION_320x200: *w = 320, *h = 200; return 0x10E;
    case GR_RESOLUTION_640x480: *w = 640, *h = 480; return 0x111;
    case GR_RESOLUTION_800x600: *w = 800, *h = 600; return 0x114;
    case GR_RESOLUTION_1024x768: *w = 1024, *h = 768; return 0x117;
    default: return -1;
  }
}

/* Forgets the values of the 3D state registers. */
static void forget(void) {
  int i;
  for (i = 0; i < S3_COUNT; i++) ss.last[i] = 0xFFFFFFFFu;
  ss.bound[0] = ss.bound[1] = -1;
}

/* Writes the 3D state register of slot i when its value changes. */
static void state(int i, uint32_t value) {
  if (ss.last[i] == value) return;
  ss.last[i] = value;
  wr(ss.engine->state_reg[i], value);
}

/* grClipWindow: the clip rectangle (the maxima are not in it). */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  ss.clip[0] = (int)minx, ss.clip[1] = (int)miny, ss.clip[2] = (int)maxx, ss.clip[3] = (int)maxy;
}

/* grSstWinOpen: sets the VBE mode, maps the frame buffer, divides
 * video memory and sets the 3D engine. 16-bit color only; the other
 * arguments are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t frame, need;
  int mode, w, h, i;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!ss.regs || ss.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 16) return 0;
  frame = ((uint32_t)info.stride * (uint32_t)h + 63u) & ~63u;
  ss.memory = sgl_vbe_memory();
  if (!ss.memory) ss.memory = 0x200000ul;
  /* The command queue of a SiS 300 has the last 512 KB. */
  if (ss.chip == CHIP_300) ss.memory -= QUEUE_BYTES;
  need = 3 * frame + 0x20000ul;
  if (need > ss.memory) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  if (info.lfb) ss.lfb_phys = info.lfb;
  ss.lfb = (volatile uint8_t *)sgl_map_physical(ss.lfb_phys, ss.memory);
  if (!ss.lfb) {
    sgl_vbe_text_mode();
    return 0;
  }
  ss.width = w, ss.height = h, ss.stride = info.stride, ss.origin = origin;
  /* Three color buffers when the textures keep 1 MB: the card draws
   * into the third while the monitor can still show the old front.
   * The display start must be on a row, thus a frame is a number of
   * rows when there are three buffers. */
  ss.buffers = need + frame + 0xC0000ul <= ss.memory ? 3 : 2;
  for (i = 0; i < ss.buffers; i++) ss.buffer[i] = (uint32_t)i * (uint32_t)info.stride * (uint32_t)h;
  ss.zbuffer = (ss.buffer[ss.buffers - 1] + (uint32_t)info.stride * (uint32_t)h + 63u) & ~63u;
  ss.tex_min = ss.zbuffer + frame;
  ss.tex_split = ss.engine->tmus == 2 ? (ss.tex_min + (ss.memory - ss.tex_min) / 2u) & ~63u : ss.memory;
  ss.front = 0;
  ss.back = 1;
  ss.clip[0] = 0, ss.clip[1] = 0, ss.clip[2] = w, ss.clip[3] = h;
  ss.depth_func = GR_CMP_LESS;
  ss.depth_mask = 1;
  ss.blend_src = GR_BLEND_ONE, ss.blend_dst = GR_BLEND_ZERO;
  ss.alpha_func = GR_CMP_ALWAYS;
  ss.color_mask = 1, ss.dither = 1, ss.tmu_combine = TMU_0;
  ss.open = 1;
  forget();
  ss.engine->setup();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* Writes the fixed 3D state of the 6306 engine. */
static void setup_6306(void) {
  idle();
  wr(R_PRIMITIVE, PRIMITIVE_TRIANGLE);
  wr(R_Z_BASE, ss.zbuffer);
  wr(R_DST_CNTL, (uint32_t)ss.stride | (DST_565 << 16) | (DST_ROP_COPY << 24));
  wr(R_TEX3, 0);
}

/* Sets the bits in value of the sequencer register index (port 3C4h)
 * of a SiS 300. */
static void sr_or(uint8_t index, uint8_t value) {
  SGL_SIS_OUTB(0x3C4, index);
  SGL_SIS_OUTB(0x3C5, (uint8_t)(inportb(0x3C5) | value));
}

/* Writes the sequencer register index of a SiS 300. */
static void sr_write(uint8_t index, uint8_t value) {
  SGL_SIS_OUTB(0x3C4, index);
  SGL_SIS_OUTB(0x3C5, value);
}

/* Sets the engines of a SiS 300 as SiSInitPCIetc and
 * SiSEnableTurboQueue of the X.Org driver do: the MMIO window, the 2D
 * and 3D engines, and the command queue of 512 KB at the end of video
 * memory. Then writes the fixed 3D state. */
static void setup_300(void) {
  uint32_t queue = (ss.memory + QUEUE_BYTES) / 0x10000u - 8u; /* the queue start in 64 KB units */
  sr_write(0x05, 0x86);                                        /* unlock the extended registers */
  sr_or(0x20, 0xA1);
  sr_or(0x1E, 0x5A);
  sr_write(0x26, (uint8_t)queue);
  SGL_SIS_OUTB(0x3C4, 0x27);
  SGL_SIS_OUTB(0x3C5, (uint8_t)((inportb(0x3C5) & 0xFCu) | 0xF0u | ((queue >> 8) & 3u)));
  idle();
  wr(R3_PRIMITIVE, PRIMITIVE3_TRIANGLE);
  wr(R3_Z_ADDR, ss.zbuffer);
  wr(R3_Z_MASK, 0xFFFFFFFFu);
  wr(R3_DST_SET, (uint32_t)ss.stride | DST3_565 | ROP3_COPY);
}

/* grSstWinClose: sets the text mode again and frees the frame buffer. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!ss.open) return;
  idle();
  sgl_vbe_text_mode();
  sgl_unmap_physical(ss.lfb);
  ss.lfb = NULL;
  free(ss.shadow);
  ss.shadow = NULL;
  ss.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (ss.regs) sgl_unmap_physical(ss.regs);
  memset(&ss, 0, sizeof ss);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Gives the first screen row of the clip window. */
static int clip_top(void) { return ss.origin == GR_ORIGIN_LOWER_LEFT ? ss.height - ss.clip[3] : ss.clip[1]; }

/* Fills the clip window of the buffer at the byte offset off with the
 * 16-bit value value, with the 2D engine (the first 2D engine on the
 * 6326), and waits for the end of the fill. */
static void fill(uint32_t off, uint16_t value) {
  int top = clip_top();
  int w = ss.clip[2] - ss.clip[0], h = ss.clip[3] - ss.clip[1];
  if (w <= 0 || h <= 0) return;
  idle();
  if (ss.chip == CHIP_6326) {
    /* SiSSetupForFillRectSolid and SiSSubsequentFillRectSolid of the
     * X.Org driver. */
    wr(R6326_BG, ROP6326_PAT_COPY | value);
    wr(R6326_FG, ROP6326_PAT_COPY | value);
    wr(R6326_PITCH, ((uint32_t)ss.stride << 16) | (uint32_t)ss.stride);
    wr(R6326_SIZE, ((uint32_t)(h - 1) << 16) | (uint32_t)(w * 2 - 1));
    wr(R6326_DST_ADDR, off + (uint32_t)top * (uint32_t)ss.stride + (uint32_t)ss.clip[0] * 2u);
    wr16(R6326_CMD, CMD6326_FILL);
    (void)rd(R6326_STATUS); /* as sisSETCMD of the X.Org driver */
    idle();
    return;
  }
  /* The SiS 300 family needs the color depth (sis_clear.c of the Mesa
   * driver). */
  if (ss.chip == CHIP_300) wr(R_SRC_PITCH, DEPTH_16);
  wr(R_DST_ADDR, off);
  wr(R_DST_PITCH, (uint32_t)ss.stride | (0x1FFFu << 16));
  wr(R_DST_Y_X, ((uint32_t)ss.clip[0] << 16) | (uint32_t)top);
  wr(R_RECT, ((uint32_t)h << 16) | (uint32_t)w);
  wr(R_PAT_FG, value);
  if (ss.chip == CHIP_300) {
    wr(R_CMD, CMD3_FILL);
    wr(R_2D_STATUS, 0xFFFFFFFFu); /* starts the command */
  } else {
    wr(R_CMD, CMD_FILL);
  }
  /* The 3D engine does not wait for the 2D engine. */
  idle();
}

/* Converts a Glide color (0xAARRGGBB) to a 5:6:5 pixel. */
static uint16_t pixel565(unsigned long c) {
  return (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
}

/* grBufferClear: fills the clip window of the back buffer with color,
 * and of the Z buffer with depth when the depth writes are on. The Z
 * buffer has 15 bits (16 bits on a SiS 300). */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  (void)alpha;
  if (!ss.open) return;
  fill(ss.buffer[ss.back], pixel565(color));
  if (ss.depth && ss.depth_mask) fill(ss.zbuffer, (uint16_t)((depth & 0xFFFFu) >> ss.engine->zshift));
}

/* Waits until the monitor starts the next frame: the end of the
 * vertical retrace (bit 3 of port 3DAh), then the next retrace. The
 * card reads a new display start at the retrace. */
static void next_frame(void) {
  uint32_t start = sgl_dos_ms();
  while ((inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
  while (!(inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
  }
}

/* grBufferSwap: shows the back buffer. With interval 1 or more, the
 * change waits for the vertical retrace. The next back buffer is a
 * buffer that the monitor does not show: with three buffers the one
 * that is not the old front; with two, the old front after the
 * monitor starts the new frame. */
static void SGL_GLIDE_CALL gr_buffer_swap(int interval) {
  int old = ss.front;
  if (!ss.open) return;
  idle();
  sgl_vbe_display_start((int)(ss.buffer[ss.back] / (uint32_t)ss.stride), interval > 0);
  ss.front = ss.back;
  if (ss.buffers == 3) {
    ss.back = 3 - ss.front - old;
  } else {
    if (interval > 0) next_frame();
    ss.back = old;
  }
}

/* Gives the fog visibility of a vertex (255 is no fog) from the Glide
 * fog table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= ss.fog_w[0]) return 255.0f - ss.fog_table[0];
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < ss.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 255.0f - ss.fog_table[GR_FOG_TABLE_SIZE - 1];
  f = (w - ss.fog_w[i - 1]) / (ss.fog_w[i] - ss.fog_w[i - 1]);
  return 255.0f - ((float)ss.fog_table[i - 1] + f * ((float)ss.fog_table[i] - (float)ss.fog_table[i - 1]));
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

/* The Glide blend factors as the blend codes of the engine (the
 * Direct3D blend values less one), for the source and for the
 * destination. The codes are 0 zero, 1 one, 2 source color, 3 one
 * minus source color, 4 source alpha, 5 one minus source alpha, 6
 * destination alpha, 7 one minus destination alpha, 8 destination
 * color, 9 one minus destination color and 10 the saturated source
 * alpha. Glide factor 2 is the destination color for the source, and
 * the source color for the destination. */
static const uint8_t blend_src_code[8] = {0, 4, 8, 6, 1, 5, 9, 7};
static const uint8_t blend_dst_code[8] = {0, 4, 2, 6, 1, 5, 3, 7};

/* Gives the log2 of the width and of the height of the largest level
 * of a texture in *wlog and *hlog. */
static void tex_size(const sgl_gr_texinfo *info, int *wlog, int *hlog) {
  int large = 8 - info->large_lod, aspect = info->aspect - GR_ASPECT_1x1;
  *wlog = aspect > 0 ? large - aspect : large;
  *hlog = aspect < 0 ? large + aspect : large;
  if (*wlog < 0) *wlog = 0;
  if (*hlog < 0) *hlog = 0;
}

/* Gives the log2 of the width (*w) and of the height (*h) of the level
 * of a texture whose long side is 2^n texels. wlog and hlog are the
 * sizes of the largest level, whose long side is 2^large texels. */
static void level_size(int n, int large, int wlog, int hlog, int *w, int *h) {
  *w = wlog - (large - n), *h = hlog - (large - n);
  if (*w < 0) *w = 0;
  if (*h < 0) *h = 0;
}

/* Gives the row pitch of a level in bytes: 2 bytes for each texel, at
 * least 4 bytes. */
static unsigned long level_pitch(int w) { return w ? 2ul << w : 4ul; }

/* Gives the bytes of the level of a texture whose long side is 2^n
 * texels, rounded up to 16 bytes. */
static unsigned long level_bytes(int n, int large, int wlog, int hlog) {
  int w, h;
  level_size(n, large, wlog, hlog, &w, &h);
  return ((level_pitch(w) << h) + 15ul) & ~15ul;
}

/* Gives the 13-bit clip value of v (a sign and 12 bits). */
static uint32_t clip13(int v) { return v < 0 ? 0x1000u | (uint32_t)(-v & 0xFFF) : (uint32_t)(v & 0xFFF); }

/* Writes the clip window to the state slots tb and lr: the first and
 * the last screen row, and the first and the last column. */
static void clip_state(int tb, int lr) {
  int top = clip_top(), bottom = top + (ss.clip[3] - ss.clip[1]) - 1;
  if (bottom < top || ss.clip[2] <= ss.clip[0]) top = 1, bottom = 0;
  state(tb, (clip13(top) << 13) | clip13(bottom));
  state(lr, (clip13(ss.clip[0]) << 13) | clip13(ss.clip[2] - 1));
}

/* Gives 1 when the blend is not (one, zero). */
static int blending(void) { return !(ss.blend_src == GR_BLEND_ONE && ss.blend_dst == GR_BLEND_ZERO); }

/* Gives the blend code of the Glide source factor of the color. */
static uint32_t blend_src(void) { return ss.blend_src == 0xF ? 10u : blend_src_code[ss.blend_src & 7]; /* 0xF: alpha saturate */ }

/* Gives the alpha of a textured triangle: the alpha combine, or the
 * vertex alpha for GL_DECAL. */
static int tex_alpha(void) { return ss.color_combine == COMBINE_DECAL ? ALPHA_VERTEX : ss.alpha_mode; }

/* Gives the scales of U and V of the texture t: in Glide, 256 is the
 * long side. */
static void tex_scale(const tex_unit *t, float *us, float *vs) {
  *us = (float)(1 << t->large) / ((float)(1 << t->wlog) * 256.0f);
  *vs = (float)(1 << t->large) / ((float)(1 << t->hlog) * 256.0f);
}

/* Gives the levels after the largest that a triangle uses with the
 * texture t: none without a mipmap. */
static int tex_levels(const tex_unit *t) { return t->mipmap && t->small < t->large ? t->large - t->small : 0; }

/* Writes the 3D state of a triangle on the 6306 engine: the target,
 * the clip window, the Z buffer, the texture of TMU 0, the fog, the
 * blend and the alpha test. */
static void triangle_state_6306(int textured) {
  const tex_unit *t = &ss.tex[0];
  uint32_t enable = EN_DRAW;
  if (ss.depth) enable |= EN_Z_TEST | (ss.depth_mask ? EN_Z_WRITE : 0u);
  if (blending()) enable |= EN_BLEND;
  if (ss.fog) enable |= EN_FOG;
  if (ss.alpha_func != GR_CMP_ALWAYS) enable |= EN_ALPHA_TEST;
  if (textured) {
    uint32_t tex1 = (t->clamp_s ? TEX_CLAMP_U : TEX_WRAP_U) | (t->clamp_t ? TEX_CLAMP_V : TEX_WRAP_V) |
                    ((t->alpha ? TEX_4444 : TEX_565) << TEX_FORMAT_SHIFT) | (t->mag_linear ? TEX_MAG_LINEAR : 0u);
    int alpha = tex_alpha(), levels = tex_levels(t);
    enable |= EN_TEXTURE | EN_PERSPECTIVE;
    if (levels) {
      tex1 |= t->min_linear ? TEX_MIN_LINEAR_MIP_NEAREST : TEX_MIN_MIP_NEAREST;
      tex1 |= (uint32_t)levels << TEX_LEVELS_SHIFT;
    } else if (t->min_linear) {
      tex1 |= TEX_MIN_LINEAR;
    }
    /* GL_DECAL of an RGB texture is the texture. */
    state(S_TEX1, tex1);
    state(S_TEX2, (ss.color_combine == COMBINE_MODULATE ? COMBINE_COLOR_MODULATE : COMBINE_COLOR_REPLACE) |
                      (alpha == ALPHA_TEXTURE   ? COMBINE_ALPHA_TEXTURE
                       : alpha == ALPHA_PRODUCT ? COMBINE_ALPHA_PRODUCT
                                                : COMBINE_ALPHA_VERTEX));
  }
  state(S_ENABLE, enable);
  state(S_Z_CNTL, (uint32_t)ss.stride | ((uint32_t)(ss.depth_func & 7) << 16) | (Z_FORMAT_16 << 20));
  state(S_ALPHA, ((uint32_t)(ss.alpha_func & 7) << 24) | ((uint32_t)(ss.alpha_ref & 0xFF) << 16));
  state(S_FOG, ss.fog_color | (1u << 24));
  state(S_BLEND, (blend_src() << 24) | ((uint32_t)blend_dst_code[ss.blend_dst & 7] << 28));
  clip_state(S_CLIP_TB, S_CLIP_LR);
  state(S_DST, ss.buffer[ss.back]);
}

/* Draws the triangle g[0..2] on the 6306 engine: the state, then the
 * three vertices, then TFIRE, which starts the triangle. U and V go
 * from 0 to 1 across the texture; the engine multiplies them by 1/W. */
static void triangle_6306(const sgl_gr_vertex *const *g) {
  int i, textured = ss.tex[0].on && ss.color_combine != COMBINE_COLOR;
  float us = 0.0f, vs = 0.0f;
  if (textured) tex_scale(&ss.tex[0], &us, &vs);
  slot(1);
  triangle_state_6306(textured);
  for (i = 0; i < 3; i++) {
    const sgl_gr_vertex *v = g[i];
    uint32_t r = R_VERTEX + (uint32_t)i * 32u;
    uint32_t vis = ss.fog ? byte(fog_visibility(v->oow)) : 255u;
    wr(r + V_FOG, vis << 24);
    wr(r + V_Z, float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65535.0f));
    wr(r + V_X, float_bits(v->x + EDGE_X));
    wr(r + V_Y, float_bits(screen_y(v->y) + EDGE_Y));
    wr(r + V_ARGB, (byte(v->a) << 24) | (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b));
    if (textured) {
      float w = v->tmu[0].oow;
      float inv = w != 0.0f ? 1.0f / w : 0.0f;
      wr(r + V_U, float_bits(v->tmu[0].sow * inv * us));
      wr(r + V_V, float_bits(v->tmu[0].tow * inv * vs));
      wr(r + V_W, float_bits(w));
    }
  }
  wr(R_FIRE, 0);
}

/* Gives the TMUs that a triangle on a SiS 300 uses: the TMUs of the
 * texture combine, when they have a texture. 0 is the vertex color. */
static int triangle_maps(void) {
  int on = (ss.tex[0].on ? TMU_0 : 0) | (ss.tex[1].on ? TMU_1 : 0);
  if (ss.color_combine == COMBINE_COLOR) return 0;
  return (ss.tmu_combine & on) == ss.tmu_combine ? ss.tmu_combine : 0;
}

/* Gives the texture pitch code of a SiS 300 for pitch bytes, as
 * TransferTexturePitch of the Mesa driver: the odd part of the pitch,
 * and the count of its low zero bits from bit 9. */
static uint32_t pitch_code(unsigned long pitch) {
  uint32_t zeros = 0;
  while (zeros < 15 && !(pitch & (1ul << zeros))) zeros++;
  return (uint32_t)(pitch >> zeros) | (zeros << 9);
}

/* Writes the addresses and the pitches of all the levels of the
 * texture of TMU t to unit u of a SiS 300, when the unit has another
 * texture. The texture cache is then not correct. */
static void bind_300(int u, int t) {
  const tex_unit *x = &ss.tex[t];
  uint32_t base = (uint32_t)u * R3_TEX_UNIT, off = x->start, pitch[10];
  int n, level;
  if (ss.bound[u] == t) return;
  ss.bound[u] = t;
  ss.tex_flush = 1;
  memset(pitch, 0, sizeof pitch);
  for (n = x->large, level = 0; n >= x->small && level < 10; n--, level++) {
    int w, h;
    level_size(n, x->large, x->wlog, x->hlog, &w, &h);
    wr(R3_TEX_ADDR + base + (uint32_t)level * 4u, off);
    pitch[level] = pitch_code(level_pitch(w));
    off += (uint32_t)level_bytes(n, x->large, x->wlog, x->hlog);
  }
  for (level = 0; level < 10; level += 2)
    wr(R3_TEX_PITCH + base + (uint32_t)level * 2u, (pitch[level] << 16) | pitch[level + 1]);
}

/* Writes the texture state of unit u of a SiS 300 for the texture of
 * TMU t: the size, the levels, wrap or clamp and the format, then the
 * filters. */
static void unit_state_300(int u, int t) {
  const tex_unit *x = &ss.tex[t];
  int levels = tex_levels(x);
  uint32_t mip = x->mag_linear ? MIP3_MAG_LINEAR : 0u;
  if (levels)
    mip |= x->min_linear ? MIP3_MIN_LINEAR_MIP_NEAREST : MIP3_MIN_MIP_NEAREST;
  else if (x->min_linear)
    mip |= MIP3_MIN_LINEAR;
  state(S3_TEX_SET0 + 2 * u, (x->alpha ? TEX3_4444 : TEX3_565) | (x->clamp_s ? TEX3_CLAMP_U : TEX3_WRAP_U) |
                                 (x->clamp_t ? TEX3_CLAMP_V : TEX3_WRAP_V) | ((uint32_t)levels << 8) |
                                 ((uint32_t)x->wlog << 4) | (uint32_t)x->hlog);
  state(S3_TEX_MIP0 + 2 * u, mip);
}

/* Writes the texture blend stages of a SiS 300 for n units (1 or 2).
 * Stage 0 gives the texel of unit 0, or the texel times the vertex
 * color for GL_MODULATE. With two units, stage 1 multiplies the result
 * by the texel of unit 1; with one, it keeps the result. The alpha is
 * the vertex alpha, the texel alpha, or their product, as the alpha
 * combine asks. */
static void stages_300(int n) {
  int alpha = tex_alpha();
  state(S3_COLOR0, ss.color_combine == COMBINE_MODULATE ? STAGE0_C_CFCS : STAGE0_C_CS);
  state(S3_ALPHA0, alpha == ALPHA_VERTEX ? STAGE0_A_AF : alpha == ALPHA_TEXTURE ? STAGE0_A_AS : STAGE0_A_AFAS);
  state(S3_COLOR1, n == 2 ? STAGE1_C_CFCS : STAGE1_C_CF);
  state(S3_ALPHA1, n == 2 && alpha != ALPHA_VERTEX ? STAGE1_A_AFAS : STAGE1_A_AF);
}

/* Writes the 3D state of a triangle on a SiS 300, with the values of
 * the Mesa driver: the enables, the Z buffer, the alpha test, the
 * color mask, the target, the blend, the clip window, and the textures
 * of the n units, whose TMUs are in unit[]. A changed texture first
 * clears the texture cache. */
static void triangle_state_300(const int *unit, int n) {
  uint32_t enable = EN3_TEX_CACHE | (ss.dither ? EN3_DITHER : 0u), enable2 = EN3_MIP_BIAS;
  int u;
  if (ss.depth) enable |= EN3_Z_TEST | (ss.depth_mask ? EN3_Z_WRITE : 0u);
  if (blending()) enable |= EN3_BLEND;
  if (ss.alpha_func != GR_CMP_ALWAYS) enable |= EN3_ALPHA_TEST;
  if (!ss.color_mask) enable2 |= EN3_COLOR_MASK | EN3_ALPHA_MASK;
  if (n) {
    enable |= EN3_TEXTURE | EN3_PERSPECTIVE | ((uint32_t)n << EN3_UNITS_SHIFT);
    for (u = 0; u < n; u++) unit_state_300(u, unit[u]);
    stages_300(n);
  }
  if (ss.tex_flush) {
    wr(R3_ENABLE, enable | EN3_TEX_CACHE_CLEAR);
    ss.last[S3_ENABLE] = 0xFFFFFFFFu;
    ss.tex_flush = 0;
  }
  state(S3_ENABLE, enable);
  state(S3_ENABLE2, enable2);
  state(S3_Z, (uint32_t)ss.stride | ((uint32_t)(ss.depth_func & 7) << 16));
  state(S3_ALPHA, ((uint32_t)(ss.alpha_func & 7) << 24) | ((uint32_t)(ss.alpha_ref & 0xFF) << 16));
  state(S3_DST_MASK, ss.color_mask ? 0xFFFFFFFFu : 0u);
  state(S3_DST, ss.buffer[ss.back]);
  state(S3_BLEND, blend_src() | ((uint32_t)blend_dst_code[ss.blend_dst & 7] << 4));
  clip_state(S3_CLIP_TB, S3_CLIP_LR);
}

/* Draws the triangle g[0..2] on a SiS 300, as the MMIO path of the
 * Mesa driver: the state, then for each vertex X, Y, Z (0 to 1), W,
 * the U and V of each unit, and the color last. The color of the
 * third vertex starts the triangle. The X and Y offsets of -0.5 are
 * the offsets of the Mesa driver. W is the 1/W of the first texture;
 * the engine multiplies U and V by it. */
static void triangle_300(const sgl_gr_vertex *const *g) {
  int unit[2], n = 0, maps = triangle_maps(), i, u;
  float us[2], vs[2];
  if (maps & TMU_0) unit[n++] = 0;
  if (maps & TMU_1) unit[n++] = 1;
  for (u = 0; u < n; u++) tex_scale(&ss.tex[unit[u]], &us[u], &vs[u]);
  slot(64);
  for (u = 0; u < n; u++) bind_300(u, unit[u]);
  triangle_state_300(unit, n);
  for (i = 0; i < 3; i++) {
    const sgl_gr_vertex *v = g[i];
    uint32_t r = R3_VERTEX + (uint32_t)i * V3_STRIDE;
    wr(r + V3_X, float_bits(v->x - 0.5f));
    wr(r + V3_Y, float_bits(screen_y(v->y) - 0.5f));
    wr(r + V3_Z, float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65535.0f));
    wr(r + V3_W, float_bits(n ? v->tmu[unit[0]].oow : v->oow));
    for (u = 0; u < n; u++) {
      float q = v->tmu[unit[u]].oow, inv = q != 0.0f ? 1.0f / q : 0.0f;
      wr(r + V3_U0 + (uint32_t)u * V3_UNIT, float_bits(v->tmu[unit[u]].sow * inv * us[u]));
      wr(r + V3_V0 + (uint32_t)u * V3_UNIT, float_bits(v->tmu[unit[u]].tow * inv * vs[u]));
    }
    wr(r + V3_ARGB, (byte(v->a) << 24) | (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b));
  }
  ss.drawn = 1;
}

/* grDrawTriangle: draws the triangle on the engine of the chip. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int i;
  if (!ss.open || (ss.depth && ss.depth_func == GR_CMP_NEVER) || ss.alpha_func == GR_CMP_NEVER) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -4096.0f && x < 4096.0f && y > -4096.0f && y < 4096.0f)) return;
  }
  ss.engine->triangle(g);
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
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { ss.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. The Glide compare codes are
 * the codes of the engine. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { ss.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { ss.depth_mask = on != 0; }

/* grColorMask: the color writes on or off. Only a SiS 300 can stop
 * them (see the limits). */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  ss.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or GL_DECAL (of an RGB texture only, see the
 * limits). */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    ss.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_BLEND)
    ss.color_combine = COMBINE_DECAL;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    ss.color_combine = COMBINE_MODULATE;
  else
    ss.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the alpha is the vertex alpha (LOCAL), the texture
 * alpha (SCALE_OTHER by ONE), or the texture alpha times the vertex
 * alpha (SCALE_OTHER by LOCAL). */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  if (func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    ss.alpha_mode = ALPHA_VERTEX;
  else if (factor == GR_COMBINE_FACTOR_LOCAL)
    ss.alpha_mode = ALPHA_PRODUCT;
  else
    ss.alpha_mode = ALPHA_TEXTURE;
}

/* grTexCombine: the combine of TMU 0 selects the TMUs of a SiS 300,
 * as glide.c sets it: its texture (LOCAL), the texture of TMU 1
 * (SCALE_OTHER by ONE), or the product of the two (SCALE_OTHER by
 * LOCAL). The 6306 engine uses TMU 0 only. */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)alpha_func, (void)alpha_factor, (void)rgb_invert, (void)alpha_invert;
  if (tmu != GR_TMU0) return;
  if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_LOCAL)
    ss.tmu_combine = TMU_0 | TMU_1;
  else if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_ONE)
    ss.tmu_combine = TMU_1;
  else
    ss.tmu_combine = TMU_0;
}

/* grAlphaBlendFunction: the blend factors of the color. */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  ss.blend_src = rgb_src, ss.blend_dst = rgb_dst;
}

/* grAlphaTestFunction: the alpha test. The Glide compare codes are the
 * codes of the engine. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { ss.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha that the test compares with. */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { ss.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { ss.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB). */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) { ss.fog_color = (uint32_t)color & 0xFFFFFFu; }

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    ss.fog_table[i] = table[i];
    ss.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: the dither on or off. The 6306 engine does not
 * dither. */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { ss.dither = mode != GR_DITHER_DISABLE; }

/* grTexMinAddress: the textures start after the Z buffer. On a SiS
 * 300, TMU 1 has the second half of the texture memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) { return tmu == GR_TMU1 ? ss.tex_split : ss.tex_min; }

/* grTexMaxAddress: the textures end at the end of video memory (at the
 * command queue on a SiS 300). */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) { return tmu == GR_TMU1 ? ss.memory : ss.tex_split; }

/* Gives the texture state of a Glide TMU. */
static tex_unit *tmu_unit(int tmu) { return &ss.tex[tmu == GR_TMU1]; }

/* grTexTextureMemRequired: the bytes of all the levels, the largest
 * first. */
static unsigned long SGL_GLIDE_CALL gr_tex_texture_mem_required(unsigned long even_odd, sgl_gr_texinfo *info) {
  int wlog, hlog, large = 8 - info->large_lod, small = 8 - info->small_lod, n;
  unsigned long size = 0;
  (void)even_odd;
  tex_size(info, &wlog, &hlog);
  for (n = large; n >= small; n--) size += level_bytes(n, large, wlog, hlog);
  return (size + 63ul) & ~63ul;
}

/* grTexDownloadMipMap: writes all the levels at start, the largest
 * first. RGB 565 and ARGB 4444 are the formats of the card. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int wlog, hlog, large = 8 - info->large_lod, small = 8 - info->small_lod, n;
  unsigned long off = start;
  (void)tmu, (void)even_odd;
  if (!ss.open || start + gr_tex_texture_mem_required(0, info) > ss.memory) return;
  tex_size(info, &wlog, &hlog);
  idle();
  ss.tex_flush = 1; /* new texels */
  for (n = large; n >= small; n--) {
    int w, h, x, y;
    unsigned long pitch;
    level_size(n, large, wlog, hlog, &w, &h);
    pitch = level_pitch(w);
    for (y = 0; y < 1 << h; y++) {
      volatile uint16_t *dst = (volatile uint16_t *)(ss.lfb + off + (unsigned long)y * pitch);
      for (x = 0; x < 1 << w; x++) dst[x] = *src++;
    }
    off += level_bytes(n, large, wlog, hlog);
  }
}

/* grTexSource: the texture of tmu. The engine of the chip then
 * writes its registers. */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  tex_unit *t = tmu_unit(tmu);
  (void)even_odd;
  t->on = 1;
  t->start = (uint32_t)start;
  t->large = 8 - info->large_lod;
  t->small = 8 - info->small_lod;
  t->alpha = info->format == GR_TEXFMT_ARGB_4444;
  tex_size(info, &t->wlog, &t->hlog);
  if (ss.open) ss.engine->source(tmu == GR_TMU1);
}

/* Writes the texture registers of the 6306 engine for TMU 0. Level 0
 * is the largest level. The pitch of a level is log2 (pitch / 4) from
 * bit 7. */
static void source_6306(int tmu) {
  const tex_unit *t = &ss.tex[0];
  int n, level;
  uint32_t off = t->start, pitch[10];
  if (tmu) return;
  memset(pitch, 0, sizeof pitch);
  idle();
  for (n = t->large, level = 0; n >= t->small && level < 10; n--, level++) {
    int w, h;
    level_size(n, t->large, t->wlog, t->hlog, &w, &h);
    wr(R_TEX_BASE + (uint32_t)level * 4u, off);
    pitch[level] = (uint32_t)(w ? w - 1 : 0) << 7;
    off += (uint32_t)level_bytes(n, t->large, t->wlog, t->hlog);
  }
  for (level = 0; level < 10; level += 2) wr(R_TEX_PITCH + (uint32_t)level * 2u, (pitch[level] << 16) | pitch[level + 1]);
  wr(R_TEX_SIZE, ((uint32_t)t->wlog << 28) | ((uint32_t)t->hlog << 24));
}

/* Notes that the units of a SiS 300 with the old texture of TMU tmu
 * must get the new texture: the next triangle writes it. */
static void source_300(int tmu) {
  int u;
  for (u = 0; u < 2; u++)
    if (ss.bound[u] == tmu) ss.bound[u] = -1;
}

/* grTexFilterMode: the filters for the minification and for the
 * magnification. */
static void SGL_GLIDE_CALL gr_tex_filter_mode(int tmu, int min, int mag) {
  tex_unit *t = tmu_unit(tmu);
  t->min_linear = min == GR_TEXTUREFILTER_BILINEAR;
  t->mag_linear = mag == GR_TEXTUREFILTER_BILINEAR;
}

/* grTexClampMode: wrap or clamp, for s and for t. */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  tex_unit *x = tmu_unit(tmu);
  x->clamp_s = s == GR_TEXTURECLAMP_CLAMP;
  x->clamp_t = t == GR_TEXTURECLAMP_CLAMP;
}

/* grTexMipMapMode: the nearest mipmap, or the largest level only. */
static void SGL_GLIDE_CALL gr_tex_mip_map_mode(int tmu, int mode, int lod_blend) {
  (void)lod_blend;
  tmu_unit(tmu)->mipmap = mode != GR_MIPMAP_DISABLE;
}

/* Gives the offset of the buffer of a lock: the front buffer, the back
 * buffer or the Z buffer. The rows have the same pitch. */
static uint32_t lock_buffer(int buffer) {
  if (buffer == GR_BUFFER_AUXBUFFER) return ss.zbuffer;
  return ss.buffer[buffer == GR_BUFFER_BACKBUFFER ? ss.back : ss.front];
}

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values of 16 bits), rows in the order of origin. A write
 * lock copies the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int x, y;
  uint32_t base;
  (void)type, (void)pixel_pipeline;
  if (!ss.open) return 0;
  if (!ss.shadow) ss.shadow = (uint16_t *)malloc((size_t)ss.width * (size_t)ss.height * 2u);
  if (!ss.shadow) return 0;
  idle();
  ss.lock_origin = origin;
  base = lock_buffer(buffer);
  /* A write lock reads the buffer too: grLfbUnlock writes all the
   * rows of the copy back to the card. */
  {
    for (y = 0; y < ss.height; y++) {
      int row = origin == GR_ORIGIN_LOWER_LEFT ? ss.height - 1 - y : y;
      const volatile uint16_t *p = (const volatile uint16_t *)(ss.lfb + base + (unsigned long)row * ss.stride);
      uint16_t *q = ss.shadow + (long)y * ss.width;
      if (buffer == GR_BUFFER_AUXBUFFER && ss.engine->zshift) {
        /* 15 bits to 16 bits. */
        for (x = 0; x < ss.width; x++) q[x] = (uint16_t)((p[x] << 1) | ((p[x] >> 14) & 1u));
      } else {
        for (x = 0; x < ss.width; x++) q[x] = p[x];
      }
    }
  }
  info->ptr = ss.shadow;
  info->stride = (unsigned long)ss.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int x, y;
  uint32_t base;
  if (!ss.open || !ss.shadow || type != GR_LFB_WRITE_ONLY) return 1;
  base = lock_buffer(buffer);
  for (y = 0; y < ss.height; y++) {
    int row = ss.lock_origin == GR_ORIGIN_LOWER_LEFT ? ss.height - 1 - y : y;
    volatile uint16_t *p = (volatile uint16_t *)(ss.lfb + base + (unsigned long)row * ss.stride);
    const uint16_t *q = ss.shadow + (long)y * ss.width;
    if (buffer == GR_BUFFER_AUXBUFFER && ss.engine->zshift) {
      for (x = 0; x < ss.width; x++) p[x] = (uint16_t)(q[x] >> 1);
    } else {
      for (x = 0; x < ss.width; x++) p[x] = q[x];
    }
  }
  return 1;
}

/* The 6306 engine (also of the 6326): one TMU, a Z buffer of 15 bits,
 * no color mask. */
static const sis_engine engine_6306 = {state_reg_6306, 1, 1, SGL_GLIDE_LIMIT_COLOR_MASK | SGL_GLIDE_LIMIT_DECAL,
                                       setup_6306, triangle_6306, source_6306};

/* The engine of the SiS 300 family: two TMUs, a Z buffer of 16 bits,
 * no fog (see the start of the file). */
static const sis_engine engine_300 = {state_reg_300, 2, 0, SGL_GLIDE_LIMIT_NO_FOG | SGL_GLIDE_LIMIT_DECAL,
                                      setup_300, triangle_300, source_300};

/* Fills api with the SiS driver (see softgl_glide.h). grGlideInit
 * sets the limits for the chip that it finds. */
int sgl_glide_sis(sgl_glide_api *api) {
  memset(api, 0, sizeof *api);
  sis_api = api;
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
  api->limits = SGL_GLIDE_LIMIT_COLOR_MASK | SGL_GLIDE_LIMIT_DECAL;
  return 1;
}

#endif
