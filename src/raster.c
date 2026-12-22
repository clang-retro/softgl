/* raster.c - the rasterizer of the software OpenGL: triangles, lines and
 * points become fragments, and the fragments go through the texture,
 * fog, alpha, stencil, depth and blend operations into the buffers.
 *
 * The setup of a primitive is in float. The steps along the edges and
 * the spans are in integers: colors, fog and texture coordinates in
 * 16.16 fixed point, and z in 31 bits.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>

#include "sgl.h"

/* The number of pixels between the exact texture coordinates of a span
 * with perspective correction. Between them the coordinates are linear. */
#define PERSP_STEP 16

/* The wrap modes of the rasterizer. WRAP_CLAMP is GL_CLAMP: the
 * coordinate is clamped to [0, 1], and the linear filter mixes the
 * texels of the edge with the border. WRAP_REPEAT_N and WRAP_MIRROR_N
 * are GL_REPEAT and GL_MIRRORED_REPEAT for a size that is not a power
 * of two (GL_ARB_texture_non_power_of_two). WRAP_MO_EDGE, WRAP_MO_BORDER
 * and WRAP_MO_CLAMP mirror the coordinate one time (about 0) and then
 * clamp it as WRAP_EDGE, WRAP_BORDER and WRAP_CLAMP do
 * (GL_EXT_texture_mirror_clamp). */
enum {
  WRAP_REPEAT, WRAP_EDGE, WRAP_BORDER, WRAP_MIRROR, WRAP_CLAMP, WRAP_REPEAT_N, WRAP_MIRROR_N,
  WRAP_MO_EDGE, WRAP_MO_BORDER, WRAP_MO_CLAMP
};

/* Changes a wrap mode for an axis of size n: GL_REPEAT and
 * GL_MIRRORED_REPEAT need a division when n is not a power of two. */
static int wrap_for_size(int mode, int n) {
  if (n & (n - 1)) {
    if (mode == WRAP_REPEAT) return WRAP_REPEAT_N;
    if (mode == WRAP_MIRROR) return WRAP_MIRROR_N;
  }
  return mode;
}

/* Gives the WRAP_ value of a wrap mode of glTexParameter. */
static int wrap_of(GLenum mode) {
  switch (mode) {
    case GL_REPEAT: return WRAP_REPEAT;
    case GL_CLAMP_TO_BORDER: return WRAP_BORDER;
    case GL_MIRRORED_REPEAT: return WRAP_MIRROR;
    case GL_CLAMP: return WRAP_CLAMP;
    case GL_MIRROR_CLAMP_EXT: return WRAP_MO_CLAMP;
    case GL_MIRROR_CLAMP_TO_EDGE_EXT: return WRAP_MO_EDGE;
    case GL_MIRROR_CLAMP_TO_BORDER_EXT: return WRAP_MO_BORDER;
    default: return WRAP_EDGE;
  }
}

/* The kinds of fetch of a texture unit. */
enum { FETCH_PLAIN, FETCH_3D, FETCH_CUBE, FETCH_DEPTH, FETCH_ANISO, FETCH_LAYER };

/* The state of one texture unit for one primitive. */
typedef struct tunit {
  int kind;                     /* a FETCH_ value */
  const uint32_t *texels;
  int tw, th, wmask, hmask, wlog; /* wlog is -1 when tw is not a power of two */
  int hlog, dmask;              /* a 3D texture: images of tw x th texels */
  size_t image_size;            /* a 3D texture: tw x th */
  int wrap_s, wrap_t, wrap_r;   /* WRAP_ values */
  uint32_t border;              /* the border color, for WRAP_BORDER */
  int srgb_texels;              /* the texels are sRGB (GL_EXT_texture_sRGB) */
  /* The level with its border texels ((tw + 2) x rows), or NULL: then
   * the border is the border color. ring_dy is 1 when the level has a
   * border row above and below (a 2D texture). */
  const uint32_t *ring;
  int ring_w, ring_dy;
  /* FETCH_ANISO (GL_EXT_texture_filter_anisotropic): the number of
   * samples, and the step between two samples along the long axis of
   * the footprint of a pixel (texel units, 16.16). */
  int aniso;
  int32_t ads, adt;
  int linear;
  GLenum env, base;
  int envc[4];
  int one_d;                    /* a 1D texture: t is not used */
  int rect;                     /* a rectangle texture: s and t are in texels */
  int three_d;                  /* a 3D texture: r selects the image */
  int cube;                     /* a cube map: s, t and r select the face and the texel */
  const uint32_t *face[6];      /* a cube map: the texels of each face */
  /* A depth texture (OpenGL 1.4): the texels are depths of
   * SGL_TEX_DEPTH_MAX. cmp is the function of GL_TEXTURE_COMPARE_FUNC
   * when the compare mode is GL_COMPARE_R_TO_TEXTURE, or 0. */
  int depth;
  GLenum cmp;
  uint32_t border_depth;
  /* A float or integer texture (OpenGL 3.0): the wide texels of the
   * level (4 words for each texel), of each face of a cube map, and the
   * border color. wide_type is GL_FLOAT, GL_INT or GL_UNSIGNED_INT. The
   * samplers of the programs read them; the fixed function reads
   * texels. */
  const uint32_t *wide;
  const uint32_t *wface[6];
  /* An array texture (GL_EXT_texture_array): the number of layers, and
   * array1 is 1 for a 1D array (t selects the layer) and 0 for a 2D
   * array (r selects the layer). Else layers is 0. */
  int layers, array1;
  GLenum wide_type;
  GLfloat wborder[4];
  /* GLSL 1.30 (isampler, usampler): an integer texture gives the bits of
   * its texels, not float values (see IOP_ in progir.h). */
  int raw;
  /* GL_COMBINE: the functions, the sources (SRC_ values or the index of
   * a texture of the frag) and the operands of the arguments, and the
   * scales as shifts. */
  GLenum crgb, calpha;
  int srgb[3], salpha[3];
  GLenum orgb[3], oalpha[3];
  int rgb_shift, alpha_shift;
} tunit;

/* The sources of GL_COMBINE that are not textures. A source that is a
 * texture is the index of its texture in the frag (0 and more). */
enum { SRC_CONSTANT = -1, SRC_PRIMARY = -2, SRC_PREVIOUS = -3, SRC_WHITE = -4 };

/* The state of the fragment operations for one primitive. */
/* Antialiasing uses AA_GRID x AA_GRID samples in each pixel. The
 * coverage of a pixel is the number of samples in the primitive: 0 to
 * AA_FULL. */
#define AA_GRID 4
#define AA_FULL (AA_GRID * AA_GRID)

/* Gives the bits of a pixel that the color mask m keeps. */
static uint32_t keep_bits(const GLboolean m[4]) {
  return (m[3] ? 0 : 0xFF000000u) | (m[0] ? 0 : 0x00FF0000u) | (m[1] ? 0 : 0x0000FF00u) | (m[2] ? 0 : 0x000000FFu);
}

typedef struct frag {
  sgl_context *c;
  int x0, y0, x1, y1;          /* the pixels that can change: [x0, x1) x [y0, y1) */
  int depth_test, depth_write;
  GLenum depth_func;
  int blend;
  int blend_on;                 /* the blend function changes the color, when blending is on */
  GLenum bsrc, bdst, bsrc_a, bdst_a; /* the factors of RGB and of alpha */
  GLenum beq, beq_a;            /* the blend equations of RGB and of alpha */
  int bc[4];                    /* the constant color of blending, 0 to 255 */
  int alpha_test;
  GLenum afunc;
  int aref;
  int fog;
  int fogc[3];
  int stencil;
  sgl_stencil_face st;          /* the stencil test of the face of the primitive */
  int masked;                   /* the color mask is not all on */
  uint32_t keep;                /* the bits of the old pixel that the color mask keeps */
  int write_color;              /* some color is written */
  int logic;                    /* the logical operation is on */
  int srgb;                     /* GL_FRAMEBUFFER_SRGB_EXT: the pixels are sRGB */
  int mrt;                      /* c->mrt: the draw buffers after 0 (glDrawBuffers) */
  GLenum logic_op;
  int index_mode;               /* color index mode: rgba[0] is the index */
  uint32_t imask;               /* the index bits that can change */
  uint32_t index_max;
  int fog_index;
  int stipple;                  /* the polygon stipple is on */
  /* The textures: ntex units that are on, in the order of the units. */
  int ntex;
  int unit[SGL_MAX_TEXTURE_UNITS]; /* the texture unit of each */
  tunit tu[SGL_MAX_TEXTURE_UNITS];
  int combine;                  /* a texture uses GL_COMBINE */
  int late_z;                   /* the alpha test is on: the stencil and depth
                                 * tests come after it */
  GLuint *count;                /* OpenGL 1.5: the counter of the active
                                 * occlusion query, or NULL */
  int aa;                       /* antialiasing is on for the primitive */
  int cov;                      /* the coverage of the pixel, 0 to AA_FULL; with
                                 * ms_cov, a mask of the samples */
  /* Multisample (sgl_set_samples): ms is nonzero when the fragments go
   * to the samples of the window. ms_cov is nonzero when GL_MULTISAMPLE
   * is also on: then the primitives cover samples (in place of the
   * antialiasing of GL_*_SMOOTH), and ms_mask, ms_a2c and ms_a21 apply.
   * ms_dz has the change of the window z from the center of the pixel
   * to each sample. */
  int ms, ms_cov;
  unsigned ms_mask;             /* GL_SAMPLE_COVERAGE: the samples that can change */
  int ms_a2c, ms_a21;           /* GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_ALPHA_TO_ONE */
  int32_t ms_dz[SGL_MS_SAMPLES];
  /* OpenGL 3.0: the keep bits and the blend switch of each draw buffer
   * after 0 (glColorMaski and glEnablei). Entry 0 is not used. */
  uint32_t keep_i[SGL_MAX_DRAW_BUFFERS];
  uint8_t blend_i[SGL_MAX_DRAW_BUFFERS];
} frag;

/* The positions of the samples of multisample in a pixel, in 1/8 pixel
 * from its center: a rotated grid, so that a horizontal or a vertical
 * edge crosses 4 different positions. */
static const signed char ms_pos[SGL_MS_SAMPLES][2] = {{-1, -3}, {3, -1}, {-3, 1}, {1, 3}};

/* GL_EXT_framebuffer_sRGB and GL_EXT_texture_sRGB: the sRGB value of
 * each linear value, and the linear value of each sRGB value (0 to
 * 255). srgb_init fills them. */
static uint8_t linear_to_srgb[256], srgb_to_linear[256];
static void srgb_init(void);

/* Fills the state of texture unit u (the k-th unit that is on) for a
 * primitive from texture t: the level of detail for the scale rho
 * (texels for each pixel), the filter, the wrap modes and the
 * environment. */
static void setup_texture(frag *f, int k, int u, const sgl_texture *t, GLfloat rho) {
  sgl_context *c = f->c;
  const sgl_unit_attrib *ua = &c->a.unit[u];
  tunit *x = &f->tu[k];
  const sgl_level *lv;
  int base = t->base_level, level = base, linear, i;
  GLenum filter;
  /* lambda = log2(rho) + the bias of the texture and of the unit, in
   * the limits of GL_TEXTURE_MIN_LOD and GL_TEXTURE_MAX_LOD. Without a
   * bias, the logarithm is only needed when the texture is minified. */
  GLfloat bias = t->lod_bias + ua->lod_bias, lambda;
  if (bias > SGL_MAX_LOD_BIAS) bias = SGL_MAX_LOD_BIAS;
  if (bias < -SGL_MAX_LOD_BIAS) bias = -SGL_MAX_LOD_BIAS;
  if (bias == 0.0f)
    lambda = rho <= 1.0f ? 0.0f : logf(rho) * 1.442695f;
  else
    lambda = (rho > 0.0f ? logf(rho) * 1.442695f : -2.0f * SGL_MAX_LOD_BIAS) + bias;
  if (lambda < t->min_lod) lambda = t->min_lod;
  if (lambda > t->max_lod) lambda = t->max_lod;
  if (lambda <= 0.0f) {
    filter = t->mag_filter;
  } else {
    filter = t->min_filter;
    if (filter != GL_NEAREST && filter != GL_LINEAR && t->complete) {
      /* The level of the mipmap: the nearest one to lambda. */
      int max = base;
      while (max + 1 < SGL_MAX_TEXTURE_LEVELS && max + 1 <= t->max_level && t->level[max + 1].texels) max++;
      level = base + (int)(lambda + 0.5f);
      if (filter == GL_NEAREST_MIPMAP_LINEAR || filter == GL_LINEAR_MIPMAP_LINEAR) level = base + (int)lambda;
      if (level > max) level = max;
    }
  }
  linear = filter == GL_LINEAR || filter == GL_LINEAR_MIPMAP_NEAREST || filter == GL_LINEAR_MIPMAP_LINEAR;
  lv = &t->level[level];
  f->unit[k] = u;
  /* The texels of an sRGB texture become linear before the filter. */
  x->srgb_texels = sgl_is_srgb(lv->internal);
  if (x->srgb_texels) srgb_init();
  x->texels = lv->texels;
  x->wide = lv->wide;
  x->raw = 0;
  if (x->wide) {
    const sgl_wide_format *wf = sgl_wide_format_of(lv->internal);
    x->wide_type = wf->type == GL_INT || wf->type == GL_UNSIGNED_INT ? wf->type : GL_FLOAT;
    for (i = 0; i < 4; i++) x->wborder[i] = t->border_color[i];
  }
  x->tw = lv->width;
  x->th = lv->height;
  x->wmask = lv->width - 1;
  x->hmask = lv->height - 1;
  x->wlog = lv->wlog;
  x->wrap_s = wrap_of(t->wrap_s);
  /* A 1D texture has one row: t does not change the texel. */
  x->wrap_t = t->target == GL_TEXTURE_1D ? WRAP_REPEAT : wrap_of(t->wrap_t);
  x->wrap_r = wrap_of(t->wrap_r);
  x->ring = t->target == GL_TEXTURE_1D || t->target == GL_TEXTURE_2D ? lv->bordered : NULL;
  x->ring_w = lv->width + 2;
  x->ring_dy = t->target == GL_TEXTURE_2D ? 1 : 0;
  if (t->target == GL_TEXTURE_CUBE_MAP) {
    /* The faces of a cube map have no border. */
    if (x->wrap_s == WRAP_CLAMP) x->wrap_s = WRAP_EDGE;
    if (x->wrap_t == WRAP_CLAMP) x->wrap_t = WRAP_EDGE;
    if (x->wrap_s == WRAP_MO_CLAMP) x->wrap_s = WRAP_MO_EDGE;
    if (x->wrap_t == WRAP_MO_CLAMP) x->wrap_t = WRAP_MO_EDGE;
  }
  x->hlog = lv->hlog;
  x->dmask = lv->depth - 1;
  x->image_size = (size_t)lv->width * (size_t)lv->height;
  x->wrap_s = wrap_for_size(x->wrap_s, lv->width);
  x->wrap_t = wrap_for_size(x->wrap_t, lv->height);
  x->wrap_r = wrap_for_size(x->wrap_r, lv->depth);
  x->three_d = t->target == GL_TEXTURE_3D;
  x->cube = t->target == GL_TEXTURE_CUBE_MAP;
  if (x->cube) {
    /* sgl_base_level and t->complete make sure that each face has the
     * level. */
    x->face[0] = lv->texels;
    x->wface[0] = lv->wide;
    for (i = 1; i < 6; i++) {
      x->face[i] = t->faces[i - 1][level].texels;
      x->wface[i] = t->faces[i - 1][level].wide;
    }
    /* All the faces must have wide texels, else they use the texels. */
    for (i = 0; i < 6; i++)
      if (!x->wface[i]) x->wide = NULL;
  }
  x->border = 0;
  for (i = 0; i < 4; i++) {
    static const int shift[4] = {16, 8, 0, 24};
    uint32_t v = (uint32_t)(sgl_clamp01(t->border_color[i]) * 255.0f + 0.5f);
    /* The border color is linear: fetch makes the texels of an sRGB
     * texture linear, so it gets the sRGB value here. */
    if (x->srgb_texels && i < 3) v = linear_to_srgb[v];
    x->border |= v << shift[i];
  }
  x->linear = linear;
  x->env = ua->env_mode;
  /* An R or RG texel has 0 in the components that it does not have and
   * 1 in alpha: the texture environment uses it as RGB. */
  x->base = lv->base == GL_RED || lv->base == GL_RG ? GL_RGB : lv->base;
  x->one_d = t->target == GL_TEXTURE_1D;
  x->rect = t->target == GL_TEXTURE_RECTANGLE_ARB;
  x->depth = lv->base == GL_DEPTH_COMPONENT;
  x->cmp = 0;
  if (x->depth) {
    /* The texel of a depth texture is a luminance, an intensity or an
     * alpha (GL_DEPTH_TEXTURE_MODE). */
    x->base = t->depth_mode;
    if (t->compare_mode == GL_COMPARE_R_TO_TEXTURE) x->cmp = t->compare_func;
    x->border_depth = (uint32_t)(sgl_clamp01(t->border_color[0]) * (GLfloat)SGL_TEX_DEPTH_MAX);
  }
  x->kind = x->three_d ? FETCH_3D : x->cube ? FETCH_CUBE : x->depth ? FETCH_DEPTH : FETCH_PLAIN;
  x->layers = 0;
  x->array1 = t->target == GL_TEXTURE_1D_ARRAY;
  if (x->array1) {
    /* A 1D array is a 2D level: each row is a layer of one row. */
    x->layers = lv->height;
    x->th = 1;
    x->hmask = 0;
    x->hlog = 0;
    x->wrap_t = WRAP_REPEAT;
    x->image_size = (size_t)lv->width;
    x->kind = FETCH_LAYER;
  } else if (t->target == GL_TEXTURE_2D_ARRAY) {
    /* A 2D array keeps its layers as the images of a 3D level. */
    x->layers = lv->depth;
    x->kind = FETCH_LAYER;
  }
  if (x->layers) x->ring = NULL;
  x->aniso = 1;
  x->envc[0] = (int)(ua->env_color[0] * 255.0f + 0.5f);
  x->envc[1] = (int)(ua->env_color[1] * 255.0f + 0.5f);
  x->envc[2] = (int)(ua->env_color[2] * 255.0f + 0.5f);
  x->envc[3] = (int)(ua->env_color[3] * 255.0f + 0.5f);
  if (x->env == GL_COMBINE) {
    x->crgb = ua->combine_rgb;
    x->calpha = ua->combine_alpha;
    for (i = 0; i < 3; i++) {
      x->orgb[i] = ua->op_rgb[i];
      x->oalpha[i] = ua->op_alpha[i];
    }
    x->rgb_shift = ua->rgb_scale == 4.0f ? 2 : ua->rgb_scale == 2.0f ? 1 : 0;
    x->alpha_shift = ua->alpha_scale == 4.0f ? 2 : ua->alpha_scale == 2.0f ? 1 : 0;
  }
}

/* Gives the SRC_ value or the texture index of a source of GL_COMBINE
 * of texture k of f. */
static int source_of(const frag *f, int k, GLenum src) {
  int i;
  switch (src) {
    case GL_TEXTURE: return k;
    case GL_CONSTANT: return SRC_CONSTANT;
    case GL_PRIMARY_COLOR: return SRC_PRIMARY;
    case GL_PREVIOUS: return SRC_PREVIOUS;
    default:
      /* GL_TEXTUREn: the texture of unit n, when it is on. */
      for (i = 0; i < f->ntex; i++)
        if ((GLenum)(GL_TEXTURE0 + f->unit[i]) == src) return i;
      return SRC_WHITE;
  }
}

/* Completes the texture state of a primitive when all the textures are
 * set up: the sources of GL_COMBINE, which can name other units. */
static void finish_textures(frag *f) {
  int k, i;
  f->combine = 0;
  for (k = 0; k < f->ntex; k++) {
    tunit *x = &f->tu[k];
    const sgl_unit_attrib *ua = &f->c->a.unit[f->unit[k]];
    if (x->env != GL_COMBINE) continue;
    f->combine = 1;
    for (i = 0; i < 3; i++) {
      x->srgb[i] = source_of(f, k, ua->src_rgb[i]);
      x->salpha[i] = source_of(f, k, ua->src_alpha[i]);
    }
  }
}

/* Fills the sRGB tables, one time. A second fill in another thread
 * writes the same values. */
static void srgb_init(void) {
  static volatile int done;
  int i;
  if (done) return;
  for (i = 0; i < 256; i++) {
    float v = (float)i / 255.0f, s, l;
    s = v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f;
    l = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    linear_to_srgb[i] = (uint8_t)(s * 255.0f + 0.5f);
    srgb_to_linear[i] = (uint8_t)(l * 255.0f + 0.5f);
  }
  done = 1;
}

/* Fills the fragment state of a primitive from the context. */
static void setup_frag(frag *f, sgl_context *c) {
  const sgl_attrib *a = &c->a;
  f->c = c;
  f->x0 = 0;
  f->y0 = 0;
  f->x1 = c->width;
  f->y1 = c->height;
  if (a->enabled[SGL_SCISSOR_TEST]) {
    if (a->scissor[0] > f->x0) f->x0 = a->scissor[0];
    if (a->scissor[1] > f->y0) f->y0 = a->scissor[1];
    if (a->scissor[0] + a->scissor[2] < f->x1) f->x1 = a->scissor[0] + a->scissor[2];
    if (a->scissor[1] + a->scissor[3] < f->y1) f->y1 = a->scissor[1] + a->scissor[3];
  }
  /* A framebuffer object can have no depth buffer: then there is no
   * depth test. */
  f->depth_test = a->enabled[SGL_DEPTH_TEST] && c->depth;
  f->depth_write = f->depth_test && a->depth_mask;
  f->depth_func = a->depth_func;
  /* Blending that gives the source is off. The other draw buffers can
   * blend while draw buffer 0 does not. */
  f->blend_on = (a->enabled[SGL_BLEND] || c->mrt) &&
                !(a->blend_eq == GL_FUNC_ADD && a->blend_eq_alpha == GL_FUNC_ADD && a->blend_src == GL_ONE && a->blend_dst == GL_ZERO &&
               a->blend_src_alpha == GL_ONE && a->blend_dst_alpha == GL_ZERO);
  f->blend = a->enabled[SGL_BLEND] && f->blend_on;
  f->bsrc = a->blend_src;
  f->bdst = a->blend_dst;
  f->bsrc_a = a->blend_src_alpha;
  f->bdst_a = a->blend_dst_alpha;
  f->beq = a->blend_eq;
  f->beq_a = a->blend_eq_alpha;
  f->bc[0] = (int)(a->blend_color[0] * 255.0f + 0.5f);
  f->bc[1] = (int)(a->blend_color[1] * 255.0f + 0.5f);
  f->bc[2] = (int)(a->blend_color[2] * 255.0f + 0.5f);
  f->bc[3] = (int)(a->blend_color[3] * 255.0f + 0.5f);
  f->alpha_test = a->enabled[SGL_ALPHA_TEST] && a->alpha_func != GL_ALWAYS;
  f->afunc = a->alpha_func;
  f->aref = (int)(a->alpha_ref * 255.0f + 0.5f);
  f->fog = a->enabled[SGL_FOG];
  f->fogc[0] = (int)(a->fog_color[0] * 255.0f + 0.5f);
  f->fogc[1] = (int)(a->fog_color[1] * 255.0f + 0.5f);
  f->fogc[2] = (int)(a->fog_color[2] * 255.0f + 0.5f);
  /* The stencil buffer is made on first use: when the test is on before
   * a glClear of the stencil buffer, it is all 0. */
  f->stencil = a->enabled[SGL_STENCIL_TEST] && sgl_need_stencil(c);
  /* A back face uses the stencil test of the back faces: that of
   * GL_EXT_stencil_two_side while it is on, else that of OpenGL 2.0. */
  if (c->back_facing) {
    f->st = a->stencil_back[a->enabled[SGL_STENCIL_TEST_TWO_SIDE] ? 1 : 0];
  } else {
    f->st.func = a->stencil_func;
    f->st.ref = a->stencil_ref;
    f->st.mask = a->stencil_mask;
    f->st.writemask = a->stencil_writemask;
    f->st.fail = a->stencil_fail;
    f->st.zfail = a->stencil_zfail;
    f->st.zpass = a->stencil_zpass;
  }
  f->keep = keep_bits(a->color_mask) | c->fmt_keep[0];
  f->masked = f->keep != 0;
  f->mrt = c->index_mode ? 0 : c->mrt;
  f->write_color = f->keep != 0xFFFFFFFFu && a->draw_buffers[0] != GL_NONE;
  {
    /* The other draw buffers: some color is written when one of them
     * has a mask that is not all off. */
    int k;
    for (k = 1; k < f->mrt && k < SGL_MAX_DRAW_BUFFERS; k++) {
      f->keep_i[k] = keep_bits(a->color_mask_i[k]) | c->fmt_keep[k];
      f->blend_i[k] = (uint8_t)(f->blend_on && a->blend_i[k]);
      if (f->keep_i[k] != 0xFFFFFFFFu) f->write_color = 1;
    }
  }
  f->ntex = 0;
  f->combine = 0;
  f->count = c->query ? &c->query->result : NULL;
  f->stipple = a->enabled[SGL_POLYGON_STIPPLE];
  f->index_mode = c->index_mode;
  f->logic_op = a->logic_op;
  f->srgb = 0;
  if (c->index_mode) {
    /* Color index mode: no blending, alpha test or texture. */
    f->blend = 0;
    f->alpha_test = 0;
    f->index_max = c->index_max;
    f->imask = a->index_mask & c->index_max;
    f->write_color = f->imask != 0 && a->draw_buffers[0] != GL_NONE;
    f->logic = a->enabled[SGL_INDEX_LOGIC_OP] && a->logic_op != GL_COPY;
    f->fog_index = (int)(a->fog_index + 0.5f);
  } else {
    f->logic = a->enabled[SGL_COLOR_LOGIC_OP] && a->logic_op != GL_COPY;
    /* The logical operation replaces blending. */
    if (f->logic) {
      int k;
      f->blend = 0;
      for (k = 1; k < SGL_MAX_DRAW_BUFFERS; k++) f->blend_i[k] = 0;
    }
    f->srgb = a->enabled[SGL_FRAMEBUFFER_SRGB];
    if (f->srgb) srgb_init();
  }
  /* The stencil and the depth tests come after the alpha test. Without
   * the alpha test, they come first: a fragment that fails them gets
   * no texture. */
  f->late_z = f->alpha_test;
  f->aa = 0;
  f->cov = AA_FULL;
  memset(f->ms_dz, 0, sizeof f->ms_dz);
  f->ms = c->ms_color && !c->fbo && !c->index_mode;
  f->ms_cov = f->ms && a->enabled[SGL_MULTISAMPLE];
  f->ms_mask = (1u << SGL_MS_SAMPLES) - 1;
  f->ms_a2c = f->ms_a21 = 0;
  if (f->ms) {
    /* Each sample has its own depth test: the tests come last. */
    f->late_z = 1;
  }
  if (f->ms_cov) {
    f->ms_a2c = a->enabled[SGL_SAMPLE_ALPHA_TO_COVERAGE];
    f->ms_a21 = a->enabled[SGL_SAMPLE_ALPHA_TO_ONE];
    if (a->enabled[SGL_SAMPLE_COVERAGE]) {
      int n = (int)(sgl_clamp01(a->sample_coverage) * (GLfloat)SGL_MS_SAMPLES + 0.5f);
      f->ms_mask = (1u << n) - 1;
      if (a->sample_invert) f->ms_mask ^= (1u << SGL_MS_SAMPLES) - 1;
    }
  }
}

/* Gives the logical operation op of the source value s and the
 * destination value d. */
static inline uint32_t logic(GLenum op, uint32_t s, uint32_t d) {
  switch (op) {
    case GL_CLEAR: return 0;
    case GL_AND: return s & d;
    case GL_AND_REVERSE: return s & ~d;
    case GL_COPY: return s;
    case GL_AND_INVERTED: return ~s & d;
    case GL_NOOP: return d;
    case GL_XOR: return s ^ d;
    case GL_OR: return s | d;
    case GL_NOR: return ~(s | d);
    case GL_EQUIV: return ~(s ^ d);
    case GL_INVERT: return ~d;
    case GL_OR_REVERSE: return s | ~d;
    case GL_COPY_INVERTED: return ~s;
    case GL_OR_INVERTED: return ~s | d;
    case GL_NAND: return ~(s & d);
    default: return 0xFFFFFFFFu; /* GL_SET */
  }
}

/* Gives 1 when the comparison func of a and b passes. */
static inline int compare(GLenum func, uint32_t a, uint32_t b) {
  switch (func) {
    case GL_NEVER: return 0;
    case GL_LESS: return a < b;
    case GL_EQUAL: return a == b;
    case GL_LEQUAL: return a <= b;
    case GL_GREATER: return a > b;
    case GL_NOTEQUAL: return a != b;
    case GL_GEQUAL: return a >= b;
    default: return 1;
  }
}

/* Gives (a * b) / 255 for a and b in [0, 255]. */
static inline int mul255(int a, int b) {
  int32_t t = SGL_MUL16(a, b) + 128;
  return (t + (t >> 8)) >> 8;
}

/* Antialiasing: multiplies the alpha (0 to 255) of a fragment by the
 * coverage of its pixel. */
static inline void apply_cov(const frag *f, int rgba[4]) {
  /* Multisample: the coverage is a mask of the samples. */
  if (f->ms_cov) return;
  if (f->aa) rgba[3] = (rgba[3] * f->cov + AA_FULL / 2) / AA_FULL;
}

/* Gives the texel index of x (any integer) by the wrap mode of a size
 * of mask + 1 texels, or -1 or mask + 1 for the border before or after
 * the texels. WRAP_REPEAT and WRAP_MIRROR need a power of two. */
static inline int wrap_coord(int x, int mask, int mode) {
  switch (mode) {
    case WRAP_REPEAT: return x & mask;
    case WRAP_MIRROR: {
      int p = x & (2 * mask + 1);
      return p > mask ? 2 * mask + 1 - p : p;
    }
    case WRAP_REPEAT_N: {
      int p = x % (mask + 1);
      return p < 0 ? p + mask + 1 : p;
    }
    case WRAP_MIRROR_N: {
      int p = x % (2 * mask + 2);
      if (p < 0) p += 2 * mask + 2;
      return p > mask ? 2 * mask + 1 - p : p;
    }
    case WRAP_BORDER: case WRAP_CLAMP: return x < 0 ? -1 : (x > mask ? mask + 1 : x);
    /* Texel x < 0 is the mirror of texel -1 - x. */
    case WRAP_MO_BORDER: case WRAP_MO_CLAMP:
      if (x < 0) x = -1 - x;
      return x > mask ? mask + 1 : x;
    case WRAP_MO_EDGE:
      if (x < 0) x = -1 - x;
      return x > mask ? mask : x;
    default: return x < 0 ? 0 : (x > mask ? mask : x);
  }
}

/* Gives the index of the first texel of row y of a level of unit f. */
#define ROW(f, y) ((f)->wlog >= 0 ? (size_t)(y) << (f)->wlog : (size_t)(y) * (size_t)(f)->tw)

/* Gives the linear value of an sRGB texel p: the alpha stays. */
static inline uint32_t linear_texel(uint32_t p) {
  return (p & 0xFF000000u) | ((uint32_t)srgb_to_linear[(p >> 16) & 0xFF] << 16) |
         ((uint32_t)srgb_to_linear[(p >> 8) & 0xFF] << 8) | srgb_to_linear[p & 0xFF];
}

/* Gives the texel at x, y (texel indices from wrap_coord) of the image
 * img of a unit. */
static inline uint32_t texel_at(const tunit *f, const uint32_t *img, int x, int y) {
  if ((unsigned)x > (unsigned)f->wmask || (unsigned)y > (unsigned)f->hmask) {
    /* The border: a border texel of the level, or the border color. */
    if (f->ring) return f->ring[(y + f->ring_dy) * f->ring_w + x + 1];
    return f->border;
  }
  return img[ROW(f, y) + x];
}

/* Gives the wrap mode for the nearest filter: GL_CLAMP gives the texel
 * of the edge. */
static inline int nearest_wrap(int mode) {
  return mode == WRAP_CLAMP ? WRAP_EDGE : (mode == WRAP_MO_CLAMP ? WRAP_MO_EDGE : mode);
}

/* Clamps s (texel units, 16.16) for GL_CLAMP to [0, size], and for
 * GL_MIRROR_CLAMP_EXT to [-size, size]. Other modes keep s. */
static inline int32_t clamp_wrap(int32_t s, int mask, int mode) {
  int32_t top = (int32_t)(mask + 1) << 16;
  if (mode == WRAP_CLAMP) return s < 0 ? 0 : (s > top ? top : s);
  if (mode == WRAP_MO_CLAMP) return s < -top ? -top : (s > top ? top : s);
  return s;
}

/* Gives a texel of image img of the texture of a unit at s, t (texel
 * units, 16.16). */
static inline uint32_t fetch_at(const tunit *f, const uint32_t *img, int32_t s, int32_t t) {
  if (!f->linear) {
    int x = s >> 16, y = t >> 16;
    uint32_t p;
    if (f->wrap_s == WRAP_REPEAT && f->wrap_t == WRAP_REPEAT)
      p = img[ROW(f, y & f->hmask) + (x & f->wmask)];
    else /* the nearest filter with GL_CLAMP gives the texel of the edge */
      p = texel_at(f, img, wrap_coord(x, f->wmask, nearest_wrap(f->wrap_s)),
                   wrap_coord(y, f->hmask, nearest_wrap(f->wrap_t)));
    return f->srgb_texels ? linear_texel(p) : p;
  } else {
    int32_t u, v;
    s = clamp_wrap(s, f->wmask, f->wrap_s);
    t = clamp_wrap(t, f->hmask, f->wrap_t);
    u = s - 0x8000;
    v = t - 0x8000;
    int x0 = u >> 16, y0 = v >> 16;
    int fx = (u >> 8) & 0xFF, fy = (v >> 8) & 0xFF;
    int x1 = wrap_coord(x0 + 1, f->wmask, f->wrap_s), y1 = wrap_coord(y0 + 1, f->hmask, f->wrap_t);
    uint32_t p00, p10, p01, p11, out = 0;
    int shift;
    x0 = wrap_coord(x0, f->wmask, f->wrap_s);
    y0 = wrap_coord(y0, f->hmask, f->wrap_t);
    p00 = texel_at(f, img, x0, y0);
    p10 = texel_at(f, img, x1, y0);
    p01 = texel_at(f, img, x0, y1);
    p11 = texel_at(f, img, x1, y1);
    /* sRGB: the filter mixes linear values. */
    if (f->srgb_texels) {
      p00 = linear_texel(p00);
      p10 = linear_texel(p10);
      p01 = linear_texel(p01);
      p11 = linear_texel(p11);
    }
    for (shift = 0; shift < 32; shift += 8) {
      int c00 = (int)((p00 >> shift) & 0xFF), c10 = (int)((p10 >> shift) & 0xFF);
      int c01 = (int)((p01 >> shift) & 0xFF), c11 = (int)((p11 >> shift) & 0xFF);
      /* 8-bit weights, so that each product fits in 16 bits. */
      int top = c00 + (SGL_MUL16(c10 - c00, fx) >> 8);
      int bot = c01 + (SGL_MUL16(c11 - c01, fx) >> 8);
      int v2 = top + (SGL_MUL16(bot - top, fy) >> 8);
      out |= (uint32_t)v2 << shift;
    }
    return out;
  }
}

/* Gives the image z of a 3D texture, or NULL for the border. */
static inline const uint32_t *image_of(const tunit *f, int z) {
  return (unsigned)z > (unsigned)f->dmask ? NULL : f->texels + (size_t)z * f->image_size;
}

/* Gives a texel of a 3D texture at s, t, r (texel units, 16.16). The
 * linear filter mixes the two nearest images. */
static uint32_t fetch3(const tunit *f, int32_t s, int32_t t, int32_t r) {
  const uint32_t *i0, *i1;
  uint32_t p0, p1, out = 0;
  int z0, fz, shift;
  if (!f->linear) {
    i0 = image_of(f, wrap_coord(r >> 16, f->dmask, nearest_wrap(f->wrap_r)));
    return i0 ? fetch_at(f, i0, s, t) : f->border;
  }
  r = clamp_wrap(r, f->dmask, f->wrap_r);
  r -= 0x8000;
  z0 = r >> 16;
  fz = (r >> 8) & 0xFF;
  i0 = image_of(f, wrap_coord(z0, f->dmask, f->wrap_r));
  i1 = image_of(f, wrap_coord(z0 + 1, f->dmask, f->wrap_r));
  p0 = i0 ? fetch_at(f, i0, s, t) : f->border;
  p1 = i1 ? fetch_at(f, i1, s, t) : f->border;
  for (shift = 0; shift < 32; shift += 8) {
    int c0 = (int)((p0 >> shift) & 0xFF), c1 = (int)((p1 >> shift) & 0xFF);
    out |= (uint32_t)(c0 + (SGL_MUL16(c1 - c0, fz) >> 8)) << shift;
  }
  return out;
}

/* Gives a texel of a cube map for the direction s, t, r (16.16). The
 * largest component selects the face; the other two, divided by it,
 * select the texel. */
static int cube_coords(const tunit *f, int32_t s, int32_t t, int32_t r, int32_t *ps, int32_t *pt);

static uint32_t fetch_cube(const tunit *f, int32_t s, int32_t t, int32_t r) {
  int32_t sc, tc;
  int face = cube_coords(f, s, t, r, &sc, &tc);
  return face < 0 ? f->face[0][0] : fetch_at(f, f->face[face], sc, tc);
}

/* Gives the face of a cube map for the direction s, t, r (16.16), and
 * the coordinates in the face (texel units, 16.16) in *ps and *pt. The
 * largest component selects the face; the other two, divided by it,
 * select the texel. Gives -1 for the direction 0. */
static int cube_coords(const tunit *f, int32_t s, int32_t t, int32_t r, int32_t *ps, int32_t *pt) {
  int32_t as = s < 0 ? -s : s, at = t < 0 ? -t : t, ar = r < 0 ? -r : r, sc, tc, ma;
  int face;
  if (as >= at && as >= ar) {
    ma = as;
    face = s >= 0 ? 0 : 1;
    sc = s >= 0 ? -r : r;
    tc = -t;
  } else if (at >= ar) {
    ma = at;
    face = t >= 0 ? 2 : 3;
    sc = s;
    tc = t >= 0 ? r : -r;
  } else {
    ma = ar;
    face = r >= 0 ? 4 : 5;
    sc = r >= 0 ? s : -s;
    tc = -t;
  }
  if (ma == 0) return -1;
  /* Make ma less than 2^15, so that sc * 2^15 fits in 32 bits. */
  while (ma > 0x7FFF) {
    ma >>= 1;
    sc >>= 1;
    tc >>= 1;
  }
  /* (sc / ma + 1) / 2 in 0.16, then in texels (16.16). */
  *ps = (sc * 32768 / ma + 32768) * f->tw;
  *pt = (tc * 32768 / ma + 32768) * f->th;
  return face;
}

/* Gives the depth texel at x, y (texel indices from wrap_coord) of a
 * unit. */
static inline uint32_t depth_at(const tunit *f, const uint32_t *img, int x, int y) {
  if ((unsigned)x > (unsigned)f->wmask || (unsigned)y > (unsigned)f->hmask) return f->border_depth;
  return img[ROW(f, y) + x];
}

/* Gives the value (0 to 255) of the depth texel d of a unit: the
 * result of the comparison with ref, or the depth. */
static inline int depth_value(const tunit *f, uint32_t d, uint32_t ref) {
  if (!f->cmp) return (int)(d >> 22);
  return compare(f->cmp, ref, d) ? 255 : 0;
}

/* Gives a texel of image img of a depth texture at s, t (texel units,
 * 16.16). ref is the reference of the comparison, in units of
 * SGL_TEX_DEPTH_MAX. The linear filter mixes the results of four
 * comparisons, which makes the edges of shadows soft. */
static uint32_t depth_texel(const tunit *f, const uint32_t *img, int32_t s, int32_t t, uint32_t ref) {
  int v;
  if (!f->linear) {
    v = depth_value(f, depth_at(f, img, wrap_coord(s >> 16, f->wmask, f->wrap_s), wrap_coord(t >> 16, f->hmask, f->wrap_t)),
                    ref);
  } else {
    int32_t u = s - 0x8000, w = t - 0x8000;
    int x0 = u >> 16, y0 = w >> 16, fx = (u >> 8) & 0xFF, fy = (w >> 8) & 0xFF;
    int x1 = wrap_coord(x0 + 1, f->wmask, f->wrap_s), y1 = wrap_coord(y0 + 1, f->hmask, f->wrap_t);
    int c00, c10, c01, c11, top, bot;
    x0 = wrap_coord(x0, f->wmask, f->wrap_s);
    y0 = wrap_coord(y0, f->hmask, f->wrap_t);
    c00 = depth_value(f, depth_at(f, img, x0, y0), ref);
    c10 = depth_value(f, depth_at(f, img, x1, y0), ref);
    c01 = depth_value(f, depth_at(f, img, x0, y1), ref);
    c11 = depth_value(f, depth_at(f, img, x1, y1), ref);
    top = c00 + (SGL_MUL16(c10 - c00, fx) >> 8);
    bot = c01 + (SGL_MUL16(c11 - c01, fx) >> 8);
    v = top + (SGL_MUL16(bot - top, fy) >> 8);
  }
  switch (f->base) {
    case GL_INTENSITY: return (uint32_t)v * 0x01010101u;
    case GL_ALPHA: return ((uint32_t)v << 24) | 0x00FFFFFFu;
    default: return 0xFF000000u | (uint32_t)v * 0x010101u;
  }
}

/* Gives a texel of a 1D or 2D depth texture at s, t (texel units,
 * 16.16); r is the reference of the comparison (see depth_texel). */
static uint32_t fetch_depth(const tunit *f, int32_t s, int32_t t, int32_t r) {
  return depth_texel(f, f->texels, s, t, r < 0 ? 0 : ((uint32_t)r > SGL_TEX_DEPTH_MAX ? SGL_TEX_DEPTH_MAX : (uint32_t)r));
}


/* Gives the mean of the samples of the anisotropic filter of a unit at
 * s, t (texel units, 16.16): f->aniso samples on a line through s, t. */
static uint32_t fetch_aniso(const tunit *f, int32_t s, int32_t t) {
  uint32_t sum[4] = {0, 0, 0, 0}, v = 0;
  int i, ch, n = f->aniso;
  int32_t ss = s - (int32_t)(((int64_t)f->ads * (n - 1)) / 2);
  int32_t tt = t - (int32_t)(((int64_t)f->adt * (n - 1)) / 2);
  for (i = 0; i < n; i++, ss += f->ads, tt += f->adt) {
    uint32_t p = fetch_at(f, f->texels, ss, tt);
    for (ch = 0; ch < 4; ch++) sum[ch] += (p >> (ch * 8)) & 0xFF;
  }
  for (ch = 0; ch < 4; ch++) v |= ((sum[ch] + (uint32_t)n / 2) / (uint32_t)n) << (ch * 8);
  return v;
}

/* Gives the layer of an array texture of a unit at the layer
 * coordinate lc (16.16): the nearest layer, in the limits. */
static inline int layer_of(const tunit *f, int32_t lc) {
  int layer = (int)((lc + 0x8000) >> 16);
  return layer < 0 ? 0 : (layer >= f->layers ? f->layers - 1 : layer);
}

/* Gives a texel of an array texture of a unit: s (and t for a 2D
 * array) in texel units, and the layer in t (1D array) or r (2D array),
 * all 16.16. */
static uint32_t fetch_layer(const tunit *f, int32_t s, int32_t t, int32_t r) {
  int layer = layer_of(f, f->array1 ? t : r);
  return fetch_at(f, f->texels + (size_t)layer * f->image_size, s, f->array1 ? 0 : t);
}

/* Gives a texel of a depth cube map or a depth array texture at s, t, r
 * (the coordinates of fetch) with the reference ref of the comparison
 * (0 to 1), for the shadow samplers of GLSL 1.30. */
static uint32_t fetch_depth_image(const tunit *f, int32_t s, int32_t t, int32_t r, GLfloat ref) {
  uint32_t q = (uint32_t)((double)sgl_clamp01(ref) * (double)SGL_TEX_DEPTH_MAX);
  if (f->cube) {
    int32_t sc, tc;
    int face = cube_coords(f, s, t, r, &sc, &tc);
    return depth_texel(f, f->face[face < 0 ? 0 : face], sc, tc, q);
  }
  return depth_texel(f, f->texels + (size_t)layer_of(f, f->array1 ? t : r) * f->image_size, s, f->array1 ? 0 : t, q);
}

/* Gives a texel of the texture of a unit at s, t and, for a 3D
 * texture, r (texel units, 16.16). For a cube map, s, t and r are the
 * direction (16.16). For a depth texture, r is the reference of the
 * comparison. */
static inline uint32_t fetch(const tunit *f, int32_t s, int32_t t, int32_t r) {
  switch (f->kind) {
    case FETCH_PLAIN: return fetch_at(f, f->texels, s, t);
    case FETCH_3D: return fetch3(f, s, t, r);
    case FETCH_CUBE: return fetch_cube(f, s, t, r);
    case FETCH_ANISO: return fetch_aniso(f, s, t);
    case FETCH_LAYER: return fetch_layer(f, s, t, r);
    default: return fetch_depth(f, s, t, r);
  }
}

/* ---- Float and integer texels (OpenGL 3.0) ----
 *
 * Only the samplers of the programs read the wide texels, thus these
 * functions are not in the path of the fixed function. They take the
 * coordinates of fetch. */

/* Gives the wide texel at x, y (texel indices from wrap_coord) of image
 * img of a unit in out, or the border color outside the image. */
static void wide_texel(const tunit *f, const uint32_t *img, int x, int y, GLfloat out[4]) {
  const uint32_t *p;
  int k;
  if (!img || (unsigned)x > (unsigned)f->wmask || (unsigned)y > (unsigned)f->hmask) {
    memcpy(out, f->wborder, sizeof f->wborder);
    if (f->raw)
      for (k = 0; k < 4; k++) {
        uint32_t w = f->wide_type == GL_INT ? (uint32_t)(int32_t)f->wborder[k] : (uint32_t)f->wborder[k];
        memcpy(&out[k], &w, sizeof w);
      }
    return;
  }
  p = img + (ROW(f, y) + (size_t)x) * 4;
  if (f->raw)
    memcpy(out, p, 16);
  else if (f->wide_type == GL_INT)
    for (k = 0; k < 4; k++) out[k] = (GLfloat)(int32_t)p[k];
  else if (f->wide_type == GL_UNSIGNED_INT)
    for (k = 0; k < 4; k++) out[k] = (GLfloat)p[k];
  else
    memcpy(out, p, 16);
}

/* Gives the wide texel of image img of a unit at s, t (texel units,
 * 16.16) in out. An integer texture has no linear filter. */
static void wide_at(const tunit *f, const uint32_t *img, int32_t s, int32_t t, GLfloat out[4]) {
  int32_t u, v;
  int x0, y0, x1, y1, k;
  GLfloat fx, fy, p00[4], p10[4], p01[4], p11[4];
  if (!f->linear || f->wide_type != GL_FLOAT) {
    wide_texel(f, img, wrap_coord(s >> 16, f->wmask, nearest_wrap(f->wrap_s)),
               wrap_coord(t >> 16, f->hmask, nearest_wrap(f->wrap_t)), out);
    return;
  }
  u = clamp_wrap(s, f->wmask, f->wrap_s) - 0x8000;
  v = clamp_wrap(t, f->hmask, f->wrap_t) - 0x8000;
  x0 = u >> 16;
  y0 = v >> 16;
  fx = (GLfloat)(u & 0xFFFF) * (1.0f / 65536.0f);
  fy = (GLfloat)(v & 0xFFFF) * (1.0f / 65536.0f);
  x1 = wrap_coord(x0 + 1, f->wmask, f->wrap_s);
  y1 = wrap_coord(y0 + 1, f->hmask, f->wrap_t);
  x0 = wrap_coord(x0, f->wmask, f->wrap_s);
  y0 = wrap_coord(y0, f->hmask, f->wrap_t);
  wide_texel(f, img, x0, y0, p00);
  wide_texel(f, img, x1, y0, p10);
  wide_texel(f, img, x0, y1, p01);
  wide_texel(f, img, x1, y1, p11);
  for (k = 0; k < 4; k++) {
    GLfloat top = p00[k] + (p10[k] - p00[k]) * fx, bot = p01[k] + (p11[k] - p01[k]) * fx;
    out[k] = top + (bot - top) * fy;
  }
}

/* Gives the wide texel of the texture of a unit at s, t, r (the
 * coordinates of fetch) in out. */
static void fetch_wide(const tunit *f, int32_t s, int32_t t, int32_t r, GLfloat out[4]) {
  if (f->layers) {
    int layer = layer_of(f, f->array1 ? t : r);
    wide_at(f, f->wide + (size_t)layer * f->image_size * 4, s, f->array1 ? 0 : t, out);
  } else if (f->cube) {
    int32_t sc, tc;
    int face = cube_coords(f, s, t, r, &sc, &tc);
    if (face < 0) wide_texel(f, f->wface[0], 0, 0, out);
    else wide_at(f, f->wface[face], sc, tc, out);
  } else if (f->three_d) {
    /* The nearest image, or a mix of the two nearest images. */
    GLfloat a[4], b[4], fz;
    int z0, k;
    const uint32_t *i0, *i1;
    if (!f->linear || f->wide_type != GL_FLOAT) {
      z0 = wrap_coord(r >> 16, f->dmask, nearest_wrap(f->wrap_r));
      wide_at(f, (unsigned)z0 > (unsigned)f->dmask ? NULL : f->wide + (size_t)z0 * f->image_size * 4, s, t, out);
      return;
    }
    r = clamp_wrap(r, f->dmask, f->wrap_r) - 0x8000;
    fz = (GLfloat)(r & 0xFFFF) * (1.0f / 65536.0f);
    z0 = wrap_coord(r >> 16, f->dmask, f->wrap_r);
    k = wrap_coord((r >> 16) + 1, f->dmask, f->wrap_r);
    i0 = (unsigned)z0 > (unsigned)f->dmask ? NULL : f->wide + (size_t)z0 * f->image_size * 4;
    i1 = (unsigned)k > (unsigned)f->dmask ? NULL : f->wide + (size_t)k * f->image_size * 4;
    wide_at(f, i0, s, t, a);
    wide_at(f, i1, s, t, b);
    for (k = 0; k < 4; k++) out[k] = a[k] + (b[k] - a[k]) * fz;
  } else {
    wide_at(f, f->wide, s, t, out);
  }
}

/* Sets the scales of texture k of a primitive: from the texture
 * coordinates to the values that fetch takes. */
static void set_scales(GLfloat *ss, GLfloat *ts, GLfloat *ps, const tunit *x) {
  if (x->cube) {
    *ss = *ts = *ps = 65536.0f;
    return;
  }
  if (x->layers) {
    /* The layer coordinate is in layers, not scaled by the size. */
    *ss = (GLfloat)x->tw * 65536.0f;
    *ts = x->array1 ? 65536.0f : (GLfloat)x->th * 65536.0f;
    *ps = x->array1 ? 0.0f : 65536.0f;
    return;
  }
  *ss = x->rect ? 65536.0f : (GLfloat)x->tw * 65536.0f;
  *ts = x->one_d ? 0.0f : x->rect ? 65536.0f : (GLfloat)x->th * 65536.0f;
  *ps = x->three_d ? (GLfloat)(x->dmask + 1) * 65536.0f : x->cmp ? (GLfloat)SGL_TEX_DEPTH_MAX : 0.0f;
}

/* Gives a + b, not more than 255. */
static inline int add255(int a, int b) { return a + b > 255 ? 255 : a + b; }

/* Combines the fragment color rgba (0 to 255) with a texel by the
 * texture environment of a unit. rgba is the result of the unit before
 * it, or the primary color for the first unit. */
static inline void texenv(const tunit *f, uint32_t texel, int rgba[4]) {
  int tr = (int)((texel >> 16) & 0xFF), tg = (int)((texel >> 8) & 0xFF);
  int tb = (int)(texel & 0xFF), ta = (int)(texel >> 24);
  switch (f->env) {
    case GL_REPLACE:
      switch (f->base) {
        case GL_ALPHA: rgba[3] = ta; break;
        case GL_RGB: case GL_LUMINANCE: rgba[0] = tr; rgba[1] = tg; rgba[2] = tb; break;
        default: rgba[0] = tr; rgba[1] = tg; rgba[2] = tb; rgba[3] = ta; break;
      }
      break;
    case GL_DECAL:
      if (f->base == GL_RGB) {
        rgba[0] = tr;
        rgba[1] = tg;
        rgba[2] = tb;
      } else if (f->base == GL_RGBA) {
        rgba[0] = mul255(rgba[0], 255 - ta) + mul255(tr, ta);
        rgba[1] = mul255(rgba[1], 255 - ta) + mul255(tg, ta);
        rgba[2] = mul255(rgba[2], 255 - ta) + mul255(tb, ta);
      }
      break;
    case GL_BLEND:
      if (f->base != GL_ALPHA) {
        rgba[0] = mul255(rgba[0], 255 - tr) + mul255(f->envc[0], tr);
        rgba[1] = mul255(rgba[1], 255 - tg) + mul255(f->envc[1], tg);
        rgba[2] = mul255(rgba[2], 255 - tb) + mul255(f->envc[2], tb);
      }
      if (f->base == GL_INTENSITY)
        rgba[3] = mul255(rgba[3], 255 - ta) + mul255(f->envc[3], ta);
      else if (f->base != GL_RGB && f->base != GL_LUMINANCE)
        rgba[3] = mul255(rgba[3], ta);
      break;
    case GL_ADD:
      if (f->base != GL_ALPHA) {
        rgba[0] = add255(rgba[0], tr);
        rgba[1] = add255(rgba[1], tg);
        rgba[2] = add255(rgba[2], tb);
      }
      if (f->base == GL_INTENSITY)
        rgba[3] = add255(rgba[3], ta);
      else if (f->base != GL_RGB && f->base != GL_LUMINANCE)
        rgba[3] = mul255(rgba[3], ta);
      break;
    default: /* GL_MODULATE */
      if (f->base != GL_ALPHA) {
        rgba[0] = mul255(rgba[0], tr);
        rgba[1] = mul255(rgba[1], tg);
        rgba[2] = mul255(rgba[2], tb);
      }
      if (f->base != GL_RGB && f->base != GL_LUMINANCE) rgba[3] = mul255(rgba[3], ta);
      break;
  }
}

/* Gives the color (0 to 255) of a source of GL_COMBINE of unit x: tx
 * has the texels of the textures of the frag, prim the primary color
 * and prev the result of the unit before. */
static inline void combine_source(const frag *f, const tunit *x, int src, const uint32_t *tx,
                                  const int prim[4], const int prev[4], int out[4]) {
  int i;
  uint32_t t;
  switch (src) {
    case SRC_CONSTANT: for (i = 0; i < 4; i++) out[i] = x->envc[i]; return;
    case SRC_PRIMARY: for (i = 0; i < 4; i++) out[i] = prim[i]; return;
    case SRC_PREVIOUS: for (i = 0; i < 4; i++) out[i] = prev[i]; return;
    case SRC_WHITE: out[0] = out[1] = out[2] = out[3] = 255; return;
    default:
      t = tx[src];
      if (f->tu[src].base == GL_ALPHA) {
        /* An alpha texture has the color 0. */
        out[0] = out[1] = out[2] = 0;
      } else {
        out[0] = (int)((t >> 16) & 0xFF);
        out[1] = (int)((t >> 8) & 0xFF);
        out[2] = (int)(t & 0xFF);
      }
      out[3] = (int)(t >> 24);
      return;
  }
}

/* Gives the value of a GL_COMBINE function fn of the arguments a0, a1
 * and a2 (0 to 255). */
static inline int combine_value(GLenum fn, int a0, int a1, int a2) {
  int v;
  switch (fn) {
    case GL_REPLACE: return a0;
    case GL_ADD: v = a0 + a1; break;
    case GL_ADD_SIGNED: v = a0 + a1 - 128; break;
    case GL_INTERPOLATE: return mul255(a0, a2) + mul255(a1, 255 - a2);
    case GL_SUBTRACT: v = a0 - a1; break;
    /* GL_ATI_texture_env_combine3. */
    case GL_MODULATE_ADD_ATI: v = mul255(a0, a2) + a1; break;
    case GL_MODULATE_SIGNED_ADD_ATI: v = mul255(a0, a2) + a1 - 128; break;
    case GL_MODULATE_SUBTRACT_ATI: v = mul255(a0, a2) - a1; break;
    default: return mul255(a0, a1); /* GL_MODULATE */
  }
  return v < 0 ? 0 : (v > 255 ? 255 : v);
}

/* Applies the GL_COMBINE environment of texture k of f to rgba. */
static void combine(const frag *f, int k, const uint32_t *tx, const int prim[4], int rgba[4]) {
  const tunit *x = &f->tu[k];
  int arg[3][4], a[3], out[4], i, j;
  int prev[4];
  for (i = 0; i < 4; i++) prev[i] = rgba[i];
  /* The color arguments. */
  for (j = 0; j < 3; j++) {
    int src[4];
    combine_source(f, x, x->srgb[j], tx, prim, prev, src);
    for (i = 0; i < 3; i++) {
      switch (x->orgb[j]) {
        case GL_ONE_MINUS_SRC_COLOR: arg[j][i] = 255 - src[i]; break;
        case GL_SRC_ALPHA: arg[j][i] = src[3]; break;
        case GL_ONE_MINUS_SRC_ALPHA: arg[j][i] = 255 - src[3]; break;
        default: arg[j][i] = src[i]; break;
      }
    }
  }
  if (x->crgb == GL_DOT3_RGB || x->crgb == GL_DOT3_RGBA) {
    /* 4 * sum((a0 - 0.5) * (a1 - 0.5)), with 255 for 1. */
    int32_t sum = 0;
    for (i = 0; i < 3; i++) sum += SGL_MUL16(arg[0][i] - 128, arg[1][i] - 128);
    sum = (sum >> 6) << x->rgb_shift;
    sum = sum < 0 ? 0 : (sum > 255 ? 255 : sum);
    out[0] = out[1] = out[2] = (int)sum;
    if (x->crgb == GL_DOT3_RGBA) {
      for (i = 0; i < 4; i++) rgba[i] = out[i < 3 ? i : 0];
      return;
    }
  } else {
    for (i = 0; i < 3; i++) {
      int v = combine_value(x->crgb, arg[0][i], arg[1][i], arg[2][i]) << x->rgb_shift;
      out[i] = v > 255 ? 255 : v;
    }
  }
  /* The alpha arguments. */
  for (j = 0; j < 3; j++) {
    int src[4];
    combine_source(f, x, x->salpha[j], tx, prim, prev, src);
    a[j] = x->oalpha[j] == GL_ONE_MINUS_SRC_ALPHA ? 255 - src[3] : src[3];
  }
  {
    int v = combine_value(x->calpha, a[0], a[1], a[2]) << x->alpha_shift;
    out[3] = v > 255 ? 255 : v;
  }
  for (i = 0; i < 4; i++) rgba[i] = out[i];
}

/* Applies the environments of all the textures of f, when one uses
 * GL_COMBINE: tx has their texels. */
static void env_all(const frag *f, const uint32_t *tx, int rgba[4]) {
  int prim[4], k;
  prim[0] = rgba[0];
  prim[1] = rgba[1];
  prim[2] = rgba[2];
  prim[3] = rgba[3];
  for (k = 0; k < f->ntex; k++) {
    if (f->tu[k].env == GL_COMBINE)
      combine(f, k, tx, prim, rgba);
    else
      texenv(&f->tu[k], tx[k], rgba);
  }
}

/* Gives a blend factor (0 to 255) of one component. s is the source
 * color, d the destination, sa and da their alphas; cc is the component
 * of the constant color and ca its alpha. */
static inline int factor(GLenum f, int s, int d, int sa, int da, int cc, int ca) {
  switch (f) {
    case GL_ZERO: return 0;
    case GL_ONE: return 255;
    case GL_SRC_COLOR: return s;
    case GL_ONE_MINUS_SRC_COLOR: return 255 - s;
    case GL_DST_COLOR: return d;
    case GL_ONE_MINUS_DST_COLOR: return 255 - d;
    case GL_SRC_ALPHA: return sa;
    case GL_ONE_MINUS_SRC_ALPHA: return 255 - sa;
    case GL_DST_ALPHA: return da;
    case GL_ONE_MINUS_DST_ALPHA: return 255 - da;
    case GL_SRC_ALPHA_SATURATE: {
      int m = 255 - da;
      return sa < m ? sa : m;
    }
    case GL_CONSTANT_COLOR: return cc;
    case GL_ONE_MINUS_CONSTANT_COLOR: return 255 - cc;
    case GL_CONSTANT_ALPHA: return ca;
    case GL_ONE_MINUS_CONSTANT_ALPHA: return 255 - ca;
    default: return 255;
  }
}

/* Gives one blended component (0 to 255) by the blend equation eq: s
 * and d are the source and the destination, fs and fd their factors. */
static inline int blend_eq(GLenum eq, int s, int d, int fs, int fd) {
  int v;
  if (eq == GL_FUNC_ADD) {
    /* The usual equation first. */
    v = mul255(s, fs) + mul255(d, fd);
    return v > 255 ? 255 : v;
  }
  switch (eq) {
    case GL_FUNC_SUBTRACT: v = mul255(s, fs) - mul255(d, fd); break;
    case GL_FUNC_REVERSE_SUBTRACT: v = mul255(d, fd) - mul255(s, fs); break;
    case GL_MIN: return s < d ? s : d;
    case GL_MAX: return s > d ? s : d;
    default: v = mul255(s, fs) + mul255(d, fd); break;
  }
  return v < 0 ? 0 : (v > 255 ? 255 : v);
}


/* Applies a stencil operation to the value *s. */
static void stencil_op(const sgl_stencil_face *st, GLenum op, uint8_t *s) {
  uint8_t v = *s, w = (uint8_t)st->writemask;
  switch (op) {
    case GL_ZERO: v = 0; break;
    case GL_REPLACE: v = (uint8_t)st->ref; break;
    case GL_INCR: if (v < 255) v++; break;
    case GL_DECR: if (v > 0) v--; break;
    case GL_INVERT: v = (uint8_t)~v; break;
    case GL_INCR_WRAP: v++; break; /* OpenGL 1.4: 255 becomes 0 */
    case GL_DECR_WRAP: v--; break;
    default: return;
  }
  *s = (uint8_t)((*s & ~w) | (v & w));
}

/* Runs the stencil and depth tests of a fragment at index i of the
 * depth buffer. Gives 1 when the fragment passes both. */
static int stencil_depth(const frag *f, size_t i, uint32_t z) {
  sgl_context *c = f->c;
  uint8_t *s = &c->stencil[i];
  const sgl_stencil_face *st = &f->st;
  uint32_t m = st->mask & 0xFF;
  int zpass;
  if (!compare(st->func, (uint32_t)st->ref & m, *s & m)) {
    stencil_op(st, st->fail, s);
    return 0;
  }
  zpass = !f->depth_test ||
          compare(f->depth_func, z >> SGL_DEPTH_SHIFT, (uint32_t)c->depth[i]);
  stencil_op(st, zpass ? st->zpass : st->zfail, s);
  if (zpass && f->depth_write) c->depth[i] = (sgl_depth_t)(z >> SGL_DEPTH_SHIFT);
  return zpass;
}

/* Runs the stencil and depth tests of a fragment with window z z at
 * index i of the depth buffer, and counts it for the occlusion query.
 * Gives 1 when the fragment passes. */
static inline int test_z(const frag *f, size_t i, uint32_t z) {
  sgl_context *c = f->c;
  if (f->stencil) {
    if (!stencil_depth(f, i, z)) return 0;
  } else if (f->depth_test) {
    uint32_t zz = z >> SGL_DEPTH_SHIFT;
    if (!compare(f->depth_func, zz, (uint32_t)c->depth[i])) return 0;
    if (f->depth_write) c->depth[i] = (sgl_depth_t)zz;
  }
  if (f->count) (*f->count)++;
  return 1;
}

/* Runs the operations after the texture on a fragment and writes it to
 * the pixel px of a draw buffer whose color mask keeps the bits keep
 * and that blends when blend is not 0. rgba is 0 to 255; fogf is the
 * fog factor 0 to 255. */
static SGL_ALWAYS_INLINE void finish_buf(const frag *f, uint32_t *px, int rgba[4], int fogf, uint32_t keep, int blend) {
  uint32_t out;
  if (f->fog) {
    int g = 255 - fogf;
    rgba[0] = mul255(rgba[0], fogf) + mul255(f->fogc[0], g);
    rgba[1] = mul255(rgba[1], fogf) + mul255(f->fogc[1], g);
    rgba[2] = mul255(rgba[2], fogf) + mul255(f->fogc[2], g);
  }
  if (blend) {
    uint32_t d = *px;
    int dc[3], i, da = (int)(d >> 24), sa = rgba[3], ca = f->bc[3];
    dc[0] = (int)((d >> 16) & 0xFF);
    dc[1] = (int)((d >> 8) & 0xFF);
    dc[2] = (int)(d & 0xFF);
    /* sRGB: blending is linear. */
    if (f->srgb)
      for (i = 0; i < 3; i++) dc[i] = srgb_to_linear[dc[i]];
    for (i = 0; i < 3; i++) {
      int s = rgba[i];
      rgba[i] = blend_eq(f->beq, s, dc[i], factor(f->bsrc, s, dc[i], sa, da, f->bc[i], ca),
                         factor(f->bdst, s, dc[i], sa, da, f->bc[i], ca));
    }
    /* For alpha, the color factors are those of alpha, and
     * GL_SRC_ALPHA_SATURATE is 1. */
    rgba[3] = blend_eq(f->beq_a, sa, da,
                       f->bsrc_a == GL_SRC_ALPHA_SATURATE ? 255 : factor(f->bsrc_a, sa, da, sa, da, ca, ca),
                       factor(f->bdst_a, sa, da, sa, da, ca, ca));
  }
  if (f->srgb) {
    int i;
    for (i = 0; i < 3; i++) rgba[i] = linear_to_srgb[rgba[i]];
  }
  out = ((uint32_t)rgba[3] << 24) | ((uint32_t)rgba[0] << 16) | ((uint32_t)rgba[1] << 8) | (uint32_t)rgba[2];
  if (f->logic) out = logic(f->logic_op, out, *px);
  if (keep) out = (out & ~keep) | (*px & keep);
  *px = out;
}

/* Runs the operations after the texture on a fragment and writes it to
 * the pixel px of draw buffer 0. */
static inline void finish(const frag *f, uint32_t *px, int rgba[4], int fogf) {
  finish_buf(f, px, rgba, fogf, f->keep, f->blend);
}

/* As finish, for the pixel px of draw buffer k after 0. */
static inline void finish_k(const frag *f, int k, uint32_t *px, int rgba[4], int fogf) {
  finish_buf(f, px, rgba, fogf, f->keep_i[k], f->blend_i[k]);
}

/* Writes the color rgba of a fragment at row (from the top) and x to the
 * draw buffers after 0 (glDrawBuffers into a framebuffer object): the
 * same color goes to each, with its own blending. */
static SGL_NOINLINE void write_more(const frag *f, long row, int x, const int rgba[4], int fogf) {
  const sgl_context *c = f->c;
  int k;
  for (k = 1; k < f->mrt && k < SGL_MAX_DRAW_BUFFERS; k++) {
    int v[4];
    if (!c->mrt_color[k]) continue;
    memcpy(v, rgba, sizeof v);
    finish_k(f, k, c->mrt_color[k] + row * c->mrt_rowpixels[k] + x, v, fogf);
  }
}

/* Writes the color rgba of a fragment to the pixel px of draw buffer 0,
 * at row (from the top) and x, and to the other draw buffers. */
static inline void write_rgba(const frag *f, uint32_t *px, long row, int x, int rgba[4], int fogf) {
  if (f->mrt) write_more(f, row, x, rgba, fogf);
  finish(f, px, rgba, fogf);
}

/* Gives the average of the 4 samples of multisample at index i of the
 * sample colors of c, with rounding. */
static inline uint32_t ms_average(const sgl_context *c, size_t i) {
  size_t n = c->depth_size;
  const uint32_t *p = c->ms_color + i;
  uint32_t a = p[0], b = p[n], d = p[2 * n], e = p[3 * n];
  /* Two channels at a time: the sums of 4 values of 8 bits fit in 10. */
  uint32_t lo = (a & 0x00FF00FFu) + (b & 0x00FF00FFu) + (d & 0x00FF00FFu) + (e & 0x00FF00FFu) + 0x00020002u;
  uint32_t hi = ((a >> 8) & 0x00FF00FFu) + ((b >> 8) & 0x00FF00FFu) + ((d >> 8) & 0x00FF00FFu) +
                ((e >> 8) & 0x00FF00FFu) + 0x00020002u;
  return ((lo >> 2) & 0x00FF00FFu) | (((hi >> 2) & 0x00FF00FFu) << 8);
}

/* Writes a fragment to the samples of multisample of the pixel at row
 * (from the top) and x, whose index in the depth buffer is di: the
 * sample mask, the stencil and depth tests of each sample with its own
 * z, and the operations after them on the color of each sample that
 * passes. Then the pixel of the color buffer gets the average of its
 * samples. z is the window z at the center of the pixel. */
static void ms_frag(const frag *f, long row, int x, size_t di, uint32_t z, int rgba[4], int fogf) {
  sgl_context *c = f->c;
  size_t n = c->depth_size;
  unsigned mask = f->ms_mask, pass = 0;
  int s;
  if (f->ms_cov) {
    if (f->aa) mask &= (unsigned)f->cov;
    if (f->ms_a2c) {
      /* The alpha gives the number of samples. */
      int k = (rgba[3] * SGL_MS_SAMPLES + 127) / 255;
      mask &= (1u << k) - 1;
    }
    if (f->ms_a21) rgba[3] = 255;
  }
  for (s = 0; s < SGL_MS_SAMPLES; s++) {
    int64_t zs;
    if (!((mask >> s) & 1)) continue;
    zs = (int64_t)z + f->ms_dz[s];
    if (zs < 0) zs = 0;
    if (zs > SGL_Z_MAX) zs = SGL_Z_MAX;
    if (test_z(f, di + (size_t)s * n, (uint32_t)zs)) pass |= 1u << s;
  }
  if (!pass || !f->write_color) return;
  if (pass == (1u << SGL_MS_SAMPLES) - 1 && !f->blend && !f->logic && !f->masked) {
    /* The usual case: no operation reads the samples, so all of them
     * and the pixel get the same value. */
    uint32_t *p = c->ms_color + di;
    finish(f, p, rgba, fogf);
    for (s = 1; s < SGL_MS_SAMPLES; s++) p[(size_t)s * n] = p[0];
    c->color[row * c->rowpixels + x] = p[0];
    return;
  }
  for (s = 0; s < SGL_MS_SAMPLES; s++) {
    int v[4];
    if (!((pass >> s) & 1)) continue;
    memcpy(v, rgba, sizeof v);
    finish(f, c->ms_color + (size_t)s * n + di, v, fogf);
  }
  c->color[row * c->rowpixels + x] = ms_average(c, di);
}

/* Gives each sample of multisample of f the change of z from the center
 * of the pixel, for a plane of z with the changes dzdx and dzdy for each
 * pixel (in units of SGL_Z_MAX). */
static void ms_set_dz(frag *f, GLfloat dzdx, GLfloat dzdy) {
  int s;
  for (s = 0; s < SGL_MS_SAMPLES; s++) {
    GLfloat d = (dzdx * (GLfloat)ms_pos[s][0] + dzdy * (GLfloat)ms_pos[s][1]) * 0.125f;
    /* A steep plane: the clamp in ms_frag does the rest. */
    if (d > (GLfloat)SGL_Z_MAX) d = (GLfloat)SGL_Z_MAX;
    if (d < -(GLfloat)SGL_Z_MAX) d = -(GLfloat)SGL_Z_MAX;
    f->ms_dz[s] = (int32_t)d;
  }
}

/* Sets the color buffer of c to the average of the samples of
 * multisample in [x0, x1) x [y0, y1) (see sgl.h). */
void sgl_ms_resolve(sgl_context *c, int x0, int y0, int x1, int y1) {
  int x, y;
  if (!c->ms_color || c->fbo) return;
  for (y = y0; y < y1; y++) {
    long row = (long)(c->height - 1 - y);
    size_t di = (size_t)row * (size_t)c->width;
    uint32_t *p = c->color + row * c->rowpixels;
    for (x = x0; x < x1; x++) p[x] = ms_average(c, di + (size_t)x);
  }
}

/* Sets each sample of multisample of c to the pixel of the color buffer
 * in [x0, x1) x [y0, y1) (see sgl.h). */
void sgl_ms_load(sgl_context *c, int x0, int y0, int x1, int y1) {
  int y, s;
  if (!c->ms_color || c->fbo || x0 >= x1) return;
  for (y = y0; y < y1; y++) {
    long row = (long)(c->height - 1 - y);
    size_t di = (size_t)row * (size_t)c->width + (size_t)x0;
    for (s = 0; s < SGL_MS_SAMPLES; s++)
      memcpy(c->ms_color + (size_t)s * c->depth_size + di, c->color + row * c->rowpixels + x0,
             (size_t)(x1 - x0) * sizeof(uint32_t));
  }
}

/* Runs the operations after the depth test on a fragment of color index
 * mode and writes it to the pixel px: fog, the logical operation and the
 * index mask. idx is the index; fogf is the fog factor 0 to 255. */
static void finish_index(const frag *f, uint32_t *px, int idx, int fogf) {
  uint32_t out;
  if (f->fog) idx += (int)(((int32_t)f->fog_index * (255 - fogf) + 127) / 255);
  /* Antialiasing: the coverage replaces the 4 low bits of the index. */
  if (f->aa) idx = (idx & ~15) | ((f->cov * 15 + AA_FULL / 2) / AA_FULL);
  out = (uint32_t)(idx < 0 ? 0 : idx) & f->index_max;
  if (f->logic) out = logic(f->logic_op, out, *px) & f->index_max;
  *px = ((*px & ~f->imask) | (out & f->imask)) & f->index_max;
}

/* The fixed point of the color index planes: 12 bits of fraction, so
 * that an index of 16 bits fits in 32 bits. */
#define INDEX_FRAC 12

/* Gives the index of a color index plane value, rounded. */
static inline int index_of(int32_t v) { return (v + (1 << (INDEX_FRAC - 1))) >> INDEX_FRAC; }

/* Clamps a 16.16 color to [0, 255]. */
static inline int col(int32_t v) {
  int x = v >> 16;
  return x < 0 ? 0 : (x > 255 ? 255 : x);
}

/* The values of an attribute plane: the value at the first pixel of the
 * span and the step for one pixel to the right. */
typedef struct plane {
  GLfloat a0, dx, dy;           /* value at (x0, y0) and the gradients */
} plane;

/* Computes the gradients of an attribute with values va, vb, vd at the
 * three vertices. */
static void make_plane(plane *p, const GLfloat *xy, GLfloat va, GLfloat vb, GLfloat vd,
                       GLfloat inv_det) {
  GLfloat d1 = vb - va, d2 = vd - va;
  p->dx = (d1 * xy[3] - d2 * xy[1]) * inv_det;
  p->dy = (d2 * xy[0] - d1 * xy[2]) * inv_det;
  p->a0 = va;
}

/* Gives a float as a 32-bit integer, saturated. */
static inline int32_t fix(GLfloat v) {
  if (v >= 2147483520.0f) return 0x7FFFFF80;
  if (v <= -2147483520.0f) return -0x7FFFFF80;
  return (int32_t)v;
}

/* An attribute plane in fixed point, so that a span starts without
 * floating-point arithmetic (slow on a machine without an FPU, such as
 * the 68000): the value at the center of pixel (x, y) is
 * base + dx * (x - x0) + dy * (y - y0). */
typedef struct fplane {
  int32_t base, dx, dy;
  int x0, y0;
} fplane;

/* Converts the plane p to fixed point, scaled by k. The base is the
 * value at the center of pixel (x0, y0), the pixel nearest to the
 * point where p has the value a0; ex and ey are the offsets of that
 * center from that point. The base is then small and exact in a float. */
static void make_fplane(fplane *fp, const plane *p, int x0, int y0, GLfloat ex, GLfloat ey, GLfloat k) {
  GLfloat dx = p->dx, dy = p->dy, a0 = p->a0;
  if (k != 1.0f) {
    dx *= k;
    dy *= k;
    a0 *= k;
  }
  fp->x0 = x0;
  fp->y0 = y0;
  fp->base = fix(a0 + dx * ex + dy * ey);
  fp->dx = fix(dx);
  fp->dy = fix(dy);
}

/* Gives a * n for 0 <= n < 32768 in 64 bits, with two 16-bit multiplies
 * (the 68000 has no 32-bit multiply). */
static inline int64_t mul_n(int32_t a, int n) {
  return (int64_t)SGL_MUL16(a >> 16, n) * 65536 + (int64_t)((uint32_t)(uint16_t)a * (uint32_t)(uint16_t)n);
}

/* Gives the value of the plane fp at the center of pixel (x, y), as a
 * 32-bit integer, saturated. */
static inline int32_t fplane_at(const fplane *fp, int x, int y) {
  int ddx = x - fp->x0, ddy = y - fp->y0;
  int64_t v = fp->base;
  v += ddx >= 0 ? mul_n(fp->dx, ddx) : -mul_n(fp->dx, -ddx);
  v += ddy >= 0 ? mul_n(fp->dy, ddy) : -mul_n(fp->dy, -ddy);
  if (v > 0x7FFFFF80) return 0x7FFFFF80;
  if (v < -0x7FFFFF80) return -0x7FFFFF80;
  return (int32_t)v;
}

/* The values of a triangle that the span function reads. */
/* Gives the edge function of the edge from a to b at p: positive on
 * the left side. */
static inline GLfloat edge_at(const GLfloat *a, const GLfloat *b, GLfloat px, GLfloat py) {
  return (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
}

/* ---- Antialiasing ----
 *
 * A smooth point is a disc. A smooth line is a rectangle of the width
 * of the line on the segment. A smooth polygon is its triangles. The
 * coverage of a pixel is the number of its AA_GRID x AA_GRID samples
 * in the shape. */

/* An antialiased shape: a convex polygon of n vertices (3 or 4) that go
 * counterclockwise, or a disc of center cx, cy and radius r. The
 * polygon of a disc is the square around it. */
typedef struct aa_shape {
  GLfloat p[4][2];
  int n;
  int disc;
  GLfloat cx, cy, r;
  int ms; /* aa_cover gives a mask of the samples of multisample */
} aa_shape;

/* Makes the vertices of the polygon of s go counterclockwise. */
static void aa_ccw(aa_shape *s) {
  GLfloat area = 0.0f;
  int i;
  for (i = 0; i < s->n; i++) {
    const GLfloat *a = s->p[i], *b = s->p[(i + 1) % s->n];
    area += a[0] * b[1] - b[0] * a[1];
  }
  if (area < 0.0f)
    for (i = 0; i < s->n / 2; i++) {
      GLfloat t0 = s->p[i][0], t1 = s->p[i][1];
      s->p[i][0] = s->p[s->n - 1 - i][0];
      s->p[i][1] = s->p[s->n - 1 - i][1];
      s->p[s->n - 1 - i][0] = t0;
      s->p[s->n - 1 - i][1] = t1;
    }
}

/* Makes s the disc of center cx, cy and radius r. */
static void aa_disc(aa_shape *s, GLfloat cx, GLfloat cy, GLfloat r) {
  s->disc = 1;
  s->ms = 0;
  s->cx = cx;
  s->cy = cy;
  s->r = r;
  s->n = 4;
  s->p[0][0] = s->p[3][0] = cx - r;
  s->p[1][0] = s->p[2][0] = cx + r;
  s->p[0][1] = s->p[1][1] = cy - r;
  s->p[2][1] = s->p[3][1] = cy + r;
}

/* Makes s the rectangle of width w on the segment from a to b. Gives 0
 * when the segment has no length. */
static int aa_rect(aa_shape *s, const GLfloat *a, const GLfloat *b, GLfloat w) {
  GLfloat dx = b[0] - a[0], dy = b[1] - a[1], len = sqrtf(dx * dx + dy * dy), nx, ny;
  if (len <= 0.0f) return 0;
  nx = -dy / len * w * 0.5f;
  ny = dx / len * w * 0.5f;
  s->disc = 0;
  s->ms = 0;
  s->n = 4;
  s->p[0][0] = a[0] - nx;
  s->p[0][1] = a[1] - ny;
  s->p[1][0] = b[0] - nx;
  s->p[1][1] = b[1] - ny;
  s->p[2][0] = b[0] + nx;
  s->p[2][1] = b[1] + ny;
  s->p[3][0] = a[0] + nx;
  s->p[3][1] = a[1] + ny;
  aa_ccw(s);
  return 1;
}

/* Tells if the edge from a to b is a top or a left edge of a triangle
 * whose vertices go counterclockwise: such an edge has its pixels. */
static inline int top_left(const GLfloat *a, const GLfloat *b) {
  GLfloat dx = b[0] - a[0], dy = b[1] - a[1];
  return dy < 0.0f || (dy == 0.0f && dx > 0.0f);
}

/* Gives the mask of the samples of multisample (ms_pos) of pixel x, y
 * that s covers. A sample on an edge of a polygon is in it only when
 * the edge is a top or a left edge, so that two polygons with an edge
 * in common do not both cover it. */
static unsigned ms_cover(const aa_shape *s, int x, int y) {
  unsigned m = 0;
  int i, k;
  for (i = 0; i < SGL_MS_SAMPLES; i++) {
    GLfloat px = (GLfloat)x + 0.5f + (GLfloat)ms_pos[i][0] * 0.125f;
    GLfloat py = (GLfloat)y + 0.5f + (GLfloat)ms_pos[i][1] * 0.125f;
    if (s->disc) {
      GLfloat dx = px - s->cx, dy = py - s->cy;
      if (dx * dx + dy * dy <= s->r * s->r) m |= 1u << i;
      continue;
    }
    for (k = 0; k < s->n; k++) {
      const GLfloat *a = s->p[k], *b = s->p[(k + 1) % s->n];
      GLfloat e = edge_at(a, b, px, py);
      if (e < 0.0f || (e == 0.0f && !top_left(a, b))) break;
    }
    if (k == s->n) m |= 1u << i;
  }
  return m;
}

/* Gives the coverage (0 to AA_FULL) of pixel x, y by s, or with s->ms
 * the mask of the samples that s covers. */
static int aa_cover(const aa_shape *s, int x, int y) {
  GLfloat x0 = (GLfloat)x, y0 = (GLfloat)y;
  int i, j, k, n = 0;
  /* The full value: all the samples. */
  const int full = s->ms ? (1 << SGL_MS_SAMPLES) - 1 : AA_FULL;
  if (s->disc) {
    GLfloat r2 = s->r * s->r;
    GLfloat fx = fabsf(x0 + 0.5f - s->cx) + 0.5f, fy = fabsf(y0 + 0.5f - s->cy) + 0.5f;
    GLfloat nx = fx - 1.0f > 0.0f ? fx - 1.0f : 0.0f, ny = fy - 1.0f > 0.0f ? fy - 1.0f : 0.0f;
    /* The far corner in the disc: all of the pixel; the near point out
     * of it: none. */
    if (fx * fx + fy * fy <= r2) return full;
    if (nx * nx + ny * ny > r2) return 0;
    if (s->ms) return (int)ms_cover(s, x, y);
    for (j = 0; j < AA_GRID; j++) {
      GLfloat dy = y0 + ((GLfloat)j + 0.5f) / (GLfloat)AA_GRID - s->cy;
      for (i = 0; i < AA_GRID; i++) {
        GLfloat dx = x0 + ((GLfloat)i + 0.5f) / (GLfloat)AA_GRID - s->cx;
        if (dx * dx + dy * dy <= r2) n++;
      }
    }
    return n;
  }
  {
    /* The pixel is in the polygon when its 4 corners are on the inner
     * side of each edge, and out of it when its corners are all on the
     * outer side of one edge. */
    int inside = 1;
    for (k = 0; k < s->n; k++) {
      const GLfloat *a = s->p[k], *b = s->p[(k + 1) % s->n];
      GLfloat e0 = edge_at(a, b, x0, y0), ex = b[1] - a[1], ey = b[0] - a[0];
      GLfloat e1 = e0 - ex, e2 = e0 + ey, e3 = e0 - ex + ey;
      GLfloat lo = e0, hi = e0;
      if (e1 < lo) lo = e1;
      if (e2 < lo) lo = e2;
      if (e3 < lo) lo = e3;
      if (e1 > hi) hi = e1;
      if (e2 > hi) hi = e2;
      if (e3 > hi) hi = e3;
      if (hi < 0.0f) return 0;
      if (lo < 0.0f) inside = 0;
    }
    if (inside) return full;
  }
  if (s->ms) return (int)ms_cover(s, x, y);
  for (j = 0; j < AA_GRID; j++) {
    GLfloat py = y0 + ((GLfloat)j + 0.5f) / (GLfloat)AA_GRID;
    for (i = 0; i < AA_GRID; i++) {
      GLfloat px = x0 + ((GLfloat)i + 0.5f) / (GLfloat)AA_GRID;
      for (k = 0; k < s->n; k++)
        if (edge_at(s->p[k], s->p[(k + 1) % s->n], px, py) < 0.0f) break;
      if (k == s->n) n++;
    }
  }
  return n;
}

/* Gives the range of x of s in the rows y0 to y1 in lo and hi. Gives 0
 * when s is not in the rows. */
static int aa_extent(const aa_shape *s, GLfloat y0, GLfloat y1, GLfloat *lo, GLfloat *hi) {
  int i, any = 0;
  if (s->disc) {
    GLfloat yc = s->cy < y0 ? y0 : s->cy > y1 ? y1 : s->cy, d = yc - s->cy, h;
    d = s->r * s->r - d * d;
    if (d < 0.0f) return 0;
    h = sqrtf(d);
    *lo = s->cx - h;
    *hi = s->cx + h;
    return 1;
  }
  for (i = 0; i < s->n; i++) {
    const GLfloat *a = s->p[i], *b = s->p[(i + 1) % s->n];
    GLfloat xa, xb, ya, yb, ca, cb, xc0, xc1;
    if (a[1] <= b[1]) {
      xa = a[0], ya = a[1], xb = b[0], yb = b[1];
    } else {
      xa = b[0], ya = b[1], xb = a[0], yb = a[1];
    }
    if (yb < y0 || ya > y1) continue;
    ca = ya < y0 ? y0 : ya;
    cb = yb > y1 ? y1 : yb;
    if (yb == ya) {
      xc0 = xa;
      xc1 = xb;
    } else {
      xc0 = xa + (xb - xa) * (ca - ya) / (yb - ya);
      xc1 = xa + (xb - xa) * (cb - ya) / (yb - ya);
    }
    if (xc1 < xc0) {
      GLfloat t = xc0;
      xc0 = xc1;
      xc1 = t;
    }
    if (!any || xc0 < *lo) *lo = xc0;
    if (!any || xc1 > *hi) *hi = xc1;
    any = 1;
  }
  return any;
}

/* The most pixels of one call of an aa_row_fn. */
#define AA_CHUNK 64

/* Draws pixels x to x + n - 1 of row y with the coverages cov (0 for
 * some). */
typedef void (*aa_row_fn)(void *user, int y, int x, int n, const unsigned char *cov);

/* Finds the coverage of the pixels of s in the rectangle [x0, x1) x
 * [y0, y1) and gives them to fn in groups of a row. */
static void aa_walk(const aa_shape *s, int x0, int y0, int x1, int y1, aa_row_fn fn, void *user) {
  GLfloat ymin = s->p[0][1], ymax = s->p[0][1];
  unsigned char cov[AA_CHUNK];
  int i, y, ya, yb;
  for (i = 1; i < s->n; i++) {
    if (s->p[i][1] < ymin) ymin = s->p[i][1];
    if (s->p[i][1] > ymax) ymax = s->p[i][1];
  }
  ya = (int)floorf(ymin);
  yb = (int)floorf(ymax);
  if (ya < y0) ya = y0;
  if (yb > y1 - 1) yb = y1 - 1;
  for (y = ya; y <= yb; y++) {
    GLfloat lo, hi;
    int xa, xb, x;
    if (!aa_extent(s, (GLfloat)y, (GLfloat)y + 1.0f, &lo, &hi)) continue;
    xa = (int)floorf(lo);
    xb = (int)floorf(hi);
    if (xa < x0) xa = x0;
    if (xb > x1 - 1) xb = x1 - 1;
    for (x = xa; x <= xb; x += AA_CHUNK) {
      int n = xb - x + 1 < AA_CHUNK ? xb - x + 1 : AA_CHUNK, any = 0;
      for (i = 0; i < n; i++) {
        cov[i] = (unsigned char)aa_cover(s, x + i, y);
        any |= cov[i];
      }
      if (any) fn(user, y, x, n, cov);
    }
  }
}

typedef struct tri {
  plane z, r, g, b, al, fog, sr, sg, sb;
  plane s[SGL_MAX_TEXTURE_UNITS], t[SGL_MAX_TEXTURE_UNITS], q[SGL_MAX_TEXTURE_UNITS];
  plane p[SGL_MAX_TEXTURE_UNITS];   /* the r coordinate, for a 3D texture */
  fplane fz, fr, fg, fb, fal, ffog;  /* the planes in fixed point */
  fplane fsr, fsg, fsb;         /* the secondary color */
  fplane fs[SGL_MAX_TEXTURE_UNITS], ft[SGL_MAX_TEXTURE_UNITS], fp[SGL_MAX_TEXTURE_UNITS];
  GLfloat ox, oy;               /* the position of vertex a */
  int smooth, persp;
  int flat[4];
  int sec;                      /* 1: add the secondary color (smooth), 2: add flat_sec */
  int flat_sec[3];
  int three_d;                  /* a texture of the frag is 3D or a cube map: the r planes are used */
  /* Texels in the coordinates 0 to 1, for each texture of the frag. */
  GLfloat sscale[SGL_MAX_TEXTURE_UNITS], tscale[SGL_MAX_TEXTURE_UNITS];
  GLfloat pscale[SGL_MAX_TEXTURE_UNITS];
} tri;

/* Draws the pixels [xs, xe) of row y of a triangle in color index
 * mode: the index, z and fog only. */
static void span_index(const frag *f, const tri *t, int y, int xs, int xe) {
  sgl_context *c = f->c;
  int row = c->height - 1 - y;
  uint32_t *cp = c->color + SGL_MUL16(row, c->rowpixels) + xs;
  size_t di = (size_t)SGL_MUL16(row, c->width) + (size_t)xs;
  int32_t z = fplane_at(&t->fz, xs, y), dz = t->fz.dx;
  int32_t r = 0, dr = 0, fg = 0xFF0000, dfg = 0;
  int x, n = xe - xs;
  if (t->smooth) {
    r = fplane_at(&t->fr, xs, y);
    dr = t->fr.dx;
  }
  if (f->fog) {
    fg = fplane_at(&t->ffog, xs, y);
    dfg = t->ffog.dx;
  }
  for (x = 0; x < n; x++, cp++, di++, z += dz, r += dr, fg += dfg) {
    if (f->stipple && !((c->a.stipple[y & 31] >> ((xs + x) & 31)) & 1)) continue;
    if (!test_z(f, di, (uint32_t)z)) continue;
    if (f->write_color) finish_index(f, cp, t->smooth ? index_of(r) : t->flat[0], col(fg));
  }
}

/* Draws the pixels [xs, xe) of row y of a triangle. */
static void span(const frag *f, const tri *t, int y, int xs, int xe) {
  sgl_context *c = f->c;
  int row = c->height - 1 - y;
  uint32_t *cp = c->color + SGL_MUL16(row, c->rowpixels) + xs;
  size_t di = (size_t)SGL_MUL16(row, c->width) + (size_t)xs;
  int32_t z = fplane_at(&t->fz, xs, y), dz = t->fz.dx;
  int32_t r = 0, g = 0, b = 0, al = 0, dr = 0, dg = 0, db = 0, dal = 0;
  int32_t fg = 0xFF0000, dfg = 0;
  /* Zero for the compilers that cannot see that ntex limits the use. */
  int32_t s[SGL_MAX_TEXTURE_UNITS] = {0}, tt[SGL_MAX_TEXTURE_UNITS] = {0};
  int32_t ds[SGL_MAX_TEXTURE_UNITS] = {0}, dt[SGL_MAX_TEXTURE_UNITS] = {0};
  int32_t rr[SGL_MAX_TEXTURE_UNITS] = {0}, dr3[SGL_MAX_TEXTURE_UNITS] = {0};
  GLfloat sw[SGL_MAX_TEXTURE_UNITS], tw[SGL_MAX_TEXTURE_UNITS], qw[SGL_MAX_TEXTURE_UNITS];
  GLfloat rw[SGL_MAX_TEXTURE_UNITS];
  int three = t->three_d;
  int32_t sr = 0, sg = 0, sb = 0, dsr = 0, dsg = 0, dsb = 0;
  int x, k, n = xe - xs, left = 0, ntex = f->ntex;
  if (t->smooth) {
    r = fplane_at(&t->fr, xs, y);
    g = fplane_at(&t->fg, xs, y);
    b = fplane_at(&t->fb, xs, y);
    al = fplane_at(&t->fal, xs, y);
    dr = t->fr.dx;
    dg = t->fg.dx;
    db = t->fb.dx;
    dal = t->fal.dx;
  }
  if (f->fog) {
    fg = fplane_at(&t->ffog, xs, y);
    dfg = t->ffog.dx;
  }
  if (t->sec == 1) {
    sr = fplane_at(&t->fsr, xs, y);
    sg = fplane_at(&t->fsg, xs, y);
    sb = fplane_at(&t->fsb, xs, y);
    dsr = t->fsr.dx;
    dsg = t->fsg.dx;
    dsb = t->fsb.dx;
  }
  if (ntex && !t->persp) {
    for (k = 0; k < ntex; k++) {
      s[k] = fplane_at(&t->fs[k], xs, y);
      tt[k] = fplane_at(&t->ft[k], xs, y);
      ds[k] = t->fs[k].dx;
      dt[k] = t->ft[k].dx;
      if (three) {
        rr[k] = fplane_at(&t->fp[k], xs, y);
        dr3[k] = t->fp[k].dx;
      }
    }
  } else if (ntex) {
    /* Perspective needs a division: the coordinates stay floats. */
    GLfloat px = (GLfloat)xs + 0.5f - t->ox, py = (GLfloat)y + 0.5f - t->oy;
    for (k = 0; k < ntex; k++) {
      sw[k] = t->s[k].a0 + t->s[k].dx * px + t->s[k].dy * py;
      tw[k] = t->t[k].a0 + t->t[k].dx * px + t->t[k].dy * py;
      qw[k] = t->q[k].a0 + t->q[k].dx * px + t->q[k].dy * py;
      if (three) rw[k] = t->p[k].a0 + t->p[k].dx * px + t->p[k].dy * py;
    }
  }
  for (x = 0; x < n; x++, cp++, di++) {
    int rgba[4];
    if (t->persp && left == 0) {
      /* The exact coordinates here and PERSP_STEP pixels on; linear
       * between. */
      int m = n - x < PERSP_STEP ? n - x : PERSP_STEP;
      for (k = 0; k < ntex; k++) {
        GLfloat q0 = qw[k] != 0.0f ? 1.0f / qw[k] : 0.0f;
        GLfloat s0 = sw[k] * q0 * t->sscale[k], t0 = tw[k] * q0 * t->tscale[k], q1, s1, t1;
        sw[k] += t->s[k].dx * (GLfloat)m;
        tw[k] += t->t[k].dx * (GLfloat)m;
        qw[k] += t->q[k].dx * (GLfloat)m;
        q1 = qw[k] != 0.0f ? 1.0f / qw[k] : 0.0f;
        s1 = sw[k] * q1 * t->sscale[k];
        t1 = tw[k] * q1 * t->tscale[k];
        s[k] = fix(s0);
        tt[k] = fix(t0);
        ds[k] = fix((s1 - s0) / (GLfloat)m);
        dt[k] = fix((t1 - t0) / (GLfloat)m);
        if (three) {
          GLfloat r0 = rw[k] * q0 * t->pscale[k], r1;
          rw[k] += t->p[k].dx * (GLfloat)m;
          r1 = rw[k] * q1 * t->pscale[k];
          rr[k] = fix(r0);
          dr3[k] = fix((r1 - r0) / (GLfloat)m);
        }
      }
      left = m;
    }
    if (f->stipple && !((c->a.stipple[y & 31] >> ((xs + x) & 31)) & 1)) goto next;
    if (!f->late_z && !test_z(f, di, (uint32_t)z)) goto next;
    if (t->smooth) {
      rgba[0] = col(r);
      rgba[1] = col(g);
      rgba[2] = col(b);
      rgba[3] = col(al);
    } else {
      rgba[0] = t->flat[0];
      rgba[1] = t->flat[1];
      rgba[2] = t->flat[2];
      rgba[3] = t->flat[3];
    }
    if (f->combine) {
      uint32_t tx[SGL_MAX_TEXTURE_UNITS];
      for (k = 0; k < ntex; k++) tx[k] = fetch(&f->tu[k], s[k], tt[k], rr[k]);
      env_all(f, tx, rgba);
    } else {
      for (k = 0; k < ntex; k++) texenv(&f->tu[k], fetch(&f->tu[k], s[k], tt[k], rr[k]), rgba);
    }
    if (t->sec == 1) {
      rgba[0] = add255(rgba[0], col(sr));
      rgba[1] = add255(rgba[1], col(sg));
      rgba[2] = add255(rgba[2], col(sb));
    } else if (t->sec) {
      rgba[0] = add255(rgba[0], t->flat_sec[0]);
      rgba[1] = add255(rgba[1], t->flat_sec[1]);
      rgba[2] = add255(rgba[2], t->flat_sec[2]);
    }
    apply_cov(f, rgba);
    if (f->alpha_test && !compare(f->afunc, (uint32_t)rgba[3], (uint32_t)f->aref)) goto next;
    if (f->ms) {
      ms_frag(f, row, xs + x, di, (uint32_t)z, rgba, col(fg));
      goto next;
    }
    if (f->late_z && !test_z(f, di, (uint32_t)z)) goto next;
    if (f->write_color) write_rgba(f, cp, row, xs + x, rgba, col(fg));
  next:
    z += dz;
    r += dr;
    g += dg;
    b += db;
    al += dal;
    fg += dfg;
    sr += dsr;
    sg += dsg;
    sb += dsb;
    for (k = 0; k < ntex; k++) {
      s[k] += ds[k];
      tt[k] += dt[k];
    }
    if (three)
      for (k = 0; k < ntex; k++) rr[k] += dr3[k];
    if (left) left--;
  }
}

/* ---- Fragment programs (GL_ARB_fragment_program) ----
 *
 * A fragment program replaces the texture environment, the color sum
 * and the fog. The rasterizer below interpolates the inputs of the
 * program in floating point, with perspective correction, and runs the
 * program for each fragment. Then the alpha test, the stencil and
 * depth tests, blending, the logical operation and the masks follow as
 * for the other fragments. */

/* The texture of a unit and a target for a fragment program, set up at
 * its first sample in a primitive. */
typedef struct fptex {
  tunit tu;
  GLfloat ss, ts, ps;          /* the scales of set_scales */
  const sgl_texture *t;
  GLfloat rho;                 /* the scale of the level of detail */
  int state;                   /* 0: not set up, 1: ready, 2: no texture */
} fptex;

/* The state of a fragment program for one primitive. */
typedef struct fpstate {
  frag f;
  const sgl_program *p;
  int depth_out;               /* the program writes result.depth */
  GLenum fog_mode;             /* the fog option, or 0 */
  unsigned reads;              /* the inputs that the program reads (bits) */
  /* The changes of the texture coordinates (s / q, t / q and r / q) of
   * each unit for one pixel in x and in y, for the level of detail. */
  GLfloat grad[SGL_MAX_TEXTURE_UNITS][6];
  fptex tex[SGL_MAX_TEXTURE_UNITS][SGL_TT_COUNT];
  int derivs;                   /* the program has dFdx or dFdy */
  int data_out;                 /* the program writes gl_FragData[1] and more */
  /* GLSL 1.30: the inputs (bits) that are flat or noperspective. */
  unsigned flat, noper;
  unsigned smooth;             /* the inputs that the program reads and that are not flat */
} fpstate;

/* Gives the texture object of unit u for a texture target (SGL_TT_) of
 * a program. */
static const sgl_texture *fp_texture(const sgl_context *c, int u, int target) {
  switch (target) {
    case SGL_TT_1D: return c->tex_1d[u];
    case SGL_TT_2D: return c->tex_2d[u];
    case SGL_TT_3D: return c->tex_3d[u];
    case SGL_TT_CUBE: return c->tex_cube[u];
    case SGL_TT_1D_ARRAY: return c->tex_1d_array[u];
    case SGL_TT_2D_ARRAY: return c->tex_2d_array[u];
    default: return c->tex_rect[u];
  }
}

/* Gives the scale of the level of detail (texels for each pixel) of
 * texture t with the coordinates of unit u of s. */
static GLfloat fp_rho(const fpstate *s, int u, const sgl_texture *t) {
  const GLfloat *g = s->grad[u];
  const sgl_level *bl = sgl_base_level(t);
  int rect = t->target == GL_TEXTURE_RECTANGLE_ARB;
  GLfloat w = rect ? 1.0f : (GLfloat)bl->width, h = rect ? 1.0f : (GLfloat)bl->height;
  /* The layer coordinate of a 1D array does not change the level. */
  if (t->target == GL_TEXTURE_1D_ARRAY) h = 0.0f;
  GLfloat rx = g[0] * g[0] * w * w + g[2] * g[2] * h * h;
  GLfloat ry = g[1] * g[1] * w * w + g[3] * g[3] * h * h;
  if (t->target == GL_TEXTURE_3D) {
    GLfloat d = (GLfloat)bl->depth;
    rx += g[4] * g[4] * d * d;
    ry += g[5] * g[5] * d * d;
  } else if (t->target == GL_TEXTURE_CUBE_MAP) {
    GLfloat q = w * w * 0.25f;
    rx = (g[0] * g[0] + g[2] * g[2] + g[4] * g[4]) * q;
    ry = (g[1] * g[1] + g[3] * g[3] + g[5] * g[5]) * q;
  }
  return sqrtf(rx > ry ? rx : ry);
}

/* Gives the components (0 to 1) of texel of unit tu in out. */
static void texel_out(const tunit *tu, uint32_t texel, GLfloat out[4]) {
  out[0] = (GLfloat)((texel >> 16) & 0xFF) * (1.0f / 255.0f);
  out[1] = (GLfloat)((texel >> 8) & 0xFF) * (1.0f / 255.0f);
  out[2] = (GLfloat)(texel & 0xFF) * (1.0f / 255.0f);
  out[3] = (GLfloat)(texel >> 24) * (1.0f / 255.0f);
  /* An alpha texture has no color. */
  if (tu->base == GL_ALPHA) out[0] = out[1] = out[2] = 0.0f;
}

/* Gives in out the size of level lod (from the base level) of texture
 * t, for textureSize of GLSL 1.30: the width, the height (or the layers
 * of a 1D array) and the depth (or the layers of a 2D array), as float
 * values. A level that is not there gives 0. */
static void texture_size(const sgl_texture *t, GLfloat lod, GLfloat out[4]) {
  int l = (int)lod;
  const sgl_level *lv;
  out[0] = out[1] = out[2] = out[3] = 0.0f;
  if (!t || !sgl_base_level(t) || l < 0 || t->base_level + l >= SGL_MAX_TEXTURE_LEVELS) return;
  lv = &t->level[t->base_level + l];
  if (!lv->texels) return;
  out[0] = (GLfloat)lv->width;
  out[1] = (GLfloat)lv->height;
  out[2] = (GLfloat)lv->depth;
}

/* Reads the texture of unit tu at the coordinates cs, ct and cr into out
 * for the samplers of the programs.
 * Parameters:
 *   tu        the unit, set up for one level.
 *   ss, ts, ps  the scales of the coordinates (set_scales of tu).
 *   cs, ct, cr  the coordinates.
 *   off       NULL, or the texel offset of each coordinate (GLSL 1.30
 *             textureOffset). The layer of an array has no offset.
 *   ref       NULL, or the reference of the comparison of a depth cube
 *             map or array texture (GLSL 1.30 shadow samplers).
 *   raw       1 to give the bits of an integer texture.
 *   out       the texel. */
static void sample_at(const tunit *tu, GLfloat ss, GLfloat ts, GLfloat ps, GLfloat cs, GLfloat ct, GLfloat cr,
                      const GLfloat *off, const GLfloat *ref, int raw, GLfloat out[4]) {
  int32_t si = fix(cs * ss), ti = fix(ct * ts), ri = fix(cr * ps);
  if (off) {
    /* The offsets are in texels of the level: 16.16 values. */
    si += (int32_t)off[0] * 65536;
    if (!(tu->layers && tu->array1)) ti += (int32_t)off[1] * 65536;
    if (tu->three_d) ri += (int32_t)off[2] * 65536;
  }
  if (tu->wide) {
    /* A float or integer texture gives its values: the bits of an
     * integer texture for isampler and usampler. */
    if (raw && tu->wide_type != GL_FLOAT) {
      tunit r = *tu;
      r.raw = 1;
      fetch_wide(&r, si, ti, ri, out);
    } else {
      fetch_wide(tu, si, ti, ri, out);
    }
    return;
  }
  if (tu->depth && (tu->cube || tu->layers)) {
    /* The fixed function has no depth cube maps or arrays. */
    texel_out(tu, fetch_depth_image(tu, si, ti, ri, ref ? *ref : 0.0f), out);
    return;
  }
  texel_out(tu, fetch(tu, si, ti, ri), out);
}

/* Samples a texture for a fragment program (see sgl_sampler in sgl.h).
 * user is the fpstate of the primitive. */
static void fp_sample(void *user, int unit, int target, int op, const GLfloat (*arg)[4], GLfloat out[4]) {
  fpstate *s = (fpstate *)user;
  const GLfloat *coord = arg[0];
  int raw = target & SGL_SAMPLE_RAW;
  fptex *x;
  const tunit *tu;
  tunit biased;
  GLfloat cs = coord[0], ct = coord[1], cr = coord[2], ss, ts, ps;
  const GLfloat *off = target & SGL_SAMPLE_OFFSET ? arg[1] : NULL, *ref = target & SGL_SAMPLE_REF ? &arg[1][3] : NULL;
  target &= ~SGL_SAMPLE_FLAGS;
  x = &s->tex[unit][target];
  tu = &x->tu;
  if (op == SGL_SAMPLE_SIZE) {
    texture_size(fp_texture(s->f.c, unit, target), coord[0], out);
    return;
  }
  if (x->state == 0) {
    const sgl_texture *t = fp_texture(s->f.c, unit, target);
    x->state = 2;
    if (t && sgl_base_level(t)) {
      x->t = t;
      x->rho = fp_rho(s, unit, t);
      setup_texture(&s->f, 0, unit, t, x->rho);
      x->tu = s->f.tu[0];
      set_scales(&x->ss, &x->ts, &x->ps, &x->tu);
      x->state = 1;
    }
  }
  if (x->state == 2) {
    /* A unit with no complete texture gives (0, 0, 0, 1). */
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    return;
  }
  if (op == 1 && coord[3] != 0.0f) {
    /* TXB: the bias of the level of detail is in w. */
    setup_texture(&s->f, 0, unit, x->t, x->rho * (GLfloat)pow(2.0, (double)coord[3]));
    biased = s->f.tu[0];
    tu = &biased;
  } else if (op == 3) {
    /* TXL: the level of detail is in w. */
    setup_texture(&s->f, 0, unit, x->t, (GLfloat)pow(2.0, (double)coord[3]));
    biased = s->f.tu[0];
    tu = &biased;
  } else if (op == 2 && coord[3] != 0.0f) {
    /* TXP: divide by q. */
    GLfloat q = 1.0f / coord[3];
    cs *= q;
    ct *= q;
    cr *= q;
  }
  /* A level from the bias or the level of detail has its own scales. */
  if (tu == &biased) {
    set_scales(&ss, &ts, &ps, tu);
  } else {
    ss = x->ss;
    ts = x->ts;
    ps = x->ps;
  }
  sample_at(tu, ss, ts, ps, cs, ct, cr, off, ref, raw, out);
}

/* Samples a texture for a vertex program or a GLSL vertex shader (see
 * sgl_sampler in sgl.h). user is the context. A vertex has no
 * neighbors: TEX and TXP read the base level, TXB uses the bias as the
 * level of detail, and TXL reads the level in w. */
void sgl_vertex_sample(void *user, int unit, int target, int op, const GLfloat (*arg)[4], GLfloat out[4]) {
  sgl_context *c = (sgl_context *)user;
  const GLfloat *coord = arg[0];
  int raw = target & SGL_SAMPLE_RAW;
  const sgl_texture *t = fp_texture(c, unit, target & ~SGL_SAMPLE_FLAGS);
  GLfloat cs = coord[0], ct = coord[1], cr = coord[2], ss, ts, ps, rho = 1.0f;
  frag f;
  if (op == SGL_SAMPLE_SIZE) {
    texture_size(t, coord[0], out);
    return;
  }
  if (!t || !sgl_base_level(t)) {
    /* A unit with no complete texture gives (0, 0, 0, 1). */
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    return;
  }
  if (op == 1 || op == 3) rho = (GLfloat)pow(2.0, (double)coord[3]);
  if (op == 2 && coord[3] != 0.0f) {
    GLfloat q = 1.0f / coord[3];
    cs *= q;
    ct *= q;
    cr *= q;
  }
  memset(&f, 0, sizeof f);
  f.c = c;
  setup_texture(&f, 0, unit, t, rho);
  set_scales(&ss, &ts, &ps, &f.tu[0]);
  sample_at(&f.tu[0], ss, ts, ps, cs, ct, cr, target & SGL_SAMPLE_OFFSET ? arg[1] : NULL,
            target & SGL_SAMPLE_REF ? &arg[1][3] : NULL, raw, out);
}

/* Sets up the state of the fragment program of c for a primitive.
 * Gives 0 when no pixel can change. */
static int fp_setup(fpstate *s, sgl_context *c) {
  int u, k;
  sgl_be_wait(c);
  setup_frag(&s->f, c);
  if (s->f.x0 >= s->f.x1 || s->f.y0 >= s->f.y1) return 0;
  s->p = c->fp;
  s->depth_out = sgl_program_writes(c->fp, SGL_FP_OUT_DEPTH);
  s->fog_mode = sgl_program_fog(c->fp);
  s->derivs = sgl_program_derivs(c->fp);
  s->data_out = SGL_MAX_DRAW_BUFFERS > 1 && sgl_program_writes(c->fp, SGL_FP_OUT_DATA1);
  s->f.fog = s->fog_mode != 0;
  s->reads = 0;
  for (k = 0; k < SGL_FP_INPUTS; k++)
    if (sgl_program_reads(c->fp, k)) s->reads |= 1u << k;
  if (s->fog_mode) s->reads |= 1u << SGL_FP_IN_FOGC;
  sgl_program_interp(c->fp, &s->flat, &s->noper);
  s->flat <<= SGL_FP_IN_VAR0;
  s->noper <<= SGL_FP_IN_VAR0;
  s->smooth = s->reads & ~s->flat;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    for (k = 0; k < SGL_TT_COUNT; k++) s->tex[u][k].state = 0;
    for (k = 0; k < 6; k++) s->grad[u][k] = 0.0f;
  }
  return 1;
}

/* Fills the inputs of a fragment program at vertex v: the colors of
 * side (or flat, the color of flat shading), the fog coordinate and the
 * texture coordinates. */
static void fp_vertex_inputs(const sgl_context *c, const sgl_vertex *v, int side, const GLfloat *flat,
                             GLfloat (*in)[4]) {
  int u;
  memcpy(in[SGL_FP_IN_COL0], flat ? flat : v->color[side], 16);
  memcpy(in[SGL_FP_IN_COL1], flat ? c->flat_spec : v->spec[side], 12);
  in[SGL_FP_IN_COL1][3] = 1.0f;
  in[SGL_FP_IN_FOGC][0] = v->fogc;
  in[SGL_FP_IN_FOGC][1] = in[SGL_FP_IN_FOGC][2] = 0.0f;
  in[SGL_FP_IN_FOGC][3] = 1.0f;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) memcpy(in[SGL_FP_IN_TEX0 + u], v->tex[u], 16);
  memcpy(in[SGL_FP_IN_VAR0], v->var, sizeof v->var);
  in[SGL_FP_IN_FACE][0] = in[SGL_FP_IN_FACE][1] = in[SGL_FP_IN_FACE][2] = c->back_facing ? 0.0f : 1.0f;
  in[SGL_FP_IN_FACE][3] = 1.0f;
  in[SGL_FP_IN_PNTC][0] = in[SGL_FP_IN_PNTC][1] = in[SGL_FP_IN_PNTC][2] = 0.0f;
  in[SGL_FP_IN_PNTC][3] = 1.0f;
}

/* GLSL 1.30: sets the flat varyings of the inputs in of a vertex to the
 * values of the provoking vertex. */
static void fp_flat_inputs(const fpstate *s, const sgl_context *c, GLfloat (*in)[4]) {
  int k;
  if (!s->flat || !c->prov_vertex) return;
  for (k = 0; k < SGL_MAX_VARYINGS; k++)
    if (s->flat & (1u << (SGL_FP_IN_VAR0 + k))) memcpy(in[SGL_FP_IN_VAR0 + k], c->prov_vertex->var[k], 16);
}

/* ---- Float and integer color buffers (OpenGL 3.0) ---- */

/* Gives a blend factor of component k for the float blending: s is the
 * source color, d the destination and cc the constant color. */
static GLfloat factor_f(GLenum f, const GLfloat s[4], const GLfloat d[4], const GLfloat cc[4], int k) {
  switch (f) {
    case GL_ZERO: return 0.0f;
    case GL_SRC_COLOR: return s[k];
    case GL_ONE_MINUS_SRC_COLOR: return 1.0f - s[k];
    case GL_DST_COLOR: return d[k];
    case GL_ONE_MINUS_DST_COLOR: return 1.0f - d[k];
    case GL_SRC_ALPHA: return s[3];
    case GL_ONE_MINUS_SRC_ALPHA: return 1.0f - s[3];
    case GL_DST_ALPHA: return d[3];
    case GL_ONE_MINUS_DST_ALPHA: return 1.0f - d[3];
    case GL_SRC_ALPHA_SATURATE: return k == 3 ? 1.0f : (s[3] < 1.0f - d[3] ? s[3] : 1.0f - d[3]);
    case GL_CONSTANT_COLOR: return cc[k];
    case GL_ONE_MINUS_CONSTANT_COLOR: return 1.0f - cc[k];
    case GL_CONSTANT_ALPHA: return cc[3];
    case GL_ONE_MINUS_CONSTANT_ALPHA: return 1.0f - cc[3];
    default: return 1.0f; /* GL_ONE */
  }
}

/* Blends the source color s with the destination d of a float color
 * buffer into s, with no clamp (the blend state of c). */
static void blend_float(const sgl_context *c, GLfloat s[4], const GLfloat d[4]) {
  const sgl_attrib *a = &c->a;
  GLfloat src[4];
  int k;
  memcpy(src, s, sizeof src);
  for (k = 0; k < 4; k++) {
    GLenum eq = k < 3 ? a->blend_eq : a->blend_eq_alpha;
    GLfloat fs = factor_f(k < 3 ? a->blend_src : a->blend_src_alpha, src, d, a->blend_color, k);
    GLfloat fd = factor_f(k < 3 ? a->blend_dst : a->blend_dst_alpha, src, d, a->blend_color, k);
    switch (eq) {
      case GL_FUNC_SUBTRACT: s[k] = src[k] * fs - d[k] * fd; break;
      case GL_FUNC_REVERSE_SUBTRACT: s[k] = d[k] * fd - src[k] * fs; break;
      case GL_MIN: s[k] = src[k] < d[k] ? src[k] : d[k]; break;
      case GL_MAX: s[k] = src[k] > d[k] ? src[k] : d[k]; break;
      default: s[k] = src[k] * fs + d[k] * fd; break; /* GL_FUNC_ADD */
    }
  }
}

/* Writes the outputs of a fragment program into the float and integer
 * draw buffers at row and x (after the 8-bit buffers have the
 * fragment).
 * Parameters:
 *   s    the state of the primitive.
 *   row  the row in the layout of c->color.
 *   x    the column.
 *   out  the outputs of the program: the color of each draw buffer,
 *        floats or the bits of integers. A float buffer blends and
 *        keeps values outside [0, 1]; an integer buffer takes the bits. */
static void write_wide(const fpstate *s, long row, int x, GLfloat (*out)[4]) {
  sgl_context *c = s->f.c;
  int k, i;
  for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++) {
    const sgl_wide_draw *wd = &c->wide_draw[k];
    uint32_t *wide, *texel, bits[4];
    GLfloat v[4];
    if (!wd->wide) continue;
    wide = wd->wide + (row * wd->rowpixels + x) * 4;
    texel = (k ? c->mrt_color[k] + row * c->mrt_rowpixels[k] : c->color + row * c->rowpixels) + x;
    memcpy(v, out[SGL_FP_OUT_COLOR + (s->data_out ? k : 0)], sizeof v);
    if (wd->f->type != GL_INT && wd->f->type != GL_UNSIGNED_INT) {
      if (c->clamp_fragment == GL_TRUE)
        for (i = 0; i < 4; i++) v[i] = sgl_clamp01(v[i]);
      if (k ? c->a.blend_i[k] : c->a.enabled[SGL_BLEND]) {
        GLfloat d[4];
        memcpy(d, wide, sizeof d);
        blend_float(c, v, d);
      }
    }
    memcpy(bits, v, sizeof bits);
    sgl_wide_put(wd->f, wide, texel, bits, k ? c->a.color_mask_i[k] : c->a.color_mask, 0);
  }
}

/* Runs the fragment program for the fragment at x, y with window z z
 * (0 to 1) and inputs in, and writes the result. When the program has
 * derivatives, nb has the inputs of the pixel at the right and of the
 * pixel above. Without nb, they are the inputs of the fragment with
 * the window position of those pixels (a point, a line or a pixel
 * rectangle). */
static void fp_fragment(fpstate *s, int x, int y, GLfloat z, GLfloat (*in)[4], GLfloat (*nb)[SGL_FP_INPUTS][4]) {
  const frag *f = &s->f;
  sgl_context *c = f->c;
  GLfloat out[SGL_FP_OUTPUTS][4];
  long row;
  size_t di;
  int rgba[4], fogf = 255, i;
  if (x < f->x0 || x >= f->x1 || y < f->y0 || y >= f->y1) return;
  if (f->stipple && !((c->a.stipple[y & 31] >> (x & 31)) & 1)) return;
  memset(out, 0, sizeof out);
  out[SGL_FP_OUT_COLOR][3] = 1.0f;
  if (s->derivs) {
    GLfloat own[2][SGL_FP_INPUTS][4];
    GLfloat (*lanes[3])[4];
    if (!nb) {
      memcpy(own[0], in, sizeof own[0]);
      memcpy(own[1], in, sizeof own[1]);
      own[0][SGL_FP_IN_WPOS][0] += 1.0f;
      own[1][SGL_FP_IN_WPOS][1] += 1.0f;
      nb = own;
    }
    lanes[0] = in;
    lanes[1] = nb[0];
    lanes[2] = nb[1];
    if (!sgl_program_run_quad(s->p, lanes, out, fp_sample, s)) return; /* KIL */
  } else if (!sgl_program_run(s->p, (const GLfloat(*)[4])in, out, fp_sample, s)) {
    return; /* KIL */
  }
  if (s->depth_out) z = out[SGL_FP_OUT_DEPTH][2];
  z = sgl_clamp01(z);
  for (i = 0; i < 4; i++) rgba[i] = (int)(sgl_clamp01(out[SGL_FP_OUT_COLOR][i]) * 255.0f + 0.5f);
  if (s->fog_mode)
    fogf = (int)(sgl_fog_of(c, s->fog_mode, in[SGL_FP_IN_FOGC][0]) * 255.0f + 0.5f);
  row = (long)(c->height - 1 - y);
  di = (size_t)row * (size_t)c->width + (size_t)x;
  apply_cov(f, rgba);
  if (f->alpha_test && !compare(f->afunc, (uint32_t)rgba[3], (uint32_t)f->aref)) return;
  if (f->ms) {
    ms_frag(f, row, x, di, (uint32_t)fix(z * (GLfloat)SGL_Z_MAX), rgba, fogf);
    return;
  }
  if (!test_z(f, di, (uint32_t)fix(z * (GLfloat)SGL_Z_MAX))) return;
  if (!f->write_color) return;
  if (f->mrt && s->data_out) {
    /* gl_FragData: each draw buffer has its own color. */
    int k, j;
    for (k = 1; k < f->mrt && k < SGL_MAX_DRAW_BUFFERS; k++) {
      int v[4];
      if (!c->mrt_color[k]) continue;
      for (j = 0; j < 4; j++) v[j] = (int)(sgl_clamp01(out[SGL_FP_OUT_COLOR + k][j]) * 255.0f + 0.5f);
      apply_cov(f, v);
      finish_k(f, k, c->mrt_color[k] + row * c->mrt_rowpixels[k] + x, v, fogf);
    }
    finish(f, c->color + row * c->rowpixels + x, rgba, fogf);
  } else {
    write_rgba(f, c->color + row * c->rowpixels + x, row, x, rgba, fogf);
  }
  if (c->wide_any) write_wide(s, row, x, out);
}

/* Writes one fragment of a pixel rectangle with the fragment program of
 * c (see sgl_write_fragment). The color is rgba, and the other inputs
 * come from the raster position: its texture coordinates, its distance
 * as the fog coordinate and its w. */
static void fp_pixel(sgl_context *c, int x, int y, uint32_t z, const GLfloat rgba[4]) {
  fpstate s;
  GLfloat in[SGL_FP_INPUTS][4], zf = (GLfloat)z / (GLfloat)SGL_Z_MAX;
  int u;
  if (!fp_setup(&s, c)) return;
  s.f.stipple = 0;
  memcpy(in[SGL_FP_IN_COL0], rgba, 16);
  in[SGL_FP_IN_COL1][0] = in[SGL_FP_IN_COL1][1] = in[SGL_FP_IN_COL1][2] = 0.0f;
  in[SGL_FP_IN_COL1][3] = 1.0f;
  in[SGL_FP_IN_FOGC][0] = c->a.raster_distance;
  in[SGL_FP_IN_FOGC][1] = in[SGL_FP_IN_FOGC][2] = 0.0f;
  in[SGL_FP_IN_FOGC][3] = 1.0f;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) memcpy(in[SGL_FP_IN_TEX0 + u], c->a.raster_tex[u], 16);
  in[SGL_FP_IN_WPOS][0] = (GLfloat)x + 0.5f;
  in[SGL_FP_IN_WPOS][1] = (GLfloat)y + 0.5f;
  in[SGL_FP_IN_WPOS][2] = zf;
  in[SGL_FP_IN_WPOS][3] = c->a.raster_pos[3] != 0.0f ? 1.0f / c->a.raster_pos[3] : 1.0f;
  fp_fragment(&s, x, y, zf, in, NULL);
}

/* Fills the inputs in of a fragment program at px, py in the triangle v
 * (counterclockwise) whose vertex inputs are vin. l has the edge
 * functions at px, py, and inv is 1 / the area. Gives the window z. */
static GLfloat fp_tri_at(const fpstate *s, const sgl_vertex *const v[3], GLfloat (*vin)[SGL_FP_INPUTS][4],
                         const GLfloat l[3], GLfloat inv, GLfloat zoff, GLfloat px, GLfloat py,
                         GLfloat (*in)[4]) {
  GLfloat b[3], w[3], sum, z;
  int i, r, k;
  for (i = 0; i < 3; i++) b[i] = l[i] * inv;
  z = b[0] * v[0]->win[2] + b[1] * v[1]->win[2] + b[2] * v[2]->win[2] + zoff;
  /* Perspective: the weights of the vertices by 1 / w. */
  for (i = 0; i < 3; i++) w[i] = b[i] * v[i]->win[3];
  sum = w[0] + w[1] + w[2];
  if (sum != 0.0f)
    for (i = 0; i < 3; i++) w[i] /= sum;
  in[SGL_FP_IN_WPOS][0] = px;
  in[SGL_FP_IN_WPOS][1] = py;
  in[SGL_FP_IN_WPOS][2] = z;
  in[SGL_FP_IN_WPOS][3] = sum;
  for (r = 1; r < SGL_FP_INPUTS; r++) {
    /* GLSL 1.30: a noperspective varying uses the window weights. */
    const GLfloat *wr = s->noper & (1u << r) ? b : w;
    if (!(s->smooth & (1u << r))) continue;
    for (k = 0; k < 4; k++) in[r][k] = wr[0] * vin[0][r][k] + wr[1] * vin[1][r][k] + wr[2] * vin[2][r][k];
  }
  /* A flat varying is the same at each vertex (fp_flat_inputs): a copy
   * keeps the bits of an int. */
  if (s->flat)
    for (r = SGL_FP_IN_VAR0; r < SGL_FP_INPUTS; r++)
      if (s->flat & (1u << r)) memcpy(in[r], vin[0][r], sizeof in[r]);
  return z;
}

/* Draws a triangle with the fragment program of c (see
 * sgl_raster_triangle). */
static void fp_triangle(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, const sgl_vertex *d,
                        int side, const GLfloat *flat, GLfloat offset) {
  fpstate s;
  const sgl_vertex *v[3];
  GLfloat vin[3][SGL_FP_INPUTS][4], in[SGL_FP_INPUTS][4];
  GLfloat area, inv, zoff = 0.0f, fminx, fmaxx, fminy, fmaxy;
  int x0, x1, y0, y1, x, y, i, k, tl[3];
  aa_shape sh;
  if (!fp_setup(&s, c)) return;
  s.f.aa = c->a.enabled[SGL_POLYGON_SMOOTH] || s.f.ms_cov;
  v[0] = a;
  v[1] = b;
  v[2] = d;
  area = (b->win[0] - a->win[0]) * (d->win[1] - a->win[1]) - (d->win[0] - a->win[0]) * (b->win[1] - a->win[1]);
  if (area == 0.0f) return;
  if (area < 0.0f) {
    /* Make the vertices go counterclockwise. */
    v[1] = d;
    v[2] = b;
    area = -area;
  }
  inv = 1.0f / area;
  for (i = 0; i < 3; i++) {
    fp_vertex_inputs(c, v[i], side, flat, vin[i]);
    fp_flat_inputs(&s, c, vin[i]);
  }
  tl[0] = top_left(v[1]->win, v[2]->win);
  tl[1] = top_left(v[2]->win, v[0]->win);
  tl[2] = top_left(v[0]->win, v[1]->win);
  sh.disc = 0;
  sh.ms = s.f.ms_cov;
  sh.n = 3;
  for (i = 0; i < 3; i++) memcpy(sh.p[i], v[i]->win, sizeof sh.p[i]);
  {
    /* The gradients of z and of the texture coordinates. */
    GLfloat e1x = v[1]->win[0] - v[0]->win[0], e1y = v[1]->win[1] - v[0]->win[1];
    GLfloat e2x = v[2]->win[0] - v[0]->win[0], e2y = v[2]->win[1] - v[0]->win[1];
    GLfloat det = e1x * e2y - e2x * e1y, idet = 1.0f / det;
#define GRAD_X(va, vb, vd) ((((vb) - (va)) * e2y - ((vd) - (va)) * e1y) * idet)
#define GRAD_Y(va, vb, vd) ((((vd) - (va)) * e1x - ((vb) - (va)) * e2x) * idet)
    if (offset != 0.0f) {
      GLfloat dzx = GRAD_X(v[0]->win[2], v[1]->win[2], v[2]->win[2]);
      GLfloat dzy = GRAD_Y(v[0]->win[2], v[1]->win[2], v[2]->win[2]);
      GLfloat m = fabsf(dzx) > fabsf(dzy) ? fabsf(dzx) : fabsf(dzy);
      zoff = c->a.offset_factor * m + c->a.offset_units / sgl_depth_units();
    }
    /* A program that writes the depth gives it to all the samples. */
    if (s.f.ms_cov && !s.depth_out)
      ms_set_dz(&s.f, GRAD_X(v[0]->win[2], v[1]->win[2], v[2]->win[2]) * (GLfloat)SGL_Z_MAX,
                GRAD_Y(v[0]->win[2], v[1]->win[2], v[2]->win[2]) * (GLfloat)SGL_Z_MAX);
    for (k = 0; k < SGL_MAX_TEXTURE_UNITS; k++) {
      GLfloat q[3], tc[3][3];
      if (!(s.reads & (1u << (SGL_FP_IN_TEX0 + k)))) continue;
      for (i = 0; i < 3; i++) {
        q[i] = v[i]->tex[k][3] != 0.0f ? 1.0f / v[i]->tex[k][3] : 1.0f;
        tc[i][0] = v[i]->tex[k][0] * q[i];
        tc[i][1] = v[i]->tex[k][1] * q[i];
        tc[i][2] = v[i]->tex[k][2] * q[i];
      }
      for (i = 0; i < 3; i++) {
        s.grad[k][i * 2] = GRAD_X(tc[0][i], tc[1][i], tc[2][i]);
        s.grad[k][i * 2 + 1] = GRAD_Y(tc[0][i], tc[1][i], tc[2][i]);
      }
    }
#undef GRAD_X
#undef GRAD_Y
  }
  fminx = fmaxx = v[0]->win[0];
  fminy = fmaxy = v[0]->win[1];
  for (i = 1; i < 3; i++) {
    if (v[i]->win[0] < fminx) fminx = v[i]->win[0];
    if (v[i]->win[0] > fmaxx) fmaxx = v[i]->win[0];
    if (v[i]->win[1] < fminy) fminy = v[i]->win[1];
    if (v[i]->win[1] > fmaxy) fmaxy = v[i]->win[1];
  }
  x0 = (int)floorf(fminx);
  x1 = (int)ceilf(fmaxx);
  y0 = (int)floorf(fminy);
  y1 = (int)ceilf(fmaxy);
  if (x0 < s.f.x0) x0 = s.f.x0;
  if (y0 < s.f.y0) y0 = s.f.y0;
  if (x1 > s.f.x1) x1 = s.f.x1;
  if (y1 > s.f.y1) y1 = s.f.y1;
  for (y = y0; y < y1; y++) {
    GLfloat py = (GLfloat)y + 0.5f;
    for (x = x0; x < x1; x++) {
      GLfloat px = (GLfloat)x + 0.5f, l[3], z;
      l[0] = edge_at(v[1]->win, v[2]->win, px, py);
      l[1] = edge_at(v[2]->win, v[0]->win, px, py);
      l[2] = edge_at(v[0]->win, v[1]->win, px, py);
      if (s.f.aa) {
        /* Antialiasing: the pixels that the triangle covers in part
         * also have fragments. */
        s.f.cov = aa_cover(&sh, x, y);
        if (!s.f.cov) continue;
      } else {
        if (l[0] < 0.0f || l[1] < 0.0f || l[2] < 0.0f) continue;
        if ((l[0] == 0.0f && !tl[0]) || (l[1] == 0.0f && !tl[1]) || (l[2] == 0.0f && !tl[2])) continue;
      }
      z = fp_tri_at(&s, v, vin, l, inv, zoff, px, py, in);
      if (s.derivs) {
        /* The inputs of the pixel at the right and of the pixel above,
         * on the plane of the triangle. */
        GLfloat nl[3], nb[2][SGL_FP_INPUTS][4];
        for (k = 0; k < 2; k++) {
          GLfloat nx = px + (k == 0 ? 1.0f : 0.0f), ny = py + (k == 1 ? 1.0f : 0.0f);
          nl[0] = edge_at(v[1]->win, v[2]->win, nx, ny);
          nl[1] = edge_at(v[2]->win, v[0]->win, nx, ny);
          nl[2] = edge_at(v[0]->win, v[1]->win, nx, ny);
          fp_tri_at(&s, v, vin, nl, inv, zoff, nx, ny, nb[k]);
        }
        fp_fragment(&s, x, y, z, in, nb);
      } else {
        fp_fragment(&s, x, y, z, in, NULL);
      }
    }
  }
}

/* The state of an antialiased point or line of a fragment program for
 * fp_aa_row. For a point, a is NULL. */
typedef struct fp_aa {
  fpstate *s;
  const sgl_vertex *a, *b;
  GLfloat (*va)[4], (*vb)[4], (*in)[4];
  GLfloat z, w;                 /* the window z and 1 / w of a point */
  int stipple;
  GLfloat ux, uy, len;          /* a line: the direction and the length */
} fp_aa;

/* Sets the inputs in (and z and w) of a fragment program at u (0 at a,
 * 1 at b) on the line from a to b, whose inputs are va and vb. */
static void fp_line_at(const fpstate *s, const sgl_vertex *a, const sgl_vertex *b, GLfloat (*va)[4],
                       GLfloat (*vb)[4], GLfloat u, GLfloat (*in)[4], GLfloat *z, GLfloat *w) {
  GLfloat wa = (1.0f - u) * a->win[3], wb = u * b->win[3], sum = wa + wb;
  int r, k;
  *z = a->win[2] + (b->win[2] - a->win[2]) * u;
  *w = sum;
  if (sum != 0.0f) {
    wa /= sum;
    wb /= sum;
  }
  for (r = 1; r < SGL_FP_INPUTS; r++) {
    if (!(s->smooth & (1u << r))) continue;
    if (s->noper & (1u << r))
      for (k = 0; k < 4; k++) in[r][k] = (1.0f - u) * va[r][k] + u * vb[r][k];
    else
      for (k = 0; k < 4; k++) in[r][k] = wa * va[r][k] + wb * vb[r][k];
  }
  if (s->flat)
    for (r = SGL_FP_IN_VAR0; r < SGL_FP_INPUTS; r++)
      if (s->flat & (1u << r)) memcpy(in[r], va[r], sizeof in[r]);
}

/* Draws the pixels of a row of an antialiased point or line of a
 * fragment program (see aa_row_fn). */
static void fp_aa_row(void *user, int y, int x, int n, const unsigned char *cov) {
  fp_aa *p = (fp_aa *)user;
  sgl_context *c = p->s->f.c;
  int i;
  for (i = 0; i < n; i++) {
    GLfloat z = p->z, w = p->w;
    if (!cov[i]) continue;
    if (p->a) {
      const sgl_vertex *a = p->a;
      GLfloat d = ((GLfloat)(x + i) + 0.5f - a->win[0]) * p->ux + ((GLfloat)y + 0.5f - a->win[1]) * p->uy;
      if (d < 0.0f) d = 0.0f;
      if (d > p->len) d = p->len;
      if (p->stipple) {
        int bit = ((int)d / c->a.line_repeat) & 15;
        if (!((c->a.line_pattern >> bit) & 1)) continue;
      }
      fp_line_at(p->s, a, p->b, p->va, p->vb, d / p->len, p->in, &z, &w);
    }
    p->in[SGL_FP_IN_WPOS][0] = (GLfloat)(x + i) + 0.5f;
    p->in[SGL_FP_IN_WPOS][1] = (GLfloat)y + 0.5f;
    p->in[SGL_FP_IN_WPOS][2] = z;
    p->in[SGL_FP_IN_WPOS][3] = w;
    p->s->f.cov = cov[i];
    fp_fragment(p->s, x + i, y, z, p->in, NULL);
  }
}

/* Draws a line with the fragment program of c (see sgl_raster_line). */
static void fp_line(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, int side, const GLfloat *flat) {
  fpstate s;
  GLfloat va[SGL_FP_INPUTS][4], vb[SGL_FP_INPUTS][4], in[SGL_FP_INPUTS][4];
  GLfloat dx = b->win[0] - a->win[0], dy = b->win[1] - a->win[1];
  GLfloat len = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
  int steps, i, w, k, xmajor = fabsf(dx) >= fabsf(dy);
  int stipple = c->a.enabled[SGL_LINE_STIPPLE];
  if (!fp_setup(&s, c)) return;
  s.f.stipple = 0;
  fp_vertex_inputs(c, a, side, flat, va);
  fp_vertex_inputs(c, b, side, flat, vb);
  fp_flat_inputs(&s, c, va);
  fp_flat_inputs(&s, c, vb);
  if (c->a.enabled[SGL_LINE_SMOOTH] || s.f.ms_cov) {
    aa_shape sh;
    fp_aa p;
    if (!aa_rect(&sh, a->win, b->win, c->a.line_width)) return;
    sh.ms = s.f.ms_cov;
    s.f.aa = 1;
    memset(&p, 0, sizeof p);
    p.s = &s;
    p.a = a;
    p.b = b;
    p.va = va;
    p.vb = vb;
    p.in = in;
    p.stipple = stipple;
    p.len = sqrtf(dx * dx + dy * dy);
    p.ux = dx / p.len;
    p.uy = dy / p.len;
    aa_walk(&sh, s.f.x0, s.f.y0, s.f.x1, s.f.y1, fp_aa_row, &p);
    return;
  }
  steps = (int)(len + 0.5f);
  if (steps < 1) steps = 1;
  w = (int)(c->a.line_width + 0.5f);
  if (w < 1) w = 1;
  for (i = 0; i < steps; i++) {
    GLfloat u = ((GLfloat)i + 0.5f) / (GLfloat)steps;
    GLfloat x = a->win[0] + dx * u, y = a->win[1] + dy * u, z, sum;
    if (stipple) {
      int bit = (i / c->a.line_repeat) & 15;
      if (!((c->a.line_pattern >> bit) & 1)) continue;
    }
    fp_line_at(&s, a, b, va, vb, u, in, &z, &sum);
    for (k = 0; k < w; k++) {
      int o = k - (w - 1) / 2;
      int px = (int)floorf(x) + (xmajor ? 0 : o), py = (int)floorf(y) + (xmajor ? o : 0);
      in[SGL_FP_IN_WPOS][0] = (GLfloat)px + 0.5f;
      in[SGL_FP_IN_WPOS][1] = (GLfloat)py + 0.5f;
      in[SGL_FP_IN_WPOS][2] = z;
      in[SGL_FP_IN_WPOS][3] = sum;
      fp_fragment(&s, px, py, z, in, NULL);
    }
  }
}

/* Draws a point of size sz (pixels across) at a with the fragment
 * program of c (see sgl_raster_point). smooth is nonzero for an
 * antialiased point. */
static void fp_point(sgl_context *c, const sgl_vertex *a, int side, int size, GLfloat sz, int smooth) {
  fpstate s;
  GLfloat in[SGL_FP_INPUTS][4];
  int x0, y0, x, y, u;
  int sprite = c->a.enabled[SGL_POINT_SPRITE];
  if (!fp_setup(&s, c)) return;
  s.f.stipple = 0;
  fp_vertex_inputs(c, a, side, NULL, in);
  if (smooth || s.f.ms_cov) {
    aa_shape sh;
    fp_aa p;
    aa_disc(&sh, a->win[0], a->win[1], sz * 0.5f);
    sh.ms = s.f.ms_cov;
    s.f.aa = 1;
    memset(&p, 0, sizeof p);
    p.s = &s;
    p.in = in;
    p.z = a->win[2];
    p.w = a->win[3];
    aa_walk(&sh, s.f.x0, s.f.y0, s.f.x1, s.f.y1, fp_aa_row, &p);
    return;
  }
  x0 = (int)floorf(a->win[0] - (GLfloat)(size - 1) * 0.5f);
  y0 = (int)floorf(a->win[1] - (GLfloat)(size - 1) * 0.5f);
  for (y = y0; y < y0 + size; y++) {
    GLfloat ty = ((GLfloat)y + 0.5f - a->win[1]) / sz;
    ty = c->a.sprite_origin == GL_LOWER_LEFT ? 0.5f + ty : 0.5f - ty;
    for (x = x0; x < x0 + size; x++) {
      GLfloat sx = 0.5f + ((GLfloat)x + 0.5f - a->win[0]) / sz;
      if (sprite) {
        /* gl_PointCoord of GLSL. */
        in[SGL_FP_IN_PNTC][0] = sx;
        in[SGL_FP_IN_PNTC][1] = ty;
      }
      if (sprite)
        for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
          GLfloat *tc = in[SGL_FP_IN_TEX0 + u];
          if (!c->a.coord_replace[u]) continue;
          tc[0] = sx;
          tc[1] = ty;
          tc[2] = c->a.sprite_r_mode == GL_ZERO ? 0.0f : c->a.sprite_r_mode == GL_S ? sx : a->tex[u][2];
          tc[3] = 1.0f;
        }
      in[SGL_FP_IN_WPOS][0] = (GLfloat)x + 0.5f;
      in[SGL_FP_IN_WPOS][1] = (GLfloat)y + 0.5f;
      in[SGL_FP_IN_WPOS][2] = a->win[2];
      in[SGL_FP_IN_WPOS][3] = a->win[3];
      fp_fragment(&s, x, y, a->win[2], in, NULL);
    }
  }
}

/* The state of an antialiased triangle for tri_aa_row. */
typedef struct tri_aa {
  frag *f;
  const tri *t;
} tri_aa;

/* Draws the pixels of a row of an antialiased triangle (see aa_row_fn):
 * the spans of pixels with the same coverage. */
static void tri_aa_row(void *user, int y, int x, int n, const unsigned char *cov) {
  tri_aa *s = (tri_aa *)user;
  int i = 0;
  while (i < n) {
    int j = i + 1;
    while (j < n && cov[j] == cov[i]) j++;
    if (cov[i]) {
      s->f->cov = cov[i];
      (s->f->index_mode ? span_index : span)(s->f, s->t, y, x + i, x + j);
    }
    i = j;
  }
}

/* Gives the first pixel whose center is at or right of x (or above y). */
static inline int first_pixel(GLfloat x) { return (int)ceilf(x - 0.5f); }

/* Draws a triangle (see sgl.h). side picks the front or back color;
 * flat, when not NULL, is the color of flat shading; offset is nonzero
 * when the polygon offset applies. */
void sgl_raster_triangle(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b,
                         const sgl_vertex *d, int side, const GLfloat *flat, GLfloat offset) {
  frag f;
  tri t;
  const sgl_vertex *v[3], *tmp;
  GLfloat xy[4], det, inv_det, za, zb, zd;
  int ystart, yend, y;
  unsigned units;
  int flat_shade = flat != NULL; /* before a one-color triangle is made flat */
  int fill = 0;                  /* 1: a flat fill; 2: a flat fill by the back end */
  uint32_t value = 0;            /* the pixel value of a flat fill */
  if (c->fp) {
    fp_triangle(c, a, b, d, side, flat, offset);
    return;
  }
  if (c->be && c->be->triangle && !c->a.enabled[SGL_POLYGON_SMOOTH] &&
      sgl_be_triangle(c, a, b, d, side, flat, offset))
    return;
  setup_frag(&f, c);
  if (f.x0 >= f.x1 || f.y0 >= f.y1) return;
  /* Multisample replaces the antialiasing of GL_POLYGON_SMOOTH. */
  f.aa = c->a.enabled[SGL_POLYGON_SMOOTH] || f.ms_cov;
  units = sgl_texture_units(c);
  xy[0] = b->win[0] - a->win[0];
  xy[1] = b->win[1] - a->win[1];
  xy[2] = d->win[0] - a->win[0];
  xy[3] = d->win[1] - a->win[1];
  det = xy[0] * xy[3] - xy[2] * xy[1];
  if (det == 0.0f) return;
  inv_det = 1.0f / det;
  za = a->win[2] * (GLfloat)SGL_Z_MAX;
  zb = b->win[2] * (GLfloat)SGL_Z_MAX;
  zd = d->win[2] * (GLfloat)SGL_Z_MAX;
  make_plane(&t.z, xy, za, zb, zd, inv_det);
  if (f.ms_cov) ms_set_dz(&f, t.z.dx, t.z.dy);
  if (offset != 0.0f) {
    GLfloat m = fabsf(t.z.dx) > fabsf(t.z.dy) ? fabsf(t.z.dx) : fabsf(t.z.dy);
    GLfloat o = c->a.offset_factor * m +
                c->a.offset_units * (GLfloat)(1u << (31 - SGL_DEPTH_BITS + (SGL_DEPTH_BITS == 32 ? 8 : 0)));
    t.z.a0 += o;
  }
  t.ox = a->win[0];
  t.oy = a->win[1];
  t.smooth = flat == NULL;
  if (t.smooth && c->index_mode) {
    const GLfloat k = (GLfloat)(1 << INDEX_FRAC);
    make_plane(&t.r, xy, a->color[side][0] * k, b->color[side][0] * k, d->color[side][0] * k, inv_det);
    if (t.r.dx == 0 && t.r.dy == 0) {
      t.smooth = 0;
      flat = a->color[side];
    }
  } else if (t.smooth) {
    const GLfloat *ca = a->color[side], *cb = b->color[side], *cd = d->color[side];
    const GLfloat k = 255.0f * 65536.0f;
    make_plane(&t.r, xy, ca[0] * k, cb[0] * k, cd[0] * k, inv_det);
    make_plane(&t.g, xy, ca[1] * k, cb[1] * k, cd[1] * k, inv_det);
    make_plane(&t.b, xy, ca[2] * k, cb[2] * k, cd[2] * k, inv_det);
    make_plane(&t.al, xy, ca[3] * k, cb[3] * k, cd[3] * k, inv_det);
    /* A triangle of one color is drawn flat: it is faster. */
    if (t.r.dx == 0 && t.r.dy == 0 && t.g.dx == 0 && t.g.dy == 0 && t.b.dx == 0 && t.b.dy == 0 &&
        t.al.dx == 0 && t.al.dy == 0) {
      t.smooth = 0;
      flat = ca;
    }
  }
  if (!t.smooth && c->index_mode) {
    t.flat[0] = (int)(flat[0] + 0.5f);
  } else if (!t.smooth) {
    int i;
    for (i = 0; i < 4; i++) t.flat[i] = (int)(sgl_clamp01(flat[i]) * 255.0f + 0.5f);
  }
  if (f.fog) {
    const GLfloat k = 255.0f * 65536.0f;
    make_plane(&t.fog, xy, a->fog * k, b->fog * k, d->fog * k, inv_det);
  }
  t.sec = 0;
  if (c->sec_on && flat_shade) {
    int i;
    t.sec = 2;
    for (i = 0; i < 3; i++) t.flat_sec[i] = (int)(sgl_clamp01(c->flat_spec[i]) * 255.0f + 0.5f);
  } else if (c->sec_on) {
    const GLfloat *ca = a->spec[side], *cb = b->spec[side], *cd = d->spec[side];
    const GLfloat k = 255.0f * 65536.0f;
    t.sec = 1;
    make_plane(&t.sr, xy, ca[0] * k, cb[0] * k, cd[0] * k, inv_det);
    make_plane(&t.sg, xy, ca[1] * k, cb[1] * k, cd[1] * k, inv_det);
    make_plane(&t.sb, xy, ca[2] * k, cb[2] * k, cd[2] * k, inv_det);
  }
  t.persp = 0;
  t.three_d = 0;
  if (units) {
    /* The coordinates s / w, t / w and q / w are linear in the window. */
    GLfloat wa = a->win[3], wb = b->win[3], wd = d->win[3];
    sgl_texture *texs[SGL_MAX_TEXTURE_UNITS];
    int us[SGL_MAX_TEXTURE_UNITS], n = 0, u, k;
    int persp = fabsf(wa - wb) > 0.001f * fabsf(wa) || fabsf(wa - wd) > 0.001f * fabsf(wa);
    for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
      sgl_texture *tex;
      if (!(units & (1u << u))) continue;
      tex = sgl_unit_texture(c, u);
      if (!sgl_base_level(tex)) continue;
      if (a->tex[u][3] != b->tex[u][3] || a->tex[u][3] != d->tex[u][3]) persp = 1;
      texs[n] = tex;
      us[n++] = u;
    }
    t.persp = persp && n > 0 && c->a.hint_perspective != GL_FASTEST;
    for (k = 0; k < n; k++) {
      const GLfloat *ta = a->tex[us[k]], *tb = b->tex[us[k]], *td = d->tex[us[k]];
      sgl_texture *tex = texs[k];
      GLfloat rho, dsdx, dsdy, dtdx, dtdy, drdx, drdy, qc, ads = 0.0f, adt = 0.0f;
      int aniso = 1;
      if (t.persp) {
        make_plane(&t.s[k], xy, ta[0] * wa, tb[0] * wb, td[0] * wd, inv_det);
        make_plane(&t.t[k], xy, ta[1] * wa, tb[1] * wb, td[1] * wd, inv_det);
        make_plane(&t.q[k], xy, ta[3] * wa, tb[3] * wb, td[3] * wd, inv_det);
        make_plane(&t.p[k], xy, ta[2] * wa, tb[2] * wb, td[2] * wd, inv_det);
        /* The rate of change at the middle of the triangle, for the
         * level of the mipmap. */
        qc = (ta[3] * wa + tb[3] * wb + td[3] * wd) / 3.0f;
        if (qc == 0.0f) qc = 1.0f;
        dsdx = t.s[k].dx / qc;
        dsdy = t.s[k].dy / qc;
        dtdx = t.t[k].dx / qc;
        dtdy = t.t[k].dy / qc;
        drdx = t.p[k].dx / qc;
        drdy = t.p[k].dy / qc;
      } else {
        GLfloat qa = ta[3] != 0.0f ? 1.0f / ta[3] : 1.0f;
        make_plane(&t.s[k], xy, ta[0] * qa, tb[0] * qa, td[0] * qa, inv_det);
        make_plane(&t.t[k], xy, ta[1] * qa, tb[1] * qa, td[1] * qa, inv_det);
        make_plane(&t.p[k], xy, ta[2] * qa, tb[2] * qa, td[2] * qa, inv_det);
        dsdx = t.s[k].dx;
        dsdy = t.s[k].dy;
        dtdx = t.t[k].dx;
        dtdy = t.t[k].dy;
        drdx = t.p[k].dx;
        drdy = t.p[k].dy;
      }
      {
        const sgl_level *bl = sgl_base_level(tex);
        /* The coordinates of a rectangle texture are in texels. */
        int rect = tex->target == GL_TEXTURE_RECTANGLE_ARB;
        GLfloat w = rect ? 1.0f : (GLfloat)bl->width, h = rect ? 1.0f : (GLfloat)bl->height;
        GLfloat rx = dsdx * dsdx * w * w + dtdx * dtdx * h * h;
        GLfloat ry = dsdy * dsdy * w * w + dtdy * dtdy * h * h;
        if (tex->target == GL_TEXTURE_3D) {
          GLfloat d = (GLfloat)bl->depth;
          rx += drdx * drdx * d * d;
          ry += drdy * drdy * d * d;
        } else if (tex->target == GL_TEXTURE_CUBE_MAP) {
          /* A direction of length 1 crosses a face of w texels in a
           * change of 2: approximately w / 2 texels for each unit. */
          GLfloat q = w * w * 0.25f;
          rx = (dsdx * dsdx + dtdx * dtdx + drdx * drdx) * q;
          ry = (dsdy * dsdy + dtdy * dtdy + drdy * drdy) * q;
        }
        rho = sqrtf(rx > ry ? rx : ry);
        /* The anisotropic filter: the level is for the short axis of
         * the footprint, and n samples cover the long axis. */
        if (tex->max_anisotropy > 1.0f && rho > 1.0f &&
            (tex->target == GL_TEXTURE_2D || tex->target == GL_TEXTURE_1D)) {
          GLfloat pmin = sqrtf(rx > ry ? ry : rx), ratio = pmin > 0.0f ? rho / pmin : tex->max_anisotropy;
          if (ratio > tex->max_anisotropy) ratio = tex->max_anisotropy;
          aniso = (int)ceilf(ratio - 0.01f);
          if (aniso > SGL_MAX_ANISOTROPY) aniso = SGL_MAX_ANISOTROPY;
          if (aniso > 1) {
            rho /= (GLfloat)aniso;
            if (rx > ry) {
              ads = dsdx;
              adt = dtdx;
            } else {
              ads = dsdy;
              adt = dtdy;
            }
          }
        }
      }
      setup_texture(&f, k, us[k], tex, rho);
      if (aniso > 1 && f.tu[k].kind == FETCH_PLAIN) {
        tunit *x = &f.tu[k];
        x->kind = FETCH_ANISO;
        x->aniso = aniso;
        x->ads = (int32_t)(ads * (GLfloat)x->tw * 65536.0f / (GLfloat)aniso);
        x->adt = x->one_d ? 0 : (int32_t)(adt * (GLfloat)x->th * 65536.0f / (GLfloat)aniso);
      }
      set_scales(&t.sscale[k], &t.tscale[k], &t.pscale[k], &f.tu[k]);
      if (f.tu[k].three_d || f.tu[k].cube || f.tu[k].cmp) t.three_d = 1;
    }
    f.ntex = n;
    finish_textures(&f);
  }
  /* The planes in fixed point, for the spans, from the pixel nearest
   * to vertex a. */
  {
    int x0 = (int)floorf(t.ox), y0 = (int)floorf(t.oy);
    GLfloat ex = (GLfloat)x0 + 0.5f - t.ox, ey = (GLfloat)y0 + 0.5f - t.oy;
    make_fplane(&t.fz, &t.z, x0, y0, ex, ey, 1.0f);
    if (t.smooth) {
      make_fplane(&t.fr, &t.r, x0, y0, ex, ey, 1.0f);
      if (!c->index_mode) {
        make_fplane(&t.fg, &t.g, x0, y0, ex, ey, 1.0f);
        make_fplane(&t.fb, &t.b, x0, y0, ex, ey, 1.0f);
        make_fplane(&t.fal, &t.al, x0, y0, ex, ey, 1.0f);
      }
    }
    if (f.fog) make_fplane(&t.ffog, &t.fog, x0, y0, ex, ey, 1.0f);
    if (t.sec == 1) {
      make_fplane(&t.fsr, &t.sr, x0, y0, ex, ey, 1.0f);
      make_fplane(&t.fsg, &t.sg, x0, y0, ex, ey, 1.0f);
      make_fplane(&t.fsb, &t.sb, x0, y0, ex, ey, 1.0f);
    }
    if (!t.persp) {
      int k;
      for (k = 0; k < f.ntex; k++) {
        make_fplane(&t.fs[k], &t.s[k], x0, y0, ex, ey, t.sscale[k]);
        make_fplane(&t.ft[k], &t.t[k], x0, y0, ex, ey, t.tscale[k]);
        if (t.three_d) make_fplane(&t.fp[k], &t.p[k], x0, y0, ex, ey, t.pscale[k]);
      }
    }
  }
  /* A triangle of one color with no test and no operation on the
   * fragments is a fill of each span with one value. */
  if (!f.aa && !t.smooth && !f.ntex && !f.depth_test && !f.stencil && !f.blend && !f.alpha_test && !f.fog &&
      !f.masked && f.write_color && !f.stipple && !f.logic && !f.srgb && !f.mrt && !f.ms &&
      (!f.index_mode || f.imask == f.index_max)) {
    if (f.index_mode) {
      value = (uint32_t)(t.flat[0] < 0 ? 0 : t.flat[0]) & f.index_max;
    } else {
      int k, rgb[3];
      for (k = 0; k < 3; k++) rgb[k] = t.sec == 2 ? add255(t.flat[k], t.flat_sec[k]) : t.flat[k];
      value = ((uint32_t)t.flat[3] << 24) | ((uint32_t)rgb[0] << 16) | ((uint32_t)rgb[1] << 8) |
              (uint32_t)rgb[2];
    }
    fill = t.sec == 1 && !f.index_mode ? 0 : 1;
    if (fill && c->be && c->be->fill_span) fill = 2;
  }
  /* The spans of the back end can run while softgl works: wait only for
   * the work of the hardware. */
  if (fill == 2 ? (c->be_pending & SGL_BE_HARDWARE) != 0 : c->be_pending != 0) sgl_be_finish_work(c);
  if (fill == 2) c->be_pending |= SGL_BE_ASYNC;
  if (f.aa) {
    aa_shape sh;
    tri_aa ta;
    sh.disc = 0;
    sh.ms = f.ms_cov;
    sh.n = 3;
    memcpy(sh.p[0], a->win, sizeof sh.p[0]);
    memcpy(sh.p[1], b->win, sizeof sh.p[1]);
    memcpy(sh.p[2], d->win, sizeof sh.p[2]);
    aa_ccw(&sh);
    ta.f = &f;
    ta.t = &t;
    aa_walk(&sh, f.x0, f.y0, f.x1, f.y1, tri_aa_row, &ta);
    return;
  }
  /* Sort by y, bottom first. */
  v[0] = a;
  v[1] = b;
  v[2] = d;
  if (v[1]->win[1] < v[0]->win[1]) tmp = v[0], v[0] = v[1], v[1] = tmp;
  if (v[2]->win[1] < v[1]->win[1]) tmp = v[1], v[1] = v[2], v[2] = tmp;
  if (v[1]->win[1] < v[0]->win[1]) tmp = v[0], v[0] = v[1], v[1] = tmp;
  ystart = first_pixel(v[0]->win[1]);
  yend = first_pixel(v[2]->win[1]);
  if (ystart < f.y0) ystart = f.y0;
  if (yend > f.y1) yend = f.y1;
  if (ystart >= yend) return;
  {
    /* The long edge from v[0] to v[2], and the short edges. */
    GLfloat x0 = v[0]->win[0], y0 = v[0]->win[1];
    GLfloat x1 = v[1]->win[0], y1 = v[1]->win[1];
    GLfloat x2 = v[2]->win[0], y2 = v[2]->win[1];
    GLfloat dlong = (x2 - x0) / (y2 - y0);
    GLfloat dtop = y2 - y1 != 0.0f ? (x2 - x1) / (y2 - y1) : 0.0f;
    GLfloat dbot = y1 - y0 != 0.0f ? (x1 - x0) / (y1 - y0) : 0.0f;
    /* The long edge is on the left when v[1] is right of it. */
    int long_left = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0) > 0.0f;
    /* Step the edges in 16.16 from the center of the first row. */
    for (y = ystart; y < yend;) {
      GLfloat yc = (GLfloat)y + 0.5f;
      int seg_end = yc < y1 ? first_pixel(y1) : yend;
      GLfloat xs_short, ds_short;
      int32_t xl, xr, dxl, dxr;
      if (seg_end > yend) seg_end = yend;
      if (yc < y1) {
        xs_short = x0 + (yc - y0) * dbot;
        ds_short = dbot;
      } else {
        xs_short = x1 + (yc - y1) * dtop;
        ds_short = dtop;
      }
      {
        GLfloat xlong = x0 + (yc - y0) * dlong;
        if (long_left) {
          xl = fix(xlong * 65536.0f);
          dxl = fix(dlong * 65536.0f);
          xr = fix(xs_short * 65536.0f);
          dxr = fix(ds_short * 65536.0f);
        } else {
          xl = fix(xs_short * 65536.0f);
          dxl = fix(ds_short * 65536.0f);
          xr = fix(xlong * 65536.0f);
          dxr = fix(dlong * 65536.0f);
        }
      }
      for (; y < seg_end; y++) {
        int xs = (xl - 0x8000 + 0xFFFF) >> 16, xe = (xr - 0x8000 + 0xFFFF) >> 16;
        if (xs < f.x0) xs = f.x0;
        if (xe > f.x1) xe = f.x1;
        if (xs < xe && fill) {
          uint32_t *p = c->color + SGL_MUL16(c->height - 1 - y, c->rowpixels) + xs;
          int n = xe - xs;
          if (f.count) *f.count += (GLuint)n;
          if (fill == 2)
            c->be->fill_span(c->be_user, p, n, value);
          else
            while (n--) *p++ = value;
        } else if (xs < xe) {
          (f.index_mode ? span_index : span)(&f, &t, y, xs, xe);
        }
        xl += dxl;
        xr += dxr;
      }
    }
  }
}

/* Writes one fragment with fixed attributes: for points, lines and
 * pixel rectangles. tex, when not NULL, has the texture coordinates
 * (s, t, q, r) of each texture of f. */
static void plot(const frag *f, const tri *t, int x, int y, uint32_t z, const int rgba_in[4],
                 int fogf, const GLfloat (*tex)[4]) {
  sgl_context *c = f->c;
  long row;
  size_t di;
  int rgba[4], k;
  if (x < f->x0 || x >= f->x1 || y < f->y0 || y >= f->y1) return;
  row = (long)(c->height - 1 - y);
  di = (size_t)row * (size_t)c->width + (size_t)x;
  if (!f->late_z && !test_z(f, di, z)) return;
  if (f->index_mode) {
    if (f->write_color) finish_index(f, c->color + row * c->rowpixels + x, rgba_in[0], fogf);
    return;
  }
  rgba[0] = rgba_in[0];
  rgba[1] = rgba_in[1];
  rgba[2] = rgba_in[2];
  rgba[3] = rgba_in[3];
  if (tex && f->ntex) {
    uint32_t tx[SGL_MAX_TEXTURE_UNITS] = {0};
    for (k = 0; k < f->ntex; k++) {
      GLfloat q = tex[k][2] != 0.0f ? 1.0f / tex[k][2] : 1.0f;
      tx[k] = fetch(&f->tu[k], fix(tex[k][0] * q * t->sscale[k]), fix(tex[k][1] * q * t->tscale[k]),
                    fix(tex[k][3] * q * t->pscale[k]));
    }
    if (f->combine)
      env_all(f, tx, rgba);
    else
      for (k = 0; k < f->ntex; k++) texenv(&f->tu[k], tx[k], rgba);
  }
  if (t && t->sec) {
    rgba[0] = add255(rgba[0], t->flat_sec[0]);
    rgba[1] = add255(rgba[1], t->flat_sec[1]);
    rgba[2] = add255(rgba[2], t->flat_sec[2]);
  }
  apply_cov(f, rgba);
  if (f->alpha_test && !compare(f->afunc, (uint32_t)rgba[3], (uint32_t)f->aref)) return;
  if (f->ms) {
    ms_frag(f, row, x, di, z, rgba, fogf);
    return;
  }
  if (f->late_z && !test_z(f, di, z)) return;
  if (f->write_color) write_rgba(f, c->color + row * c->rowpixels + x, row, x, rgba, fogf);
}

/* Fills the texture state of a point or a line from the context: the
 * units that are on, at level 0 of their textures. */
static void setup_simple_texture(frag *f, tri *t) {
  sgl_context *c = f->c;
  unsigned units = sgl_texture_units(c);
  int u;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    sgl_texture *tex;
    int k = f->ntex;
    if (!(units & (1u << u))) continue;
    tex = sgl_unit_texture(c, u);
    if (!sgl_base_level(tex)) continue;
    setup_texture(f, k, u, tex, 1.0f);
    set_scales(&t->sscale[k], &t->tscale[k], &t->pscale[k], &f->tu[k]);
    f->ntex = k + 1;
  }
  finish_textures(f);
}

/* Gives a color 0 to 1 as an integer 0 to 255. */
static inline int byte(GLfloat v) { return (int)(sgl_clamp01(v) * 255.0f + 0.5f); }

/* The state of a line for line_at and line_aa_row. */
typedef struct line_state {
  sgl_context *c;
  frag *f;
  tri *t;
  const sgl_vertex *a, *b;
  int side;
  const GLfloat *flat;
  int stipple;
  GLfloat ux, uy, len;          /* the direction (length 1) and the length */
} line_state;

/* Gives the color (rgba), the fog factor (fogf) and the texture
 * coordinates (tc) of line l at u (0 at a, 1 at b). It also sets the
 * secondary color of the tri of l. */
static void line_at(const line_state *l, GLfloat u, int rgba[4], int *fogf, GLfloat (*tc)[4]) {
  sgl_context *c = l->c;
  const sgl_vertex *a = l->a, *b = l->b;
  const GLfloat *flat = l->flat;
  int side = l->side, k;
  if (c->index_mode) {
    const GLfloat *ca = a->color[side], *cb = b->color[side];
    rgba[0] = (int)((flat ? flat[0] : ca[0] + (cb[0] - ca[0]) * u) + 0.5f);
  } else if (flat) {
    rgba[0] = byte(flat[0]);
    rgba[1] = byte(flat[1]);
    rgba[2] = byte(flat[2]);
    rgba[3] = byte(flat[3]);
  } else {
    const GLfloat *ca = a->color[side], *cb = b->color[side];
    rgba[0] = byte(ca[0] + (cb[0] - ca[0]) * u);
    rgba[1] = byte(ca[1] + (cb[1] - ca[1]) * u);
    rgba[2] = byte(ca[2] + (cb[2] - ca[2]) * u);
    rgba[3] = byte(ca[3] + (cb[3] - ca[3]) * u);
  }
  *fogf = byte(a->fog + (b->fog - a->fog) * u);
  if (l->t->sec)
    for (k = 0; k < 3; k++)
      l->t->flat_sec[k] =
          byte(flat ? c->flat_spec[k] : a->spec[side][k] + (b->spec[side][k] - a->spec[side][k]) * u);
  for (k = 0; k < l->f->ntex; k++) {
    const GLfloat *ta = a->tex[l->f->unit[k]], *tb = b->tex[l->f->unit[k]];
    tc[k][0] = ta[0] + (tb[0] - ta[0]) * u;
    tc[k][1] = ta[1] + (tb[1] - ta[1]) * u;
    tc[k][2] = ta[3] + (tb[3] - ta[3]) * u;
    tc[k][3] = ta[2] + (tb[2] - ta[2]) * u;
  }
}

/* Gives the parameter u (0 to 1) of the point of line l nearest to the
 * center of pixel x, y. Gives -1 when the line stipple removes the
 * pixel: the stipple counts the pixels along the line. */
static GLfloat line_param(const line_state *l, int x, int y) {
  sgl_context *c = l->c;
  GLfloat d = ((GLfloat)x + 0.5f - l->a->win[0]) * l->ux + ((GLfloat)y + 0.5f - l->a->win[1]) * l->uy;
  if (d < 0.0f) d = 0.0f;
  if (d > l->len) d = l->len;
  if (l->stipple) {
    int bit = ((int)d / c->a.line_repeat) & 15;
    if (!((c->a.line_pattern >> bit) & 1)) return -1.0f;
  }
  return d / l->len;
}

/* Draws the pixels of a row of an antialiased line (see aa_row_fn). */
static void line_aa_row(void *user, int y, int x, int n, const unsigned char *cov) {
  line_state *l = (line_state *)user;
  int i, rgba[4], fogf;
  GLfloat tc[SGL_MAX_TEXTURE_UNITS][4];
  for (i = 0; i < n; i++) {
    GLfloat u, z;
    if (!cov[i]) continue;
    u = line_param(l, x + i, y);
    if (u < 0.0f) continue;
    z = l->a->win[2] + (l->b->win[2] - l->a->win[2]) * u;
    line_at(l, u, rgba, &fogf, tc);
    l->f->cov = cov[i];
    plot(l->f, l->t, x + i, y, (uint32_t)fix(sgl_clamp01(z) * (GLfloat)SGL_Z_MAX), rgba, fogf,
         (const GLfloat(*)[4])tc);
  }
}

/* Draws a line (see sgl.h). */
void sgl_raster_line(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, int side,
                     const GLfloat *flat, GLfloat offset) {
  frag f;
  tri t;
  line_state l;
  GLfloat dx = b->win[0] - a->win[0], dy = b->win[1] - a->win[1];
  GLfloat len = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
  int steps, i, w, k, xmajor = fabsf(dx) >= fabsf(dy);
  int smooth = c->a.enabled[SGL_LINE_SMOOTH];
  (void)offset;
  if (c->fp) {
    fp_line(c, a, b, side, flat);
    return;
  }
  if (!smooth && c->be && c->be->line && sgl_be_line(c, a, b, side, flat)) return;
  sgl_be_wait(c);
  setup_frag(&f, c);
  if (f.x0 >= f.x1 || f.y0 >= f.y1) return;
  setup_simple_texture(&f, &t);
  t.sec = c->sec_on ? 2 : 0;
  l.c = c;
  l.f = &f;
  l.t = &t;
  l.a = a;
  l.b = b;
  l.side = side;
  l.flat = flat;
  l.stipple = c->a.enabled[SGL_LINE_STIPPLE];
  if (smooth || f.ms_cov) {
    /* Antialiasing: a rectangle of the width of the line (not rounded)
     * on the segment, with no extension at the ends. Multisample
     * covers the samples of the same rectangle. */
    aa_shape sh;
    if (!aa_rect(&sh, a->win, b->win, c->a.line_width)) return;
    sh.ms = f.ms_cov;
    l.len = sqrtf(dx * dx + dy * dy);
    l.ux = dx / l.len;
    l.uy = dy / l.len;
    f.aa = 1;
    aa_walk(&sh, f.x0, f.y0, f.x1, f.y1, line_aa_row, &l);
    return;
  }
  steps = (int)(len + 0.5f);
  if (steps < 1) steps = 1;
  w = (int)(c->a.line_width + 0.5f);
  if (w < 1) w = 1;
  for (i = 0; i < steps; i++) {
    GLfloat u = ((GLfloat)i + 0.5f) / (GLfloat)steps;
    GLfloat x = a->win[0] + dx * u, y = a->win[1] + dy * u;
    GLfloat z = a->win[2] + (b->win[2] - a->win[2]) * u;
    int rgba[4], fogf;
    GLfloat tc[SGL_MAX_TEXTURE_UNITS][4];
    if (l.stipple) {
      int bit = (i / c->a.line_repeat) & 15;
      if (!((c->a.line_pattern >> bit) & 1)) continue;
    }
    line_at(&l, u, rgba, &fogf, tc);
    for (k = 0; k < w; k++) {
      int o = k - (w - 1) / 2;
      int px = (int)floorf(x) + (xmajor ? 0 : o), py = (int)floorf(y) + (xmajor ? o : 0);
      plot(&f, &t, px, py, (uint32_t)fix(sgl_clamp01(z) * (GLfloat)SGL_Z_MAX), rgba, fogf,
           (const GLfloat(*)[4])tc);
    }
  }
}

/* The state of an antialiased point for point_aa_row. */
typedef struct point_aa {
  frag *f;
  const tri *t;
  uint32_t z;
  const int *rgba;
  int fogf;
  const GLfloat (*tc)[4];
} point_aa;

/* Draws the pixels of a row of an antialiased point (see aa_row_fn). */
static void point_aa_row(void *user, int y, int x, int n, const unsigned char *cov) {
  point_aa *p = (point_aa *)user;
  int i;
  for (i = 0; i < n; i++) {
    if (!cov[i]) continue;
    p->f->cov = cov[i];
    plot(p->f, p->t, x + i, y, p->z, p->rgba, p->fogf, p->tc);
  }
}

/* Draws a point (see sgl.h). */
void sgl_raster_point(sgl_context *c, const sgl_vertex *a, int side, GLfloat offset) {
  frag f;
  tri t;
  int size, x0, y0, x, y, k, rgba[4];
  GLfloat sz = (c->vp && c->a.enabled[SGL_VERTEX_PROGRAM_POINT_SIZE]) || (!c->vp && c->c.psize.enabled)
                   ? a->psize
                   : c->a.point_size;
  GLfloat tc[SGL_MAX_TEXTURE_UNITS][4];
  uint32_t z = (uint32_t)fix(sgl_clamp01(a->win[2]) * (GLfloat)SGL_Z_MAX);
  int sprite = c->a.enabled[SGL_POINT_SPRITE], replace = 0;
  /* With point sprites, the point is a square: no antialiasing. */
  int smooth = c->a.enabled[SGL_POINT_SMOOTH] && !sprite;
  (void)offset;
  if (sprite)
    for (k = 0; k < SGL_MAX_TEXTURE_UNITS; k++) replace |= c->a.coord_replace[k];
  /* A back end does not make the point sprite coordinates. */
  if (!replace && !smooth && !c->fp && c->be && c->be->point && sgl_be_point(c, a, side)) return;
  sgl_be_wait(c);
  setup_frag(&f, c);
  if (f.x0 >= f.x1 || f.y0 >= f.y1) return;
  setup_simple_texture(&f, &t);
  t.sec = c->sec_on ? 2 : 0;
  if (t.sec) {
    t.flat_sec[0] = byte(a->spec[side][0]);
    t.flat_sec[1] = byte(a->spec[side][1]);
    t.flat_sec[2] = byte(a->spec[side][2]);
  }
  if (c->point_atten) {
    /* OpenGL 1.4: the size changes by sqrt(1 / (a + b d + c d^2)) for
     * the distance d from the eye. */
    const GLfloat *k3 = c->a.point_atten;
    GLfloat d = sqrtf(a->eye[0] * a->eye[0] + a->eye[1] * a->eye[1] + a->eye[2] * a->eye[2]);
    GLfloat q = k3[0] + k3[1] * d + k3[2] * d * d;
    sz = q > 0.0f ? sz / sqrtf(q) : SGL_MAX_POINT_SIZE;
  }
  if (sz < c->a.point_min) sz = c->a.point_min;
  if (sz > c->a.point_max) sz = c->a.point_max;
  if (sz > SGL_MAX_POINT_SIZE) sz = SGL_MAX_POINT_SIZE;
  size = (int)(sz + 0.5f);
  if (size < 1) size = 1;
  if (c->fp) {
    fp_point(c, a, side, size, sz, smooth);
    return;
  }
  x0 = (int)floorf(a->win[0] - (GLfloat)(size - 1) * 0.5f);
  y0 = (int)floorf(a->win[1] - (GLfloat)(size - 1) * 0.5f);
  rgba[0] = byte(a->color[side][0]);
  rgba[1] = byte(a->color[side][1]);
  rgba[2] = byte(a->color[side][2]);
  rgba[3] = byte(a->color[side][3]);
  if (c->index_mode) rgba[0] = (int)(a->color[side][0] + 0.5f);
  for (k = 0; k < f.ntex; k++) {
    tc[k][0] = a->tex[f.unit[k]][0];
    tc[k][1] = a->tex[f.unit[k]][1];
    tc[k][2] = a->tex[f.unit[k]][3];
    tc[k][3] = a->tex[f.unit[k]][2];
  }
  if (smooth || f.ms_cov) {
    /* Antialiasing: a disc of diameter sz (not rounded). Multisample
     * covers the samples of the same disc. */
    aa_shape sh;
    point_aa p;
    aa_disc(&sh, a->win[0], a->win[1], sz * 0.5f);
    sh.ms = f.ms_cov;
    f.aa = 1;
    p.f = &f;
    p.t = &t;
    p.z = z;
    p.rgba = rgba;
    p.fogf = byte(a->fog);
    p.tc = (const GLfloat(*)[4])tc;
    aa_walk(&sh, f.x0, f.y0, f.x1, f.y1, point_aa_row, &p);
    return;
  }
  if (!replace) {
    for (y = y0; y < y0 + size; y++)
      for (x = x0; x < x0 + size; x++) plot(&f, &t, x, y, z, rgba, byte(a->fog), tc);
    return;
  }
  /* GL_ARB_point_sprite: s goes from 0 to 1 from left to right and t
   * from 0 to 1 from top to bottom (or from bottom to top with
   * GL_LOWER_LEFT), at the centers of the pixels. r is 0 and q is 1. */
  for (y = y0; y < y0 + size; y++) {
    GLfloat ty = ((GLfloat)y + 0.5f - a->win[1]) / sz;
    ty = c->a.sprite_origin == GL_LOWER_LEFT ? 0.5f + ty : 0.5f - ty;
    for (x = x0; x < x0 + size; x++) {
      GLfloat sx = 0.5f + ((GLfloat)x + 0.5f - a->win[0]) / sz;
      for (k = 0; k < f.ntex; k++) {
        if (!c->a.coord_replace[f.unit[k]]) continue;
        tc[k][0] = sx;
        tc[k][1] = ty;
        tc[k][2] = 1.0f;
        if (c->a.sprite_r_mode == GL_ZERO)
          tc[k][3] = 0.0f;
        else if (c->a.sprite_r_mode == GL_S)
          tc[k][3] = sx;
      }
      plot(&f, &t, x, y, z, rgba, byte(a->fog), tc);
    }
  }
}

/* Writes one fragment of a pixel rectangle (glDrawPixels, glBitmap) at
 * window position x, y with window z z (0 to SGL_Z_MAX) and color rgba
 * (0 to 1). */
void sgl_write_fragment(sgl_context *c, int x, int y, uint32_t z, const GLfloat rgba[4]) {
  frag f;
  int v[4];
  if (c->fp) {
    fp_pixel(c, x, y, z, rgba);
    return;
  }
  sgl_be_wait(c);
  setup_frag(&f, c);
  v[0] = byte(rgba[0]);
  v[1] = byte(rgba[1]);
  v[2] = byte(rgba[2]);
  v[3] = byte(rgba[3]);
  if (c->index_mode) v[0] = (int)(rgba[0] + 0.5f);
  plot(&f, NULL, x, y, z, v, 255, NULL);
}

/* Narrows [x0, x1) x [y0, y1) to the pixels that can change: the buffer
 * and the scissor box. */
void sgl_clip_rect(sgl_context *c, int *x0, int *y0, int *x1, int *y1) {
  frag f;
  setup_frag(&f, c);
  if (*x0 < f.x0) *x0 = f.x0;
  if (*y0 < f.y0) *y0 = f.y0;
  if (*x1 > f.x1) *x1 = f.x1;
  if (*y1 > f.y1) *y1 = f.y1;
}
