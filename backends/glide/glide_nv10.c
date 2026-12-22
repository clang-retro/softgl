/* glide_nv10.c - the Glide 2 functions of the Glide back end, on the 3D
 * engine ("Celsius") of an NVIDIA GeForce 256, GeForce2 GTS, GeForce2
 * MX or GeForce4 MX card (NV10, NV15, NV11, NV17 and NV18), for 32-bit
 * DOS. sgl_glide_nv10 fills an
 * sgl_glide_api, and the Glide back end (glide.c) uses it as it uses a
 * Voodoo2 with two TMUs.
 *
 * The driver writes the methods of the graphics objects directly to
 * the FIFO of channel 0 (the PIO mode of the XFree86 and Linux riva
 * drivers). It loads the fixed state of these drivers for the NV10
 * architecture: the PFIFO, the PGRAPH, and the objects and the hash
 * table in the instance memory. The driver adds a Celsius object (class
 * 0x56 on the NV10, 0x96 on the NV11 and the NV15, 0x99 on the NV17 and
 * the NV18) and a DMA object of
 * video memory, and binds the Celsius object to subchannel 7.
 *
 * For each triangle, the driver writes the vertices with the immediate
 * methods of the Celsius object: the color, the texture coordinates of
 * the two units, the fog coordinate and the position (x w, y w, z w,
 * w). The projection and the model view matrices are the identity, and
 * the viewport translation moves the screen to the origin of the card.
 * The register combiners make the color combine of Glide. The color
 * buffers and the 16-bit Z buffer are linear (pitch) surfaces. The
 * textures are swizzled, with their mipmaps.
 *
 * The register facts come from open source drivers: the Linux rivafb
 * driver (riva_hw.c, riva_tbl.h), the Mesa nouveau classic driver
 * (nv10_3d.xml.h, nv10_context.c, nv10_state_*.c, nouveau_texture.c)
 * and the Linux nouveau driver (nvkm/engine/gr/nv10.c). No emulator has
 * these cards, and the driver is not tested.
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
 * replace it to record the stores (tests/nv10.c). */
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
  U_PRAMIN = 0x710000, /* the objects (64 KB after the instance base 0x700000) */
  U_FIFO = 0x800000    /* the FIFO of channel 0: subchannel n at + 0x2000 n */
};

/* A table of fixed state: the index of a 32-bit register in its unit,
 * and the value. */
typedef struct {
  uint16_t index;
  uint32_t value;
} fixed;

/* The fixed state of the riva driver (riva_tbl.h) for the NV10
 * architecture and 16-bit color. */
static const fixed table_pmc[] = {{0x0050, 0x00000000}, {0x0080, 0xFFFF00FF}, {0x0080, 0xFFFFFFFF}};
static const fixed table_ptimer[] = {
    {0x0080, 0x00000008}, {0x0084, 0x00000003}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}};
static const fixed table_pfifo[] = {
    {0x0140, 0x00000000}, {0x0480, 0x00000000}, {0x0494, 0x00000000}, {0x0481, 0x00000000}, {0x048B, 0x00000000},
    {0x0400, 0x00000000}, {0x0414, 0x00000000}, {0x0084, 0x03000100}, {0x0085, 0x00000110}, {0x0086, 0x00000112},
    {0x0143, 0x0000FFFF}, {0x0496, 0x0000FFFF}, {0x0050, 0x00000000}, {0x0040, 0xFFFFFFFF}, {0x0415, 0x00000001},
    {0x0480, 0x00000001}, {0x0494, 0x00000001}, {0x0495, 0x00000001}, {0x0140, 0x00000001}};
static const fixed table_pgraph[] = {
    {0x0020, 0x0003FFFF}, {0x0021, 0x00118701}, {0x0022, 0x24F82AD9}, {0x0023, 0x55DE0030}, {0x0020, 0x00000000},
    {0x0024, 0x00000000}, {0x0058, 0x00000000}, {0x0060, 0x00000000}, {0x0068, 0x00000000}, {0x0070, 0x00000000},
    {0x0078, 0x00000000}, {0x0059, 0x00000000}, {0x0061, 0x00000000}, {0x0069, 0x00000000}, {0x0071, 0x00000000},
    {0x0079, 0x00000000}, {0x005A, 0x00000000}, {0x0062, 0x00000000}, {0x006A, 0x00000000}, {0x0072, 0x00000000},
    {0x007A, 0x00000000}, {0x005B, 0x00000000}, {0x0063, 0x00000000}, {0x006B, 0x00000000}, {0x0073, 0x00000000},
    {0x007B, 0x00000000}, {0x005C, 0x00000000}, {0x0064, 0x00000000}, {0x006C, 0x00000000}, {0x0074, 0x00000000},
    {0x007C, 0x00000000}, {0x005D, 0x00000000}, {0x0065, 0x00000000}, {0x006D, 0x00000000}, {0x0075, 0x00000000},
    {0x007D, 0x00000000}, {0x005E, 0x00000000}, {0x0066, 0x00000000}, {0x006E, 0x00000000}, {0x0076, 0x00000000},
    {0x007E, 0x00000000}, {0x005F, 0x00000000}, {0x0067, 0x00000000}, {0x006F, 0x00000000}, {0x0077, 0x00000000},
    {0x007F, 0x00000000}, {0x0053, 0x00000000}, {0x0054, 0x00000000}, {0x0055, 0x00000000}, {0x0056, 0x00000000},
    {0x0057, 0x00000000}, {0x0196, 0x00000000}, {0x01A1, 0x01FFFFFF}, {0x0197, 0x00000000}, {0x01A2, 0x01FFFFFF},
    {0x0198, 0x00000000}, {0x01A3, 0x01FFFFFF}, {0x0199, 0x00000000}, {0x01A4, 0x01FFFFFF}, {0x019A, 0x00000000},
    {0x01A5, 0x01FFFFFF}, {0x019B, 0x00000000}, {0x01A6, 0x01FFFFFF}, {0x0050, 0x01111111}, {0x0040, 0xFFFFFFFF},
    {0x0051, 0x10010100}, {0x01C5, 0xFFFFFFFF}, {0x01C8, 0x00000001}, {0x0204, 0x00000000}, {0x01C4, 0x00000001},
    /* 16-bit color */
    {0x01C9, 0x00556555}, {0x0186, 0x000050C2}, {0x020C, 0x000B0B0C}};
/* The 3D state of the PGRAPH that the riva driver loads for its
 * triangles on the NV10 (nv10tri05TablePGRAPH): the transform data of
 * the card, written through the RDI window (0xF50 and 0xF54). */
static const fixed table_3d[] = {
    {0x0380, 0x00000000}, {0x0381, 0x00000000}, {0x0382, 0x00000000}, {0x0383, 0x00000000}, {0x0384, 0x00001000},
    {0x0385, 0x00001000}, {0x0386, 0x4003FF80}, {0x0387, 0x00000000}, {0x0388, 0x00000000}, {0x0389, 0x00000000},
    {0x038A, 0x00000000}, {0x038B, 0x00000000}, {0x038C, 0x00080008}, {0x038D, 0x00080008}, {0x038E, 0x00000000},
    {0x038F, 0x00000000}, {0x0390, 0x00000000}, {0x0391, 0x00000000}, {0x0392, 0x00000000}, {0x0393, 0x00000000},
    {0x0394, 0x00000000}, {0x0395, 0x00000000}, {0x0396, 0x00000000}, {0x0397, 0x00000000}, {0x0398, 0x00000000},
    {0x0399, 0x10000000}, {0x039A, 0x00000000}, {0x039B, 0x00000000}, {0x039C, 0x00000000}, {0x039D, 0x00000000},
    {0x039E, 0x00000000}, {0x039F, 0x00000000}, {0x03A0, 0x00000000}, {0x03A1, 0x00000000}, {0x03A2, 0x08000000},
    {0x03A3, 0x00000000}, {0x03A4, 0x00000000}, {0x03A5, 0x00000000}, {0x03A6, 0x00000000}, {0x03A7, 0x4B7FFFFF},
    {0x03A8, 0x00000000}, {0x03A9, 0x00000000}, {0x03AA, 0x00000000}, {0x03C0, 0x07FF0800}, {0x03C1, 0x07FF0800},
    {0x03C2, 0x07FF0800}, {0x03C3, 0x07FF0800}, {0x03C4, 0x07FF0800}, {0x03C5, 0x07FF0800}, {0x03C6, 0x07FF0800},
    {0x03C7, 0x07FF0800}, {0x03C8, 0x07FF0800}, {0x03C9, 0x07FF0800}, {0x03CA, 0x07FF0800}, {0x03CB, 0x07FF0800},
    {0x03CC, 0x07FF0800}, {0x03CD, 0x07FF0800}, {0x03CE, 0x07FF0800}, {0x03CF, 0x07FF0800}, {0x03D0, 0x10000000},
    {0x03D1, 0x00000000}, {0x03D4, 0x00006740}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x3F800000}, {0x03D4, 0x00006750}, {0x03D5, 0x40000000}, {0x03D5, 0x40000000}, {0x03D5, 0x40000000},
    {0x03D5, 0x40000000}, {0x03D4, 0x00006760}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D5, 0x3F800000},
    {0x03D5, 0x00000000}, {0x03D4, 0x00006770}, {0x03D5, 0xC5000000}, {0x03D5, 0xC5000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x00000000}, {0x03D4, 0x00006780}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D5, 0x3F800000},
    {0x03D5, 0x00000000}, {0x03D4, 0x000067A0}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000},
    {0x03D5, 0x3F800000}, {0x03D4, 0x00006AB0}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000},
    {0x03D4, 0x00006AC0}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x00006C10},
    {0x03D5, 0xBF800000}, {0x03D4, 0x00007030}, {0x03D5, 0x7149F2CA}, {0x03D4, 0x00007040}, {0x03D5, 0x7149F2CA},
    {0x03D4, 0x00007050}, {0x03D5, 0x7149F2CA}, {0x03D4, 0x00007060}, {0x03D5, 0x7149F2CA}, {0x03D4, 0x00007070},
    {0x03D5, 0x7149F2CA}, {0x03D4, 0x00007080}, {0x03D5, 0x7149F2CA}, {0x03D4, 0x00007090}, {0x03D5, 0x7149F2CA},
    {0x03D4, 0x000070A0}, {0x03D5, 0x7149F2CA}, {0x03D4, 0x00006A80}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x3F800000}, {0x03D4, 0x00006AA0}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D4, 0x00000040}, {0x03D5, 0x00000005}, {0x03D4, 0x00006400}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000},
    {0x03D5, 0x4B7FFFFF}, {0x03D5, 0x00000000}, {0x03D4, 0x00006410}, {0x03D5, 0xC5000000}, {0x03D5, 0xC5000000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x00006420}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x00006430}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x000064C0}, {0x03D5, 0x3F800000}, {0x03D5, 0x3F800000},
    {0x03D5, 0x477FFFFF}, {0x03D5, 0x3F800000}, {0x03D4, 0x000064D0}, {0x03D5, 0xC5000000}, {0x03D5, 0xC5000000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x000064E0}, {0x03D5, 0xC4FFF000}, {0x03D5, 0xC4FFF000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D4, 0x000064F0}, {0x03D5, 0x00000000}, {0x03D5, 0x00000000},
    {0x03D5, 0x00000000}, {0x03D5, 0x00000000}, {0x03D0, 0x30000000}, {0x03D1, 0x00000004}, {0x03D2, 0x10000000},
    {0x03D3, 0x00000000}};
static const fixed table_pramin[] = {
    /* The hash table: handle, then context (valid, graphics, instance). */
    {0x0000, 0x80000010}, {0x0001, 0x80011145}, {0x0002, 0x80000011}, {0x0003, 0x80011146}, {0x0004, 0x80000012},
    {0x0005, 0x80011147}, {0x0006, 0x80000013}, {0x0007, 0x80011148}, {0x0008, 0x80000014}, {0x0009, 0x80011149},
    {0x000A, 0x80000015}, {0x000B, 0x8001114A}, {0x000C, 0x80000016}, {0x000D, 0x80011150}, {0x0020, 0x80000000},
    {0x0021, 0x80011142}, {0x0022, 0x80000001}, {0x0023, 0x80011143}, {0x0024, 0x80000002}, {0x0025, 0x80011144},
    {0x0026, 0x80000003}, {0x0027, 0x8001114B}, {0x0028, 0x80000004}, {0x0029, 0x8001114C}, {0x002A, 0x80000005},
    {0x002B, 0x8001114D}, {0x002C, 0x80000006}, {0x002D, 0x8001114E}, {0x002E, 0x80000007}, {0x002F, 0x8001114F},
    /* The objects. */
    {0x0500, 0x00003000}, {0x0501, 0x01FFFFFF}, {0x0502, 0x00000002}, {0x0503, 0x00000002}, {0x0508, 0x01008043},
    {0x050A, 0x00000000}, {0x050B, 0x00000000}, {0x050C, 0x01008019}, {0x050E, 0x00000000}, {0x050F, 0x00000000},
    {0x0510, 0x01008018}, {0x0512, 0x00000000}, {0x0513, 0x00000000}, {0x0514, 0x01008021}, {0x0516, 0x00000000},
    {0x0517, 0x00000000}, {0x0518, 0x0100805F}, {0x051A, 0x00000000}, {0x051B, 0x00000000}, {0x051C, 0x0100804B},
    {0x051E, 0x00000000}, {0x051F, 0x00000000}, {0x0520, 0x0100A048}, {0x0521, 0x00000D01}, {0x0522, 0x11401140},
    {0x0523, 0x00000000}, {0x0524, 0x0300A094}, {0x0525, 0x00000D01}, {0x0526, 0x11401140}, {0x0527, 0x00000000},
    {0x0528, 0x0300A095}, {0x0529, 0x00000D01}, {0x052A, 0x11401140}, {0x052B, 0x00000000}, {0x052C, 0x00000058},
    {0x052E, 0x11401140}, {0x052F, 0x00000000}, {0x0530, 0x00000059}, {0x0532, 0x11401140}, {0x0533, 0x00000000},
    {0x0534, 0x0000005A}, {0x0536, 0x11401140}, {0x0537, 0x00000000}, {0x0538, 0x0000005B}, {0x053A, 0x11401140},
    {0x053B, 0x00000000}, {0x053C, 0x00000093}, {0x053E, 0x11401140}, {0x053F, 0x00000000}, {0x0540, 0x0300A01C},
    {0x0542, 0x11401140}, {0x0543, 0x00000000},
    /* 16-bit color */
    {0x0509, 0x00000C02}, {0x050D, 0x00000C02}, {0x0511, 0x00000B02}, {0x0515, 0x00000C02}, {0x0519, 0x00000C02},
    {0x051D, 0x00000C02}, {0x052D, 0x00000C02}, {0x052E, 0x00000C02}, {0x0535, 0x00000C02}, {0x0539, 0x00000C02},
    {0x053D, 0x00000C02}, {0x0541, 0x00000C02},
    /* Added by this driver: a DMA object of video memory (class 0x3D,
     * instance 0x1152; the limit is set at open) and its hash entry.
     * The Celsius object (instance 0x1151) is set at open, because its
     * class depends on the chip. The hash of handle h is the XOR of its
     * 9-bit pieces, times 8 bytes. */
    {0x0548, 0x0000303D}, {0x054A, 0x00000002}, {0x054B, 0x00000002}, {0x0032, 0x80000009}, {0x0033, 0x80001152}};

/* The Celsius object: its handle, the index of its instance in the
 * PRAMIN table, and its hash entry. */
#define H_CELSIUS 0x80000008u /* bound to subchannel 7 */
#define H_DMA_VRAM 0x80000009u
#define CELSIUS_INDEX 0x0544
#define CELSIUS_HASH 0x0030

/* The subchannel of the Celsius object. */
#define SUB_3D 7

/* The classes of the Celsius object. */
#define CLASS_NV10 0x56u
#define CLASS_NV15 0x96u
#define CLASS_NV17 0x99u

/* The methods of the Celsius object (the Mesa nv10_3d.xml.h names). */
enum {
  M_OBJECT = 0x000,
  M_NOP = 0x100,
  M_SUB_120 = 0x120, /* three words, for class 0x96 and 0x99 */
  /* Class 0x99 only (the Mesa NV17_3D names). */
  M_NV17_UNK01AC = 0x1AC, /* two DMA objects */
  M_NV17_COLOR_MASK_ENABLE = 0x2BC,
  M_NV17_ZCLEAR_ENABLE = 0x3F8,
  M_NV17_UNK0D84 = 0xD84,
  M_NV17_HIERZ_ENABLE = 0x1658,
  M_DMA_TEXTURE0 = 0x184,
  M_DMA_TEXTURE1 = 0x188,
  M_DMA_VTXBUF = 0x18C,
  M_DMA_COLOR = 0x194,
  M_DMA_ZETA = 0x198,
  M_RT_HORIZ = 0x200,
  M_RT_VERT = 0x204,
  M_RT_FORMAT = 0x208,
  M_RT_PITCH = 0x20C,
  M_COLOR_OFFSET = 0x210,
  M_ZETA_OFFSET = 0x214,
  M_TEX_OFFSET = 0x218, /* unit n at + 4 n */
  M_TEX_FORMAT = 0x220,
  M_TEX_ENABLE = 0x228,
  M_TEX_FILTER = 0x248,
  M_RC_IN_ALPHA = 0x260, /* combiner n at + 4 n */
  M_RC_IN_RGB = 0x268,
  M_RC_COLOR = 0x270,
  M_RC_OUT_ALPHA = 0x278,
  M_RC_OUT_RGB = 0x280,
  M_RC_FINAL0 = 0x288,
  M_RC_FINAL1 = 0x28C,
  M_SUB_290 = 0x290,
  M_LIGHT_MODEL = 0x294,
  M_FOG_MODE = 0x29C,
  M_FOG_COORD = 0x2A0,
  M_FOG_ENABLE = 0x2A4,
  M_FOG_COLOR = 0x2A8,
  M_VIEWPORT_CLIP_HORIZ = 0x2C0, /* rectangle n at + 4 n */
  M_VIEWPORT_CLIP_VERT = 0x2E0,
  M_ALPHA_FUNC_ENABLE = 0x300,
  M_BLEND_FUNC_ENABLE = 0x304,
  M_CULL_FACE_ENABLE = 0x308,
  M_DEPTH_TEST_ENABLE = 0x30C,
  M_DITHER_ENABLE = 0x310,
  M_LIGHTING_ENABLE = 0x314,
  M_POINT_PARAMETERS_ENABLE = 0x318,
  M_POINT_SMOOTH_ENABLE = 0x31C,
  M_LINE_SMOOTH_ENABLE = 0x320,
  M_POLYGON_SMOOTH_ENABLE = 0x324,
  M_VERTEX_WEIGHT_ENABLE = 0x328,
  M_STENCIL_ENABLE = 0x32C,
  M_POLYGON_OFFSET_POINT_ENABLE = 0x330,
  M_POLYGON_OFFSET_LINE_ENABLE = 0x334,
  M_POLYGON_OFFSET_FILL_ENABLE = 0x338,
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
  M_TEX_GEN_MODE = 0x3C0, /* 8 words */
  M_TEX_MATRIX_ENABLE = 0x3E0,
  M_VIEW_MATRIX_ENABLE = 0x3E8,
  M_POINT_SIZE = 0x3EC,
  M_MODELVIEW_MATRIX = 0x400,
  M_PROJECTION_MATRIX = 0x500,
  M_FOG_COEFF = 0x680,
  M_VIEWPORT_TRANSLATE = 0x6E8,
  M_VERTEX_POS_4F = 0xC18,
  M_VERTEX_COL_4F = 0xC50,
  M_VERTEX_TX0_2F = 0xC90,
  M_VERTEX_TX1_2F = 0xCB8,
  M_VERTEX_FOG_1F = 0xCE0,
  M_EDGEFLAG_ENABLE = 0xCEC,
  M_VERTEX_BEGIN_END = 0xDFC
};

/* The values of VERTEX_BEGIN_END. */
#define PRIM_STOP 0u
#define PRIM_TRIANGLES 5u

/* The values of RT_FORMAT: linear surfaces, a 16-bit Z buffer and
 * R5G6B5 color. */
#define RT_LINEAR_Z16_R5G6B5 0x113u

/* The values of TEX_FORMAT. */
#define TF_DMA0 0x1u
#define TF_FIXED 0x1050u /* the fixed bits of the Mesa driver (5 << 4, 1 << 12) */
#define TF_A4R4G4B4 0x200u
#define TF_R5G6B5 0x280u
#define TF_MIPMAP 0x8000u
#define TF_REPEAT 1u
#define TF_CLAMP 3u /* clamp to edge */

/* The values of TEX_ENABLE and TEX_FILTER. */
#define TE_ENABLE 0x40000000u
#define FILTER_NEAREST 1u
#define FILTER_LINEAR 2u
#define FILTER_NEAREST_MIPMAP_NEAREST 3u
#define FILTER_LINEAR_MIPMAP_NEAREST 4u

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
#define RC_TWO_STAGES (5u << 27) /* in RC_OUT_RGB(1): both combiners are on */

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

/* The number of state methods below 0x800 that the driver keeps. */
#define SHADOW (0x800 / 4)

/* The state of the driver. */
static struct {
  sgl_pci_device pci;
  volatile uint8_t *lfb;  /* video memory (region 1) */
  volatile uint8_t *regs; /* the registers (region 0, 16 MB) */
  uint32_t lfb_phys, memory, celsius;
  unsigned fifo_free;  /* the free FIFO entries that the driver knows of */
  unsigned fifo_empty; /* the free FIFO entries of an empty FIFO */
  int open, width, height, stride, origin;
  uint32_t buffer[2]; /* the byte offsets of the color buffers */
  int back;           /* the color buffer that is drawn */
  uint32_t zbuffer, tex_min[2], tex_max[2];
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

/* The PCI IDs of the GeForce 256 (NV10), the GeForce2 MX (NV11), the
 * GeForce2 GTS (NV15) and the GeForce4 MX (NV17, and NV18 with AGP 8x),
 * with their Quadro and mobile forms. The nForce graphics (NV1A, NV1F)
 * use system memory, and the driver does not find them. */
static const sgl_pci_id nv10_ids[] = {
    {0x10DE, 0x0100}, {0x10DE, 0x0101}, {0x10DE, 0x0103}, {0x10DE, 0x0110}, {0x10DE, 0x0111}, {0x10DE, 0x0112},
    {0x10DE, 0x0113}, {0x10DE, 0x0150}, {0x10DE, 0x0151}, {0x10DE, 0x0152}, {0x10DE, 0x0153}, {0x10DE, 0x0170},
    {0x10DE, 0x0171}, {0x10DE, 0x0172}, {0x10DE, 0x0173}, {0x10DE, 0x0174}, {0x10DE, 0x0175}, {0x10DE, 0x0176},
    {0x10DE, 0x0177}, {0x10DE, 0x0178}, {0x10DE, 0x0179}, {0x10DE, 0x017A}, {0x10DE, 0x017B}, {0x10DE, 0x017C},
    {0x10DE, 0x0181}, {0x10DE, 0x0182}, {0x10DE, 0x0183}, {0x10DE, 0x0184}, {0x10DE, 0x0185}, {0x10DE, 0x0186},
    {0x10DE, 0x0187}, {0x10DE, 0x0188}, {0x10DE, 0x0189}, {0x10DE, 0x018A}, {0x10DE, 0x018B}, {0x10DE, 0x018C},
    {0x10DE, 0x018D}, {0, 0}};

/* Gives the Celsius class of the chip of PCI device ID device. */
static uint32_t celsius_class(uint16_t device) {
  uint16_t family = (uint16_t)(device & 0xFFF0u);
  if (family == 0x0100u) return CLASS_NV10;
  if (family == 0x0170u || family == 0x0180u) return CLASS_NV17;
  return CLASS_NV15;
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

/* Writes the method mthd of the Celsius object. The caller reserved the
 * FIFO entry. */
static void method(uint32_t mthd, uint32_t value) { SGL_NV_STORE(gf.regs + U_FIFO + 0x2000u * SUB_3D + mthd, value); }

/* Writes the method mthd of the Celsius object, with its FIFO entry. */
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

/* Writes the float method mthd of the Celsius object. */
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
 * registers (region 0, 16 MB). The Celsius class depends on the chip
 * (celsius_class). */
static void SGL_GLIDE_CALL gr_glide_init(void) {
  uint32_t regs_phys;
  memset(&gf, 0, sizeof gf);
  if (!sgl_pci_find(nv10_ids, 0, &gf.pci)) return;
  regs_phys = sgl_pci_bar(&gf.pci, 0);
  gf.lfb_phys = sgl_pci_bar(&gf.pci, 1);
  if (!regs_phys || !gf.lfb_phys) return;
  gf.celsius = celsius_class(gf.pci.device);
  sgl_pci_write16(&gf.pci, 0x04, (uint16_t)(sgl_pci_read16(&gf.pci, 0x04) | 0x0002));
  gf.regs = (volatile uint8_t *)sgl_map_physical(regs_phys, 0x1000000ul);
}

/* grGlideShutdown: closes the screen and frees the mappings. */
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
 * render target rectangle of the Celsius object is the scissor box. */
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

/* Points the Celsius object to the back buffer. The NV11 needs some
 * NOP methods before a change of the render target (the Mesa driver). */
static void target(void) {
  int i;
  for (i = 0; i < 6; i++) put(M_NOP, 0);
  put(M_COLOR_OFFSET, gf.buffer[gf.back]);
}

/* Loads the fixed state of the riva driver for the NV10 architecture
 * and 16-bit color: the PMC, the PTIMER, the PFIFO, the objects and the
 * hash table, the PGRAPH, and the 3D state of the PGRAPH. Then it adds
 * the Celsius object and its DMA object. */
static void load_fixed(void) {
  int i;
  load(U_PMC, table_pmc, sizeof table_pmc / sizeof table_pmc[0]);
  load(U_PTIMER, table_ptimer, sizeof table_ptimer / sizeof table_ptimer[0]);
  load(U_PFIFO, table_pfifo, sizeof table_pfifo / sizeof table_pfifo[0]);
  load(U_PRAMIN, table_pramin, sizeof table_pramin / sizeof table_pramin[0]);
  wr(U_PRAMIN + 4u * 0x0549, gf.memory - 1u); /* the limit of the DMA object */
  wr(U_PRAMIN + 4u * CELSIUS_INDEX, gf.celsius);
  for (i = 1; i < 4; i++) wr(U_PRAMIN + 4u * (CELSIUS_INDEX + (uint32_t)i), 0);
  wr(U_PRAMIN + 4u * CELSIUS_HASH, H_CELSIUS);
  wr(U_PRAMIN + 4u * (CELSIUS_HASH + 1), 0x80011151u);
  load(U_PGRAPH, table_pgraph, sizeof table_pgraph / sizeof table_pgraph[0]);
  /* The surfaces of the 2D objects: the screen at 0. */
  for (i = 0; i < 4; i++) wr(U_PGRAPH + 0x640 + 4u * (uint32_t)i, 0);
  for (i = 0; i < 5; i++) wr(U_PGRAPH + 0x670 + 4u * (uint32_t)i, (uint32_t)gf.stride);
  /* The riva driver sets these PMC registers and turns off the tiled
   * regions of the PFB, which the PGRAPH copies. */
  wr(U_PMC + 0x8704, 1);
  wr(U_PMC + 0x8140, 0);
  wr(U_PMC + 0x8920, 0);
  wr(U_PMC + 0x8924, 0);
  wr(U_PMC + 0x8908, 0x01FFFFFFu);
  wr(U_PMC + 0x890C, 0x01FFFFFFu);
  wr(U_PMC + 0x1588, 0);
  for (i = 0; i < 8; i++) wr(U_PFB + 0x240 + 0x10u * (uint32_t)i, 0);
  for (i = 0; i < 32; i++) wr(U_PGRAPH + 0xB00 + 4u * (uint32_t)i, rd(U_PFB + 0x240 + 4u * (uint32_t)i));
  /* The riva driver clears the transform data of the card. */
  wr(U_PGRAPH + 0xF40, 0x10000000u), wr(U_PGRAPH + 0xF44, 0);
  wr(U_PGRAPH + 0xF50, 0x40), wr(U_PGRAPH + 0xF54, 8);
  wr(U_PGRAPH + 0xF50, 0x200);
  for (i = 0; i < 3 * 16; i++) wr(U_PGRAPH + 0xF54, 0);
  wr(U_PGRAPH + 0xF50, 0x40), wr(U_PGRAPH + 0xF54, 0);
  wr(U_PGRAPH + 0xF50, 0x800);
  for (i = 0; i < 16 * 16; i++) wr(U_PGRAPH + 0xF54, 0);
  wr(U_PGRAPH + 0xF40, 0x30000000u), wr(U_PGRAPH + 0xF44, 4);
  {
    static const uint16_t rdi[][2] = {{0x6400, 59 * 4}, {0x6800, 47 * 4}, {0x6C00, 3 * 4}, {0x7000, 19 * 4},
                                      {0x7400, 12 * 4}, {0x7800, 12 * 4}, {0x4400, 8 * 4},  {0x0000, 16},
                                      {0x0040, 4}};
    size_t k;
    for (k = 0; k < sizeof rdi / sizeof rdi[0]; k++) {
      wr(U_PGRAPH + 0xF50, rdi[k][0]);
      for (i = 0; i < rdi[k][1]; i++) wr(U_PGRAPH + 0xF54, 0);
    }
  }
  load(U_PGRAPH, table_3d, sizeof table_3d / sizeof table_3d[0]);
}

/* Sets the Celsius object as the hwctx_init function of the Mesa driver
 * does, then the render target, the transform and the fog of this
 * driver. */
static void setup_celsius(void) {
  int i;
  put(M_OBJECT, H_CELSIUS);
  put(M_DMA_TEXTURE0, H_DMA_VRAM);
  put(M_DMA_TEXTURE1, H_DMA_VRAM);
  put(M_DMA_VTXBUF, H_DMA_VRAM);
  put(M_DMA_COLOR, H_DMA_VRAM);
  put(M_DMA_ZETA, H_DMA_VRAM);
  put(M_NOP, 0);
  put(M_RT_HORIZ, 0);
  put(M_RT_VERT, 0);
  put(M_VIEWPORT_CLIP_HORIZ, (0x7FFu << 16) | 0x800u);
  put(M_VIEWPORT_CLIP_VERT, (0x7FFu << 16) | 0x800u);
  for (i = 1; i < 8; i++) {
    put(M_VIEWPORT_CLIP_HORIZ + 4u * (uint32_t)i, 0);
    put(M_VIEWPORT_CLIP_VERT + 4u * (uint32_t)i, 0);
  }
  put(M_SUB_290, (0x10u << 16) | 1u);
  put(0x3F4, 0);
  put(M_NOP, 0);
  if (gf.celsius == CLASS_NV17) {
    /* As the Mesa driver: the two DMA objects of 0x1AC, 0xD84 and the
     * enable of the color mask. This driver does not use the
     * hierarchical Z buffer and its fast clear. */
    put(M_NV17_UNK01AC, H_DMA_VRAM), put(M_NV17_UNK01AC + 4, H_DMA_VRAM);
    put(M_NV17_UNK0D84, 3);
    put(M_NV17_COLOR_MASK_ENABLE, 1);
    put(M_NV17_HIERZ_ENABLE, 0);
    put(M_NV17_ZCLEAR_ENABLE, 0);
  }
  if (gf.celsius != CLASS_NV10) {
    put(M_SUB_120, 0), put(M_SUB_120 + 4, 1), put(M_SUB_120 + 8, 2);
    put(M_NOP, 0);
  }
  put(M_NOP, 0);
  put(M_FOG_ENABLE, 0);
  put(M_ALPHA_FUNC_ENABLE, 0);
  put(M_ALPHA_FUNC_FUNC, 0x207);
  put(M_ALPHA_FUNC_REF, 0);
  put(M_TEX_ENABLE, 0), put(M_TEX_ENABLE + 4, 0);
  put(M_BLEND_FUNC_ENABLE, 0);
  put(M_DITHER_ENABLE, 1);
  put(M_LIGHTING_ENABLE, 0);
  put(M_LINE_SMOOTH_ENABLE, 0);
  put(M_VERTEX_WEIGHT_ENABLE, 0);
  put(M_STENCIL_ENABLE, 0);
  put(M_BLEND_FUNC_SRC, 1), put(M_BLEND_FUNC_DST, 0), put(M_BLEND_COLOR, 0), put(M_BLEND_EQUATION, 0x8006);
  {
    static const uint32_t stencil[8] = {0xFF, 0x207, 0, 0xFF, 0x1E00, 0x1E00, 0x1E00, 0x1D01};
    for (i = 0; i < 8; i++) put(M_STENCIL_MASK + 4u * (uint32_t)i, stencil[i]);
  }
  put(M_NORMALIZE_ENABLE, 0);
  put(M_LIGHT_MODEL, 0);
  put(M_SEPARATE_SPECULAR_ENABLE, 0);
  put(M_ENABLED_LIGHTS, 0);
  put(M_POLYGON_OFFSET_POINT_ENABLE, 0), put(M_POLYGON_OFFSET_LINE_ENABLE, 0);
  put(M_POLYGON_OFFSET_FILL_ENABLE, 0);
  put(M_DEPTH_FUNC, 0x201);
  put(M_DEPTH_WRITE_ENABLE, 0);
  put(M_DEPTH_TEST_ENABLE, 0);
  put(M_POLYGON_OFFSET_FACTOR, 0), put(M_POLYGON_OFFSET_UNITS, 0);
  put(M_POINT_SIZE, 8);
  put(M_POINT_PARAMETERS_ENABLE, 0), put(M_POINT_SMOOTH_ENABLE, 0);
  put(M_LINE_WIDTH, 8);
  put(M_POLYGON_MODE_FRONT, 0x1B02), put(M_POLYGON_MODE_BACK, 0x1B02);
  put(M_CULL_FACE, 0x405), put(M_FRONT_FACE, 0x901);
  put(M_POLYGON_SMOOTH_ENABLE, 0);
  put(M_CULL_FACE_ENABLE, 0);
  for (i = 0; i < 8; i++) put(M_TEX_GEN_MODE + 4u * (uint32_t)i, 0);
  put(M_TEX_MATRIX_ENABLE, 0), put(M_TEX_MATRIX_ENABLE + 4, 0);
  /* The linear fog of the fog coordinate c: f = k0 + k1 c - 1, with
   * k0 = 2 and k1 = -1 (start 0, end 1). The driver gives c = 1 - the
   * fog visibility of the vertex. */
  put_float(M_FOG_COEFF, 2.0f), put_float(M_FOG_COEFF + 4, -1.0f), put_float(M_FOG_COEFF + 8, 0.0f);
  put(M_NOP, 0);
  put(M_FOG_MODE, 0x2601), put(M_FOG_COORD, 0);
  put(M_VIEW_MATRIX_ENABLE, 6);
  put(M_COLOR_MASK, 0x01010101u);
  put(M_EDGEFLAG_ENABLE, 1);
  /* The Z buffer has 16 bits: Z goes from 0 to 65535. */
  put_float(M_DEPTH_RANGE_NEAR, 0.0f);
  put_float(M_DEPTH_RANGE_FAR, 65535.0f);
  put(M_SHADE_MODEL, 0x1D01);
  /* The render target. */
  put(M_RT_FORMAT, RT_LINEAR_Z16_R5G6B5);
  put(M_RT_PITCH, ((uint32_t)gf.stride << 16) | (uint32_t)gf.stride);
  put(M_COLOR_OFFSET, gf.buffer[gf.back]);
  put(M_ZETA_OFFSET, gf.zbuffer);
  put(M_VIEWPORT_CLIP_HORIZ, ((uint32_t)(gf.width - 1) << 16) | 0x08000800u);
  put(M_VIEWPORT_CLIP_VERT, ((uint32_t)(gf.height - 1) << 16) | 0x08000800u);
  /* The vertices are in screen coordinates: the matrices are the
   * identity, and the translation removes the offset of 2048 of the
   * card. */
  identity(M_MODELVIEW_MATRIX);
  identity(M_PROJECTION_MATRIX);
  put_float(M_VIEWPORT_TRANSLATE, -2048.0f), put_float(M_VIEWPORT_TRANSLATE + 4, -2048.0f);
  put_float(M_VIEWPORT_TRANSLATE + 8, 0.0f), put_float(M_VIEWPORT_TRANSLATE + 12, 0.0f);
}

/* Loads the fixed state, binds the Celsius object to subchannel 7 and
 * sets it. */
static void setup(void) {
  load_fixed();
  gf.fifo_empty = fifo_free();
  gf.fifo_free = 0;
  memset(gf.known, 0, sizeof gf.known);
  setup_celsius();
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
  uint32_t frame, top, half;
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
  if (3 * frame + 0x40000ul > top || info.stride & 63) return 0;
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
  /* The two TMUs share the rest of video memory. */
  half = ((top - 3 * frame) / 2) & ~0xFFFu;
  gf.tex_min[0] = 3 * frame, gf.tex_max[0] = 3 * frame + half;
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
  state(M_RC_OUT_RGB + 4, out_rgb | RC_TWO_STAGES);
  state(M_RC_OUT_ALPHA + 4, RC_OUT_AB_SPARE0);
  /* The final combiner: A spare0 + (1 - A) C, with A the fog factor and
   * C the fog color; the alpha is the alpha of spare0. */
  fog_a = gf.fog ? (RC_FOG | RC_ALPHA) : RC_ONE;
  fog_c = gf.fog ? RC_FOG : RC_ONE;
  state(M_RC_FINAL0, (fog_a << 24) | (RC_SPARE0 << 16) | (fog_c << 8));
  state(M_RC_FINAL1, (RC_SPARE0 | RC_ALPHA) << 8);
}

/* Writes the texture state of unit u (0 or 1), or turns the unit off. */
static void write_texture(int u, int on) {
  const unit_texture *x = &gf.tex[u];
  uint32_t format, enable, filter, min;
  if (!on || !x->valid) {
    state(M_TEX_ENABLE + 4u * (uint32_t)u, 0);
    return;
  }
  format = TF_DMA0 | TF_FIXED | (x->alpha ? TF_A4R4G4B4 : TF_R5G6B5) | ((uint32_t)x->wlog << 16) |
           ((uint32_t)x->hlog << 20) | x->wrap;
  enable = TE_ENABLE;
  if (x->mipmap && x->levels > 1) {
    format |= TF_MIPMAP;
    enable |= (uint32_t)(x->levels - 1) << 14;
    min = x->min_linear ? FILTER_LINEAR_MIPMAP_NEAREST : FILTER_NEAREST_MIPMAP_NEAREST;
  } else {
    min = x->min_linear ? FILTER_LINEAR : FILTER_NEAREST;
  }
  filter = ((x->mag_linear ? FILTER_LINEAR : FILTER_NEAREST) << 28) | (min << 24);
  state(M_TEX_OFFSET + 4u * (uint32_t)u, x->addr);
  state(M_TEX_FORMAT + 4u * (uint32_t)u, format);
  state(M_TEX_FILTER + 4u * (uint32_t)u, filter);
  state(M_TEX_ENABLE + 4u * (uint32_t)u, enable);
}

/* Writes the state methods for a triangle: the depth, the alpha test,
 * the blend, the fog, the color mask, the dither, the textures and the
 * combiners. Only the changed methods go to the FIFO. */
static void write_state(int textured) {
  int blend = !(gf.blend_src == GR_BLEND_ONE && gf.blend_dst == GR_BLEND_ZERO);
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
  state(M_COLOR_MASK, gf.color_mask ? 0x01010101u : 0u);
  state(M_DITHER_ENABLE, gf.dither ? 1u : 0u);
  write_texture(0, textured && gf.tmu_combine != TMU_OTHER);
  write_texture(1, textured && gf.tmu_combine != TMU_LOCAL);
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
    uint32_t m = u ? M_VERTEX_TX1_2F : M_VERTEX_TX0_2F;
    float s = 0.0f, t = 0.0f;
    if (textured && gf.tex[u].valid) {
      s = v->tmu[u].sow * w * gf.tex[u].ss;
      t = v->tmu[u].tow * w * gf.tex[u].ts;
    }
    method(m, float_bits(s));
    method(m + 4, float_bits(t));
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
  fifo(3 * 13 + 2);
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

/* grTexClampMode: repeat or clamp to the edge, for S (bits 24 to 27 of
 * TEX_FORMAT) and for T (bits 28 to 31). */
static void SGL_GLIDE_CALL gr_tex_clamp_mode(int tmu, int s, int t) {
  gf.tex[tmu & 1].wrap = ((s == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP : TF_REPEAT) << 24) |
                         ((t == GR_TEXTURECLAMP_CLAMP ? TF_CLAMP : TF_REPEAT) << 28);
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

/* Fills api with the GeForce driver (see softgl_glide.h). The card does
 * all that glide.c asks, thus the driver sets no limits. */
int sgl_glide_nv10(sgl_glide_api *api) {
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
