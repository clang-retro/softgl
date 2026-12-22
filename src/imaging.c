/* imaging.c - the imaging subset of OpenGL 1.2 (GL_ARB_imaging): the
 * three color tables, the convolution filters, the color matrix, the
 * histogram and the minmax.
 *
 * The stages operate on RGBA floats, in the order of the
 * specification: color table, convolution, post convolution scale and
 * bias, post convolution color table, color matrix, post color matrix
 * scale and bias, post color matrix color table, histogram and minmax.
 * glDrawPixels, glCopyPixels and glReadPixels use all the stages. The
 * texture image functions use all the stages, but the convolution
 * keeps the size of the image (see docs/completeness.md).
 *
 * The state is made at its first use: a program that does not use the
 * imaging subset does not pay for its memory.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include "sgl.h"

/* The largest color table and histogram, and the largest convolution
 * filter. */
#define SGL_MAX_TABLE 256
#define SGL_MAX_FILTER 7

/* The dimensions of the current pixel operation: 1 for a 1D texture
 * image (only 1D convolution applies), 2 for the other images, 3 for a
 * 3D texture image (no convolution applies). */
int sgl_pixel_dims = 2;

/* A color table. Each entry keeps R, G, B and A; the base format tells
 * which of them the lookup uses. */
typedef struct sgl_ctable {
  GLfloat entry[SGL_MAX_TABLE][4];
  int width;
  GLenum internal, base;
  GLfloat scale[4], bias[4];
} sgl_ctable;

/* A convolution filter. A separable filter keeps its row in row and its
 * column in col. */
typedef struct sgl_filter {
  GLfloat entry[SGL_MAX_FILTER * SGL_MAX_FILTER][4];
  GLfloat row[SGL_MAX_FILTER][4], col[SGL_MAX_FILTER][4];
  int width, height;
  GLenum internal, base;
  GLenum border_mode;
  GLfloat border_color[4], scale[4], bias[4];
} sgl_filter;

/* The state of the imaging subset that glPushAttrib does not save. */
typedef struct sgl_imaging {
  sgl_ctable table[3];      /* GL_COLOR_TABLE, post convolution, post color matrix */
  int proxy_width[3];       /* the proxy tables */
  GLenum proxy_internal[3];
  sgl_filter filter[3];     /* 1D, 2D and separable */
  GLuint hist[SGL_MAX_TABLE][4];
  int hist_width;
  GLenum hist_internal;
  GLboolean hist_sink;
  int proxy_hist_width;
  GLenum proxy_hist_internal;
  GLfloat min[4], max[4];
  GLenum minmax_internal;
  GLboolean minmax_sink;
} sgl_imaging;

/* Sets the minmax values to their start values. */
static void reset_minmax(sgl_imaging *m) {
  int k;
  for (k = 0; k < 4; k++) {
    m->min[k] = 1e30f;
    m->max[k] = -1e30f;
  }
}

/* Gives the imaging state of the context. It makes the state at the
 * first use. Gives NULL (with GL_OUT_OF_MEMORY) when there is no
 * memory. */
static sgl_imaging *state(sgl_context *c) {
  sgl_imaging *m = c->img;
  int i, k;
  if (m) return m;
  m = (sgl_imaging *)calloc(1, sizeof *m);
  if (!m) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  for (i = 0; i < 3; i++) {
    m->table[i].internal = GL_RGBA;
    m->table[i].base = GL_RGBA;
    m->proxy_internal[i] = GL_RGBA;
    m->filter[i].internal = GL_RGBA;
    m->filter[i].base = GL_RGBA;
    m->filter[i].border_mode = GL_REDUCE;
    for (k = 0; k < 4; k++) {
      m->table[i].scale[k] = 1.0f;
      m->filter[i].scale[k] = 1.0f;
    }
  }
  m->hist_internal = GL_RGBA;
  m->proxy_hist_internal = GL_RGBA;
  m->minmax_internal = GL_RGBA;
  reset_minmax(m);
  c->img = m;
  return m;
}

/* Frees the imaging state of a context. */
void sgl_imaging_free(sgl_context *c) {
  free(c->img);
  c->img = NULL;
}

/* Gives the base format of an internal format of a table, a filter, a
 * histogram or a minmax: GL_ALPHA, GL_LUMINANCE, GL_LUMINANCE_ALPHA,
 * GL_INTENSITY, GL_RGB or GL_RGBA. Gives 0 for an invalid format. */
static GLenum table_base(GLenum internal) {
  switch (internal) {
    case GL_ALPHA: case GL_ALPHA4: case GL_ALPHA8: case GL_ALPHA12: case GL_ALPHA16:
      return GL_ALPHA;
    case 1: case GL_LUMINANCE: case GL_LUMINANCE4: case GL_LUMINANCE8: case GL_LUMINANCE12:
    case GL_LUMINANCE16:
      return GL_LUMINANCE;
    case 2: case GL_LUMINANCE_ALPHA: case GL_LUMINANCE4_ALPHA4: case GL_LUMINANCE6_ALPHA2:
    case GL_LUMINANCE8_ALPHA8: case GL_LUMINANCE12_ALPHA4: case GL_LUMINANCE12_ALPHA12:
    case GL_LUMINANCE16_ALPHA16:
      return GL_LUMINANCE_ALPHA;
    case GL_INTENSITY: case GL_INTENSITY4: case GL_INTENSITY8: case GL_INTENSITY12:
    case GL_INTENSITY16:
      return GL_INTENSITY;
    case 3: case GL_RGB: case GL_R3_G3_B2: case GL_RGB4: case GL_RGB5: case GL_RGB8: case GL_RGB10:
    case GL_RGB12: case GL_RGB16:
      return GL_RGB;
    case 4: case GL_RGBA: case GL_RGBA2: case GL_RGBA4: case GL_RGB5_A1: case GL_RGBA8:
    case GL_RGB10_A2: case GL_RGBA12: case GL_RGBA16:
      return GL_RGBA;
    default:
      return 0;
  }
}

/* Gives the components (bits 0 to 3 for R, G, B and A) that a base
 * format changes. Luminance and intensity change R, G and B (and A for
 * intensity). */
static unsigned base_mask(GLenum base) {
  switch (base) {
    case GL_ALPHA: return 8u;
    case GL_LUMINANCE: case GL_RGB: return 7u;
    default: return 15u;
  }
}

/* Gives the table index (0 to 2) of a color table target, and in
 * *proxy 1 for a proxy target. Gives -1 for another target. */
static int table_index(GLenum target, int *proxy) {
  *proxy = 0;
  switch (target) {
    case GL_COLOR_TABLE: return 0;
    case GL_POST_CONVOLUTION_COLOR_TABLE: return 1;
    case GL_POST_COLOR_MATRIX_COLOR_TABLE: return 2;
    case GL_PROXY_COLOR_TABLE: *proxy = 1; return 0;
    case GL_PROXY_POST_CONVOLUTION_COLOR_TABLE: *proxy = 1; return 1;
    case GL_PROXY_POST_COLOR_MATRIX_COLOR_TABLE: *proxy = 1; return 2;
    default: return -1;
  }
}

/* Tells if target is a color table target of the imaging subset, not
 * the palette of a texture. */
int sgl_imaging_target(GLenum target) {
  int proxy;
  return table_index(target, &proxy) >= 0;
}

/* Gives the filter index (0 to 2) of a convolution target, or -1. */
static int filter_index(GLenum target) {
  switch (target) {
    case GL_CONVOLUTION_1D: return 0;
    case GL_CONVOLUTION_2D: return 1;
    case GL_SEPARABLE_2D: return 2;
    default: return -1;
  }
}

/* Tells if the color matrix of the context is the identity. */
static int matrix_identity(const sgl_context *c) {
  const GLfloat *m = c->color_matrix.top->m;
  int i;
  for (i = 0; i < 16; i++)
    if (m[i] != ((i % 5) == 0 ? 1.0f : 0.0f)) return 0;
  return 1;
}

/* Tells if a stage of the imaging subset changes the pixels: a stage is
 * on, the color matrix is not the identity, or a post scale or bias is
 * not the default. */
int sgl_imaging_on(const sgl_context *c) {
  const sgl_attrib *a = &c->a;
  int k;
  if (c->index_mode) return 0;
  if (a->enabled[SGL_COLOR_TABLE] || a->enabled[SGL_POST_CONVOLUTION_COLOR_TABLE] ||
      a->enabled[SGL_POST_COLOR_MATRIX_COLOR_TABLE] || a->enabled[SGL_CONVOLUTION_1D] ||
      a->enabled[SGL_CONVOLUTION_2D] || a->enabled[SGL_SEPARABLE_2D] || a->enabled[SGL_HISTOGRAM] ||
      a->enabled[SGL_MINMAX])
    return 1;
  for (k = 0; k < 4; k++)
    if (a->post_conv_scale[k] != 1.0f || a->post_conv_bias[k] != 0.0f ||
        a->post_cm_scale[k] != 1.0f || a->post_cm_bias[k] != 0.0f)
      return 1;
  return !c->color_matrix_identity;
}

/* Clamps a value to [0, 1] and gives the index of the nearest entry of
 * a table of width entries. */
static int table_entry(GLfloat v, int width) {
  return (int)(sgl_clamp01(v) * (GLfloat)(width - 1) + 0.5f);
}

/* Applies a color table to n colors. Luminance and intensity tables
 * look up each component in the one column of the table. */
static void apply_table(const sgl_ctable *t, GLfloat *v, size_t n) {
  size_t i;
  int k;
  if (t->width <= 0) return;
  for (i = 0; i < n; i++, v += 4) {
    switch (t->base) {
      case GL_ALPHA:
        v[3] = t->entry[table_entry(v[3], t->width)][3];
        break;
      case GL_LUMINANCE:
        for (k = 0; k < 3; k++) v[k] = t->entry[table_entry(v[k], t->width)][0];
        break;
      case GL_LUMINANCE_ALPHA:
        for (k = 0; k < 3; k++) v[k] = t->entry[table_entry(v[k], t->width)][0];
        v[3] = t->entry[table_entry(v[3], t->width)][3];
        break;
      case GL_INTENSITY:
        for (k = 0; k < 4; k++) v[k] = t->entry[table_entry(v[k], t->width)][0];
        break;
      case GL_RGB:
        for (k = 0; k < 3; k++) v[k] = t->entry[table_entry(v[k], t->width)][k];
        break;
      default:
        for (k = 0; k < 4; k++) v[k] = t->entry[table_entry(v[k], t->width)][k];
        break;
    }
  }
}

/* Applies a scale and a bias to n colors. */
static void scale_bias(const GLfloat *scale, const GLfloat *bias, GLfloat *v, size_t n) {
  size_t i;
  int k;
  for (k = 0; k < 4; k++)
    if (scale[k] != 1.0f || bias[k] != 0.0f) break;
  if (k == 4) return;
  for (i = 0; i < n; i++, v += 4)
    for (k = 0; k < 4; k++) v[k] = v[k] * scale[k] + bias[k];
}

/* Gives the filter weight of entry (i, j) and component k. A separable
 * filter is the product of its row and its column. */
static GLfloat weight(const sgl_filter *f, int sep, int i, int j, int k) {
  if (sep) return f->row[i][k] * f->col[j][k];
  return f->entry[j * f->width + i][k];
}

/* Applies a convolution filter to an image of w x h colors. The result
 * has the size *ow x *oh: smaller than the image with GL_REDUCE (unless
 * keep is 1), else the same size. Gives the new image, or NULL when
 * there is no memory. */
static GLfloat *convolve(const sgl_filter *f, int sep, const GLfloat *src, int w, int h, int keep,
                         int *ow, int *oh) {
  int fw = f->width, fh = sep || f->height > 0 ? (f->height > 0 ? f->height : 1) : 1;
  int reduce = f->border_mode == GL_REDUCE && !keep;
  int rw = reduce ? w - fw + 1 : w, rh = reduce ? h - fh + 1 : h;
  int cx = reduce ? 0 : fw / 2, cy = reduce ? 0 : fh / 2;
  unsigned mask = base_mask(f->base);
  GLfloat *out;
  int x, y, i, j, k;
  if (rw <= 0 || rh <= 0) {
    *ow = *oh = 0;
    return (GLfloat *)malloc(16);
  }
  out = (GLfloat *)malloc((size_t)rw * rh * 16);
  if (!out) return NULL;
  for (y = 0; y < rh; y++)
    for (x = 0; x < rw; x++) {
      GLfloat sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
      GLfloat *o = out + ((size_t)y * rw + x) * 4;
      for (j = 0; j < fh; j++)
        for (i = 0; i < fw; i++) {
          int sx = x + i - cx, sy = y + j - cy;
          const GLfloat *p;
          if (sx < 0 || sy < 0 || sx >= w || sy >= h) {
            if (f->border_mode == GL_CONSTANT_BORDER) {
              p = f->border_color;
            } else {
              /* GL_REPLICATE_BORDER, and GL_REDUCE when the size is
               * kept: the nearest pixel of the image. */
              sx = sx < 0 ? 0 : (sx >= w ? w - 1 : sx);
              sy = sy < 0 ? 0 : (sy >= h ? h - 1 : sy);
              p = src + ((size_t)sy * w + sx) * 4;
            }
          } else {
            p = src + ((size_t)sy * w + sx) * 4;
          }
          for (k = 0; k < 4; k++) {
            /* A luminance or intensity filter has its weight in R. */
            int fk = (f->base == GL_LUMINANCE || f->base == GL_INTENSITY ||
                      (f->base == GL_LUMINANCE_ALPHA && k < 3))
                         ? 0
                         : k;
            sum[k] += p[k] * weight(f, sep, i, j, fk);
          }
        }
      {
        /* The components that the filter does not change keep the value
         * of the pixel under the center of the filter. */
        int sx = x + (reduce ? fw / 2 : 0), sy = y + (reduce ? fh / 2 : 0);
        const GLfloat *p = src + ((size_t)sy * w + sx) * 4;
        for (k = 0; k < 4; k++) o[k] = (mask & (1u << k)) ? sum[k] : p[k];
      }
    }
  *ow = rw;
  *oh = rh;
  return out;
}

/* Applies the color matrix to n colors. */
static void apply_matrix(const sgl_context *c, GLfloat *v, size_t n) {
  const GLfloat *m = c->color_matrix.top->m;
  size_t i;
  for (i = 0; i < n; i++, v += 4) {
    GLfloat r = v[0], g = v[1], b = v[2], a = v[3];
    v[0] = m[0] * r + m[4] * g + m[8] * b + m[12] * a;
    v[1] = m[1] * r + m[5] * g + m[9] * b + m[13] * a;
    v[2] = m[2] * r + m[6] * g + m[10] * b + m[14] * a;
    v[3] = m[3] * r + m[7] * g + m[11] * b + m[15] * a;
  }
}

/* Counts n colors in the histogram. */
static void count_histogram(sgl_imaging *m, const GLfloat *v, size_t n) {
  unsigned mask = base_mask(table_base(m->hist_internal));
  size_t i;
  int k;
  if (m->hist_width <= 0) return;
  for (i = 0; i < n; i++, v += 4)
    for (k = 0; k < 4; k++)
      if (mask & (1u << k)) m->hist[table_entry(v[k], m->hist_width)][k]++;
}

/* Records the smallest and the largest values of n colors. */
static void record_minmax(sgl_imaging *m, const GLfloat *v, size_t n) {
  unsigned mask = base_mask(table_base(m->minmax_internal));
  size_t i;
  int k;
  for (i = 0; i < n; i++, v += 4)
    for (k = 0; k < 4; k++)
      if (mask & (1u << k)) {
        if (v[k] < m->min[k]) m->min[k] = v[k];
        if (v[k] > m->max[k]) m->max[k] = v[k];
      }
}

/* Applies the stages of the imaging subset to an image of *w x *h RGBA
 * floats (*px) of a pixel operation with dims dimensions (see
 * sgl_pixel_dims). The convolution can change the size and the buffer
 * unless keep is 1. Gives 0 when a histogram or minmax sink takes the
 * pixels, or when there is no memory. */
static int apply(sgl_context *c, GLfloat **px, int *w, int *h, int dims, int keep) {
  const sgl_attrib *a = &c->a;
  sgl_imaging *m = c->img;
  size_t n = (size_t)*w * *h;
  int conv = -1;
  if (a->enabled[SGL_COLOR_TABLE] && m) apply_table(&m->table[0], *px, n);
  if (dims == 1 && a->enabled[SGL_CONVOLUTION_1D])
    conv = 0;
  else if (dims == 2 && a->enabled[SGL_CONVOLUTION_2D])
    conv = 1;
  else if (dims == 2 && a->enabled[SGL_SEPARABLE_2D])
    conv = 2;
  if (conv >= 0 && m && m->filter[conv].width > 0) {
    int ow, oh;
    GLfloat *out = convolve(&m->filter[conv], conv == 2, *px, *w, *h, keep, &ow, &oh);
    if (!out) {
      sgl_error(GL_OUT_OF_MEMORY);
      return 0;
    }
    if (keep) {
      memcpy(*px, out, n * 16);
      free(out);
    } else {
      free(*px);
      *px = out;
      *w = ow;
      *h = oh;
      n = (size_t)ow * oh;
    }
    scale_bias(a->post_conv_scale, a->post_conv_bias, *px, n);
  } else if (conv >= 0) {
    scale_bias(a->post_conv_scale, a->post_conv_bias, *px, n);
  }
  if (a->enabled[SGL_POST_CONVOLUTION_COLOR_TABLE] && m) apply_table(&m->table[1], *px, n);
  if (!c->color_matrix_identity) apply_matrix(c, *px, n);
  scale_bias(a->post_cm_scale, a->post_cm_bias, *px, n);
  if (a->enabled[SGL_POST_COLOR_MATRIX_COLOR_TABLE] && m) apply_table(&m->table[2], *px, n);
  if (a->enabled[SGL_HISTOGRAM] && m) {
    count_histogram(m, *px, n);
    if (m->hist_sink) return 0;
  }
  if (a->enabled[SGL_MINMAX] && m) {
    record_minmax(m, *px, n);
    if (m->minmax_sink) return 0;
  }
  return 1;
}

/* Applies the stages of the imaging subset to an image of *w x *h RGBA
 * floats (*px). The convolution can change the size and the buffer.
 * Gives 0 when a sink takes the pixels: then the operation writes
 * nothing. */
int sgl_imaging_apply(sgl_context *c, GLfloat **px, int *w, int *h, int dims) {
  return apply(c, px, w, h, dims, 0);
}

/* Gives in *w and *h the size of an image of *w x *h pixels with dims
 * dimensions after the convolution: smaller when the filter is on and
 * its border mode is GL_REDUCE, else the same size. */
void sgl_imaging_reduced_size(const sgl_context *c, int dims, int *w, int *h) {
  const sgl_attrib *a = &c->a;
  const sgl_filter *f;
  int conv = -1, fw, fh;
  if (!c->img || c->index_mode) return;
  if (dims == 1 && a->enabled[SGL_CONVOLUTION_1D])
    conv = 0;
  else if (dims == 2 && a->enabled[SGL_CONVOLUTION_2D])
    conv = 1;
  else if (dims == 2 && a->enabled[SGL_SEPARABLE_2D])
    conv = 2;
  if (conv < 0) return;
  f = &c->img->filter[conv];
  if (f->width <= 0 || f->border_mode != GL_REDUCE) return;
  /* As in convolve. */
  fw = f->width;
  fh = conv == 2 || f->height > 0 ? (f->height > 0 ? f->height : 1) : 1;
  *w -= fw - 1;
  *h -= fh - 1;
  if (*w < 0) *w = 0;
  if (*h < 0) *h = 0;
}

/* Applies the stages of the imaging subset to an image of w x h RGBA
 * floats, and keeps its size. */
void sgl_imaging_keep_size(sgl_context *c, GLfloat *px, int w, int h) {
  GLfloat *p = px;
  apply(c, &p, &w, &h, sgl_pixel_dims, 1);
}

/* Reads w x h pixels of the color buffer at x, y as RGBA floats, rows
 * bottom first. Gives NULL when there is no memory or the framebuffer is not
 * complete. */
static GLfloat *read_floats(sgl_context *c, int x, int y, int w, int h) {
  GLfloat *f;
  const uint32_t *src;
  long pitch;
  sgl_fb_swap s;
  int i, j;
  if (!sgl_fb_read_ready(c)) return NULL;
  f = (GLfloat *)malloc((size_t)w * h * 16 + 16);
  if (!f) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  /* OpenGL 3.0: the pixels of the read framebuffer. */
  sgl_fb_read_begin(c, &s);
  sgl_be_wait(c);
  src = sgl_read_color(c, &pitch);
  for (j = 0; j < h; j++)
    for (i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      uint32_t v = 0;
      GLfloat *o = f + ((size_t)j * w + i) * 4;
      if (src && px >= 0 && py >= 0 && px < c->width && py < c->height)
        v = src[(long)(c->height - 1 - py) * pitch + px];
      o[0] = ((v >> 16) & 0xFF) / 255.0f;
      o[1] = ((v >> 8) & 0xFF) / 255.0f;
      o[2] = (v & 0xFF) / 255.0f;
      o[3] = (v >> 24) / 255.0f;
    }
  sgl_fb_read_end(c, &s);
  return f;
}

/* Sets count entries of color table t from start, from RGBA floats.
 * The table scale and bias apply, then the values are clamped. */
static void store_table(sgl_ctable *t, int start, int count, const GLfloat *v) {
  int i, k;
  for (i = 0; i < count; i++)
    for (k = 0; k < 4; k++)
      t->entry[start + i][k] = sgl_clamp01(v[i * 4 + k] * t->scale[k] + t->bias[k]);
}

/* Checks the width and the internal format of a new color table, and
 * records a proxy. Gives the table, or NULL (after an error, or for a
 * proxy target). */
static sgl_ctable *new_table(sgl_context *c, GLenum target, GLenum internal, GLsizei width) {
  sgl_imaging *m;
  int proxy, i = table_index(target, &proxy);
  GLenum base = table_base(internal);
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  if (!base) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  if (width < 0 || (width & (width - 1))) {
    sgl_error(GL_INVALID_VALUE);
    return NULL;
  }
  m = state(c);
  if (!m) return NULL;
  if (proxy) {
    /* A proxy of a table that is too large has width 0. */
    m->proxy_width[i] = width <= SGL_MAX_TABLE ? width : 0;
    m->proxy_internal[i] = width <= SGL_MAX_TABLE ? internal : 0;
    return NULL;
  }
  if (width > SGL_MAX_TABLE) {
    sgl_error(GL_TABLE_TOO_LARGE);
    return NULL;
  }
  m->table[i].width = width;
  m->table[i].internal = internal;
  m->table[i].base = base;
  return &m->table[i];
}

/* glColorTable for the tables of the imaging subset. */
void sgl_imaging_color_table(GLenum target, GLenum internal, GLsizei width, GLenum format,
                             GLenum type, const void *table) {
  sgl_context *c = sgl_ctx;
  sgl_ctable *t = new_table(c, target, internal, width);
  GLfloat *f;
  if (!t || width == 0) return;
  f = (GLfloat *)malloc((size_t)width * 16);
  if (!f) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  if (!table) {
    memset(f, 0, (size_t)width * 16);
    store_table(t, 0, width, f);
  } else if (sgl_unpack_rgbaf(&c->c.unpack, width, 1, format, type, table, f)) {
    store_table(t, 0, width, f);
  } else {
    sgl_error(GL_INVALID_ENUM);
  }
  free(f);
}

/* glColorSubTable for the tables of the imaging subset. */
void sgl_imaging_color_sub_table(GLenum target, GLsizei start, GLsizei count, GLenum format,
                                 GLenum type, const void *data) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  int proxy, i = table_index(target, &proxy);
  GLfloat *f;
  if (!m) return;
  if (i < 0 || proxy) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (start < 0 || count < 0 || start + count > m->table[i].width) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (count == 0 || !data) return;
  f = (GLfloat *)malloc((size_t)count * 16);
  if (!f) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  if (sgl_unpack_rgbaf(&c->c.unpack, count, 1, format, type, data, f))
    store_table(&m->table[i], start, count, f);
  else
    sgl_error(GL_INVALID_ENUM);
  free(f);
}

/* glCopyColorTable: makes a color table from a row of the color
 * buffer. */
void APIENTRY sgl_CopyColorTable(GLenum target, GLenum internal, GLint x, GLint y, GLsizei width) {
  sgl_context *c = sgl_ctx;
  sgl_ctable *t;
  GLfloat *f;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  t = new_table(c, target, internal, width);
  if (!t || width == 0) return;
  f = read_floats(c, x, y, width, 1);
  if (!f) return;
  store_table(t, 0, width, f);
  free(f);
}

/* glCopyColorSubTable: changes entries of a color table from a row of
 * the color buffer. */
void APIENTRY sgl_CopyColorSubTable(GLenum target, GLsizei start, GLint x, GLint y, GLsizei width) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  int proxy, i = table_index(target, &proxy);
  GLfloat *f;
  if (!m) return;
  if (i < 0 || proxy) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (start < 0 || width < 0 || start + width > m->table[i].width) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (width == 0) return;
  f = read_floats(c, x, y, width, 1);
  if (!f) return;
  store_table(&m->table[i], start, width, f);
  free(f);
}

/* glGetColorTable for the tables of the imaging subset. */
void sgl_imaging_get_color_table(GLenum target, GLenum format, GLenum type, void *data) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  int proxy, i = table_index(target, &proxy);
  if (!m) return;
  if (i < 0 || proxy) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, &data, sgl_image_bytes(&c->c.pack, m->table[i].width, 1, format, type))) return;
  if (m->table[i].width > 0)
    sgl_pack_rgbaf(c, m->table[i].width, 1, &m->table[i].entry[0][0], format, type, data);
}

/* glColorTableParameterfv: sets the scale or the bias of a color
 * table. */
void APIENTRY sgl_ColorTableParameterfv(GLenum target, GLenum pname, const GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  int proxy, i = table_index(target, &proxy), k;
  if (!m) return;
  if (i < 0 || proxy || (pname != GL_COLOR_TABLE_SCALE && pname != GL_COLOR_TABLE_BIAS)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (k = 0; k < 4; k++) {
    if (pname == GL_COLOR_TABLE_SCALE)
      m->table[i].scale[k] = params[k];
    else
      m->table[i].bias[k] = params[k];
  }
}

/* glColorTableParameteriv: as glColorTableParameterfv. */
void APIENTRY sgl_ColorTableParameteriv(GLenum target, GLenum pname, const GLint *params) {
  GLfloat f[4];
  int k;
  for (k = 0; k < 4; k++) f[k] = (GLfloat)params[k];
  SGL_DISPATCH->ColorTableParameterfv(target, pname, f);
}

/* Gives the bits of component which (0 R, 1 G, 2 B, 3 A, 4 L, 5 I) of
 * a table or a histogram of base format base: 8 for the components
 * that it has, else 0. */
static int component_size(GLenum base, int which) {
  switch (base) {
    case GL_ALPHA: return which == 3 ? 8 : 0;
    case GL_LUMINANCE: return which == 4 ? 8 : 0;
    case GL_LUMINANCE_ALPHA: return which == 3 || which == 4 ? 8 : 0;
    case GL_INTENSITY: return which == 5 ? 8 : 0;
    case GL_RGB: return which < 3 ? 8 : 0;
    default: return which < 4 ? 8 : 0;
  }
}

/* glGetColorTableParameterfv for the tables of the imaging subset. */
void sgl_imaging_get_color_table_parameter(GLenum target, GLenum pname, GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  int proxy, i = table_index(target, &proxy), k, width;
  GLenum internal;
  if (!m) return;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  width = proxy ? m->proxy_width[i] : m->table[i].width;
  internal = proxy ? m->proxy_internal[i] : m->table[i].internal;
  switch (pname) {
    case GL_COLOR_TABLE_SCALE:
    case GL_COLOR_TABLE_BIAS:
      if (proxy) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      for (k = 0; k < 4; k++)
        params[k] = pname == GL_COLOR_TABLE_SCALE ? m->table[i].scale[k] : m->table[i].bias[k];
      break;
    case GL_COLOR_TABLE_FORMAT: params[0] = (GLfloat)internal; break;
    case GL_COLOR_TABLE_WIDTH: params[0] = (GLfloat)width; break;
    case GL_COLOR_TABLE_RED_SIZE: case GL_COLOR_TABLE_GREEN_SIZE: case GL_COLOR_TABLE_BLUE_SIZE:
    case GL_COLOR_TABLE_ALPHA_SIZE: case GL_COLOR_TABLE_LUMINANCE_SIZE:
    case GL_COLOR_TABLE_INTENSITY_SIZE:
      params[0] = width ? (GLfloat)component_size(table_base(internal), (int)(pname - GL_COLOR_TABLE_RED_SIZE)) : 0.0f;
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* Checks a new convolution filter. Gives it, or NULL after an error. */
static sgl_filter *new_filter(sgl_context *c, GLenum target, int want, GLenum internal, GLsizei w,
                              GLsizei h) {
  sgl_imaging *m;
  int i = filter_index(target);
  GLenum base = table_base(internal);
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  if (i != want || !base) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  if (w < 0 || w > SGL_MAX_FILTER || h < 0 || h > SGL_MAX_FILTER) {
    sgl_error(GL_INVALID_VALUE);
    return NULL;
  }
  m = state(c);
  if (!m) return NULL;
  m->filter[i].width = w;
  m->filter[i].height = h;
  m->filter[i].internal = internal;
  m->filter[i].base = base;
  return &m->filter[i];
}

/* Stores n filter values from RGBA floats into out, with the filter
 * scale and bias of f. The values are not clamped. */
static void store_filter(const sgl_filter *f, GLfloat (*out)[4], const GLfloat *v, int n) {
  int i, k;
  for (i = 0; i < n; i++)
    for (k = 0; k < 4; k++) out[i][k] = v[i * 4 + k] * f->scale[k] + f->bias[k];
}

/* Unpacks a filter image of w x h pixels into out. Gives 0 after an
 * error. */
static int unpack_filter(sgl_context *c, const sgl_filter *f, GLfloat (*out)[4], int w, int h,
                         GLenum format, GLenum type, const void *image) {
  GLfloat *v;
  if (!image) return 1;
  if (format == GL_COLOR_INDEX || format == GL_STENCIL_INDEX || format == GL_DEPTH_COMPONENT) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  v = (GLfloat *)malloc((size_t)w * h * 16 + 16);
  if (!v) {
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  if (!sgl_unpack_rgbaf(&c->c.unpack, w, h, format, type, image, v)) {
    free(v);
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  store_filter(f, out, v, w * h);
  free(v);
  return 1;
}

/* glConvolutionFilter1D: sets the 1D convolution filter. */
void APIENTRY sgl_ConvolutionFilter1D(GLenum target, GLenum internal, GLsizei width, GLenum format,
                                      GLenum type, const void *image) {
  sgl_context *c = sgl_ctx;
  sgl_filter *f;
  if (!sgl_pbo_unpack(c, &image, sgl_image_bytes(&c->c.unpack, width, 1, format, type))) return;
  f = new_filter(c, target, 0, internal, width, 1);
  if (f) unpack_filter(c, f, f->entry, width, 1, format, type, image);
}

/* glConvolutionFilter2D: sets the 2D convolution filter. */
void APIENTRY sgl_ConvolutionFilter2D(GLenum target, GLenum internal, GLsizei width, GLsizei height,
                                      GLenum format, GLenum type, const void *image) {
  sgl_context *c = sgl_ctx;
  sgl_filter *f;
  if (!sgl_pbo_unpack(c, &image, sgl_image_bytes(&c->c.unpack, width, height, format, type))) return;
  f = new_filter(c, target, 1, internal, width, height);
  if (f) unpack_filter(c, f, f->entry, width, height, format, type, image);
}

/* glSeparableFilter2D: sets the separable 2D filter from a row and a
 * column. */
void APIENTRY sgl_SeparableFilter2D(GLenum target, GLenum internal, GLsizei width, GLsizei height,
                                    GLenum format, GLenum type, const void *row, const void *column) {
  sgl_context *c = sgl_ctx;
  sgl_filter *f;
  if (!sgl_pbo_unpack(c, &row, sgl_image_bytes(&c->c.unpack, width, 1, format, type)) ||
      !sgl_pbo_unpack(c, &column, sgl_image_bytes(&c->c.unpack, height, 1, format, type)))
    return;
  f = new_filter(c, target, 2, internal, width, height);
  if (f && unpack_filter(c, f, f->row, width, 1, format, type, row))
    unpack_filter(c, f, f->col, height, 1, format, type, column);
}

/* glCopyConvolutionFilter1D: sets the 1D filter from a row of the color
 * buffer. */
void APIENTRY sgl_CopyConvolutionFilter1D(GLenum target, GLenum internal, GLint x, GLint y,
                                          GLsizei width) {
  sgl_context *c = sgl_ctx;
  sgl_filter *f = new_filter(c, target, 0, internal, width, 1);
  GLfloat *v;
  if (!f || width == 0) return;
  v = read_floats(c, x, y, width, 1);
  if (!v) return;
  store_filter(f, f->entry, v, width);
  free(v);
}

/* glCopyConvolutionFilter2D: sets the 2D filter from a rectangle of the
 * color buffer. */
void APIENTRY sgl_CopyConvolutionFilter2D(GLenum target, GLenum internal, GLint x, GLint y,
                                          GLsizei width, GLsizei height) {
  sgl_context *c = sgl_ctx;
  sgl_filter *f = new_filter(c, target, 1, internal, width, height);
  GLfloat *v;
  if (!f || width == 0 || height == 0) return;
  v = read_floats(c, x, y, width, height);
  if (!v) return;
  store_filter(f, f->entry, v, width * height);
  free(v);
}

/* Gives the number of values of a pname of glConvolutionParameterfv. */
int sgl_convolution_pname_count(GLenum pname) {
  return pname == GL_CONVOLUTION_BORDER_MODE ? 1 : 4;
}

/* glConvolutionParameterfv: sets the border mode, the border color, or
 * the scale or bias of the filter values. */
void APIENTRY sgl_ConvolutionParameterfv(GLenum target, GLenum pname, const GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  int i = filter_index(target), k;
  sgl_filter *f;
  if (!m) return;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  f = &m->filter[i];
  switch (pname) {
    case GL_CONVOLUTION_BORDER_MODE: {
      GLenum v = sgl_enum(params[0]);
      if (v != GL_REDUCE && v != GL_CONSTANT_BORDER && v != GL_REPLICATE_BORDER) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      f->border_mode = v;
      break;
    }
    case GL_CONVOLUTION_BORDER_COLOR:
      for (k = 0; k < 4; k++) f->border_color[k] = sgl_clamp01(params[k]);
      break;
    case GL_CONVOLUTION_FILTER_SCALE:
      for (k = 0; k < 4; k++) f->scale[k] = params[k];
      break;
    case GL_CONVOLUTION_FILTER_BIAS:
      for (k = 0; k < 4; k++) f->bias[k] = params[k];
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glConvolutionParameterf: as glConvolutionParameterfv with one
 * value. */
void APIENTRY sgl_ConvolutionParameterf(GLenum target, GLenum pname, GLfloat param) {
  GLfloat f[4];
  if (pname != GL_CONVOLUTION_BORDER_MODE) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  f[0] = param;
  f[1] = f[2] = f[3] = 0.0f;
  SGL_DISPATCH->ConvolutionParameterfv(target, pname, f);
}

/* glConvolutionParameteri: as glConvolutionParameterf. */
void APIENTRY sgl_ConvolutionParameteri(GLenum target, GLenum pname, GLint param) {
  sgl_ConvolutionParameterf(target, pname, (GLfloat)param);
}

/* glConvolutionParameteriv: as glConvolutionParameterfv. A border
 * color of integers is normalized. */
void APIENTRY sgl_ConvolutionParameteriv(GLenum target, GLenum pname, const GLint *params) {
  GLfloat f[4];
  int k, n = sgl_convolution_pname_count(pname);
  for (k = 0; k < 4; k++) {
    GLint v = k < n ? params[k] : 0;
    f[k] = pname == GL_CONVOLUTION_BORDER_COLOR ? (GLfloat)v / 2147483647.0f : (GLfloat)v;
  }
  SGL_DISPATCH->ConvolutionParameterfv(target, pname, f);
}

/* glGetConvolutionParameterfv: gives a value of a filter. */
void APIENTRY sgl_GetConvolutionParameterfv(GLenum target, GLenum pname, GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  int i = filter_index(target), k;
  const sgl_filter *f;
  if (!m) return;
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  f = &m->filter[i];
  switch (pname) {
    case GL_CONVOLUTION_BORDER_MODE: params[0] = (GLfloat)f->border_mode; break;
    case GL_CONVOLUTION_BORDER_COLOR: for (k = 0; k < 4; k++) params[k] = f->border_color[k]; break;
    case GL_CONVOLUTION_FILTER_SCALE: for (k = 0; k < 4; k++) params[k] = f->scale[k]; break;
    case GL_CONVOLUTION_FILTER_BIAS: for (k = 0; k < 4; k++) params[k] = f->bias[k]; break;
    case GL_CONVOLUTION_FORMAT: params[0] = (GLfloat)f->internal; break;
    case GL_CONVOLUTION_WIDTH: params[0] = (GLfloat)f->width; break;
    case GL_CONVOLUTION_HEIGHT: params[0] = (GLfloat)f->height; break;
    case GL_MAX_CONVOLUTION_WIDTH: params[0] = SGL_MAX_FILTER; break;
    case GL_MAX_CONVOLUTION_HEIGHT: params[0] = i == 0 ? 1.0f : (GLfloat)SGL_MAX_FILTER; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetConvolutionParameteriv: as glGetConvolutionParameterfv. */
void APIENTRY sgl_GetConvolutionParameteriv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  int k, n = pname == GL_CONVOLUTION_BORDER_COLOR || pname == GL_CONVOLUTION_FILTER_SCALE ||
                     pname == GL_CONVOLUTION_FILTER_BIAS
                 ? 4
                 : 1;
  sgl_GetConvolutionParameterfv(target, pname, f);
  for (k = 0; k < n; k++)
    params[k] = pname == GL_CONVOLUTION_BORDER_COLOR ? (GLint)(f[k] * 2147483647.0f) : (GLint)f[k];
}

/* glGetConvolutionFilter: gives the 1D or 2D filter as an image. */
void APIENTRY sgl_GetConvolutionFilter(GLenum target, GLenum format, GLenum type, void *image) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  int i = filter_index(target);
  if (!m) return;
  if (i < 0 || i == 2) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, &image,
                    sgl_image_bytes(&c->c.pack, m->filter[i].width, m->filter[i].height, format, type)))
    return;
  if (m->filter[i].width > 0 && m->filter[i].height > 0)
    sgl_pack_rgbaf(c, m->filter[i].width, m->filter[i].height, &m->filter[i].entry[0][0], format,
                   type, image);
}

/* glGetSeparableFilter: gives the row and the column of the separable
 * filter. */
void APIENTRY sgl_GetSeparableFilter(GLenum target, GLenum format, GLenum type, void *row,
                                     void *column, void *span) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  (void)span;
  if (!m) return;
  if (target != GL_SEPARABLE_2D) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, &row, sgl_image_bytes(&c->c.pack, m->filter[2].width, 1, format, type)) ||
      !sgl_pbo_pack(c, &column, sgl_image_bytes(&c->c.pack, m->filter[2].height, 1, format, type)))
    return;
  if (row && m->filter[2].width > 0)
    sgl_pack_rgbaf(c, m->filter[2].width, 1, &m->filter[2].row[0][0], format, type, row);
  if (column && m->filter[2].height > 0)
    sgl_pack_rgbaf(c, m->filter[2].height, 1, &m->filter[2].col[0][0], format, type, column);
}

/* glHistogram: sets the size, the format and the sink of the
 * histogram, and resets its counts. */
void APIENTRY sgl_Histogram(GLenum target, GLsizei width, GLenum internal, GLboolean sink) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m;
  GLenum base = table_base(internal);
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if ((target != GL_HISTOGRAM && target != GL_PROXY_HISTOGRAM) || !base || base == GL_INTENSITY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (width < 0 || (width & (width - 1))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  m = state(c);
  if (!m) return;
  if (target == GL_PROXY_HISTOGRAM) {
    m->proxy_hist_width = width <= SGL_MAX_TABLE ? width : 0;
    m->proxy_hist_internal = width <= SGL_MAX_TABLE ? internal : 0;
    return;
  }
  if (width > SGL_MAX_TABLE) {
    sgl_error(GL_TABLE_TOO_LARGE);
    return;
  }
  m->hist_width = width;
  m->hist_internal = internal;
  m->hist_sink = sink ? GL_TRUE : GL_FALSE;
  memset(m->hist, 0, sizeof m->hist);
}

/* glResetHistogram: sets the counts of the histogram to 0. */
void APIENTRY sgl_ResetHistogram(GLenum target) {
  sgl_imaging *m = state(sgl_ctx);
  if (!m) return;
  if (target != GL_HISTOGRAM) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  memset(m->hist, 0, sizeof m->hist);
}

/* Writes n groups of RGBA counts or values v into dst in format and
 * type, without normalization: a count of 3 is 3 in each type. */
static void pack_counts(GLenum format, GLenum type, const GLfloat *v, int n, void *dst) {
  int i, k, comps = 0;
  GLfloat out[4];
  for (i = 0; i < n; i++, v += 4) {
    switch (format) {
      case GL_RGBA: out[0] = v[0]; out[1] = v[1]; out[2] = v[2]; out[3] = v[3]; comps = 4; break;
      case GL_BGRA: out[0] = v[2]; out[1] = v[1]; out[2] = v[0]; out[3] = v[3]; comps = 4; break;
      case GL_ABGR_EXT: out[0] = v[3]; out[1] = v[2]; out[2] = v[1]; out[3] = v[0]; comps = 4; break;
      case GL_RGB: out[0] = v[0]; out[1] = v[1]; out[2] = v[2]; comps = 3; break;
      case GL_BGR: out[0] = v[2]; out[1] = v[1]; out[2] = v[0]; comps = 3; break;
      case GL_RED: case GL_LUMINANCE: out[0] = v[0]; comps = 1; break;
      case GL_GREEN: out[0] = v[1]; comps = 1; break;
      case GL_BLUE: out[0] = v[2]; comps = 1; break;
      case GL_ALPHA: out[0] = v[3]; comps = 1; break;
      case GL_LUMINANCE_ALPHA: out[0] = v[0]; out[1] = v[3]; comps = 2; break;
      default: return;
    }
    for (k = 0; k < comps; k++) {
      GLfloat x = out[k];
      size_t at = (size_t)i * comps + k;
      switch (type) {
        case GL_UNSIGNED_BYTE: ((GLubyte *)dst)[at] = (GLubyte)(x > 255.0f ? 255.0f : (x < 0.0f ? 0.0f : x)); break;
        case GL_BYTE: ((GLbyte *)dst)[at] = (GLbyte)(x > 127.0f ? 127.0f : (x < -128.0f ? -128.0f : x)); break;
        case GL_UNSIGNED_SHORT: ((GLushort *)dst)[at] = (GLushort)(x > 65535.0f ? 65535.0f : (x < 0.0f ? 0.0f : x)); break;
        case GL_SHORT: ((GLshort *)dst)[at] = (GLshort)(x > 32767.0f ? 32767.0f : (x < -32768.0f ? -32768.0f : x)); break;
        case GL_UNSIGNED_INT: ((GLuint *)dst)[at] = (GLuint)(x < 0.0f ? 0.0f : x); break;
        case GL_INT: ((GLint *)dst)[at] = (GLint)x; break;
        default: ((GLfloat *)dst)[at] = x; break;
      }
    }
  }
}

/* Tells if format and type are good for glGetHistogram and
 * glGetMinmax. */
static int values_format_ok(GLenum format, GLenum type) {
  switch (format) {
    case GL_RGBA: case GL_BGRA: case GL_ABGR_EXT: case GL_RGB: case GL_BGR: case GL_RED:
    case GL_GREEN: case GL_BLUE: case GL_ALPHA: case GL_LUMINANCE: case GL_LUMINANCE_ALPHA:
      break;
    default: return 0;
  }
  switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: case GL_UNSIGNED_SHORT: case GL_SHORT:
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT:
      return 1;
    default: return 0;
  }
}

/* glGetHistogram: gives the counts of the histogram, and resets them
 * when reset is true. */
void APIENTRY sgl_GetHistogram(GLenum target, GLboolean reset, GLenum format, GLenum type,
                               void *values) {
  sgl_imaging *m = state(sgl_ctx);
  GLfloat v[SGL_MAX_TABLE * 4];
  int i, k;
  if (!m) return;
  if (target != GL_HISTOGRAM || !values_format_ok(format, type)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(sgl_ctx, &values, sgl_image_bytes(&sgl_ctx->c.pack, m->hist_width, 1, format, type))) return;
  for (i = 0; i < m->hist_width; i++)
    for (k = 0; k < 4; k++) v[i * 4 + k] = (GLfloat)m->hist[i][k];
  if (values) pack_counts(format, type, v, m->hist_width, values);
  if (reset) memset(m->hist, 0, sizeof m->hist);
}

/* glGetHistogramParameterfv: gives a value of the histogram or of the
 * proxy histogram. */
void APIENTRY sgl_GetHistogramParameterfv(GLenum target, GLenum pname, GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  int proxy = target == GL_PROXY_HISTOGRAM, width;
  GLenum internal;
  if (!m) return;
  if (target != GL_HISTOGRAM && !proxy) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  width = proxy ? m->proxy_hist_width : m->hist_width;
  internal = proxy ? m->proxy_hist_internal : m->hist_internal;
  switch (pname) {
    case GL_HISTOGRAM_WIDTH: params[0] = (GLfloat)width; break;
    case GL_HISTOGRAM_FORMAT: params[0] = (GLfloat)internal; break;
    case GL_HISTOGRAM_SINK: params[0] = proxy ? 0.0f : (GLfloat)m->hist_sink; break;
    case GL_HISTOGRAM_RED_SIZE: case GL_HISTOGRAM_GREEN_SIZE: case GL_HISTOGRAM_BLUE_SIZE:
    case GL_HISTOGRAM_ALPHA_SIZE: case GL_HISTOGRAM_LUMINANCE_SIZE:
      /* The counts are 32-bit integers. */
      params[0] = width && component_size(table_base(internal), (int)(pname - GL_HISTOGRAM_RED_SIZE)) ? 32.0f : 0.0f;
      break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetHistogramParameteriv: as glGetHistogramParameterfv. */
void APIENTRY sgl_GetHistogramParameteriv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f = 0.0f;
  sgl_GetHistogramParameterfv(target, pname, &f);
  params[0] = (GLint)f;
}

/* glMinmax: sets the format and the sink of the minmax, and resets
 * it. */
void APIENTRY sgl_Minmax(GLenum target, GLenum internal, GLboolean sink) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m;
  GLenum base = table_base(internal);
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (target != GL_MINMAX || !base || base == GL_INTENSITY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  m = state(c);
  if (!m) return;
  m->minmax_internal = internal;
  m->minmax_sink = sink ? GL_TRUE : GL_FALSE;
  reset_minmax(m);
}

/* glResetMinmax: sets the minmax values to their start values. */
void APIENTRY sgl_ResetMinmax(GLenum target) {
  sgl_imaging *m = state(sgl_ctx);
  if (!m) return;
  if (target != GL_MINMAX) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  reset_minmax(m);
}

/* glGetMinmax: gives the smallest and the largest values as two
 * groups, and resets them when reset is true. */
void APIENTRY sgl_GetMinmax(GLenum target, GLboolean reset, GLenum format, GLenum type,
                            void *values) {
  sgl_context *c = sgl_ctx;
  sgl_imaging *m = state(c);
  GLfloat v[8];
  int k;
  if (!m) return;
  if (target != GL_MINMAX || !values_format_ok(format, type)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_pbo_pack(c, &values, sgl_image_bytes(&c->c.pack, 2, 1, format, type))) return;
  for (k = 0; k < 4; k++) {
    v[k] = m->min[k];
    v[4 + k] = m->max[k];
  }
  if (values) {
    if (type == GL_FLOAT) {
      pack_counts(format, type, v, 2, values);
    } else {
      /* The integer types are normalized, as for glReadPixels. */
      for (k = 0; k < 8; k++) v[k] = sgl_clamp01(v[k]);
      sgl_pack_rgbaf(c, 2, 1, v, format, type, values);
    }
  }
  if (reset) reset_minmax(m);
}

/* glGetMinmaxParameterfv: gives a value of the minmax. */
void APIENTRY sgl_GetMinmaxParameterfv(GLenum target, GLenum pname, GLfloat *params) {
  sgl_imaging *m = state(sgl_ctx);
  if (!m) return;
  if (target != GL_MINMAX) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (pname) {
    case GL_MINMAX_FORMAT: params[0] = (GLfloat)m->minmax_internal; break;
    case GL_MINMAX_SINK: params[0] = (GLfloat)m->minmax_sink; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetMinmaxParameteriv: as glGetMinmaxParameterfv. */
void APIENTRY sgl_GetMinmaxParameteriv(GLenum target, GLenum pname, GLint *params) {
  GLfloat f = 0.0f;
  sgl_GetMinmaxParameterfv(target, pname, &f);
  params[0] = (GLint)f;
}

/* Updates the record of the identity of the color matrix. matrix.c
 * calls it after a change of the color matrix stack. */
void sgl_color_matrix_changed(sgl_context *c) { c->color_matrix_identity = matrix_identity(c); }
