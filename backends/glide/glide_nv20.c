/* glide_nv20.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine ("Kelvin") of an NVIDIA GeForce3 card (NV20: the GeForce3, the
 * GeForce3 Ti 200, the GeForce3 Ti 500 and the Quadro DCC), GeForce4
 * Ti card (NV25 and NV28, with the Quadro4 XGL cards) or GeForce FX
 * card (NV30, NV31, NV34, NV35, NV36 and NV38, with the Quadro FX
 * cards), for 32-bit DOS. sgl_glide_nv20 fills an sgl_glide_api, and
 * the Glide back end (glide.c) uses it as it uses a Voodoo2 with two
 * TMUs.
 *
 * The 3D engine of the GeForce FX ("Rankine") also has the Kelvin
 * class of the NV25 (0x597): the nouveau driver lists it for the NV30,
 * the NV34 and the NV35 PGRAPH. Thus the driver uses the Kelvin class
 * of the NV25 on the GeForce FX too, with the register combiners and
 * the fixed function, and the PGRAPH and context setup of the GeForce
 * FX (nvkm/engine/gr/nv30.c, nv34.c and nv35.c).
 *
 * The driver writes the methods of the graphics objects directly to
 * the FIFO of channel 0 (the PIO mode of the riva drivers). It sets the
 * PFIFO as the riva drivers do, and the PGRAPH as the Linux nouveau
 * driver does (nvkm/engine/gr/nv20.c, nv25.c and nv30.c). The PGRAPH of the
 * NV20 keeps the state of a channel in a context in instance memory:
 * the driver makes the context of channel 0 with the default values of
 * the nouveau driver, and the PGRAPH loads it at the first method. The
 * driver adds a Kelvin object (class 0x97 on the NV20, 0x597 on the
 * NV25, the NV28 and the GeForce FX) and a DMA object of video memory,
 * and binds the Kelvin object to subchannel 7. The cards with the class
 * 0x597 also need a hierarchical Z buffer.
 *
 * For each triangle, the driver writes the vertices with the immediate
 * methods of the Kelvin object: the color, the texture coordinates of
 * the two units, the fog coordinate and the position (x w, y w, z w,
 * w). The projection matrix is the identity and the viewport
 * translation is 0, thus the card divides by w and gives the screen
 * position. The register combiners make the color combine of Glide.
 * The color buffers and the 16-bit Z buffer are linear (pitch)
 * surfaces. The textures are swizzled, with their mipmaps.
 *
 * The register facts come from open source drivers: the Linux rivafb
 * driver (riva_tbl.h), the XFree86 nv driver (nv_hw.c), the Mesa
 * nouveau classic driver (nv20_3d.xml.h, nv20_context.c,
 * nv20_state_*.c, nouveau_texture.c) and the Linux nouveau driver
 * (nvkm/engine/gr/nv20.c, nv25.c, nv30.c, nv34.c, nv35.c, and
 * subdev/fb/nv30.c). No emulator has these cards, and the driver is not
 * tested.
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
 * replace it to record the stores (tests/nv20.c). */
#ifndef SGL_NV_STORE
#define SGL_NV_STORE(addr, value) (*(volatile uint32_t *)(addr) = (value))
#endif

/* The units of the registers (byte offsets in PCI region 0). */
enum {
  U_PMC = 0x000000,
  U_PFIFO = 0x002000,
  U_PTIMER = 0x009000,
  U_PFB = 0x100000,
  U_PGRAPH = 0x400000,
  U_PRAMIN = 0x710000, /* instance memory from 0x10000 (the base is 0x700000) */
  U_FIFO = 0x800000    /* the FIFO of channel 0: subchannel n at + 0x2000 n */
};

/* A table of fixed state: the index of a 32-bit register in its unit,
 * and the value. */
typedef struct {
  uint16_t index;
  uint32_t value;
} fixed;

/* The fixed state of the riva driver (riva_tbl.h): the PMC (it resets
 * the engines), the PTIMER and the PFIFO in the PIO mode of channel 0.
 * The hash table is at 0x10000 of instance memory (4 KB). */
static const fixed table_pmc[] = {{0x0050, 0x00000000}, {0x0080, 0xFFFF00FF}, {0x0080, 0xFFFFFFFF}};
static const fixed table_ptimer[] = {
    {0x0080, 0x00000008}, {0x0084, 0x00000003}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}};
static const fixed table_pfifo[] = {
    {0x0140, 0x00000000}, {0x0480, 0x00000000}, {0x0494, 0x00000000}, {0x0481, 0x00000000}, {0x048B, 0x00000000},
    {0x0400, 0x00000000}, {0x0414, 0x00000000}, {0x0084, 0x03000100}, {0x0085, 0x00000110}, {0x0086, 0x00000112},
    {0x0143, 0x0000FFFF}, {0x0496, 0x0000FFFF}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}, {0x0415, 0x00000001},
    {0x0480, 0x00000001}, {0x0494, 0x00000001}, {0x0495, 0x00000001}, {0x0140, 0x00000001}};

/* The PGRAPH of the NV20 architecture, as the init function of the
 * nouveau driver sets it (nv20_gr_init): first the debug registers
 * (DEBUG_3 at 0x8C has the automatic context switch), then the values
 * of the chip, then the rest. The tiled regions are off. */
static const fixed table_pgraph[] = {{0x0040, 0xFFFFFFFF}, {0x0050, 0xFFFFFFFF}, {0x0020, 0xFFFFFFFF},
                                     {0x0020, 0x00000000}, {0x0021, 0x00118700}, {0x0023, 0xF3CE0475},
                                     {0x0024, 0x00000000}, {0x0027, 0x00000040}};
static const fixed table_pgraph_nv20[] = {
    {0x0220, 0x0008C7DF}, {0x0025, 0x00000005}, {0x02E0, 0x45EAE20E}, {0x02E1, 0x24000000}, {0x0026, 0x00000040},
    {0x01D4, 0x00E00038}, {0x01D5, 0x00000030}, {0x01D4, 0x00E10038}, {0x01D5, 0x00000030}};
static const fixed table_pgraph_nv25[] = {{0x0224, 0x00A8CFFF}, {0x0184, 0x304B1FB6}, {0x02E0, 0x1CBD3883},
                                          {0x02E1, 0x44000000}, {0x0026, 0x40000080}, {0x02E2, 0x000000FF}};
static const fixed table_pgraph_end[] = {
    {0x0051, 0x10000100}, {0x01C5, 0xFFFFFFFF}, {0x0208, 0x00000000}, {0x0209, 0x00000000}, {0x02C8, 0x00000000},
    {0x02C1, 0xFFFFFFFF}, {0x014F, 0x00000000}, {0x0150, 0x00000000}, {0x0151, 0x00007FFF}, {0x0152, 0x00007FFF},
    {0x01C8, 0x00000001}};

/* The instance memory of the driver (byte offsets from the instance
 * base 0x700000; an instance number is the offset / 16):
 *
 * - 0x10000: the hash table (the riva PFIFO state).
 * - 0x12200: the DMA object of video memory (instance 0x1220).
 * - 0x12210: the Kelvin object (instance 0x1221).
 * - 0x12300: the context table of the PGRAPH (32 channels).
 * - 0x13000: the PGRAPH context of channel 0 (0x37F0 bytes on the
 *   NV20, 0x3724 bytes on the NV25 and the NV28, 0x5F48 bytes on the
 *   NV30 and the NV31, 0x46DC bytes on the NV34, 0x577C bytes on the
 *   NV35, the NV36 and the NV38). */
#define RAMIN_DMA 0x12200u
#define RAMIN_KELVIN 0x12210u
#define RAMIN_CTXTAB 0x12300u
#define RAMIN_GRCTX 0x13000u

/* The handles of the objects. The hash of handle h is the XOR of its
 * 9-bit pieces; an entry has 8 bytes: the handle, then the context
 * (valid, the engine, the instance). */
#define H_KELVIN 0x80000018u /* bound to subchannel 7; hash 0x08 */
#define H_DMA_VRAM 0x80000019u /* hash 0x09 */
#define HASH_KELVIN (0x10000u + 8u * 0x08u)
#define HASH_DMA (0x10000u + 8u * 0x09u)

/* The subchannel of the Kelvin object. */
#define SUB_3D 7

/* The classes of the Kelvin object: the NV20, and the NV25 and later
 * (the GeForce FX too). */
#define CLASS_NV20 0x97u
#define CLASS_NV25 0x597u

/* The PGRAPH families of the chips (the chipset numbers of nouveau):
 * the NV20, the NV25 (and the NV28), the NV30 (and the NV31), the NV34,
 * and the NV35 (and the NV36 and the NV38). */
enum { GR_NV20, GR_NV25, GR_NV30, GR_NV34, GR_NV35 };

/* The methods of the Kelvin object (the Mesa nv20_3d.xml.h names). */
enum {
  M_OBJECT = 0x000,
  M_NOP = 0x100,
  M_NOTIFY = 0x104,
  M_SUB_120 = 0x120, /* three words */
  M_DMA_NOTIFY = 0x180,
  M_DMA_TEXTURE0 = 0x184,
  M_DMA_TEXTURE1 = 0x188,
  M_DMA_COLOR = 0x194,
  M_DMA_ZETA = 0x198,
  M_DMA_VTXBUF0 = 0x19C,
  M_DMA_VTXBUF1 = 0x1A0,
  M_DMA_FENCE = 0x1A4,
  M_DMA_QUERY = 0x1A8,
  M_DMA_UNK1AC = 0x1AC, /* NV25 */
  M_DMA_HIERZ = 0x1B0,  /* NV25 */
  M_RT_HORIZ = 0x200,
  M_RT_VERT = 0x204,
  M_RT_FORMAT = 0x208,
  M_RT_PITCH = 0x20C,
  M_COLOR_OFFSET = 0x210,
  M_ZETA_OFFSET = 0x214,
  M_HIERZ_PITCH = 0x22C, /* NV25 */
  M_HIERZ_OFFSET = 0x230,
  M_RC_IN_ALPHA = 0x260, /* combiner n at + 4 n */
  M_RC_FINAL0 = 0x288,
  M_RC_FINAL1 = 0x28C,
  M_SUB_290 = 0x290,
  M_LIGHT_MODEL = 0x294,
  M_FOG_MODE = 0x29C,
  M_FOG_COORD = 0x2A0,
  M_FOG_ENABLE = 0x2A4,
  M_FOG_COLOR = 0x2A8,
  M_VIEWPORT_CLIP_MODE = 0x2B4,
  M_VIEWPORT_CLIP_HORIZ = 0x2C0, /* rectangle n at + 4 n */
  M_VIEWPORT_CLIP_VERT = 0x2E0,
  M_ALPHA_FUNC_ENABLE = 0x300,
  M_BLEND_FUNC_ENABLE = 0x304,
  M_CULL_FACE_ENABLE = 0x308,
  M_DEPTH_TEST_ENABLE = 0x30C,
  M_DITHER_ENABLE = 0x310,
  M_LIGHTING_ENABLE = 0x314,
  M_POINT_PARAMETERS_ENABLE = 0x318, /* two words */
  M_LINE_SMOOTH_ENABLE = 0x320,
  M_POLYGON_SMOOTH_ENABLE = 0x324,
  M_STENCIL_ENABLE = 0x32C,
  M_POLYGON_OFFSET_POINT_ENABLE = 0x330, /* three words */
  M_ALPHA_FUNC_FUNC = 0x33C,
  M_ALPHA_FUNC_REF = 0x340,
  M_BLEND_FUNC_SRC = 0x344,
  M_BLEND_FUNC_DST = 0x348,
  M_BLEND_COLOR = 0x34C,
  M_BLEND_EQUATION = 0x350,
  M_DEPTH_FUNC = 0x354,
  M_COLOR_MASK = 0x358,
  M_DEPTH_WRITE_ENABLE = 0x35C,
  M_STENCIL_MASK = 0x360, /* then the stencil function and operations */
  M_SHADE_MODEL = 0x37C,
  M_LINE_WIDTH = 0x380,
  M_POLYGON_OFFSET_FACTOR = 0x384,
  M_POLYGON_OFFSET_UNITS = 0x388,
  M_POLYGON_MODE_FRONT = 0x38C,
  M_POLYGON_MODE_BACK = 0x390,
  M_DEPTH_RANGE_NEAR = 0x394,
  M_DEPTH_RANGE_FAR = 0x398,
  M_CULL_FACE = 0x39C,
  M_FRONT_FACE = 0x3A0,
  M_NORMALIZE_ENABLE = 0x3A4,
  M_SEPARATE_SPECULAR_ENABLE = 0x3B8,
  M_ENABLED_LIGHTS = 0x3BC,
  M_TEX_GEN_MODE = 0x3C0, /* 16 words */
  M_TEX_MATRIX_ENABLE = 0x420, /* 4 words */
  M_POINT_SIZE = 0x43C,
  M_PROJECTION_MATRIX = 0x680,
  M_FOG_COEFF = 0x9C0,
  M_SUB_9F8 = 0x9F8,
  M_SUB_9FC = 0x9FC,
  M_VIEWPORT_TRANSLATE = 0xA20,
  M_SUB_A1C = 0xA1C, /* NV25 */
  M_RC_CONSTANT_COLOR0 = 0xA60, /* combiner n at + 4 n */
  M_RC_OUT_ALPHA = 0xAA0,
  M_RC_IN_RGB = 0xAC0,
  M_POLYGON_STIPPLE_ENABLE = 0x147C,
  M_POLYGON_STIPPLE_PATTERN = 0x1480, /* 32 words */
  M_VERTEX_POS_4F = 0x1518,
  M_VERTEX_COL_4F = 0x1550,
  M_VERTEX_TX0_4F = 0x15A0,
  M_VERTEX_TX1_4F = 0x15C8,
  M_VERTEX_FOG_1F = 0x1698,
  M_EDGEFLAG_ENABLE = 0x16BC,
  M_COLOR_LOGIC_OP_ENABLE = 0x17BC,
  M_COLOR_LOGIC_OP_OP = 0x17C0,
  M_LIGHT_MODEL_TWO_SIDE_ENABLE = 0x17C4,
  M_SUB_17CC = 0x17CC,
  M_SUB_17E0 = 0x17E0, /* three words */
  M_SUB_17EC = 0x17EC, /* three words */
  M_TEX_SHADER_CULL_MODE = 0x17F8,
  M_VERTEX_BEGIN_END = 0x17FC,
  M_VERTEX_ATTR_4F = 0x1A00, /* attribute n at + 16 n */
  M_TEX_OFFSET = 0x1B00,     /* unit n at + 0x40 n */
  M_TEX_FORMAT = 0x1B04,
  M_TEX_WRAP = 0x1B08,
  M_TEX_ENABLE = 0x1B0C,
  M_TEX_FILTER = 0x1B14,
  M_DEPTH_CLAMP = 0x1D78,
  M_MULTISAMPLE_CONTROL = 0x1D7C,
  M_SUB_1D80 = 0x1D80,
  M_SUB_1D84 = 0x1D84,
  M_SUB_1D88 = 0x1D88, /* NV25 */
  M_SUB_1DA4 = 0x1DA4, /* NV25 */
  M_RC_COLOR0 = 0x1E20, /* two words */
  M_RC_OUT_RGB = 0x1E40, /* combiner n at + 4 n */
  M_RC_ENABLE = 0x1E60,
  M_SUB_1E68 = 0x1E68,
  M_TEX_RCOMP = 0x1E6C,
  M_TEX_SHADER_OP = 0x1E70,
  M_ENGINE = 0x1E94,
  M_SUB_1E98 = 0x1E98
};

/* The values of VERTEX_BEGIN_END. */
#define PRIM_STOP 0u
#define PRIM_TRIANGLES 5u

/* The values of RT_FORMAT: linear surfaces, a 16-bit Z buffer and
 * R5G6B5 color. */
#define RT_LINEAR_Z16_R5G6B5 0x113u

/* The values of TEX_FORMAT: DMA object 0, no border, two dimensions,
 * and the bit 16 that the Mesa driver sets. */
#define TF_FIXED 0x10029u
#define TF_A4R4G4B4 0x400u
#define TF_R5G6B5 0x500u
#define TF_MIPMAP 0x80000u

/* The values of TEX_WRAP (S in bits 0 to 7, T in bits 8 to 15, R in
 * bits 16 to 23). */
#define TF_REPEAT 1u
#define TF_CLAMP 3u /* clamp to edge */

/* The values of TEX_ENABLE, TEX_FILTER and TEX_SHADER_OP. */
#define TE_ENABLE 0x40000000u
#define FILTER_NEAREST 1u
#define FILTER_LINEAR 2u
#define FILTER_NEAREST_MIPMAP_NEAREST 3u
#define FILTER_LINEAR_MIPMAP_NEAREST 4u
#define FILTER_FIXED 0x2000u /* 2 << 12, as the Mesa driver sets it */
#define SHADER_TEXTURE_2D 1u /* for unit n: << 5 n */

/* The inputs of the register combiners: a source, the usage of its
 * alpha (or of its color) and a mapping. */
enum {
  RC_ZERO = 0x0,
  RC_FOG = 0x3,
  RC_PRIMARY = 0x4,
  RC_TEXTURE0 = 0x8,
  RC_TEXTURE1 = 0x9,
  RC_SPARE0 = 0xC,
  RC_ALPHA = 0x10, /* the alpha of the source */
  RC_INVERT = 0x20 /* 1 - the input */
};
#define RC_ONE (RC_ZERO | RC_INVERT)
#define RC_OUT_AB_SPARE0 0xC0u   /* spare0 = A B */
#define RC_OUT_SUM_SPARE0 0xC00u /* spare0 = A B + C D */

/* The color combines of glide.c, as the driver knows them. */
enum { COMBINE_COLOR, COMBINE_REPLACE, COMBINE_MODULATE, COMBINE_DECAL };

/* The alpha combines of glide.c: the vertex alpha, the texture alpha,
 * or their product. */
enum { ALPHA_VERTEX, ALPHA_TEXTURE, ALPHA_PRODUCT };

/* The texture combines of TMU 0: its texture, its texture times the
 * texture of TMU 1, or the texture of TMU 1. */
enum { TMU_LOCAL, TMU_PRODUCT, TMU_OTHER };

/* A texture that TexSource selected for a TMU. */
typedef struct {
  int valid, wlog, hlog, levels, alpha, min_linear, mag_linear, mipmap;
  float ss, ts; /* the scales from S and T to 0 to 1 */
  uint32_t addr, wrap;
} unit_texture;

/* The number of methods that the driver keeps (all the state methods
 * are below 0x2000). */
#define SHADOW (0x2000 / 4)

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *lfb;  /* video memory (region 1) */
  volatile uint8_t *regs; /* the registers (region 0, 16 MB) */
  uint32_t lfb_phys, memory;
  int nv25; /* 1 on the NV25 and later: the Kelvin class 0x597 */
  int gr;       /* the PGRAPH family: GR_NV20 to GR_NV35 */
  int chipset;  /* 0x20, 0x25, 0x30, 0x31, 0x34, 0x35 or 0x36 */
  unsigned fifo_free;  /* the free FIFO entries that the driver knows of */
  unsigned fifo_empty; /* the free FIFO entries of an empty FIFO */
  int open, width, height, stride, origin;
  uint32_t buffer[2]; /* the byte offsets of the color buffers */
  int back;           /* the color buffer that is drawn */
  uint32_t zbuffer, hierz, hierz_pitch, tex_min[2], tex_max[2];
  /* The state that Glide sets. */
  int depth, depth_func, depth_mask, color_mask, fog, dither;
  int color_combine, alpha_combine, tmu_combine;
  int blend_src, blend_dst, alpha_func, alpha_ref;
  uint8_t fog_table[GR_FOG_TABLE_SIZE];
  float fog_w[GR_FOG_TABLE_SIZE];
  uint32_t fog_color; /* 0xRRGGBB */
  int clip[4];        /* minx, miny, maxx, maxy (Glide coordinates) */
  unit_texture tex[2];
  /* The values that the driver wrote last to the state methods. */
  uint32_t shadow[SHADOW];
  uint8_t known[SHADOW];
  uint16_t *lock; /* the copy of a locked buffer */
  int lock_origin;
} gf;

/* The PCI IDs of the NV20 (the GeForce3, the GeForce3 Ti 200, the
 * GeForce3 Ti 500 and the Quadro DCC), the NV25 (the GeForce4 Ti 4200,
 * 4400 and 4600, the Quadro4 700, 750 and 900 XGL), the NV28 (the
 * GeForce4 Ti 4800, 4800 SE and 4200 with AGP 8X, the GeForce4 Ti 4200
 * Go, the Quadro4 780 and 980 XGL and the Quadro4 700 GoGL), and the
 * AGP and PCI GeForce FX cards: the NV30 (030xh: the GeForce FX 5800
 * and the Quadro FX 1000 and 2000), the NV31 (031xh: the GeForce FX
 * 5600), the NV34 (032xh: the GeForce FX 5100, 5200 and 5500), the NV35
 * and the NV38 (033xh: the GeForce FX 5900 and 5950, the Quadro FX 700
 * and 3000) and the NV36 (034xh: the GeForce FX 5700). The IDs come
 * from the PCI ID database (pci.ids). */
static const sgl_pci_id nv20_ids[] = {
    {0x10DE, 0x0200}, {0x10DE, 0x0201}, {0x10DE, 0x0202}, {0x10DE, 0x0203}, {0x10DE, 0x0250}, {0x10DE, 0x0251},
    {0x10DE, 0x0253}, {0x10DE, 0x0258}, {0x10DE, 0x0259}, {0x10DE, 0x025B}, {0x10DE, 0x0280}, {0x10DE, 0x0281},
    {0x10DE, 0x0282}, {0x10DE, 0x0286}, {0x10DE, 0x0288}, {0x10DE, 0x0289}, {0x10DE, 0x028C}, {0x10DE, 0x0300},
    {0x10DE, 0x0301}, {0x10DE, 0x0302}, {0x10DE, 0x0308}, {0x10DE, 0x0309}, {0x10DE, 0x0311}, {0x10DE, 0x0312},
    {0x10DE, 0x0314}, {0x10DE, 0x0316}, {0x10DE, 0x0318}, {0x10DE, 0x031A}, {0x10DE, 0x031B}, {0x10DE, 0x031C},
    {0x10DE, 0x0320}, {0x10DE, 0x0321}, {0x10DE, 0x0322}, {0x10DE, 0x0323}, {0x10DE, 0x0324}, {0x10DE, 0x0325},
    {0x10DE, 0x0326}, {0x10DE, 0x0327}, {0x10DE, 0x0328}, {0x10DE, 0x0329}, {0x10DE, 0x032A}, {0x10DE, 0x032B},
    {0x10DE, 0x032C}, {0x10DE, 0x032D}, {0x10DE, 0x032E}, {0x10DE, 0x032F}, {0x10DE, 0x0330}, {0x10DE, 0x0331},
    {0x10DE, 0x0332}, {0x10DE, 0x0333}, {0x10DE, 0x0334}, {0x10DE, 0x0338}, {0x10DE, 0x033F}, {0x10DE, 0x0341},
    {0x10DE, 0x0342}, {0x10DE, 0x0343}, {0x10DE, 0x0344}, {0x10DE, 0x0347}, {0x10DE, 0x0348}, {0x10DE, 0x034C},
    {0x10DE, 0x034D}, {0x10DE, 0x034E}, {0, 0}};

/* Gives the chipset number of a PCI device ID of nv20_ids: the third
 * hex digit tells the chip of the GeForce FX. */
static int chipset_of(uint16_t device) {
  static const uint8_t fx[5] = {0x30, 0x31, 0x34, 0x35, 0x36};
  if (device >= 0x0300 && device < 0x0350) return fx[(device >> 4) & 0xF];
  return device >= 0x0250 ? 0x25 : 0x20;
}

/* Gives the PGRAPH family of a chipset (the gr of each chipset in
 * nvkm/engine/device/base.c). */
static int gr_of(int chipset) {
  switch (chipset) {
    case 0x20: return GR_NV20;
    case 0x25: return GR_NV25;
    case 0x30: case 0x31: return GR_NV30;
    case 0x34: return GR_NV34;
    default: return GR_NV35;
  }
}

/* Reads a 32-bit register. */
static uint32_t rd(uint32_t reg) { return *(volatile uint32_t *)(gf.regs + reg); }

/* Writes a 32-bit register. */
static void wr(uint32_t reg, uint32_t value) { SGL_NV_STORE(gf.regs + reg, value); }

/* Writes the table of fixed state t of n entries to the unit at unit. */
static void load(uint32_t unit, const fixed *t, size_t n) {
  size_t i;
  for (i = 0; i < n; i++) wr(unit + 4u * t[i].index, t[i].value);
}

/* Gives the free entries of the FIFO: the 16-bit FifoFree of
 * subchannel 0 counts bytes. */
static unsigned fifo_free(void) { return (unsigned)(*(volatile uint16_t *)(gf.regs + U_FIFO + 0x10) >> 2); }

/* Waits until the FIFO has n free entries. Stops after about one
 * second. */
static void fifo(unsigned n) {
  uint32_t start;
  if (gf.fifo_free >= n) {
    gf.fifo_free -= n;
    return;
  }
  start = sgl_dos_ms();
  do
    gf.fifo_free = fifo_free();
  while (gf.fifo_free < n && sgl_dos_ms() - start < 1000);
  gf.fifo_free = gf.fifo_free >= n ? gf.fifo_free - n : 0;
}

/* Writes the method mthd of the Kelvin object. The caller reserved the
 * FIFO entry. */
static void method(uint32_t mthd, uint32_t value) { SGL_NV_STORE(gf.regs + U_FIFO + 0x2000u * SUB_3D + mthd, value); }

/* Writes the method mthd of the Kelvin object, with its FIFO entry. */
static void put(uint32_t mthd, uint32_t value) {
  fifo(1);
  method(mthd, value);
  if (mthd < 4u * SHADOW) {
    gf.shadow[mthd / 4] = value;
    gf.known[mthd / 4] = 1;
  }
}

/* Writes the state method mthd when its value changes. */
static void state(uint32_t mthd, uint32_t value) {
  if (gf.known[mthd / 4] && gf.shadow[mthd / 4] == value) return;
  put(mthd, value);
}

/* Gives the 32 bits of the IEEE single float f. */
static uint32_t float_bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof u);
  return u;
}

/* Writes the float method mthd of the Kelvin object. */
static void put_float(uint32_t mthd, float f) { put(mthd, float_bits(f)); }

/* Waits until the card has done all the commands: the FIFO is empty and
 * the PGRAPH is not busy. Stops after about one second. */
static void idle(void) {
  uint32_t start = sgl_dos_ms();
  if (!gf.regs) return;
  while ((fifo_free() < gf.fifo_empty || (rd(U_PGRAPH + 0x700) & 1)) && sgl_dos_ms() - start < 1000) {
  }
  gf.fifo_free = 0;
}

/* Gives the screen row of a Glide y. */
static float screen_y(float y) { return gf.origin == GR_ORIGIN_LOWER_LEFT ? (float)gf.height - y : y; }


/* grGlideInit: finds the card, enables its memory space and maps the
 * registers (region 0, 16 MB). The device ID tells the chip. */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&gf, 0, sizeof gf);
  if (!sgl_pci_find(nv20_ids, 0, &gf.pci)) return;
  regs_phys = sgl_pci_bar(&gf.pci, 0);
  gf.lfb_phys = sgl_pci_bar(&gf.pci, 1);
  if (!regs_phys || !gf.lfb_phys) return;
  gf.chipset = chipset_of(gf.pci.device);
  gf.gr = gr_of(gf.chipset);
  gf.nv25 = gf.gr != GR_NV20;
  sgl_pci_write16(&gf.pci, 0x04, (uint16_t)(sgl_pci_read16(&gf.pci, 0x04) | 0x0002));
  gf.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, 0x1000000ul);
}

static void SGL_GLIDE_CALL gr_glide_shutdown(void);

/* grSstQueryHardware: one board with two TMUs, as a Voodoo2
 * (GrHwConfiguration as 32-bit words). */
static int SGL_GLIDE_CALL gr_sst_query_hardware(void *config) {
  int32_t *hw = (int32_t *)config;
  if (!gf.regs) return 0;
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

/* Gives the top screen row of the clip window. */
static int clip_top(void) { return gf.origin == GR_ORIGIN_LOWER_LEFT ? gf.height - gf.clip[3] : gf.clip[1]; }

/* grClipWindow: the clip rectangle (the maxima are not in it). The
 * render target rectangle of the Kelvin object is the scissor box. */
static void SGL_GLIDE_CALL gr_clip_window(unsigned long minx, unsigned long miny, unsigned long maxx,
                                          unsigned long maxy) {
  gf.clip[0] = (int)minx, gf.clip[1] = (int)miny, gf.clip[2] = (int)maxx, gf.clip[3] = (int)maxy;
  if (!gf.open) return;
  state(M_RT_HORIZ, ((uint32_t)(gf.clip[2] - gf.clip[0]) << 16) | (uint32_t)gf.clip[0]);
  state(M_RT_VERT, ((uint32_t)(gf.clip[3] - gf.clip[1]) << 16) | (uint32_t)clip_top());
}


/* Writes the 4 x 4 identity matrix to the 16 methods at mthd. */
static void identity(uint32_t mthd) {
  int i;
  for (i = 0; i < 16; i++) put_float(mthd + 4u * (uint32_t)i, i % 5 == 0 ? 1.0f : 0.0f);
}

/* Points the Kelvin object to the back buffer. */
static void target(void) { put(M_COLOR_OFFSET, gf.buffer[gf.back]); }

/* Writes the 32-bit value v at the byte offset offset of instance
 * memory (from the instance base 0x700000). */
static void ramin(uint32_t offset, uint32_t v) { wr(U_PRAMIN - 0x10000u + offset, v); }

/* Writes value to the words of the PGRAPH context from first to last
 * (byte offsets), with a step of step bytes. */
static void context_fill(uint32_t first, uint32_t last, uint32_t step, uint32_t value) {
  uint32_t i;
  for (i = first; i <= last; i += step) ramin(RAMIN_GRCTX + i, value);
}

/* A part of the default PGRAPH context: value in the words from first
 * to last (byte offsets), with a step of step bytes. */
typedef struct {
  uint16_t first, last, step;
  uint32_t value;
} ctx_fill;

/* The default PGRAPH contexts of channel 0 of the nouveau driver (the
 * chan_new functions of nvkm/engine/gr): the NV20 (nv20.c), the NV25
 * and the NV28 (nv25.c), the NV30 and the NV31 (nv30.c), the NV34
 * (nv34.c), and the NV35, the NV36 and the NV38 (nv35.c). The first
 * word of each table makes the context valid for channel 0. */
static const ctx_fill ctx_nv20[] = {
    {0x0000, 0x0000, 4, 0x00000001}, {0x033C, 0x033C, 4, 0xFFFF0000}, {0x03A0, 0x03A4, 4, 0x0FFF0000},
    {0x047C, 0x047C, 4, 0x00000101}, {0x0490, 0x0490, 4, 0x00000111}, {0x04A8, 0x04A8, 4, 0x44400000},
    {0x04D4, 0x04E0, 4, 0x00030303}, {0x04F4, 0x0500, 4, 0x00080000}, {0x050C, 0x0518, 4, 0x01012000},
    {0x051C, 0x0528, 4, 0x000105B8}, {0x052C, 0x0538, 4, 0x00080008}, {0x055C, 0x0598, 4, 0x07FF0000},
    {0x05A4, 0x05A4, 4, 0x4B7FFFFF}, {0x05FC, 0x05FC, 4, 0x00000001}, {0x0604, 0x0604, 4, 0x00004000},
    {0x0610, 0x0610, 4, 0x00000001}, {0x0618, 0x0618, 4, 0x00040000}, {0x061C, 0x061C, 4, 0x00010000},
    {0x1C1C, 0x248C, 16, 0x10700FF9}, {0x1C20, 0x2490, 16, 0x0436086C}, {0x1C24, 0x2494, 16, 0x000C001B},
    {0x281C, 0x281C, 4, 0x3F800000}, {0x2830, 0x2830, 4, 0x3F800000}, {0x285C, 0x285C, 4, 0x40000000},
    {0x2860, 0x2860, 4, 0x3F800000}, {0x2864, 0x2864, 4, 0x3F000000}, {0x286C, 0x286C, 4, 0x40000000},
    {0x2870, 0x2870, 4, 0x3F800000}, {0x2878, 0x2878, 4, 0xBF800000}, {0x2880, 0x2880, 4, 0xBF800000},
    {0x34A4, 0x34A4, 4, 0x000FE000}, {0x3530, 0x3530, 4, 0x000003F8}, {0x3540, 0x3540, 4, 0x002FE000},
    {0x355C, 0x3578, 4, 0x001C527C}};

static const ctx_fill ctx_nv25[] = {
    {0x0028, 0x0028, 4, 0x00000001}, {0x035C, 0x035C, 4, 0xFFFF0000}, {0x03C0, 0x03C4, 4, 0x0FFF0000},
    {0x049C, 0x049C, 4, 0x00000101}, {0x04B0, 0x04B0, 4, 0x00000111}, {0x04C8, 0x04C8, 4, 0x00000080},
    {0x04CC, 0x04CC, 4, 0xFFFF0000}, {0x04D0, 0x04D0, 4, 0x00000001}, {0x04E4, 0x04E4, 4, 0x44400000},
    {0x04FC, 0x04FC, 4, 0x4B800000}, {0x0510, 0x051C, 4, 0x00030303}, {0x0530, 0x053C, 4, 0x00080000},
    {0x0548, 0x0554, 4, 0x01012000}, {0x0558, 0x0564, 4, 0x000105B8}, {0x0568, 0x0574, 4, 0x00080008},
    {0x0598, 0x05D4, 4, 0x07FF0000}, {0x05E0, 0x05E0, 4, 0x4B7FFFFF}, {0x0620, 0x0620, 4, 0x00000080},
    {0x0624, 0x0624, 4, 0x30201000}, {0x0628, 0x0628, 4, 0x70605040}, {0x062C, 0x062C, 4, 0xB0A09080},
    {0x0630, 0x0630, 4, 0xF0E0D0C0}, {0x0664, 0x0664, 4, 0x00000001}, {0x066C, 0x066C, 4, 0x00004000},
    {0x0678, 0x0678, 4, 0x00000001}, {0x0680, 0x0680, 4, 0x00040000}, {0x0684, 0x0684, 4, 0x00010000},
    {0x1B04, 0x2374, 16, 0x10700FF9}, {0x1B08, 0x2378, 16, 0x0436086C}, {0x1B0C, 0x237C, 16, 0x000C001B},
    {0x2704, 0x2704, 4, 0x3F800000}, {0x2718, 0x2718, 4, 0x3F800000}, {0x2744, 0x2744, 4, 0x40000000},
    {0x2748, 0x2748, 4, 0x3F800000}, {0x274C, 0x274C, 4, 0x3F000000}, {0x2754, 0x2754, 4, 0x40000000},
    {0x2758, 0x2758, 4, 0x3F800000}, {0x2760, 0x2760, 4, 0xBF800000}, {0x2768, 0x2768, 4, 0xBF800000},
    {0x308C, 0x308C, 4, 0x000FE000}, {0x3108, 0x3108, 4, 0x000003F8}, {0x3468, 0x3468, 4, 0x002FE000},
    {0x3484, 0x34A0, 4, 0x001C527C}};

static const ctx_fill ctx_nv30[] = {
    {0x0028, 0x0028, 4, 0x00000001}, {0x0410, 0x0410, 4, 0x00000101}, {0x0424, 0x0424, 4, 0x00000111},
    {0x0428, 0x0428, 4, 0x00000060}, {0x0444, 0x0444, 4, 0x00000080}, {0x0448, 0x0448, 4, 0xFFFF0000},
    {0x044C, 0x044C, 4, 0x00000001}, {0x0460, 0x0460, 4, 0x44400000}, {0x048C, 0x048C, 4, 0xFFFF0000},
    {0x04E0, 0x04E4, 4, 0x0FFF0000}, {0x04EC, 0x04EC, 4, 0x00011100}, {0x0508, 0x0544, 4, 0x07FF0000},
    {0x0550, 0x0550, 4, 0x4B7FFFFF}, {0x058C, 0x058C, 4, 0x00000080}, {0x0590, 0x0590, 4, 0x30201000},
    {0x0594, 0x0594, 4, 0x70605040}, {0x0598, 0x0598, 4, 0xB8A89888}, {0x059C, 0x059C, 4, 0xF8E8D8C8},
    {0x05B0, 0x05B0, 4, 0xB0000000}, {0x0600, 0x063C, 4, 0x00010588}, {0x0640, 0x067C, 4, 0x00030303},
    {0x06C0, 0x06FC, 4, 0x0008AAE4}, {0x0700, 0x073C, 4, 0x01012000}, {0x0740, 0x077C, 4, 0x00080008},
    {0x085C, 0x085C, 4, 0x00040000}, {0x0860, 0x0860, 4, 0x00010000}, {0x0864, 0x0870, 4, 0x00040004},
    {0x1F18, 0x3088, 16, 0x10700FF9}, {0x1F1C, 0x308C, 16, 0x0436086C}, {0x1F20, 0x3090, 16, 0x000C001B},
    {0x30B8, 0x30C4, 4, 0x0000FFFF}, {0x344C, 0x344C, 4, 0x3F800000}, {0x3808, 0x3808, 4, 0x3F800000},
    {0x381C, 0x381C, 4, 0x3F800000}, {0x3848, 0x3848, 4, 0x40000000}, {0x384C, 0x384C, 4, 0x3F800000},
    {0x3850, 0x3850, 4, 0x3F000000}, {0x3858, 0x3858, 4, 0x40000000}, {0x385C, 0x385C, 4, 0x3F800000},
    {0x3864, 0x3864, 4, 0xBF800000}, {0x386C, 0x386C, 4, 0xBF800000}};

static const ctx_fill ctx_nv34[] = {
    {0x0028, 0x0028, 4, 0x00000001}, {0x040C, 0x040C, 4, 0x01000101}, {0x0420, 0x0420, 4, 0x00000111},
    {0x0424, 0x0424, 4, 0x00000060}, {0x0440, 0x0440, 4, 0x00000080}, {0x0444, 0x0444, 4, 0xFFFF0000},
    {0x0448, 0x0448, 4, 0x00000001}, {0x045C, 0x045C, 4, 0x44400000}, {0x0480, 0x0480, 4, 0xFFFF0000},
    {0x04D4, 0x04D8, 4, 0x0FFF0000}, {0x04E0, 0x04E0, 4, 0x00011100}, {0x04FC, 0x0538, 4, 0x07FF0000},
    {0x0544, 0x0544, 4, 0x4B7FFFFF}, {0x057C, 0x057C, 4, 0x00000080}, {0x0580, 0x0580, 4, 0x30201000},
    {0x0584, 0x0584, 4, 0x70605040}, {0x0588, 0x0588, 4, 0xB8A89888}, {0x058C, 0x058C, 4, 0xF8E8D8C8},
    {0x05A0, 0x05A0, 4, 0xB0000000}, {0x05F0, 0x062C, 4, 0x00010588}, {0x0630, 0x066C, 4, 0x00030303},
    {0x06B0, 0x06EC, 4, 0x0008AAE4}, {0x06F0, 0x072C, 4, 0x01012000}, {0x0730, 0x076C, 4, 0x00080008},
    {0x0850, 0x0850, 4, 0x00040000}, {0x0854, 0x0854, 4, 0x00010000}, {0x0858, 0x0864, 4, 0x00040004},
    {0x15AC, 0x271C, 16, 0x10700FF9}, {0x15B0, 0x2720, 16, 0x0436086C}, {0x15B4, 0x2724, 16, 0x000C001B},
    {0x274C, 0x2758, 4, 0x0000FFFF}, {0x2AE0, 0x2AE0, 4, 0x3F800000}, {0x2E9C, 0x2E9C, 4, 0x3F800000},
    {0x2EB0, 0x2EB0, 4, 0x3F800000}, {0x2EDC, 0x2EDC, 4, 0x40000000}, {0x2EE0, 0x2EE0, 4, 0x3F800000},
    {0x2EE4, 0x2EE4, 4, 0x3F000000}, {0x2EEC, 0x2EEC, 4, 0x40000000}, {0x2EF0, 0x2EF0, 4, 0x3F800000},
    {0x2EF8, 0x2EF8, 4, 0xBF800000}, {0x2F00, 0x2F00, 4, 0xBF800000}};

static const ctx_fill ctx_nv35[] = {
    {0x0028, 0x0028, 4, 0x00000001}, {0x040C, 0x040C, 4, 0x00000101}, {0x0420, 0x0420, 4, 0x00000111},
    {0x0424, 0x0424, 4, 0x00000060}, {0x0440, 0x0440, 4, 0x00000080}, {0x0444, 0x0444, 4, 0xFFFF0000},
    {0x0448, 0x0448, 4, 0x00000001}, {0x045C, 0x045C, 4, 0x44400000}, {0x0488, 0x0488, 4, 0xFFFF0000},
    {0x04DC, 0x04E0, 4, 0x0FFF0000}, {0x04E8, 0x04E8, 4, 0x00011100}, {0x0504, 0x0540, 4, 0x07FF0000},
    {0x054C, 0x054C, 4, 0x4B7FFFFF}, {0x0588, 0x0588, 4, 0x00000080}, {0x058C, 0x058C, 4, 0x30201000},
    {0x0590, 0x0590, 4, 0x70605040}, {0x0594, 0x0594, 4, 0xB8A89888}, {0x0598, 0x0598, 4, 0xF8E8D8C8},
    {0x05AC, 0x05AC, 4, 0xB0000000}, {0x0604, 0x0640, 4, 0x00010588}, {0x0644, 0x0680, 4, 0x00030303},
    {0x06C4, 0x0700, 4, 0x0008AAE4}, {0x0704, 0x0740, 4, 0x01012000}, {0x0744, 0x0780, 4, 0x00080008},
    {0x0860, 0x0860, 4, 0x00040000}, {0x0864, 0x0864, 4, 0x00010000}, {0x0868, 0x0874, 4, 0x00040004},
    {0x1F1C, 0x308C, 16, 0x10700FF9}, {0x1F20, 0x3090, 16, 0x0436086C}, {0x1F24, 0x3094, 16, 0x000C001B},
    {0x30BC, 0x30C8, 4, 0x0000FFFF}, {0x3450, 0x3450, 4, 0x3F800000}, {0x380C, 0x380C, 4, 0x3F800000},
    {0x3820, 0x3820, 4, 0x3F800000}, {0x384C, 0x384C, 4, 0x40000000}, {0x3850, 0x3850, 4, 0x3F800000},
    {0x3854, 0x3854, 4, 0x3F000000}, {0x385C, 0x385C, 4, 0x40000000}, {0x3860, 0x3860, 4, 0x3F800000},
    {0x3868, 0x3868, 4, 0xBF800000}, {0x3870, 0x3870, 4, 0xBF800000}};

/* The default context and the size of the context of each PGRAPH
 * family (GR_NV20 to GR_NV35). */
static const struct {
  const ctx_fill *fill;
  size_t count;
  uint32_t size;
} contexts[5] = {{ctx_nv20, sizeof ctx_nv20 / sizeof ctx_nv20[0], 0x37F0u},
                 {ctx_nv25, sizeof ctx_nv25 / sizeof ctx_nv25[0], 0x3724u},
                 {ctx_nv30, sizeof ctx_nv30 / sizeof ctx_nv30[0], 0x5F48u},
                 {ctx_nv34, sizeof ctx_nv34 / sizeof ctx_nv34[0], 0x46DCu},
                 {ctx_nv35, sizeof ctx_nv35 / sizeof ctx_nv35[0], 0x577Cu}};

/* Makes the PGRAPH context of channel 0 at RAMIN_GRCTX: zeros, then the
 * default values of the chip. */
static void make_context(void) {
  size_t i;
  context_fill(0, contexts[gf.gr].size - 4u, 4, 0);
  for (i = 0; i < contexts[gf.gr].count; i++) {
    const ctx_fill *f = &contexts[gf.gr].fill[i];
    context_fill(f->first, f->last, f->step, f->value);
  }
}

/* Writes a value through the RDI window of the PGRAPH. */
static void rdi(uint32_t index, uint32_t value) {
  wr(U_PGRAPH + 0x750, index);
  wr(U_PGRAPH + 0x754, value);
}

/* Sets the PGRAPH of the NV20, the NV25 and the NV28 as the init
 * function of the nouveau driver does (nv20_gr_init), without the
 * tiled regions. */
static void pgraph_init_nv20(void) {
  uint32_t i;
  wr(U_PGRAPH + 0x780, RAMIN_CTXTAB >> 4);
  wr(U_PGRAPH + 0x750, gf.nv25 ? 0x02C80000u : 0x003D0000u);
  for (i = 0; i < (gf.nv25 ? 32u : 15u); i++) wr(U_PGRAPH + 0x754, 0);
  load(U_PGRAPH, table_pgraph, sizeof table_pgraph / sizeof table_pgraph[0]);
  if (gf.nv25)
    load(U_PGRAPH, table_pgraph_nv25, sizeof table_pgraph_nv25 / sizeof table_pgraph_nv25[0]);
  else
    load(U_PGRAPH, table_pgraph_nv20, sizeof table_pgraph_nv20 / sizeof table_pgraph_nv20[0]);
  load(U_PGRAPH, table_pgraph_end, sizeof table_pgraph_end / sizeof table_pgraph_end[0]);
  wr(U_PGRAPH + 0x9A0, rd(U_PFB + 0x324));
  rdi(0x00EA000C, rd(U_PFB + 0x324));
  wr(U_PGRAPH + 0x710, (rd(U_PGRAPH + 0x710) & 0x0007FF00u) | 0x00020100u);
  wr(U_PGRAPH + 0x9A4, rd(U_PFB + 0x200));
  wr(U_PGRAPH + 0x9A8, rd(U_PFB + 0x204));
  rdi(0x00EA0000, rd(U_PFB + 0x200));
  rdi(0x00EA0004, rd(U_PFB + 0x204));
  wr(U_PGRAPH + 0x864, gf.memory - 2u);
  wr(U_PGRAPH + 0x868, gf.memory - 2u);
}

/* The PGRAPH of the GeForce FX, as nv30_gr_init of the nouveau driver
 * sets it (the indices of 32-bit registers in the PGRAPH). */
static const fixed table_pgraph_nv30[] = {
    {0x0040, 0xFFFFFFFF}, {0x0050, 0xFFFFFFFF}, {0x0020, 0xFFFFFFFF}, {0x0020, 0x00000000}, {0x0021, 0x401287C0},
    {0x0224, 0x01B463FF}, {0x0023, 0xF2DE0475}, {0x0024, 0x00008000}, {0x0184, 0xF04BDFF6}, {0x02E0, 0x1003D888},
    {0x02E1, 0x0C000000}, {0x0026, 0x00000000}, {0x0027, 0x0005AD00}, {0x02E2, 0x62FF00FF}, {0x0028, 0x00000000},
    {0x0029, 0x00000008}, {0x022A, 0xB784A400}, {0x02E8, 0x002F8685}, {0x02E9, 0x00231F3F}, {0x0229, 0x40000020}};

/* Sets the PGRAPH of the GeForce FX as nv30_gr_init of the nouveau
 * driver does: the context table, the debug registers, the RDI values
 * of the NV34, the context control and the memory configuration. */
static void pgraph_init_nv30(void) {
  wr(U_PGRAPH + 0x780, RAMIN_CTXTAB >> 4);
  load(U_PGRAPH, table_pgraph_nv30, sizeof table_pgraph_nv30 / sizeof table_pgraph_nv30[0]);
  if (gf.chipset == 0x34) {
    rdi(0x00EA0004, 0x00200201);
    rdi(0x00EA0008, 0x00000008);
    rdi(0x00EA0000, 0x00000032);
    rdi(0x00E00004, 0x00000002);
  }
  wr(U_PGRAPH + 0x0C0, 0x00000016);
  wr(U_PGRAPH + 0x144, 0x10000100);
  wr(U_PGRAPH + 0x714, 0xFFFFFFFFu);
  wr(U_PGRAPH + 0x75C, 0x00000001);
  wr(U_PGRAPH + 0x9A4, rd(U_PFB + 0x200));
  wr(U_PGRAPH + 0x9A8, rd(U_PFB + 0x204));
  if (gf.chipset != 0x34) {
    rdi(0x00EA0000, rd(U_PFB + 0x200));
    rdi(0x00EA0004, rd(U_PFB + 0x204));
  }
}

/* Gives a memory refresh value of the GeForce FX (calc_ref of the
 * nouveau driver, subdev/fb/nv30.c): four bytes from the byte i of l,
 * each with the bias of the chip for k and j. */
static uint32_t fb_ref(uint32_t l, int k, int i) {
  uint32_t x = 0;
  int j;
  for (j = 0; j < 4; j++) {
    int b = 0, m;
    /* The NV30 has no bias; the later chips have it at 0x122C. */
    if (gf.chipset > 0x30) b = (int)((rd(0x122Cu + 0x10u * (uint32_t)k + 4u * (uint32_t)j) >> (4 * (i ^ 1))) & 0xFu);
    m = (int)((l >> (8 * i)) & 0xFFu) + 2 * (b & 8 ? b - 16 : b);
    m = m < 0 ? 0 : m > 0x1F ? 0x1F : m;
    x |= (0x80u | (uint32_t)m) << (8 * j);
  }
  return x;
}

/* Sets the memory timing registers of the NV30, the NV31 and the NV35
 * as nv30_fb_init of the nouveau driver does (the count is the number
 * of ROP units: 2 on the NV31, 4 on the others). */
static void fb_init_nv30(void) {
  uint32_t l = rd(U_PFB + 0x3D0);
  int n = gf.chipset == 0x31 ? 2 : 4, i, j;
  if (gf.chipset != 0x30 && gf.chipset != 0x31 && gf.chipset != 0x35) return;
  for (i = 0; i < n; i++) {
    for (j = 0; j < 3; j++) wr(U_PFB + 0x37C + 0xCu * (uint32_t)i + 4u * (uint32_t)j, fb_ref(l, 0, j));
    for (j = 0; j < 2; j++) wr(U_PFB + 0x3AC + 8u * (uint32_t)i + 4u * (uint32_t)j, fb_ref(l, 1, j));
  }
}

/* Loads the fixed state: the PMC, the PTIMER and the PFIFO of the riva
 * driver, the objects, the hash entries and the PGRAPH context of
 * channel 0 in instance memory, and the PGRAPH of the nouveau driver.
 * Then it marks the context of the PGRAPH as not loaded: the first
 * method of channel 0 loads the context of the context table. */
static void load_fixed(void) {
  uint32_t i;
  load(U_PMC, table_pmc, sizeof table_pmc / sizeof table_pmc[0]);
  load(U_PTIMER, table_ptimer, sizeof table_ptimer / sizeof table_ptimer[0]);
  load(U_PFIFO, table_pfifo, sizeof table_pfifo / sizeof table_pfifo[0]);
  /* The tiled regions of the PFB are off (the XFree86 nv driver). */
  for (i = 0; i < 8; i++) {
    wr(U_PFB + 0x240 + 0x10u * i, 0);
    wr(U_PFB + 0x244 + 0x10u * i, gf.memory - 1u);
  }
  /* The DMA object of video memory (class 0x3D, linear, read and
   * write) and the Kelvin object. */
  ramin(RAMIN_DMA, 0x0000303Du);
  ramin(RAMIN_DMA + 4, gf.memory - 1u);
  ramin(RAMIN_DMA + 8, 0x00000002u);
  ramin(RAMIN_DMA + 12, 0x00000002u);
  ramin(RAMIN_KELVIN, gf.nv25 ? CLASS_NV25 : CLASS_NV20);
  for (i = 4; i < 16; i += 4) ramin(RAMIN_KELVIN + i, 0);
  /* The hash entries: the DMA object in engine 0 (software), the
   * Kelvin object in engine 1 (the PGRAPH). */
  ramin(HASH_DMA, H_DMA_VRAM);
  ramin(HASH_DMA + 4, 0x80000000u | (RAMIN_DMA >> 4));
  ramin(HASH_KELVIN, H_KELVIN);
  ramin(HASH_KELVIN + 4, 0x80010000u | (RAMIN_KELVIN >> 4));
  /* The context table: channel 0 has the context at RAMIN_GRCTX. */
  make_context();
  ramin(RAMIN_CTXTAB, RAMIN_GRCTX >> 4);
  for (i = 1; i < 32; i++) ramin(RAMIN_CTXTAB + 4u * i, 0);
  if (gf.gr >= GR_NV30) {
    fb_init_nv30();
    pgraph_init_nv30();
  } else {
    pgraph_init_nv20();
  }
  for (i = 0; i < 32; i++) {
    wr(U_PGRAPH + 0x900 + 4u * i, rd(U_PFB + 0x240 + 4u * i));
    wr(U_PGRAPH + 0x6900 + 4u * i, rd(U_PFB + 0x240 + 4u * i));
  }
  /* No context is loaded (channel 0x1F): the first method loads the
   * context of channel 0 (as after nv20_gr_chan_fini). */
  wr(U_PGRAPH + 0x144, 0x10000000u);
  wr(U_PGRAPH + 0x148, 0x1F000000u);
}

/* Sets the Kelvin object as the hwctx_init function of the Mesa driver
 * does (with the differences of the NV25 and the NV28), then the render target, the transform and the fog
 * of this driver. */
static void setup_kelvin(void) {
  int i;
  put(M_OBJECT, H_KELVIN);
  put(M_DMA_NOTIFY, 0);
  put(M_DMA_TEXTURE0, H_DMA_VRAM), put(M_DMA_TEXTURE1, H_DMA_VRAM);
  put(M_DMA_COLOR, H_DMA_VRAM), put(M_DMA_ZETA, H_DMA_VRAM);
  put(M_DMA_VTXBUF0, H_DMA_VRAM), put(M_DMA_VTXBUF1, H_DMA_VRAM);
  put(M_DMA_QUERY, 0);
  put(M_RT_HORIZ, 0), put(M_RT_VERT, 0);
  put(M_VIEWPORT_CLIP_HORIZ, 0xFFFu << 16);
  put(M_VIEWPORT_CLIP_VERT, 0xFFFu << 16);
  for (i = 1; i < 8; i++) {
    put(M_VIEWPORT_CLIP_HORIZ + 4u * (uint32_t)i, 0);
    put(M_VIEWPORT_CLIP_VERT + 4u * (uint32_t)i, 0);
  }
  put(M_VIEWPORT_CLIP_MODE, 0);
  put_float(M_SUB_17E0, 0.0f), put_float(M_SUB_17E0 + 4, 0.0f), put_float(M_SUB_17E0 + 8, 1.0f);
  if (gf.nv25) {
    put(M_TEX_RCOMP, 6u | 0xDB0u); /* LEQUAL */
  } else {
    put(M_SUB_1E68, 0x4B800000u); /* 16777216.0 */
    put(M_TEX_RCOMP, 6);          /* LEQUAL */
  }
  put(M_SUB_290, (0x10u << 16) | 1u);
  put(M_SUB_9FC, 0);
  put(M_SUB_1D80, 1);
  put(M_SUB_9F8, 4);
  put_float(M_SUB_17EC, 0.0f), put_float(M_SUB_17EC + 4, 1.0f), put_float(M_SUB_17EC + 8, 0.0f);
  if (gf.nv25) {
    put(M_SUB_1D88, 3);
    put(M_DMA_HIERZ, H_DMA_VRAM);
    put(M_DMA_UNK1AC, H_DMA_VRAM);
  }
  put(M_DMA_FENCE, 0);
  put(M_SUB_1E98, 0);
  put(M_NOTIFY, 0);
  put(M_SUB_120, 0), put(M_SUB_120 + 4, 1), put(M_SUB_120 + 8, 2);
  if (gf.nv25) put(M_SUB_1DA4, 0);
  put(M_ALPHA_FUNC_ENABLE, 0);
  put(M_ALPHA_FUNC_FUNC, 0x207), put(M_ALPHA_FUNC_REF, 0);
  for (i = 0; i < 4; i++) put(M_TEX_ENABLE + 0x40u * (uint32_t)i, 0);
  put(M_TEX_SHADER_OP, 0);
  put(M_TEX_SHADER_CULL_MODE, 0);
  put(M_RC_ENABLE, 2);
  put(M_RC_COLOR0, 0), put(M_RC_COLOR0 + 4, 0);
  put(M_MULTISAMPLE_CONTROL, 0xFFFF0000u);
  put(M_BLEND_FUNC_ENABLE, 0);
  put(M_DITHER_ENABLE, 1);
  put(M_STENCIL_ENABLE, 0);
  put(M_BLEND_FUNC_SRC, 1), put(M_BLEND_FUNC_DST, 0), put(M_BLEND_COLOR, 0), put(M_BLEND_EQUATION, 0x8006);
  {
    static const uint32_t stencil[7] = {0xFF, 0x207, 0, 0xFF, 0x1E00, 0x1E00, 0x1E00};
    for (i = 0; i < 7; i++) put(M_STENCIL_MASK + 4u * (uint32_t)i, stencil[i]);
  }
  put(M_COLOR_LOGIC_OP_ENABLE, 0), put(M_COLOR_LOGIC_OP_OP, 0x1503);
  put(M_SUB_17CC, 0);
  if (gf.nv25) put(M_SUB_1D84, 1);
  put(M_LIGHTING_ENABLE, 0);
  put(M_LIGHT_MODEL, 0x00020000u);
  put(M_SEPARATE_SPECULAR_ENABLE, 0);
  put(M_LIGHT_MODEL_TWO_SIDE_ENABLE, 0);
  put(M_ENABLED_LIGHTS, 0);
  put(M_NORMALIZE_ENABLE, 0);
  for (i = 0; i < 32; i++) put(M_POLYGON_STIPPLE_PATTERN + 4u * (uint32_t)i, 0xFFFFFFFFu);
  for (i = 0; i < 3; i++) put(M_POLYGON_OFFSET_POINT_ENABLE + 4u * (uint32_t)i, 0);
  put(M_DEPTH_FUNC, 0x201);
  put(M_DEPTH_WRITE_ENABLE, 0);
  put(M_DEPTH_TEST_ENABLE, 0);
  put_float(M_POLYGON_OFFSET_FACTOR, 0.0f), put_float(M_POLYGON_OFFSET_UNITS, 0.0f);
  put(M_DEPTH_CLAMP, 1);
  if (gf.nv25) {
    put_float(M_POINT_SIZE, 1.0f);
    put(M_POINT_PARAMETERS_ENABLE, 0);
    put(M_SUB_A1C, 0x800);
  } else {
    put(M_SUB_1D84, 3);
    put(M_POINT_SIZE, 8);
    put(M_POINT_PARAMETERS_ENABLE, 0), put(M_POINT_PARAMETERS_ENABLE + 4, 0);
  }
  put(M_LINE_WIDTH, 8);
  put(M_LINE_SMOOTH_ENABLE, 0);
  put(M_POLYGON_MODE_FRONT, 0x1B02), put(M_POLYGON_MODE_BACK, 0x1B02);
  put(M_CULL_FACE, 0x405), put(M_FRONT_FACE, 0x901);
  put(M_POLYGON_SMOOTH_ENABLE, 0);
  put(M_CULL_FACE_ENABLE, 0);
  put(M_SHADE_MODEL, 0x1D01);
  put(M_POLYGON_STIPPLE_ENABLE, 0);
  for (i = 0; i < 16; i++) put(M_TEX_GEN_MODE + 4u * (uint32_t)i, 0);
  /* The linear fog of the fog coordinate c: f = k0 + k1 c - 1, with
   * k0 = 2 and k1 = -1 (as the GeForce driver). The driver gives c =
   * 1 - the fog visibility of the vertex. */
  put_float(M_FOG_COEFF, 2.0f), put_float(M_FOG_COEFF + 4, -1.0f), put_float(M_FOG_COEFF + 8, 0.0f);
  put(M_FOG_MODE, 0x2601), put(M_FOG_COORD, 6);
  put(M_FOG_ENABLE, 0);
  put(M_ENGINE, 4); /* the fixed function */
  for (i = 0; i < 4; i++) put(M_TEX_MATRIX_ENABLE + 4u * (uint32_t)i, 0);
  /* The default vertex attributes 1 to 15 of the Mesa driver. */
  {
    static const float attr[12] = {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    for (i = 0; i < 12; i++) put_float(M_VERTEX_ATTR_4F + 16u + 4u * (uint32_t)i, attr[i]);
    for (i = 12; i < 60; i++) put_float(M_VERTEX_ATTR_4F + 16u + 4u * (uint32_t)i, i % 4 == 3 ? 1.0f : 0.0f);
  }
  put(M_EDGEFLAG_ENABLE, 1);
  put(M_COLOR_MASK, 0x00010101u);
  /* The Z buffer has 16 bits: Z goes from 0 to 65535. */
  put_float(M_DEPTH_RANGE_NEAR, 0.0f);
  put_float(M_DEPTH_RANGE_FAR, 65535.0f);
  /* The render target. */
  put(M_RT_FORMAT, RT_LINEAR_Z16_R5G6B5);
  put(M_RT_PITCH, ((uint32_t)gf.stride << 16) | (uint32_t)gf.stride);
  put(M_COLOR_OFFSET, gf.buffer[gf.back]);
  put(M_ZETA_OFFSET, gf.zbuffer);
  if (gf.nv25) {
    /* The hierarchical Z buffer of the Mesa driver. */
    put(M_HIERZ_PITCH, gf.hierz_pitch);
    put(M_HIERZ_OFFSET, gf.hierz);
  }
  put(M_VIEWPORT_CLIP_HORIZ, (uint32_t)(gf.width - 1) << 16);
  put(M_VIEWPORT_CLIP_VERT, (uint32_t)(gf.height - 1) << 16);
  /* The vertices are in screen coordinates: the projection matrix is
   * the identity and the viewport translation is 0. */
  identity(M_PROJECTION_MATRIX);
  for (i = 0; i < 4; i++) put_float(M_VIEWPORT_TRANSLATE + 4u * (uint32_t)i, 0.0f);
}

/* Loads the fixed state, binds the Kelvin object to subchannel 7 and
 * sets it. */
static void setup(void) {
  load_fixed();
  gf.fifo_empty = fifo_free();
  gf.fifo_free = 0;
  memset(gf.known, 0, sizeof gf.known);
  setup_kelvin();
  gr_clip_window((unsigned long)gf.clip[0], (unsigned long)gf.clip[1], (unsigned long)gf.clip[2],
                 (unsigned long)gf.clip[3]);
  idle();
}

/* grSstWinOpen: sets the VBE mode, maps the frame buffer, divides
 * video memory and sets the engine. 16-bit color only; the other
 * arguments are not used. */
static int SGL_GLIDE_CALL gr_sst_win_open(unsigned long hwnd, int resolution, int refresh, int color_format,
                                          int origin, int color_buffers, int aux_buffers) {
  sgl_vbe_mode info;
  uint32_t frame, top, half, hierz_size;
  int mode, w, h;
  (void)hwnd, (void)refresh, (void)color_format, (void)color_buffers, (void)aux_buffers;
  if (!gf.regs || gf.open) return 0;
  mode = vbe_mode(resolution, &w, &h);
  if (mode < 0 || !sgl_vbe_mode_info(mode, &info) || !(info.attributes & 1) || info.bits != 16) return 0;
  frame = ((uint32_t)info.stride * (uint32_t)h + 0xFFFu) & ~0xFFFu;
  gf.memory = sgl_vbe_memory();
  if (!gf.memory) gf.memory = 0x2000000ul;
  /* The top 1 MB of video memory holds the instance memory. */
  top = gf.memory - 0x100000ul;
  /* The cards with the class 0x597 have a hierarchical Z buffer after
   * the Z buffer: the width aligned to 128, times the height aligned to 2. */
  gf.hierz_pitch = gf.nv25 ? ((uint32_t)w + 127u) & ~127u : 0u;
  hierz_size = (gf.hierz_pitch * (((uint32_t)h + 1u) & ~1u) + 0xFFFu) & ~0xFFFu;
  if (3 * frame + hierz_size + 0x40000ul > top || info.stride & 63) return 0;
  if (!(info.attributes & 0x80) || !sgl_vbe_set_mode(mode, 1)) return 0;
  if (info.lfb) gf.lfb_phys = info.lfb;
  gf.lfb = (volatile uint8_t *)sgl_map_physical(gf.lfb_phys, gf.memory);
  if (!gf.lfb) {
    sgl_vbe_text_mode();
    return 0;
  }
  gf.width = w, gf.height = h, gf.stride = info.stride, gf.origin = origin;
  gf.buffer[0] = 0;
  gf.buffer[1] = frame;
  gf.zbuffer = 2 * frame;
  gf.hierz = 3 * frame;
  /* The two TMUs share the rest of video memory. */
  half = ((top - 3 * frame - hierz_size) / 2) & ~0xFFFu;
  gf.tex_min[0] = 3 * frame + hierz_size, gf.tex_max[0] = gf.tex_min[0] + half;
  gf.tex_min[1] = gf.tex_max[0], gf.tex_max[1] = gf.tex_max[0] + half;
  gf.back = 1;
  gf.clip[0] = 0, gf.clip[1] = 0, gf.clip[2] = w, gf.clip[3] = h;
  gf.depth_func = GR_CMP_LESS;
  gf.depth_mask = 1;
  gf.color_mask = 1;
  gf.dither = 1;
  gf.blend_src = GR_BLEND_ONE, gf.blend_dst = GR_BLEND_ZERO;
  gf.alpha_func = GR_CMP_ALWAYS;
  gf.open = 1;
  setup();
  sgl_vbe_display_start(0, 0);
  return 1;
}

/* grSstWinClose: sets the text mode again and frees the frame buffer. */
static void SGL_GLIDE_CALL gr_sst_win_close(void) {
  if (!gf.open) return;
  idle();
  sgl_vbe_text_mode();
  sgl_unmap_physical(gf.lfb);
  gf.lfb = NULL;
  free(gf.lock);
  gf.lock = NULL;
  gf.open = 0;
}

/* grGlideShutdown: closes the screen and frees the mappings. */
static void SGL_GLIDE_CALL gr_glide_shutdown(void) {
  gr_sst_win_close();
  if (gf.regs) sgl_unmap_physical(gf.regs);
  memset(&gf, 0, sizeof gf);
}

/* grSstIdle: waits until the card has drawn all. */
static void SGL_GLIDE_CALL gr_sst_idle(void) { idle(); }

/* Gives the fog visibility of a vertex (1 is no fog) from the Glide fog
 * table, by the eye depth w = 1 / oow. */
static float fog_visibility(float oow) {
  float w = oow > 0.0f ? 1.0f / oow : 1e30f, f;
  int i;
  if (w <= gf.fog_w[0]) return 1.0f - gf.fog_table[0] / 255.0f;
  for (i = 1; i < GR_FOG_TABLE_SIZE; i++)
    if (w < gf.fog_w[i]) break;
  if (i == GR_FOG_TABLE_SIZE) return 1.0f - gf.fog_table[GR_FOG_TABLE_SIZE - 1] / 255.0f;
  f = (w - gf.fog_w[i - 1]) / (gf.fog_w[i] - gf.fog_w[i - 1]);
  return 1.0f - ((float)gf.fog_table[i - 1] + f * ((float)gf.fog_table[i] - (float)gf.fog_table[i - 1])) / 255.0f;
}

/* Gives v limited to lo to hi. */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The Glide blend factors as the blend codes of the card (the GL codes
 * of the Mesa driver). Glide factor 2 is the destination color for the
 * source, and the source color for the destination. The screen has no
 * alpha: the destination alpha is 1. */
static const uint16_t blend_src_code[8] = {0x000, 0x302, 0x306, 0x001, 0x001, 0x303, 0x307, 0x000};
static const uint16_t blend_dst_code[8] = {0x000, 0x302, 0x300, 0x001, 0x001, 0x303, 0x301, 0x000};

/* Writes the register combiners. Combiner 0 makes the texture of the
 * TMUs in spare0 (or the vertex color without a texture). Combiner 1
 * makes the color combine of Glide in spare0. The final combiner adds
 * the fog. */
static void write_combiners(int textured) {
  uint32_t t = RC_PRIMARY, rgb, alpha, out_rgb = RC_OUT_AB_SPARE0;
  uint32_t b_in, fog_a, fog_c;
  if (textured) {
    t = gf.tmu_combine == TMU_OTHER ? RC_TEXTURE1 : RC_TEXTURE0;
    b_in = gf.tmu_combine == TMU_PRODUCT ? RC_TEXTURE1 : RC_ONE;
  } else {
    b_in = RC_ONE;
  }
  /* Combiner 0: spare0 = T (times the texture of TMU 1). */
  state(M_RC_IN_RGB, (t << 24) | (b_in << 16));
  state(M_RC_IN_ALPHA, ((t | RC_ALPHA) << 24) | ((b_in == RC_ONE ? RC_ONE : (b_in | RC_ALPHA)) << 16));
  state(M_RC_OUT_RGB, RC_OUT_AB_SPARE0);
  state(M_RC_OUT_ALPHA, RC_OUT_AB_SPARE0);
  /* Combiner 1: the color combine, with T in spare0. */
  t = RC_SPARE0;
  switch (textured ? gf.color_combine : COMBINE_COLOR) {
    case COMBINE_REPLACE: rgb = (t << 24) | (RC_ONE << 16); break;
    case COMBINE_MODULATE: rgb = (t << 24) | (RC_PRIMARY << 16); break;
    case COMBINE_DECAL:
      /* T texture alpha + the vertex color (1 - texture alpha). */
      rgb = (t << 24) | ((t | RC_ALPHA) << 16) | (RC_PRIMARY << 8) | (t | RC_ALPHA | RC_INVERT);
      out_rgb = RC_OUT_SUM_SPARE0;
      break;
    default: rgb = (RC_PRIMARY << 24) | (RC_ONE << 16); break;
  }
  switch (textured ? gf.alpha_combine : ALPHA_VERTEX) {
    case ALPHA_TEXTURE: alpha = ((t | RC_ALPHA) << 24) | (RC_ONE << 16); break;
    case ALPHA_PRODUCT: alpha = ((t | RC_ALPHA) << 24) | ((RC_PRIMARY | RC_ALPHA) << 16); break;
    default: alpha = ((RC_PRIMARY | RC_ALPHA) << 24) | (RC_ONE << 16); break;
  }
  state(M_RC_IN_RGB + 4, rgb);
  state(M_RC_IN_ALPHA + 4, alpha);
  state(M_RC_OUT_RGB + 4, out_rgb);
  state(M_RC_OUT_ALPHA + 4, RC_OUT_AB_SPARE0);
  state(M_RC_ENABLE, 2);
  /* The final combiner: A spare0 + (1 - A) C, with A the fog factor and
   * C the fog color; the alpha is the alpha of spare0. */
  fog_a = gf.fog ? (RC_FOG | RC_ALPHA) : RC_ONE;
  fog_c = gf.fog ? RC_FOG : RC_ONE;
  state(M_RC_FINAL0, (fog_a << 24) | (RC_SPARE0 << 16) | (fog_c << 8));
  state(M_RC_FINAL1, (RC_SPARE0 | RC_ALPHA) << 8);
}

/* Writes the texture state of unit u (0 or 1), or turns the unit off.
 * Gives the texture shader operation of the unit. */
static uint32_t write_texture(int u, int on) {
  const unit_texture *x = &gf.tex[u];
  uint32_t format, enable, filter, min, m = 0x40u * (uint32_t)u;
  if (!on || !x->valid) {
    state(M_TEX_ENABLE + m, 0);
    return 0;
  }
  format = TF_FIXED | (x->alpha ? TF_A4R4G4B4 : TF_R5G6B5) | ((uint32_t)x->wlog << 20) | ((uint32_t)x->hlog << 24);
  enable = TE_ENABLE;
  if (x->mipmap && x->levels > 1) {
    format |= TF_MIPMAP;
    enable |= (uint32_t)(x->levels - 1) << 14;
    min = x->min_linear ? FILTER_LINEAR_MIPMAP_NEAREST : FILTER_NEAREST_MIPMAP_NEAREST;
  } else {
    min = x->min_linear ? FILTER_LINEAR : FILTER_NEAREST;
  }
  filter = ((x->mag_linear ? FILTER_LINEAR : FILTER_NEAREST) << 24) | (min << 16) | FILTER_FIXED;
  state(M_TEX_OFFSET + m, x->addr);
  state(M_TEX_FORMAT + m, format);
  state(M_TEX_WRAP + m, x->wrap ? x->wrap : TF_REPEAT | (TF_REPEAT << 8) | (TF_REPEAT << 16));
  state(M_TEX_FILTER + m, filter);
  state(M_TEX_ENABLE + m, enable);
  return SHADER_TEXTURE_2D << (5 * u);
}

/* Writes the state methods for a triangle: the depth, the alpha test,
 * the blend, the fog, the color mask, the dither, the textures and the
 * combiners. Only the changed methods go to the FIFO. */
static void write_state(int textured) {
  int blend = !(gf.blend_src == GR_BLEND_ONE && gf.blend_dst == GR_BLEND_ZERO);
  uint32_t shader;
  state(M_DEPTH_TEST_ENABLE, gf.depth ? 1u : 0u);
  state(M_DEPTH_FUNC, 0x200u | (uint32_t)(gf.depth_func & 7));
  state(M_DEPTH_WRITE_ENABLE, gf.depth && gf.depth_mask ? 1u : 0u);
  state(M_ALPHA_FUNC_ENABLE, gf.alpha_func != GR_CMP_ALWAYS ? 1u : 0u);
  state(M_ALPHA_FUNC_FUNC, 0x200u | (uint32_t)(gf.alpha_func & 7));
  state(M_ALPHA_FUNC_REF, (uint32_t)(gf.alpha_ref & 0xFF));
  state(M_BLEND_FUNC_ENABLE, blend ? 1u : 0u);
  state(M_BLEND_FUNC_SRC, gf.blend_src == 0xF ? 0x308u : blend_src_code[gf.blend_src & 7]);
  state(M_BLEND_FUNC_DST, blend_dst_code[gf.blend_dst & 7]);
  state(M_FOG_ENABLE, gf.fog ? 1u : 0u);
  state(M_FOG_COLOR, ((gf.fog_color >> 16) & 0xFFu) | (gf.fog_color & 0xFF00u) | ((gf.fog_color & 0xFFu) << 16) |
                         0xFF000000u);
  state(M_COLOR_MASK, gf.color_mask ? 0x00010101u : 0u);
  state(M_DITHER_ENABLE, gf.dither ? 1u : 0u);
  shader = write_texture(0, textured && gf.tmu_combine != TMU_OTHER);
  shader |= write_texture(1, textured && gf.tmu_combine != TMU_LOCAL);
  state(M_TEX_SHADER_OP, shader);
  write_combiners(textured);
}

/* Writes the vertex v with the immediate methods: the color, the
 * texture coordinates of the two units (0 to 1 across each texture),
 * the fog coordinate, and the position. The position (x w, y w, z w, w)
 * comes last, and it sends the vertex. */
static void vertex(const sgl_gr_vertex *v, int textured) {
  float w = v->oow > 0.0f ? 1.0f / v->oow : 1e6f;
  float z = clampf(v->ooz, 0.0f, 65535.0f);
  int u;
  method(M_VERTEX_COL_4F, float_bits(clampf(v->r, 0.0f, 255.0f) / 255.0f));
  method(M_VERTEX_COL_4F + 4, float_bits(clampf(v->g, 0.0f, 255.0f) / 255.0f));
  method(M_VERTEX_COL_4F + 8, float_bits(clampf(v->b, 0.0f, 255.0f) / 255.0f));
  method(M_VERTEX_COL_4F + 12, float_bits(clampf(v->a, 0.0f, 255.0f) / 255.0f));
  for (u = 0; u < 2; u++) {
    uint32_t m = u ? M_VERTEX_TX1_4F : M_VERTEX_TX0_4F;
    float s = 0.0f, t = 0.0f;
    if (textured && gf.tex[u].valid) {
      s = v->tmu[u].sow * w * gf.tex[u].ss;
      t = v->tmu[u].tow * w * gf.tex[u].ts;
    }
    method(m, float_bits(s));
    method(m + 4, float_bits(t));
    method(m + 8, float_bits(0.0f));
    method(m + 12, float_bits(1.0f));
  }
  method(M_VERTEX_FOG_1F, float_bits(gf.fog ? 1.0f - fog_visibility(v->oow) : 0.0f));
  method(M_VERTEX_POS_4F, float_bits(v->x * w));
  method(M_VERTEX_POS_4F + 4, float_bits(screen_y(v->y) * w));
  method(M_VERTEX_POS_4F + 8, float_bits(z * w));
  method(M_VERTEX_POS_4F + 12, float_bits(w));
}

/* grDrawTriangle: writes the state, then the three vertices between a
 * VERTEX_BEGIN_END of triangles and a VERTEX_BEGIN_END of stop. */
static void SGL_GLIDE_CALL gr_draw_triangle(const sgl_gr_vertex *a, const sgl_gr_vertex *b,
                                            const sgl_gr_vertex *c) {
  const sgl_gr_vertex *g[3];
  int i, textured;
  if (!gf.open) return;
  g[0] = a, g[1] = b, g[2] = c;
  for (i = 0; i < 3; i++) {
    float x = g[i]->x, y = g[i]->y;
    if (!(x > -2048.0f && x < 2048.0f && y > -2048.0f && y < 2048.0f)) return;
  }
  textured = (gf.tex[0].valid || gf.tex[1].valid) && gf.color_combine != COMBINE_COLOR;
  write_state(textured);
  fifo(3 * 17 + 2);
  method(M_VERTEX_BEGIN_END, PRIM_TRIANGLES);
  for (i = 0; i < 3; i++) vertex(g[i], textured);
  method(M_VERTEX_BEGIN_END, PRIM_STOP);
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
 * on. The color mask of the card keeps the color when the color writes
 * are off. */
static void SGL_GLIDE_CALL gr_buffer_clear(unsigned long color, unsigned alpha, unsigned depth) {
  sgl_gr_vertex q[4];
  int save_depth = gf.depth, save_func = gf.depth_func, save_combine = gf.color_combine;
  int save_src = gf.blend_src, save_dst = gf.blend_dst, save_alpha = gf.alpha_func, save_fog = gf.fog, i;
  if (!gf.open || (!gf.color_mask && !(gf.depth && gf.depth_mask))) return;
  memset(q, 0, sizeof q);
  q[0].x = q[3].x = (float)gf.clip[0];
  q[1].x = q[2].x = (float)gf.clip[2];
  q[0].y = q[1].y = (float)gf.clip[1];
  q[2].y = q[3].y = (float)gf.clip[3];
  for (i = 0; i < 4; i++) {
    q[i].r = (float)((color >> 16) & 0xFF), q[i].g = (float)((color >> 8) & 0xFF), q[i].b = (float)(color & 0xFF);
    q[i].a = (float)(alpha & 0xFF);
    q[i].ooz = (float)(depth & 0xFFFFu);
    q[i].oow = 1.0f;
  }
  gf.depth = gf.depth && gf.depth_mask;
  gf.depth_func = GR_CMP_ALWAYS;
  gf.color_combine = COMBINE_COLOR;
  gf.blend_src = GR_BLEND_ONE, gf.blend_dst = GR_BLEND_ZERO;
  gf.alpha_func = GR_CMP_ALWAYS;
  gf.fog = 0;
  quad(q);
  gf.depth = save_depth, gf.depth_func = save_func, gf.color_combine = save_combine;
  gf.blend_src = save_src, gf.blend_dst = save_dst, gf.alpha_func = save_alpha, gf.fog = save_fog;
}

/* grBufferSwap: shows the back buffer, then draws into the old front
 * buffer. With interval 1 or more, the change waits for the vertical
 * retrace, and the driver waits until the monitor shows the new
 * buffer. */
static void SGL_GLIDE_CALL gr_buffer_swap(int interval) {
  uint32_t start;
  if (!gf.open) return;
  idle();
  sgl_vbe_display_start((int)(gf.buffer[gf.back] / (uint32_t)gf.stride), interval > 0);
  if (interval > 0) {
    start = sgl_dos_ms();
    while ((inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
    }
    while (!(inportb(0x3DA) & 8) && sgl_dos_ms() - start < 100) {
    }
  }
  gf.back ^= 1;
  target();
}

/* grDepthBufferMode: the Z buffer on or off. */
static void SGL_GLIDE_CALL gr_depth_buffer_mode(int mode) { gf.depth = mode != GR_DEPTHBUFFER_DISABLE; }

/* grDepthBufferFunction: the Z compare. */
static void SGL_GLIDE_CALL gr_depth_buffer_function(int func) { gf.depth_func = func; }

/* grDepthMask: the Z writes. */
static void SGL_GLIDE_CALL gr_depth_mask(int on) { gf.depth_mask = on != 0; }

/* grColorMask: the color writes. The alpha is not in the frame. */
static void SGL_GLIDE_CALL gr_color_mask(int rgb, int alpha) {
  (void)alpha;
  gf.color_mask = rgb != 0;
}

/* grColorCombine: the combines of glide.c: the vertex color, the
 * texture (GL_REPLACE), the texture times the vertex color
 * (GL_MODULATE), or GL_DECAL. */
static void SGL_GLIDE_CALL gr_color_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)invert;
  if (other != GR_COMBINE_OTHER_TEXTURE || func == GR_COMBINE_FUNCTION_LOCAL)
    gf.color_combine = COMBINE_COLOR;
  else if (func == GR_COMBINE_FUNCTION_BLEND)
    gf.color_combine = COMBINE_DECAL;
  else if (func == GR_COMBINE_FUNCTION_SCALE_OTHER && factor == GR_COMBINE_FACTOR_LOCAL)
    gf.color_combine = COMBINE_MODULATE;
  else
    gf.color_combine = COMBINE_REPLACE;
}

/* grAlphaCombine: the vertex alpha, the texture alpha, or the texture
 * alpha times the vertex alpha. */
static void SGL_GLIDE_CALL gr_alpha_combine(int func, int factor, int local, int other, int invert) {
  (void)local, (void)other, (void)invert;
  if (func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    gf.alpha_combine = ALPHA_VERTEX;
  else if (factor == GR_COMBINE_FACTOR_LOCAL)
    gf.alpha_combine = ALPHA_PRODUCT;
  else
    gf.alpha_combine = ALPHA_TEXTURE;
}

/* grTexCombine: the combine of TMU 0 gives its texture, its texture
 * times the texture of TMU 1, or the texture of TMU 1. The combine of
 * TMU 1 is its texture. */
static void SGL_GLIDE_CALL gr_tex_combine(int tmu, int rgb_func, int rgb_factor, int alpha_func, int alpha_factor,
                                          int rgb_invert, int alpha_invert) {
  (void)alpha_func, (void)alpha_factor, (void)rgb_invert, (void)alpha_invert;
  if (tmu != GR_TMU0) return;
  if (rgb_func != GR_COMBINE_FUNCTION_SCALE_OTHER)
    gf.tmu_combine = TMU_LOCAL;
  else if (rgb_factor == GR_COMBINE_FACTOR_LOCAL)
    gf.tmu_combine = TMU_PRODUCT;
  else
    gf.tmu_combine = TMU_OTHER;
}

/* grAlphaBlendFunction: the blend factors of the color. */
static void SGL_GLIDE_CALL gr_alpha_blend_function(int rgb_src, int rgb_dst, int alpha_src, int alpha_dst) {
  (void)alpha_src, (void)alpha_dst;
  gf.blend_src = rgb_src, gf.blend_dst = rgb_dst;
}

/* grAlphaTestFunction: the alpha test compare. */
static void SGL_GLIDE_CALL gr_alpha_test_function(int func) { gf.alpha_func = func; }

/* grAlphaTestReferenceValue: the alpha test reference (0 to 255). */
static void SGL_GLIDE_CALL gr_alpha_test_reference_value(unsigned value) { gf.alpha_ref = (int)value; }

/* grFogMode: the fog table on or off. */
static void SGL_GLIDE_CALL gr_fog_mode(int mode) { gf.fog = mode != GR_FOG_DISABLE; }

/* grFogColorValue: the fog color (0xRRGGBB). */
static void SGL_GLIDE_CALL gr_fog_color_value(unsigned long color) { gf.fog_color = (uint32_t)color & 0xFFFFFFu; }

/* grFogTable: keeps the table, and the eye depth of each entry: entry
 * i is at w = 2^(3 + i / 4) / (8 - i % 4), as on a Voodoo. */
static void SGL_GLIDE_CALL gr_fog_table(const unsigned char *table) {
  int i;
  for (i = 0; i < GR_FOG_TABLE_SIZE; i++) {
    gf.fog_table[i] = table[i];
    gf.fog_w[i] = (float)(1ul << (3 + (i >> 2))) / (float)(8 - (i & 3));
  }
}

/* grCullMode: glide.c culls in software. */
static void SGL_GLIDE_CALL gr_cull_mode(int mode) { (void)mode; }

/* grDitherMode: the dither of the 16-bit color on or off. */
static void SGL_GLIDE_CALL gr_dither_mode(int mode) { gf.dither = mode != GR_DITHER_DISABLE; }

/* grTexMinAddress: the textures of a TMU start after the Z buffer (TMU
 * 0) or after the textures of TMU 0 (TMU 1). */
static unsigned long SGL_GLIDE_CALL gr_tex_min_address(int tmu) { return gf.tex_min[tmu & 1]; }

/* grTexMaxAddress: the end of the textures of a TMU. The textures of
 * TMU 1 end before the instance memory. */
static unsigned long SGL_GLIDE_CALL gr_tex_max_address(int tmu) { return gf.tex_max[tmu & 1]; }

/* Gives the log2 of the width and of the height of the largest level
 * of a texture in *wlog and *hlog. */
static void tex_size(const sgl_gr_texinfo *info, int *wlog, int *hlog) {
  int large = 8 - info->large_lod, aspect = info->aspect - GR_ASPECT_1x1;
  *wlog = aspect > 0 ? large - aspect : large;
  *hlog = aspect < 0 ? large + aspect : large;
  if (*wlog < 0) *wlog = 0;
  if (*hlog < 0) *hlog = 0;
}

/* Gives the number of levels of a texture: from large_lod to small_lod. */
static int tex_levels(const sgl_gr_texinfo *info) {
  int n = info->small_lod - info->large_lod + 1;
  return n < 1 ? 1 : n;
}

/* Gives the byte offset of level i of a texture of 2^wlog x 2^hlog
 * texels from the start of the texture, and its size in *wl and *hl
 * (log2). The levels follow each other; a level of more than 16 bytes
 * starts at a multiple of 64 bytes (the Mesa driver). */
static uint32_t level_offset(int wlog, int hlog, int i, int *wl, int *hl) {
  uint32_t offset = 0, size;
  int k;
  for (k = 0;; k++) {
    int w = wlog - k > 0 ? wlog - k : 0, h = hlog - k > 0 ? hlog - k : 0;
    size = 2ul << (w + h);
    if (size > 16) offset = (offset + 63u) & ~63u;
    if (k == i) {
      *wl = w, *hl = h;
      return offset;
    }
    offset += size;
  }
}

/* grTexTextureMemRequired: the bytes of all the levels, in units of
 * 256 bytes. */
static unsigned long SGL_GLIDE_CALL gr_tex_texture_mem_required(unsigned long even_odd, sgl_gr_texinfo *info) {
  int wlog, hlog, wl, hl, n;
  (void)even_odd;
  tex_size(info, &wlog, &hlog);
  n = tex_levels(info);
  return ((unsigned long)level_offset(wlog, hlog, n - 1, &wl, &hl) + (2ul << (wl + hl)) + 255ul) & ~255ul;
}

/* Gives the texel index of (x, y) in a swizzled texture of 2^wlog x
 * 2^hlog texels, as the Mesa driver writes a texture: the bits of x and
 * y alternate (x in the even bits) for the square part of 2^k x 2^k
 * texels (k the smaller log); the rest of the larger coordinate is
 * above them. */
static unsigned long swizzle(unsigned x, unsigned y, int wlog, int hlog) {
  int k = wlog < hlog ? wlog : hlog, i;
  unsigned long index = 0;
  for (i = 0; i < k; i++) {
    index |= (unsigned long)((x >> i) & 1u) << (2 * i);
    index |= (unsigned long)((y >> i) & 1u) << (2 * i + 1);
  }
  return index | ((unsigned long)(x >> k) << (2 * k)) | ((unsigned long)(y >> k) << (2 * k));
}

/* grTexDownloadMipMap: writes each level at its offset from start, in
 * the swizzled order (16 bits for each texel). RGB 565 and ARGB 4444
 * are formats of the card. */
static void SGL_GLIDE_CALL gr_tex_download_mip_map(int tmu, unsigned long start, unsigned long even_odd,
                                                   sgl_gr_texinfo *info) {
  const uint16_t *src = (const uint16_t *)info->data;
  int wlog, hlog, wl, hl, i, n;
  unsigned x, y;
  (void)even_odd;
  tmu &= 1;
  if (!gf.open || start < gf.tex_min[tmu] || start + gr_tex_texture_mem_required(0, info) > gf.tex_max[tmu]) return;
  tex_size(info, &wlog, &hlog);
  n = tex_levels(info);
  idle();
  for (i = 0; i < n; i++) {
    uint32_t base = (uint32_t)start + level_offset(wlog, hlog, i, &wl, &hl);
    for (y = 0; y < 1u << hl; y++)
      for (x = 0; x < 1u << wl; x++) *(volatile uint16_t *)(gf.lfb + base + 2ul * swizzle(x, y, wl, hl)) = *src++;
  }
}

/* grTexSource: the texture of a TMU. In Glide, 256 is the long side of
 * the texture (2^(8 - large_lod) texels). */
static void SGL_GLIDE_CALL gr_tex_source(int tmu, unsigned long start, unsigned long even_odd, sgl_gr_texinfo *info) {
  unit_texture *x = &gf.tex[tmu & 1];
  (void)even_odd;
  tex_size(info, &x->wlog, &x->hlog);
  x->valid = 1;
  x->levels = tex_levels(info);
  x->ss = (float)(1 << (8 - info->large_lod)) / ((float)(1 << x->wlog) * 256.0f);
  x->ts = (float)(1 << (8 - info->large_lod)) / ((float)(1 << x->hlog) * 256.0f);
  x->alpha = info->format == GR_TEXFMT_ARGB_4444;
  x->addr = (uint32_t)start;
}

/* grTexFilterMode: the bilinear filter of the minification and of the
 * magnification. */
static void SGL_GLIDE_CALL gr_tex_filter_mode(int tmu, int min, int mag) {
  gf.tex[tmu & 1].min_linear = min == GR_TEXTUREFILTER_BILINEAR;
  gf.tex[tmu & 1].mag_linear = mag == GR_TEXTUREFILTER_BILINEAR;
}

/* grTexClampMode: repeat or clamp to the edge, for S (bits 0 to 7 of
 * TEX_WRAP) and for T (bits 8 to 15). R repeats. */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  gf.tex[tmu & 1].wrap = (s == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP : TF_REPEAT) |
                         ((t == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP : TF_REPEAT) << 8) | (TF_REPEAT << 16);
}

/* grTexMipMapMode: the nearest mipmap, or the largest level only. */
static void SGL_GLIDE_CALL gr_tex_mip_map_mode(int tmu, int mode, int lod_blend) {
  (void)lod_blend;
  gf.tex[tmu & 1].mipmap = mode != GR_MIPMAP_DISABLE;
}

/* Gives the offset of the buffer of a lock: the front buffer, the back
 * buffer or the Z buffer. The rows have the same pitch. */
static uint32_t lock_buffer(int buffer) {
  if (buffer == GR_BUFFER_AUXBUFFER) return gf.zbuffer;
  return gf.buffer[buffer == GR_BUFFER_BACKBUFFER ? gf.back : gf.back ^ 1];
}

/* grLfbLock: gives a copy of the buffer in system memory, in RGB 565
 * (or the Z values of 16 bits), rows in the order of origin. A write
 * lock copies the pixels to the card in grLfbUnlock. */
static int SGL_GLIDE_CALL gr_lfb_lock(int type, int buffer, int write_mode, int origin, int pixel_pipeline,
                                      sgl_gr_lfbinfo *info) {
  int x, y;
  uint32_t base;
  (void)pixel_pipeline;
  if (!gf.open) return 0;
  if (!gf.lock) gf.lock = (uint16_t *)malloc((size_t)gf.width * (size_t)gf.height * 2u);
  if (!gf.lock) return 0;
  idle();
  gf.lock_origin = origin;
  base = lock_buffer(buffer);
  if (type == GR_LFB_READ_ONLY) {
    for (y = 0; y < gf.height; y++) {
      int row = origin == GR_ORIGIN_LOWER_LEFT ? gf.height - 1 - y : y;
      const volatile uint16_t *p = (const volatile uint16_t *)(gf.lfb + base + (unsigned long)row * gf.stride);
      uint16_t *q = gf.lock + (long)y * gf.width;
      for (x = 0; x < gf.width; x++) q[x] = p[x];
    }
  }
  info->ptr = gf.lock;
  info->stride = (unsigned long)gf.width * 2ul;
  info->write_mode = write_mode;
  info->origin = origin;
  return 1;
}

/* grLfbUnlock: copies the pixels of a write lock to the card. */
static int SGL_GLIDE_CALL gr_lfb_unlock(int type, int buffer) {
  int x, y;
  uint32_t base;
  if (!gf.open || !gf.lock || type != GR_LFB_WRITE_ONLY) return 1;
  base = lock_buffer(buffer);
  for (y = 0; y < gf.height; y++) {
    int row = gf.lock_origin == GR_ORIGIN_LOWER_LEFT ? gf.height - 1 - y : y;
    volatile uint16_t *p = (volatile uint16_t *)(gf.lfb + base + (unsigned long)row * gf.stride);
    const uint16_t *q = gf.lock + (long)y * gf.width;
    for (x = 0; x < gf.width; x++) p[x] = q[x];
  }
  return 1;
}

/* Fills api with the GeForce3, GeForce4 Ti and GeForce FX driver (see
 * softgl_glide.h). The card
 * does all that glide.c asks, thus the driver sets no limits. */
int sgl_glide_nv20(sgl_glide_api *api) {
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
