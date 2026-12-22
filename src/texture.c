/* texture.c - the textures of the software OpenGL: texture objects,
 * images, parameters, the environment, coordinate generation and the
 * paletted textures of GL_EXT_paletted_texture.
 *
 * Texels are kept as 0xAARRGGBB. A luminance texel has the luminance in
 * red, green and blue; an intensity texel has it in all four.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>

#include "sgl.h"

/* Sets the parameters of a texture object to the values of the
 * specification. */
static void init_texture(sgl_texture *t, GLuint name, GLenum target) {
  memset(t, 0, sizeof *t);
  t->name = name;
  t->target = target;
  t->min_filter = GL_NEAREST_MIPMAP_LINEAR;
  t->mag_filter = GL_LINEAR;
  t->wrap_s = t->wrap_t = t->wrap_r = GL_REPEAT;
  if (target == GL_TEXTURE_RECTANGLE_ARB) {
    /* A rectangle texture has no mipmap and does not repeat. */
    t->min_filter = GL_LINEAR;
    t->wrap_s = t->wrap_t = t->wrap_r = GL_CLAMP_TO_EDGE;
  }
  t->max_level = 1000;
  t->min_lod = -1000.0f;
  t->max_lod = 1000.0f;
  t->priority = 1.0f;
  t->max_anisotropy = 1.0f;
  t->compare_mode = GL_NONE;
  t->compare_func = GL_LEQUAL;
  t->depth_mode = GL_LUMINANCE;
  t->palette_format = GL_RGBA;
  t->refs = 1;
}

/* Frees the buffers of level lv and sets them to NULL. The size and
 * the format stay. */
static void free_level(sgl_level *lv) {
  free(lv->texels);
  free(lv->indices);
  free(lv->compressed);
  free(lv->bordered);
  free(lv->stencil);
  free(lv->wide);
  lv->wide = NULL;
  lv->texels = NULL;
  lv->indices = NULL;
  lv->compressed = NULL;
  lv->bordered = NULL;
  lv->stencil = NULL;
  lv->compressed_size = 0;
}

/* Frees the images of a texture object. */
static void free_levels(sgl_texture *t) {
  int i;
  for (i = 0; i < SGL_MAX_TEXTURE_LEVELS; i++) free_level(&t->level[i]);
  if (t->faces) {
    int f;
    for (f = 0; f < 5; f++)
      for (i = 0; i < SGL_MAX_TEXTURE_LEVELS; i++) free_level(&t->faces[f][i]);
    free(t->faces);
    t->faces = NULL;
  }
}

/* Binds the default textures to all the texture units. */
static void bind_defaults(sgl_context *c) {
  int u;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    c->tex_1d[u] = &c->default_1d;
    c->tex_2d[u] = &c->default_2d;
    c->tex_3d[u] = &c->default_3d;
    c->tex_cube[u] = &c->default_cube;
    c->tex_rect[u] = &c->default_rect;
    c->tex_1d_array[u] = &c->default_1d_array;
    c->tex_2d_array[u] = &c->default_2d_array;
  }
}

/* Sets up the default textures of a new context. All the texture units
 * share them, as the specification tells. */
void sgl_texture_init(sgl_context *c) {
  init_texture(&c->default_1d, 0, GL_TEXTURE_1D);
  init_texture(&c->default_2d, 0, GL_TEXTURE_2D);
  init_texture(&c->default_3d, 0, GL_TEXTURE_3D);
  init_texture(&c->default_cube, 0, GL_TEXTURE_CUBE_MAP);
  init_texture(&c->default_rect, 0, GL_TEXTURE_RECTANGLE_ARB);
  init_texture(&c->default_1d_array, 0, GL_TEXTURE_1D_ARRAY);
  init_texture(&c->default_2d_array, 0, GL_TEXTURE_2D_ARRAY);
  bind_defaults(c);
}

/* Lets go of the textures that a context holds: its default textures
 * and its references to bound objects. */
void sgl_texture_release(sgl_context *c) {
  free_levels(&c->default_1d);
  free_levels(&c->default_2d);
  free_levels(&c->default_3d);
  free_levels(&c->default_cube);
  free_levels(&c->default_rect);
  free_levels(&c->default_1d_array);
  free_levels(&c->default_2d_array);
  bind_defaults(c);
}

/* Frees all the texture objects of a set of shared objects. */
void sgl_texture_free_all(sgl_shared *s) {
  int i;
  for (i = 0; i < 64; i++) {
    sgl_texture *t = s->textures[i];
    while (t) {
      sgl_texture *next = t->next;
      free_levels(t);
      free(t);
      t = next;
    }
    s->textures[i] = NULL;
  }
}

/* Finds a texture object by name, or gives NULL. */
sgl_texture *sgl_find_texture(sgl_shared *s, GLuint name) {
  sgl_texture *t = s->textures[name & 63];
  while (t && t->name != name) t = t->next;
  return t;
}

/* Gives the texture of texture unit u for the primitives: the cube map
 * when it is on, else the 3D texture, else the rectangle texture, else
 * the 2D texture, else the 1D texture, or NULL. */
sgl_texture *sgl_unit_texture(sgl_context *c, int u) {
  if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_CUBE_MAP)]) return c->tex_cube[u];
  if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_3D)]) return c->tex_3d[u];
  if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_RECTANGLE)]) return c->tex_rect[u];
  if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_2D)]) return c->tex_2d[u];
  if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_1D)]) return c->tex_1d[u];
  return NULL;
}

/* Gives the first level of a texture that is used (GL_TEXTURE_BASE_LEVEL),
 * or NULL when it has no image: then the unit acts as if its texture
 * is off. */
const sgl_level *sgl_base_level(const sgl_texture *t) {
  int b, f;
  if (!t || t->base_level >= SGL_MAX_TEXTURE_LEVELS || !t->level[t->base_level].texels) return NULL;
  b = t->base_level;
  if (t->target == GL_TEXTURE_CUBE_MAP) {
    /* A cube map needs the six faces, square and of one size. */
    if (!t->faces || t->level[b].width != t->level[b].height) return NULL;
    for (f = 0; f < 5; f++)
      if (!t->faces[f][b].texels || t->faces[f][b].width != t->level[b].width ||
          t->faces[f][b].height != t->level[b].height)
        return NULL;
  }
  return &t->level[b];
}

/* Gives the levels of face face (0 to 5: +X, -X, +Y, -Y, +Z, -Z) of a
 * texture, or NULL when the face has no levels. Face 0 is the levels of
 * a texture that is not a cube map. */
sgl_level *sgl_face_levels(sgl_texture *t, int face) {
  if (face <= 0) return t->level;
  return t->faces ? t->faces[face - 1] : NULL;
}

/* Gives the face (0 to 5) of a target of the images of a cube map, 0
 * for the other targets, or -1 for GL_TEXTURE_CUBE_MAP itself, which
 * has no images. */
/* Tells if target is the target of an image of a cube map face. */
static int is_face(GLenum target) {
  return target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
}

static int face_of(GLenum target) {
  if (is_face(target))
    return (int)(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
  return target == GL_TEXTURE_CUBE_MAP ? -1 : 0;
}

/* Gives the texture units that have a texture on, as bits (bit u for
 * unit u). In color index mode there are no textures. */
unsigned sgl_texture_units(const sgl_context *c) {
  unsigned m = 0;
  int u;
  if (c->index_mode) return 0;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++)
    if (c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_1D)] || c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_2D)] ||
        c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_3D)] || c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_CUBE_MAP)] ||
        c->a.enabled[SGL_UCAP(u, SGL_U_TEXTURE_RECTANGLE)])
      m |= 1u << u;
  return m;
}

/* Gives the bound texture of a target in the active texture unit, or
 * NULL for an invalid target. */
static sgl_texture *bound(sgl_context *c, GLenum target) {
  int u = c->a.active_texture;
  if (target == GL_TEXTURE_2D) return c->tex_2d[u];
  if (target == GL_TEXTURE_1D) return c->tex_1d[u];
  if (target == GL_TEXTURE_3D) return c->tex_3d[u];
  if (target == GL_TEXTURE_RECTANGLE_ARB) return c->tex_rect[u];
  if (target == GL_TEXTURE_1D_ARRAY) return c->tex_1d_array[u];
  if (target == GL_TEXTURE_2D_ARRAY) return c->tex_2d_array[u];
  if (target == GL_TEXTURE_CUBE_MAP || is_face(target))
    return c->tex_cube[u];
  return NULL;
}

/* Gives the base format of an internal format, or 0 for an invalid
 * one. */
static GLenum base_format(GLint internal) {
  switch (internal) {
    case 1: case GL_LUMINANCE: case GL_LUMINANCE4: case GL_LUMINANCE8: case GL_LUMINANCE12:
    case GL_LUMINANCE16:
      return GL_LUMINANCE;
    case 2: case GL_LUMINANCE_ALPHA: case GL_LUMINANCE4_ALPHA4: case GL_LUMINANCE6_ALPHA2:
    case GL_LUMINANCE8_ALPHA8: case GL_LUMINANCE12_ALPHA4: case GL_LUMINANCE12_ALPHA12:
    case GL_LUMINANCE16_ALPHA16:
      return GL_LUMINANCE_ALPHA;
    case 3: case GL_RGB: case GL_R3_G3_B2: case GL_RGB4: case GL_RGB5: case GL_RGB8:
    case GL_RGB10: case GL_RGB12: case GL_RGB16:
      return GL_RGB;
    case 4: case GL_RGBA: case GL_RGBA2: case GL_RGBA4: case GL_RGB5_A1: case GL_RGBA8:
    case GL_RGB10_A2: case GL_RGBA12: case GL_RGBA16:
      return GL_RGBA;
    case GL_ALPHA: case GL_ALPHA4: case GL_ALPHA8: case GL_ALPHA12: case GL_ALPHA16:
      return GL_ALPHA;
    case GL_INTENSITY: case GL_INTENSITY4: case GL_INTENSITY8: case GL_INTENSITY12:
    case GL_INTENSITY16:
      return GL_INTENSITY;
    case GL_COMPRESSED_ALPHA: return GL_ALPHA;
    case GL_COMPRESSED_LUMINANCE: return GL_LUMINANCE;
    case GL_COMPRESSED_LUMINANCE_ALPHA: return GL_LUMINANCE_ALPHA;
    case GL_COMPRESSED_INTENSITY: return GL_INTENSITY;
    case GL_COMPRESSED_RGB: case GL_COMPRESSED_RGB_S3TC_DXT1_EXT: case GL_COMPRESSED_RGB_FXT1_3DFX:
      return GL_RGB;
    case GL_COMPRESSED_RGBA_FXT1_3DFX: return GL_RGBA;
    case GL_COMPRESSED_RGBA: case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:
    case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
      return GL_RGBA;
    case GL_DEPTH_COMPONENT: case GL_DEPTH_COMPONENT16: case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32: case GL_DEPTH_COMPONENT32F:
    /* OpenGL 3.0: a depth-stencil texture is a depth texture with a
     * stencil value for each texel (sgl_level.stencil). */
    case GL_DEPTH_STENCIL: case GL_DEPTH24_STENCIL8: case GL_DEPTH32F_STENCIL8:
      return GL_DEPTH_COMPONENT;
    case GL_COLOR_INDEX1_EXT: case GL_COLOR_INDEX2_EXT: case GL_COLOR_INDEX4_EXT:
    case GL_COLOR_INDEX8_EXT: case GL_COLOR_INDEX12_EXT: case GL_COLOR_INDEX16_EXT:
      return GL_COLOR_INDEX;
    /* GL_EXT_texture_sRGB (OpenGL 2.1). */
    case GL_SRGB_EXT: case GL_SRGB8_EXT: case GL_COMPRESSED_SRGB_EXT: case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
      return GL_RGB;
    case GL_SRGB_ALPHA_EXT: case GL_SRGB8_ALPHA8_EXT: case GL_COMPRESSED_SRGB_ALPHA_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT: case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:
      return GL_RGBA;
    case GL_SLUMINANCE_EXT: case GL_SLUMINANCE8_EXT: case GL_COMPRESSED_SLUMINANCE_EXT:
      return GL_LUMINANCE;
    case GL_SLUMINANCE_ALPHA_EXT: case GL_SLUMINANCE8_ALPHA8_EXT: case GL_COMPRESSED_SLUMINANCE_ALPHA_EXT:
      return GL_LUMINANCE_ALPHA;
    /* GL_ARB_texture_rg and RGTC (OpenGL 3.0). */
    case GL_RED: case GL_R8: case GL_R16: case GL_COMPRESSED_RED: case GL_COMPRESSED_RED_RGTC1:
    case GL_COMPRESSED_SIGNED_RED_RGTC1:
      return GL_RED;
    case GL_RG: case GL_RG8: case GL_RG16: case GL_COMPRESSED_RG: case GL_COMPRESSED_RG_RGTC2:
    case GL_COMPRESSED_SIGNED_RG_RGTC2:
      return GL_RG;
    default:
      /* The float and integer formats (texwide.c). */
      return sgl_wide_format_of((GLenum)internal) ? sgl_wide_format_of((GLenum)internal)->base : 0;
  }
}

/* Tells if an internal format is an sRGB format (see sgl.h). */
int sgl_is_srgb(GLenum internal) { return internal >= GL_SRGB_EXT && internal <= GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT; }

/* Gives the S3TC format with the same blocks as an sRGB S3TC format,
 * or format for another format. */
static GLenum linear_s3tc(GLenum format) {
  switch (format) {
    case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT: return GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT: return GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT: return GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT: return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
    default: return format;
  }
}

/* Gives log2(n) when n is a power of two, or -1. */
static int log2_exact(int n) {
  int i = 0;
  if (n <= 0 || (n & (n - 1))) return -1;
  while ((1 << i) < n) i++;
  return i;
}

/* Tells if the internal format internal has stencil values. */
static int has_stencil(GLenum internal) {
  return internal == GL_DEPTH_STENCIL || internal == GL_DEPTH24_STENCIL8 || internal == GL_DEPTH32F_STENCIL8;
}

/* Tells if format is a pixel format of depths: GL_DEPTH_COMPONENT, or
 * GL_DEPTH_STENCIL (OpenGL 3.0). */
static int is_depth_format(GLenum format) { return format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL; }

/* Gives a texel of base format base from RGBA bytes p. */
uint32_t sgl_texel(GLenum base, const uint8_t *p) {
  switch (base) {
    case GL_LUMINANCE:
      return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[0] << 8) | p[0];
    case GL_LUMINANCE_ALPHA:
      return ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[0] << 8) | p[0];
    case GL_INTENSITY:
      return ((uint32_t)p[0] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[0] << 8) | p[0];
    case GL_ALPHA:
      return ((uint32_t)p[3] << 24) | 0x00FFFFFFu;
    case GL_RGB:
      return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
    case GL_RED:
      return 0xFF000000u | ((uint32_t)p[0] << 16);
    case GL_RG:
      return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8);
    default:
      return ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
  }
}

/* Makes the texels of a paletted level from its indices and a palette
 * of size entries. */
static void expand_with(sgl_level *lv, const uint32_t *pal, int size) {
  size_t i, n = (size_t)lv->width * lv->height * lv->depth;
  if (!lv->indices || !lv->texels) return;
  for (i = 0; i < n; i++) {
    int k = lv->indices[i];
    lv->texels[i] = k < size ? pal[k] : 0xFF000000u;
  }
}

/* Makes the texels of a paletted level from its indices and the
 * palette of the texture. When the texture shows the shared palette,
 * the next sgl_palette_sync makes all the levels again. */
static void expand_palette(sgl_texture *t, sgl_level *lv) {
  expand_with(lv, t->palette, t->palette_size);
  if (t->palette_shown != 0) t->palette_shown = ~0UL;
}

/* Makes the texels of all the paletted levels of a texture from a
 * palette of size entries in the internal format format. */
static void expand_all(sgl_texture *t, const uint32_t *pal, int size, GLenum base) {
  int i, f;
  if (base == 0 || base == GL_COLOR_INDEX) base = GL_RGBA;
  for (i = 0; i < SGL_MAX_TEXTURE_LEVELS; i++)
    if (t->level[i].indices) {
      t->level[i].base = base;
      expand_with(&t->level[i], pal, size);
    }
  if (t->faces)
    for (f = 0; f < 5; f++)
      for (i = 0; i < SGL_MAX_TEXTURE_LEVELS; i++)
        if (t->faces[f][i].indices) {
          t->faces[f][i].base = base;
          expand_with(&t->faces[f][i], pal, size);
        }
}

/* Gives the dimension that has the layers of an array texture of
 * target: 1 for a 1D array (the rows), 2 for a 2D array (the images), or
 * 0 for a texture that is not an array. The layers stay the same in all
 * the levels. */
static int layer_dim(GLenum target) {
  if (target == GL_TEXTURE_1D_ARRAY || target == GL_PROXY_TEXTURE_1D_ARRAY) return 1;
  if (target == GL_TEXTURE_2D_ARRAY || target == GL_PROXY_TEXTURE_2D_ARRAY) return 2;
  return 0;
}

/* Tells if the levels lv of a texture of target are all the levels of
 * a mipmap, from the base level b to the maximum level max. */
static int chain_complete(GLenum target, const sgl_level *lv, int b, int max) {
  int i, w, h, d, ld = layer_dim(target);
  if (b >= SGL_MAX_TEXTURE_LEVELS || !lv[b].texels) return 0;
  w = lv[b].width;
  h = lv[b].height;
  d = lv[b].depth;
  for (i = b + 1; i < SGL_MAX_TEXTURE_LEVELS && i <= max && (w > 1 || (h > 1 && ld != 1) || (d > 1 && ld != 2));
       i++) {
    w = w > 1 ? w / 2 : 1;
    h = h > 1 && ld != 1 ? h / 2 : h;
    d = d > 1 && ld != 2 ? d / 2 : d;
    if (!lv[i].texels || lv[i].width != w || lv[i].height != h || lv[i].depth != d) return 0;
  }
  return 1;
}

/* Computes if the texture has all the levels of a mipmap: for a cube
 * map, on all the faces. */
static void check_complete(sgl_texture *t) {
  int f;
  sgl_texture_touch(t);
  t->complete = chain_complete(t->target, t->level, t->base_level, t->max_level);
  if (t->target != GL_TEXTURE_CUBE_MAP || !t->complete) return;
  if (!t->faces) {
    t->complete = 0;
    return;
  }
  for (f = 0; f < 5; f++)
    if (!chain_complete(t->target, t->faces[f], t->base_level, t->max_level)) t->complete = 0;
}

/* Gives the pixel store of image z of a 3D image of rows of height h:
 * the rows of the image follow GL_UNPACK_SKIP_IMAGES and
 * GL_UNPACK_IMAGE_HEIGHT. For a 1D or 2D image (three is 0) it is ps. */
static sgl_pixelstore image_store(const sgl_pixelstore *ps, int three, int h, int z) {
  sgl_pixelstore p = *ps;
  if (three) p.skip_rows += (ps->skip_images + z) * (ps->image_height > 0 ? ps->image_height : h);
  return p;
}

/* Unpacks depth pixels (GL_DEPTH_COMPONENT or GL_DEPTH_STENCIL) into
 * the depth texels and the stencil values of level lv.
 * Parameters:
 *   ps, three  the pixel store, and 1 for an image of glTexImage3D.
 *   x, y, z    the place in lv of the first texel.
 *   w, h, d    the size of the rectangle in lv.
 *   bx, by     the border texels of the pixels at each side, which lv
 *              does not keep (the pixels are w + 2 bx wide).
 *   format, type, pixels  the pixels.
 * Gives 0, or the error: GL_OUT_OF_MEMORY or GL_INVALID_ENUM (type). */
static GLenum put_depth(sgl_context *c, sgl_level *lv, const sgl_pixelstore *ps, int three, int x, int y, int z, int w,
                        int h, int d, int bx, int by, GLenum format, GLenum type, const void *pixels) {
  int W = w + 2 * bx, H = h + 2 * by, j, k;
  uint32_t *dz = (uint32_t *)malloc((size_t)W * H * 4);
  uint8_t *st = format == GL_DEPTH_STENCIL ? (uint8_t *)malloc((size_t)W * H) : NULL;
  GLenum err = 0;
  if (!dz || (format == GL_DEPTH_STENCIL && !st)) err = GL_OUT_OF_MEMORY;
  for (k = 0; k < d && !err; k++) {
    sgl_pixelstore p = image_store(ps, three, H, k);
    int ok = st ? sgl_unpack_depth_stencil(c, &p, W, H, type, pixels, dz, SGL_TEX_DEPTH_MAX, st)
                : sgl_unpack_depth(c, &p, W, H, type, pixels, dz, SGL_TEX_DEPTH_MAX);
    if (!ok) {
      err = GL_INVALID_ENUM;
      break;
    }
    for (j = 0; j < h; j++) {
      size_t at = ((size_t)(z + k) * lv->height + (size_t)(y + j)) * lv->width + x, from = (size_t)(j + by) * W + bx;
      memcpy(lv->texels + at, dz + from, (size_t)w * 4);
      if (st) memcpy(lv->stencil + at, st + from, (size_t)w);
    }
  }
  free(dz);
  free(st);
  return err;
}

/* Tells if target is a target of glTexImage3D. */
static int is_3d(GLenum target) { return target == GL_TEXTURE_3D || target == GL_PROXY_TEXTURE_3D; }

/* Tells if the images of target have a depth: a 3D texture, or a 2D
 * array texture (its layers). */
static int has_depth(GLenum target) { return is_3d(target) || layer_dim(target) == 2; }

/* The dimensions of the convolution for a copy to a 3D texture: 2 in
 * glCopyTexSubImage3D, else 0. */
static int copy_dims;

/* Gives the dimensions of the convolution of the imaging subset for an
 * image of target: 1D for a 1D texture, none (3) for a 3D texture, else
 * 2D. */
static int image_dims(GLenum target) {
  if (copy_dims) return copy_dims;
  if (target == GL_TEXTURE_1D || target == GL_PROXY_TEXTURE_1D) return 1;
  return has_depth(target) || layer_dim(target) ? 3 : 2;
}

/* Gives in *w and *h the size of a color image of target after the
 * convolution: smaller with GL_REDUCE. */
static void reduced_size(sgl_context *c, GLenum target, GLenum format, int *w, int *h) {
  if (format == GL_COLOR_INDEX || format == GL_DEPTH_COMPONENT || format == GL_STENCIL_INDEX ||
      sgl_pixel_raw)
    return;
  sgl_imaging_reduced_size(c, image_dims(target), w, h);
}

/* Unpacks d images of W x H pixels of target to RGBA bytes rgba (W * H
 * * 4 bytes for each image). With GL_REDUCE, the images become smaller
 * (see reduced_size). Gives 0 for an invalid format or type. */
static int unpack_images(const sgl_pixelstore *ps, GLenum target, int W, int H, int d, GLenum format,
                         GLenum type, const void *pixels, uint8_t *rgba) {
  int z, ok = 1, three = has_depth(target);
  sgl_pixel_dims = image_dims(target);
  sgl_pixel_reduce = 1;
  for (z = 0; z < d && ok; z++) {
    sgl_pixelstore p = image_store(ps, three, H, z);
    if (!sgl_unpack_rgba8(&p, W, H, format, type, pixels, rgba + (size_t)z * W * H * 4)) ok = 0;
  }
  sgl_pixel_dims = 2;
  sgl_pixel_reduce = 0;
  return ok;
}

/* Unpacks d images of W x H color indices to bytes idx. */
static void unpack_index_images(const sgl_pixelstore *ps, int three, int W, int H, int d, GLenum type,
                                const void *pixels, uint8_t *idx) {
  int z;
  for (z = 0; z < d; z++) {
    sgl_pixelstore p = image_store(ps, three, H, z);
    sgl_unpack_index(&p, W, H, type, pixels, idx + (size_t)z * W * H);
  }
}

/* Makes the levels after the base level of face face of a texture from
 * the base level (GL_GENERATE_MIPMAP of OpenGL 1.4). Each texel of a
 * level is the mean of the 2, 4 or 8 texels of the level before. */
static void generate_mipmaps(sgl_texture *t, int face) {
  sgl_level *lv = sgl_face_levels(t, face);
  int i;
  sgl_texture_touch(t);
  if (!lv || t->base_level >= SGL_MAX_TEXTURE_LEVELS || !lv[t->base_level].texels) return;
  for (i = t->base_level; i + 1 < SGL_MAX_TEXTURE_LEVELS && i < t->max_level; i++) {
    const sgl_level *src = &lv[i];
    sgl_level *dst = &lv[i + 1];
    int w = src->width, h = src->height, d = src->depth, x, y, z;
    /* The layers of an array texture are not made smaller. */
    int ld = layer_dim(t->target);
    int sx = w > 1 ? 2 : 1, sy = h > 1 && ld != 1 ? 2 : 1, sz = d > 1 && ld != 2 ? 2 : 1, n = sx * sy * sz;
    /* n is 2, 4 or 8: the mean is a shift, without a 64-bit division. */
    int sh = (sx > 1) + (sy > 1) + (sz > 1);
    int nw = w / sx, nh = h / sy, nd = d / sz;
    uint32_t *out;
    if (n == 1) break;
    out = (uint32_t *)malloc((size_t)nw * nh * nd * 4);
    if (!out) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    for (z = 0; z < nd; z++)
      for (y = 0; y < nh; y++)
        for (x = 0; x < nw; x++) {
          /* The sums: of the four components, or of the depth. */
          uint32_t sum[4] = {0, 0, 0, 0};
          uint64_t dsum = 0;
          int i2, j2, k2, ch;
          for (k2 = 0; k2 < sz; k2++)
            for (j2 = 0; j2 < sy; j2++)
              for (i2 = 0; i2 < sx; i2++) {
                uint32_t v = src->texels[((size_t)(z * sz + k2) * h + (size_t)(y * sy + j2)) * w +
                                         (size_t)(x * sx + i2)];
                if (src->base == GL_DEPTH_COMPONENT) {
                  dsum += v;
                } else {
                  for (ch = 0; ch < 4; ch++) sum[ch] += (v >> (ch * 8)) & 0xFF;
                }
              }
          if (src->base == GL_DEPTH_COMPONENT) {
            out[((size_t)z * nh + y) * nw + x] = (uint32_t)(dsum >> sh);
          } else {
            uint32_t v = 0;
            for (ch = 0; ch < 4; ch++) v |= ((sum[ch] + (uint32_t)n / 2) >> sh) << (ch * 8);
            out[((size_t)z * nh + y) * nw + x] = v;
          }
        }
    /* A smaller level of a depth-stencil texture has no stencil. */
    free_level(dst);
    dst->texels = out;
    dst->width = nw;
    dst->height = nh;
    dst->depth = nd;
    dst->wlog = log2_exact(nw);
    dst->hlog = log2_exact(nh);
    dst->dlog = log2_exact(nd);
    dst->internal = src->internal;
    dst->base = src->base;
    dst->border = 0;
    sgl_wide_mipmap(src, dst, sx, sy, sz);
  }
  check_complete(t);
}

/* Makes the mipmap of face face of texture t again when the image of
 * level level changed and t has GL_GENERATE_MIPMAP. */
static void changed_level(sgl_texture *t, int face, int level) {
  if (t->generate_mipmap && level == t->base_level) generate_mipmaps(t, face);
}

/* Sets level lv of the bound texture of target to an image of w x h x d
 * pixels (d is 1 for a 1D or 2D texture). The border is in w, h and,
 * for a 3D texture, in d. Gives 1 on success. */
static int set_image(sgl_context *c, GLenum target, GLint level, GLint internal, int w, int h, int d,
                     GLint border, GLenum format, GLenum type, const void *pixels,
                     const sgl_pixelstore *ps) {
  sgl_texture *t;
  sgl_level *lv;
  GLenum base = base_format(internal);
  int three = has_depth(target), ld = layer_dim(target), db = is_3d(target) ? border : 0;
  /* A 1D image has no border rows: tb is the border above and below.
   * The layers of an array texture have no border. */
  int tb = target == GL_TEXTURE_1D || target == GL_PROXY_TEXTURE_1D || ld == 1 ? 0 : border;
  int wl = log2_exact(w - 2 * border), hl = log2_exact(h - 2 * tb), dl = log2_exact(d - 2 * db);
  int max = is_3d(target) ? SGL_MAX_3D_TEXTURE_SIZE : SGL_MAX_TEXTURE_SIZE;
  int hmax = ld == 1 ? SGL_MAX_ARRAY_TEXTURE_LAYERS : max, dmax = ld == 2 ? SGL_MAX_ARRAY_TEXTURE_LAYERS : max;
  int W, H, D = d, x, y, z, iw = w, ih = h;
  size_t n;
  /* The image of a gl call can be in the pixel unpack buffer. */
  if (ps == &c->c.unpack && !sgl_pbo_unpack(c, &pixels, sgl_image3d_bytes(ps, w, h, d, format, type))) return 0;
  /* The imaging subset: with GL_REDUCE, the image after the convolution
   * is smaller, and that size is the size of the texture. A float or
   * integer texture takes its pixels with no pixel transfer. */
  if (base != GL_COLOR_INDEX && base != GL_DEPTH_COMPONENT && !sgl_wide_format_of((GLenum)internal)) {
    reduced_size(c, target, format, &w, &h);
    wl = log2_exact(w - 2 * border);
    hl = log2_exact(h - 2 * tb);
  }
  W = w;
  H = h;
  /* GL_ARB_texture_non_power_of_two: a size is not always a power of
   * two (then its log is -1). */
  if (level < 0 || level >= SGL_MAX_TEXTURE_LEVELS || border < 0 || border > 1 || w - 2 * border < 1 ||
      h - 2 * tb < 1 || d - 2 * db < 1 || w > max + 2 || h > hmax + 2 || d > dmax + 2 || (ld && border)) {
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if ((is_face(target) || target == GL_PROXY_TEXTURE_CUBE_MAP) && (w != h || w > SGL_MAX_CUBE_MAP_SIZE + 2)) {
    /* The faces of a cube map are square. */
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if ((target == GL_TEXTURE_RECTANGLE_ARB || target == GL_PROXY_TEXTURE_RECTANGLE_ARB) &&
      (level != 0 || border != 0)) {
    /* A rectangle texture has one level and no border. */
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if (target == GL_PROXY_TEXTURE_2D || target == GL_PROXY_TEXTURE_1D || target == GL_PROXY_TEXTURE_3D ||
      target == GL_PROXY_TEXTURE_CUBE_MAP || target == GL_PROXY_TEXTURE_RECTANGLE_ARB ||
      target == GL_PROXY_TEXTURE_1D_ARRAY || target == GL_PROXY_TEXTURE_2D_ARRAY)
    return 1;
  t = bound(c, target);
  if (!t || face_of(target) < 0) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  if (t->immutable_levels) {
    /* The levels of glTexStorage2D cannot change size or format. */
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  if (face_of(target) > 0 && !t->faces) {
    t->faces = (sgl_level(*)[SGL_MAX_TEXTURE_LEVELS])calloc(5, sizeof *t->faces);
    if (!t->faces) {
      sgl_error(GL_OUT_OF_MEMORY);
      return 0;
    }
  }
  if (!base) {
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if (sgl_format_components(format) == 0) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  /* A depth texture takes depth pixels only. It is 1D or 2D (OpenGL
   * 1.4), a rectangle, an array or a cube map (OpenGL 3.0), not 3D. */
  /* GL_DEPTH_STENCIL pixels need a depth-stencil format. The other way,
   * a depth-stencil texture takes GL_DEPTH_COMPONENT pixels (the stencil
   * values become 0), which glCopyTexImage uses. */
  if ((base == GL_DEPTH_COMPONENT) != is_depth_format(format) ||
      (format == GL_DEPTH_STENCIL && !has_stencil((GLenum)internal)) ||
      (base == GL_DEPTH_COMPONENT && is_3d(target))) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  /* Integer pixels go only into an integer texture. A float or integer
   * texture has no border. */
  if (sgl_wide_format_of((GLenum)internal)) {
    const sgl_wide_format *wf = sgl_wide_format_of((GLenum)internal);
    if (border != 0) {
      sgl_error(GL_INVALID_VALUE);
      return 0;
    }
    if ((wf->type == GL_INT || wf->type == GL_UNSIGNED_INT) != (sgl_integer_format(format) != 0)) {
      sgl_error(GL_INVALID_OPERATION);
      return 0;
    }
  } else if (sgl_integer_format(format)) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  /* The border texels are dropped: the texture is the inside. */
  w -= 2 * border;
  h -= 2 * tb;
  d -= 2 * db;
  lv = &sgl_face_levels(t, face_of(target))[level];
  n = (size_t)w * h * d;
  free_level(lv);
  lv->texels = (uint32_t *)malloc(n * 4);
  /* A depth-stencil level keeps a stencil value for each texel. */
  if (lv->texels && has_stencil((GLenum)internal)) lv->stencil = (uint8_t *)calloc(n ? n : 1, 1);
  if (!lv->texels || (has_stencil((GLenum)internal) && !lv->stencil)) {
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  lv->width = w;
  lv->height = h;
  lv->depth = d;
  lv->wlog = wl;
  lv->hlog = hl;
  lv->dlog = dl;
  lv->internal = (GLenum)internal;
  lv->border = border;
  if (base == GL_COLOR_INDEX) {
    lv->base = base_format((GLint)t->palette_format);
    if (lv->base == 0 || lv->base == GL_COLOR_INDEX) lv->base = GL_RGBA;
    lv->indices = (uint8_t *)malloc(n ? n : 1);
    if (!lv->indices) {
      sgl_error(GL_OUT_OF_MEMORY);
      return 0;
    }
    if (pixels) {
      uint8_t *all = (uint8_t *)malloc((size_t)W * H * D);
      if (!all) {
        sgl_error(GL_OUT_OF_MEMORY);
        return 0;
      }
      unpack_index_images(ps, three, W, H, D, type, pixels, all);
      for (z = 0; z < d; z++)
        for (y = 0; y < h; y++)
          memcpy(lv->indices + ((size_t)z * h + y) * w,
                 all + (((size_t)(z + db) * H + y + tb) * W + border), (size_t)w);
      free(all);
    } else {
      memset(lv->indices, 0, n);
    }
    expand_palette(t, lv);
  } else if (base == GL_DEPTH_COMPONENT) {
    lv->base = base;
    if (pixels) {
      GLenum err = put_depth(c, lv, ps, three, 0, 0, 0, w, h, d, border, tb, format, type, pixels);
      if (err) {
        sgl_error(err);
        return 0;
      }
    } else {
      memset(lv->texels, 0, n * 4);
    }
  } else if (sgl_wide_format_of((GLenum)internal)) {
    /* A float or integer texture (texwide.c) keeps its values and the
     * 8-bit texels. */
    lv->base = base;
    lv->wide = (uint32_t *)calloc(n ? n : 1, 16);
    if (!lv->wide) {
      sgl_error(GL_OUT_OF_MEMORY);
      return 0;
    }
    memset(lv->texels, 0, n * 4);
    for (z = 0; z < d && pixels; z++) {
      sgl_pixelstore p = image_store(ps, three, h, z);
      GLenum err = sgl_wide_store(lv, &p, 0, 0, z, w, h, format, type, pixels);
      if (err) {
        sgl_error(err);
        return 0;
      }
    }
  } else {
    lv->base = base;
    if (pixels) {
      uint8_t *rgba = (uint8_t *)malloc((size_t)iw * ih * D * 4);
      if (!rgba) {
        sgl_error(GL_OUT_OF_MEMORY);
        return 0;
      }
      if (!unpack_images(ps, target, iw, ih, D, format, type, pixels, rgba)) {
        free(rgba);
        sgl_error(GL_INVALID_ENUM);
        return 0;
      }
      for (z = 0; z < d; z++)
        for (y = 0; y < h; y++) {
          const uint8_t *src = rgba + (((size_t)(z + db) * H + y + tb) * W + border) * 4;
          uint32_t *dst = lv->texels + ((size_t)z * h + y) * w;
          for (x = 0; x < w; x++, src += 4) dst[x] = sgl_texel(base, src);
        }
      if (border && !three) {
        /* Keep the border texels for GL_CLAMP. */
        size_t i, all = (size_t)W * H;
        lv->bordered = (uint32_t *)malloc(all * 4);
        if (lv->bordered)
          for (i = 0; i < all; i++) lv->bordered[i] = sgl_texel(base, rgba + i * 4);
      }
      free(rgba);
    } else {
      memset(lv->texels, 0, n * 4);
    }
  }
  check_complete(t);
  changed_level(t, face_of(target), level);
  return 1;
}

/* glTexImage2D: sets a level of the 2D texture. */
void APIENTRY sgl_TexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                             GLint border, GLenum format, GLenum type, const void *pixels) {
  sgl_context *c = sgl_ctx;
  if (target != GL_TEXTURE_2D && target != GL_PROXY_TEXTURE_2D && target != GL_PROXY_TEXTURE_CUBE_MAP &&
      target != GL_TEXTURE_RECTANGLE_ARB && target != GL_PROXY_TEXTURE_RECTANGLE_ARB && !is_face(target) &&
      layer_dim(target) != 1) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_image(c, target, level, internal, w, h, 1, border, format, type, pixels, &c->c.unpack);
}

/* glTexStorage2D (OpenGL SC 2.0, GL_EXT_texture_storage): makes all
 * the levels of the bound 2D texture or cube map, with no texels, and
 * makes their size and format immutable. */
void APIENTRY sgl_TexStorage2D(GLenum target, GLsizei levels, GLenum internal, GLsizei w, GLsizei h) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t;
  GLenum format = base_format((GLint)internal) == GL_DEPTH_COMPONENT ? GL_DEPTH_COMPONENT : GL_RGBA;
  int l, f, faces = target == GL_TEXTURE_CUBE_MAP ? 6 : 1, big = w > h ? w : h, most = 1;
  if (target != GL_TEXTURE_2D && target != GL_TEXTURE_CUBE_MAP) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  while (big >> most) most++;
  if (levels < 1 || w < 1 || h < 1 || levels > most) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  t = bound(c, target);
  if (!t || t->name == 0 || t->immutable_levels) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!base_format((GLint)internal) || internal == GL_RGB || internal == GL_RGBA || internal == GL_ALPHA ||
      internal == GL_LUMINANCE || internal == GL_LUMINANCE_ALPHA) {
    /* The format must have a size. */
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (l = 0; l < levels; l++)
    for (f = 0; f < faces; f++) {
      GLenum face = faces == 6 ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)f : target;
      int lw = w >> l, lh = h >> l;
      if (!set_image(c, face, l, (GLint)internal, lw > 0 ? lw : 1, lh > 0 ? lh : 1, 1, 0, format,
                     format == GL_DEPTH_COMPONENT ? GL_UNSIGNED_INT : GL_UNSIGNED_BYTE, NULL, &sgl_tight_store))
        return;
    }
  t->immutable_levels = levels;
}

/* glTexImage1D: sets a level of the 1D texture (a 2D texture one texel
 * high). */
void APIENTRY sgl_TexImage1D(GLenum target, GLint level, GLint internal, GLsizei w, GLint border,
                             GLenum format, GLenum type, const void *pixels) {
  sgl_context *c = sgl_ctx;
  if (target != GL_TEXTURE_1D && target != GL_PROXY_TEXTURE_1D) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_image(c, target, level, internal, w, 1, 1, border, format, type, pixels,
            &c->c.unpack);
}

/* Changes texels [x, x + w) x [y, y + h) x [z, z + d) of level lv of
 * the bound texture of target. */
static void sub_image(sgl_context *c, GLenum target, GLint level, int x, int y, int z, int w, int h,
                      int d, GLenum format, GLenum type, const void *pixels,
                      const sgl_pixelstore *ps) {
  sgl_texture *t = bound(c, target);
  sgl_level *lv;
  /* The image of a gl call can be in the pixel unpack buffer. */
  if (ps == &c->c.unpack && !sgl_pbo_unpack(c, &pixels, sgl_image3d_bytes(ps, w, h, d, format, type))) return;
  if (t) sgl_texture_touch(t);
  int i, j, k, bx, by, three = has_depth(target), iw = w, ih = h;
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (level < 0 || level >= SGL_MAX_TEXTURE_LEVELS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (face_of(target) < 0 || !sgl_face_levels(t, face_of(target))) {
    sgl_error(face_of(target) < 0 ? GL_INVALID_ENUM : GL_INVALID_VALUE);
    return;
  }
  lv = &sgl_face_levels(t, face_of(target))[level];
  /* The imaging subset: with GL_REDUCE, the rectangle is the size of the
   * image after the convolution. */
  if (lv->base != GL_DEPTH_COMPONENT && !(lv->indices && format == GL_COLOR_INDEX) && !lv->wide)
    reduced_size(c, target, format, &w, &h);
  /* A level that keeps its border texels takes offsets from -border. */
  bx = lv->bordered ? lv->border : 0;
  by = lv->bordered && target != GL_TEXTURE_1D ? lv->border : 0;
  if (!lv->texels || x < -bx || y < -by || z < 0 || x + w > lv->width + bx ||
      y + h > lv->height + by || z + d > lv->depth) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (w <= 0 || h <= 0 || d <= 0) return;
  if ((lv->base == GL_DEPTH_COMPONENT) != is_depth_format(format) || (format == GL_DEPTH_STENCIL && !lv->stencil)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (lv->base == GL_DEPTH_COMPONENT) {
    GLenum err = put_depth(c, lv, ps, three, x, y, z, w, h, d, 0, 0, format, type, pixels);
    if (err) sgl_error(err);
  } else if (lv->wide) {
    /* A float or integer texture (texwide.c). */
    for (k = 0; k < d; k++) {
      sgl_pixelstore p = image_store(ps, three, h, k);
      GLenum err = sgl_wide_store(lv, &p, x, y, z + k, w, h, format, type, pixels);
      if (err) {
        sgl_error(err);
        return;
      }
    }
  } else if (sgl_integer_format(format)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  } else if (lv->indices && format == GL_COLOR_INDEX) {
    uint8_t *idx = (uint8_t *)malloc((size_t)w * h * d);
    if (!idx) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    unpack_index_images(ps, three, w, h, d, type, pixels, idx);
    for (k = 0; k < d; k++)
      for (j = 0; j < h; j++)
        memcpy(lv->indices + ((size_t)(z + k) * lv->height + y + j) * lv->width + x,
               idx + ((size_t)k * h + j) * w, (size_t)w);
    free(idx);
    expand_palette(t, lv);
  } else {
    uint8_t *rgba = (uint8_t *)malloc((size_t)iw * ih * d * 4);
    if (!rgba) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (!unpack_images(ps, target, iw, ih, d, format, type, pixels, rgba)) {
      free(rgba);
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    for (k = 0; k < d; k++)
      for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
          int tx = x + i, ty = y + j;
          uint32_t v = sgl_texel(lv->base, rgba + (((size_t)k * h + j) * w + i) * 4);
          if (lv->bordered)
            lv->bordered[(size_t)(ty + by) * (lv->width + 2 * bx) + tx + bx] = v;
          if (tx >= 0 && ty >= 0 && tx < lv->width && ty < lv->height)
            lv->texels[((size_t)(z + k) * lv->height + ty) * lv->width + tx] = v;
        }
    free(rgba);
  }
  changed_level(t, face_of(target), level);
}

/* glTexSubImage2D: changes a rectangle of a level of the 2D texture. */
void APIENTRY sgl_TexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                                GLenum format, GLenum type, const void *pixels) {
  if (target != GL_TEXTURE_2D && target != GL_TEXTURE_RECTANGLE_ARB && !is_face(target) &&
      target != GL_TEXTURE_1D_ARRAY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  sub_image(sgl_ctx, target, level, x, y, 0, w, h, 1, format, type, pixels, &sgl_ctx->c.unpack);
}

/* glTexSubImage1D: changes a span of a level of the 1D texture. */
void APIENTRY sgl_TexSubImage1D(GLenum target, GLint level, GLint x, GLsizei w, GLenum format,
                                GLenum type, const void *pixels) {
  if (target != GL_TEXTURE_1D) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  sub_image(sgl_ctx, target, level, x, 0, 0, w, 1, 1, format, type, pixels, &sgl_ctx->c.unpack);
}

/* Reads w x h pixels of the color buffer at x, y as RGBA bytes, rows
 * bottom first. The pixel transfer does not apply here: set_image and
 * sub_image apply it one time. */
static uint8_t *read_color(sgl_context *c, int x, int y, int w, int h) {
  uint8_t *p = (uint8_t *)malloc((size_t)w * h * 4 + 4);
  long pitch;
  const uint32_t *src;
  sgl_fb_swap s;
  int i, j;
  if (!p) return NULL;
  /* OpenGL 3.0: the pixels of the read framebuffer. */
  sgl_fb_read_begin(c, &s);
  sgl_be_wait(c);
  src = sgl_read_color(c, &pitch);
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      uint32_t v = 0;
      uint8_t *o = p + ((size_t)j * w + i) * 4;
      if (src && px >= 0 && py >= 0 && px < c->width && py < c->height)
        v = src[(long)(c->height - 1 - py) * pitch + px];
      o[0] = (uint8_t)(v >> 16);
      o[1] = (uint8_t)(v >> 8);
      o[2] = (uint8_t)v;
      o[3] = (uint8_t)(v >> 24);
    }
  sgl_fb_read_end(c, &s);
  return p;
}

/* Reads w x h values of the depth buffer at x, y as floats 0 to 1, rows
 * bottom first. */
static GLfloat *read_depth_floats(sgl_context *c, int x, int y, int w, int h) {
  size_t i, n = (size_t)w * h;
  int32_t *z = (int32_t *)malloc(n * 4 + 4);
  sgl_fb_swap s;
  if (!z) return NULL;
  sgl_fb_read_begin(c, &s);
  sgl_read_depth(c, x, y, w, h, z);
  sgl_fb_read_end(c, &s);
  for (i = 0; i < n; i++) {
    GLfloat f = (GLfloat)((double)(uint32_t)z[i] / (double)SGL_Z_MAX);
    memcpy(&z[i], &f, 4);
  }
  return (GLfloat *)z;
}

/* Tells if level level of the image of target is a depth texture. */
static int level_is_depth(sgl_context *c, GLenum target, GLint level) {
  sgl_texture *t = bound(c, target);
  const sgl_level *lv;
  if (!t || face_of(target) < 0 || level < 0 || level >= SGL_MAX_TEXTURE_LEVELS) return 0;
  lv = sgl_face_levels(t, face_of(target));
  return lv && lv[level].texels && lv[level].base == GL_DEPTH_COMPONENT;
}

/* Sets a level of a 1D or 2D texture of a depth format from the depth
 * buffer (OpenGL 1.4). */
static void copy_depth_image(sgl_context *c, GLenum target, GLint level, GLenum internal, GLint x,
                             GLint y, GLsizei w, GLsizei h, GLint border) {
  GLfloat *p = read_depth_floats(c, x, y, w, h);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  set_image(c, target, level, (GLint)internal, w, h, 1, border, GL_DEPTH_COMPONENT, GL_FLOAT, p,
            &sgl_tight_store);
  free(p);
}

/* Changes a rectangle of a depth texture from the depth buffer. */
static void copy_depth_sub(sgl_context *c, GLenum target, GLint level, GLint xoff, GLint yoff, GLint x,
                           GLint y, GLsizei w, GLsizei h) {
  GLfloat *p = read_depth_floats(c, x, y, w, h);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  sub_image(c, target, level, xoff, yoff, 0, w, h, 1, GL_DEPTH_COMPONENT, GL_FLOAT, p, &sgl_tight_store);
  free(p);
}

/* glCopyTexImage2D: sets a level of the 2D texture from the color
 * buffer, or from the depth buffer for a depth format. */
void APIENTRY sgl_CopyTexImage2D(GLenum target, GLint level, GLenum internal, GLint x, GLint y,
                                 GLsizei w, GLsizei h, GLint border) {
  sgl_context *c = sgl_ctx;
  uint8_t *p;
  if (!sgl_fb_read_ready(c)) return;
  if (has_depth(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (base_format((GLint)internal) == GL_DEPTH_COMPONENT) {
    copy_depth_image(c, target, level, internal, x, y, w, h, border);
    return;
  }
  p = read_color(c, x, y, w, h);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  set_image(c, target, level, (GLint)internal, w, h, 1, border, GL_RGBA, GL_UNSIGNED_BYTE, p,
            &sgl_tight_store);
  free(p);
}

/* glCopyTexImage1D: sets a level of the 1D texture from the color
 * buffer. */
void APIENTRY sgl_CopyTexImage1D(GLenum target, GLint level, GLenum internal, GLint x, GLint y,
                                 GLsizei w, GLint border) {
  sgl_context *c = sgl_ctx;
  uint8_t *p;
  if (!sgl_fb_read_ready(c)) return;
  if (has_depth(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (base_format((GLint)internal) == GL_DEPTH_COMPONENT) {
    copy_depth_image(c, target, level, internal, x, y, w, 1, border);
    return;
  }
  p = read_color(c, x, y, w, 1);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  set_image(c, target, level, (GLint)internal, w, 1, 1, border, GL_RGBA, GL_UNSIGNED_BYTE, p,
            &sgl_tight_store);
  free(p);
}

/* glCopyTexSubImage2D: changes a rectangle of the 2D texture from the
 * color buffer. */
void APIENTRY sgl_CopyTexSubImage2D(GLenum target, GLint level, GLint xoff, GLint yoff, GLint x,
                                    GLint y, GLsizei w, GLsizei h) {
  sgl_context *c = sgl_ctx;
  uint8_t *p;
  if (!sgl_fb_read_ready(c)) return;
  if (level_is_depth(c, target, level)) {
    copy_depth_sub(c, target, level, xoff, yoff, x, y, w, h);
    return;
  }
  p = read_color(c, x, y, w, h);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  sub_image(c, target, level, xoff, yoff, 0, w, h, 1, GL_RGBA, GL_UNSIGNED_BYTE, p, &sgl_tight_store);
  free(p);
}

/* glCopyTexSubImage1D: changes a span of the 1D texture from the color
 * buffer. */
void APIENTRY sgl_CopyTexSubImage1D(GLenum target, GLint level, GLint xoff, GLint x, GLint y,
                                    GLsizei w) {
  sgl_context *c = sgl_ctx;
  uint8_t *p;
  if (!sgl_fb_read_ready(c)) return;
  if (level_is_depth(c, target, level)) {
    copy_depth_sub(c, target, level, xoff, 0, x, y, w, 1);
    return;
  }
  p = read_color(c, x, y, w, 1);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  sub_image(c, target, level, xoff, 0, 0, w, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p, &sgl_tight_store);
  free(p);
}

/* glTexImage3D: sets a level of the 3D texture. */
void APIENTRY sgl_TexImage3D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                             GLsizei d, GLint border, GLenum format, GLenum type, const void *pixels) {
  sgl_context *c = sgl_ctx;
  if (!has_depth(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_image(c, target, level, internal, w, h, d, border, format, type, pixels, &c->c.unpack);
}

/* glTexSubImage3D: changes a box of a level of the 3D texture. */
void APIENTRY sgl_TexSubImage3D(GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei w,
                                GLsizei h, GLsizei d, GLenum format, GLenum type, const void *pixels) {
  if (target != GL_TEXTURE_3D && target != GL_TEXTURE_2D_ARRAY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  sub_image(sgl_ctx, target, level, x, y, z, w, h, d, format, type, pixels, &sgl_ctx->c.unpack);
}

/* glCopyTexSubImage3D: changes a rectangle of image z of the 3D texture
 * from the color buffer. */
void APIENTRY sgl_CopyTexSubImage3D(GLenum target, GLint level, GLint xoff, GLint yoff, GLint zoff,
                                    GLint x, GLint y, GLsizei w, GLsizei h) {
  sgl_context *c = sgl_ctx;
  uint8_t *p;
  if (!sgl_fb_read_ready(c)) return;
  if (target != GL_TEXTURE_3D && target != GL_TEXTURE_2D_ARRAY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  p = read_color(c, x, y, w, h);
  if (!p) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  /* The 2D convolution applies to the copy. */
  copy_dims = 2;
  sub_image(c, target, level, xoff, yoff, zoff, w, h, 1, GL_RGBA, GL_UNSIGNED_BYTE, p, &sgl_tight_store);
  copy_dims = 0;
  free(p);
}

/* glGetTexImage: gives a level of a texture. */
void APIENTRY sgl_GetTexImage(GLenum target, GLint level, GLenum format, GLenum type, void *pixels) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t = bound(c, target);
  const sgl_level *lv;
  if (!t || face_of(target) < 0 || level < 0 || level >= SGL_MAX_TEXTURE_LEVELS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_face_levels(t, face_of(target))) return;
  lv = &sgl_face_levels(t, face_of(target))[level];
  if (!lv->texels) return;
  if (!sgl_pbo_pack(c, &pixels,
                    sgl_image_bytes(is_depth_format(format) ? &sgl_tight_store : &c->c.pack, lv->width,
                                    lv->height * lv->depth, format, type)))
    return;
  if ((lv->base == GL_DEPTH_COMPONENT) != is_depth_format(format) || (format == GL_DEPTH_STENCIL && !lv->stencil)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (lv->wide) {
    /* A float or integer texture gives its values (texwide.c). */
    GLenum err = sgl_wide_get(c, lv, format, type, pixels);
    if (err) sgl_error(err);
    return;
  }
  if (sgl_integer_format(format)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (format == GL_DEPTH_STENCIL) {
    /* OpenGL 3.0: the depth and the stencil value of each texel. */
    if (type != GL_UNSIGNED_INT_24_8 && type != GL_FLOAT_32_UNSIGNED_INT_24_8_REV) {
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    sgl_pack_depth_stencil((size_t)lv->width * lv->height, type, lv->texels, SGL_TEX_DEPTH_MAX, lv->stencil, pixels);
    return;
  }
  if (format == GL_DEPTH_COMPONENT) {
    /* Depth as floats or unsigned integers, without the pack store, as
     * glReadPixels gives them. */
    size_t i, n = (size_t)lv->width * lv->height;
    for (i = 0; i < n; i++) {
      double v = (double)lv->texels[i] / (double)SGL_TEX_DEPTH_MAX;
      if (type == GL_FLOAT)
        ((GLfloat *)pixels)[i] = (GLfloat)v;
      else if (type == GL_UNSIGNED_INT)
        ((GLuint *)pixels)[i] = (GLuint)(v * 4294967295.0);
      else if (type == GL_UNSIGNED_SHORT)
        ((GLushort *)pixels)[i] = (GLushort)(v * 65535.0);
      else if (type == GL_UNSIGNED_BYTE)
        ((GLubyte *)pixels)[i] = (GLubyte)(v * 255.0);
      else {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
    }
    return;
  }
  /* The images of a 3D texture follow each other as rows. */
  sgl_pack_texels(c, lv->width, lv->height * lv->depth, lv->texels, format, type, pixels);
}

/* Tells if v is a wrap mode of GL_EXT_texture_mirror_clamp (the first
 * two are also those of GL_ATI_texture_mirror_once). */
static int mirror_clamp(GLenum v) {
  return v == GL_MIRROR_CLAMP_EXT || v == GL_MIRROR_CLAMP_TO_EDGE_EXT || v == GL_MIRROR_CLAMP_TO_BORDER_EXT;
}

/* glTexParameterfv: sets a parameter of the bound texture of target. */
void APIENTRY sgl_TexParameterfv(GLenum target, GLenum pname, const GLfloat *params) {
  sgl_texture *t = is_face(target) ? NULL : bound(sgl_ctx, target);
  GLenum v = sgl_enum(params[0]);
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  sgl_texture_touch(t);
  switch (pname) {
    case GL_TEXTURE_MIN_FILTER:
      if (v != GL_NEAREST && v != GL_LINEAR && v != GL_NEAREST_MIPMAP_NEAREST &&
          v != GL_LINEAR_MIPMAP_NEAREST && v != GL_NEAREST_MIPMAP_LINEAR && v != GL_LINEAR_MIPMAP_LINEAR) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (t->target == GL_TEXTURE_RECTANGLE_ARB && v != GL_NEAREST && v != GL_LINEAR) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      t->min_filter = v;
      break;
    case GL_TEXTURE_MAG_FILTER:
      if (v != GL_NEAREST && v != GL_LINEAR) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      t->mag_filter = v;
      break;
    case GL_TEXTURE_WRAP_S:
    case GL_TEXTURE_WRAP_T:
    case GL_TEXTURE_WRAP_R:
      if (v != GL_REPEAT && v != GL_CLAMP && v != GL_CLAMP_TO_EDGE && v != GL_CLAMP_TO_BORDER &&
          v != GL_MIRRORED_REPEAT && !mirror_clamp(v)) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (t->target == GL_TEXTURE_RECTANGLE_ARB && (v == GL_REPEAT || v == GL_MIRRORED_REPEAT || mirror_clamp(v))) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (pname == GL_TEXTURE_WRAP_S)
        t->wrap_s = v;
      else if (pname == GL_TEXTURE_WRAP_T)
        t->wrap_t = v;
      else
        t->wrap_r = v;
      break;
    case GL_TEXTURE_BASE_LEVEL:
    case GL_TEXTURE_MAX_LEVEL:
      if (params[0] < 0.0f) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      if (pname == GL_TEXTURE_BASE_LEVEL)
        t->base_level = (GLint)params[0];
      else
        t->max_level = (GLint)params[0];
      check_complete(t);
      break;
    case GL_TEXTURE_MIN_LOD: t->min_lod = params[0]; break;
    case GL_TEXTURE_MAX_LOD: t->max_lod = params[0]; break;
    case GL_TEXTURE_BORDER_COLOR: memcpy(t->border_color, params, sizeof t->border_color); break;
    case GL_TEXTURE_PRIORITY: t->priority = sgl_clamp01(params[0]); break;
    case GL_TEXTURE_LOD_BIAS: t->lod_bias = params[0]; break;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT:
      if (!(params[0] >= 1.0f)) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      t->max_anisotropy = params[0] > (GLfloat)SGL_MAX_ANISOTROPY ? (GLfloat)SGL_MAX_ANISOTROPY : params[0];
      break;
    case GL_GENERATE_MIPMAP:
      t->generate_mipmap = params[0] != 0.0f ? GL_TRUE : GL_FALSE;
      break;
    case GL_TEXTURE_CROP_RECT_OES: {
      /* GL_OES_draw_texture: the part of the texture of glDrawTex*OES. */
      int i;
      for (i = 0; i < 4; i++) t->crop[i] = (GLint)params[i];
      break;
    }
    case GL_TEXTURE_COMPARE_MODE:
      if (v != GL_NONE && v != GL_COMPARE_R_TO_TEXTURE) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      t->compare_mode = v;
      break;
    case GL_TEXTURE_COMPARE_FUNC:
      /* OpenGL 1.5 permits all eight functions; OpenGL 1.4 only
       * GL_LEQUAL and GL_GEQUAL. */
      if (v < GL_NEVER || v > GL_ALWAYS) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      t->compare_func = v;
      break;
    case GL_DEPTH_TEXTURE_MODE:
      if (v != GL_LUMINANCE && v != GL_INTENSITY && v != GL_ALPHA) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      t->depth_mode = v;
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetTexParameterfv: gives a parameter of the bound texture. */
void APIENTRY sgl_GetTexParameterfv(GLenum target, GLenum pname, GLfloat *params) {
  sgl_texture *t = is_face(target) ? NULL : bound(sgl_ctx, target);
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (pname) {
    case GL_TEXTURE_MIN_FILTER: params[0] = (GLfloat)t->min_filter; break;
    case GL_TEXTURE_MAG_FILTER: params[0] = (GLfloat)t->mag_filter; break;
    case GL_TEXTURE_WRAP_S: params[0] = (GLfloat)t->wrap_s; break;
    case GL_TEXTURE_WRAP_T: params[0] = (GLfloat)t->wrap_t; break;
    case GL_TEXTURE_WRAP_R: params[0] = (GLfloat)t->wrap_r; break;
    case GL_TEXTURE_BASE_LEVEL: params[0] = (GLfloat)t->base_level; break;
    case GL_TEXTURE_MAX_LEVEL: params[0] = (GLfloat)t->max_level; break;
    case GL_TEXTURE_MIN_LOD: params[0] = t->min_lod; break;
    case GL_TEXTURE_MAX_LOD: params[0] = t->max_lod; break;
    case GL_TEXTURE_BORDER_COLOR: memcpy(params, t->border_color, sizeof t->border_color); break;
    case GL_TEXTURE_PRIORITY: params[0] = t->priority; break;
    case GL_TEXTURE_RESIDENT: params[0] = 1.0f; break;
    case GL_TEXTURE_IMMUTABLE_FORMAT: params[0] = t->immutable_levels ? 1.0f : 0.0f; break;
    case GL_TEXTURE_IMMUTABLE_LEVELS: params[0] = (GLfloat)t->immutable_levels; break;
    case GL_TEXTURE_LOD_BIAS: params[0] = t->lod_bias; break;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT: params[0] = t->max_anisotropy; break;
    case GL_GENERATE_MIPMAP: params[0] = t->generate_mipmap ? 1.0f : 0.0f; break;
    case GL_TEXTURE_COMPARE_MODE: params[0] = (GLfloat)t->compare_mode; break;
    case GL_TEXTURE_COMPARE_FUNC: params[0] = (GLfloat)t->compare_func; break;
    case GL_DEPTH_TEXTURE_MODE: params[0] = (GLfloat)t->depth_mode; break;
    case GL_TEXTURE_CROP_RECT_OES: {
      int i;
      for (i = 0; i < 4; i++) params[i] = (GLfloat)t->crop[i];
      break;
    }
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetTexParameteriv: as glGetTexParameterfv, as integers. */
void APIENTRY sgl_GetTexParameteriv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i, n = sgl_pname_count(pname);
  sgl_GetTexParameterfv(target, pname, f);
  for (i = 0; i < n; i++)
    params[i] = pname == GL_TEXTURE_BORDER_COLOR ? (GLint)(f[i] * 2147483647.0f) : (GLint)f[i];
}

/* glGetTexLevelParameterfv: gives a value of a level of a texture. */
void APIENTRY sgl_GetTexLevelParameterfv(GLenum target, GLint level, GLenum pname, GLfloat *params) {
  GLint i;
  sgl_GetTexLevelParameteriv(target, level, pname, &i);
  params[0] = (GLfloat)i;
}

/* glGetTexLevelParameteriv: gives a value of a level of a texture. For
 * a proxy target the values are those of a texture that would fit. */
void APIENTRY sgl_GetTexLevelParameteriv(GLenum target, GLint level, GLenum pname, GLint *params) {
  sgl_context *c = sgl_ctx;
  const sgl_level *lv;
  sgl_texture *t;
  if (target == GL_PROXY_TEXTURE_2D || target == GL_PROXY_TEXTURE_1D || target == GL_PROXY_TEXTURE_RECTANGLE_ARB) {
    /* Every proxy image of a valid size fits. */
    params[0] = pname == GL_TEXTURE_WIDTH || pname == GL_TEXTURE_HEIGHT ? SGL_MAX_TEXTURE_SIZE
                : pname == GL_TEXTURE_DEPTH ? 1 : 0;
    return;
  }
  if (target == GL_PROXY_TEXTURE_3D) {
    params[0] = pname == GL_TEXTURE_WIDTH || pname == GL_TEXTURE_HEIGHT || pname == GL_TEXTURE_DEPTH
                    ? SGL_MAX_3D_TEXTURE_SIZE : 0;
    return;
  }
  if (target == GL_PROXY_TEXTURE_CUBE_MAP) {
    params[0] = pname == GL_TEXTURE_WIDTH || pname == GL_TEXTURE_HEIGHT ? SGL_MAX_CUBE_MAP_SIZE
                : pname == GL_TEXTURE_DEPTH ? 1 : 0;
    return;
  }
  t = bound(c, target);
  if (!t || face_of(target) < 0 || level < 0 || level >= SGL_MAX_TEXTURE_LEVELS) {
    sgl_error(t && face_of(target) < 0 ? GL_INVALID_ENUM : GL_INVALID_VALUE);
    return;
  }
  if (!sgl_face_levels(t, face_of(target))) {
    params[0] = pname == GL_TEXTURE_INTERNAL_FORMAT ? 1 : 0;
    return;
  }
  lv = &sgl_face_levels(t, face_of(target))[level];
  switch (pname) {
    case GL_TEXTURE_WIDTH: params[0] = lv->texels ? lv->width + 2 * lv->border : 0; break;
    case GL_TEXTURE_HEIGHT:
      params[0] = !lv->texels ? 0 : lv->height + (t->target == GL_TEXTURE_1D ? 0 : 2 * lv->border);
      break;
    case GL_TEXTURE_DEPTH:
      params[0] = !lv->texels ? 0 : lv->depth + (t->target == GL_TEXTURE_3D ? 2 * lv->border : 0);
      break;
    case GL_TEXTURE_BORDER: params[0] = lv->border; break;
    case GL_TEXTURE_COMPRESSED: params[0] = lv->texels && lv->compressed ? GL_TRUE : GL_FALSE; break;
    case GL_TEXTURE_COMPRESSED_IMAGE_SIZE:
      if (!lv->compressed) {
        sgl_error(GL_INVALID_OPERATION);
        return;
      }
      params[0] = (GLint)lv->compressed_size;
      break;
    case GL_TEXTURE_INTERNAL_FORMAT: params[0] = lv->texels ? (GLint)lv->internal : 1; break;
    case GL_TEXTURE_RED_SIZE: case GL_TEXTURE_GREEN_SIZE: case GL_TEXTURE_BLUE_SIZE:
    case GL_TEXTURE_ALPHA_SIZE: case GL_TEXTURE_LUMINANCE_SIZE: case GL_TEXTURE_INTENSITY_SIZE:
      params[0] = lv->texels && lv->base != GL_DEPTH_COMPONENT ? 8 : 0;
      if (lv->texels && sgl_wide_format_of(lv->internal)) {
        params[0] = sgl_wide_size(sgl_wide_format_of(lv->internal), lv->base, pname);
        break;
      }
      /* An R or RG texture has only red, or red and green. */
      if ((lv->base == GL_RED && pname != GL_TEXTURE_RED_SIZE) ||
          (lv->base == GL_RG && pname != GL_TEXTURE_RED_SIZE && pname != GL_TEXTURE_GREEN_SIZE))
        params[0] = 0;
      break;
    case GL_TEXTURE_DEPTH_SIZE:
      /* The texels keep 30 bits; the report is 24, the size that the
       * applications ask for. */
      params[0] = lv->texels && lv->base == GL_DEPTH_COMPONENT
                      ? (lv->internal == GL_DEPTH_COMPONENT32F || lv->internal == GL_DEPTH32F_STENCIL8 ? 32 : 24)
                      : 0;
      break;
    case GL_TEXTURE_STENCIL_SIZE: params[0] = lv->stencil ? 8 : 0; break;
    case GL_TEXTURE_SHARED_SIZE:
      params[0] = lv->texels && sgl_wide_format_of(lv->internal)
                      ? sgl_wide_size(sgl_wide_format_of(lv->internal), lv->base, pname)
                      : 0;
      break;
    case GL_TEXTURE_RED_TYPE: case GL_TEXTURE_GREEN_TYPE: case GL_TEXTURE_BLUE_TYPE: case GL_TEXTURE_ALPHA_TYPE:
    case GL_TEXTURE_LUMINANCE_TYPE: case GL_TEXTURE_INTENSITY_TYPE: case GL_TEXTURE_DEPTH_TYPE:
      params[0] = (GLint)sgl_texture_type(lv, pname);
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* Tells if v is a source of GL_COMBINE: GL_TEXTURE, GL_CONSTANT,
 * GL_PRIMARY_COLOR, GL_PREVIOUS or (GL_ARB_texture_env_crossbar) the
 * texture of a unit. */
static int valid_source(GLenum v) {
  return v == GL_TEXTURE || v == GL_CONSTANT || v == GL_PRIMARY_COLOR || v == GL_PREVIOUS ||
         (v >= GL_TEXTURE0 && v < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS);
}

/* Gives the member of the state of a unit that a GL_COMBINE parameter
 * of glTexEnv names, or NULL. *alpha tells if it is an alpha operand. */
static GLenum *combine_param(sgl_unit_attrib *u, GLenum pname, int *alpha) {
  *alpha = 0;
  switch (pname) {
    case GL_COMBINE_RGB: return &u->combine_rgb;
    case GL_COMBINE_ALPHA: *alpha = 1; return &u->combine_alpha;
    case GL_SOURCE0_RGB: case GL_SOURCE1_RGB: case GL_SOURCE2_RGB: return &u->src_rgb[pname - GL_SOURCE0_RGB];
    case GL_SOURCE0_ALPHA: case GL_SOURCE1_ALPHA: case GL_SOURCE2_ALPHA:
      return &u->src_alpha[pname - GL_SOURCE0_ALPHA];
    case GL_OPERAND0_RGB: case GL_OPERAND1_RGB: case GL_OPERAND2_RGB:
      return &u->op_rgb[pname - GL_OPERAND0_RGB];
    case GL_OPERAND0_ALPHA: case GL_OPERAND1_ALPHA: case GL_OPERAND2_ALPHA:
      *alpha = 1;
      return &u->op_alpha[pname - GL_OPERAND0_ALPHA];
    default: return NULL;
  }
}

/* glTexEnvfv: sets a parameter of the texture environment of the active
 * texture unit. */
void APIENTRY sgl_TexEnvfv(GLenum target, GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  sgl_unit_attrib *u = &c->a.unit[c->a.active_texture];
  GLenum v = sgl_enum(params[0]), *p;
  int alpha, ok;
  if (target == GL_TEXTURE_FILTER_CONTROL && pname == GL_TEXTURE_LOD_BIAS) {
    /* OpenGL 1.4: the bias of the level of detail of the unit. */
    u->lod_bias = params[0];
    return;
  }
  if (target == GL_POINT_SPRITE_ARB) {
    /* GL_ARB_point_sprite: the point sprite replaces the coordinates of
     * the unit. */
    if (pname != GL_COORD_REPLACE_ARB) {
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    c->a.coord_replace[c->a.active_texture] = params[0] != 0.0f;
    return;
  }
  if (target != GL_TEXTURE_ENV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (pname == GL_TEXTURE_ENV_MODE) {
    if (v == GL_REPLACE_EXT) v = GL_REPLACE; /* GL_EXT_texture */
    if (v != GL_MODULATE && v != GL_DECAL && v != GL_BLEND && v != GL_REPLACE && v != GL_ADD &&
        v != GL_COMBINE) {
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    u->env_mode = v;
  } else if (pname == GL_TEXTURE_ENV_COLOR) {
    int i;
    for (i = 0; i < 4; i++) u->env_color[i] = sgl_clamp01(params[i]);
  } else if (pname == GL_RGB_SCALE || pname == GL_ALPHA_SCALE) {
    if (params[0] != 1.0f && params[0] != 2.0f && params[0] != 4.0f) {
      sgl_error(GL_INVALID_VALUE);
      return;
    }
    if (pname == GL_RGB_SCALE)
      u->rgb_scale = params[0];
    else
      u->alpha_scale = params[0];
  } else if ((p = combine_param(u, pname, &alpha)) != NULL) {
    if (pname == GL_COMBINE_RGB || pname == GL_COMBINE_ALPHA)
      ok = v == GL_REPLACE || v == GL_MODULATE || v == GL_ADD || v == GL_ADD_SIGNED ||
           v == GL_INTERPOLATE || v == GL_SUBTRACT || v == GL_MODULATE_ADD_ATI ||
           v == GL_MODULATE_SIGNED_ADD_ATI || v == GL_MODULATE_SUBTRACT_ATI ||
           (pname == GL_COMBINE_RGB && (v == GL_DOT3_RGB || v == GL_DOT3_RGBA));
    else if (pname >= GL_SOURCE0_RGB && pname <= GL_SOURCE2_ALPHA)
      ok = valid_source(v);
    else
      ok = v == GL_SRC_ALPHA || v == GL_ONE_MINUS_SRC_ALPHA ||
           (!alpha && (v == GL_SRC_COLOR || v == GL_ONE_MINUS_SRC_COLOR));
    if (!ok) {
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    *p = v;
  } else
    sgl_error(GL_INVALID_ENUM);
}

/* glGetTexEnvfv: gives a parameter of the texture environment of the
 * active texture unit. */
void APIENTRY sgl_GetTexEnvfv(GLenum target, GLenum pname, GLfloat *params) {
  sgl_context *c = sgl_ctx;
  sgl_unit_attrib *u = &c->a.unit[c->a.active_texture];
  GLenum *p;
  int alpha;
  if (target == GL_TEXTURE_FILTER_CONTROL && pname == GL_TEXTURE_LOD_BIAS) {
    params[0] = u->lod_bias;
    return;
  }
  if (target == GL_POINT_SPRITE_ARB) {
    if (pname == GL_COORD_REPLACE_ARB)
      params[0] = c->a.coord_replace[c->a.active_texture] ? 1.0f : 0.0f;
    else
      sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (target != GL_TEXTURE_ENV) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (pname == GL_TEXTURE_ENV_MODE)
    params[0] = (GLfloat)u->env_mode;
  else if (pname == GL_TEXTURE_ENV_COLOR)
    memcpy(params, u->env_color, sizeof u->env_color);
  else if (pname == GL_RGB_SCALE)
    params[0] = u->rgb_scale;
  else if (pname == GL_ALPHA_SCALE)
    params[0] = u->alpha_scale;
  else if ((p = combine_param(u, pname, &alpha)) != NULL)
    params[0] = (GLfloat)*p;
  else
    sgl_error(GL_INVALID_ENUM);
}

/* glGetTexEnviv: as glGetTexEnvfv, as integers. */
void APIENTRY sgl_GetTexEnviv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i;
  sgl_GetTexEnvfv(target, pname, f);
  if (pname == GL_TEXTURE_ENV_COLOR)
    for (i = 0; i < 4; i++) params[i] = (GLint)(f[i] * 2147483647.0f);
  else
    params[0] = (GLint)f[0];
}

/* glTexGenfv: sets a parameter of the generation of a texture
 * coordinate. An eye plane is kept in eye coordinates. */
void APIENTRY sgl_TexGenfv(GLenum coord, GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  sgl_unit_attrib *u = &c->a.unit[c->a.active_texture];
  int i = (int)coord - GL_S;
  if (i < 0 || i > 3) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (pname) {
    case GL_TEXTURE_GEN_MODE: {
      GLenum m = sgl_enum(params[0]);
      if (m != GL_OBJECT_LINEAR && m != GL_EYE_LINEAR && (m != GL_SPHERE_MAP || i > 1) &&
          ((m != GL_NORMAL_MAP && m != GL_REFLECTION_MAP) || i > 2)) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      u->gen_mode[i] = m;
      break;
    }
    case GL_OBJECT_PLANE: memcpy(u->gen_object[i], params, 4 * sizeof(GLfloat)); break;
    case GL_EYE_PLANE: {
      const GLfloat *m;
      GLfloat *p = u->gen_eye[i];
      sgl_update_inverse(c);
      m = c->inv_modelview.m;
      p[0] = params[0] * m[0] + params[1] * m[1] + params[2] * m[2] + params[3] * m[3];
      p[1] = params[0] * m[4] + params[1] * m[5] + params[2] * m[6] + params[3] * m[7];
      p[2] = params[0] * m[8] + params[1] * m[9] + params[2] * m[10] + params[3] * m[11];
      p[3] = params[0] * m[12] + params[1] * m[13] + params[2] * m[14] + params[3] * m[15];
      break;
    }
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetTexGenfv: gives a parameter of the generation of a coordinate. */
void APIENTRY sgl_GetTexGenfv(GLenum coord, GLenum pname, GLfloat *params) {
  sgl_context *c = sgl_ctx;
  const sgl_unit_attrib *u = &c->a.unit[c->a.active_texture];
  int i = (int)coord - GL_S;
  if (i < 0 || i > 3) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (pname) {
    case GL_TEXTURE_GEN_MODE: params[0] = (GLfloat)u->gen_mode[i]; break;
    case GL_OBJECT_PLANE: memcpy(params, u->gen_object[i], 4 * sizeof(GLfloat)); break;
    case GL_EYE_PLANE: memcpy(params, u->gen_eye[i], 4 * sizeof(GLfloat)); break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetTexGendv: as glGetTexGenfv, as doubles. */
void APIENTRY sgl_GetTexGendv(GLenum coord, GLenum pname, GLdouble *params) {
  GLfloat f[4];
  int i, n = pname == GL_TEXTURE_GEN_MODE ? 1 : 4;
  sgl_GetTexGenfv(coord, pname, f);
  for (i = 0; i < n; i++) params[i] = f[i];
}

/* glGetTexGeniv: as glGetTexGenfv, as integers. */
void APIENTRY sgl_GetTexGeniv(GLenum coord, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i, n = pname == GL_TEXTURE_GEN_MODE ? 1 : 4;
  sgl_GetTexGenfv(coord, pname, f);
  for (i = 0; i < n; i++) params[i] = (GLint)f[i];
}

/* glGenTextures: gives n names that are not in use. */
void APIENTRY sgl_GenTextures(GLsizei n, GLuint *textures) {
  sgl_shared *s = sgl_ctx->shared;
  int i;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    while (sgl_find_texture(s, s->next_texture) || s->next_texture == 0) s->next_texture++;
    textures[i] = s->next_texture++;
  }
}

/* glBindTexture: makes a texture object the texture of target. A new
 * name makes a new object. */
void APIENTRY sgl_BindTexture(GLenum target, GLuint name) {
  sgl_context *c = sgl_ctx;
  sgl_shared *s = c->shared;
  sgl_texture *t;
  if (target != GL_TEXTURE_1D && target != GL_TEXTURE_2D && target != GL_TEXTURE_3D &&
      target != GL_TEXTURE_CUBE_MAP && target != GL_TEXTURE_RECTANGLE_ARB && !layer_dim(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (name == 0) {
    t = target == GL_TEXTURE_2D ? &c->default_2d
        : target == GL_TEXTURE_3D ? &c->default_3d
        : target == GL_TEXTURE_RECTANGLE_ARB ? &c->default_rect
        : target == GL_TEXTURE_1D_ARRAY ? &c->default_1d_array
        : target == GL_TEXTURE_2D_ARRAY ? &c->default_2d_array
        : target == GL_TEXTURE_CUBE_MAP ? &c->default_cube : &c->default_1d;
  } else {
    t = sgl_find_texture(s, name);
    if (!t) {
      t = (sgl_texture *)malloc(sizeof *t);
      if (!t) {
        sgl_error(GL_OUT_OF_MEMORY);
        return;
      }
      init_texture(t, name, target);
      t->next = s->textures[name & 63];
      s->textures[name & 63] = t;
    } else if (t->target != target) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  }
  if (target == GL_TEXTURE_2D)
    c->tex_2d[c->a.active_texture] = t;
  else if (target == GL_TEXTURE_3D)
    c->tex_3d[c->a.active_texture] = t;
  else if (target == GL_TEXTURE_CUBE_MAP)
    c->tex_cube[c->a.active_texture] = t;
  else if (target == GL_TEXTURE_RECTANGLE_ARB)
    c->tex_rect[c->a.active_texture] = t;
  else if (target == GL_TEXTURE_1D_ARRAY)
    c->tex_1d_array[c->a.active_texture] = t;
  else if (target == GL_TEXTURE_2D_ARRAY)
    c->tex_2d_array[c->a.active_texture] = t;
  else
    c->tex_1d[c->a.active_texture] = t;
}

/* glDeleteTextures: deletes texture objects. A bound one is unbound. */
void APIENTRY sgl_DeleteTextures(GLsizei n, const GLuint *textures) {
  sgl_context *c = sgl_ctx;
  sgl_shared *s = c->shared;
  int i, u;
  for (i = 0; i < n; i++) {
    GLuint name = textures[i];
    sgl_texture **pp, *t;
    if (name == 0) continue;
    pp = &s->textures[name & 63];
    while (*pp && (*pp)->name != name) pp = &(*pp)->next;
    t = *pp;
    if (!t) continue;
    *pp = t->next;
    for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
      if (c->tex_2d[u] == t) c->tex_2d[u] = &c->default_2d;
      if (c->tex_1d[u] == t) c->tex_1d[u] = &c->default_1d;
      if (c->tex_3d[u] == t) c->tex_3d[u] = &c->default_3d;
      if (c->tex_cube[u] == t) c->tex_cube[u] = &c->default_cube;
      if (c->tex_rect[u] == t) c->tex_rect[u] = &c->default_rect;
      if (c->tex_1d_array[u] == t) c->tex_1d_array[u] = &c->default_1d_array;
      if (c->tex_2d_array[u] == t) c->tex_2d_array[u] = &c->default_2d_array;
    }
    sgl_fb_texture_deleted(c, t);
    {
      /* While a framebuffer is bound, the back end is that of the window. */
      const sgl_backend *be = c->fbo ? c->win.be : c->be;
      void *user = c->fbo ? c->win.be_user : c->be_user;
      if (t->id && be && be->texture_deleted) be->texture_deleted(user, t->id);
    }
    free_levels(t);
    free(t);
  }
}

/* Makes the levels of the bound texture of target from its base level
 * (glGenerateMipmapEXT). A cube map gets the levels of all its faces. */
void sgl_texture_generate_mipmap(sgl_context *c, GLenum target) {
  sgl_texture *t = bound(c, target);
  int face;
  if (!t) return;
  if (target == GL_TEXTURE_CUBE_MAP)
    for (face = 0; face < 6; face++) generate_mipmaps(t, face);
  else
    generate_mipmaps(t, 0);
}

/* glIsTexture: tells if name is a texture object. */
GLboolean APIENTRY sgl_IsTexture(GLuint name) {
  return name && sgl_find_texture(sgl_ctx->shared, name) ? GL_TRUE : GL_FALSE;
}

/* glAreTexturesResident: all textures are in memory. */
GLboolean APIENTRY sgl_AreTexturesResident(GLsizei n, const GLuint *textures, GLboolean *residences) {
  int i;
  (void)textures;
  for (i = 0; i < n; i++) residences[i] = GL_TRUE;
  return GL_TRUE;
}

/* glPrioritizeTextures: keeps the priorities. */
void APIENTRY sgl_PrioritizeTextures(GLsizei n, const GLuint *textures, const GLclampf *priorities) {
  int i;
  for (i = 0; i < n; i++) {
    sgl_texture *t = sgl_find_texture(sgl_ctx->shared, textures[i]);
    if (t) t->priority = sgl_clamp01(priorities[i]);
  }
}

/* Sets entries [start, start + count) of the palette of a texture from
 * an image of count pixels. */
static void set_palette(sgl_texture *t, int start, int count, GLenum format, GLenum type,
                        const void *data) {
  uint8_t rgba[256 * 4];
  int i;
  sgl_texture_touch(t);
  if (start < 0 || count < 0 || start + count > 256) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!data || count == 0) return;
  if (!sgl_unpack_rgba8(&sgl_ctx->c.unpack, count, 1, format, type, data, rgba)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < count; i++) t->palette[start + i] = sgl_texel(base_format((GLint)t->palette_format), rgba + i * 4);
  if (t->palette_shown == 0) expand_all(t, t->palette, t->palette_size, base_format((GLint)t->palette_format));
}

/* Sets entries [start, start + count) of the shared palette
 * (GL_EXT_shared_texture_palette) from an image of count pixels. */
static void set_shared_palette(sgl_context *c, int start, int count, GLenum format, GLenum type,
                               const void *data) {
  uint8_t rgba[256 * 4];
  int i;
  if (start < 0 || count < 0 || start + count > 256) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!data || count == 0) return;
  if (!sgl_unpack_rgba8(&c->c.unpack, count, 1, format, type, data, rgba)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < count; i++)
    c->shared_palette[start + i] = sgl_texel(base_format((GLint)c->shared_palette_format), rgba + i * 4);
  c->shared_palette_serial = sgl_new_serial();
}

/* Makes the paletted textures of the units that are on show the correct
 * palette: the shared palette while GL_SHARED_TEXTURE_PALETTE_EXT is on,
 * else their own palette. glBegin calls it. */
void sgl_palette_sync(sgl_context *c) {
  unsigned long want = c->a.enabled[SGL_SHARED_TEXTURE_PALETTE] ? c->shared_palette_serial : 0;
  int u;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    sgl_texture *t;
    const sgl_level *lv;
    if (!(c->tex_units & (1u << u))) continue;
    t = sgl_unit_texture(c, u);
    lv = sgl_base_level(t);
    if (!lv || !lv->indices || t->palette_shown == want) continue;
    if (want)
      expand_all(t, c->shared_palette, c->shared_palette_size, base_format((GLint)c->shared_palette_format));
    else
      expand_all(t, t->palette, t->palette_size, base_format((GLint)t->palette_format));
    t->palette_shown = want;
    sgl_texture_touch(t);
  }
}

/* glColorTableEXT: sets the palette of the bound texture. For a proxy
 * target it only records the size, which is good up to 256. */
void APIENTRY sgl_ColorTableEXT(GLenum target, GLenum internal, GLsizei width, GLenum format,
                                GLenum type, const void *table) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t;
  int i;
  if (!sgl_pbo_unpack(c, &table, sgl_image_bytes(&c->c.unpack, width, 1, format, type))) return;
  if (sgl_imaging_target(target)) {
    sgl_imaging_color_table(target, internal, width, format, type, table);
    return;
  }
  if (width < 1 || width > 256 || (width & (width - 1))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (target == GL_PROXY_TEXTURE_2D || target == GL_PROXY_TEXTURE_1D) {
    c->proxy_palette_size = width;
    return;
  }
  if (target == GL_SHARED_TEXTURE_PALETTE_EXT) {
    c->shared_palette_format = internal;
    c->shared_palette_size = width;
    set_shared_palette(c, 0, width, format, type, table);
    return;
  }
  t = bound(c, target);
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  (void)i;
  t->palette_format = internal;
  t->palette_size = width;
  set_palette(t, 0, width, format, type, table);
}

/* glColorSubTableEXT: changes entries of the palette of the bound
 * texture. */
void APIENTRY sgl_ColorSubTableEXT(GLenum target, GLsizei start, GLsizei count, GLenum format,
                                   GLenum type, const void *data) {
  sgl_texture *t;
  if (!sgl_pbo_unpack(sgl_ctx, &data, sgl_image_bytes(&sgl_ctx->c.unpack, count, 1, format, type))) return;
  if (sgl_imaging_target(target)) {
    sgl_imaging_color_sub_table(target, start, count, format, type, data);
    return;
  }
  if (target == GL_SHARED_TEXTURE_PALETTE_EXT) {
    set_shared_palette(sgl_ctx, start, count, format, type, data);
    return;
  }
  t = bound(sgl_ctx, target);
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_palette(t, start, count, format, type, data);
}

/* glGetColorTableEXT: gives the palette of the bound texture. */
void APIENTRY sgl_GetColorTableEXT(GLenum target, GLenum format, GLenum type, void *data) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t;
  if (sgl_imaging_target(target)) {
    sgl_imaging_get_color_table(target, format, type, data);
    return;
  }
  if (target == GL_SHARED_TEXTURE_PALETTE_EXT) {
    if (!sgl_pbo_pack(c, &data, sgl_image_bytes(&c->c.pack, c->shared_palette_size, 1, format, type))) return;
    sgl_pack_texels(c, c->shared_palette_size, 1, c->shared_palette, format, type, data);
    return;
  }
  t = bound(c, target);
  if (!t) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, &data, sgl_image_bytes(&c->c.pack, t->palette_size, 1, format, type))) return;
  sgl_pack_texels(c, t->palette_size, 1, t->palette, format, type, data);
}

/* glGetColorTableParameterivEXT: gives a value of a palette. */
void APIENTRY sgl_GetColorTableParameterivEXT(GLenum target, GLenum pname, GLint *params) {
  sgl_context *c = sgl_ctx;
  int size;
  GLenum fmt = GL_RGBA;
  if (sgl_imaging_target(target)) {
    GLfloat f[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int k, n = pname == GL_COLOR_TABLE_SCALE || pname == GL_COLOR_TABLE_BIAS ? 4 : 1;
    sgl_imaging_get_color_table_parameter(target, pname, f);
    for (k = 0; k < n; k++) params[k] = (GLint)f[k];
    return;
  }
  if (target == GL_PROXY_TEXTURE_2D || target == GL_PROXY_TEXTURE_1D) {
    size = c->proxy_palette_size;
  } else if (target == GL_SHARED_TEXTURE_PALETTE_EXT) {
    size = c->shared_palette_size;
    fmt = c->shared_palette_format;
  } else {
    sgl_texture *t = bound(c, target);
    if (!t) {
      sgl_error(GL_INVALID_ENUM);
      return;
    }
    size = t->palette_size;
    fmt = t->palette_format;
  }
  switch (pname) {
    case GL_COLOR_TABLE_WIDTH_EXT: params[0] = size; break;
    case GL_COLOR_TABLE_FORMAT_EXT: params[0] = (GLint)fmt; break;
    case GL_COLOR_TABLE_RED_SIZE_EXT: case GL_COLOR_TABLE_GREEN_SIZE_EXT:
    case GL_COLOR_TABLE_BLUE_SIZE_EXT: case GL_COLOR_TABLE_ALPHA_SIZE_EXT:
      params[0] = 8;
      break;
    default: params[0] = 0; break;
  }
}

/* glGetColorTableParameterfvEXT: as glGetColorTableParameterivEXT. */
void APIENTRY sgl_GetColorTableParameterfvEXT(GLenum target, GLenum pname, GLfloat *params) {
  GLint i = 0;
  if (sgl_imaging_target(target)) {
    sgl_imaging_get_color_table_parameter(target, pname, params);
    return;
  }
  sgl_GetColorTableParameterivEXT(target, pname, &i);
  params[0] = (GLfloat)i;
}

/* Gives the texture unit of a name GL_TEXTURE0 + i, or -1 (with
 * GL_INVALID_ENUM) for a unit that the renderer does not have. */
static int unit_of(GLenum texture) {
  if (texture < GL_TEXTURE0 || texture >= GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) {
    sgl_error(GL_INVALID_ENUM);
    return -1;
  }
  return (int)(texture - GL_TEXTURE0);
}

/* glActiveTexture: sets the texture unit that the texture state
 * functions change. The texture matrix stack follows it. */
void APIENTRY sgl_ActiveTexture(GLenum texture) {
  sgl_context *c = sgl_ctx;
  int u = unit_of(texture);
  if (u < 0) return;
  if (c->stack == &c->texture[c->a.active_texture]) c->stack = &c->texture[u];
  c->a.active_texture = u;
}

/* glClientActiveTexture: sets the texture unit of the texture
 * coordinate array functions. */
void APIENTRY sgl_ClientActiveTexture(GLenum texture) {
  int u = unit_of(texture);
  if (u >= 0) sgl_ctx->c.client_active = u;
}

/* glMultiTexCoord4f: sets the current texture coordinates of a texture
 * unit. */
void APIENTRY sgl_MultiTexCoord4f(GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q) {
  int u = unit_of(target);
  GLfloat *v;
  if (u < 0) return;
  v = sgl_ctx->a.tex[u];
  v[0] = s;
  v[1] = t;
  v[2] = r;
  v[3] = q;
}

/* Gives the number of bytes of a block of a compressed format, or 0 for
 * a format that is not compressed. An S3TC block is 4 x 4 texels, an
 * FXT1 block is 8 x 4 texels. */
static int s3tc_block_bytes(GLenum format) {
  switch (linear_s3tc(format)) {
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT: return 8;
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT: return 16;
    case GL_COMPRESSED_RGB_FXT1_3DFX: case GL_COMPRESSED_RGBA_FXT1_3DFX: return 16;
    case GL_COMPRESSED_RED_RGTC1: case GL_COMPRESSED_SIGNED_RED_RGTC1: return 8;
    case GL_COMPRESSED_RG_RGTC2: case GL_COMPRESSED_SIGNED_RG_RGTC2: return 16;
    default: return 0;
  }
}

/* Gives the width in texels of a block of a compressed format: 8 for
 * FXT1, else 4. */
static int block_width(GLenum format) {
  format = linear_s3tc(format);
  return format == GL_COMPRESSED_RGB_FXT1_3DFX || format == GL_COMPRESSED_RGBA_FXT1_3DFX ? 8 : 4;
}

/* Gives the number of bytes of a compressed image of w x h pixels. */
static size_t s3tc_size(GLenum format, int w, int h) {
  int bw = block_width(format);
  return (size_t)((w + bw - 1) / bw) * (size_t)((h + 3) / 4) * (size_t)s3tc_block_bytes(format);
}

/* Gives n bits (n is not more than 16) of the 128-bit FXT1 block p from
 * bit pos. Bit 0 is bit 0 of byte 0. */
static unsigned fxt1_bits(const uint8_t *p, int pos, int n) {
  uint32_t v = (uint32_t)p[pos >> 3];
  if ((pos >> 3) + 1 < 16) v |= (uint32_t)p[(pos >> 3) + 1] << 8;
  if ((pos >> 3) + 2 < 16) v |= (uint32_t)p[(pos >> 3) + 2] << 16;
  return (unsigned)(v >> (pos & 7)) & ((1u << n) - 1);
}

/* Gives a 5-bit value as 0 to 255, rounded (as the FXT1 hardware does). */
static unsigned up5(unsigned v) { return (v * 255u + 15u) / 31u; }

/* Gives a 6-bit value as 0 to 255, rounded. */
static unsigned up6(unsigned v) { return (v * 255u + 31u) / 63u; }

/* Gives the value at step t of n from a to b, rounded. */
static unsigned fxt1_lerp(int n, int t, unsigned a, unsigned b) {
  return ((unsigned)(n - t) * a + (unsigned)t * b + (unsigned)n / 2) / (unsigned)n;
}

/* Gives in out the RGB of the 15-bit color (5 bits each of blue, green
 * and red) at bit pos of the FXT1 block p. */
static void fxt1_color(const uint8_t *p, int pos, unsigned out[3]) {
  out[2] = up5(fxt1_bits(p, pos, 5));
  out[1] = up5(fxt1_bits(p, pos + 5, 5));
  out[0] = up5(fxt1_bits(p, pos + 10, 5));
}

/* Decodes texel t (0 to 31) of the FXT1 block p into out (RGBA). Texels
 * 0 to 15 are the left 4 x 4 half, row by row; texels 16 to 31 are the
 * right half. The three high bits of the block select the mode:
 * 00x is CC_HI, 010 is CC_CHROMA, 011 is CC_ALPHA, 1xx is CC_MIXED. */
static void fxt1_texel(const uint8_t *p, int t, uint8_t out[4]) {
  unsigned mode = fxt1_bits(p, 125, 3), c0[3], c1[3], a0 = 255, a1 = 255, rgba[4] = {0, 0, 0, 0};
  int k;
  if (mode < 2) {
    /* CC_HI: 3-bit indices to 7 colors from two 15-bit colors; index 7
     * is transparent black. */
    unsigned i = fxt1_bits(p, t * 3, 3);
    if (i != 7) {
      fxt1_color(p, 96, c0);
      fxt1_color(p, 111, c1);
      for (k = 0; k < 3; k++) rgba[k] = fxt1_lerp(6, (int)i, c0[k], c1[k]);
      rgba[3] = 255;
    }
  } else if (mode == 2) {
    /* CC_CHROMA: 2-bit indices to four 15-bit colors. */
    fxt1_color(p, 64 + (int)fxt1_bits(p, t * 2, 2) * 15, c0);
    for (k = 0; k < 3; k++) rgba[k] = c0[k];
    rgba[3] = 255;
  } else if (mode == 3) {
    /* CC_ALPHA: three colors with alpha (5 bits each). */
    unsigned i = fxt1_bits(p, t * 2, 2);
    if (fxt1_bits(p, 124, 1)) {
      /* Interpolation between color 0 (left half) or color 2 (right
       * half) and color 1. */
      int first = t & 16 ? 2 : 0;
      fxt1_color(p, 64 + first * 15, c0);
      fxt1_color(p, 79, c1);
      a0 = up5(fxt1_bits(p, 109 + first * 5, 5));
      a1 = up5(fxt1_bits(p, 114, 5));
      for (k = 0; k < 3; k++) rgba[k] = fxt1_lerp(3, (int)i, c0[k], c1[k]);
      rgba[3] = fxt1_lerp(3, (int)i, a0, a1);
    } else if (i != 3) {
      /* The index selects one of the three colors; index 3 is
       * transparent black. */
      fxt1_color(p, 64 + (int)i * 15, c0);
      for (k = 0; k < 3; k++) rgba[k] = c0[k];
      rgba[3] = up5(fxt1_bits(p, 109 + (int)i * 5, 5));
    }
  } else {
    /* CC_MIXED: each half has two colors with a 6-bit green. The low
     * bit of the green of the second color is glsb; for the first color
     * it is glsb XOR the high bit of the index of the first texel. */
    unsigned i = fxt1_bits(p, t * 2, 2);
    int right = (t & 16) != 0, base = right ? 94 : 64;
    unsigned glsb = fxt1_bits(p, right ? 126 : 125, 1), selb = fxt1_bits(p, right ? 33 : 1, 1);
    unsigned g0 = fxt1_bits(p, base + 5, 5), g1 = fxt1_bits(p, base + 20, 5);
    fxt1_color(p, base, c0);
    fxt1_color(p, base + 15, c1);
    if (fxt1_bits(p, 124, 1)) {
      /* Three colors and transparent black (index 3). */
      c1[1] = up6((g1 << 1) | glsb);
      if (i != 3) {
        for (k = 0; k < 3; k++) rgba[k] = i == 0 ? c0[k] : i == 2 ? c1[k] : (c0[k] + c1[k]) / 2;
        rgba[3] = 255;
      }
    } else {
      c0[1] = up6((g0 << 1) | (glsb ^ selb));
      c1[1] = up6((g1 << 1) | glsb);
      for (k = 0; k < 3; k++) rgba[k] = fxt1_lerp(3, (int)i, c0[k], c1[k]);
      rgba[3] = 255;
    }
  }
  for (k = 0; k < 4; k++) out[k] = (uint8_t)rgba[k];
}

/* Gives the RGB bytes of a 5-6-5 color of S3TC. */
static void rgb565(unsigned v, uint8_t out[3]) {
  unsigned r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
  out[0] = (uint8_t)((r << 3) | (r >> 2));
  out[1] = (uint8_t)((g << 2) | (g >> 4));
  out[2] = (uint8_t)((b << 3) | (b >> 2));
}

/* Decodes the color part of an S3TC block (8 bytes at p) into 16 RGBA
 * pixels out (row by row). four is 1 for DXT3 and DXT5, which always
 * use four colors; for DXT1 with c0 <= c1 the fourth color is black,
 * transparent when alpha1 is 1. */
static void decode_color_block(const uint8_t *p, int four, int alpha1, uint8_t out[16][4]) {
  unsigned c0 = (unsigned)p[0] | ((unsigned)p[1] << 8), c1 = (unsigned)p[2] | ((unsigned)p[3] << 8);
  uint32_t bits = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
  uint8_t pal[4][4];
  int i, k;
  rgb565(c0, pal[0]);
  rgb565(c1, pal[1]);
  pal[0][3] = pal[1][3] = pal[2][3] = pal[3][3] = 255;
  for (k = 0; k < 3; k++) {
    if (four || c0 > c1) {
      pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
      pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
    } else {
      pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2);
      pal[3][k] = 0;
    }
  }
  if (!four && c0 <= c1 && alpha1) pal[3][3] = 0;
  for (i = 0; i < 16; i++) memcpy(out[i], pal[(bits >> (2 * i)) & 3], 4);
}

/* Decodes a block of one component (8 bytes at p) into component comp
 * of 16 pixels: the alpha of DXT5 and the red and green of RGTC. A
 * signed block (RGTC SIGNED) has values from -127 to 127; the texels
 * have no sign, thus a value below 0 becomes 0. */
static void decode_bc4(const uint8_t *p, int is_signed, int comp, uint8_t out[16][4]) {
  int a0 = is_signed ? (int8_t)p[0] : p[0], a1 = is_signed ? (int8_t)p[1] : p[1], i;
  int lo_end = is_signed ? -127 : 0, hi_end = is_signed ? 127 : 255;
  int pal[8];
  /* The 48 bits of the indices, 3 bits for each pixel, as two 24-bit
   * halves (the 68000 has no 64-bit registers). */
  uint32_t lo = (uint32_t)p[2] | ((uint32_t)p[3] << 8) | ((uint32_t)p[4] << 16);
  uint32_t hi = (uint32_t)p[5] | ((uint32_t)p[6] << 8) | ((uint32_t)p[7] << 16);
  if (a0 < lo_end) a0 = lo_end;
  if (a1 < lo_end) a1 = lo_end;
  pal[0] = a0;
  pal[1] = a1;
  if (a0 > a1) {
    for (i = 1; i < 7; i++) pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;
  } else {
    for (i = 1; i < 5; i++) pal[i + 1] = ((5 - i) * a0 + i * a1) / 5;
    pal[6] = lo_end;
    pal[7] = hi_end;
  }
  for (i = 0; i < 16; i++) {
    unsigned idx = i < 8 ? (lo >> (3 * i)) & 7 : (hi >> (3 * (i - 8))) & 7;
    int v = pal[idx];
    if (is_signed) v = v <= 0 ? 0 : (v * 255 + 63) / 127;
    out[i][comp] = (uint8_t)v;
  }
}

/* Decodes an S3TC image of w x h pixels to RGBA bytes rgba (rows bottom
 * first, as the blocks are). */
static void s3tc_decode(GLenum format, int w, int h, const uint8_t *src, uint8_t *rgba) {
  int bx, by, i, bytes = s3tc_block_bytes(format);
  format = linear_s3tc(format);
  if (block_width(format) == 8) {
    /* FXT1: blocks of 8 x 4 texels. */
    for (by = 0; by < (h + 3) / 4; by++)
      for (bx = 0; bx < (w + 7) / 8; bx++, src += bytes)
        for (i = 0; i < 32; i++) {
          int x = bx * 8 + (i & 3) + (i & 16 ? 4 : 0), y = by * 4 + ((i >> 2) & 3);
          if (x < w && y < h) fxt1_texel(src, i, rgba + ((size_t)y * w + x) * 4);
        }
    return;
  }
  for (by = 0; by < (h + 3) / 4; by++)
    for (bx = 0; bx < (w + 3) / 4; bx++, src += bytes) {
      uint8_t px[16][4];
      if (format == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT) {
        decode_color_block(src + 8, 1, 0, px);
        for (i = 0; i < 16; i++) {
          int a = (src[i / 2] >> (4 * (i & 1))) & 15;
          px[i][3] = (uint8_t)(a * 17);
        }
      } else if (format == GL_COMPRESSED_RGBA_S3TC_DXT5_EXT) {
        decode_color_block(src + 8, 1, 0, px);
        decode_bc4(src, 0, 3, px);
      } else if (format >= GL_COMPRESSED_RED_RGTC1 && format <= GL_COMPRESSED_SIGNED_RG_RGTC2) {
        /* RGTC (OpenGL 3.0): a red block, then a green block for RG. */
        int sgn = format == GL_COMPRESSED_SIGNED_RED_RGTC1 || format == GL_COMPRESSED_SIGNED_RG_RGTC2;
        for (i = 0; i < 16; i++) px[i][1] = px[i][2] = 0, px[i][3] = 255;
        decode_bc4(src, sgn, 0, px);
        if (bytes == 16) decode_bc4(src + 8, sgn, 1, px);
      } else {
        decode_color_block(src, 0, format == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, px);
      }
      for (i = 0; i < 16; i++) {
        int x = bx * 4 + (i & 3), y = by * 4 + i / 4;
        if (x < w && y < h) memcpy(rgba + ((size_t)y * w + x) * 4, px[i], 4);
      }
    }
}

/* GL_OES_compressed_paletted_texture: gives the bytes of a palette
 * entry of internal format f (GL_PALETTE4_RGB8_OES to
 * GL_PALETTE8_RGB5_A1_OES), or 0 for another format. */
static int palette_entry_bytes(GLenum f) {
  static const int bytes[5] = {3, 4, 2, 2, 2};
  if (f < GL_PALETTE4_RGB8_OES || f > GL_PALETTE8_RGB5_A1_OES) return 0;
  return bytes[(f - GL_PALETTE4_RGB8_OES) % 5];
}

/* Gives the RGBA of entry k of the palette pal of format f. */
static void palette_rgba(GLenum f, const uint8_t *pal, int k, uint8_t *out) {
  int kind = (int)(f - GL_PALETTE4_RGB8_OES) % 5;
  const uint8_t *p = pal + (size_t)k * (size_t)palette_entry_bytes(f);
  uint16_t v;
  switch (kind) {
    case 0: out[0] = p[0]; out[1] = p[1]; out[2] = p[2]; out[3] = 255; return;
    case 1: memcpy(out, p, 4); return;
    default: break;
  }
  /* The 16-bit entries are in the byte order of the system. */
  memcpy(&v, p, 2);
  if (kind == 2) {
    out[0] = (uint8_t)(((v >> 11) & 31) * 255 / 31);
    out[1] = (uint8_t)(((v >> 5) & 63) * 255 / 63);
    out[2] = (uint8_t)((v & 31) * 255 / 31);
    out[3] = 255;
  } else if (kind == 3) {
    out[0] = (uint8_t)(((v >> 12) & 15) * 17);
    out[1] = (uint8_t)(((v >> 8) & 15) * 17);
    out[2] = (uint8_t)(((v >> 4) & 15) * 17);
    out[3] = (uint8_t)((v & 15) * 17);
  } else {
    out[0] = (uint8_t)(((v >> 11) & 31) * 255 / 31);
    out[1] = (uint8_t)(((v >> 6) & 31) * 255 / 31);
    out[2] = (uint8_t)(((v >> 1) & 31) * 255 / 31);
    out[3] = (v & 1) ? 255 : 0;
  }
}

/* glCompressedTexImage2D with a paletted format of
 * GL_OES_compressed_paletted_texture: a palette, then the indices of
 * levels 0 to -level, each half the size of the one before it. 4-bit
 * indices are two in a byte, the first in the high bits. Each level
 * becomes an RGB or RGBA image. */
static void paletted_image(sgl_context *c, GLenum target, GLint level, GLenum f, GLsizei w, GLsizei h,
                           GLsizei size, const uint8_t *data) {
  int bits = f <= GL_PALETTE4_RGB5_A1_OES ? 4 : 8, entries = 1 << bits, n = -level + 1, i;
  size_t need = (size_t)entries * (size_t)palette_entry_bytes(f), off;
  GLenum base = (f - GL_PALETTE4_RGB8_OES) % 5 == 0 || (f - GL_PALETTE4_RGB8_OES) % 5 == 2 ? GL_RGB : GL_RGBA;
  int lw, lh;
  if (level > 0 || w <= 0 || h <= 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  /* The size must be the palette and the indices of all the levels. */
  for (i = 0, lw = w, lh = h; i < n; i++) {
    need += ((size_t)lw * (size_t)lh * (size_t)bits + 7) / 8;
    lw = lw > 1 ? lw / 2 : 1;
    lh = lh > 1 ? lh / 2 : 1;
  }
  if ((size_t)size != need) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  off = (size_t)entries * (size_t)palette_entry_bytes(f);
  for (i = 0, lw = w, lh = h; i < n; i++) {
    size_t texels = (size_t)lw * (size_t)lh, t;
    uint8_t *rgba = (uint8_t *)malloc(texels * 4);
    if (!rgba) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    for (t = 0; t < texels; t++) {
      int k = bits == 8 ? data[off + t] : (data[off + t / 2] >> ((t & 1) ? 0 : 4)) & 15;
      palette_rgba(f, data, k, rgba + t * 4);
    }
    sgl_pixel_raw = 1;
    set_image(c, target, i, (GLint)base, lw, lh, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba, &sgl_tight_store);
    sgl_pixel_raw = 0;
    free(rgba);
    off += (texels * (size_t)bits + 7) / 8;
    lw = lw > 1 ? lw / 2 : 1;
    lh = lh > 1 ? lh / 2 : 1;
  }
}

/* glCompressedTexImage2D: sets a level of the 2D texture or of a face
 * of the cube map from an S3TC image. The renderer decodes the image;
 * it keeps the blocks for glGetCompressedTexImage. */
void APIENTRY sgl_CompressedTexImage2D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h,
                                       GLint border, GLsizei size, const void *data) {
  sgl_context *c = sgl_ctx;
  uint8_t *rgba;
  sgl_texture *t;
  sgl_level *lv;
  int ok;
  if (target != GL_TEXTURE_2D && target != GL_PROXY_TEXTURE_2D && !is_face(target) &&
      target != GL_PROXY_TEXTURE_CUBE_MAP) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_unpack(c, &data, size > 0 ? (size_t)size : 0)) return;
  if (target != GL_PROXY_TEXTURE_2D && target != GL_PROXY_TEXTURE_CUBE_MAP && bound(c, target) &&
      bound(c, target)->immutable_levels) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (palette_entry_bytes(internal) && target != GL_PROXY_TEXTURE_2D && target != GL_PROXY_TEXTURE_CUBE_MAP) {
    if (border != 0) {
      sgl_error(GL_INVALID_VALUE);
      return;
    }
    paletted_image(c, target, level, internal, w, h, size, (const uint8_t *)data);
    return;
  }
  if (!s3tc_block_bytes(internal)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (border != 0 || w <= 0 || h <= 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if ((size_t)size != s3tc_size(internal, w, h)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (target == GL_PROXY_TEXTURE_2D || target == GL_PROXY_TEXTURE_CUBE_MAP) {
    set_image(c, target, level, (GLint)internal, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL, &sgl_tight_store);
    return;
  }
  rgba = (uint8_t *)malloc((size_t)w * h * 4);
  if (!rgba) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  s3tc_decode(internal, w, h, (const uint8_t *)data, rgba);
  /* The pixel transfer does not apply to a compressed image. */
  sgl_pixel_raw = 1;
  ok = set_image(c, target, level, (GLint)internal, w, h, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba,
                 &sgl_tight_store);
  sgl_pixel_raw = 0;
  if (ok) {
    t = bound(c, target);
    lv = &sgl_face_levels(t, face_of(target))[level];
    lv->compressed = (uint8_t *)malloc((size_t)size);
    if (lv->compressed) {
      memcpy(lv->compressed, data, (size_t)size);
      lv->compressed_size = (size_t)size;
    }
  }
  free(rgba);
}

/* glCompressedTexSubImage2D: changes a rectangle of a level from S3TC
 * blocks. x, y, w and h must be on the edges of the blocks (multiples of
 * 4, or the edge of the level). */
void APIENTRY sgl_CompressedTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w,
                                          GLsizei h, GLenum format, GLsizei size, const void *data) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t;
  sgl_level *lv;
  uint8_t *rgba;
  int bytes = s3tc_block_bytes(format), j, bw;
  if (target != GL_TEXTURE_2D && !is_face(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_unpack(c, &data, size > 0 ? (size_t)size : 0)) return;
  t = bound(c, target);
  if (level < 0 || level >= SGL_MAX_TEXTURE_LEVELS || !sgl_face_levels(t, face_of(target))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  lv = &sgl_face_levels(t, face_of(target))[level];
  if (!bytes || !lv->compressed || lv->internal != format) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  bw = block_width(format);
  if (x < 0 || y < 0 || w < 0 || h < 0 || x + w > lv->width || y + h > lv->height || (x % bw) || (y & 3) ||
      ((w % bw) && x + w != lv->width) || ((h & 3) && y + h != lv->height)) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if ((size_t)size != s3tc_size(format, w, h)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (w == 0 || h == 0) return;
  rgba = (uint8_t *)malloc((size_t)w * h * 4);
  if (!rgba) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  s3tc_decode(format, w, h, (const uint8_t *)data, rgba);
  sgl_pixel_raw = 1;
  sub_image(c, target, level, x, y, 0, w, h, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba, &sgl_tight_store);
  sgl_pixel_raw = 0;
  free(rgba);
  /* The kept blocks: each row of blocks of the rectangle. */
  {
    int nb = (lv->width + bw - 1) / bw, rw = (w + bw - 1) / bw;
    for (j = 0; j < (h + 3) / 4; j++)
      memcpy(lv->compressed + ((size_t)(y / 4 + j) * nb + x / bw) * bytes,
             (const uint8_t *)data + (size_t)j * rw * bytes, (size_t)rw * bytes);
  }
}

/* glGetCompressedTexImage: gives the S3TC blocks of a level. */
void APIENTRY sgl_GetCompressedTexImage(GLenum target, GLint level, void *img) {
  sgl_context *c = sgl_ctx;
  sgl_texture *t;
  sgl_level *lv;
  if (target != GL_TEXTURE_2D && !is_face(target)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  t = bound(c, target);
  if (level < 0 || level >= SGL_MAX_TEXTURE_LEVELS || !sgl_face_levels(t, face_of(target))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  lv = &sgl_face_levels(t, face_of(target))[level];
  if (!lv->compressed) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!sgl_pbo_pack(c, &img, lv->compressed_size)) return;
  memcpy(img, lv->compressed, lv->compressed_size);
}

/* glCompressedTexImage1D: there is no compressed 1D format. */
void APIENTRY sgl_CompressedTexImage1D(GLenum target, GLint level, GLenum internal, GLsizei w, GLint border,
                                       GLsizei size, const void *data) {
  (void)target, (void)internal, (void)level, (void)w, (void)border, (void)size, (void)data;
  sgl_error(GL_INVALID_ENUM);
}

/* glCompressedTexImage3D: there is no compressed 3D format. */
void APIENTRY sgl_CompressedTexImage3D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h,
                                       GLsizei d, GLint border, GLsizei size, const void *data) {
  (void)target, (void)internal, (void)level, (void)w, (void)h, (void)d, (void)border, (void)size;
  (void)data;
  sgl_error(GL_INVALID_ENUM);
}

/* glCompressedTexSubImage1D: there is no compressed 1D format. */
void APIENTRY sgl_CompressedTexSubImage1D(GLenum target, GLint level, GLint x, GLsizei w, GLenum format,
                                          GLsizei size, const void *data) {
  (void)target, (void)level, (void)x, (void)w, (void)format, (void)size, (void)data;
  sgl_error(GL_INVALID_OPERATION);
}

/* glCompressedTexSubImage3D: there is no compressed 3D format. */
void APIENTRY sgl_CompressedTexSubImage3D(GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei w,
                                          GLsizei h, GLsizei d, GLenum format, GLsizei size, const void *data) {
  (void)target, (void)level, (void)x, (void)y, (void)z, (void)w, (void)h, (void)d, (void)format;
  (void)size, (void)data;
  sgl_error(GL_INVALID_OPERATION);
}
