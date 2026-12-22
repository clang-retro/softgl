/* texwide.c - the textures of OpenGL 3.0 with float and integer texels:
 * GL_ARB_texture_float (GL_RGBA32F, GL_RGBA16F, ...), the R and RG float
 * formats, GL_EXT_packed_float (GL_R11F_G11F_B10F),
 * GL_EXT_texture_shared_exponent (GL_RGB9_E5) and GL_EXT_texture_integer
 * (GL_RGBA8I, GL_RGBA32UI, ...).
 *
 * A level of such a format keeps two images:
 *
 * - sgl_level.wide: 4 words (R, G, B, A) for each texel, floats or
 *   integers, with the precision of the format. glGetTexImage reads it,
 *   and the samplers of GLSL and of the ARB programs filter it.
 * - sgl_level.texels: the usual 8-bit texels, with the values clamped to
 *   0 to 1 (an integer to 0 to 255). The fixed function samples it as
 *   any other texture, thus it does not get slower.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

/* The formats with wide texels. type is the precision of each value:
 * GL_FLOAT, GL_HALF_FLOAT, GL_R11F_G11F_B10F, GL_RGB9_E5, GL_INT or
 * GL_UNSIGNED_INT. bits is the size of a component (0 for the packed
 * float formats, which have their own sizes). */
static const sgl_wide_format kWide[] = {
    {GL_RGBA32F, GL_RGBA, GL_FLOAT, 32},
    {GL_RGB32F, GL_RGB, GL_FLOAT, 32},
    {GL_RG32F, GL_RG, GL_FLOAT, 32},
    {GL_R32F, GL_RED, GL_FLOAT, 32},
    {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 16},
    {GL_RGB16F, GL_RGB, GL_HALF_FLOAT, 16},
    {GL_RG16F, GL_RG, GL_HALF_FLOAT, 16},
    {GL_R16F, GL_RED, GL_HALF_FLOAT, 16},
    {GL_R11F_G11F_B10F, GL_RGB, GL_R11F_G11F_B10F, 0},
    {GL_RGB9_E5, GL_RGB, GL_RGB9_E5, 0},
    {GL_RGBA8I, GL_RGBA, GL_INT, 8},
    {GL_RGBA16I, GL_RGBA, GL_INT, 16},
    {GL_RGBA32I, GL_RGBA, GL_INT, 32},
    {GL_RGB8I, GL_RGB, GL_INT, 8},
    {GL_RGB16I, GL_RGB, GL_INT, 16},
    {GL_RGB32I, GL_RGB, GL_INT, 32},
    {GL_RG8I, GL_RG, GL_INT, 8},
    {GL_RG16I, GL_RG, GL_INT, 16},
    {GL_RG32I, GL_RG, GL_INT, 32},
    {GL_R8I, GL_RED, GL_INT, 8},
    {GL_R16I, GL_RED, GL_INT, 16},
    {GL_R32I, GL_RED, GL_INT, 32},
    {GL_RGBA8UI, GL_RGBA, GL_UNSIGNED_INT, 8},
    {GL_RGBA16UI, GL_RGBA, GL_UNSIGNED_INT, 16},
    {GL_RGBA32UI, GL_RGBA, GL_UNSIGNED_INT, 32},
    {GL_RGB8UI, GL_RGB, GL_UNSIGNED_INT, 8},
    {GL_RGB16UI, GL_RGB, GL_UNSIGNED_INT, 16},
    {GL_RGB32UI, GL_RGB, GL_UNSIGNED_INT, 32},
    {GL_RG8UI, GL_RG, GL_UNSIGNED_INT, 8},
    {GL_RG16UI, GL_RG, GL_UNSIGNED_INT, 16},
    {GL_RG32UI, GL_RG, GL_UNSIGNED_INT, 32},
    {GL_R8UI, GL_RED, GL_UNSIGNED_INT, 8},
    {GL_R16UI, GL_RED, GL_UNSIGNED_INT, 16},
    {GL_R32UI, GL_RED, GL_UNSIGNED_INT, 32},
};

/* Gives the wide format of internal format internal, or NULL when the
 * format has 8-bit texels only. */
const sgl_wide_format *sgl_wide_format_of(GLenum internal) {
  size_t i;
  for (i = 0; i < sizeof kWide / sizeof kWide[0]; i++)
    if (kWide[i].internal == internal) return &kWide[i];
  return NULL;
}

/* Tells if wide format f has integer texels. */
static int is_integer(const sgl_wide_format *f) { return f->type == GL_INT || f->type == GL_UNSIGNED_INT; }

/* Gives the number of components of base format base: 1 to 4. */
static int base_components(GLenum base) {
  return base == GL_RED ? 1 : base == GL_RG ? 2 : base == GL_RGB ? 3 : 4;
}

/* Clamps the integer v to the range of a signed (or, for unsigned, an
 * unsigned) integer of bits bits. An unsigned v keeps its bits as an
 * int32_t. */
static int32_t clamp_int(int32_t v, int bits, int is_unsigned) {
  if (bits >= 32) return v;
  if (is_unsigned) {
    uint32_t top = (1u << bits) - 1u;
    return (uint32_t)v > top ? (int32_t)top : v;
  } else {
    int32_t top = (int32_t)((1u << (bits - 1)) - 1u);
    return v > top ? top : (v < -top - 1 ? -top - 1 : v);
  }
}

/* Changes the floats v[0..2] (and v[3]) to the precision of float format
 * f: half floats, or the packed float formats. */
static void round_floats(const sgl_wide_format *f, GLfloat v[4]) {
  int k;
  switch (f->type) {
    case GL_HALF_FLOAT:
      for (k = 0; k < 4; k++) v[k] = sgl_half_to_float(sgl_float_to_half(v[k]));
      break;
    case GL_R11F_G11F_B10F: sgl_r11g11b10_unpack(sgl_r11g11b10_pack(v), v); break;
    case GL_RGB9_E5: sgl_rgb9e5_unpack(sgl_rgb9e5_pack(v), v); break;
    default: break;
  }
}

/* Gives a byte 0 to 255 for a value of a wide texel: v is a float 0 to 1
 * of a float texture, or the integer of an integer texture. */
static uint8_t wide_byte(const sgl_wide_format *f, uint32_t v) {
  if (f->type == GL_INT) {
    int32_t i = (int32_t)v;
    return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
  }
  if (f->type == GL_UNSIGNED_INT) return (uint8_t)(v > 255u ? 255u : v);
  {
    GLfloat x;
    memcpy(&x, &v, 4);
    return (uint8_t)(sgl_clamp01(x) * 255.0f + 0.5f);
  }
}

/* Gives the 8-bit texel of the wide texel w of format f. */
static uint32_t texel_of(const sgl_wide_format *f, const uint32_t *w) {
  uint8_t rgba[4];
  int k;
  for (k = 0; k < 4; k++) rgba[k] = wide_byte(f, w[k]);
  return sgl_texel(f->base, rgba);
}

/* Makes the 8-bit texel of texel i of level lv from its wide texel. */
static void make_texel(const sgl_level *lv, const sgl_wide_format *f, size_t i) {
  lv->texels[i] = texel_of(f, lv->wide + i * 4);
}

/* Writes a rectangle of w x h texels at x, y of image z of level lv from
 * pixels in format and type with the pixel store ps. Gives 0, or the
 * error. */
GLenum sgl_wide_store(sgl_level *lv, const sgl_pixelstore *ps, int x, int y, int z, int w, int h, GLenum format,
                      GLenum type, const void *pixels) {
  const sgl_wide_format *f = sgl_wide_format_of(lv->internal);
  int n = base_components(lv->base), i, j, k, ok;
  uint32_t *v;
  if (!f) return GL_INVALID_OPERATION;
  /* An integer texture takes integer pixels only, and the other way. */
  if (is_integer(f) != (sgl_integer_format(format) != 0)) return GL_INVALID_OPERATION;
  /* The values of the pixels: integers or floats, 4 for each pixel. */
  v = (uint32_t *)malloc((size_t)w * h * 16 + 16);
  if (!v) return GL_OUT_OF_MEMORY;
  ok = is_integer(f) ? sgl_unpack_rgbai(ps, w, h, format, type, pixels, (int32_t *)v)
                     : sgl_unpack_rgbaf(ps, w, h, format, type, pixels, (GLfloat *)v);
  if (!ok) {
    free(v);
    return GL_INVALID_ENUM;
  }
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      size_t at = ((size_t)z * lv->height + (size_t)(y + j)) * lv->width + (size_t)(x + i);
      uint32_t *src = v + ((size_t)j * w + i) * 4, *dst = lv->wide + at * 4;
      if (is_integer(f)) {
        for (k = 0; k < 4; k++) src[k] = (uint32_t)clamp_int((int32_t)src[k], f->bits, f->type == GL_UNSIGNED_INT);
      } else {
        round_floats(f, (GLfloat *)src);
      }
      /* The components that the format does not have read as 0, and
       * alpha as 1. */
      for (k = 0; k < 4; k++) dst[k] = k < n ? src[k] : 0;
      if (n < 4) {
        if (is_integer(f)) {
          dst[3] = 1;
        } else {
          GLfloat one = 1.0f;
          memcpy(&dst[3], &one, 4);
        }
      }
      make_texel(lv, f, at);
    }
  free(v);
  return 0;
}

/* Makes the wide texels of format f from the 8-bit texels that the
 * renderer changed (count texels). The renderer writes the wide texel
 * and its 8-bit texel when a fragment program draws into a float or
 * integer color buffer (sgl_wide_put); the other ways to draw (the
 * fixed function, glDrawPixels) change only the 8-bit texels. Thus a
 * texel whose 8-bit texel is not the one of its wide texel takes the
 * 8-bit values, with 8 bits of precision. */
void sgl_wide_sync(const sgl_wide_format *f, uint32_t *wide, const uint32_t *texels, size_t count) {
  size_t i;
  int k, n = base_components(f->base);
  static const int shift[4] = {16, 8, 0, 24};
  for (i = 0; i < count; i++) {
    if (texels[i] == texel_of(f, wide + i * 4)) continue;
    for (k = 0; k < n; k++) {
      uint32_t b = (texels[i] >> shift[k]) & 0xFF;
      if (is_integer(f)) {
        wide[i * 4 + k] = b;
      } else {
        GLfloat x = (GLfloat)b * (1.0f / 255.0f);
        memcpy(&wide[i * 4 + k], &x, 4);
      }
    }
  }
}

/* Writes a color into one texel of a float or integer color buffer and
 * its 8-bit texel.
 * Parameters:
 *   f      the format of the buffer.
 *   wide   the wide texel (4 words).
 *   texel  the 8-bit texel.
 *   v      the color: the bits of 4 floats, or 4 integers (the bits of
 *          a GLSL int or uint output).
 *   mask   the components to write (glColorMask).
 *   clamp  1 to clamp float values to [0, 1] (GL_CLAMP_FRAGMENT_COLOR).
 * An integer changes to the range of the format; a float changes to the
 * precision of the format. */
void sgl_wide_put(const sgl_wide_format *f, uint32_t *wide, uint32_t *texel, const uint32_t v[4],
                  const GLboolean mask[4], int clamp) {
  uint32_t w[4];
  int k, n = base_components(f->base);
  memcpy(w, wide, sizeof w);
  if (is_integer(f)) {
    for (k = 0; k < n; k++)
      if (mask[k]) w[k] = (uint32_t)clamp_int((int32_t)v[k], f->bits, f->type == GL_UNSIGNED_INT);
  } else {
    GLfloat x[4];
    memcpy(x, w, sizeof x);
    for (k = 0; k < n; k++)
      if (mask[k]) {
        memcpy(&x[k], &v[k], 4);
        if (clamp) x[k] = sgl_clamp01(x[k]);
      }
    round_floats(f, x);
    memcpy(w, x, sizeof w);
  }
  memcpy(wide, w, sizeof w);
  *texel = texel_of(f, w);
}

/* Makes the wide texels of level dst (nw x nh x nd) from level src: each
 * texel is the mean of a box of sx x sy x sz texels of src for a float
 * format, or the first texel of the box for an integer format. */
void sgl_wide_mipmap(const sgl_level *src, sgl_level *dst, int sx, int sy, int sz) {
  const sgl_wide_format *f = sgl_wide_format_of(src->internal);
  int nw = dst->width, nh = dst->height, nd = dst->depth, x, y, z, i, j, k, ch;
  if (!f || !src->wide) return;
  dst->wide = (uint32_t *)malloc((size_t)nw * nh * nd * 16);
  if (!dst->wide) return; /* the level keeps its 8-bit texels */
  for (z = 0; z < nd; z++)
    for (y = 0; y < nh; y++)
      for (x = 0; x < nw; x++) {
        uint32_t *out = dst->wide + (((size_t)z * nh + y) * nw + x) * 4;
        GLfloat sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (k = 0; k < sz; k++)
          for (j = 0; j < sy; j++)
            for (i = 0; i < sx; i++) {
              const uint32_t *p =
                  src->wide + (((size_t)(z * sz + k) * src->height + (size_t)(y * sy + j)) * src->width +
                               (size_t)(x * sx + i)) * 4;
              if (is_integer(f)) {
                if (i == 0 && j == 0 && k == 0) memcpy(out, p, 16);
              } else {
                for (ch = 0; ch < 4; ch++) {
                  GLfloat v;
                  memcpy(&v, &p[ch], 4);
                  sum[ch] += v;
                }
              }
            }
        if (!is_integer(f)) {
          for (ch = 0; ch < 4; ch++) sum[ch] /= (GLfloat)(sx * sy * sz);
          round_floats(f, sum);
          memcpy(out, sum, 16);
        }
      }
}

/* glGetTexImage of a level with wide texels into pixels, in format and
 * type with the pack store of c. Gives 0 when it did the work, or the
 * error. */
GLenum sgl_wide_get(sgl_context *c, const sgl_level *lv, GLenum format, GLenum type, void *pixels) {
  const sgl_wide_format *f = sgl_wide_format_of(lv->internal);
  int h = lv->height * lv->depth;
  if (!f || is_integer(f) != (sgl_integer_format(format) != 0)) return GL_INVALID_OPERATION;
  if (is_integer(f)) return sgl_pack_rgbai(c, lv->width, h, (const int32_t *)lv->wide, format, type, pixels);
  if (type == GL_UNSIGNED_INT_10F_11F_11F_REV || type == GL_UNSIGNED_INT_5_9_9_9_REV)
    return sgl_pack_packed_float(c, lv->width, h, (const GLfloat *)lv->wide, format, type, pixels);
  sgl_pack_rgbaf(c, lv->width, h, (const GLfloat *)lv->wide, format, type, pixels);
  return 0;
}

/* Gives the size in bits of component pname (GL_TEXTURE_RED_SIZE and
 * the others) of a level of wide format f, or -1 for another pname. */
int sgl_wide_size(const sgl_wide_format *f, GLenum base, GLenum pname) {
  int k, n = base_components(base);
  switch (pname) {
    case GL_TEXTURE_RED_SIZE: k = 0; break;
    case GL_TEXTURE_GREEN_SIZE: k = 1; break;
    case GL_TEXTURE_BLUE_SIZE: k = 2; break;
    case GL_TEXTURE_ALPHA_SIZE: k = 3; break;
    case GL_TEXTURE_LUMINANCE_SIZE: case GL_TEXTURE_INTENSITY_SIZE: return 0;
    case GL_TEXTURE_SHARED_SIZE: return f->type == GL_RGB9_E5 ? 5 : 0;
    default: return -1;
  }
  if (k >= n) return 0;
  if (f->type == GL_R11F_G11F_B10F) return k == 2 ? 10 : 11;
  if (f->type == GL_RGB9_E5) return 9;
  return f->bits;
}

/* Tells if a level of base format base has the component of the query
 * pname (GL_TEXTURE_RED_TYPE to GL_TEXTURE_INTENSITY_TYPE). */
static int has_component(GLenum base, GLenum pname) {
  switch (pname) {
    case GL_TEXTURE_RED_TYPE: return base == GL_RED || base == GL_RG || base == GL_RGB || base == GL_RGBA;
    case GL_TEXTURE_GREEN_TYPE: return base == GL_RG || base == GL_RGB || base == GL_RGBA;
    case GL_TEXTURE_BLUE_TYPE: return base == GL_RGB || base == GL_RGBA;
    case GL_TEXTURE_ALPHA_TYPE: return base == GL_RGBA || base == GL_ALPHA || base == GL_LUMINANCE_ALPHA;
    case GL_TEXTURE_LUMINANCE_TYPE: return base == GL_LUMINANCE || base == GL_LUMINANCE_ALPHA;
    case GL_TEXTURE_INTENSITY_TYPE: return base == GL_INTENSITY;
    default: return 0;
  }
}

/* Gives the type of the components of a level for
 * GL_TEXTURE_RED_TYPE and the others: GL_FLOAT, GL_INT,
 * GL_UNSIGNED_INT, GL_UNSIGNED_NORMALIZED (the 8-bit formats), or
 * GL_NONE for a component that the level does not have. */
GLenum sgl_texture_type(const sgl_level *lv, GLenum pname) {
  const sgl_wide_format *f = sgl_wide_format_of(lv->internal);
  if (!lv->texels) return GL_NONE;
  if (pname == GL_TEXTURE_DEPTH_TYPE) {
    if (lv->base != GL_DEPTH_COMPONENT) return GL_NONE;
    return lv->internal == GL_DEPTH_COMPONENT32F || lv->internal == GL_DEPTH32F_STENCIL8 ? GL_FLOAT
                                                                                          : GL_UNSIGNED_NORMALIZED;
  }
  if (!has_component(lv->base, pname)) return GL_NONE;
  if (!f) return GL_UNSIGNED_NORMALIZED;
  return is_integer(f) ? f->type : GL_FLOAT;
}

/* Sets texture parameter pname from n integers v (glTexParameterIiv and
 * glTexParameterIuiv). The border color of an integer texture is not
 * normalized: it becomes the floats of the integers. */
static void tex_parameter_ints(GLenum target, GLenum pname, const GLdouble *v, int n) {
  GLfloat f[4];
  int i;
  for (i = 0; i < n && i < 4; i++) f[i] = (GLfloat)v[i];
  sgl_TexParameterfv(target, pname, f);
}

/* Gives the number of values of texture parameter pname, 1 to 4. */
static int tex_count(GLenum pname) {
  int n = sgl_pname_count(pname);
  return n < 1 ? 1 : (n > 4 ? 4 : n);
}

/* glTexParameterIiv (OpenGL 3.0): sets a texture parameter from signed
 * integers. */
void APIENTRY sgl_TexParameterIiv(GLenum target, GLenum pname, const GLint *params) {
  GLdouble v[4];
  int i, n = tex_count(pname);
  for (i = 0; i < n; i++) v[i] = params[i];
  tex_parameter_ints(target, pname, v, n);
}

/* glTexParameterIuiv (OpenGL 3.0): sets a texture parameter from
 * unsigned integers. */
void APIENTRY sgl_TexParameterIuiv(GLenum target, GLenum pname, const GLuint *params) {
  GLdouble v[4];
  int i, n = tex_count(pname);
  for (i = 0; i < n; i++) v[i] = params[i];
  tex_parameter_ints(target, pname, v, n);
}

/* glGetTexParameterIiv (OpenGL 3.0): gives a texture parameter as
 * signed integers, the border color not normalized. */
void APIENTRY sgl_GetTexParameterIiv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i, n = tex_count(pname);
  sgl_GetTexParameterfv(target, pname, f);
  for (i = 0; i < n; i++) params[i] = (GLint)f[i];
}

/* glGetTexParameterIuiv (OpenGL 3.0): gives a texture parameter as
 * unsigned integers. */
void APIENTRY sgl_GetTexParameterIuiv(GLenum target, GLenum pname, GLuint *params) {
  GLfloat f[4];
  int i, n = tex_count(pname);
  sgl_GetTexParameterfv(target, pname, f);
  for (i = 0; i < n; i++) params[i] = f[i] < 0.0f ? 0u : (GLuint)f[i];
}
