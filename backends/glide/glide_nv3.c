/* glide_nv3.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine of an NVIDIA RIVA 128 or RIVA 128ZX card (NV3), for 32-bit
 * DOS. sgl_glide_nv3 fills an sgl_glide_api, and the Glide back end
 * (glide.c) uses it as it uses a Voodoo.
 *
 * The driver writes the methods of the graphics objects directly to
 * the FIFO of channel 0 (the PIO mode of the XFree86 riva driver). It
 * loads the fixed state of the XFree86 riva driver for the NV3: the
 * PFIFO, the PGRAPH, and the objects, the hash table and the DMA object
 * of video memory in the instance memory. That state has the D3D
 * triangle object (class 0x17) on subchannel 7, the clip object on
 * subchannel 1, and two surface objects (class 0x1C) for the color
 * buffer (surface 2) and the Z buffer (surface 3) of the triangles.
 *
 * For each triangle, the driver writes the three vertices (TLVERTEX:
 * the fog factor and the vertex indices, the color, x, y, z, 1/w, u and
 * v). The write of v of the third vertex draws the triangle. The color
 * buffers have 15-bit color (5:5:5), the only 16-bit format of the
 * card; the driver changes the pixels to and from RGB 565 in the LFB
 * locks. The Z buffer has 16 bits.
 *
 * The driver sets the limits of the table (SGL_GLIDE_LIMIT_), and
 * softgl then draws in software what the card cannot do:
 *
 * - Only square textures, and no mipmaps: the card uses the largest
 *   level of a texture.
 * - Only the blend (source alpha, 1 - source alpha).
 * - One alpha source, and no GL_DECAL of an RGBA texture.
 * - One texture unit.
 *
 * The register facts come from open source drivers and documents: the
 * XFree86 riva driver (riva_hw.c, riva_tbl.h), the Linux rivafb driver
 * (riva_hw.h) and envytools (rnndb/graph/nv3_3d.xml, nv3_pgraph.xml,
 * and the NV3 PGRAPH model in hwtest). The texel order of the textures
 * is not documented: the driver writes the swizzled order of the later
 * cards. No emulator has the card, and the driver is not tested.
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

/* A store of a 32-bit value to a register or to the FIFO. A test can
 * replace it to record the stores (tests/nv3.c). */
#ifndef SGL_NV_STORE
#define SGL_NV_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#endif

/* The units of the registers (byte offsets in PCI region 0). */
enum {
  U_PMC = 0x000000,
  U_PFIFO = 0x002000,
  U_PTIMER = 0x009000,
  U_PGRAPH = 0x400000,
  U_FIFO = 0x800000 /* the FIFO of channel 0: subchannel n at + 0x2000 n */
};

/* The instance memory (PRAMIN) is at 12 MB in PCI region 1, after video
 * memory. The driver uses its first 32 KB. */
#define PRAMIN_OFFSET 0xC00000ul
#define PRAMIN_SIZE 0x8000ul

/* A table of fixed state: the index of a 32-bit register in its unit,
 * and the value. */
typedef struct {
  uint16_t index;
  uint32_t value;
} fixed;

/* The fixed state of the XFree86 riva driver (riva_tbl.h) for the NV3
 * and 15-bit color. */
static const fixed table_pmc[] = {{0x0050, 0x00000000}, {0x0080, 0xFFFF00FF}, {0x0080, 0xFFFFFFFF}};
static const fixed table_ptimer[] = {
    {0x0080, 0x00000008}, {0x0084, 0x00000003}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}};
static const fixed table_pfifo[] = {
    {0x0140, 0x00000000}, {0x0480, 0x00000000}, {0x0490, 0x00000000}, {0x0494, 0x00000000}, {0x0481, 0x00000000},
    {0x0084, 0x00000000}, {0x0086, 0x00002000}, {0x0085, 0x00002200}, {0x0484, 0x00000000}, {0x049C, 0x00000000},
    {0x0104, 0x00000000}, {0x0108, 0x00000000}, {0x0100, 0x00000000}, {0x04A0, 0x00000000}, {0x04A4, 0x00000000},
    {0x04A8, 0x00000000}, {0x04AC, 0x00000000}, {0x04B0, 0x00000000}, {0x04B4, 0x00000000}, {0x04B8, 0x00000000},
    {0x04BC, 0x00000000}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}, {0x0480, 0x00000001}, {0x0490, 0x00000001},
    {0x0140, 0x00000001}};
static const fixed table_pgraph[] = {
    {0x0020, 0x1230001F}, {0x0021, 0x10113000}, {0x0022, 0x1131F101}, {0x0023, 0x0100F531}, {0x0060, 0x00000000},
    {0x0065, 0x00000000}, {0x0068, 0x00000000}, {0x0069, 0x00000000}, {0x006A, 0x00000000}, {0x006B, 0x00000000},
    {0x006C, 0x00000000}, {0x006D, 0x00000000}, {0x006E, 0x00000000}, {0x006F, 0x00000000}, {0x01A8, 0x00000000},
    {0x0440, 0xFFFFFFFF}, {0x0480, 0x00000001}, {0x01A0, 0x00000000}, {0x01A2, 0x00000000}, {0x018A, 0xFFFFFFFF},
    {0x0190, 0x00000000}, {0x0142, 0x00000000}, {0x0154, 0x00000000}, {0x0155, 0xFFFFFFFF}, {0x0156, 0x00000000},
    {0x0157, 0xFFFFFFFF}, {0x0064, 0x10010002}, {0x0050, 0x00000000}, {0x0051, 0x00000000}, {0x0040, 0xFFFFFFFF},
    {0x0041, 0xFFFFFFFF}, {0x0440, 0xFFFFFFFF}, {0x01A9, 0x00000001},
    /* 15-bit color */
    {0x01AA, 0x00002222}};
static const fixed table_pramin[] = {
    /* The DMA object of video memory (instance 0x140; its page table
     * follows). */
    {0x0500, 0x00010000}, {0x0501, 0x007FFFFF},
    /* The hash table: handle, then context (graphics, class, instance). */
    {0x0200, 0x80000000}, {0x0201, 0x00C20341}, {0x0204, 0x80000001}, {0x0205, 0x00C50342}, {0x0208, 0x80000002},
    {0x0209, 0x00C60343}, {0x020C, 0x80000003}, {0x020D, 0x00DC0348}, {0x0210, 0x80000004}, {0x0211, 0x00DC0349},
    {0x0214, 0x80000005}, {0x0215, 0x00DC034A}, {0x0218, 0x80000006}, {0x0219, 0x00DC034B}, {0x0240, 0x80000010},
    {0x0241, 0x00D10344}, {0x0244, 0x80000011}, {0x0245, 0x00D00345}, {0x0248, 0x80000012}, {0x0249, 0x00CC0346},
    {0x024C, 0x80000013}, {0x024D, 0x00D70347}, {0x0258, 0x80000016}, {0x0259, 0x00CA034C},
    /* The objects. */
    {0x0D05, 0x00000000}, {0x0D06, 0x00000000}, {0x0D07, 0x00000000}, {0x0D09, 0x00000000}, {0x0D0A, 0x00000000},
    {0x0D0B, 0x00000000}, {0x0D0D, 0x00000000}, {0x0D0E, 0x00000000}, {0x0D0F, 0x00000000}, {0x0D11, 0x00000000},
    {0x0D12, 0x00000000}, {0x0D13, 0x00000000}, {0x0D15, 0x00000000}, {0x0D16, 0x00000000}, {0x0D17, 0x00000000},
    {0x0D19, 0x00000000}, {0x0D1A, 0x00000000}, {0x0D1B, 0x00000000}, {0x0D1D, 0x00000140}, {0x0D1E, 0x00000000},
    {0x0D1F, 0x00000000}, {0x0D20, 0x10100200}, {0x0D21, 0x00000000}, {0x0D22, 0x00000000}, {0x0D23, 0x00000000},
    {0x0D24, 0x10210200}, {0x0D25, 0x00000000}, {0x0D26, 0x00000000}, {0x0D27, 0x00000000}, {0x0D28, 0x10420200},
    {0x0D29, 0x00000000}, {0x0D2A, 0x00000000}, {0x0D2B, 0x00000000}, {0x0D2C, 0x10830200}, {0x0D2D, 0x00000000},
    {0x0D2E, 0x00000000}, {0x0D2F, 0x00000000}, {0x0D31, 0x00000000}, {0x0D32, 0x00000000}, {0x0D33, 0x00000000},
    /* 15-bit color */
    {0x0D04, 0x10110200}, {0x0D08, 0x10110200}, {0x0D0C, 0x10110208}, {0x0D10, 0x10118200}, {0x0D14, 0x10110200},
    {0x0D18, 0x10110200}, {0x0D1C, 0x10419208}, {0x0D30, 0x10118200}};

/* The objects that the riva driver binds to the subchannels (RivaTableFIFO). */
static const uint32_t subchannel_object[8] = {0x80000000u, 0x80000001u, 0x80000002u, 0x80000010u,
                                              0x80000011u, 0x80000012u, 0x80000016u, 0x80000013u};

/* The handles of the objects that the driver uses. */
#define H_TRIANGLE 0x80000013u   /* class 0x17, on subchannel 7 */
#define H_SURF_COLOR 0x80000005u /* class 0x1C, surface 2 */
#define H_SURF_ZETA 0x80000006u  /* class 0x1C, surface 3 */

/* The subchannels. */
enum { SUB_CLIP = 1, SUB_TRIANGLE = 7 };

/* The methods of the objects. */
enum {
  M_OBJECT = 0x000,
  M_CLIP_POINT = 0x300, /* the clip object: y << 16 | x */
  M_CLIP_SIZE = 0x304,  /* h << 16 | w */
  M_SURF_OFFSET = 0x30C,
  M_TEX_OFFSET = 0x304, /* the triangle object */
  M_TEX_FORMAT = 0x308,
  M_TEX_FILTER = 0x30C,
  M_FOG_COLOR = 0x310,
  M_CONFIG = 0x314,
  M_ALPHA = 0x318,
  M_TLVERTEX = 0x1000 /* vertex n at + 0x20 n (0 to 127) */
};

/* The fields of a TLVERTEX. */
enum { V_FOG_INDEX = 0x00, V_COLOR = 0x04, V_X = 0x08, V_Y = 0x0C, V_Z = 0x10, V_RHW = 0x14, V_U = 0x18, V_V = 0x1C };

/* The values of TEX_FORMAT (the color of the texels). */
#define FMT_A4R4G4B4 2u
#define FMT_R5G6B5 3u

/* The values of CONFIG. */
#define CF_FILTER_LINEAR 2u /* the first order hold; 0 is the nearest texel */
#define CF_WRAP 1u
#define CF_CLAMP 3u
#define CF_COLOR_NORMAL (1u << 8)
#define CF_ALPHA_ONE (6u << 8) /* the source alpha is 1: no blend */
#define CF_CULL_NONE (1u << 12)
#define CF_WRITE_NEVER 0u
#define CF_WRITE_ALPHA 1u
#define CF_WRITE_ALPHA_Z 2u
#define CF_WRITE_Z 3u
#define CF_WRITE_ALWAYS 4u

/* The compare "always" of the card (the Glide codes plus 1). */
#define CMP_ALWAYS 8u

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE };

/* The state methods of the triangle, in the order of the methods. */
enum { S_OFFSET, S_FORMAT, S_FILTER, S_FOGCOLOR, S_CONFIG, S_ALPHA, S_COUNT };

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *lfb;    /* video memory (region 1) */
  volatile uint8_t *regs;   /* the registers (region 0, 16 MB) */
  volatile uint8_t *pramin; /* the instance memory (region 1 + 12 MB) */
  uint32_t lfb_phys, memory;
  unsigned fifo_free;  /* the free FIFO entries that the driver knows of */
  unsigned fifo_empty; /* the free FIFO entries of an empty FIFO */
  int open, width, height, stride, origin;
  uint32_t buffer[2]; /* the byte offsets of the color buffers */
  int back;           /* the color buffer that is drawn */
  uint32_t zbuffer, white, tex_min, tex_max;
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, color_mask, fog, color_combine, alpha_texture;
  int blend, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color; /* 0xRRGGBB */
  int clip[4];        /* minx, miny, maxx, maxy (Glide coordinates) */
  /* The texture that TexSource selected. */
  int textured, tex_log, tex_alpha, tex_linear;
  float tex_ss, tex_ts; /* the scales from S and T to 0 to 1 */
  uint32_t tex_addr, tex_wrap;
  /* The values that the driver wrote last to the state methods. */
  uint32_t last[S_COUNT];
  int known;
  uint16_t *lock; /* the copy of a locked buffer */
  int lock_origin;
} rv;

/* The PCI IDs of the RIVA 128 and the RIVA 128ZX (the vendor ID of
 * NVIDIA and SGS-Thomson). */
static const sgl_pci_id nv3_ids[] = {{0x12D2, 0x0018}, {0x12D2, 0x0019}, {0, 0}};

/* Reads a 32-bit register. */
static uint32_t rd(uint32_t reg) { return *(volatile uint32_t *)(rv.regs + reg); }

/* Writes a 32-bit register. */
static void wr(uint32_t reg, uint32_t value) { SGL_NV_STORE(rv.regs + reg, value); }

/* Writes the table of fixed state t of n entries to the unit at unit. */
static void load(uint32_t unit, const fixed *t, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) wr(unit + 4u * t[i].index, t[i].value);
}

/* Writes the table of fixed state t of n entries to the instance
 * memory. */
static void load_pramin(const fixed *t, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) SGL_NV_STORE(rv.pramin + 4u * t[i].index, t[i].value);
}

/* Gives the free entries of the FIFO: the 16-bit FifoFree of
 * subchannel 0 counts bytes. */
static unsigned fifo_free(void) { return (unsigned)(*(volatile uint16_t *)(rv.regs + U_FIFO + 0x10) >> 2); }

/* Waits until the FIFO has n free entries. Stops after about one
 * second. */
static void fifo(unsigned n) {
  uint32_t start;
  if (rv.fifo_free >= n) {
    rv.fifo_free -= n;
    return;
  }
  start = sgl_dos_ms();
  do
    rv.fifo_free = fifo_free();
  while (rv.fifo_free < n && sgl_dos_ms() - start < 1000);
  rv.fifo_free = rv.fifo_free >= n ? rv.fifo_free - n : 0;
}

/* Writes the method mthd of the object on subchannel sub. The caller
 * reserved the FIFO entry. */
static void method(int sub, uint32_t mthd, uint32_t value) {
  SGL_NV_STORE(rv.regs + U_FIFO + 0x2000u * (uint32_t)sub + mthd, value);
}

/* Waits until the card has done all the commands: the FIFO is empty and
 * the PGRAPH is not busy. Stops after about one second. */
static void idle(void) {
  uint32_t start = sgl_dos_ms();
  if (!rv.regs) return;
  while ((fifo_free() < rv.fifo_empty || (rd(U_PGRAPH + 0x6B0) & 1)) && sgl_dos_ms() - start < 1000) {
  }
  rv.fifo_free = 0;
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return rv.origin == GR_ORIGIN_LOWER_LEFT ? (float)rv.height - y : y; }

/* grGlideInit: finds the card, enables its memory space and maps the
 * registers (region 0, 16 MB) and the instance memory. */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&rv, 0, sizeof rv);
  if (!sgl_pci_find(nv3_ids, 0, &rv.pci)) return;
  regs_phys = sgl_pci_bar(&rv.pci, 0);
  rv.lfb_phys = sgl_pci_bar(&rv.pci, 1);
  if (!regs_phys || !rv.lfb_phys) return;
  sgl_pci_write16(&rv.pci, 0x04, (uint16_t)(sgl_pci_read16(&rv.pci, 0x04) | 0x0002));
  rv.pramin = (volatile uint8_t *)sgl_map_physical(rv.lfb_phys + PRAMIN_OFFSET, PRAMIN_SIZE);
  if (!rv.pramin) return;
  rv.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, 0x1000000ul);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with one TMU, as a Voodoo Graphics
 * (GrHwConfiguration as 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!rv.regs) return 0;
  hw[0] = 1;
  hw[1] = GR_SSTTYPE_VOODOO;
  hw[2] = 4;
  hw[3] = 2;
  hw[4] = 1;
  return 1;
}

/* grSstSelect: there is one board. */
static void SGL_GLIDE_CALL gr_sst_select(int which) { (void)which; }

/* Gives the VBE mode of 15-bit color for a Glide resolution, and its
 * size in *w and *h, or -1. */
static int vbe_mode(int resolution, int *w, int *h) {
  switch (resolution) {
    case GR_RESOLUTION_320x200: *w = 320, *h = 200; return 0x10D;
    case GR_RESOLUTION_640x480: *w = 640, *h = 480; return 0x110;
    case GR_RESOLUTION_800x600: *w = 800, *h = 600; return 0x113;
    case GR_RESOLUTION_1024x768: *w = 1024, *h = 768; return 0x116;
    default: return -1;
  }
}

/* Gives the top screen row of the clip window. */
static int clip_top(void) { return rv.origin == GR_ORIGIN_LOWER_LEFT ? rv.height - rv.clip[3] : rv.clip[1]; }

/* Writes the clip window to the clip object. */
static void write_clip(void) {
  fifo(2);
  method(SUB_CLIP, M_CLIP_POINT, ((uint32_t)clip_top() << 16) | (uint32_t)rv.clip[0]);
  method(SUB_CLIP, M_CLIP_SIZE,
         ((uint32_t)(rv.clip[3] - rv.clip[1]) << 16) | (uint32_t)(rv.clip[2] - rv.clip[0]));
}

/* grClipWindow: the clip rectangle (the maxima are not in it). */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  rv.clip[0] = (int)minx, rv.clip[1] = (int)miny, rv.clip[2] = (int)maxx, rv.clip[3] = (int)maxy;
  if (rv.open) write_clip();
}

/* Sets the offset of a surface: binds its surface object to subchannel
 * 7, writes the offset, and binds the triangle object again (as the
 * riva driver does). The triangle state is then written again. */
static void surface(uint32_t handle, uint32_t offset) {
  fifo(3);
  method(SUB_TRIANGLE, M_OBJECT, handle);
  method(SUB_TRIANGLE, M_SURF_OFFSET, offset);
  method(SUB_TRIANGLE, M_OBJECT, H_TRIANGLE);
  rv.known = 0;
}

/* Loads the fixed state (PMC, PTIMER, PFIFO, the objects, PGRAPH) as
 * the XFree86 driver does for 15-bit color, binds the objects to the
 * subchannels, and sets the surfaces and the clip window. */
static void setup(void) {
  uint32_t i;
  load(U_PMC, table_pmc, sizeof table_pmc / sizeof table_pmc[0]);
  load(U_PTIMER, table_ptimer, sizeof table_ptimer / sizeof table_ptimer[0]);
  load(U_PFIFO, table_pfifo, sizeof table_pfifo / sizeof table_pfifo[0]);
  load_pramin(table_pramin, sizeof table_pramin / sizeof table_pramin[0]);
  /* The page table of the DMA object: 8 MB of video memory. */
  for (i = 0; i < 0x800; i++) SGL_NV_STORE(rv.pramin + 4u * (0x502u + i), (i << 12) | 3u);
  load(U_PGRAPH, table_pgraph, sizeof table_pgraph / sizeof table_pgraph[0]);
  for (i = 0; i < 4; i++) {
    wr(U_PGRAPH + 0x630 + 4u * i, 0);
    wr(U_PGRAPH + 0x650 + 4u * i, (uint32_t)rv.stride);
  }
  rv.fifo_empty = fifo_free();
  rv.fifo_free = 0;
  fifo(8);
  for (i = 0; i < 8; i++) method((int)i, M_OBJECT, subchannel_object[i]);
  surface(H_SURF_ZETA, rv.zbuffer);
  surface(H_SURF_COLOR, rv.buffer[rv.back]);
  write_clip();
  idle();
}

/* grSstWinOpen: sets the VBE mode, maps the frame buffer, divides
 * video memory and sets the engine. 15-bit color only; the other
 * arguments are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t frame, top;
  int mode, w, h;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!rv.regs || rv.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 15) return 0;
  frame = ((uint32_t)info.stride * (uint32_t)h + 0xFFFu) & ~0xFFFu;
  rv.memory = sgl_vbe_memory();
  if (!rv.memory) rv.memory = 0x400000ul;
  /* The surfaces must be in the first 4 MB. On a card of 4 MB, the top
   * 64 KB hold the instance memory and the cursor. */
  top = rv.memory > 0x400000ul ? 0x400000ul : rv.memory - 0x10000ul;
  if (3 * frame + 0x10000ul > top || info.stride & 15) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  if (info.lfb) rv.lfb_phys = info.lfb;
  rv.lfb = (volatile uint8_t *)sgl_map_physical(rv.lfb_phys, rv.memory);
  if (!rv.lfb) {
    sgl_vbe_text_mode();
    return 0;
  }
  rv.width = w, rv.height = h, rv.stride = info.stride, rv.origin = origin;
  rv.buffer[0] = 0;
  rv.buffer[1] = frame;
  rv.zbuffer = 2 * frame;
  rv.white = 3 * frame; /* a texture of one white texel */
  rv.tex_min = rv.white + 0x100u;
  rv.tex_max = top;
  *(volatile uint16_t *)(rv.lfb + rv.white) = 0xFFFFu;
  rv.back = 1;
  rv.clip[0] = 0, rv.clip[1] = 0, rv.clip[2] = w, rv.clip[3] = h;
  rv.depth_func = GR_CMP_LESS;
  rv.depth_mask = 1;
  rv.color_mask = 1;
  rv.alpha_func = GR_CMP_ALWAYS;
  rv.open = 1;
  setup();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* grSstWinClose: sets the text mode again and frees the frame buffer. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!rv.open) return;
  idle();
  sgl_vbe_text_mode();
  sgl_unmap_physical(rv.lfb);
  rv.lfb = NULL;
  free(rv.lock);
  rv.lock = NULL;
  rv.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (rv.regs) sgl_unmap_physical(rv.regs);
  if (rv.pramin) sgl_unmap_physical(rv.pramin);
  memset(&rv, 0, sizeof rv);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Gives the fog visibility of a vertex (255 is no fog) from the Glide
 * fog table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= rv.fog_w[0]) return 255.0f - rv.fog_table[0];
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < rv.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 255.0f - rv.fog_table[GR_FOG_TABLE_SIZE - 1];
  f = (w - rv.fog_w[i - 1]) / (rv.fog_w[i] - rv.fog_w[i - 1]);
  return 255.0f - ((float)rv.fog_table[i - 1] + f * ((float)rv.fog_table[i] - (float)rv.fog_table[i - 1]));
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

/* Gives the values of the state methods (TEX_OFFSET to ALPHA) for a
 * triangle in s. The compare codes of the card are the Glide codes
 * plus 1. The write enables of the card do the Z test, the alpha test
 * and the color mask. Without a blend, the source alpha is 1 (unless
 * the alpha test needs the alpha). */
static void triangle_state(int textured, uint32_t *s) {
  int alpha_test = rv.alpha_func != GR_CMP_ALWAYS;
  uint32_t write = alpha_test ? (rv.depth ? CF_WRITE_ALPHA_Z : CF_WRITE_ALPHA) : (rv.depth ? CF_WRITE_Z : CF_WRITE_ALWAYS);
  uint32_t zfunc = rv.depth ? (uint32_t)((rv.depth_func & 7) + 1) : CMP_ALWAYS;
  uint32_t cwrite = rv.color_mask ? write : CF_WRITE_NEVER, zwrite = rv.depth && rv.depth_mask ? write : CF_WRITE_NEVER;
  s[S_FOGCOLOR] = rv.fog_color;
  s[S_ALPHA] = ((uint32_t)((rv.alpha_func & 7) + 1) << 8) | (uint32_t)(rv.alpha_ref & 0xFF);
  s[S_FILTER] = 0;
  s[S_CONFIG] = CF_CULL_NONE | (zfunc << 16) | (zwrite << 20) | (cwrite << 24) |
                (rv.blend || alpha_test ? CF_COLOR_NORMAL : CF_ALPHA_ONE);
  if (textured) {
    s[S_OFFSET] = rv.tex_addr;
    s[S_FORMAT] = ((rv.tex_alpha ? FMT_A4R4G4B4 : FMT_R5G6B5) << 20) | ((uint32_t)rv.tex_log << 24) |
                  ((uint32_t)rv.tex_log << 28);
    s[S_CONFIG] |= rv.tex_wrap | (rv.tex_linear ? CF_FILTER_LINEAR : 0u);
  } else {
    /* The white texel, modulated by the vertex color. */
    s[S_OFFSET] = rv.white;
    s[S_FORMAT] = FMT_R5G6B5 << 20;
    s[S_CONFIG] |= (CF_WRAP << 4) | (CF_WRAP << 6);
  }
}

/* Writes the state methods of the triangle when one of them changes. */
static void write_state(int textured) {
  uint32_t s[S_COUNT];
  int i;
  triangle_state(textured, s);
  if (rv.known && !memcmp(s, rv.last, sizeof s)) return;
  fifo(S_COUNT);
  for (i = 0; i < S_COUNT; i++) method(SUB_TRIANGLE, M_TEX_OFFSET + 4u * (uint32_t)i, s[i]);
  memcpy(rv.last, s, sizeof s);
  rv.known = 1;
}

/* Writes the vertex v to the vertex slot slot (0 to 2) with the vertex
 * indices of the first triangle in tri (I0 to I2: bits 0 to 11; I0 is
 * the slot), and the fog factor in bits 24 to 31. The second triangle
 * (I3 to I5) has three equal indices: the card does not draw it. When
 * the three indices are different, the write of V draws the triangle. A
 * texture modulates the color of the vertex: GL_REPLACE uses a white
 * vertex color. */
static void vertex(int slot, uint32_t tri, const sgl_gr_vertex *v, int textured) {
  uint32_t m = M_TLVERTEX + 0x20u * (uint32_t)slot;
  uint32_t vis = rv.fog ? byte(fog_visibility(v->oow)) : 255u;
  uint32_t rgb = (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b), a = byte(v->a);
  float w = v->oow > 0.0f ? v->oow : 1e-6f;
  if (textured && rv.color_combine == COMBINE_REPLACE) rgb = 0xFFFFFFu;
  if (textured && rv.alpha_texture) a = 255u;
  method(SUB_TRIANGLE, m + V_FOG_INDEX, tri | ((uint32_t)slot * 0x111000u) | (vis << 24));
  method(SUB_TRIANGLE, m + V_COLOR, (a << 24) | rgb);
  method(SUB_TRIANGLE, m + V_X, float_bits(v->x));
  method(SUB_TRIANGLE, m + V_Y, float_bits(screen_y(v->y)));
  method(SUB_TRIANGLE, m + V_Z, float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65536.0f));
  method(SUB_TRIANGLE, m + V_RHW, float_bits(w));
  method(SUB_TRIANGLE, m + V_U, float_bits(textured ? v->tmu[0].sow / w * rv.tex_ss : 0.0f));
  method(SUB_TRIANGLE, m + V_V, float_bits(textured ? v->tmu[0].tow / w * rv.tex_ts : 0.0f));
}

/* grDrawTriangle: writes the state and the three vertices to the slots
 * 0, 1 and 2. The third vertex has the indices 2, 0 and 1, and draws
 * the triangle. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int i, textured;
  if (!rv.open || (rv.depth && rv.depth_func == GR_CMP_NEVER) || rv.alpha_func == GR_CMP_NEVER) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -2048.0f && x < 2048.0f && y > -2048.0f && y < 2048.0f)) return;
  }
  textured = rv.textured && rv.color_combine != COMBINE_COLOR;
  write_state(textured);
  fifo(3 * 8);
  vertex(0, 0x000u, g[0], textured);
  vertex(1, 0x111u, g[1], textured);
  vertex(2, 0x102u, g[2], textured);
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

/* grBufferClear: draws a quad of color over the clip window, with the Z
 * compare ALWAYS and the Z writes of depth when the depth writes are
 * on. The write enables of the card keep the color when the color
 * writes are off. */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  sgl_gr_vertex q[4];
  int save_depth = rv.depth, save_func = rv.depth_func, save_textured = rv.textured, save_blend = rv.blend;
  int save_alpha = rv.alpha_func, save_fog = rv.fog, i;
  if (!rv.open || (!rv.color_mask && !(rv.depth && rv.depth_mask))) return;
  memset(q, 0, sizeof q);
  q[0].x = q[3].x = (float)rv.clip[0];
  q[1].x = q[2].x = (float)rv.clip[2];
  q[0].y = q[1].y = (float)rv.clip[1];
  q[2].y = q[3].y = (float)rv.clip[3];
  for (i = 0; i < 4; i++) {
    q[i].r = (float)((color >> 16) & 0xFF), q[i].g = (float)((color >> 8) & 0xFF), q[i].b = (float)(color & 0xFF);
    q[i].a = (float)(alpha & 0xFF);
    q[i].ooz = (float)(depth & 0xFFFFu);
    q[i].oow = 1.0f;
  }
  rv.depth = rv.depth && rv.depth_mask;
  rv.depth_func = GR_CMP_ALWAYS;
  rv.textured = 0;
  rv.blend = 0;
  rv.alpha_func = GR_CMP_ALWAYS;
  rv.fog = 0;
  quad(q);
  rv.depth = save_depth, rv.depth_func = save_func, rv.textured = save_textured, rv.blend = save_blend;
  rv.alpha_func = save_alpha, rv.fog = save_fog;
}

/* grBufferSwap: shows the back buffer, then draws into the old front
 * buffer. With interval 1 or more, the change waits for the vertical
 * retrace, and the driver waits until the monitor shows the new
 * buffer. */
static void SGL_GLIDE_CALL gr_buffer_swap(int interval) {
  uint32_t start;
  if (!rv.open) return;
  idle();
  sgl_vbe_display_start((int)(rv.buffer[rv.back] / (uint32_t)rv.stride), interval > 0);
  if (interval > 0) {
    start = sgl_dos_ms();
    while ((inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
    }
    while (!(inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
    }
  }
  rv.back ^= 1;
  surface(H_SURF_COLOR, rv.buffer[rv.back]);
}

/* grDepthBufferMode: the Z buffer on or off. */
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { rv.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { rv.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { rv.depth_mask = on != 0; }

/* grColorMask: the color writes. The alpha is not in the frame. */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  rv.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE, also GL_DECAL of an RGB texture), or the texture
 * times the vertex color (GL_MODULATE). */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    rv.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    rv.color_combine = COMBINE_MODULATE;
  else
    rv.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the texture alpha alone makes the vertex alpha 1. */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  rv.alpha_texture = func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_ONE;
}

/* grTexCombine: the driver uses one texture unit. */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)tmu, (void)rgb_func, (void)rgb_factor, (void)alpha_func, (void)alpha_factor, (void)rgb_invert,
      (void)alpha_invert;
}

/* grAlphaBlendFunction: the blend (source alpha, 1 - source alpha) or
 * no blend (see the limits). */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  rv.blend = !(rgb_src == GR_BLEND_ONE && rgb_dst == GR_BLEND_ZERO);
}

/* grAlphaTestFunction: the alpha test compare. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { rv.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha test reference (0 to 255). */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { rv.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { rv.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB), as FOG_COLOR keeps it. */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) { rv.fog_color = (uint32_t)color & 0xFFFFFFu; }

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    rv.fog_table[i] = table[i];
    rv.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: the card always dithers. */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { (void)mode; }

/* grTexMinAddress: the textures start after the Z buffer and the white
 * texel. */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) {
  (void)tmu;
  return rv.tex_min;
}

/* grTexMaxAddress: the textures end at 4 MB, or before the instance
 * memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) {
  (void)tmu;
  return rv.tex_max;
}

/* Gives the log2 of the long side of the largest level of a texture.
 * The card takes only square textures (see the limits). */
static int tex_log(const sgl_gr_texinfo *info) {
  int large = 8 - info->large_lod;
  return large < 0 ? 0 : large;
}

/* grTexTextureMemRequired: the bytes of the largest level, the only
 * level that the driver uses, in units of 256 bytes. */
static unsigned long SGL_GLIDE_CALL gr_tex_texture_mem_required(unsigned long even_odd, sgl_gr_texinfo *info) {
  int k = tex_log(info);
  (void)even_odd;
  return ((2ul << (2 * k)) + 255ul) & ~255ul;
}

/* Gives the texel index of (x, y) in a swizzled square texture of 2^k
 * x 2^k texels: the bits of x and y alternate (x in the even bits). */
static unsigned long swizzle(unsigned x, unsigned y, int k) {
  unsigned long index = 0;
  int i;
  for (i = 0; i < k; i++) {
    index |= (unsigned long)((x >> i) & 1u) << (2 * i);
    index |= (unsigned long)((y >> i) & 1u) << (2 * i + 1);
  }
  return index;
}

/* grTexDownloadMipMap: writes the largest level at start in the
 * swizzled order (16 bits for each texel). RGB 565 and ARGB 4444 are
 * formats of the card. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int k = tex_log(info);
  unsigned x, y;
  (void)tmu, (void)even_odd;
  if (!rv.open || info->aspect != GR_ASPECT_1x1 || start < rv.tex_min ||
      start + gr_tex_texture_mem_required(0, info) > rv.tex_max)
    return;
  idle();
  for (y = 0; y < 1u << k; y++)
    for (x = 0; x < 1u << k; x++) *(volatile uint16_t *)(rv.lfb + start + 2ul * swizzle(x, y, k)) = *src++;
}

/* grTexSource: the texture that the triangles use. In Glide, 256 is the
 * long side of the texture (2^(8 - large_lod) texels). */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  (void)tmu, (void)even_odd;
  rv.tex_log = tex_log(info);
  rv.textured = 1;
  rv.tex_ss = rv.tex_ts = 1.0f / 256.0f;
  rv.tex_alpha = info->format == GR_TEXFMT_ARGB_4444;
  rv.tex_addr = (uint32_t)start;
}

/* grTexFilterMode: the bilinear filter when the magnification or the
 * minification asks for it. */
static void SGL_GLIDE_CALL gr_tex_filter_mode(int tmu, int min, int mag) {
  (void)tmu;
  rv.tex_linear = min == GR_TEXTUREFILTER_BILINEAR || mag == GR_TEXTUREFILTER_BILINEAR;
}

/* grTexClampMode: wrap or clamp, for u (bits 4 and 5 of CONFIG) and for
 * v (bits 6 and 7). */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  (void)tmu;
  rv.tex_wrap = ((s == GR_TEXTURECLAMP_CLAMP ? CF_CLAMP : CF_WRAP) << 4) |
                ((t == GR_TEXTURECLAMP_CLAMP ? CF_CLAMP : CF_WRAP) << 6);
}

/* grTexMipMapMode: the driver uses the largest level only. */
static void SGL_GLIDE_CALL gr_tex_mip_map_mode(int tmu, int mode, int lod_blend) {
  (void)tmu, (void)mode, (void)lod_blend;
}

/* Gives the offset of the buffer of a lock: the front buffer, the back
 * buffer or the Z buffer. The rows have the same pitch. */
static uint32_t lock_buffer(int buffer) {
  if (buffer == GR_BUFFER_AUXBUFFER) return rv.zbuffer;
  return rv.buffer[buffer == GR_BUFFER_BACKBUFFER ? rv.back : rv.back ^ 1];
}

/* Gives the RGB 565 pixel of an RGB 555 pixel of the card. */
static uint16_t from_555(uint16_t p) {
  return (uint16_t)(((p & 0x7FE0u) << 1) | ((p >> 4) & 0x20u) | (p & 0x1Fu));
}

/* Gives the RGB 555 pixel of the card of an RGB 565 pixel. */
static uint16_t to_555(uint16_t p) { return (uint16_t)(((p >> 1) & 0x7FE0u) | (p & 0x1Fu)); }

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values of 16 bits), rows in the order of origin. A write
 * lock copies the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int x, y, color = buffer != GR_BUFFER_AUXBUFFER;
  uint32_t base;
  (void)pixel_pipeline;
  if (!rv.open) return 0;
  if (!rv.lock) rv.lock = (uint16_t *)malloc((size_t)rv.width * (size_t)rv.height * 2u);
  if (!rv.lock) return 0;
  idle();
  rv.lock_origin = origin;
  base = lock_buffer(buffer);
  if (type == GR_LFB_READ_ONLY) {
    for (y = 0; y < rv.height; y++) {
      int row = origin == GR_ORIGIN_LOWER_LEFT ? rv.height - 1 - y : y;
      const volatile uint16_t *p = (const volatile uint16_t *)(rv.lfb + base + (unsigned long)row * rv.stride);
      uint16_t *q = rv.lock + (long)y * rv.width;
      for (x = 0; x < rv.width; x++) q[x] = color ? from_555(p[x]) : p[x];
    }
  }
  info->ptr = rv.lock;
  info->stride = (unsigned long)rv.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int x, y, color = buffer != GR_BUFFER_AUXBUFFER;
  uint32_t base;
  if (!rv.open || !rv.lock || type != GR_LFB_WRITE_ONLY) return 1;
  base = lock_buffer(buffer);
  for (y = 0; y < rv.height; y++) {
    int row = rv.lock_origin == GR_ORIGIN_LOWER_LEFT ? rv.height - 1 - y : y;
    volatile uint16_t *p = (volatile uint16_t *)(rv.lfb + base + (unsigned long)row * rv.stride);
    const uint16_t *q = rv.lock + (long)y * rv.width;
    for (x = 0; x < rv.width; x++) p[x] = color ? to_555(q[x]) : q[x];
  }
  return 1;
}

/* Fills api with the RIVA 128 driver (see softgl_glide.h). */
int sgl_glide_nv3(sgl_glide_api *api) {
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
  api->limits = SGL_GLIDE_LIMIT_SQUARE | SGL_GLIDE_LIMIT_BLEND | SGL_GLIDE_LIMIT_ONE_ALPHA | SGL_GLIDE_LIMIT_DECAL;
  return 1;
}

#endif
