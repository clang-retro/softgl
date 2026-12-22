/* pixels.c - the pixel operations of the software OpenGL: the pixel
 * store, unpacking and packing of images, glDrawPixels, glReadPixels,
 * glCopyPixels, glBitmap, glClear and the pixel transfer state.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>

#include "sgl.h"

/* The pixel store of a tightly packed image: rows of bytes with no
 * padding. Display lists keep their images in this form. */
const sgl_pixelstore sgl_tight_store = {GL_FALSE, GL_FALSE, 0, 0, 0, 1};

/* Makes the stencil buffer on first use. Gives 0 when there is not
 * sufficient memory. */
int sgl_need_stencil(sgl_context *c) {
  if (c->stencil) return 1;
  /* A framebuffer object has a stencil buffer only as an attachment. */
  if (c->fbo) return 0;
  c->stencil = (uint8_t *)sgl_be_alloc(c, c->depth_size * (size_t)(c->ms_planes > 1 ? c->ms_planes : 1), 1);
  return c->stencil != NULL;
}

/* Gives the format without integers of an integer pixel format of
 * OpenGL 3.0 (GL_RGBA for GL_RGBA_INTEGER, and so on), or 0 for another
 * format. */
GLenum sgl_integer_format(GLenum format) {
  switch (format) {
    case GL_RED_INTEGER: return GL_RED;
    case GL_GREEN_INTEGER: return GL_GREEN;
    case GL_BLUE_INTEGER: return GL_BLUE;
    case GL_RG_INTEGER: return GL_RG;
    case GL_RGB_INTEGER: return GL_RGB;
    case GL_RGBA_INTEGER: return GL_RGBA;
    case GL_BGR_INTEGER: return GL_BGR_EXT;
    case GL_BGRA_INTEGER: return GL_BGRA_EXT;
    default: return 0;
  }
}

/* Gives the number of components of a pixel format, or 0 for an
 * invalid one. */
int sgl_format_components(GLenum format) {
  if (sgl_integer_format(format)) format = sgl_integer_format(format);
  switch (format) {
    case GL_COLOR_INDEX:
    case GL_STENCIL_INDEX:
    case GL_DEPTH_COMPONENT:
    case GL_DEPTH_STENCIL:
    case GL_RED:
    case GL_GREEN:
    case GL_BLUE:
    case GL_ALPHA:
    case GL_LUMINANCE:
      return 1;
    case GL_LUMINANCE_ALPHA:
    case GL_RG:
      return 2;
    case GL_RGB:
    case GL_BGR_EXT:
      return 3;
    case GL_RGBA:
    case GL_BGRA_EXT:
    case GL_ABGR_EXT:
      return 4;
    default:
      return 0;
  }
}

/* Gives the size in bytes of one element of type, 0 for GL_BITMAP, or
 * -1 for an invalid type. */
static int type_size(GLenum type) {
  switch (type) {
    case GL_BITMAP: return 0;
    case GL_UNSIGNED_BYTE: case GL_BYTE: return 1;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: return 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: return 4;
    default: return -1;
  }
}

/* Gives the size in bytes of a pixel of type for the format
 * GL_DEPTH_STENCIL (OpenGL 3.0), or 0 for a type that is not valid
 * with that format. */
static int ds_size(GLenum type) {
  return type == GL_UNSIGNED_INT_24_8 ? 4 : type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV ? 8 : 0;
}

/* A packed pixel type of OpenGL 1.2: all the components of a pixel are
 * in one element of bytes bytes. */
typedef struct packed_type {
  GLenum type;
  int bytes;               /* the size of the element */
  int n;                   /* the number of components: 3 or 4 */
  int rev;                 /* the first component is in the low bits */
  int bits[4];             /* the bits of each component, first to last */
} packed_type;

/* The packed pixel types. */
static const packed_type kPacked[] = {
    {GL_UNSIGNED_BYTE_3_3_2, 1, 3, 0, {3, 3, 2, 0}},
    {GL_UNSIGNED_BYTE_2_3_3_REV, 1, 3, 1, {3, 3, 2, 0}},
    {GL_UNSIGNED_SHORT_5_6_5, 2, 3, 0, {5, 6, 5, 0}},
    {GL_UNSIGNED_SHORT_5_6_5_REV, 2, 3, 1, {5, 6, 5, 0}},
    {GL_UNSIGNED_SHORT_4_4_4_4, 2, 4, 0, {4, 4, 4, 4}},
    {GL_UNSIGNED_SHORT_4_4_4_4_REV, 2, 4, 1, {4, 4, 4, 4}},
    {GL_UNSIGNED_SHORT_5_5_5_1, 2, 4, 0, {5, 5, 5, 1}},
    {GL_UNSIGNED_SHORT_1_5_5_5_REV, 2, 4, 1, {5, 5, 5, 1}},
    {GL_UNSIGNED_INT_8_8_8_8, 4, 4, 0, {8, 8, 8, 8}},
    {GL_UNSIGNED_INT_8_8_8_8_REV, 4, 4, 1, {8, 8, 8, 8}},
    {GL_UNSIGNED_INT_10_10_10_2, 4, 4, 0, {10, 10, 10, 2}},
    {GL_UNSIGNED_INT_2_10_10_10_REV, 4, 4, 1, {10, 10, 10, 2}},
};

/* Gives the packed pixel type type, or NULL when type is not packed. */
static const packed_type *packed_of(GLenum type) {
  size_t i;
  for (i = 0; i < sizeof kPacked / sizeof kPacked[0]; i++)
    if (kPacked[i].type == type) return &kPacked[i];
  return NULL;
}

/* Gives 1 when format can have the packed type pk: three components
 * need GL_RGB or GL_BGR, four need GL_RGBA or GL_BGRA. */
static int packed_format_ok(const packed_type *pk, GLenum format) {
  if (pk->n == 3) return format == GL_RGB || format == GL_BGR;
  return format == GL_RGBA || format == GL_BGRA;
}

/* Gives the shift of component k of a packed type. */
static int packed_shift(const packed_type *pk, int k) {
  int i, below = 0, total = 0;
  for (i = 0; i < pk->n; i++) total += pk->bits[i];
  for (i = 0; i < k; i++) below += pk->bits[i];
  return pk->rev ? below : total - below - pk->bits[k];
}

/* Reads the element of pixel x of a row of a packed type. */
static uint32_t packed_read(const packed_type *pk, const uint8_t *row, int x, int swap) {
  const uint8_t *p = row + (size_t)x * pk->bytes;
  if (pk->bytes == 1) return p[0];
  if (pk->bytes == 2) {
    uint16_t v;
    memcpy(&v, p, 2);
    if (swap) v = (uint16_t)((v >> 8) | (v << 8));
    return v;
  } else {
    uint32_t v;
    memcpy(&v, p, 4);
    if (swap) v = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
    return v;
  }
}

/* Gives the components (0 to 1, first to last) of a packed element. */
static void packed_unpack(const packed_type *pk, uint32_t e, GLfloat v[4]) {
  int k;
  for (k = 0; k < pk->n; k++) {
    uint32_t max = (1u << pk->bits[k]) - 1u;
    v[k] = (GLfloat)((e >> packed_shift(pk, k)) & max) / (GLfloat)max;
  }
}

/* Gives the packed element of the components v (0 to 1, first to
 * last). */
static uint32_t packed_pack(const packed_type *pk, const GLfloat *v) {
  uint32_t e = 0;
  int k;
  for (k = 0; k < pk->n; k++) {
    uint32_t max = (1u << pk->bits[k]) - 1u;
    e |= (uint32_t)(sgl_clamp01(v[k]) * (GLfloat)max + 0.5f) << packed_shift(pk, k);
  }
  return e;
}

/* Writes a packed element at pixel x of a row. */
static void packed_write(const packed_type *pk, uint8_t *row, int x, uint32_t e) {
  uint8_t *p = row + (size_t)x * pk->bytes;
  if (pk->bytes == 1) {
    p[0] = (uint8_t)e;
  } else if (pk->bytes == 2) {
    uint16_t v = (uint16_t)e;
    memcpy(p, &v, 2);
  } else {
    memcpy(p, &e, 4);
  }
}

/* Gives the number of bytes from one row of an image to the next. */
static size_t row_bytes(const sgl_pixelstore *ps, int w, int comps, int size) {
  int len = ps->row_length > 0 ? ps->row_length : w;
  size_t bytes;
  int align = ps->alignment > 0 ? ps->alignment : 1;
  if (size == 0) {
    bytes = ((size_t)len * (size_t)comps + 7) / 8;
    return (bytes + (size_t)align - 1) / (size_t)align * (size_t)align;
  }
  bytes = (size_t)len * (size_t)comps * (size_t)size;
  if (size < align) bytes = (bytes + (size_t)align - 1) / (size_t)align * (size_t)align;
  return bytes;
}

/* Gives the number of bytes that an image of w x h pixels in format and
 * type takes with the pixel store ps, from the pointer that the program
 * gives. */
size_t sgl_image_bytes(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type) {
  int comps = sgl_format_components(format), size = type_size(type);
  const packed_type *pk = packed_of(type);
  size_t rb;
  if (pk) {
    /* One element for each pixel. */
    comps = 1;
    size = pk->bytes;
  }
  if (format == GL_DEPTH_STENCIL) size = ds_size(type) ? ds_size(type) : -1;
  if (comps == 0 || size < 0 || w <= 0 || h <= 0) return 0;
  rb = row_bytes(ps, w, comps, size);
  if (size == 0)
    return rb * (size_t)(h + ps->skip_rows) + ((size_t)ps->skip_pixels * comps + 7) / 8;
  return rb * (size_t)(h + ps->skip_rows) + (size_t)ps->skip_pixels * comps * size;
}

/* Gives the number of bytes of a 3D image of w x h x d pixels in the
 * pixel store ps: the rows of d images that follow GL_UNPACK_SKIP_IMAGES
 * and GL_UNPACK_IMAGE_HEIGHT. */
size_t sgl_image3d_bytes(const sgl_pixelstore *ps, int w, int h, int d, GLenum format, GLenum type) {
  int ih = ps->image_height > 0 ? ps->image_height : h;
  if (w <= 0 || h <= 0 || d <= 0) return 0;
  return sgl_image_bytes(ps, w, (ps->skip_images + d - 1) * ih + h, format, type);
}

/* Reads a 32-bit word at p, with the bytes swapped when swap is 1. */
static uint32_t read_u32(const uint8_t *p, int swap) {
  uint32_t v;
  memcpy(&v, p, 4);
  if (swap) v = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
  return v;
}

/* Reads element i of a row of type type as a value 0 to 1 (a float for
 * GL_FLOAT). */
static GLfloat element(const uint8_t *row, int i, GLenum type, int swap) {
  switch (type) {
    case GL_UNSIGNED_BYTE: return row[i] / 255.0f;
    case GL_BYTE: {
      GLfloat v = (GLfloat)(int8_t)row[i] / 127.0f;
      return v < -1.0f ? -1.0f : v;
    }
    case GL_UNSIGNED_SHORT:
    case GL_SHORT:
    case GL_HALF_FLOAT: {
      uint16_t v;
      memcpy(&v, row + i * 2, 2);
      if (swap) v = (uint16_t)((v >> 8) | (v << 8));
      if (type == GL_SHORT) return (GLfloat)(int16_t)v / 32767.0f;
      if (type == GL_HALF_FLOAT) return sgl_half_to_float(v);
      return v / 65535.0f;
    }
    default: {
      uint32_t v = read_u32(row + i * 4, swap);
      if (type == GL_FLOAT) {
        GLfloat f;
        memcpy(&f, &v, 4);
        return f;
      }
      if (type == GL_INT) return (GLfloat)(int32_t)v / 2147483647.0f;
      return (GLfloat)v / 4294967295.0f;
    }
  }
}

/* Clamps a float to [-1, 1]. */
static GLfloat clamp11(GLfloat x) { return x < -1.0f ? -1.0f : (x > 1.0f ? 1.0f : x); }

/* Gives a value 0 to 1 as a byte 0 to 255. */
static uint8_t to_byte(GLfloat v) { return (uint8_t)(sgl_clamp01(v) * 255.0f + 0.5f); }

/* Gives 1 when the pixel transfer of the context changes colors. */
static int transfer_on(const sgl_context *c) {
  const sgl_attrib *a = &c->a;
  return a->red_scale != 1.0f || a->green_scale != 1.0f || a->blue_scale != 1.0f ||
         a->alpha_scale != 1.0f || a->red_bias != 0.0f || a->green_bias != 0.0f ||
         a->blue_bias != 0.0f || a->alpha_bias != 0.0f;
}

/* Reads element x of a row of indices of type type as an integer. */
static int32_t index_element(const uint8_t *row, int x, GLenum type, int swap) {
  switch (type) {
    case GL_UNSIGNED_BYTE: return row[x];
    case GL_BYTE: return (int8_t)row[x];
    case GL_UNSIGNED_SHORT:
    case GL_SHORT: {
      uint16_t v;
      memcpy(&v, row + x * 2, 2);
      if (swap) v = (uint16_t)((v >> 8) | (v << 8));
      return type == GL_SHORT ? (int32_t)(int16_t)v : (int32_t)v;
    }
    default: {
      uint32_t v;
      memcpy(&v, row + x * 4, 4);
      if (swap) v = (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
      if (type == GL_FLOAT) {
        GLfloat f;
        memcpy(&f, &v, 4);
        return (int32_t)f;
      }
      return (int32_t)v;
    }
  }
}

/* Unpacks an image of w x h indices (color or stencil indices) of type
 * type into out, one integer for each pixel, rows bottom first. GL_BITMAP
 * gives 0 and 1. Gives 0 for an invalid type. */
static int unpack_indices(const sgl_pixelstore *ps, int w, int h, GLenum type, const void *pixels,
                          int32_t *out) {
  int size = type_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  if (size < 0) return 0;
  rb = row_bytes(ps, w, 1, size);
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)(y + ps->skip_rows) * rb;
    for (x = 0; x < w; x++) {
      int32_t v;
      if (size == 0) {
        int bit = x + ps->skip_pixels;
        uint8_t b = row[bit >> 3];
        v = ps->lsb_first ? (b >> (bit & 7)) & 1 : (b >> (7 - (bit & 7))) & 1;
      } else {
        v = index_element(row + (size_t)ps->skip_pixels * size, x, type, ps->swap_bytes);
      }
      out[(size_t)y * w + x] = v;
    }
  }
  return 1;
}

/* Gives the value of entry i of a pixel map slot (masked to the size of
 * the map), or 0 for the map of one 0 that is there at first. */
static GLfloat map_entry(const sgl_context *c, int slot, int32_t i) {
  int n = c->pixel_map_size[slot];
  if (!c->pixel_map[slot] || n <= 0) return 0.0f;
  return c->pixel_map[slot][(uint32_t)i & (uint32_t)(n - 1)];
}

/* The slots of the pixel maps, in the order of GL_PIXEL_MAP_I_TO_I. */
enum { MAP_I_TO_I, MAP_S_TO_S, MAP_I_TO_R, MAP_I_TO_G, MAP_I_TO_B, MAP_I_TO_A,
       MAP_R_TO_R, MAP_G_TO_G, MAP_B_TO_B, MAP_A_TO_A };

/* Applies the index shift and offset to an index, then the map of slot
 * when map is on (GL_MAP_COLOR or GL_MAP_STENCIL). */
static int32_t shift_index(const sgl_context *c, int32_t i, int map, int slot) {
  GLint sh = c->a.index_shift;
  if (sh > 0)
    i = (int32_t)((uint32_t)i << (sh > 31 ? 31 : sh));
  else if (sh < 0)
    i >>= (-sh > 31 ? 31 : -sh);
  i += c->a.index_offset;
  if (map) i = (int32_t)map_entry(c, slot, i);
  return i;
}

/* Changes a color index to RGBA bytes through the I_TO_R, I_TO_G,
 * I_TO_B and I_TO_A maps (RGBA mode). */
static void index_to_rgba(const sgl_context *c, int32_t i, uint8_t *o);

/* Applies the R_TO_R, G_TO_G, B_TO_B and A_TO_A maps to a color in
 * [0, 1] (GL_MAP_COLOR). */
static void map_rgba(const sgl_context *c, GLfloat v[4]) {
  int k;
  for (k = 0; k < 4; k++) {
    int n = c->pixel_map_size[MAP_R_TO_R + k];
    GLfloat x = sgl_clamp01(v[k]);
    if (c->pixel_map[MAP_R_TO_R + k] && n > 0)
      v[k] = c->pixel_map[MAP_R_TO_R + k][(int)(x * (GLfloat)(n - 1) + 0.5f)];
    else
      v[k] = 0.0f;
  }
}

/* Unpacks an image of w x h pixels in format and type into out, 4
 * floats (R, G, B, A) for each pixel, rows bottom first as in the
 * image. The pixel transfer does not apply. The values of GL_FLOAT are
 * not clamped. Color index images become colors through the index maps.
 * Gives 0 for an invalid format or type. */
int sgl_unpack_rgbaf(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type,
                     const void *pixels, GLfloat *out) {
  int comps = sgl_format_components(format), size = type_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  const packed_type *pk = packed_of(type);
  size_t rb;
  if (sgl_integer_format(format)) return 0;
  if (type == GL_UNSIGNED_INT_10F_11F_11F_REV || type == GL_UNSIGNED_INT_5_9_9_9_REV) {
    /* The packed float types of OpenGL 3.0: one word for each RGB pixel. */
    if (format != GL_RGB) return 0;
    rb = row_bytes(ps, w, 1, 4);
    base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * 4;
    for (y = 0; y < h; y++)
      for (x = 0; x < w; x++) {
        GLfloat *v = out + ((size_t)y * w + x) * 4;
        uint32_t e = read_u32(base + (size_t)y * rb + (size_t)x * 4, ps->swap_bytes);
        if (type == GL_UNSIGNED_INT_5_9_9_9_REV)
          sgl_rgb9e5_unpack(e, v);
        else
          sgl_r11g11b10_unpack(e, v);
        v[3] = 1.0f;
      }
    return 1;
  }
  if (format == GL_COLOR_INDEX) {
    int32_t *idx = (int32_t *)malloc((size_t)w * h * sizeof(int32_t) + 1);
    size_t i, n = (size_t)w * h;
    if (!idx || !sgl_ctx || !unpack_indices(ps, w, h, type, pixels, idx)) {
      free(idx);
      return 0;
    }
    for (i = 0; i < n; i++) {
      int32_t k = shift_index(sgl_ctx, idx[i], 0, 0);
      out[i * 4] = map_entry(sgl_ctx, MAP_I_TO_R, k);
      out[i * 4 + 1] = map_entry(sgl_ctx, MAP_I_TO_G, k);
      out[i * 4 + 2] = map_entry(sgl_ctx, MAP_I_TO_B, k);
      out[i * 4 + 3] = map_entry(sgl_ctx, MAP_I_TO_A, k);
    }
    free(idx);
    return 1;
  }
  if (pk) {
    if (!packed_format_ok(pk, format)) return 0;
    comps = 1;
    size = pk->bytes;
  }
  if (comps == 0 || size <= 0 || format == GL_STENCIL_INDEX || format == GL_DEPTH_COMPONENT) return 0;
  rb = row_bytes(ps, w, comps, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * comps * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      GLfloat *v = out + ((size_t)y * w + x) * 4;
      int i0 = x * comps, swap = ps->swap_bytes;
      v[0] = v[1] = v[2] = 0.0f;
      v[3] = 1.0f;
      if (pk) {
        packed_unpack(pk, packed_read(pk, row, x, swap), v);
      } else {
        switch (format) {
          case GL_ABGR_EXT:
            v[3] = element(row, i0, type, swap);
            v[2] = element(row, i0 + 1, type, swap);
            v[1] = element(row, i0 + 2, type, swap);
            v[0] = element(row, i0 + 3, type, swap);
            break;
          case GL_RGBA:
          case GL_BGRA_EXT:
            v[3] = element(row, i0 + 3, type, swap);
            /* fall through */
          case GL_RGB:
          case GL_BGR_EXT:
            v[0] = element(row, i0, type, swap);
            v[1] = element(row, i0 + 1, type, swap);
            v[2] = element(row, i0 + 2, type, swap);
            break;
          case GL_LUMINANCE_ALPHA:
            v[0] = v[1] = v[2] = element(row, i0, type, swap);
            v[3] = element(row, i0 + 1, type, swap);
            break;
          case GL_RG:
            v[0] = element(row, i0, type, swap);
            v[1] = element(row, i0 + 1, type, swap);
            break;
          case GL_ALPHA: v[3] = element(row, i0, type, swap); break;
          case GL_RED: v[0] = element(row, i0, type, swap); break;
          case GL_GREEN: v[1] = element(row, i0, type, swap); break;
          case GL_BLUE: v[2] = element(row, i0, type, swap); break;
          default: v[0] = v[1] = v[2] = element(row, i0, type, swap); break;
        }
      }
      if (format == GL_BGRA_EXT || format == GL_BGR_EXT) {
        GLfloat t = v[0];
        v[0] = v[2];
        v[2] = t;
      }
    }
  }
  return 1;
}

/* Unpacks an image of w x h pixels in an integer format (such as
 * GL_RGBA_INTEGER) and type into out: 4 integers (R, G, B, A) for each
 * pixel, rows bottom first, with no change of the values. An unsigned
 * type keeps its bits (GL_UNSIGNED_INT values above 2^31 - 1 read as
 * negative). A missing component is 0, and a missing alpha is 1. Gives
 * 0 for an invalid format or type. */
int sgl_unpack_rgbai(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type, const void *pixels,
                     int32_t *out) {
  GLenum plain = sgl_integer_format(format);
  int comps = sgl_format_components(format), size = type_size(type), x, y, k;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  if (!plain || size <= 0 || type == GL_FLOAT || type == GL_HALF_FLOAT) return 0;
  rb = row_bytes(ps, w, comps, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * comps * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      int32_t e[4] = {0, 0, 0, 1}, *v = out + ((size_t)y * w + x) * 4;
      for (k = 0; k < comps; k++) {
        const uint8_t *p = row + ((size_t)x * comps + k) * size;
        uint16_t s;
        switch (type) {
          case GL_BYTE: e[k] = (int8_t)*p; break;
          case GL_UNSIGNED_BYTE: e[k] = *p; break;
          case GL_SHORT: case GL_UNSIGNED_SHORT:
            memcpy(&s, p, 2);
            if (ps->swap_bytes) s = (uint16_t)((s >> 8) | (s << 8));
            e[k] = type == GL_SHORT ? (int32_t)(int16_t)s : (int32_t)s;
            break;
          default: e[k] = (int32_t)read_u32(p, ps->swap_bytes); break;
        }
      }
      v[0] = v[1] = v[2] = 0;
      v[3] = 1;
      switch (plain) {
        case GL_RED: v[0] = e[0]; break;
        case GL_GREEN: v[1] = e[0]; break;
        case GL_BLUE: v[2] = e[0]; break;
        case GL_RG: v[0] = e[0]; v[1] = e[1]; break;
        case GL_BGR_EXT: case GL_BGRA_EXT:
          v[0] = e[2]; v[1] = e[1]; v[2] = e[0];
          if (comps == 4) v[3] = e[3];
          break;
        default:
          v[0] = e[0]; v[1] = e[1]; v[2] = e[2];
          if (comps == 4) v[3] = e[3];
          break;
      }
    }
  }
  return 1;
}

/* Packs w x h pixels of 4 integers (R, G, B, A) from src into dst, in
 * an integer format (such as GL_RGBA_INTEGER) and type, with the pack
 * store of c. A value that does not fit in the type is clamped. Gives
 * 0, or the error. */
GLenum sgl_pack_rgbai(sgl_context *c, int w, int h, const int32_t *src, GLenum format, GLenum type, void *dst) {
  const sgl_pixelstore *ps = &c->c.pack;
  GLenum plain = sgl_integer_format(format);
  int comps = sgl_format_components(format), size = type_size(type), x, y, k;
  uint8_t *base = (uint8_t *)dst;
  size_t rb;
  if (!plain) return GL_INVALID_OPERATION;
  if (size <= 0 || type == GL_FLOAT || type == GL_HALF_FLOAT) return GL_INVALID_ENUM;
  rb = row_bytes(ps, w, comps, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * comps * size;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      const int32_t *v = src + ((size_t)y * w + x) * 4;
      int32_t e[4];
      switch (plain) {
        case GL_RED: e[0] = v[0]; break;
        case GL_GREEN: e[0] = v[1]; break;
        case GL_BLUE: e[0] = v[2]; break;
        case GL_BGR_EXT: case GL_BGRA_EXT: e[0] = v[2]; e[1] = v[1]; e[2] = v[0]; e[3] = v[3]; break;
        default: memcpy(e, v, sizeof e); break;
      }
      for (k = 0; k < comps; k++) {
        uint8_t *p = base + (size_t)y * rb + ((size_t)x * comps + k) * size;
        int64_t i = e[k];
        switch (type) {
          case GL_BYTE: *p = (uint8_t)(int8_t)(i < -128 ? -128 : i > 127 ? 127 : i); break;
          case GL_UNSIGNED_BYTE: *p = (uint8_t)(i < 0 ? 0 : i > 255 ? 255 : i); break;
          case GL_SHORT: {
            int16_t s = (int16_t)(i < -32768 ? -32768 : i > 32767 ? 32767 : i);
            memcpy(p, &s, 2);
            break;
          }
          case GL_UNSIGNED_SHORT: {
            uint16_t s = (uint16_t)(i < 0 ? 0 : i > 65535 ? 65535 : i);
            memcpy(p, &s, 2);
            break;
          }
          default: memcpy(p, &e[k], 4); break;
        }
      }
    }
  return 0;
}

/* Packs w x h pixels of 4 floats from src into dst in the format GL_RGB
 * and a packed float type (GL_UNSIGNED_INT_10F_11F_11F_REV or
 * GL_UNSIGNED_INT_5_9_9_9_REV), with the pack store of c. Gives 0, or
 * the error. */
GLenum sgl_pack_packed_float(sgl_context *c, int w, int h, const GLfloat *src, GLenum format, GLenum type,
                             void *dst) {
  const sgl_pixelstore *ps = &c->c.pack;
  uint8_t *base = (uint8_t *)dst;
  size_t rb = row_bytes(ps, w, 1, 4);
  int x, y;
  if (format != GL_RGB) return GL_INVALID_OPERATION;
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * 4;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      const GLfloat *v = src + ((size_t)y * w + x) * 4;
      uint32_t e = type == GL_UNSIGNED_INT_5_9_9_9_REV ? sgl_rgb9e5_pack(v) : sgl_r11g11b10_pack(v);
      memcpy(base + (size_t)y * rb + (size_t)x * 4, &e, 4);
    }
  return 0;
}

/* Gives the value of a small float with no sign (the packed float
 * formats): 5 exponent bits above mbits fraction bits. */
static GLfloat small_float(uint32_t bits, int mbits) {
  uint32_t e = bits >> mbits, m = bits & ((1u << mbits) - 1u);
  GLfloat f = (GLfloat)m / (GLfloat)(1u << mbits);
  if (e == 0) return f * (1.0f / 16384.0f);
  if (e == 31) return m ? 0.0f : 3.4e38f; /* a NaN becomes 0; infinity stays large */
  return ldexpf(1.0f + f, (int)e - 15);
}

/* Gives the small float with no sign (5 exponent bits above mbits
 * fraction bits) nearest to v. A negative value or a NaN becomes 0, and
 * a value too large becomes the largest one. */
static uint32_t to_small_float(GLfloat v, int mbits) {
  uint32_t one = 1u << mbits, largest = (30u << mbits) | (one - 1u), m;
  int e;
  GLfloat f;
  if (!(v > 0.0f)) return 0;
  f = frexpf(v, &e); /* v = f * 2^e, f in [0.5, 1) */
  e += 14;           /* the biased exponent of the form (1 + m / one) * 2^(e - 15) */
  if (e <= 0) {
    /* A denormal (m / one * 2^-14). A carry to one gives the smallest
     * normal number, which has the same bits. */
    m = (uint32_t)(v * 16384.0f * (GLfloat)one + 0.5f);
    return m;
  }
  m = (uint32_t)((f * 2.0f - 1.0f) * (GLfloat)one + 0.5f);
  if (m == one) {
    m = 0;
    e++;
  }
  if (e >= 31) return largest;
  return ((uint32_t)e << mbits) | m;
}

/* Unpacks a pixel of GL_UNSIGNED_INT_10F_11F_11F_REV (GL_R11F_G11F_B10F):
 * red in the low 11 bits, then green (11 bits) and blue (10 bits). */
void sgl_r11g11b10_unpack(uint32_t e, GLfloat v[3]) {
  v[0] = small_float(e & 0x7FFu, 6);
  v[1] = small_float((e >> 11) & 0x7FFu, 6);
  v[2] = small_float(e >> 22, 5);
}

/* Packs red, green and blue as GL_UNSIGNED_INT_10F_11F_11F_REV. */
uint32_t sgl_r11g11b10_pack(const GLfloat v[3]) {
  return to_small_float(v[0], 6) | (to_small_float(v[1], 6) << 11) | (to_small_float(v[2], 5) << 22);
}

/* Unpacks a pixel of GL_UNSIGNED_INT_5_9_9_9_REV (GL_RGB9_E5): three
 * 9-bit fractions with one 5-bit exponent in the high bits. */
void sgl_rgb9e5_unpack(uint32_t e, GLfloat v[3]) {
  GLfloat scale = ldexpf(1.0f, (int)(e >> 27) - 24);
  v[0] = (GLfloat)(e & 511u) * scale;
  v[1] = (GLfloat)((e >> 9) & 511u) * scale;
  v[2] = (GLfloat)((e >> 18) & 511u) * scale;
}

/* Packs red, green and blue as GL_UNSIGNED_INT_5_9_9_9_REV, by the
 * method of GL_EXT_texture_shared_exponent. */
uint32_t sgl_rgb9e5_pack(const GLfloat v[3]) {
  const GLfloat most = 65408.0f; /* (511 / 512) * 2^16 */
  GLfloat c[3], top, denom;
  int k, e;
  uint32_t m[3];
  for (k = 0; k < 3; k++) c[k] = v[k] > 0.0f ? (v[k] < most ? v[k] : most) : 0.0f;
  top = c[0] > c[1] ? c[0] : c[1];
  if (c[2] > top) top = c[2];
  /* The shared exponent: floor(log2(top)) + 1, not less than -15. */
  frexpf(top, &e);
  if (top == 0.0f || e < -15) e = -15;
  e += 15;
  denom = ldexpf(1.0f, e - 24);
  if ((uint32_t)(top / denom + 0.5f) == 512u) {
    e++;
    denom *= 2.0f;
  }
  for (k = 0; k < 3; k++) m[k] = (uint32_t)(c[k] / denom + 0.5f);
  return m[0] | (m[1] << 9) | (m[2] << 18) | ((uint32_t)e << 27);
}

/* Applies the first stage of the pixel transfer to n colors: the scale
 * and bias, and the color maps with GL_MAP_COLOR. */
void sgl_transfer_rgba(sgl_context *c, GLfloat *v, size_t n) {
  const sgl_attrib *a = &c->a;
  size_t i;
  if (!transfer_on(c) && !a->map_color) return;
  for (i = 0; i < n; i++, v += 4) {
    v[0] = v[0] * a->red_scale + a->red_bias;
    v[1] = v[1] * a->green_scale + a->green_bias;
    v[2] = v[2] * a->blue_scale + a->blue_bias;
    v[3] = v[3] * a->alpha_scale + a->alpha_bias;
    if (a->map_color) map_rgba(c, v);
  }
}

/* Changes n RGBA floats to RGBA bytes, with clamping. */
void sgl_rgbaf_to_bytes(const GLfloat *v, size_t n, uint8_t *out) {
  size_t i;
  for (i = 0; i < n * 4; i++) out[i] = to_byte(v[i]);
}

int sgl_pixel_raw, sgl_pixel_reduce;

/* Unpacks an image through the full pixel transfer, with the stages of
 * the imaging subset, into RGBA bytes. The size of the image does not
 * change, unless sgl_pixel_reduce is 1: then the image in out has the
 * size that sgl_imaging_reduced_size gives. Gives 0 for an invalid
 * format or type, or when there is no memory. */
static int unpack_imaging(sgl_context *c, const sgl_pixelstore *ps, int w, int h, GLenum format,
                          GLenum type, const void *pixels, uint8_t *out) {
  size_t n = (size_t)w * h;
  GLfloat *f = (GLfloat *)malloc(n * 16 + 16);
  int ok;
  if (!f) return 0;
  ok = sgl_unpack_rgbaf(ps, w, h, format, type, pixels, f);
  if (ok) {
    if (format != GL_COLOR_INDEX) sgl_transfer_rgba(c, f, n);
    if (sgl_pixel_reduce) {
      int rw = w, rh = h, ew = w, eh = h;
      sgl_imaging_reduced_size(c, sgl_pixel_dims, &ew, &eh);
      /* A histogram or minmax sink does not stop a texture image. */
      sgl_imaging_apply(c, &f, &rw, &rh, sgl_pixel_dims);
      if (rw != ew || rh != eh) {
        free(f);
        return 0;
      }
      n = (size_t)rw * rh;
    } else {
      sgl_imaging_keep_size(c, f, w, h);
    }
    sgl_rgbaf_to_bytes(f, n, out);
  }
  free(f);
  return ok;
}

/* Unpacks an image of w x h pixels in format and type into out, 4 bytes
 * (R, G, B, A) for each pixel, rows bottom first as in the image. The
 * pixel transfer scale and bias apply. Gives 0 for an invalid format or
 * type. Color index images give the index in R, G and B. */
int sgl_unpack_rgba8(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type,
                     const void *pixels, uint8_t *out) {
  int comps = sgl_format_components(format), size = type_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  int transfer = sgl_ctx && !sgl_pixel_raw && (transfer_on(sgl_ctx) || sgl_ctx->a.map_color) &&
                 format != GL_COLOR_INDEX;
  /* Integer pixels go only into an integer texture (sgl_unpack_rgbai). */
  if (sgl_integer_format(format)) return 0;
  if (sgl_ctx && !sgl_pixel_raw && sgl_imaging_on(sgl_ctx)) return unpack_imaging(sgl_ctx, ps, w, h, format, type, pixels, out);
  if (format == GL_COLOR_INDEX) {
    /* Color indices become colors through the pixel maps. */
    int32_t *idx = (int32_t *)malloc((size_t)w * h * sizeof(int32_t) + 1);
    size_t i, n = (size_t)w * h;
    if (!idx || !sgl_ctx || !unpack_indices(ps, w, h, type, pixels, idx)) {
      free(idx);
      return 0;
    }
    for (i = 0; i < n; i++) index_to_rgba(sgl_ctx, shift_index(sgl_ctx, idx[i], 0, 0), out + i * 4);
    free(idx);
    return 1;
  }
  {
    const packed_type *pk = packed_of(type);
    if (pk) {
      if (!packed_format_ok(pk, format)) return 0;
      comps = 1;
      size = pk->bytes;
    }
  }
  if (comps == 0 || size <= 0) return 0;
  rb = row_bytes(ps, w, comps, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * comps * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    uint8_t *o = out + (size_t)y * w * 4;
    const packed_type *pk = packed_of(type);
    if (type == GL_UNSIGNED_BYTE && !transfer) {
      /* The common case, without floats. */
      for (x = 0; x < w; x++, row += comps, o += 4) {
        switch (format) {
          case GL_RGBA: o[0] = row[0]; o[1] = row[1]; o[2] = row[2]; o[3] = row[3]; break;
          case GL_RGB: o[0] = row[0]; o[1] = row[1]; o[2] = row[2]; o[3] = 255; break;
          case GL_BGRA_EXT: o[0] = row[2]; o[1] = row[1]; o[2] = row[0]; o[3] = row[3]; break;
          case GL_BGR_EXT: o[0] = row[2]; o[1] = row[1]; o[2] = row[0]; o[3] = 255; break;
          case GL_ABGR_EXT: o[0] = row[3]; o[1] = row[2]; o[2] = row[1]; o[3] = row[0]; break;
          case GL_LUMINANCE: case GL_COLOR_INDEX:
            o[0] = o[1] = o[2] = row[0]; o[3] = 255; break;
          case GL_LUMINANCE_ALPHA: o[0] = o[1] = o[2] = row[0]; o[3] = row[1]; break;
          case GL_RG: o[0] = row[0]; o[1] = row[1]; o[2] = 0; o[3] = 255; break;
          case GL_ALPHA: o[0] = o[1] = o[2] = 0; o[3] = row[0]; break;
          case GL_RED: o[0] = row[0]; o[1] = o[2] = 0; o[3] = 255; break;
          case GL_GREEN: o[1] = row[0]; o[0] = o[2] = 0; o[3] = 255; break;
          case GL_BLUE: o[2] = row[0]; o[0] = o[1] = 0; o[3] = 255; break;
          default: o[0] = o[1] = o[2] = row[0]; o[3] = 255; break;
        }
      }
      continue;
    }
    for (x = 0; x < w; x++, o += 4) {
      GLfloat v[4] = {0.0f, 0.0f, 0.0f, 1.0f};
      int i0 = x * comps, swap = ps->swap_bytes;
      if (pk) packed_unpack(pk, packed_read(pk, row, x, swap), v);
      else switch (format) {
        case GL_ABGR_EXT:
          v[3] = element(row, i0, type, swap);
          v[2] = element(row, i0 + 1, type, swap);
          v[1] = element(row, i0 + 2, type, swap);
          v[0] = element(row, i0 + 3, type, swap);
          break;
        case GL_RGBA:
        case GL_BGRA_EXT:
          v[0] = element(row, i0, type, swap);
          v[1] = element(row, i0 + 1, type, swap);
          v[2] = element(row, i0 + 2, type, swap);
          v[3] = element(row, i0 + 3, type, swap);
          break;
        case GL_RGB:
        case GL_BGR_EXT:
          v[0] = element(row, i0, type, swap);
          v[1] = element(row, i0 + 1, type, swap);
          v[2] = element(row, i0 + 2, type, swap);
          break;
        case GL_LUMINANCE_ALPHA:
          v[0] = v[1] = v[2] = element(row, i0, type, swap);
          v[3] = element(row, i0 + 1, type, swap);
          break;
        case GL_RG:
          v[0] = element(row, i0, type, swap);
          v[1] = element(row, i0 + 1, type, swap);
          break;
        case GL_ALPHA: v[3] = element(row, i0, type, swap); break;
        case GL_RED: v[0] = element(row, i0, type, swap); break;
        case GL_GREEN: v[1] = element(row, i0, type, swap); break;
        case GL_BLUE: v[2] = element(row, i0, type, swap); break;
        default: v[0] = v[1] = v[2] = element(row, i0, type, swap); break;
      }
      if (format == GL_BGRA_EXT || format == GL_BGR_EXT) {
        GLfloat t = v[0];
        v[0] = v[2];
        v[2] = t;
      }
      if (transfer) {
        const sgl_attrib *a = &sgl_ctx->a;
        v[0] = v[0] * a->red_scale + a->red_bias;
        v[1] = v[1] * a->green_scale + a->green_bias;
        v[2] = v[2] * a->blue_scale + a->blue_bias;
        v[3] = v[3] * a->alpha_scale + a->alpha_bias;
        if (a->map_color) map_rgba(sgl_ctx, v);
      }
      o[0] = to_byte(v[0]);
      o[1] = to_byte(v[1]);
      o[2] = to_byte(v[2]);
      o[3] = to_byte(v[3]);
    }
  }
  return 1;
}

/* Changes a color index to RGBA bytes through the index maps (see the
 * declaration above). */
static void index_to_rgba(const sgl_context *c, int32_t i, uint8_t *o) {
  o[0] = to_byte(map_entry(c, MAP_I_TO_R, i));
  o[1] = to_byte(map_entry(c, MAP_I_TO_G, i));
  o[2] = to_byte(map_entry(c, MAP_I_TO_B, i));
  o[3] = to_byte(map_entry(c, MAP_I_TO_A, i));
}

/* Packs w x h indices (rows bottom first) into dst in type with the pack
 * store of the context. */
static void pack_indices(sgl_context *c, int w, int h, const int32_t *src, GLenum type, void *dst) {
  const sgl_pixelstore *ps = &c->c.pack;
  int size = type_size(type), x, y;
  size_t rb;
  uint8_t *base = (uint8_t *)dst;
  if (size < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  rb = row_bytes(ps, w, 1, size);
  for (y = 0; y < h; y++) {
    uint8_t *row = base + (size_t)(y + ps->skip_rows) * rb;
    for (x = 0; x < w; x++) {
      int32_t v = src[(size_t)y * w + x];
      if (size == 0) {
        int bit = x + ps->skip_pixels;
        uint8_t m = (uint8_t)(ps->lsb_first ? 1u << (bit & 7) : 0x80u >> (bit & 7));
        if (v & 1)
          row[bit >> 3] |= m;
        else
          row[bit >> 3] &= (uint8_t)~m;
        continue;
      }
      {
        uint8_t *e = row + ((size_t)ps->skip_pixels + (size_t)x) * size;
        switch (type) {
          case GL_UNSIGNED_BYTE: case GL_BYTE: *e = (uint8_t)v; break;
          case GL_UNSIGNED_SHORT: case GL_SHORT: {
            uint16_t u = (uint16_t)v;
            memcpy(e, &u, 2);
            break;
          }
          case GL_FLOAT: {
            GLfloat f = (GLfloat)v;
            memcpy(e, &f, 4);
            break;
          }
          default: memcpy(e, &v, 4); break;
        }
      }
    }
  }
}

/* Unpacks an image of color indices (format GL_COLOR_INDEX) into out,
 * one byte for each pixel (the low 8 bits of the index). */
void sgl_unpack_index(const sgl_pixelstore *ps, int w, int h, GLenum type, const void *pixels,
                      uint8_t *out) {
  int size = type_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  if (size < 0) return;
  rb = row_bytes(ps, w, 1, size);
  if (size == 0) {
    for (y = 0; y < h; y++) {
      const uint8_t *row = base + (size_t)(y + ps->skip_rows) * rb;
      for (x = 0; x < w; x++) {
        int bit = x + ps->skip_pixels;
        uint8_t byte = row[bit >> 3];
        int b = ps->lsb_first ? (byte >> (bit & 7)) & 1 : (byte >> (7 - (bit & 7))) & 1;
        out[(size_t)y * w + x] = (uint8_t)b;
      }
    }
    return;
  }
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      uint32_t v = 0;
      switch (size) {
        case 1: v = row[x]; break;
        case 2: {
          uint16_t s;
          memcpy(&s, row + x * 2, 2);
          v = s;
          break;
        }
        default:
          if (type == GL_FLOAT) {
            GLfloat f;
            memcpy(&f, row + x * 4, 4);
            v = (uint32_t)(f < 0.0f ? 0.0f : f);
          } else {
            memcpy(&v, row + x * 4, 4);
          }
          break;
      }
      out[(size_t)y * w + x] = (uint8_t)v;
    }
  }
}

/* Packs w x h pixels of 0xAARRGGBB (rows bottom first) into dst in
 * format and type with the pack store of the context. */
static void pack_any(sgl_context *c, int w, int h, const uint32_t *src, const GLfloat *fsrc,
                     GLenum format, GLenum type, void *dst) {
  const sgl_pixelstore *ps = &c->c.pack;
  int comps = sgl_format_components(format), size = type_size(type), x, y, k;
  const packed_type *pk = packed_of(type);
  size_t rb;
  uint8_t *base = (uint8_t *)dst;
  if (pk) {
    if (!packed_format_ok(pk, format)) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
    comps = 1;
    size = pk->bytes;
  }
  if (comps == 0 || size <= 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  rb = row_bytes(ps, w, comps, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * comps * size;
  for (y = 0; y < h; y++) {
    uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      GLfloat v[4], out[4];
      int n = 0;
      if (fsrc) {
        const GLfloat *f = fsrc + ((size_t)y * w + x) * 4;
        v[0] = f[0];
        v[1] = f[1];
        v[2] = f[2];
        v[3] = f[3];
      } else {
        uint32_t p = src[(size_t)y * w + x];
        v[0] = ((p >> 16) & 0xFF) / 255.0f;
        v[1] = ((p >> 8) & 0xFF) / 255.0f;
        v[2] = (p & 0xFF) / 255.0f;
        v[3] = (p >> 24) / 255.0f;
      }
      switch (format) {
        case GL_RGBA: out[0] = v[0]; out[1] = v[1]; out[2] = v[2]; out[3] = v[3]; n = 4; break;
        case GL_BGRA_EXT: out[0] = v[2]; out[1] = v[1]; out[2] = v[0]; out[3] = v[3]; n = 4; break;
        case GL_RGB: out[0] = v[0]; out[1] = v[1]; out[2] = v[2]; n = 3; break;
        case GL_BGR_EXT: out[0] = v[2]; out[1] = v[1]; out[2] = v[0]; n = 3; break;
        case GL_ABGR_EXT: out[0] = v[3]; out[1] = v[2]; out[2] = v[1]; out[3] = v[0]; n = 4; break;
        case GL_RED: out[0] = v[0]; n = 1; break;
        case GL_GREEN: out[0] = v[1]; n = 1; break;
        case GL_BLUE: out[0] = v[2]; n = 1; break;
        case GL_ALPHA: out[0] = v[3]; n = 1; break;
        case GL_LUMINANCE: out[0] = sgl_clamp01(v[0] + v[1] + v[2]); n = 1; break;
        case GL_LUMINANCE_ALPHA: out[0] = sgl_clamp01(v[0] + v[1] + v[2]); out[1] = v[3]; n = 2; break;
        case GL_RG: out[0] = v[0]; out[1] = v[1]; n = 2; break;
        default: out[0] = v[0]; n = 1; break;
      }
      if (pk) {
        packed_write(pk, row, x, packed_pack(pk, out));
        continue;
      }
      for (k = 0; k < n; k++) {
        uint8_t *e = row + ((size_t)x * comps + k) * size;
        switch (type) {
          case GL_UNSIGNED_BYTE: *e = to_byte(out[k]); break;
          case GL_BYTE: *e = (uint8_t)(int8_t)(clamp11(out[k]) * 127.0f); break;
          case GL_UNSIGNED_SHORT: {
            uint16_t s = (uint16_t)(sgl_clamp01(out[k]) * 65535.0f + 0.5f);
            memcpy(e, &s, 2);
            break;
          }
          case GL_SHORT: {
            int16_t s = (int16_t)(clamp11(out[k]) * 32767.0f);
            memcpy(e, &s, 2);
            break;
          }
          case GL_HALF_FLOAT: {
            uint16_t s = sgl_float_to_half(out[k]);
            memcpy(e, &s, 2);
            break;
          }
          case GL_UNSIGNED_INT: {
            uint32_t u = (uint32_t)(sgl_clamp01(out[k]) * 4294967295.0);
            memcpy(e, &u, 4);
            break;
          }
          case GL_INT: {
            int32_t i = (int32_t)(clamp11(out[k]) * 2147483647.0);
            memcpy(e, &i, 4);
            break;
          }
          default:
            memcpy(e, &out[k], 4);
            break;
        }
      }
    }
  }
}

/* Packs w x h pixels of 0xAARRGGBB (rows bottom first) into dst in
 * format and type with the pack store of the context. */
static void pack_rgba(sgl_context *c, int w, int h, const uint32_t *src, GLenum format,
                      GLenum type, void *dst) {
  pack_any(c, w, h, src, NULL, format, type, dst);
}

/* Packs a texture image of w x h texels into dst (glGetTexImage). */
void sgl_pack_texels(sgl_context *c, int w, int h, const uint32_t *texels, GLenum format,
                     GLenum type, void *dst) {
  pack_rgba(c, w, h, texels, format, type, dst);
}

/* Packs w x h pixels of RGBA floats (rows bottom first) into dst in
 * format and type with the pack store of the context. The values of
 * GL_FLOAT are not clamped. */
void sgl_pack_rgbaf(sgl_context *c, int w, int h, const GLfloat *src, GLenum format, GLenum type,
                    void *dst) {
  pack_any(c, w, h, NULL, src, format, type, dst);
}

/* Gives the current context, or NULL (with GL_INVALID_OPERATION) between
 * glBegin and glEnd. The work of the back end is then finished, so that
 * the pixel operation can use the buffers. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  sgl_be_wait(c);
  return c;
}

/* Sets a value of a pixel store. */
static void store(sgl_pixelstore *ps, GLenum pname, GLint v) {
  switch (pname) {
    case GL_PACK_SWAP_BYTES: case GL_UNPACK_SWAP_BYTES: ps->swap_bytes = v != 0; break;
    case GL_PACK_LSB_FIRST: case GL_UNPACK_LSB_FIRST: ps->lsb_first = v != 0; break;
    case GL_PACK_ROW_LENGTH: case GL_UNPACK_ROW_LENGTH: ps->row_length = v; break;
    case GL_PACK_SKIP_ROWS: case GL_UNPACK_SKIP_ROWS: ps->skip_rows = v; break;
    case GL_PACK_SKIP_PIXELS: case GL_UNPACK_SKIP_PIXELS: ps->skip_pixels = v; break;
    case GL_PACK_IMAGE_HEIGHT: case GL_UNPACK_IMAGE_HEIGHT:
    case GL_PACK_SKIP_IMAGES: case GL_UNPACK_SKIP_IMAGES:
      if (v < 0) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      if (pname == GL_PACK_IMAGE_HEIGHT || pname == GL_UNPACK_IMAGE_HEIGHT)
        ps->image_height = v;
      else
        ps->skip_images = v;
      break;
    case GL_PACK_ALIGNMENT:
    case GL_UNPACK_ALIGNMENT:
      if (v != 1 && v != 2 && v != 4 && v != 8) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      ps->alignment = v;
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glPixelStorei: sets a value of the pack or unpack store. */
void APIENTRY sgl_PixelStorei(GLenum pname, GLint param) {
  sgl_context *c = outside();
  if (!c) return;
  switch (pname) {
    case GL_PACK_SWAP_BYTES: case GL_PACK_LSB_FIRST: case GL_PACK_ROW_LENGTH:
    case GL_PACK_SKIP_ROWS: case GL_PACK_SKIP_PIXELS: case GL_PACK_ALIGNMENT:
      store(&c->c.pack, pname, param);
      break;
    default:
      store(&c->c.unpack, pname, param);
      break;
  }
}

/* glPixelStoref: as glPixelStorei. */
void APIENTRY sgl_PixelStoref(GLenum pname, GLfloat param) {
  sgl_PixelStorei(pname, (GLint)(param + (param < 0 ? -0.5f : 0.5f)));
}

/* glPixelTransferf: sets a scale or bias of the pixel transfer. */
void APIENTRY sgl_PixelTransferf(GLenum pname, GLfloat v) {
  sgl_attrib *a = &sgl_ctx->a;
  switch (pname) {
    case GL_RED_SCALE: a->red_scale = v; break;
    case GL_RED_BIAS: a->red_bias = v; break;
    case GL_GREEN_SCALE: a->green_scale = v; break;
    case GL_GREEN_BIAS: a->green_bias = v; break;
    case GL_BLUE_SCALE: a->blue_scale = v; break;
    case GL_BLUE_BIAS: a->blue_bias = v; break;
    case GL_ALPHA_SCALE: a->alpha_scale = v; break;
    case GL_ALPHA_BIAS: a->alpha_bias = v; break;
    case GL_DEPTH_SCALE: a->depth_scale = v; break;
    case GL_DEPTH_BIAS: a->depth_bias = v; break;
    case GL_MAP_COLOR: a->map_color = v != 0.0f; break;
    case GL_MAP_STENCIL: a->map_stencil = v != 0.0f; break;
    case GL_INDEX_SHIFT: a->index_shift = (GLint)v; break;
    case GL_INDEX_OFFSET: a->index_offset = (GLint)v; break;
    default:
      /* The imaging subset: the scale and bias after the convolution and
       * after the color matrix. */
      if (pname >= GL_POST_CONVOLUTION_RED_SCALE && pname <= GL_POST_CONVOLUTION_ALPHA_SCALE)
        a->post_conv_scale[pname - GL_POST_CONVOLUTION_RED_SCALE] = v;
      else if (pname >= GL_POST_CONVOLUTION_RED_BIAS && pname <= GL_POST_CONVOLUTION_ALPHA_BIAS)
        a->post_conv_bias[pname - GL_POST_CONVOLUTION_RED_BIAS] = v;
      else if (pname >= GL_POST_COLOR_MATRIX_RED_SCALE && pname <= GL_POST_COLOR_MATRIX_ALPHA_SCALE)
        a->post_cm_scale[pname - GL_POST_COLOR_MATRIX_RED_SCALE] = v;
      else if (pname >= GL_POST_COLOR_MATRIX_RED_BIAS && pname <= GL_POST_COLOR_MATRIX_ALPHA_BIAS)
        a->post_cm_bias[pname - GL_POST_COLOR_MATRIX_RED_BIAS] = v;
      else
        sgl_error(GL_INVALID_ENUM);
      break;
  }
}

/* glPixelZoom: sets the zoom of glDrawPixels and glCopyPixels. */
void APIENTRY sgl_PixelZoom(GLfloat x, GLfloat y) {
  sgl_ctx->a.zoom_x = x;
  sgl_ctx->a.zoom_y = y;
}

/* Gives the slot of a pixel map, or -1. */
static int map_slot(GLenum map) {
  if (map >= GL_PIXEL_MAP_I_TO_I && map <= GL_PIXEL_MAP_A_TO_A) return (int)(map - GL_PIXEL_MAP_I_TO_I);
  return -1;
}

/* glPixelMapfv: sets a pixel map. The size of a map must be a power of
 * two. */
void APIENTRY sgl_PixelMapfv(GLenum map, GLsizei n, const GLfloat *values) {
  sgl_context *c = sgl_ctx;
  int i = map_slot(map);
  GLfloat *p;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (n < 1 || n > 256 || (i <= MAP_I_TO_A && (n & (n - 1)))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!sgl_pbo_unpack(c, (const void **)&values, (size_t)n * sizeof(GLfloat))) return;
  p = (GLfloat *)malloc((size_t)n * sizeof(GLfloat));
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  memcpy(p, values, (size_t)n * sizeof(GLfloat));
  free(c->pixel_map[i]);
  c->pixel_map[i] = p;
  c->pixel_map_size[i] = n;
}

/* Calls glPixelMapfv through the current table with floats in client
 * memory: the pixel unpack buffer is not used for them. */
static void map_floats(GLenum map, GLsizei n, const GLfloat *f) {
  sgl_context *c = sgl_ctx;
  sgl_buffer *keep = c->c.unpack_buffer;
  c->c.unpack_buffer = NULL;
  SGL_DISPATCH->PixelMapfv(map, n, f);
  c->c.unpack_buffer = keep;
}

/* glPixelMapuiv: as glPixelMapfv, with values that map to [0, 1] (or
 * indices for the index maps). */
void APIENTRY sgl_PixelMapuiv(GLenum map, GLsizei n, const GLuint *values) {
  GLfloat f[256];
  int i, index = map == GL_PIXEL_MAP_I_TO_I || map == GL_PIXEL_MAP_S_TO_S;
  if (n < 1 || n > 256) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!sgl_pbo_unpack(sgl_ctx, (const void **)&values, (size_t)n * sizeof(GLuint))) return;
  for (i = 0; i < n; i++) f[i] = index ? (GLfloat)values[i] : (GLfloat)values[i] / 4294967295.0f;
  map_floats(map, n, f);
}

/* glPixelMapusv: as glPixelMapuiv, with 16-bit values. */
void APIENTRY sgl_PixelMapusv(GLenum map, GLsizei n, const GLushort *values) {
  GLfloat f[256];
  int i, index = map == GL_PIXEL_MAP_I_TO_I || map == GL_PIXEL_MAP_S_TO_S;
  if (n < 1 || n > 256) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!sgl_pbo_unpack(sgl_ctx, (const void **)&values, (size_t)n * sizeof(GLushort))) return;
  for (i = 0; i < n; i++) f[i] = index ? (GLfloat)values[i] : (GLfloat)values[i] / 65535.0f;
  map_floats(map, n, f);
}

/* Gives the bytes of pixel map i as values of size bytes each, for
 * the pixel pack buffer. */
static size_t map_bytes(const sgl_context *c, int i, size_t size) {
  return (size_t)(c->pixel_map[i] ? c->pixel_map_size[i] : 1) * size;
}

/* glGetPixelMapfv: gives a pixel map. */
void APIENTRY sgl_GetPixelMapfv(GLenum map, GLfloat *values) {
  sgl_context *c = sgl_ctx;
  int i = map_slot(map);
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, (void **)&values, map_bytes(c, i, sizeof *values))) return;
  if (c->pixel_map[i])
    memcpy(values, c->pixel_map[i], (size_t)c->pixel_map_size[i] * sizeof(GLfloat));
  else
    values[0] = 0.0f;
}

/* glGetPixelMapuiv: gives a pixel map as 32-bit values. */
void APIENTRY sgl_GetPixelMapuiv(GLenum map, GLuint *values) {
  sgl_context *c = sgl_ctx;
  int i = map_slot(map), k;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, (void **)&values, map_bytes(c, i, sizeof *values))) return;
  if (!c->pixel_map[i]) {
    values[0] = 0;
    return;
  }
  for (k = 0; k < c->pixel_map_size[i]; k++) values[k] = (GLuint)(c->pixel_map[i][k] * 4294967295.0);
}

/* glGetPixelMapusv: gives a pixel map as 16-bit values. */
void APIENTRY sgl_GetPixelMapusv(GLenum map, GLushort *values) {
  sgl_context *c = sgl_ctx;
  int i = map_slot(map), k;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, (void **)&values, map_bytes(c, i, sizeof *values))) return;
  if (!c->pixel_map[i]) {
    values[0] = 0;
    return;
  }
  for (k = 0; k < c->pixel_map_size[i]; k++) values[k] = (GLushort)(c->pixel_map[i][k] * 65535.0f);
}

/* Gives the value of the color buffer for the clear color cc, and in
 * *keep the bits of each pixel that the color mask cm or the index mask
 * keeps. */
static uint32_t clear_value(sgl_context *c, const GLfloat *cc, const GLboolean *cm, uint32_t *keep) {
  if (c->index_mode) {
    *keep = c->index_max & ~c->a.index_mask;
    return (uint32_t)(int32_t)(c->a.clear_index + 0.5f) & c->index_max;
  }
  *keep = (cm[3] ? 0 : 0xFF000000u) | (cm[0] ? 0 : 0xFF0000u) | (cm[1] ? 0 : 0xFF00u) | (cm[2] ? 0 : 0xFFu);
  return ((uint32_t)to_byte(cc[3]) << 24) | ((uint32_t)to_byte(cc[0]) << 16) |
         ((uint32_t)to_byte(cc[1]) << 8) | to_byte(cc[2]);
}

/* Gives the value of the depth buffer for the clear depth d. */
static uint32_t clear_depth(GLdouble d) {
  if (d < 0.0) d = 0.0;
  if (d > 1.0) d = 1.0;
  return (uint32_t)(d * (GLdouble)SGL_Z_MAX) >> SGL_DEPTH_SHIFT;
}

/* Gives the buffers of mask that the clear entry of the back end can do
 * to the rectangle [x0, x1) x [y0, y1): those without a mask that keeps
 * bits. Gives the buffers that the back end cleared. */
static unsigned backend_clear(sgl_context *c, GLbitfield mask, int x0, int y0, int x1, int y1) {
  sgl_clear_rect r;
  uint32_t keep;
  long top = (long)c->height - y1; /* the first row from the top */
  memset(&r, 0, sizeof r);
  r.width = x1 - x0;
  r.height = y1 - y0;
  if (mask & GL_COLOR_BUFFER_BIT) {
    r.color_value = clear_value(c, c->a.clear_color, c->a.color_mask, &keep);
    if (keep == 0) {
      r.mask |= GL_COLOR_BUFFER_BIT;
      r.color = c->color + top * c->rowpixels + x0;
      r.color_pitch = c->rowpixels;
    }
  }
  if ((mask & GL_DEPTH_BUFFER_BIT) && c->a.depth_mask && c->depth) {
    r.mask |= GL_DEPTH_BUFFER_BIT;
    r.depth = c->depth + top * c->width + x0;
    r.depth_bytes = (int)sizeof(sgl_depth_t);
    r.depth_pitch = c->width;
    r.depth_value = clear_depth(c->a.clear_depth);
  }
  if ((mask & GL_STENCIL_BUFFER_BIT) && (c->a.stencil_writemask & 0xFFu) == 0xFFu) {
    r.mask |= GL_STENCIL_BUFFER_BIT;
    r.stencil = c->stencil + top * c->width + x0;
    r.stencil_pitch = c->width;
    r.stencil_value = (uint8_t)c->a.stencil_clear;
  }
  if (!r.mask) return 0;
  keep = c->be->clear(c->be_user, &r) & r.mask;
  if (keep) c->be_pending |= SGL_BE_ASYNC;
  return keep;
}

/* Clears [x0, x1) x [y0, y1) of the color buffer color (with c->height
 * rows of rowpixels) to the value v, and keeps the bits keep. */
static void clear_color(sgl_context *c, uint32_t *color, long rowpixels, int x0, int y0, int x1, int y1,
                        uint32_t v, uint32_t keep) {
  int x, y;
  for (y = y0; y < y1; y++) {
    uint32_t *row = color + (long)(c->height - 1 - y) * rowpixels;
    if (keep == 0)
      for (x = x0; x < x1; x++) row[x] = v;
    else if (c->index_mode)
      for (x = x0; x < x1; x++) row[x] = (row[x] & keep) | (v & ~keep & c->index_max);
    else if (keep != 0xFFFFFFFFu)
      for (x = x0; x < x1; x++) row[x] = (row[x] & keep) | (v & ~keep);
  }
}

/* Clears [x0, x1) x [y0, y1) of the float and integer draw buffers
 * (OpenGL 3.0) to v: the bits of 4 floats, or 4 integers. buf is the
 * draw buffer, or -1 for all. */
static void clear_wide(sgl_context *c, int buf, const uint32_t v[4], int x0, int y0, int x1, int y1) {
  int k, x, y;
  for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++) {
    const sgl_wide_draw *wd = &c->wide_draw[k];
    uint32_t *color = k ? c->mrt_color[k] : c->color;
    long rp = k ? c->mrt_rowpixels[k] : c->rowpixels;
    if (!wd->wide || (buf >= 0 && buf != k)) continue;
    for (y = y0; y < y1; y++) {
      long row = (long)(c->height - 1 - y);
      for (x = x0; x < x1; x++)
        sgl_wide_put(wd->f, wd->wide + (row * wd->rowpixels + x) * 4, color + row * rp + x, v,
                     k ? c->a.color_mask_i[k] : c->a.color_mask, 0);
    }
  }
}

/* Sets the buffers in mask to clear values, in the scissor box: the
 * color buffers to color cc, the depth buffer to depth and the stencil
 * buffer to stencil. buf is the draw buffer of the color, or -1 for all
 * the draw buffers (glClear). bits is NULL, or the integer color of
 * glClearBufferiv and glClearBufferuiv for the integer buffers. This is
 * glClear and glClearBuffer. */
static void clear_buffers(sgl_context *c, GLbitfield mask, int buf, const GLfloat *cc, const uint32_t *bits,
                          GLdouble depth, GLint stencil) {
  int x0 = 0, y0 = 0, x1, y1, x, y, s, planes;
  /* No wait for the back end yet: a buffer that the back end clears
   * itself need not come back from the hardware first. */
  if (!sgl_fb_ready(c) || !c->color) return;
  if (c->render_mode != GL_RENDER || sgl_cond_discard(c)) return;
  if (c->a.draw_buffers[0] == GL_NONE && !c->mrt) mask &= ~(GLbitfield)GL_COLOR_BUFFER_BIT;
  x1 = c->width;
  y1 = c->height;
  if (c->a.enabled[SGL_SCISSOR_TEST]) sgl_clip_rect(c, &x0, &y0, &x1, &y1);
  if (x0 >= x1 || y0 >= y1) return;
  if ((mask & GL_STENCIL_BUFFER_BIT) && !sgl_need_stencil(c)) mask &= ~(GLbitfield)GL_STENCIL_BUFFER_BIT;
  /* Multisample: the window buffers have a plane for each sample. */
  planes = c->ms_color ? SGL_MS_SAMPLES : 1;
  if (c->be && c->be->clear && planes == 1 && buf < 0)
    mask &= ~(GLbitfield)backend_clear(c, mask, x0, y0, x1, y1);
  if (!mask) return;
  sgl_be_wait(c);
  if (mask & GL_COLOR_BUFFER_BIT) {
    uint32_t keep, v = clear_value(c, cc, c->a.color_mask, &keep);
    int k;
    keep |= c->fmt_keep[0];
    if (buf > 0) {
      /* glClearBuffer of one draw buffer after 0. */
    } else if (planes > 1) {
      /* The samples, then the pixels get their average. */
      for (s = 0; s < planes; s++)
        clear_color(c, c->ms_color + (size_t)s * c->depth_size, c->width, x0, y0, x1, y1, v, keep);
      sgl_ms_resolve(c, x0, y0, x1, y1);
    } else if (c->a.draw_buffers[0] != GL_NONE) {
      clear_color(c, c->color, c->rowpixels, x0, y0, x1, y1, v, keep);
    }
    for (k = 1; k < c->mrt && k < SGL_MAX_DRAW_BUFFERS; k++) {
      if (!c->mrt_color[k] || (buf >= 0 && buf != k)) continue;
      v = clear_value(c, cc, c->a.color_mask_i[k], &keep);
      keep |= c->fmt_keep[k];
      clear_color(c, c->mrt_color[k], c->mrt_rowpixels[k], x0, y0, x1, y1, v, keep);
    }
    if (c->wide_any) {
      uint32_t w[4];
      if (bits) {
        memcpy(w, bits, sizeof w);
      } else {
        GLfloat f[4];
        for (k = 0; k < 4; k++) f[k] = c->clamp_fragment == GL_TRUE ? sgl_clamp01(cc[k]) : cc[k];
        memcpy(w, f, sizeof w);
      }
      clear_wide(c, buf, w, x0, y0, x1, y1);
    }
  }
  if ((mask & GL_DEPTH_BUFFER_BIT) && c->a.depth_mask && c->depth) {
    uint32_t z = clear_depth(depth);
    for (s = 0; s < planes; s++)
      for (y = y0; y < y1; y++) {
        sgl_depth_t *row = c->depth + (size_t)s * c->depth_size + (size_t)(c->height - 1 - y) * c->width;
        for (x = x0; x < x1; x++) row[x] = (sgl_depth_t)z;
      }
  }
  if (mask & GL_STENCIL_BUFFER_BIT) {
    for (s = 0; s < planes; s++)
      for (y = y0; y < y1; y++) {
        uint8_t *row = c->stencil + (size_t)s * c->depth_size + (size_t)(c->height - 1 - y) * c->width;
        for (x = x0; x < x1; x++)
          row[x] = (uint8_t)((row[x] & ~c->a.stencil_writemask) | ((uint32_t)stencil & c->a.stencil_writemask));
      }
  }
  if ((mask & GL_ACCUM_BUFFER_BIT) && c->accum) {
    for (y = y0; y < y1; y++) {
      GLfloat *row = c->accum + (size_t)y * c->width * 4;
      for (x = x0; x < x1; x++) memcpy(row + x * 4, c->a.clear_accum, 4 * sizeof(GLfloat));
    }
  }
}

/* glClear: sets the buffers in mask to their clear values, in the
 * scissor box. */
void APIENTRY sgl_Clear(GLbitfield mask) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  clear_buffers(c, mask, -1, c->a.clear_color, NULL, c->a.clear_depth, c->a.stencil_clear);
}

/* Does glClearBuffer with the color value rgba (NULL for a buffer that
 * is not GL_COLOR), the integer color bits (NULL for a float color), the
 * depth and the stencil value. */
static void clear_buffer(GLenum buffer, GLint drawbuffer, const GLfloat *rgba, const uint32_t *bits, GLdouble depth,
                         GLint stencil) {
  sgl_context *c = sgl_ctx;
  GLbitfield mask;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  switch (buffer) {
    case GL_COLOR: mask = GL_COLOR_BUFFER_BIT; break;
    case GL_DEPTH: mask = GL_DEPTH_BUFFER_BIT; break;
    case GL_STENCIL: mask = GL_STENCIL_BUFFER_BIT; break;
    case GL_DEPTH_STENCIL: mask = GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT; break;
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  if (drawbuffer < 0 || (buffer == GL_COLOR ? drawbuffer >= SGL_MAX_DRAW_BUFFERS : drawbuffer != 0)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  clear_buffers(c, mask, drawbuffer, rgba, bits, depth, stencil);
}

/* glClearBufferfv (OpenGL 3.0): clears one color buffer, or the depth
 * buffer. */
void APIENTRY sgl_ClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat *value) {
  if (buffer == GL_COLOR)
    clear_buffer(buffer, drawbuffer, value, NULL, 0.0, 0);
  else if (buffer == GL_DEPTH)
    clear_buffer(buffer, drawbuffer, NULL, NULL, value[0], 0);
  else
    sgl_error(GL_INVALID_ENUM);
}

/* Clears with the integer values v of glClearBufferiv or
 * glClearBufferuiv, whose bits are bits. An integer buffer takes the
 * bits; an 8-bit buffer takes the values as floats. */
static void clear_buffer_ints(GLenum buffer, GLint drawbuffer, const GLdouble *v, const uint32_t *bits) {
  GLfloat rgba[4];
  int i;
  if (buffer == GL_COLOR) {
    for (i = 0; i < 4; i++) rgba[i] = (GLfloat)v[i];
    clear_buffer(buffer, drawbuffer, rgba, bits, 0.0, 0);
  } else {
    clear_buffer(buffer, drawbuffer, NULL, NULL, 0.0, (GLint)v[0]);
  }
}

/* glClearBufferiv (OpenGL 3.0): clears one color buffer, or the
 * stencil buffer. */
void APIENTRY sgl_ClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint *value) {
  GLdouble v[4];
  uint32_t bits[4] = {0, 0, 0, 0};
  int i;
  if (buffer != GL_COLOR && buffer != GL_STENCIL) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < (buffer == GL_COLOR ? 4 : 1); i++) {
    v[i] = value[i];
    bits[i] = (uint32_t)value[i];
  }
  clear_buffer_ints(buffer, drawbuffer, v, bits);
}

/* glClearBufferuiv (OpenGL 3.0): clears one color buffer. */
void APIENTRY sgl_ClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint *value) {
  GLdouble v[4];
  uint32_t bits[4];
  int i;
  if (buffer != GL_COLOR) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < 4; i++) {
    v[i] = value[i];
    bits[i] = value[i];
  }
  clear_buffer_ints(buffer, drawbuffer, v, bits);
}

/* glClearBufferfi (OpenGL 3.0): clears the depth and the stencil
 * buffers. */
void APIENTRY sgl_ClearBufferfi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil) {
  if (buffer != GL_DEPTH_STENCIL) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  clear_buffer(buffer, drawbuffer, NULL, NULL, depth, stencil);
}

/* Gives the raster position z as the z of the rasterizer. */
static uint32_t raster_z(const sgl_context *c) {
  return (uint32_t)(sgl_clamp01(c->a.raster_pos[2]) * (GLfloat)SGL_Z_MAX);
}

/* The kinds of pixel rectangles that draw_rect writes. */
enum { RECT_RGBA, RECT_INDEX, RECT_DEPTH, RECT_STENCIL };

/* Writes one value of a pixel rectangle at window position x, y. */
static void rect_pixel(sgl_context *c, int kind, int x, int y, uint32_t z, const uint8_t *rgba,
                       int32_t value) {
  GLfloat col[4];
  switch (kind) {
    case RECT_RGBA:
      col[0] = rgba[0] / 255.0f;
      col[1] = rgba[1] / 255.0f;
      col[2] = rgba[2] / 255.0f;
      col[3] = rgba[3] / 255.0f;
      sgl_write_fragment(c, x, y, z, col);
      break;
    case RECT_INDEX:
      col[0] = (GLfloat)value;
      col[1] = col[2] = col[3] = 0.0f;
      sgl_write_fragment(c, x, y, z, col);
      break;
    case RECT_DEPTH:
      /* A depth image takes the color of the raster position. */
      if (c->index_mode) {
        col[0] = c->a.raster_index;
        sgl_write_fragment(c, x, y, (uint32_t)value, col);
      } else {
        sgl_write_fragment(c, x, y, (uint32_t)value, c->a.raster_color);
      }
      break;
    default: {
      /* A stencil image goes to the stencil buffer, in the scissor box. */
      int x0 = x, y0 = y, x1 = x + 1, y1 = y + 1;
      size_t i;
      int s, planes = sgl_fb_samples(c) ? SGL_MS_SAMPLES : 1;
      uint8_t w = (uint8_t)c->a.stencil_writemask;
      sgl_clip_rect(c, &x0, &y0, &x1, &y1);
      if (x0 >= x1 || y0 >= y1 || !c->stencil) break;
      i = (size_t)(c->height - 1 - y) * c->width + (size_t)x;
      /* Multisample: each sample gets the value. */
      for (s = 0; s < planes; s++, i += c->depth_size)
        c->stencil[i] = (uint8_t)((c->stencil[i] & ~w) | ((uint8_t)value & w));
      break;
    }
  }
}

/* Draws w x h values of a pixel rectangle (rows bottom first) at the
 * raster position, with the pixel zoom. rgba has 4 bytes for each pixel
 * (RECT_RGBA); values has one value for each pixel (the other kinds). */
static void draw_rect(sgl_context *c, int kind, int w, int h, const uint8_t *rgba,
                      const int32_t *values) {
  GLfloat zx = c->a.zoom_x, zy = c->a.zoom_y;
  GLfloat rx = c->a.raster_pos[0], ry = c->a.raster_pos[1];
  uint32_t z = raster_z(c);
  int x, y;
  for (y = 0; y < h; y++) {
    int ya = (int)floorf(ry + zy * (GLfloat)y), yb = (int)floorf(ry + zy * (GLfloat)(y + 1));
    if (ya > yb) {
      int t = ya;
      ya = yb;
      yb = t;
    }
    for (x = 0; x < w; x++) {
      size_t k = (size_t)y * w + x;
      int xa = (int)floorf(rx + zx * (GLfloat)x), xb = (int)floorf(rx + zx * (GLfloat)(x + 1));
      int i, j;
      if (xa > xb) {
        int t = xa;
        xa = xb;
        xb = t;
      }
      for (j = ya; j < yb; j++)
        for (i = xa; i < xb; i++)
          rect_pixel(c, kind, i, j, z, rgba ? rgba + k * 4 : NULL, values ? values[k] : 0);
    }
  }
}


/* Unpacks a depth image by the pixel store ps into values 0 to max,
 * with the depth scale and bias. Gives 0 for an invalid type. */
int sgl_unpack_depth(sgl_context *c, const sgl_pixelstore *ps, int w, int h, GLenum type,
                     const void *pixels, uint32_t *out, uint32_t max) {
  int size = type_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  if (size <= 0) return 0;
  rb = row_bytes(ps, w, 1, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      GLfloat d = element(row, x, type, ps->swap_bytes);
      d = sgl_clamp01(d * c->a.depth_scale + c->a.depth_bias);
      /* In double: a float of max can be more than max. */
      out[(size_t)y * w + x] = (uint32_t)((double)d * (double)max);
    }
  }
  return 1;
}

/* Unpacks w x h pixels of the format GL_DEPTH_STENCIL and of type type
 * (GL_UNSIGNED_INT_24_8 or GL_FLOAT_32_UNSIGNED_INT_24_8_REV): the depths
 * (0 to max, after the depth scale and bias) into depth and the stencil
 * values into stencil, rows bottom first. Gives 0 for an invalid type. */
int sgl_unpack_depth_stencil(sgl_context *c, const sgl_pixelstore *ps, int w, int h, GLenum type,
                             const void *pixels, uint32_t *depth, uint32_t max, uint8_t *stencil) {
  int size = ds_size(type), x, y;
  const uint8_t *base = (const uint8_t *)pixels;
  size_t rb;
  if (!size) return 0;
  rb = row_bytes(ps, w, 1, size);
  base += (size_t)ps->skip_rows * rb + (size_t)ps->skip_pixels * size;
  for (y = 0; y < h; y++) {
    const uint8_t *row = base + (size_t)y * rb;
    for (x = 0; x < w; x++) {
      size_t i = (size_t)y * w + x;
      uint32_t v0 = read_u32(row + (size_t)x * size, ps->swap_bytes);
      GLfloat d;
      if (size == 4) {
        /* 24 bits of depth above 8 bits of stencil. */
        d = (GLfloat)(v0 >> 8) / 16777215.0f;
        stencil[i] = (uint8_t)v0;
      } else {
        /* A float depth, then a word with the stencil in its low 8 bits. */
        memcpy(&d, &v0, 4);
        stencil[i] = (uint8_t)read_u32(row + (size_t)x * size + 4, ps->swap_bytes);
      }
      d = sgl_clamp01(d * c->a.depth_scale + c->a.depth_bias);
      depth[i] = (uint32_t)((double)d * (double)max);
    }
  }
  return 1;
}

/* Packs n pixels of the format GL_DEPTH_STENCIL and of type type into
 * out, without the pack store (as glReadPixels packs depths). depth has
 * the depths (0 to max) and stencil the stencil values. */
void sgl_pack_depth_stencil(size_t n, GLenum type, const uint32_t *depth, uint32_t max, const uint8_t *stencil,
                            void *out) {
  size_t i;
  for (i = 0; i < n; i++) {
    double d = (double)depth[i] / (double)max;
    if (type == GL_UNSIGNED_INT_24_8) {
      ((GLuint *)out)[i] = ((GLuint)(d * 16777215.0 + 0.5) << 8) | stencil[i];
    } else {
      GLfloat f = (GLfloat)d;
      memcpy((GLuint *)out + i * 2, &f, 4);
      ((GLuint *)out)[i * 2 + 1] = stencil[i];
    }
  }
}

/* Applies the stages of the imaging subset to w x h RGBA floats *f and
 * draws the result at the raster position. The convolution can change
 * the size and the buffer (*f). A histogram or minmax sink draws
 * nothing. */
static void draw_floats(sgl_context *c, GLfloat **f, int w, int h) {
  uint8_t *px;
  if (!sgl_imaging_apply(c, f, &w, &h, 2) || w <= 0 || h <= 0) return;
  px = (uint8_t *)malloc((size_t)w * h * 4);
  if (!px) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  sgl_rgbaf_to_bytes(*f, (size_t)w * h, px);
  draw_rect(c, RECT_RGBA, w, h, px, NULL);
  free(px);
}

/* Does the work of glDrawPixels: draws an image at the raster position. */
static void drawpixels_rect(GLsizei w, GLsizei h, GLenum format, GLenum type, const void *pixels) {
  sgl_context *c = outside();
  size_t n;
  if (!c) return;
  if (w < 0 || h < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (sgl_format_components(format) == 0 || (format == GL_DEPTH_STENCIL) != (ds_size(type) != 0) ||
      (type_size(type) < 0 && !packed_of(type) && !ds_size(type)) ||
      (type == GL_BITMAP && format != GL_COLOR_INDEX && format != GL_STENCIL_INDEX)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (packed_of(type) && !packed_format_ok(packed_of(type), format)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (sgl_integer_format(format)) {
    /* The color buffers have no integer format. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (c->index_mode && format != GL_COLOR_INDEX && format != GL_STENCIL_INDEX &&
      format != GL_DEPTH_COMPONENT) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (c->render_mode != GL_RENDER) {
    sgl_feedback_raster(c, (GLfloat)GL_DRAW_PIXEL_TOKEN);
    return;
  }
  if (!c->color || !c->a.raster_valid || w == 0 || h == 0) return;
  n = (size_t)w * h;
  if (format == GL_COLOR_INDEX && c->index_mode) {
    int32_t *v = (int32_t *)malloc(n * sizeof(int32_t));
    size_t i;
    if (!v) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    unpack_indices(&c->c.unpack, w, h, type, pixels, v);
    for (i = 0; i < n; i++) v[i] = shift_index(c, v[i], c->a.map_color, MAP_I_TO_I);
    draw_rect(c, RECT_INDEX, w, h, NULL, v);
    free(v);
  } else if (format == GL_STENCIL_INDEX) {
    int32_t *v = (int32_t *)malloc(n * sizeof(int32_t));
    size_t i;
    if (!v || !sgl_need_stencil(c)) {
      free(v);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    unpack_indices(&c->c.unpack, w, h, type, pixels, v);
    for (i = 0; i < n; i++) v[i] = shift_index(c, v[i], c->a.map_stencil, MAP_S_TO_S);
    draw_rect(c, RECT_STENCIL, w, h, NULL, v);
    free(v);
  } else if (format == GL_DEPTH_COMPONENT) {
    int32_t *v = (int32_t *)malloc(n * sizeof(int32_t));
    if (!v) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (sgl_unpack_depth(c, &c->c.unpack, w, h, type, pixels, (uint32_t *)v, SGL_Z_MAX)) draw_rect(c, RECT_DEPTH, w, h, NULL, v);
    free(v);
  } else if (format == GL_DEPTH_STENCIL) {
    /* OpenGL 3.0: the depths, then the stencil values. */
    int32_t *v = (int32_t *)malloc(n * sizeof(int32_t));
    uint8_t *s = (uint8_t *)malloc(n);
    size_t i;
    if (!v || !s || !sgl_need_stencil(c)) {
      free(v);
      free(s);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (sgl_unpack_depth_stencil(c, &c->c.unpack, w, h, type, pixels, (uint32_t *)v, SGL_Z_MAX, s)) {
      draw_rect(c, RECT_DEPTH, w, h, NULL, v);
      for (i = 0; i < n; i++) v[i] = shift_index(c, s[i], c->a.map_stencil, MAP_S_TO_S);
      draw_rect(c, RECT_STENCIL, w, h, NULL, v);
    }
    free(v);
    free(s);
  } else if (sgl_imaging_on(c)) {
    /* The imaging subset: the convolution can change the size, and a
     * histogram or minmax sink takes the pixels. */
    GLfloat *f = (GLfloat *)malloc(n * 16 + 16);
    if (!f) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (!sgl_unpack_rgbaf(&c->c.unpack, w, h, format, type, pixels, f)) {
      sgl_error(GL_INVALID_ENUM);
    } else {
      if (format != GL_COLOR_INDEX) sgl_transfer_rgba(c, f, n);
      draw_floats(c, &f, w, h);
    }
    free(f);
  } else {
    uint8_t *px = (uint8_t *)malloc(n * 4);
    if (!px) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (!sgl_unpack_rgba8(&c->c.unpack, w, h, format, type, pixels, px))
      sgl_error(GL_INVALID_ENUM);
    else
      draw_rect(c, RECT_RGBA, w, h, px, NULL);
    free(px);
  }
}

/* glDrawPixels: draws a pixel rectangle at the raster position. The fragment program, when it is on, runs for each
 * fragment (GL_ARB_fragment_program). */
void APIENTRY sgl_DrawPixels(GLsizei w, GLsizei h, GLenum format, GLenum type, const void *pixels) {
  sgl_context *c = sgl_ctx;
  if (c->prim == SGL_NO_PRIM && !sgl_fb_ready(c)) return;
  /* OpenGL 3.0: conditional rendering can discard the command. */
  if (c->render_mode == GL_RENDER && sgl_cond_discard(c)) return;
  if (c->prim == SGL_NO_PRIM && c->render_mode == GL_RENDER && !sgl_program_pixels(c)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!sgl_pbo_unpack(c, &pixels, sgl_image_bytes(&c->c.unpack, w, h, format, type))) return;
  drawpixels_rect(w, h, format, type, pixels);
  c->fp = NULL;
}

/* Reads w x h pixels of the color buffer at x, y into 0xAARRGGBB
 * values (or indices in color index mode), rows bottom first. Pixels
 * outside the buffer are 0. */
static void read_rect(sgl_context *c, int x, int y, int w, int h, uint32_t *out) {
  long pitch;
  const uint32_t *src = sgl_read_color(c, &pitch);
  int i, j;
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      out[(size_t)j * w + i] = src && px >= 0 && py >= 0 && px < c->width && py < c->height
                                   ? src[(long)(c->height - 1 - py) * pitch + px]
                                   : 0;
    }
}

/* Reads w x h values of the stencil buffer at x, y, rows bottom first.
 * Values outside the buffer are 0. */
static void read_stencil(sgl_context *c, int x, int y, int w, int h, int32_t *out) {
  int i, j;
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      out[(size_t)j * w + i] = c->stencil && px >= 0 && py >= 0 && px < c->width && py < c->height
                                   ? c->stencil[(size_t)(c->height - 1 - py) * c->width + px]
                                   : 0;
    }
}

/* Reads w x h values of the depth buffer at x, y as window z values of
 * the rasterizer, rows bottom first. Values outside the buffer are the
 * far plane. */
void sgl_read_depth(sgl_context *c, int x, int y, int w, int h, int32_t *out) {
  int i, j;
  sgl_be_wait(c);
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      uint32_t d = SGL_Z_MAX;
      if (c->depth && px >= 0 && py >= 0 && px < c->width && py < c->height)
        d = (uint32_t)c->depth[(size_t)(c->height - 1 - py) * c->width + px] << SGL_DEPTH_SHIFT;
      out[(size_t)j * w + i] = (int32_t)d;
    }
}

/* Gives the bytes that glReadPixels writes for w x h pixels, for the
 * pixel pack buffer. A depth image has no pack store skips. */
static size_t pack_bytes(const sgl_context *c, int w, int h, GLenum format, GLenum type) {
  return sgl_image_bytes(format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL ? &sgl_tight_store : &c->c.pack,
                         w, h, format, type);
}

/* glReadnPixels (OpenGL SC 2.0, GL_KHR_robustness): glReadPixels, when
 * the pixels fit in bufSize bytes of client memory. */
void APIENTRY sgl_ReadnPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLsizei bufSize,
                              void *pixels) {
  sgl_context *c = sgl_ctx;
  if (w >= 0 && h >= 0 && !c->c.pack_buffer && pack_bytes(c, w, h, format, type) > (size_t)(bufSize > 0 ? bufSize : 0)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  sgl_ReadPixels(x, y, w, h, format, type, pixels);
}

/* glGetGraphicsResetStatus (OpenGL SC 2.0, GL_KHR_robustness): a
 * software context is never lost. */
GLenum APIENTRY sgl_GetGraphicsResetStatus(void) { return GL_NO_ERROR; }

/* Copies the rectangle at x, y (w x h) of the float or integer buffer
 * wd of c into v: 4 words for each pixel, rows bottom first.
 * Parameters:
 *   clamp  1 to clamp the floats to [0, 1].
 * v must be all 0 before the call: a pixel outside the buffer stays 0. */
static void fetch_wide(const sgl_context *c, const sgl_wide_draw *wd, int x, int y, int w, int h, int clamp,
                       uint32_t *v) {
  int i, j, k;
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      uint32_t *to = v + ((size_t)j * w + i) * 4;
      if (px < 0 || py < 0 || px >= c->width || py >= c->height) continue;
      memcpy(to, wd->wide + ((long)(c->height - 1 - py) * wd->rowpixels + px) * 4, 16);
      if (clamp)
        for (k = 0; k < 4; k++) {
          GLfloat f;
          memcpy(&f, &to[k], 4);
          f = sgl_clamp01(f);
          memcpy(&to[k], &f, 4);
        }
    }
}

/* Reads the rectangle at x, y (w x h) of the float or integer read
 * buffer wd into pixels (glReadPixels of OpenGL 3.0).
 * Parameters:
 *   is_int  1 for an integer buffer: format is an integer format.
 * A pixel outside the buffer gives 0. With GL_CLAMP_READ_COLOR on, the
 * floats are clamped to [0, 1]. */
static void read_wide(sgl_context *c, const sgl_wide_draw *wd, int x, int y, int w, int h, int is_int, GLenum format,
                      GLenum type, void *pixels) {
  uint32_t *v = (uint32_t *)calloc((size_t)w * h, 16);
  GLenum err = 0;
  if (!v) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  fetch_wide(c, wd, x, y, w, h, !is_int && c->clamp_read == GL_TRUE, v);
  if (is_int)
    err = sgl_pack_rgbai(c, w, h, (const int32_t *)v, format, type, pixels);
  else if (type == GL_UNSIGNED_INT_10F_11F_11F_REV || type == GL_UNSIGNED_INT_5_9_9_9_REV)
    err = sgl_pack_packed_float(c, w, h, (const GLfloat *)v, format, type, pixels);
  else
    sgl_pack_rgbaf(c, w, h, (const GLfloat *)v, format, type, pixels);
  if (err) sgl_error(err);
  free(v);
}

/* Does the work of glReadPixels with the read framebuffer bound. */
static void read_pixels(sgl_context *c, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                        void *pixels) {
  size_t n, i;
  if (!sgl_fb_can_read(c) || !c->color) return;
  if (w < 0 || h < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!sgl_pbo_pack(c, &pixels, pack_bytes(c, w, h, format, type))) return;
  if (format == GL_COLOR_INDEX && !c->index_mode) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (format == GL_DEPTH_STENCIL && !ds_size(type)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  {
    /* OpenGL 3.0: a float or integer read buffer gives its values. */
    sgl_wide_draw wd;
    int wide = sgl_read_wide(c, &wd);
    int is_int = wide && (wd.f->type == GL_INT || wd.f->type == GL_UNSIGNED_INT);
    if ((sgl_integer_format(format) != 0) != is_int && (is_int || sgl_integer_format(format))) {
      /* Integer pixels come only from an integer buffer, and the other
       * way. */
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
    if (w == 0 || h == 0) return;
    if (wide && (is_int || type == GL_FLOAT || type == GL_HALF_FLOAT || type == GL_UNSIGNED_INT_10F_11F_11F_REV ||
                 type == GL_UNSIGNED_INT_5_9_9_9_REV)) {
      read_wide(c, &wd, x, y, w, h, is_int, format, type, pixels);
      return;
    }
  }
  n = (size_t)w * h;
  if (format == GL_DEPTH_STENCIL) {
    /* OpenGL 3.0: the depth and the stencil of each pixel in one value. */
    int32_t *d = (int32_t *)malloc(n * sizeof(int32_t)), *s = (int32_t *)malloc(n * sizeof(int32_t));
    uint8_t *s8 = (uint8_t *)malloc(n);
    if (!d || !s || !s8) {
      free(d);
      free(s);
      free(s8);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    sgl_read_depth(c, x, y, w, h, d);
    read_stencil(c, x, y, w, h, s);
    for (i = 0; i < n; i++) s8[i] = (uint8_t)s[i];
    /* The far plane of a 16-bit depth buffer is SGL_Z_MAX without its low
     * bits. */
    sgl_pack_depth_stencil(n, type, (const uint32_t *)d, (uint32_t)SGL_Z_MAX >> SGL_DEPTH_SHIFT << SGL_DEPTH_SHIFT,
                           s8, pixels);
    free(d);
    free(s);
    free(s8);
    return;
  }
  if (format == GL_DEPTH_COMPONENT) {
    /* Depth as floats or the integer types, without the pack store's
     * skips. */
    int32_t *d = (int32_t *)malloc(n * sizeof(int32_t));
    if (!d) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    sgl_read_depth(c, x, y, w, h, d);
    for (i = 0; i < n; i++) {
      GLfloat v = sgl_clamp01((GLfloat)(uint32_t)d[i] / (GLfloat)SGL_Z_MAX * c->a.depth_scale +
                              c->a.depth_bias);
      if (type == GL_FLOAT)
        ((GLfloat *)pixels)[i] = v;
      else if (type == GL_UNSIGNED_SHORT)
        ((GLushort *)pixels)[i] = (GLushort)(v * 65535.0f);
      else if (type == GL_UNSIGNED_INT)
        ((GLuint *)pixels)[i] = (GLuint)(v * 4294967295.0);
      else if (type == GL_UNSIGNED_BYTE)
        ((GLubyte *)pixels)[i] = (GLubyte)(v * 255.0f);
    }
    free(d);
    return;
  }
  if (format == GL_STENCIL_INDEX || format == GL_COLOR_INDEX) {
    int32_t *v = (int32_t *)malloc(n * sizeof(int32_t));
    if (!v) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (format == GL_STENCIL_INDEX) {
      read_stencil(c, x, y, w, h, v);
      for (i = 0; i < n; i++) v[i] = shift_index(c, v[i], c->a.map_stencil, MAP_S_TO_S);
    } else {
      read_rect(c, x, y, w, h, (uint32_t *)v);
      for (i = 0; i < n; i++)
        v[i] = shift_index(c, (int32_t)((uint32_t)v[i] & c->index_max), c->a.map_color, MAP_I_TO_I);
    }
    pack_indices(c, w, h, v, type, pixels);
    free(v);
    return;
  }
  {
    uint32_t *tmp = (uint32_t *)malloc(n * 4);
    if (!tmp) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    read_rect(c, x, y, w, h, tmp);
    if (transfer_on(c) || c->a.map_color || sgl_imaging_on(c)) {
      /* The pixel transfer applies to glReadPixels too. */
      GLfloat *f = (GLfloat *)malloc(n * 16 + 16);
      if (!f) {
        free(tmp);
        sgl_error(GL_OUT_OF_MEMORY);
        return;
      }
      for (i = 0; i < n; i++) {
        f[i * 4] = ((tmp[i] >> 16) & 0xFF) / 255.0f;
        f[i * 4 + 1] = ((tmp[i] >> 8) & 0xFF) / 255.0f;
        f[i * 4 + 2] = (tmp[i] & 0xFF) / 255.0f;
        f[i * 4 + 3] = (tmp[i] >> 24) / 255.0f;
      }
      sgl_transfer_rgba(c, f, n);
      {
        int ow = w, oh = h;
        if (sgl_imaging_apply(c, &f, &ow, &oh, 2) && ow > 0 && oh > 0)
          sgl_pack_rgbaf(c, ow, oh, f, format, type, pixels);
      }
      free(f);
    } else {
      pack_rgba(c, w, h, tmp, format, type, pixels);
    }
    free(tmp);
  }
}

/* glReadPixels: reads a rectangle of the color, depth or stencil buffer
 * of the read framebuffer. */
void APIENTRY sgl_ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                             void *pixels) {
  sgl_context *c = outside();
  sgl_fb_swap s;
  if (!c) return;
  sgl_fb_read_begin(c, &s);
  read_pixels(c, x, y, w, h, format, type, pixels);
  sgl_fb_read_end(c, &s);
}

/* Reads w x h values at x, y of the read framebuffer for glCopyPixels,
 * rows bottom first: 0xAARRGGBB colors for GL_COLOR, window z values
 * for GL_DEPTH, or stencil values for GL_STENCIL. Gives 0, with an
 * error, when the read framebuffer is not complete. */
static int copy_source(sgl_context *c, GLenum type, int x, int y, int w, int h, int32_t *v) {
  sgl_fb_swap s;
  int ok;
  sgl_fb_read_begin(c, &s);
  ok = sgl_fb_can_read(c);
  if (ok && type == GL_DEPTH)
    sgl_read_depth(c, x, y, w, h, v);
  else if (ok && type == GL_STENCIL)
    read_stencil(c, x, y, w, h, v);
  else if (ok)
    read_rect(c, x, y, w, h, (uint32_t *)v);
  sgl_fb_read_end(c, &s);
  return ok;
}

/* Does the work of glCopyPixels: copies a rectangle of the color,
 * depth or stencil buffer to the raster position. */
static void copypixels_rect(GLint x, GLint y, GLsizei w, GLsizei h, GLenum type) {
  sgl_context *c = outside();
  size_t i, n;
  int32_t *v;
  if (!c) return;
  if (type != GL_COLOR && type != GL_DEPTH && type != GL_STENCIL) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (w < 0 || h < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (c->render_mode != GL_RENDER) {
    sgl_feedback_raster(c, (GLfloat)GL_COPY_PIXEL_TOKEN);
    return;
  }
  if (!c->color || w == 0 || h == 0 || !c->a.raster_valid) return;
  n = (size_t)w * h;
  v = (int32_t *)malloc(n * 4 + 1);
  if (!v) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  if (!copy_source(c, type, x, y, w, h, v)) {
    free(v);
    return;
  }
  if (type == GL_DEPTH) {
    for (i = 0; i < n; i++) {
      GLfloat d = sgl_clamp01((GLfloat)(uint32_t)v[i] / (GLfloat)SGL_Z_MAX * c->a.depth_scale +
                              c->a.depth_bias);
      v[i] = (int32_t)(d * (GLfloat)SGL_Z_MAX);
    }
    draw_rect(c, RECT_DEPTH, w, h, NULL, v);
  } else if (type == GL_STENCIL) {
    if (sgl_need_stencil(c)) {
      for (i = 0; i < n; i++) v[i] = shift_index(c, v[i], c->a.map_stencil, MAP_S_TO_S);
      draw_rect(c, RECT_STENCIL, w, h, NULL, v);
    }
  } else if (c->index_mode) {
    for (i = 0; i < n; i++)
      v[i] = shift_index(c, (int32_t)((uint32_t)v[i] & c->index_max), c->a.map_color, MAP_I_TO_I);
    draw_rect(c, RECT_INDEX, w, h, NULL, v);
  } else {
    uint8_t *px = (uint8_t *)malloc(n * 4);
    uint32_t *tmp = (uint32_t *)v;
    if (!px) {
      free(v);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    for (i = 0; i < n; i++) {
      px[i * 4] = (uint8_t)(tmp[i] >> 16);
      px[i * 4 + 1] = (uint8_t)(tmp[i] >> 8);
      px[i * 4 + 2] = (uint8_t)tmp[i];
      px[i * 4 + 3] = (uint8_t)(tmp[i] >> 24);
    }
    if (sgl_imaging_on(c)) {
      GLfloat *f = (GLfloat *)malloc(n * 16 + 16);
      if (!f) {
        free(px);
        free(v);
        sgl_error(GL_OUT_OF_MEMORY);
        return;
      }
      for (i = 0; i < n * 4; i++) f[i] = px[i] / 255.0f;
      sgl_transfer_rgba(c, f, n);
      draw_floats(c, &f, w, h);
      free(f);
      free(px);
      free(v);
      return;
    }
    if (transfer_on(c) || c->a.map_color) {
      for (i = 0; i < n; i++) {
        GLfloat f[4];
        int k;
        const sgl_attrib *a = &c->a;
        for (k = 0; k < 4; k++) f[k] = px[i * 4 + k] / 255.0f;
        f[0] = f[0] * a->red_scale + a->red_bias;
        f[1] = f[1] * a->green_scale + a->green_bias;
        f[2] = f[2] * a->blue_scale + a->blue_bias;
        f[3] = f[3] * a->alpha_scale + a->alpha_bias;
        if (a->map_color) map_rgba(c, f);
        for (k = 0; k < 4; k++) px[i * 4 + k] = to_byte(f[k]);
      }
    }
    draw_rect(c, RECT_RGBA, w, h, px, NULL);
    free(px);
  }
  free(v);
}

/* glCopyPixels: copies a rectangle of pixels to the raster position. The fragment program, when it is on, runs for each
 * fragment (GL_ARB_fragment_program). */
void APIENTRY sgl_CopyPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum type) {
  sgl_context *c = sgl_ctx;
  if (c->prim == SGL_NO_PRIM && !sgl_fb_ready(c)) return;
  /* OpenGL 3.0: conditional rendering can discard the command. */
  if (c->render_mode == GL_RENDER && sgl_cond_discard(c)) return;
  if (c->prim == SGL_NO_PRIM && c->render_mode == GL_RENDER && !sgl_program_pixels(c)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (type == GL_DEPTH_STENCIL) {
    /* OpenGL 3.0: the depth and the stencil buffers. */
    copypixels_rect(x, y, w, h, GL_DEPTH);
    copypixels_rect(x, y, w, h, GL_STENCIL);
  } else {
    copypixels_rect(x, y, w, h, type);
  }
  c->fp = NULL;
}

/* ---- glBlitFramebuffer (OpenGL 3.0) ---- */

/* A rectangle of the read framebuffer for glBlitFramebuffer: the pixels
 * of [x, x + w) x [y, y + h), rows bottom first. A buffer that is not
 * copied is NULL. */
typedef struct blit_src {
  int x, y, w, h;
  int width, height;         /* the size of the read framebuffer */
  int samples;               /* the samples of the read framebuffer */
  uint32_t *color;           /* 0xAARRGGBB */
  uint32_t *wide;            /* 4 words for each pixel of a float or integer buffer */
  int is_int;                /* wide has integers */
  int32_t *depth;            /* window z values */
  int32_t *stencil;
} blit_src;

/* Frees the buffers of s. */
static void blit_free(blit_src *s) {
  free(s->color);
  free(s->wide);
  free(s->depth);
  free(s->stencil);
}

/* Reads the buffers in mask of the read framebuffer of c into s, whose
 * rectangle is set. A buffer that the read framebuffer does not have
 * stays NULL. Gives 0 with an error. */
static int blit_read(sgl_context *c, GLbitfield mask, blit_src *s) {
  size_t n = (size_t)s->w * (size_t)s->h;
  sgl_fb_swap sw;
  int ok = 1;
  sgl_fb_read_begin(c, &sw);
  if (!sgl_fb_ready(c)) {
    sgl_fb_read_end(c, &sw);
    return 0;
  }
  s->width = c->width;
  s->height = c->height;
  s->samples = sgl_fb_samples(c);
  sgl_be_wait(c);
  if ((mask & GL_COLOR_BUFFER_BIT) && c->a.read_buffer != GL_NONE) {
    /* With samples, the color buffer has their average. */
    sgl_wide_draw wd;
    s->color = (uint32_t *)malloc(n * 4 + 4);
    if (s->color) read_rect(c, s->x, s->y, s->w, s->h, s->color);
    if (sgl_read_wide(c, &wd)) {
      s->is_int = wd.f->type == GL_INT || wd.f->type == GL_UNSIGNED_INT;
      s->wide = (uint32_t *)calloc(n + 1, 16);
      if (s->wide) fetch_wide(c, &wd, s->x, s->y, s->w, s->h, 0, s->wide);
      ok = s->wide != NULL;
    }
    ok = ok && s->color;
  }
  if ((mask & GL_DEPTH_BUFFER_BIT) && c->depth) {
    s->depth = (int32_t *)malloc(n * 4 + 4);
    if (s->depth) sgl_read_depth(c, s->x, s->y, s->w, s->h, s->depth);
    ok = ok && s->depth;
  }
  if ((mask & GL_STENCIL_BUFFER_BIT) && c->stencil) {
    s->stencil = (int32_t *)malloc(n * 4 + 4);
    if (s->stencil) read_stencil(c, s->x, s->y, s->w, s->h, s->stencil);
    ok = ok && s->stencil;
  }
  sgl_fb_read_end(c, &sw);
  if (!ok) {
    blit_free(s);
    sgl_error(GL_OUT_OF_MEMORY);
  }
  return ok;
}

/* Gives the color of s at the point sx, sy of the read framebuffer.
 * Parameters:
 *   linear  1 for GL_LINEAR: the average of the 4 nearest pixels, by
 *           their distance. 0 for GL_NEAREST: the pixel at the point.
 *   texel   gets the 8-bit color.
 *   wv      gets the float or integer color, when s has one.
 * The pixels at the edges of the rectangle of s continue outside it. */
static void blit_color(const blit_src *s, double sx, double sy, int linear, uint32_t *texel, uint32_t wv[4]) {
  double u = sx - s->x, v = sy - s->y;
  int i0, j0, i1, j1, k;
  if (linear) {
    u -= 0.5;
    v -= 0.5;
  }
  i0 = (int)floor(u);
  j0 = (int)floor(v);
  i1 = i0 + 1;
  j1 = j0 + 1;
  i0 = i0 < 0 ? 0 : i0 >= s->w ? s->w - 1 : i0;
  j0 = j0 < 0 ? 0 : j0 >= s->h ? s->h - 1 : j0;
  if (!linear) {
    size_t at = (size_t)j0 * s->w + i0;
    *texel = s->color[at];
    if (s->wide) memcpy(wv, s->wide + at * 4, 16);
    return;
  }
  i1 = i1 < 0 ? 0 : i1 >= s->w ? s->w - 1 : i1;
  j1 = j1 < 0 ? 0 : j1 >= s->h ? s->h - 1 : j1;
  {
    /* The weights of the 4 pixels. */
    double fx = u - floor(u), fy = v - floor(v);
    size_t at[4];
    double wt[4];
    at[0] = (size_t)j0 * s->w + i0;
    at[1] = (size_t)j0 * s->w + i1;
    at[2] = (size_t)j1 * s->w + i0;
    at[3] = (size_t)j1 * s->w + i1;
    wt[0] = (1.0 - fx) * (1.0 - fy);
    wt[1] = fx * (1.0 - fy);
    wt[2] = (1.0 - fx) * fy;
    wt[3] = fx * fy;
    *texel = 0;
    for (k = 0; k < 4; k++) {
      /* Each byte of the 8-bit color: shift 0 is blue, 24 is alpha. */
      int shift = k * 8, p;
      double sum = 0.0;
      for (p = 0; p < 4; p++) sum += wt[p] * (double)((s->color[at[p]] >> shift) & 0xFF);
      *texel |= (uint32_t)(sum + 0.5) << shift;
    }
    if (s->wide)
      for (k = 0; k < 4; k++) {
        double sum = 0.0;
        GLfloat f;
        int p;
        for (p = 0; p < 4; p++) {
          memcpy(&f, &s->wide[at[p] * 4 + k], 4);
          sum += wt[p] * (double)f;
        }
        f = (GLfloat)sum;
        memcpy(&wv[k], &f, 4);
      }
  }
}

/* Gives the 8-bit color buffer of draw buffer k of c with its rowpixels,
 * or NULL when draw buffer k is GL_NONE. */
static uint32_t *draw_color(sgl_context *c, int k, long *rowpixels) {
  if (k == 0) {
    *rowpixels = c->rowpixels;
    return c->a.draw_buffers[0] != GL_NONE ? c->color : NULL;
  }
  *rowpixels = c->mrt_rowpixels[k];
  return k < c->mrt ? c->mrt_color[k] : NULL;
}

/* Tells if draw buffer k of c has integers. */
static int draw_is_int(const sgl_context *c, int k) {
  const sgl_wide_format *f = c->wide_draw[k].f;
  return f && (f->type == GL_INT || f->type == GL_UNSIGNED_INT);
}

/* Writes color texel (and wv, the float or integer color of s) to the
 * pixel at row (from the top) and x of each draw buffer of c. */
static void blit_put(sgl_context *c, const blit_src *s, long row, int x, uint32_t texel, const uint32_t wv[4]) {
  static const GLboolean all[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
  int k, i;
  for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++) {
    long rp;
    uint32_t *p = draw_color(c, k, &rp);
    const sgl_wide_draw *wd = &c->wide_draw[k];
    if (!p) continue;
    p += row * rp + x;
    if (wd->wide) {
      /* A float or integer buffer: the values of s, or the floats of the
       * 8-bit color. */
      uint32_t bits[4];
      if (s->wide) {
        memcpy(bits, wv, sizeof bits);
      } else {
        GLfloat f[4];
        f[0] = (GLfloat)((texel >> 16) & 0xFF) / 255.0f;
        f[1] = (GLfloat)((texel >> 8) & 0xFF) / 255.0f;
        f[2] = (GLfloat)(texel & 0xFF) / 255.0f;
        f[3] = (GLfloat)(texel >> 24) / 255.0f;
        memcpy(bits, f, sizeof bits);
      }
      sgl_wide_put(wd->f, wd->wide + (row * wd->rowpixels + x) * 4, p, bits, all, 0);
    } else {
      uint32_t v = texel;
      if (s->wide && !s->is_int) {
        /* The floats change to 8 bits, clamped to [0, 1]. */
        GLfloat f[4];
        for (i = 0; i < 4; i++) memcpy(&f[i], &wv[i], 4);
        v = ((uint32_t)to_byte(f[3]) << 24) | ((uint32_t)to_byte(f[0]) << 16) | ((uint32_t)to_byte(f[1]) << 8) |
            to_byte(f[2]);
      }
      *p = (*p & c->fmt_keep[k]) | (v & ~c->fmt_keep[k]);
    }
  }
}

/* Copies s to the rectangle dst (x0, y0, x1, y1) of the draw
 * framebuffer of c, from the rectangle src of the read framebuffer.
 * Only the scissor test applies. A pixel whose source is outside the
 * read framebuffer does not change. */
static void blit_write(sgl_context *c, const blit_src *s, const GLint src[4], const GLint dst[4], int linear) {
  int x0 = dst[0] < dst[2] ? dst[0] : dst[2], x1 = dst[0] < dst[2] ? dst[2] : dst[0];
  int y0 = dst[1] < dst[3] ? dst[1] : dst[3], y1 = dst[1] < dst[3] ? dst[3] : dst[1];
  double kx = (double)(src[2] - src[0]) / (double)(dst[2] - dst[0]);
  double ky = (double)(src[3] - src[1]) / (double)(dst[3] - dst[1]);
  int x, y;
  sgl_clip_rect(c, &x0, &y0, &x1, &y1);
  if (s->stencil && !sgl_need_stencil(c)) return;
  sgl_be_wait(c);
  for (y = y0; y < y1; y++) {
    /* The point of the read framebuffer at the center of the pixel. */
    double sy = src[1] + (y + 0.5 - dst[1]) * ky;
    long row = (long)(c->height - 1 - y);
    if (sy < 0.0 || sy >= (double)s->height) continue;
    for (x = x0; x < x1; x++) {
      double sx = src[0] + (x + 0.5 - dst[0]) * kx;
      int i, j;
      size_t at;
      if (sx < 0.0 || sx >= (double)s->width) continue;
      if (s->color) {
        uint32_t texel, wv[4];
        blit_color(s, sx, sy, linear, &texel, wv);
        blit_put(c, s, row, x, texel, wv);
      }
      if (!s->depth && !s->stencil) continue;
      /* The depth and the stencil use GL_NEAREST. */
      i = (int)floor(sx) - s->x;
      j = (int)floor(sy) - s->y;
      i = i < 0 ? 0 : i >= s->w ? s->w - 1 : i;
      j = j < 0 ? 0 : j >= s->h ? s->h - 1 : j;
      at = (size_t)j * s->w + i;
      if (s->depth && c->depth)
        c->depth[(size_t)row * c->width + x] = (sgl_depth_t)((uint32_t)s->depth[at] >> SGL_DEPTH_SHIFT);
      if (s->stencil) c->stencil[(size_t)row * c->width + x] = (uint8_t)s->stencil[at];
    }
  }
}

/* glBlitFramebuffer (OpenGL 3.0, GL_EXT_framebuffer_blit): copies the
 * rectangle src (srcX0, srcY0, srcX1, srcY1) of the read framebuffer to
 * the rectangle dst of the draw framebuffer, with a change of size. A
 * rectangle with x1 < x0 or y1 < y0 turns the image over.
 *   mask    GL_COLOR_BUFFER_BIT, GL_DEPTH_BUFFER_BIT and
 *           GL_STENCIL_BUFFER_BIT: the buffers to copy.
 *   filter  GL_NEAREST or GL_LINEAR (for the color only). */
void APIENTRY sgl_BlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0,
                                  GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter) {
  sgl_context *c = outside();
  const GLint src[4] = {srcX0, srcY0, srcX1, srcY1}, dst[4] = {dstX0, dstY0, dstX1, dstY1};
  blit_src s;
  int k;
  if (!c) return;
  if (mask & ~(GLbitfield)(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (filter != GL_NEAREST && filter != GL_LINEAR) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (filter == GL_LINEAR && (mask & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT))) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!sgl_fb_ready(c)) return;
  /* The draw framebuffer cannot have samples. */
  if (sgl_fb_samples(c)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  memset(&s, 0, sizeof s);
  s.x = srcX0 < srcX1 ? srcX0 : srcX1;
  s.y = srcY0 < srcY1 ? srcY0 : srcY1;
  s.w = srcX0 < srcX1 ? srcX1 - srcX0 : srcX0 - srcX1;
  s.h = srcY0 < srcY1 ? srcY1 - srcY0 : srcY0 - srcY1;
  if (!blit_read(c, mask, &s)) return;
  /* A read framebuffer with samples gives their average, with no change
   * of size or place. */
  if (s.samples && memcmp(src, dst, sizeof src) != 0) {
    sgl_error(GL_INVALID_OPERATION);
    blit_free(&s);
    return;
  }
  if (s.color) {
    /* Integers go only to integer buffers, with GL_NEAREST. */
    long rp;
    for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++)
      if (draw_color(c, k, &rp) && draw_is_int(c, k) != s.is_int) break;
    if (k < SGL_MAX_DRAW_BUFFERS || (s.is_int && filter == GL_LINEAR)) {
      sgl_error(GL_INVALID_OPERATION);
      blit_free(&s);
      return;
    }
  }
  if (s.w > 0 && s.h > 0 && srcX0 != srcX1 && dstX0 != dstX1 && dstY0 != dstY1)
    blit_write(c, &s, src, dst, filter == GL_LINEAR && !c->index_mode);
  blit_free(&s);
}

/* Does the work of glBitmap: draws a bitmap in the raster color at the
 * raster position, then moves the raster position. */
static void bitmap_rect(GLsizei w, GLsizei h, GLfloat xorig, GLfloat yorig, GLfloat xmove,
                         GLfloat ymove, const GLubyte *bitmap) {
  sgl_context *c = outside();
  if (!c) return;
  if (w < 0 || h < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!c->a.raster_valid) return;
  if (c->render_mode != GL_RENDER) {
    sgl_feedback_raster(c, (GLfloat)GL_BITMAP_TOKEN);
  } else if (bitmap && w > 0 && h > 0 && c->color) {
    uint8_t *bits = (uint8_t *)malloc((size_t)w * h);
    int x0 = (int)floorf(c->a.raster_pos[0] - xorig), y0 = (int)floorf(c->a.raster_pos[1] - yorig);
    uint32_t z = raster_z(c);
    GLfloat index[4];
    const GLfloat *color = c->a.raster_color;
    int x, y;
    if (!bits) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (c->index_mode) {
      index[0] = c->a.raster_index;
      index[1] = index[2] = index[3] = 0.0f;
      color = index;
    }
    sgl_unpack_index(&c->c.unpack, w, h, GL_BITMAP, bitmap, bits);
    for (y = 0; y < h; y++)
      for (x = 0; x < w; x++)
        if (bits[(size_t)y * w + x]) sgl_write_fragment(c, x0 + x, y0 + y, z, color);
    free(bits);
  }
  c->a.raster_pos[0] += xmove;
  c->a.raster_pos[1] += ymove;
}

/* glBitmap: draws a bitmap at the raster position. The fragment program, when it is on, runs for each
 * fragment (GL_ARB_fragment_program). */
void APIENTRY sgl_Bitmap(GLsizei w, GLsizei h, GLfloat xorig, GLfloat yorig, GLfloat xmove,
                         GLfloat ymove, const GLubyte *bitmap) {
  sgl_context *c = sgl_ctx;
  if (c->prim == SGL_NO_PRIM && !sgl_fb_ready(c)) return;
  /* OpenGL 3.0: conditional rendering can discard the command. */
  if (c->render_mode == GL_RENDER && sgl_cond_discard(c)) return;
  if (c->prim == SGL_NO_PRIM && c->render_mode == GL_RENDER && !sgl_program_pixels(c)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!sgl_pbo_unpack(c, (const void **)&bitmap, sgl_image_bytes(&c->c.unpack, w, h, GL_COLOR_INDEX, GL_BITMAP)))
    return;
  bitmap_rect(w, h, xorig, yorig, xmove, ymove, bitmap);
  c->fp = NULL;
}

/* glPolygonStipple: keeps the stipple pattern of the polygons. */
void APIENTRY sgl_PolygonStipple(const GLubyte *mask) {
  sgl_context *c = outside();
  uint8_t bits[32 * 32];
  int x, y;
  if (!c) return;
  if (!sgl_pbo_unpack(c, (const void **)&mask, sgl_image_bytes(&c->c.unpack, 32, 32, GL_COLOR_INDEX, GL_BITMAP)))
    return;
  sgl_unpack_index(&c->c.unpack, 32, 32, GL_BITMAP, mask, bits);
  for (y = 0; y < 32; y++) {
    uint32_t row = 0;
    for (x = 0; x < 32; x++)
      if (bits[y * 32 + x]) row |= 1u << x;
    c->a.stipple[y] = row;
  }
}

/* glGetPolygonStipple: gives the stipple pattern, packed as bits. */
void APIENTRY sgl_GetPolygonStipple(GLubyte *mask) {
  sgl_context *c = sgl_ctx;
  int x, y;
  if (!sgl_pbo_pack(c, (void **)&mask, 128)) return;
  memset(mask, 0, 128);
  for (y = 0; y < 32; y++)
    for (x = 0; x < 32; x++)
      if (c->a.stipple[y] & (1u << x)) mask[y * 4 + x / 8] |= (GLubyte)(0x80 >> (x & 7));
}
