/* glide_via.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine of the VIA UniChrome and UniChrome Pro graphics (the CLE266,
 * KM400, K8M800, PM800 and CN700 chipsets), for 32-bit DOS.
 * sgl_glide_via fills an sgl_glide_api, and the Glide back end
 * (glide.c) uses it as it uses a Voodoo.
 *
 * The driver writes the commands of the engine through the MMIO
 * window, as the PCI path of the Linux via DRM driver does
 * (via_verifier.c): a HEADER2 command writes its parameter type to
 * the transfer register (43Ch), and its data to the transfer space
 * (440h to 47Ch, in turn). The state is a list of registers, each with
 * its sub-address in bits 24 to 31. A triangle is the vertex command:
 * command B (the vertex format), command A (the primitive), the
 * three vertices, then command A with the fire bit.
 *
 * The register facts come from the Mesa unichrome driver
 * (via_3d_reg.h, via_state.c, via_texcombine.c, via_tex.c, via_tris.c
 * and via_ioctl.c), the Linux via DRM driver (via_verifier.c and
 * via_dma.c) and the Linux viafb driver (accel.c: the reset of the
 * engine and the virtual queue). The driver is not tested on a VIA
 * chipset.
 *
 * The engine has two texture units: Glide TMU 0 and TMU 1. Each TMU
 * has its half of the texture memory. The driver sets the limits of
 * the table (SGL_GLIDE_LIMIT_), and softgl then draws in software
 * what the engine cannot do:
 *
 * - The texture combine is replace or modulate: no GL_DECAL of an RGBA
 *   texture.
 *
 * The screen is a VBE mode of 16-bit color (5:6:5) with its linear
 * frame buffer. Video memory holds three color buffers (two when the
 * memory is small), the Z buffer of 16 bits, the textures with their
 * mipmaps, and the virtual command queue of 256 KB at the end.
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
  R_GECMD = 0x000,
  R_GEMODE = 0x004,
  R_SRCPOS = 0x008,
  R_DSTPOS = 0x00C,
  R_DIMENSION = 0x010, /* the height - 1 in bits 16 to 31, the width - 1 in bits 0 to 15 */
  R_FGCOLOR = 0x018,
  R_KEYCONTROL = 0x02C, /* the write mask of the fill */
  R_SRCBASE = 0x030,    /* the address / 8 */
  R_DSTBASE = 0x034,
  R_PITCH = 0x038,      /* the destination pitch / 8 in bits 16 to 31, the source pitch / 8 in bits 0 to 15 */
  R_2D_LAST = 0x040
};
#define GEMODE_16BPP 0x100u
#define GECMD_FILL (0x1u | 0x2000u | (0xF0u << 24)) /* a blit of the color with the ROP P */
#define PITCH_ENABLE 0x80000000u

/* The status register and the command transfer registers. */
enum { R_STATUS = 0x400, R_TRANSET = 0x43C, R_TRANSPACE = 0x440 };
#define STATUS_QUEUE 0x00020000u /* the virtual queue (see idle) */
#define STATUS_BUSY 0x00000083u  /* the command regulator, the 2D and the 3D engines */
#define VQ_BYTES 0x40000ul

/* The HEADER2 command: its parameter types. */
#define PARA_VERTEX 0x00000000u
#define PARA_STATE 0x00010000u
#define PARA_TEX 0x00020000u
#define PARA_TEX_GENERAL (0x00020000u | (0xFEu << 24))
#define PARA_CONTROL 0x00FE0000u

/* The sub-addresses of the state registers (PARA_STATE). */
enum {
  A_ENABLE = 0x00,
  A_Z_BASE_L = 0x10,
  A_Z_BASE_H = 0x11,
  A_Z_TYPE = 0x12,
  A_Z_MODE = 0x15,
  A_ALPHA_TEST = 0x33,
  A_BLEND_CSAT = 0x34,
  A_BLEND_COP = 0x35,
  A_BLEND_ASAT = 0x36,
  A_BLEND_AOP = 0x37,
  A_BLEND_RCA = 0x38,
  A_BLEND_RFCA = 0x39,
  A_BLEND_RCBIAS = 0x3A,
  A_BLEND_RCB = 0x3B,
  A_BLEND_RFCB = 0x3C,
  A_BLEND_RAA = 0x3D,
  A_BLEND_RAB = 0x3E,
  A_DST_BASE_L = 0x40,
  A_DST_BASE_H = 0x41,
  A_DST_FORMAT = 0x42,
  A_COLOR_MASK = 0x43,
  A_ROP = 0x44,
  A_FOG_MODE = 0x50,
  A_FOG_COLOR = 0x51,
  A_FOG_ALPHA = 0x52,
  A_CLIP_TB = 0x70,
  A_CLIP_LR = 0x71,
  A_PIX_GC = 0x7B,
  A_STIPPLE_OFFSET = 0x7C
};

/* The bits of A_ENABLE. */
#define EN_BLEND 0x00000002u
#define EN_FOG 0x00000004u
#define EN_TEX_PERSPECTIVE 0x00000020u
#define EN_TEX_MAP 0x00000040u
#define EN_TEX_CACHE 0x00000080u
#define EN_ALPHA_TEST 0x00000800u
#define EN_Z_WRITE 0x00001000u
#define EN_Z_TEST 0x00002000u
#define EN_COLOR_WRITE 0x00010000u

#define Z_TYPE (0x00200000u) /* local memory, Z 16 bits, the Z of 0FFFFh for "no Z" */
#define DST_565 0x00010000u
#define ROP_P 0x00000C00u

/* The sub-addresses of the registers of a texture unit (PARA_TEX). */
enum {
  T_BASE_L = 0x00, /* level n at T_BASE_L + n */
  T_BASE_H = 0x20, /* levels 3 n to 3 n + 2 at T_BASE_H + n */
  T_PITCH = 0x2B,  /* level n at T_PITCH + n: log2 (pitch) from bit 20 */
  T_WIDTH = 0x4B,  /* levels 6 n to 6 n + 5 at T_WIDTH + n: log2 (width), 4 bits each */
  T_HEIGHT = 0x51,
  T_LEVELS = 0x77, /* the last level from bit 6, the first level */
  T_FILTER = 0x78,
  T_WRAP = 0x79,
  T_FORMAT = 0x7B,
  T_BORDER = 0x7E,
  T_BORDER_ALPHA = 0x7F,
  T_CSAT = 0x80,
  T_COP = 0x81,
  T_FOG = 0x82,
  T_ASAT = 0x83,
  T_RCA = 0x85,
  T_RCB = 0x86,
  T_RCC = 0x87,
  T_RCBIAS = 0x88,
  T_RAA = 0x89,
  T_RFOG = 0x8A
};
#define TEX_565 (0x00880000u | 0x00010000u)
#define TEX_4444 (0x00880000u | 0x00030000u)
#define FILTER_MIP_NEAREST 0x00000001u
#define FILTER_MIN_LINEAR (0x00000400u | 0x00000010u)
#define FILTER_MAG_LINEAR (0x00002000u | 0x00000080u)
#define WRAP_S_REPEAT 0x00020000u
#define WRAP_S_CLAMP 0x00010000u
#define WRAP_T_REPEAT 0x00100000u
#define WRAP_T_CLAMP 0x00080000u
#define TEX_TWO_UNITS 0x8u       /* the general texture register (sub-address 0) */
#define TEX_CACHE_CLEAR 0x1u

/* The inputs of the texture blend: color (XTC) and alpha (XTA). A
 * stage gives (A * (B op C) + bias). */
enum { XTC_0 = 0x00, XTC_DIF = 0x01, XTC_TEX = 0x03, XTC_CUR = 0x04, XTC_INV = 0x10 };
enum { XTA_DIF = 0x00, XTA_CUR = 0x02, XTA_CONST = 0x03, XTA_TEX = 0x04 };
#define CSAT_ON 0x00800000u
#define COP_NO_SHIFT (0x00001000u | 0x00000002u)
#define ABIAS_CONST 0x18u
#define MPFOG_ON 0x00400000u

/* The blend factors of the destination blend: the inputs (XC and XA)
 * and the inverse bit. */
enum { XC_CSRC = 0x0, XC_CDST = 0x1, XC_ASRC = 0x2, XC_CONST = 0x5 };
enum { XA_ASRC = 0x1, XA_ADST = 0x2, XA_CONST = 0x9 };
#define X_INV 0x10u
#define BLEND_SAT 0x00010000u

/* The vertex command: command B (the vertex format) and command A. */
#define CMD_B 0xEC000000u
#define CMD_A 0xEE000000u
#define VERTEX_XYZW (0x4000u | 0x2000u | 0x1000u | 0x0800u)
#define VERTEX_COLORS (0x0400u | 0x0200u) /* the diffuse and the specular colors */
#define VERTEX_ST (0x0100u | 0x0080u)
#define PRIM_TRIANGLES (0x00020000u | 0x00001000u) /* triangles, Gouraud shading, full vertex cycles */
#define PRIM_FIRE (0x00000100u | 0x00000200u | 0x00100000u)

/* The TMUs of a texture combine (bit flags). */
enum { TMU_0 = 1, TMU_1 = 2 };

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE, COMBINE_DECAL };

/* The alpha of a textured triangle. */
enum { ALPHA_VERTEX, ALPHA_TEXTURE, ALPHA_PRODUCT };

/* The groups of state that the driver keeps: the state registers, the
 * general texture register, and the registers of the two units. */
enum { G_STATE, G_TEX_GENERAL, G_UNIT0, G_UNIT1, G_COUNT };
#define G_WORDS 40

/* The texture that TexSource selected for a TMU. */
typedef struct {
  int on, wlog, hlog, large, small, mipmap, min_linear, mag_linear, clamp_s, clamp_t, alpha;
  uint32_t start;
} tex_unit;

/* The words of a group of state. */
typedef struct {
  int count;
  uint32_t word[G_WORDS];
} group;

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *lfb;  /* video memory */
  volatile uint8_t *regs; /* the MMIO window */
  uint32_t lfb_phys, memory;
  int open, width, height, stride, origin;
  uint32_t buffer[3]; /* the offsets of the color buffers */
  int buffers;        /* 3, or 2 when video memory is small */
  int back;           /* the color buffer that is drawn */
  int front;          /* the color buffer that is shown */
  uint32_t zbuffer, tex_min, tex_split; /* tex_split: the start of the memory of TMU 1 */
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, fog, color_combine, alpha_mode, color_mask, tmu_combine;
  int blend_src, blend_dst, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color;
  int clip[4];     /* minx, miny, maxx, maxy (Glide coordinates) */
  tex_unit tex[2]; /* the textures of TMU 0 and TMU 1 */
  int tex_flush;   /* 1: clear the texture cache before the next triangle */
  unsigned burst;  /* the next byte of the transfer space */
  group last[G_COUNT]; /* the groups that the driver wrote last (count -1: unknown) */
  uint16_t *shadow;    /* the copy of a locked buffer */
  int lock_origin;
} vs;

/* The PCI IDs of the UniChrome graphics of the CLE266, KM400, K8M800,
 * PM800 and CN700 (also P4M800 Pro and VN800) chipsets. */
static const sgl_pci_id via_ids[] = {{0x1106, 0x3122}, {0x1106, 0x7205}, {0x1106, 0x3108},
                                     {0x1106, 0x3118}, {0x1106, 0x3344}, {0, 0}};

/* The host tests define SGL_VIA_STORE to record each write. */
#ifndef SGL_VIA_STORE
#define SGL_VIA_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#endif

/* Writes a 32-bit register. */
static void wr(uint32_t reg, uint32_t value) { SGL_VIA_STORE(vs.regs + reg, value); }

/* Reads a 32-bit register. */
static uint32_t rd(uint32_t reg) { return *(volatile uint32_t *)(vs.regs + reg); }

/* Starts a HEADER2 command of the parameter type para: the data that
 * follows goes to the transfer space from its start. */
static void header2(uint32_t para) {
  wr(R_TRANSET, para);
  vs.burst = 0;
}

/* Writes the next data word of a HEADER2 command. */
static void put(uint32_t value) {
  wr(R_TRANSPACE + (vs.burst & 63u), value);
  vs.burst += 4;
}

/* Waits until the engines are idle, as via_wait_idle of the Linux via
 * DRM driver: first until the queue bit is set, then until the busy
 * bits are clear. Stops after about one second. */
static void idle(void) {
  uint32_t start = sgl_dos_ms();
  if (!vs.regs) return;
  while (!(rd(R_STATUS) & STATUS_QUEUE) && sgl_dos_ms() - start < 1000) {
  }
  while ((rd(R_STATUS) & STATUS_BUSY) && sgl_dos_ms() - start < 1000) {
  }
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return vs.origin == GR_ORIGIN_LOWER_LEFT ? (float)vs.height - y : y; }

/* grGlideInit: finds the graphics and maps the MMIO window (BAR 1). */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&vs, 0, sizeof vs);
  if (!sgl_pci_find(via_ids, 0, &vs.pci)) return;
  vs.lfb_phys = sgl_pci_bar(&vs.pci, 0);
  regs_phys = sgl_pci_bar(&vs.pci, 1);
  if (!vs.lfb_phys || !regs_phys) return;
  sgl_pci_write16(&vs.pci, 0x04, (uint16_t)(sgl_pci_read16(&vs.pci, 0x04) | 0x0006));
  vs.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, 0x1000ul);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with two TMUs, as a Voodoo2
 * (GrHwConfiguration as 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!vs.regs) return 0;
  hw[0] = 1;
  hw[1] = GR_SSTTYPE_VOODOO2;
  hw[2] = 4;
  hw[3] = 2;
  hw[4] = 2;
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

/* Forgets the state groups that the driver wrote. */
static void forget(void) {
  int i;
  for (i = 0; i < G_COUNT; i++) vs.last[i].count = -1;
}

/* Gives 1 when the group g has other words than the group that the
 * driver wrote last for slot i, and keeps g as that group. */
static int changed(int i, const group *g) {
  group *l = &vs.last[i];
  if (l->count == g->count && !memcmp(l->word, g->word, (size_t)g->count * sizeof g->word[0])) return 0;
  *l = *g;
  return 1;
}

/* Adds the register sub with the value value to the group g. */
static void add(group *g, uint32_t sub, uint32_t value) {
  if (g->count < G_WORDS) g->word[g->count++] = (sub << 24) | (value & 0xFFFFFFu);
}

/* Resets the engine as viafb_reset_engine of the Linux viafb driver
 * does for the UniChrome: the 2D registers, the AGP and the control
 * registers of the command regulator, and the virtual queue at vq in
 * video memory. As viafb, the driver writes all the data to the first
 * word of the transfer space. */
static void reset_engine(uint32_t vq) {
  static const uint32_t control[] = {0x00000000u, 0x00333004u, 0x60000000u, 0x61000000u, 0x62000000u,
                                     0x63000000u, 0x64000000u, 0x7D000000u};
  static const uint32_t queue[] = {0x080003FEu, 0x0A00027Cu, 0x0B000260u, 0x0C000274u, 0x0D000264u,
                                   0x0E000000u, 0x0F000020u, 0x1000027Eu, 0x110002FEu, 0x200F0060u,
                                   0x00000006u, 0x40008C0Fu, 0x44000000u, 0x45080C04u, 0x46800408u};
  uint32_t end = vq + (uint32_t)VQ_BYTES - 1u, i;
  for (i = 0; i <= R_2D_LAST; i += 4) wr(i, 0);
  wr(R_TRANSET, 0x00100000u);
  for (i = 0; i < sizeof control / sizeof control[0]; i++) wr(R_TRANSPACE, control[i]);
  wr(R_TRANSET, 0xFE020000u);
  wr(R_TRANSPACE, 0);
  wr(R_TRANSET, PARA_CONTROL);
  for (i = 0; i < sizeof queue / sizeof queue[0]; i++) wr(R_TRANSPACE, queue[i]);
  wr(R_TRANSPACE, 0x52000000u | (vq >> 24) | ((end & 0xFF000000u) >> 16));
  wr(R_TRANSPACE, 0x50000000u | (vq & 0xFFFFFFu));
  wr(R_TRANSPACE, 0x51000000u | (end & 0xFFFFFFu));
  wr(R_TRANSPACE, 0x53000000u | (uint32_t)(VQ_BYTES >> 3));
}

/* grClipWindow: the clip rectangle (the maxima are not in it). */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  vs.clip[0] = (int)minx, vs.clip[1] = (int)miny, vs.clip[2] = (int)maxx, vs.clip[3] = (int)maxy;
}

/* grSstWinOpen: sets the VBE mode, maps the frame buffer, divides
 * video memory and resets the engine. 16-bit color only; the other
 * arguments are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t frame, need, total;
  int mode, w, h, i;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!vs.regs || vs.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 16) return 0;
  frame = ((uint32_t)info.stride * (uint32_t)h + 63u) & ~63u;
  total = sgl_vbe_memory();
  if (!total) total = 0x800000ul;
  vs.memory = total - (uint32_t)VQ_BYTES; /* the virtual queue has the end */
  need = 3 * frame + 0x20000ul;
  if (need > vs.memory) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  if (info.lfb) vs.lfb_phys = info.lfb;
  vs.lfb = (volatile uint8_t *)sgl_map_physical(vs.lfb_phys, vs.memory);
  if (!vs.lfb) {
    sgl_vbe_text_mode();
    return 0;
  }
  vs.width = w, vs.height = h, vs.stride = info.stride, vs.origin = origin;
  /* Three color buffers when the textures keep 1 MB. The display start
   * must be on a row, thus a frame is a number of rows. */
  vs.buffers = need + frame + 0xC0000ul <= vs.memory ? 3 : 2;
  for (i = 0; i < vs.buffers; i++) vs.buffer[i] = (uint32_t)i * (uint32_t)info.stride * (uint32_t)h;
  vs.zbuffer = (vs.buffer[vs.buffers - 1] + (uint32_t)info.stride * (uint32_t)h + 63u) & ~63u;
  vs.tex_min = vs.zbuffer + frame;
  vs.tex_split = (vs.tex_min + (vs.memory - vs.tex_min) / 2u) & ~63u;
  vs.front = 0;
  vs.back = 1;
  vs.clip[0] = 0, vs.clip[1] = 0, vs.clip[2] = w, vs.clip[3] = h;
  vs.depth_func = GR_CMP_LESS;
  vs.depth_mask = 1;
  vs.blend_src = GR_BLEND_ONE, vs.blend_dst = GR_BLEND_ZERO;
  vs.alpha_func = GR_CMP_ALWAYS;
  vs.color_mask = 1, vs.tmu_combine = TMU_0;
  vs.open = 1;
  forget();
  idle();
  reset_engine(vs.memory);
  idle();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* grSstWinClose: sets the text mode again and frees the frame buffer. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!vs.open) return;
  idle();
  sgl_vbe_text_mode();
  sgl_unmap_physical(vs.lfb);
  vs.lfb = NULL;
  free(vs.shadow);
  vs.shadow = NULL;
  vs.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (vs.regs) sgl_unmap_physical(vs.regs);
  memset(&vs, 0, sizeof vs);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Gives the first screen row of the clip window. */
static int clip_top(void) { return vs.origin == GR_ORIGIN_LOWER_LEFT ? vs.height - vs.clip[3] : vs.clip[1]; }

/* Fills the clip window of the buffer at the byte offset off with the
 * 16-bit value value, with the fill of the 2D engine (viaBlit of the
 * Mesa driver), and waits for the end of the fill. The base of a fill
 * is on 32 bytes; the position gives the pixels after the base. */
static void fill(uint32_t off, uint16_t value) {
  int top = clip_top();
  int w = vs.clip[2] - vs.clip[0], h = vs.clip[3] - vs.clip[1];
  uint32_t first = off + (uint32_t)top * (uint32_t)vs.stride + (uint32_t)vs.clip[0] * 2u;
  uint32_t pitch = (uint32_t)vs.stride >> 3;
  if (w <= 0 || h <= 0) return;
  idle();
  wr(R_GEMODE, GEMODE_16BPP);
  wr(R_FGCOLOR, value);
  wr(R_KEYCONTROL, 0);
  wr(R_SRCBASE, (first & ~31u) >> 3);
  wr(R_DSTBASE, (first & ~31u) >> 3);
  wr(R_PITCH, PITCH_ENABLE | pitch | (pitch << 16));
  wr(R_SRCPOS, (first & 31u) >> 1);
  wr(R_DSTPOS, (first & 31u) >> 1);
  wr(R_DIMENSION, ((uint32_t)(h - 1) << 16) | (uint32_t)(w - 1));
  wr(R_GECMD, GECMD_FILL);
  idle();
}

/* Converts a Glide color (0xAARRGGBB) to a 5:6:5 pixel. */
static uint16_t pixel565(unsigned long c) {
  return (uint16_t)(((c >> 8) & 0xF800u) | ((c >> 5) & 0x07E0u) | ((c >> 3) & 0x001Fu));
}

/* grBufferClear: fills the clip window of the back buffer with color
 * (when the color writes are on), and of the Z buffer with depth when
 * the depth writes are on. */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  (void)alpha;
  if (!vs.open) return;
  if (vs.color_mask) fill(vs.buffer[vs.back], pixel565(color));
  if (vs.depth && vs.depth_mask) fill(vs.zbuffer, (uint16_t)(depth & 0xFFFFu));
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
  int old = vs.front;
  if (!vs.open) return;
  idle();
  sgl_vbe_display_start((int)(vs.buffer[vs.back] / (uint32_t)vs.stride), interval > 0);
  vs.front = vs.back;
  if (vs.buffers == 3) {
    vs.back = 3 - vs.front - old;
  } else {
    if (interval > 0) next_frame();
    vs.back = old;
  }
}

/* Gives the fog visibility of a vertex (255 is no fog) from the Glide
 * fog table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= vs.fog_w[0]) return 255.0f - vs.fog_table[0];
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < vs.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 255.0f - vs.fog_table[GR_FOG_TABLE_SIZE - 1];
  f = (w - vs.fog_w[i - 1]) / (vs.fog_w[i] - vs.fog_w[i - 1]);
  return 255.0f - ((float)vs.fog_table[i - 1] + f * ((float)vs.fog_table[i] - (float)vs.fog_table[i - 1]));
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

/* Gives the log2 of the row pitch of a level in bytes: 2 bytes for
 * each texel, at least 32 bytes (as the Mesa driver). */
static int level_pitch_log(int w) { return w + 1 < 5 ? 5 : w + 1; }

/* Gives the bytes of the level of a texture whose long side is 2^n
 * texels: a number of 32-byte units. */
static unsigned long level_bytes(int n, int large, int wlog, int hlog) {
  int w, h;
  level_size(n, large, wlog, hlog, &w, &h);
  return (1ul << level_pitch_log(w)) << h;
}

/* The Glide blend factors as the blend inputs of the engine, for the
 * source (index 0) and for the destination (index 1): the color input,
 * the alpha input, and X_INV for one minus the input. The constant
 * inputs are 0, thus XC_CONST with X_INV is one. Without an alpha in
 * the 16-bit buffer, the destination alpha is one. */
static const uint8_t blend_c[2][8] = {
    {XC_CONST, XC_ASRC, XC_CDST, XC_CONST | X_INV, XC_CONST | X_INV, XC_ASRC | X_INV, XC_CDST | X_INV, XC_CONST},
    {XC_CONST, XC_ASRC, XC_CSRC, XC_CONST | X_INV, XC_CONST | X_INV, XC_ASRC | X_INV, XC_CSRC | X_INV, XC_CONST}};
static const uint8_t blend_a[2][8] = {
    {XA_CONST, XA_ASRC, XA_ADST, XA_CONST | X_INV, XA_CONST | X_INV, XA_ASRC | X_INV, XA_ADST | X_INV, XA_CONST},
    {XA_CONST, XA_ASRC, XA_ASRC, XA_CONST | X_INV, XA_CONST | X_INV, XA_ASRC | X_INV, XA_ASRC | X_INV, XA_CONST}};

/* Adds the blend registers to g, as viaChooseColorState of the Mesa
 * driver: the source color times its factor plus the destination
 * color times its factor. The saturated source alpha is (0, 0, 0, 1)
 * in a 16-bit buffer (no destination alpha). */
static void add_blend(group *g) {
  uint32_t sc, sa, dc = blend_c[1][vs.blend_dst & 7], da = blend_a[1][vs.blend_dst & 7];
  if (vs.blend_src == 0xF) {
    sc = XC_CONST, sa = XA_CONST | X_INV;
  } else {
    sc = blend_c[0][vs.blend_src & 7], sa = blend_a[0][vs.blend_src & 7];
  }
  add(g, A_BLEND_CSAT, BLEND_SAT | (XC_CSRC << 10) | (sc << 4));
  add(g, A_BLEND_COP, (XC_CDST << 8) | (dc << 2));
  add(g, A_BLEND_ASAT, BLEND_SAT | (XA_ASRC << 10) | (sa << 4));
  add(g, A_BLEND_AOP, (XA_ADST << 8) | (da << 2));
  add(g, A_BLEND_RCA, 0);
  add(g, A_BLEND_RFCA, 0);
  add(g, A_BLEND_RCBIAS, 0);
  add(g, A_BLEND_RCB, 0);
  add(g, A_BLEND_RFCB, 0);
  add(g, A_BLEND_RAA, 0);
  add(g, A_BLEND_RAB, 0);
}

/* Gives 1 when the blend is not (one, zero). */
static int blending(void) { return !(vs.blend_src == GR_BLEND_ONE && vs.blend_dst == GR_BLEND_ZERO); }

/* Writes the state registers of a triangle with n texture units, when
 * they change: the enables, the Z buffer, the alpha test, the blend,
 * the fog, the color mask, the clip window and the target. */
static void state_registers(int n) {
  group g;
  uint32_t enable = EN_COLOR_WRITE;
  int top = clip_top(), bottom = top + (vs.clip[3] - vs.clip[1]);
  uint32_t dst = vs.buffer[vs.back];
  g.count = 0;
  if (vs.depth) enable |= EN_Z_TEST | (vs.depth_mask ? EN_Z_WRITE : 0u);
  if (blending()) enable |= EN_BLEND;
  if (vs.alpha_func != GR_CMP_ALWAYS) enable |= EN_ALPHA_TEST;
  if (vs.fog) enable |= EN_FOG;
  if (n) enable |= EN_TEX_MAP | EN_TEX_CACHE | EN_TEX_PERSPECTIVE;
  if (bottom <= top || vs.clip[2] <= vs.clip[0]) top = bottom = 0;
  add(&g, A_ENABLE, enable);
  add(&g, A_COLOR_MASK, vs.color_mask ? 0xFFFFFFu : 0u);
  add(&g, A_ROP, ROP_P);
  add(&g, A_Z_BASE_L, vs.zbuffer);
  add(&g, A_Z_BASE_H, vs.zbuffer >> 24);
  add(&g, A_Z_TYPE, Z_TYPE | (uint32_t)vs.stride);
  add(&g, A_Z_MODE, (uint32_t)(vs.depth_func & 7) << 16);
  add(&g, A_ALPHA_TEST, ((uint32_t)(vs.alpha_func & 7) << 8) | (uint32_t)(vs.alpha_ref & 0xFF));
  add_blend(&g);
  /* Fog equation 0 with the fog factor of each vertex. */
  add(&g, A_FOG_MODE, 0);
  add(&g, A_FOG_COLOR, vs.fog_color);
  add(&g, A_FOG_ALPHA, 0);
  add(&g, A_PIX_GC, 0);
  /* The clip window; its maxima are not in it, as the Mesa driver
   * gives them. */
  add(&g, A_CLIP_TB, ((uint32_t)top << 12) | (uint32_t)bottom);
  add(&g, A_CLIP_LR, ((uint32_t)vs.clip[0] << 12) | (uint32_t)vs.clip[2]);
  add(&g, A_DST_BASE_L, dst);
  add(&g, A_DST_BASE_H, dst >> 24);
  add(&g, A_STIPPLE_OFFSET, 0);
  add(&g, A_DST_FORMAT, DST_565 | (uint32_t)vs.stride);
  if (!changed(G_STATE, &g)) return;
  header2(PARA_STATE);
  for (n = 0; n < g.count; n++) put(g.word[n]);
}

/* Gives the alpha of a textured triangle: the alpha combine, or the
 * vertex alpha for GL_DECAL. */
static int tex_alpha(void) { return vs.color_combine == COMBINE_DECAL ? ALPHA_VERTEX : vs.alpha_mode; }

/* Adds the texture blend of stage u (0 or 1) to g, as
 * viaTexCombineState of the Mesa driver. Stage 0 gives the texel of
 * unit 0, or the texel times the vertex color for GL_MODULATE; stage 1
 * multiplies the result of stage 0 by the texel of unit 1. The alpha
 * is the vertex alpha, the texel alpha, or their product, as the alpha
 * combine asks. A replace of the color is 1 x the input; a replace of
 * the alpha is the bias input (the A, B and C inputs are the constant
 * 0). */
static void add_tex_blend(group *g, int u) {
  int alpha = tex_alpha();
  uint32_t prev_c = u ? XTC_CUR : XTC_DIF, prev_a = u ? XTA_CUR : XTA_DIF, csat, asat, bias;
  static const uint32_t bias_of[5] = {0x00u, 0x00u, 0x10u, 0x18u, 0x20u}; /* by XTA: Adif, -, Acur, const, Atex */
  if (u || vs.color_combine == COMBINE_MODULATE)
    csat = CSAT_ON | (prev_c << 14) | (XTC_TEX << 7); /* the previous color x the texel */
  else
    csat = CSAT_ON | ((XTC_0 | XTC_INV) << 14) | (XTC_TEX << 7); /* 1 x the texel */
  if (alpha == ALPHA_VERTEX || (!u && alpha == ALPHA_TEXTURE)) {
    uint32_t in = alpha == ALPHA_VERTEX ? prev_a : XTA_TEX;
    asat = CSAT_ON | (XTA_CONST << 14) | (XTA_CONST << 7) | XTA_CONST;
    bias = bias_of[in];
  } else {
    asat = CSAT_ON | (prev_a << 14) | (XTA_TEX << 7) | XTA_CONST; /* the previous alpha x the texel alpha */
    bias = ABIAS_CONST;
  }
  add(g, T_CSAT, csat);
  add(g, T_COP, COP_NO_SHIFT | bias);
  add(g, T_FOG, MPFOG_ON);
  add(g, T_ASAT, asat);
  add(g, T_RCB, 0);
  add(g, T_RAA, 0);
  add(g, T_RFOG, 0);
  add(g, T_RCA, 0);
  add(g, T_RCC, 0);
  add(g, T_RCBIAS, 0);
}

/* Gives the levels after the largest that a triangle uses with the
 * texture t: none without a mipmap. */
static int tex_levels(const tex_unit *t) { return t->mipmap && t->small < t->large ? t->large - t->small : 0; }

/* Writes the registers of unit u for the texture of TMU t, when they
 * change: the format, the levels, the sizes, the addresses and the
 * pitches of the levels (as viaSetTexImages of the Mesa driver), the
 * filters, wrap or clamp, and the blend of stage u. */
static void unit_registers(int u, int t) {
  const tex_unit *x = &vs.tex[t];
  int levels = tex_levels(x) + 1, i;
  uint32_t off = x->start, base_h = 0, width = 0, height = 0, filter = 0;
  group g;
  g.count = 0;
  add(&g, T_FORMAT, x->alpha ? TEX_4444 : TEX_565);
  add(&g, T_LEVELS, (uint32_t)(levels - 1) << 6);
  for (i = 0; i < levels; i++) {
    int w, h, n = x->large - i;
    level_size(n, x->large, x->wlog, x->hlog, &w, &h);
    width |= (uint32_t)w << (4 * (i % 6));
    height |= (uint32_t)h << (4 * (i % 6));
    if (i % 6 == 5 || i == levels - 1) {
      add(&g, T_WIDTH + (uint32_t)(i / 6), width);
      add(&g, T_HEIGHT + (uint32_t)(i / 6), height);
      width = height = 0;
    }
    base_h |= (off >> 24) << (8 * (i % 3));
    if (i % 3 == 2 || i == levels - 1) {
      add(&g, T_BASE_H + (uint32_t)(i / 3), base_h);
      base_h = 0;
    }
    add(&g, T_BASE_L + (uint32_t)i, off);
    add(&g, T_PITCH + (uint32_t)i, (uint32_t)level_pitch_log(w) << 20);
    off += (uint32_t)level_bytes(n, x->large, x->wlog, x->hlog);
  }
  if (x->min_linear) filter |= FILTER_MIN_LINEAR;
  if (x->mag_linear) filter |= FILTER_MAG_LINEAR;
  if (levels > 1) filter |= FILTER_MIP_NEAREST;
  add(&g, T_FILTER, filter);
  add(&g, T_WRAP, (x->clamp_s ? WRAP_S_CLAMP : WRAP_S_REPEAT) | (x->clamp_t ? WRAP_T_CLAMP : WRAP_T_REPEAT));
  add(&g, T_BORDER, 0);
  add(&g, T_BORDER_ALPHA, 0);
  add_tex_blend(&g, u);
  if (!changed(G_UNIT0 + u, &g)) return;
  header2(PARA_TEX | ((uint32_t)u << 24));
  for (i = 0; i < g.count; i++) put(g.word[i]);
}

/* Writes the general texture register for n units (1 or 2): two units
 * or one, and a clear of the texture cache after new texels. */
static void tex_general(int n) {
  group g;
  uint32_t smd = n == 2 ? TEX_TWO_UNITS : 0u;
  g.count = 1;
  g.word[0] = smd;
  if (!changed(G_TEX_GENERAL, &g) && !vs.tex_flush) return;
  header2(PARA_TEX_GENERAL);
  put(smd | (vs.tex_flush ? TEX_CACHE_CLEAR : 0u));
  put(smd);
  vs.tex_flush = 0;
}

/* Gives the TMUs that a triangle uses: the TMUs of the texture combine,
 * when they have a texture. 0 is the vertex color. */
static int triangle_maps(void) {
  int on = (vs.tex[0].on ? TMU_0 : 0) | (vs.tex[1].on ? TMU_1 : 0);
  if (vs.color_combine == COMBINE_COLOR) return 0;
  return (vs.tmu_combine & on) == vs.tmu_combine ? vs.tmu_combine : 0;
}

/* Gives the scales of U and V of the texture t: in Glide, 256 is the
 * long side. */
static void tex_scale(const tex_unit *t, float *us, float *vs_) {
  *us = (float)(1 << t->large) / ((float)(1 << t->wlog) * 256.0f);
  *vs_ = (float)(1 << t->large) / ((float)(1 << t->hlog) * 256.0f);
}

/* grDrawTriangle: writes the changed state, then the vertex command:
 * command B (X, Y, Z, W, the two colors and S and T of each unit),
 * command A (triangles with Gouraud shading), the three vertices, and
 * command A with the end and fire bits. Z goes from 0 to 1; W is the
 * 1/W of the first texture, and the engine multiplies S and T by it.
 * The specular alpha holds the fog factor (255: no fog). When the
 * texture combine uses TMU 1 alone, unit 0 gets the texture of TMU 1. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int unit[2], n = 0, maps, i, u;
  float us[2], vsc[2];
  if (!vs.open || (vs.depth && vs.depth_func == GR_CMP_NEVER) || vs.alpha_func == GR_CMP_NEVER) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -2048.0f && x < 2048.0f && y > -2048.0f && y < 2048.0f)) return;
  }
  maps = triangle_maps();
  if (maps & TMU_0) unit[n++] = 0;
  if (maps & TMU_1) unit[n++] = 1;
  if (n) tex_general(n);
  state_registers(n);
  for (u = 0; u < n; u++) {
    unit_registers(u, unit[u]);
    tex_scale(&vs.tex[unit[u]], &us[u], &vsc[u]);
  }
  header2(PARA_VERTEX);
  put(CMD_B | VERTEX_XYZW | VERTEX_COLORS | (n ? VERTEX_ST : 0u));
  put(CMD_A | PRIM_TRIANGLES);
  for (i = 0; i < 3; i++) {
    const sgl_gr_vertex *v = g[i];
    uint32_t vis = vs.fog ? byte(fog_visibility(v->oow)) : 255u;
    put(float_bits(v->x));
    put(float_bits(screen_y(v->y)));
    put(float_bits(clampf(v->ooz, 0.0f, 65535.0f) / 65535.0f));
    put(float_bits(n ? v->tmu[unit[0]].oow : v->oow));
    put((byte(v->a) << 24) | (byte(v->r) << 16) | (byte(v->g) << 8) | byte(v->b));
    put(vis << 24);
    for (u = 0; u < n; u++) {
      float q = v->tmu[unit[u]].oow, inv = q != 0.0f ? 1.0f / q : 0.0f;
      put(float_bits(v->tmu[unit[u]].sow * inv * us[u]));
      put(float_bits(v->tmu[unit[u]].tow * inv * vsc[u]));
    }
  }
  put(CMD_A | PRIM_TRIANGLES | PRIM_FIRE);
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
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { vs.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. The Glide compare codes are
 * the codes of the engine. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { vs.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { vs.depth_mask = on != 0; }

/* grColorMask: the color writes on or off. */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  vs.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or GL_DECAL (of an RGB texture only, see the
 * limits). */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    vs.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_BLEND)
    vs.color_combine = COMBINE_DECAL;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    vs.color_combine = COMBINE_MODULATE;
  else
    vs.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the alpha is the vertex alpha (LOCAL), the texture
 * alpha (SCALE_OTHER by ONE), or the texture alpha times the vertex
 * alpha (SCALE_OTHER by LOCAL). */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  if (func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    vs.alpha_mode = ALPHA_VERTEX;
  else if (factor == GR_COMBINE_FACTOR_LOCAL)
    vs.alpha_mode = ALPHA_PRODUCT;
  else
    vs.alpha_mode = ALPHA_TEXTURE;
}

/* grTexCombine: the combine of TMU 0 selects the TMUs, as glide.c sets
 * it: its texture (LOCAL), the texture of TMU 1 (SCALE_OTHER by ONE),
 * or the product of the two (SCALE_OTHER by LOCAL). */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)alpha_func, (void)alpha_factor, (void)rgb_invert, (void)alpha_invert;
  if (tmu != GR_TMU0) return;
  if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_LOCAL)
    vs.tmu_combine = TMU_0 | TMU_1;
  else if (rgb_func == GR_COMBINE_FUNCTION_SCALE_OTHER && rgb_factor == GR_COMBINE_FACTOR_ONE)
    vs.tmu_combine = TMU_1;
  else
    vs.tmu_combine = TMU_0;
}

/* grAlphaBlendFunction: the blend factors of the color. */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  vs.blend_src = rgb_src, vs.blend_dst = rgb_dst;
}

/* grAlphaTestFunction: the alpha test. The Glide compare codes are the
 * codes of the engine. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { vs.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha that the test compares with. */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { vs.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { vs.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB). */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) { vs.fog_color = (uint32_t)color & 0xFFFFFFu; }

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    vs.fog_table[i] = table[i];
    vs.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: the driver does not dither (as the Mesa driver). */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { (void)mode; }

/* grTexMinAddress: the textures start after the Z buffer; TMU 1 has
 * the second half of the texture memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) { return tmu == GR_TMU1 ? vs.tex_split : vs.tex_min; }

/* grTexMaxAddress: the textures end at the virtual queue. */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) { return tmu == GR_TMU1 ? vs.memory : vs.tex_split; }

/* Gives the texture state of a Glide TMU. */
static tex_unit *tmu_unit(int tmu) { return &vs.tex[tmu == GR_TMU1]; }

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
 * first. RGB 565 and ARGB 4444 are formats of the engine. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int wlog, hlog, large = 8 - info->large_lod, small = 8 - info->small_lod, n;
  unsigned long off = start;
  (void)tmu, (void)even_odd;
  if (!vs.open || start + gr_tex_texture_mem_required(0, info) > vs.memory) return;
  tex_size(info, &wlog, &hlog);
  idle();
  vs.tex_flush = 1; /* new texels */
  for (n = large; n >= small; n--) {
    int w, h, x, y;
    unsigned long pitch;
    level_size(n, large, wlog, hlog, &w, &h);
    pitch = 1ul << level_pitch_log(w);
    for (y = 0; y < 1 << h; y++) {
      volatile uint16_t *dst = (volatile uint16_t *)(vs.lfb + off + (unsigned long)y * pitch);
      for (x = 0; x < 1 << w; x++) dst[x] = *src++;
    }
    off += level_bytes(n, large, wlog, hlog);
  }
}

/* grTexSource: the texture of tmu. The next triangle writes the
 * registers of its unit. */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  tex_unit *t = tmu_unit(tmu);
  (void)even_odd;
  t->on = 1;
  t->start = (uint32_t)start;
  t->large = 8 - info->large_lod;
  t->small = 8 - info->small_lod;
  t->alpha = info->format == GR_TEXFMT_ARGB_4444;
  tex_size(info, &t->wlog, &t->hlog);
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
  if (buffer == GR_BUFFER_AUXBUFFER) return vs.zbuffer;
  return vs.buffer[buffer == GR_BUFFER_BACKBUFFER ? vs.back : vs.front];
}

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values of 16 bits), rows in the order of origin. A write
 * lock copies the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int y;
  uint32_t base;
  (void)type, (void)pixel_pipeline;
  if (!vs.open) return 0;
  if (!vs.shadow) vs.shadow = (uint16_t *)malloc((size_t)vs.width * (size_t)vs.height * 2u);
  if (!vs.shadow) return 0;
  idle();
  vs.lock_origin = origin;
  base = lock_buffer(buffer);
  /* A write lock reads the buffer too: grLfbUnlock writes all the rows
   * of the copy back to the card. */
  for (y = 0; y < vs.height; y++) {
    int row = origin == GR_ORIGIN_LOWER_LEFT ? vs.height - 1 - y : y, x;
    const volatile uint16_t *p = (const volatile uint16_t *)(vs.lfb + base + (unsigned long)row * vs.stride);
    uint16_t *q = vs.shadow + (long)y * vs.width;
    for (x = 0; x < vs.width; x++) q[x] = p[x];
  }
  info->ptr = vs.shadow;
  info->stride = (unsigned long)vs.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int y;
  uint32_t base;
  if (!vs.open || !vs.shadow || type != GR_LFB_WRITE_ONLY) return 1;
  base = lock_buffer(buffer);
  for (y = 0; y < vs.height; y++) {
    int row = vs.lock_origin == GR_ORIGIN_LOWER_LEFT ? vs.height - 1 - y : y, x;
    volatile uint16_t *p = (volatile uint16_t *)(vs.lfb + base + (unsigned long)row * vs.stride);
    const uint16_t *q = vs.shadow + (long)y * vs.width;
    for (x = 0; x < vs.width; x++) p[x] = q[x];
  }
  return 1;
}

/* Fills api with the VIA driver (see softgl_glide.h). */
int sgl_glide_via(sgl_glide_api *api) {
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
  api->limits = SGL_GLIDE_LIMIT_DECAL;
  return 1;
}

#endif
