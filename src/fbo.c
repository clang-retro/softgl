/* fbo.c - the framebuffer objects of the software OpenGL
 * (GL_EXT_framebuffer_object): renderbuffers, framebuffers, their
 * attachments and the change between the window and a framebuffer.
 *
 * The rasterizer draws into the buffers of the context: c->color,
 * c->depth and c->stencil. While a framebuffer object is bound, these
 * point into its attachments, and c->win keeps the buffers of the
 * window.
 *
 * - A color texture is drawn directly. Its rows go from the bottom up,
 *   and those of the window go from the top down, so c->color points
 *   to the last row of the texture and c->rowpixels is negative.
 * - A depth texture keeps depths of 30 bits from the bottom up. The
 *   framebuffer has its own depth buffer for it. softgl copies the
 *   texture into that buffer when the framebuffer becomes current, and
 *   back into the texture when it stops being current or when the
 *   attachments change.
 * - Renderbuffers have the layout of the window buffers.
 *
 * Renderbuffers are shared objects. Framebuffers are objects of one
 * context. There are SGL_MAX_DRAW_BUFFERS color attachments. Draw
 * buffer 0 is c->color, and the other draw buffers are c->mrt_color.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

/* The attachment points of a framebuffer: the color attachments, then
 * the depth and the stencil. */
enum { ATT_COLOR, ATT_DEPTH = ATT_COLOR + SGL_MAX_DRAW_BUFFERS, ATT_STENCIL, ATT_COUNT };

/* Gives the attachment index of the color buffer mode
 * (GL_COLOR_ATTACHMENTi_EXT), or -1 for another value. */
static int color_index(GLenum mode) {
  return mode >= GL_COLOR_ATTACHMENT0_EXT && mode < GL_COLOR_ATTACHMENT0_EXT + SGL_MAX_DRAW_BUFFERS
             ? ATT_COLOR + (int)(mode - GL_COLOR_ATTACHMENT0_EXT)
             : -1;
}

/* A renderbuffer. The name table and each attachment hold a reference. */
struct sgl_renderbuffer {
  GLuint name;
  int refs;
  GLenum internal;           /* the internal format that was asked for */
  GLenum base;               /* GL_RGBA, GL_DEPTH_COMPONENT, GL_STENCIL_INDEX or GL_DEPTH_STENCIL */
  int width, height;
  uint32_t *color;           /* the buffer of the base format, top row first */
  /* OpenGL 3.0: a float or integer format, and its values (4 words for
   * each pixel, as color), or NULL. color then has the 8-bit values. */
  const sgl_wide_format *wf;
  uint32_t *wide;
  sgl_depth_t *depth;
  uint8_t *stencil;
  /* GL_EXT_framebuffer_multisample: 0, or SGL_MS_SAMPLES. With samples,
   * depth and stencil have a plane of width x height values for each
   * sample, ms_color has the colors of the samples in the same layout,
   * and color has their average (as for the window). */
  int samples;
  uint32_t *ms_color;
  struct sgl_renderbuffer *next;
};

/* An attachment: a level of a texture or a renderbuffer. */
typedef struct sgl_attach {
  GLenum type;               /* GL_NONE, GL_TEXTURE or GL_RENDERBUFFER_EXT */
  sgl_texture *tex;
  GLenum textarget;          /* the target of the image, such as a cube map face */
  int level, zoffset;
  sgl_renderbuffer *rb;
  unsigned long serial;      /* the serial of the texture when it was used */
} sgl_attach;

/* A framebuffer object. */
struct sgl_framebuffer {
  GLuint name;
  sgl_attach att[ATT_COUNT];
  GLenum draw_buffers[SGL_MAX_DRAW_BUFFERS], read_buffer;
  sgl_depth_t *tdepth;       /* the depth buffer of a depth texture */
  size_t tdepth_size;
  int tdepth_loaded;         /* tdepth has the depths of the texture */
  /* The stencil buffer of a depth-stencil texture (OpenGL 3.0). */
  uint8_t *tstencil;
  size_t tstencil_size;
  int tstencil_loaded;
  struct sgl_framebuffer *next;
};

/* Gives the current context, or NULL (with GL_INVALID_OPERATION) between
 * glBegin and glEnd. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* ---- Renderbuffers ---- */

/* Finds the renderbuffer of name in the shared objects, or NULL. */
static sgl_renderbuffer *find_rb(sgl_shared *s, GLuint name) {
  sgl_renderbuffer *r;
  for (r = s->renderbuffers[name & 63]; r; r = r->next)
    if (r->name == name) return r;
  return NULL;
}

/* Lets go of a reference to renderbuffer r, and frees it after the last. */
static void release_rb(sgl_renderbuffer *r) {
  if (!r || --r->refs > 0) return;
  free(r->color);
  free(r->wide);
  free(r->depth);
  free(r->stencil);
  free(r->ms_color);
  free(r);
}

/* Frees the renderbuffer table of a set of shared objects. */
void sgl_renderbuffer_free_all(sgl_shared *s) {
  int i;
  for (i = 0; i < 64; i++) {
    sgl_renderbuffer *r = s->renderbuffers[i];
    while (r) {
      sgl_renderbuffer *n = r->next;
      release_rb(r);
      r = n;
    }
    s->renderbuffers[i] = NULL;
  }
}

/* Gives the renderbuffer of name, made when it is not there yet. Gives
 * NULL when there is no memory. */
static sgl_renderbuffer *get_rb(sgl_shared *s, GLuint name) {
  sgl_renderbuffer *r = find_rb(s, name);
  if (r) return r;
  r = (sgl_renderbuffer *)calloc(1, sizeof *r);
  if (!r) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  r->name = name;
  r->refs = 1;
  r->internal = GL_RGBA;
  r->next = s->renderbuffers[name & 63];
  s->renderbuffers[name & 63] = r;
  return r;
}

/* glGenRenderbuffersEXT: gives n names that are not in use. */
void APIENTRY sgl_GenRenderbuffersEXT(GLsizei n, GLuint *names) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    GLuint name = ++c->shared->next_renderbuffer;
    while (name == 0 || find_rb(c->shared, name)) name = ++c->shared->next_renderbuffer;
    names[i] = name;
  }
}

/* glIsRenderbufferEXT: tells if name is a renderbuffer. */
GLboolean APIENTRY sgl_IsRenderbufferEXT(GLuint name) {
  return name && find_rb(sgl_ctx->shared, name) ? GL_TRUE : GL_FALSE;
}

/* glBindRenderbufferEXT: binds a renderbuffer, made at the first bind. */
void APIENTRY sgl_BindRenderbufferEXT(GLenum target, GLuint name) {
  sgl_context *c = outside();
  sgl_renderbuffer *r = NULL;
  if (!c) return;
  if (target != GL_RENDERBUFFER_EXT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (name) {
    r = get_rb(c->shared, name);
    if (!r) return;
  }
  c->rbo = r;
}

/* Clears the attachments of framebuffer f that are renderbuffer r.
 * Gives 1 when one was cleared. */
static int detach_rb(sgl_framebuffer *f, const sgl_renderbuffer *r) {
  int i, any = 0;
  for (i = 0; i < ATT_COUNT; i++)
    if (f->att[i].type == GL_RENDERBUFFER_EXT && f->att[i].rb == r) {
      release_rb(f->att[i].rb);
      memset(&f->att[i], 0, sizeof f->att[i]);
      any = 1;
    }
  return any;
}

/* glDeleteRenderbuffersEXT: deletes n renderbuffers. A renderbuffer of
 * the bound framebuffer is detached from it first. */
void APIENTRY sgl_DeleteRenderbuffersEXT(GLsizei n, const GLuint *names) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    sgl_renderbuffer **pp, *r;
    if (names[i] == 0) continue;
    for (pp = &c->shared->renderbuffers[names[i] & 63]; *pp && (*pp)->name != names[i]; pp = &(*pp)->next) {
    }
    r = *pp;
    if (!r) continue;
    *pp = r->next;
    r->next = NULL;
    if (c->rbo == r) c->rbo = NULL;
    if (c->fbo && detach_rb(c->fbo, r)) c->fb_dirty = 1;
    if (c->read_fbo && c->read_fbo != c->fbo) detach_rb(c->read_fbo, r);
    release_rb(r);
  }
}

/* Gives the base format of a renderbuffer of internal format f, or 0
 * when softgl cannot draw into that format. */
static GLenum rb_base(GLenum f) {
  switch (f) {
    case GL_RGB: case GL_RGBA: case GL_R3_G3_B2: case GL_RGB4: case GL_RGB5: case GL_RGB8:
    case GL_RGB10: case GL_RGB12: case GL_RGB16: case GL_RGBA2: case GL_RGBA4: case GL_RGB5_A1:
    case GL_RGBA8: case GL_RGB10_A2: case GL_RGBA12: case GL_RGBA16:
    case 0x8D62: /* GL_RGB565_OES of GL_OES_framebuffer_object */
      return GL_RGBA;
    case GL_DEPTH_COMPONENT: case GL_DEPTH_COMPONENT16: case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32: case GL_DEPTH_COMPONENT32F:
      return GL_DEPTH_COMPONENT;
    case GL_DEPTH_STENCIL: case GL_DEPTH24_STENCIL8: case GL_DEPTH32F_STENCIL8:
      return GL_DEPTH_STENCIL;
    case GL_STENCIL_INDEX: case GL_STENCIL_INDEX1_EXT: case GL_STENCIL_INDEX4_EXT:
    case GL_STENCIL_INDEX8_EXT: case GL_STENCIL_INDEX16_EXT:
      return GL_STENCIL_INDEX;
    default:
      /* OpenGL 3.0: the float and integer formats, other than the shared
       * exponent format. */
      return sgl_wide_format_of(f) && f != GL_RGB9_E5 ? GL_RGBA : 0;
  }
}

/* Sets the format and the size of the bound renderbuffer of c, with
 * samples samples of multisample (0 for none). This is
 * glRenderbufferStorageEXT and glRenderbufferStorageMultisample.
 *   target    must be GL_RENDERBUFFER.
 *   samples   0, or 1 to GL_MAX_SAMPLES. softgl gives SGL_MS_SAMPLES.
 *   internal  the internal format.
 *   w, h      the size in pixels.
 * The contents are not defined: softgl clears them to 0 (the depth to
 * the far plane). */
static void storage(sgl_context *c, GLenum target, GLsizei samples, GLenum internal, GLsizei w, GLsizei h) {
  sgl_renderbuffer *r;
  GLenum base = rb_base(internal);
  size_t n, all;
  uint32_t *color = NULL, *ms_color = NULL;
  sgl_depth_t *depth = NULL;
  uint8_t *stencil = NULL;
  uint32_t *wide = NULL;
  const sgl_wide_format *wf = sgl_wide_format_of(internal);
  int planes;
  if (target != GL_RENDERBUFFER_EXT || !base) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (w < 0 || h < 0 || w > SGL_MAX_RENDERBUFFER_SIZE || h > SGL_MAX_RENDERBUFFER_SIZE || samples < 0 ||
      samples > SGL_MS_SAMPLES) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  r = c->rbo;
  if (!r) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  /* A buffer gets at least the samples that the program asks for. */
  samples = samples ? SGL_MS_SAMPLES : 0;
  planes = samples ? samples : 1;
  n = (size_t)w * (size_t)h;
  all = n * (size_t)planes;
  if (n) {
    /* A depth-stencil buffer has a depth part and a stencil part. */
    int has_depth = base == GL_DEPTH_COMPONENT || base == GL_DEPTH_STENCIL;
    int has_stencil = base == GL_STENCIL_INDEX || base == GL_DEPTH_STENCIL;
    int has_ms = samples && base == GL_RGBA;
    if (base == GL_RGBA) color = (uint32_t *)calloc(n, sizeof(uint32_t));
    if (has_ms) ms_color = (uint32_t *)calloc(all, sizeof(uint32_t));
    if (wf) wide = (uint32_t *)calloc(n, 16);
    if (has_depth) depth = (sgl_depth_t *)malloc(all * sizeof(sgl_depth_t));
    if (has_stencil) stencil = (uint8_t *)calloc(all, 1);
    if ((base == GL_RGBA && !color) || (has_ms && !ms_color) || (wf && !wide) || (has_depth && !depth) ||
        (has_stencil && !stencil)) {
      free(color);
      free(ms_color);
      free(wide);
      free(depth);
      free(stencil);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    if (depth) memset(depth, 0xFF, all * sizeof(sgl_depth_t));
  }
  free(r->color);
  free(r->ms_color);
  free(r->wide);
  free(r->depth);
  free(r->stencil);
  r->color = color;
  r->ms_color = ms_color;
  r->samples = samples;
  r->wf = wf;
  r->wide = wide;
  r->depth = depth;
  r->stencil = stencil;
  r->internal = internal;
  r->base = base;
  r->width = w;
  r->height = h;
  c->fb_dirty = 1;
}

/* glRenderbufferStorageEXT: sets the format and the size of the bound
 * renderbuffer, with no samples. */
void APIENTRY sgl_RenderbufferStorageEXT(GLenum target, GLenum internal, GLsizei w, GLsizei h) {
  sgl_context *c = outside();
  if (c) storage(c, target, 0, internal, w, h);
}

/* glRenderbufferStorageMultisample (OpenGL 3.0): sets the format, the
 * size and the samples of the bound renderbuffer. */
void APIENTRY sgl_RenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internal, GLsizei w,
                                                 GLsizei h) {
  sgl_context *c = outside();
  if (c) storage(c, target, samples, internal, w, h);
}

/* glGetRenderbufferParameterivEXT: gives a value of the bound
 * renderbuffer. */
void APIENTRY sgl_GetRenderbufferParameterivEXT(GLenum target, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  const sgl_renderbuffer *r;
  if (!c) return;
  if (target != GL_RENDERBUFFER_EXT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  r = c->rbo;
  if (!r) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  switch (pname) {
    case GL_RENDERBUFFER_WIDTH_EXT: *params = r->width; break;
    case GL_RENDERBUFFER_HEIGHT_EXT: *params = r->height; break;
    case GL_RENDERBUFFER_INTERNAL_FORMAT_EXT: *params = (GLint)r->internal; break;
    case GL_RENDERBUFFER_SAMPLES: *params = r->samples; break;
    case GL_RENDERBUFFER_RED_SIZE_EXT: case GL_RENDERBUFFER_GREEN_SIZE_EXT:
    case GL_RENDERBUFFER_BLUE_SIZE_EXT: case GL_RENDERBUFFER_ALPHA_SIZE_EXT:
      if (r->wf) {
        /* The same order as GL_TEXTURE_RED_SIZE to GL_TEXTURE_ALPHA_SIZE. */
        static const GLenum tex[4] = {GL_TEXTURE_RED_SIZE, GL_TEXTURE_GREEN_SIZE, GL_TEXTURE_BLUE_SIZE,
                                      GL_TEXTURE_ALPHA_SIZE};
        *params = sgl_wide_size(r->wf, r->wf->base, tex[pname - GL_RENDERBUFFER_RED_SIZE_EXT]);
      } else {
        *params = r->base == GL_RGBA ? 8 : 0;
      }
      break;
    case GL_RENDERBUFFER_DEPTH_SIZE_EXT: *params = r->depth || r->base == GL_DEPTH_COMPONENT ? SGL_DEPTH_BITS : 0; break;
    case GL_RENDERBUFFER_STENCIL_SIZE_EXT: *params = r->stencil || r->base == GL_STENCIL_INDEX ? 8 : 0; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* ---- Framebuffers ---- */

/* Finds the framebuffer of name in context c, or NULL. */
static sgl_framebuffer *find_fb(const sgl_context *c, GLuint name) {
  sgl_framebuffer *f;
  for (f = c->fbos[name & 15]; f; f = f->next)
    if (f->name == name) return f;
  return NULL;
}

/* Gives the level image of texture attachment a, or NULL. */
static sgl_level *att_level(const sgl_attach *a) {
  sgl_level *lv;
  int face = 0;
  if (a->textarget >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && a->textarget <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z)
    face = (int)(a->textarget - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
  lv = sgl_face_levels(a->tex, face);
  return lv ? &lv[a->level] : NULL;
}

/* The image of an attachment: its size and its kind. */
typedef struct att_image {
  int width, height;
  GLenum base;               /* GL_RGBA, GL_DEPTH_COMPONENT or GL_STENCIL_INDEX, or 0 */
} att_image;

/* Fills the image of attachment a. Gives 0 when the attachment has no
 * image that softgl can draw into. */
static int image_of(const sgl_attach *a, att_image *im) {
  if (a->type == GL_RENDERBUFFER_EXT) {
    im->width = a->rb->width;
    im->height = a->rb->height;
    im->base = a->rb->base;
    return im->base != 0 && im->width > 0 && im->height > 0;
  } else {
    const sgl_level *lv = att_level(a);
    if (!lv || !lv->texels || lv->indices || lv->compressed || lv->border) return 0;
    im->width = lv->width;
    /* A layer of a 1D array texture is one row. */
    im->height = a->tex->target == GL_TEXTURE_1D_ARRAY ? 1 : lv->height;
    if (lv->base == GL_RGB || lv->base == GL_RGBA || lv->base == GL_RED || lv->base == GL_RG)
      im->base = GL_RGBA;
    else if (lv->base == GL_DEPTH_COMPONENT)
      im->base = lv->stencil ? GL_DEPTH_STENCIL : GL_DEPTH_COMPONENT;
    else
      return 0;
    if ((a->tex->target == GL_TEXTURE_3D || a->tex->target == GL_TEXTURE_2D_ARRAY) &&
        (a->zoffset < 0 || a->zoffset >= lv->depth))
      return 0;
    if (a->tex->target == GL_TEXTURE_1D_ARRAY && (a->zoffset < 0 || a->zoffset >= lv->height)) return 0;
    return im->width > 0 && im->height > 0;
  }
}

/* Gives the samples of multisample of attachment a: 0 for a texture. */
static int att_samples(const sgl_attach *a) {
  return a->type == GL_RENDERBUFFER_EXT ? a->rb->samples : 0;
}

/* Gives the samples of multisample of framebuffer f: those of its first
 * attachment (fb_status makes sure that all have the same). */
static int fb_samples(const sgl_framebuffer *f) {
  int i;
  for (i = 0; i < ATT_COUNT; i++)
    if (f->att[i].type != GL_NONE) return att_samples(&f->att[i]);
  return 0;
}

/* Gives the samples of multisample of the bound framebuffer of c, or of
 * the window (GL_SAMPLES). */
int sgl_fb_samples(const sgl_context *c) {
  return c->fbo ? fb_samples(c->fbo) : c->ms_samples;
}

/* Gives the status of the bound framebuffer of c
 * (glCheckFramebufferStatusEXT), and the size of its images in *w and
 * *h. */
static GLenum fb_status(const sgl_context *c, int *w, int *h) {
  const sgl_framebuffer *f = c->fbo;
  int i, n = 0, k, colors = 0, samples = fb_samples(f);
  *w = *h = 0;
  for (i = 0; i < ATT_COUNT; i++) {
    att_image im;
    if (f->att[i].type == GL_NONE) continue;
    /* OpenGL 3.0: all the images have the same samples. */
    if (att_samples(&f->att[i]) != samples) return GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE;
    /* The multisample renderer has no float or integer samples. */
    if (samples && f->att[i].rb->wide) return GL_FRAMEBUFFER_UNSUPPORTED_EXT;
    if (!image_of(&f->att[i], &im)) return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT_EXT;
    /* A depth-stencil image is both a depth image and a stencil image. */
    if (im.base == GL_DEPTH_STENCIL && (i == ATT_DEPTH || i == ATT_STENCIL))
      im.base = i == ATT_DEPTH ? GL_DEPTH_COMPONENT : GL_STENCIL_INDEX;
    if (im.base != (i == ATT_DEPTH ? GL_DEPTH_COMPONENT : i == ATT_STENCIL ? GL_STENCIL_INDEX : GL_RGBA))
      return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT_EXT;
    if (n == 0) {
      *w = im.width;
      *h = im.height;
    } else if (im.width != *w || im.height != *h) {
      return GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS_EXT;
    }
    n++;
  }
  if (n == 0) return GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT_EXT;
  /* The buffers of the bound framebuffer are in the attribute state. */
  for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++) {
    int a = color_index(c->a.draw_buffers[k]);
    if (c->a.draw_buffers[k] != GL_NONE && (a < 0 || f->att[a].type == GL_NONE))
      return GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER_EXT;
    if (c->a.draw_buffers[k] != GL_NONE) colors++;
  }
  /* The samples of the window layout have one color buffer: draw buffer 0. */
  if (samples && (colors > 1 || (colors == 1 && c->a.draw_buffers[0] == GL_NONE)))
    return GL_FRAMEBUFFER_UNSUPPORTED_EXT;
  k = color_index(c->a.read_buffer);
  if (c->a.read_buffer != GL_NONE && (k < 0 || f->att[k].type == GL_NONE))
    return GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER_EXT;
  return GL_FRAMEBUFFER_COMPLETE_EXT;
}

/* The far depth of the depth buffer. */
#define DEPTH_FAR ((double)((uint32_t)SGL_Z_MAX >> SGL_DEPTH_SHIFT))

/* Copies the depth texture of the depth attachment of f into the depth
 * buffer of f (w x h), with the rows in the other order. */
static void load_tdepth(sgl_framebuffer *f, int w, int h) {
  const sgl_level *lv = att_level(&f->att[ATT_DEPTH]);
  int x, y;
  for (y = 0; y < h; y++) {
    const uint32_t *src = lv->texels + (size_t)y * w;
    sgl_depth_t *dst = f->tdepth + (size_t)(h - 1 - y) * w;
    for (x = 0; x < w; x++) dst[x] = (sgl_depth_t)((double)src[x] / (double)SGL_TEX_DEPTH_MAX * DEPTH_FAR + 0.5);
  }
  f->tdepth_loaded = 1;
}

/* Copies the depth buffer of f back into its depth texture. */
static void store_tdepth(sgl_framebuffer *f, int w, int h) {
  sgl_level *lv = att_level(&f->att[ATT_DEPTH]);
  int x, y;
  for (y = 0; y < h; y++) {
    const sgl_depth_t *src = f->tdepth + (size_t)(h - 1 - y) * w;
    uint32_t *dst = lv->texels + (size_t)y * w;
    for (x = 0; x < w; x++) dst[x] = (uint32_t)((double)src[x] / DEPTH_FAR * (double)SGL_TEX_DEPTH_MAX + 0.5);
  }
}

/* Copies the stencil part of the depth-stencil texture of the stencil
 * attachment of f into the stencil buffer of f (w x h), with the rows
 * in the other order. store is 1 to copy the stencil buffer back into
 * the texture. */
static void copy_tstencil(sgl_framebuffer *f, int w, int h, int store) {
  sgl_level *lv = att_level(&f->att[ATT_STENCIL]);
  int y;
  for (y = 0; y < h; y++) {
    uint8_t *tex = lv->stencil + (size_t)y * w, *buf = f->tstencil + (size_t)(h - 1 - y) * w;
    if (store)
      memcpy(tex, buf, (size_t)w);
    else
      memcpy(buf, tex, (size_t)w);
  }
  f->tstencil_loaded = 1;
}

/* Gives the serial of the image of attachment a: it changes when the
 * texture or the renderbuffer changes. */
static unsigned long att_serial(const sgl_attach *a) {
  return a->type == GL_TEXTURE ? a->tex->serial : 0;
}

static void sync_wide(const sgl_attach *a, int w, int h);

/* Ends the drawing into the bound framebuffer: copies the depth buffer
 * of a depth texture into the texture, and marks the textures as
 * changed for the back ends. */
static void resolve(sgl_context *c) {
  sgl_framebuffer *f = c->fbo;
  int i;
  if (!f || c->fb_status != GL_FRAMEBUFFER_COMPLETE_EXT) return;
  if (f->att[ATT_DEPTH].type == GL_TEXTURE && f->tdepth_loaded) store_tdepth(f, c->width, c->height);
  if (f->att[ATT_STENCIL].type == GL_TEXTURE && f->tstencil_loaded) copy_tstencil(f, c->width, c->height, 1);
  for (i = 0; i < ATT_COUNT; i++) {
    /* A float or integer image gets the values of the texels that only
     * the 8-bit renderer wrote. */
    if (i < ATT_DEPTH) sync_wide(&f->att[i], c->width, c->height);
    if (f->att[i].type == GL_TEXTURE) {
      sgl_texture_touch(f->att[i].tex);
      f->att[i].serial = f->att[i].tex->serial;
    }
  }
}

/* Gives the pixels of color attachment a (w x h) in the layout of
 * c->color: *color and *rowpixels. Gives 0 when a has no image. */
static int att_color(const sgl_attach *a, int w, int h, uint32_t **color, long *rowpixels) {
  if (a->type == GL_TEXTURE) {
    sgl_level *lv = att_level(a);
    /* An image of a 3D texture or a layer of an array texture: the
     * images and the layers of a 1D array follow one another. */
    GLenum tt = a->tex->target;
    uint32_t *img = lv->texels + (tt == GL_TEXTURE_3D || tt == GL_TEXTURE_2D_ARRAY || tt == GL_TEXTURE_1D_ARRAY
                                      ? (size_t)a->zoffset * w * h
                                      : 0);
    *color = img + (size_t)(h - 1) * w;
    *rowpixels = -(long)w;
    return 1;
  }
  if (a->type == GL_RENDERBUFFER_EXT) {
    *color = a->rb->color;
    *rowpixels = w;
    return 1;
  }
  return 0;
}

/* Gives the float or integer values of color attachment a (w x h) in
 * the layout of att_color in *wd. Gives 0 when a has 8-bit values only. */
static int att_wide(const sgl_attach *a, int w, int h, sgl_wide_draw *wd) {
  memset(wd, 0, sizeof *wd);
  if (a->type == GL_TEXTURE) {
    sgl_level *lv = att_level(a);
    GLenum tt = a->tex->target;
    size_t first;
    if (!lv || !lv->wide) return 0;
    first = tt == GL_TEXTURE_3D || tt == GL_TEXTURE_2D_ARRAY || tt == GL_TEXTURE_1D_ARRAY ? (size_t)a->zoffset * w * h : 0;
    wd->f = sgl_wide_format_of(lv->internal);
    wd->wide = lv->wide + (first + (size_t)(h - 1) * w) * 4;
    wd->rowpixels = -(long)w;
    return wd->f != NULL;
  }
  if (a->type == GL_RENDERBUFFER_EXT && a->rb->wide) {
    wd->f = a->rb->wf;
    wd->wide = a->rb->wide;
    wd->rowpixels = w;
    return 1;
  }
  return 0;
}

/* Makes the float or integer values of color attachment a (w x h) agree
 * with its 8-bit values (see sgl_wide_sync). */
static void sync_wide(const sgl_attach *a, int w, int h) {
  sgl_wide_draw wd;
  uint32_t *color;
  long rowpixels;
  int y;
  if (!att_wide(a, w, h, &wd) || !att_color(a, w, h, &color, &rowpixels)) return;
  for (y = 0; y < h; y++) sgl_wide_sync(wd.f, wd.wide + y * wd.rowpixels * 4, color + y * rowpixels, (size_t)w);
}

/* Gives the float or integer values of the read buffer of c in *wd, and
 * makes them agree with the 8-bit values. Gives 0 when the read buffer
 * has 8-bit values only. */
int sgl_read_wide(sgl_context *c, sgl_wide_draw *wd) {
  sgl_framebuffer *f = c->fbo;
  int k;
  if (!f || c->fb_status != GL_FRAMEBUFFER_COMPLETE_EXT) return 0;
  k = color_index(c->a.read_buffer);
  if (k < 0 || !att_wide(&f->att[k], c->width, c->height, wd)) return 0;
  sync_wide(&f->att[k], c->width, c->height);
  return 1;
}

/* Gives the pixels of the read buffer of c (glReadBuffer) in the layout
 * of c->color, with its rowpixels in *rowpixels (see sgl.h). */
uint32_t *sgl_read_color(sgl_context *c, long *rowpixels) {
  sgl_framebuffer *f = c->fbo;
  uint32_t *p;
  int k;
  *rowpixels = c->rowpixels;
  if (!f || c->fb_status != GL_FRAMEBUFFER_COMPLETE_EXT) return c->color;
  k = color_index(c->a.read_buffer);
  if (k < 0 || !att_color(&f->att[k], c->width, c->height, &p, rowpixels)) {
    *rowpixels = c->rowpixels;
    return c->color;
  }
  return p;
}

/* Gives the bits of a texel that color attachment a does not have:
 * green, blue and alpha for an R texture, blue and alpha for RG. */
static uint32_t att_keep(const sgl_attach *a) {
  const sgl_level *lv = a->type == GL_TEXTURE ? att_level(a) : NULL;
  if (!lv) return 0;
  return lv->base == GL_RED ? 0xFF00FFFFu : lv->base == GL_RG ? 0xFF0000FFu : 0;
}

/* Points the buffers of c to the attachments of the bound framebuffer. */
static void apply(sgl_context *c) {
  sgl_framebuffer *f = c->fbo;
  int w, h, i;
  c->fb_status = fb_status(c, &w, &h);
  c->fb_dirty = 0;
  /* Keep the buffers that the status is for (see sgl_fb_ready). */
  memcpy(f->draw_buffers, c->a.draw_buffers, sizeof f->draw_buffers);
  f->read_buffer = c->a.read_buffer;
  for (i = 0; i < ATT_COUNT; i++) f->att[i].serial = att_serial(&f->att[i]);
  c->color = NULL;
  c->depth = NULL;
  c->stencil = NULL;
  c->accum = NULL;
  c->depth_size = 0;
  c->width = c->height = 0;
  c->rowpixels = 0;
  c->mrt = 0;
  memset(c->fmt_keep, 0, sizeof c->fmt_keep);
  memset(c->wide_draw, 0, sizeof c->wide_draw);
  c->wide_any = 0;
  c->ms_color = NULL;
  if (c->fb_status != GL_FRAMEBUFFER_COMPLETE_EXT) return;
  for (i = 0; i < SGL_MAX_DRAW_BUFFERS; i++) {
    int k = color_index(c->a.draw_buffers[i]);
    if (k >= 0) c->fmt_keep[i] = att_keep(&f->att[k]);
  }
  c->width = w;
  c->height = h;
  c->depth_size = (size_t)w * (size_t)h;
  /* The color: draw buffer 0 is c->color, and the others are
   * c->mrt_color. */
  for (i = 1; i < SGL_MAX_DRAW_BUFFERS; i++) {
    int k = color_index(c->a.draw_buffers[i]);
    c->mrt_color[i] = NULL;
    if (k >= 0 && att_color(&f->att[k], w, h, &c->mrt_color[i], &c->mrt_rowpixels[i])) c->mrt = i + 1;
  }
  /* The float and integer draw buffers. */
  for (i = 0; i < SGL_MAX_DRAW_BUFFERS; i++) {
    int k = color_index(c->a.draw_buffers[i]);
    if (k >= 0 && att_wide(&f->att[k], w, h, &c->wide_draw[i])) c->wide_any = 1;
  }
  {
    int k = color_index(c->a.draw_buffers[0]);
    /* Multisample: the colors of the samples of draw buffer 0. */
    if (k >= 0 && f->att[k].type == GL_RENDERBUFFER_EXT) c->ms_color = f->att[k].rb->ms_color;
    if (k < 0 || !att_color(&f->att[k], w, h, &c->color, &c->rowpixels)) {
      /* Draw buffer 0 is GL_NONE: one row that all the rows share. The
       * fragments that go to it are lost. */
      uint32_t *p = (uint32_t *)realloc(c->fb_dummy, (size_t)w * sizeof(uint32_t));
      if (!p) {
        sgl_error(GL_OUT_OF_MEMORY);
        c->fb_status = GL_FRAMEBUFFER_UNSUPPORTED_EXT;
        return;
      }
      c->fb_dummy = p;
      c->color = p;
      c->rowpixels = 0;
    }
  }
  /* The depth. */
  {
    const sgl_attach *a = &f->att[ATT_DEPTH];
    if (a->type == GL_RENDERBUFFER_EXT) {
      c->depth = a->rb->depth;
    } else if (a->type == GL_TEXTURE) {
      if (f->tdepth_size != c->depth_size) {
        sgl_depth_t *p = (sgl_depth_t *)realloc(f->tdepth, c->depth_size * sizeof *p);
        if (!p) {
          sgl_error(GL_OUT_OF_MEMORY);
          c->fb_status = GL_FRAMEBUFFER_UNSUPPORTED_EXT;
          return;
        }
        f->tdepth = p;
        f->tdepth_size = c->depth_size;
      }
      load_tdepth(f, w, h);
      c->depth = f->tdepth;
    }
  }
  if (f->att[ATT_STENCIL].type == GL_RENDERBUFFER_EXT) {
    c->stencil = f->att[ATT_STENCIL].rb->stencil;
  } else if (f->att[ATT_STENCIL].type == GL_TEXTURE) {
    if (f->tstencil_size != c->depth_size) {
      uint8_t *p = (uint8_t *)realloc(f->tstencil, c->depth_size);
      if (!p) {
        sgl_error(GL_OUT_OF_MEMORY);
        c->fb_status = GL_FRAMEBUFFER_UNSUPPORTED_EXT;
        return;
      }
      f->tstencil = p;
      f->tstencil_size = c->depth_size;
    }
    copy_tstencil(f, w, h, 0);
    c->stencil = f->tstencil;
  }
}

/* Makes sure that the buffers of c are those of the bound framebuffer
 * after a change of its attachments or of their images (see sgl.h).
 * Gives 0, with GL_INVALID_FRAMEBUFFER_OPERATION_EXT, when the bound
 * framebuffer is not complete. */
int sgl_fb_ready(sgl_context *c) {
  sgl_framebuffer *f = c->fbo;
  int i;
  if (!f) return 1;
  /* glPopAttrib can change the draw buffer and the read buffer. */
  if (memcmp(f->draw_buffers, c->a.draw_buffers, sizeof f->draw_buffers) != 0 || f->read_buffer != c->a.read_buffer)
    c->fb_dirty = 1;
  for (i = 0; i < ATT_COUNT && !c->fb_dirty; i++)
    if (f->att[i].serial != att_serial(&f->att[i])) c->fb_dirty = 1;
  if (c->fb_dirty) apply(c);
  if (c->fb_status != GL_FRAMEBUFFER_COMPLETE_EXT) {
    sgl_error(GL_INVALID_FRAMEBUFFER_OPERATION_EXT);
    return 0;
  }
  return 1;
}

/* Keeps the buffers of the window in c->win and takes them out of c. */
static void save_window(sgl_context *c) {
  sgl_surface *w = &c->win;
  w->color = c->color;
  w->rowpixels = c->rowpixels;
  w->width = c->width;
  w->height = c->height;
  w->depth = c->depth;
  w->stencil = c->stencil;
  w->accum = c->accum;
  w->depth_size = c->depth_size;
  w->be = c->be;
  w->be_user = c->be_user;
  memcpy(w->draw_buffers, c->a.draw_buffers, sizeof w->draw_buffers);
  w->read_buffer = c->a.read_buffer;
  memcpy(w->mrt_color, c->mrt_color, sizeof w->mrt_color);
  memcpy(w->mrt_rowpixels, c->mrt_rowpixels, sizeof w->mrt_rowpixels);
  w->mrt = c->mrt;
  w->ms_color = c->ms_color;
  c->be = NULL;
  c->be_user = NULL;
}

/* Puts the buffers of the window back into c. */
static void restore_window(sgl_context *c) {
  const sgl_surface *w = &c->win;
  c->color = w->color;
  c->rowpixels = w->rowpixels;
  c->width = w->width;
  c->height = w->height;
  c->depth = w->depth;
  c->stencil = w->stencil;
  c->accum = w->accum;
  c->depth_size = w->depth_size;
  c->be = w->be;
  c->be_user = w->be_user;
  memcpy(c->a.draw_buffers, w->draw_buffers, sizeof c->a.draw_buffers);
  memcpy(c->mrt_color, w->mrt_color, sizeof c->mrt_color);
  memcpy(c->mrt_rowpixels, w->mrt_rowpixels, sizeof c->mrt_rowpixels);
  c->mrt = w->mrt;
  c->ms_color = w->ms_color;
  memset(c->fmt_keep, 0, sizeof c->fmt_keep);
  /* The window has 8-bit color buffers only. */
  memset(c->wide_draw, 0, sizeof c->wide_draw);
  c->wide_any = 0;
  c->a.read_buffer = w->read_buffer;
}

/* Makes framebuffer f (or the window, for NULL) the one that c draws
 * into. */
static void bind_fb(sgl_context *c, sgl_framebuffer *f) {
  if (f == c->fbo) return;
  sgl_be_wait(c);
  if (c->fbo) {
    resolve(c);
    memcpy(c->fbo->draw_buffers, c->a.draw_buffers, sizeof c->fbo->draw_buffers);
    c->fbo->read_buffer = c->a.read_buffer;
  } else {
    save_window(c);
  }
  c->fbo = f;
  if (f) {
    memcpy(c->a.draw_buffers, f->draw_buffers, sizeof c->a.draw_buffers);
    c->a.read_buffer = f->read_buffer;
    apply(c);
  } else {
    restore_window(c);
  }
}

/* Puts the window back into c while a framebuffer is bound, for a call
 * of the window layer (see sgl.h). Gives the framebuffer, for
 * sgl_fb_resume. */
sgl_framebuffer *sgl_fb_suspend(sgl_context *c) {
  sgl_framebuffer *f = c->fbo;
  if (f) bind_fb(c, NULL);
  return f;
}

/* Binds framebuffer f again after sgl_fb_suspend. */
void sgl_fb_resume(sgl_context *c, sgl_framebuffer *f) {
  if (f) bind_fb(c, f);
}

/* Binds framebuffer f (NULL for the window) in place of the draw
 * framebuffer for a short time. Keeps the draw framebuffer in *s for
 * sgl_fb_read_end. Does nothing between glBegin and glEnd. */
static void swap_begin(sgl_context *c, sgl_framebuffer *f, sgl_fb_swap *s) {
  s->draw = c->fbo;
  s->swapped = c->prim == SGL_NO_PRIM && f != c->fbo;
  if (s->swapped) bind_fb(c, f);
}

/* Binds the read framebuffer of c as the framebuffer of c, for a command
 * that reads pixels (OpenGL 3.0). Call sgl_fb_read_end with s after the
 * read. */
void sgl_fb_read_begin(sgl_context *c, sgl_fb_swap *s) {
  swap_begin(c, c->read_fbo, s);
}

/* Binds the draw framebuffer again after sgl_fb_read_begin. */
void sgl_fb_read_end(sgl_context *c, const sgl_fb_swap *s) {
  if (s->swapped) bind_fb(c, s->draw);
}

/* Tells if a command can read the pixels of the bound framebuffer of c
 * (after sgl_fb_read_begin). Gives 0 with
 * GL_INVALID_FRAMEBUFFER_OPERATION when it is not complete, and with
 * GL_INVALID_OPERATION when it is a framebuffer object with samples:
 * only glBlitFramebuffer reads those. */
int sgl_fb_can_read(sgl_context *c) {
  if (!sgl_fb_ready(c)) return 0;
  if (c->fbo && fb_samples(c->fbo)) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  return 1;
}

/* Tells if a command can read the pixels of the read framebuffer of c
 * (see sgl_fb_can_read). */
int sgl_fb_read_ready(sgl_context *c) {
  sgl_fb_swap s;
  int ok;
  sgl_fb_read_begin(c, &s);
  ok = sgl_fb_can_read(c);
  sgl_fb_read_end(c, &s);
  return ok;
}

/* Gives the read buffer of the read framebuffer of c. */
GLenum sgl_fb_read_buffer(const sgl_context *c) {
  if (c->read_fbo == c->fbo) return c->a.read_buffer;
  if (c->read_fbo) return c->read_fbo->read_buffer;
  /* The window is the read framebuffer, and a framebuffer is bound. */
  return c->win.read_buffer;
}

/* Gives the framebuffer that target names (NULL for the window) in *f.
 * Gives 0, with GL_INVALID_ENUM, for a target that is not a framebuffer
 * target. GL_FRAMEBUFFER names the draw framebuffer. */
static int fb_of_target(const sgl_context *c, GLenum target, sgl_framebuffer **f) {
  if (target == GL_FRAMEBUFFER_EXT || target == GL_DRAW_FRAMEBUFFER) {
    *f = c->fbo;
  } else if (target == GL_READ_FRAMEBUFFER) {
    *f = c->read_fbo;
  } else {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  return 1;
}

/* glGenFramebuffersEXT: gives n names that are not in use. */
void APIENTRY sgl_GenFramebuffersEXT(GLsizei n, GLuint *names) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    GLuint name = ++c->next_fbo;
    while (name == 0 || find_fb(c, name)) name = ++c->next_fbo;
    names[i] = name;
  }
}

/* glIsFramebufferEXT: tells if name is a framebuffer. */
GLboolean APIENTRY sgl_IsFramebufferEXT(GLuint name) {
  return name && find_fb(sgl_ctx, name) ? GL_TRUE : GL_FALSE;
}

/* glBindFramebufferEXT: binds a framebuffer (made at the first bind), or
 * the window for 0. */
void APIENTRY sgl_BindFramebufferEXT(GLenum target, GLuint name) {
  sgl_context *c = outside();
  sgl_framebuffer *f = NULL;
  if (!c) return;
  if (target != GL_FRAMEBUFFER_EXT && target != GL_READ_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (name && c->index_mode) {
    /* The attachments are RGBA: color index mode has no framebuffers. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (name) {
    f = find_fb(c, name);
    if (!f) {
      f = (sgl_framebuffer *)calloc(1, sizeof *f);
      if (!f) {
        sgl_error(GL_OUT_OF_MEMORY);
        return;
      }
      f->name = name;
      f->draw_buffers[0] = f->read_buffer = GL_COLOR_ATTACHMENT0_EXT;
      f->next = c->fbos[name & 15];
      c->fbos[name & 15] = f;
    }
  }
  /* OpenGL 3.0: GL_FRAMEBUFFER binds the draw and the read framebuffer. */
  if (target != GL_DRAW_FRAMEBUFFER) c->read_fbo = f;
  if (target != GL_READ_FRAMEBUFFER) bind_fb(c, f);
}

/* Frees framebuffer f and lets go of its renderbuffers. */
static void free_fb(sgl_framebuffer *f) {
  int i;
  for (i = 0; i < ATT_COUNT; i++)
    if (f->att[i].type == GL_RENDERBUFFER_EXT) release_rb(f->att[i].rb);
  free(f->tdepth);
  free(f->tstencil);
  free(f);
}

/* glDeleteFramebuffersEXT: deletes n framebuffers. The window becomes
 * current when the bound one is deleted. */
void APIENTRY sgl_DeleteFramebuffersEXT(GLsizei n, const GLuint *names) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    sgl_framebuffer **pp, *f;
    if (names[i] == 0) continue;
    for (pp = &c->fbos[names[i] & 15]; *pp && (*pp)->name != names[i]; pp = &(*pp)->next) {
    }
    f = *pp;
    if (!f) continue;
    if (c->fbo == f) bind_fb(c, NULL);
    if (c->read_fbo == f) c->read_fbo = NULL;
    *pp = f->next;
    free_fb(f);
  }
}

/* Frees the framebuffers of c, with the window current again. */
void sgl_fb_free_all(sgl_context *c) {
  int i;
  bind_fb(c, NULL);
  c->read_fbo = NULL;
  for (i = 0; i < 16; i++) {
    while (c->fbos[i]) {
      sgl_framebuffer *f = c->fbos[i];
      c->fbos[i] = f->next;
      free_fb(f);
    }
  }
  free(c->fb_dummy);
  c->fb_dummy = NULL;
}

/* Detaches texture t from all the framebuffers of c (glDeleteTextures). */
void sgl_fb_texture_deleted(sgl_context *c, const sgl_texture *t) {
  int i, k;
  for (i = 0; i < 16; i++) {
    sgl_framebuffer *f;
    for (f = c->fbos[i]; f; f = f->next)
      for (k = 0; k < ATT_COUNT; k++)
        if (f->att[k].type == GL_TEXTURE && f->att[k].tex == t) {
          memset(&f->att[k], 0, sizeof f->att[k]);
          if (f == c->fbo) c->fb_dirty = 1;
        }
  }
}

/* glCheckFramebufferStatusEXT: tells if the bound framebuffer is
 * complete. */
GLenum APIENTRY sgl_CheckFramebufferStatusEXT(GLenum target) {
  sgl_context *c = outside();
  sgl_framebuffer *f;
  sgl_fb_swap s;
  GLenum status;
  int w, h;
  if (!c || !fb_of_target(c, target, &f)) return 0;
  if (!f) return GL_FRAMEBUFFER_COMPLETE_EXT;
  /* The status uses the draw and read buffers of f. */
  swap_begin(c, f, &s);
  status = fb_status(c, &w, &h);
  sgl_fb_read_end(c, &s);
  return status;
}

/* Gives the index of attachment point attachment, or -1 with
 * GL_INVALID_ENUM. */
static int att_index(GLenum attachment) {
  if (color_index(attachment) >= 0) return color_index(attachment);
  switch (attachment) {
    case GL_DEPTH_ATTACHMENT_EXT: return ATT_DEPTH;
    case GL_STENCIL_ATTACHMENT_EXT: return ATT_STENCIL;
    /* OpenGL 3.0: a query of GL_DEPTH_STENCIL_ATTACHMENT gives the depth
     * attachment (the two are the same object). */
    case GL_DEPTH_STENCIL_ATTACHMENT: return ATT_DEPTH;
    default:
      sgl_error(attachment >= GL_COLOR_ATTACHMENT0_EXT && attachment <= GL_COLOR_ATTACHMENT0_EXT + 15
                    ? GL_INVALID_VALUE
                    : GL_INVALID_ENUM);
      return -1;
  }
}

/* Gives the attachment of the bound framebuffer at attachment for a
 * change, after the end of the drawing into it. Gives NULL with an
 * error. */
static sgl_attach *change_att(sgl_context *c, GLenum target, GLenum attachment) {
  int i;
  sgl_attach *a;
  sgl_framebuffer *f;
  if (!fb_of_target(c, target, &f)) return NULL;
  i = att_index(attachment);
  if (i < 0) return NULL;
  if (!f) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  /* A read framebuffer that is not the draw framebuffer gets its buffers
   * when sgl_fb_read_begin binds it. */
  if (f == c->fbo) {
    resolve(c);
    c->fb_dirty = 1;
  }
  a = &f->att[i];
  if (a->type == GL_RENDERBUFFER_EXT) release_rb(a->rb);
  memset(a, 0, sizeof *a);
  f->tdepth_loaded = 0;
  f->tstencil_loaded = 0;
  return a;
}

/* Attaches level level of texture name of target textarget (for
 * glFramebufferTexture1D/2D/3DEXT). dims is 1, 2 or 3. */
static void attach_texture(GLenum target, GLenum attachment, GLenum textarget, GLuint name, GLint level,
                           GLint zoffset, int dims) {
  sgl_context *c = outside();
  sgl_texture *t;
  sgl_attach *a;
  GLenum want;
  int ok;
  if (!c) return;
  if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    /* OpenGL 3.0: the image is both the depth and the stencil attachment. */
    attach_texture(target, GL_DEPTH_ATTACHMENT_EXT, textarget, name, level, zoffset, dims);
    attach_texture(target, GL_STENCIL_ATTACHMENT_EXT, textarget, name, level, zoffset, dims);
    return;
  }
  if (name == 0) {
    change_att(c, target, attachment);
    return;
  }
  t = sgl_find_texture(c->shared, name);
  if (dims == 1)
    ok = textarget == GL_TEXTURE_1D;
  else if (dims == 3)
    ok = textarget == GL_TEXTURE_3D;
  else if (dims == 4) /* glFramebufferTextureLayer: the target of the texture */
    ok = t && (t->target == GL_TEXTURE_3D || t->target == GL_TEXTURE_1D_ARRAY || t->target == GL_TEXTURE_2D_ARRAY);
  else
    ok = textarget == GL_TEXTURE_2D || textarget == GL_TEXTURE_RECTANGLE_ARB ||
         (textarget >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && textarget <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z);
  if (!ok) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  want = textarget >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && textarget <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z
             ? GL_TEXTURE_CUBE_MAP
             : textarget;
  if (!t || t->target != want) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (level < 0 || level >= SGL_MAX_TEXTURE_LEVELS || (want == GL_TEXTURE_RECTANGLE_ARB && level != 0)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if ((dims == 3 && (zoffset < 0 || zoffset >= SGL_MAX_3D_TEXTURE_SIZE)) ||
      (dims == 4 && (zoffset < 0 || zoffset >= SGL_MAX_ARRAY_TEXTURE_LAYERS))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  a = change_att(c, target, attachment);
  if (!a) return;
  a->type = GL_TEXTURE;
  a->tex = t;
  a->textarget = textarget;
  a->level = level;
  a->zoffset = dims >= 3 ? zoffset : 0;
}

/* glFramebufferTexture1DEXT: attaches a level of a 1D texture. */
void APIENTRY sgl_FramebufferTexture1DEXT(GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
                                          GLint level) {
  attach_texture(target, attachment, textarget, texture, level, 0, 1);
}

/* glFramebufferTexture2DEXT: attaches a level of a 2D texture, a
 * rectangle texture or a face of a cube map. */
void APIENTRY sgl_FramebufferTexture2DEXT(GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
                                          GLint level) {
  attach_texture(target, attachment, textarget, texture, level, 0, 2);
}

/* glFramebufferTexture3DEXT: attaches an image of a level of a 3D
 * texture. */
void APIENTRY sgl_FramebufferTexture3DEXT(GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
                                          GLint level, GLint zoffset) {
  attach_texture(target, attachment, textarget, texture, level, zoffset, 3);
}

/* glFramebufferTextureLayer (OpenGL 3.0): attaches a layer of an array
 * texture, or an image of a 3D texture. */
void APIENTRY sgl_FramebufferTextureLayer(GLenum target, GLenum attachment, GLuint texture, GLint level,
                                          GLint layer) {
  sgl_texture *t = texture ? sgl_find_texture(sgl_ctx->shared, texture) : NULL;
  if (texture && !t) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  attach_texture(target, attachment, t ? t->target : GL_TEXTURE_3D, texture, level, layer, 4);
}

/* glFramebufferRenderbufferEXT: attaches a renderbuffer. */
void APIENTRY sgl_FramebufferRenderbufferEXT(GLenum target, GLenum attachment, GLenum rbtarget, GLuint name) {
  sgl_context *c = outside();
  sgl_renderbuffer *r = NULL;
  sgl_attach *a;
  if (!c) return;
  if (rbtarget != GL_RENDERBUFFER_EXT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
    /* OpenGL 3.0: the buffer is both the depth and the stencil attachment. */
    sgl_FramebufferRenderbufferEXT(target, GL_DEPTH_ATTACHMENT_EXT, rbtarget, name);
    sgl_FramebufferRenderbufferEXT(target, GL_STENCIL_ATTACHMENT_EXT, rbtarget, name);
    return;
  }
  if (name) {
    r = find_rb(c->shared, name);
    if (!r) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  }
  a = change_att(c, target, attachment);
  if (!a || !r) return;
  a->type = GL_RENDERBUFFER_EXT;
  a->rb = r;
  r->refs++;
}

/* glGetFramebufferAttachmentParameterivEXT: gives a value of an
 * attachment of the bound framebuffer. */
void APIENTRY sgl_GetFramebufferAttachmentParameterivEXT(GLenum target, GLenum attachment, GLenum pname,
                                                         GLint *params) {
  sgl_context *c = outside();
  const sgl_attach *a;
  sgl_framebuffer *f;
  int i;
  if (!c || !fb_of_target(c, target, &f)) return;
  i = att_index(attachment);
  if (i < 0) return;
  if (!f) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  a = &f->att[i];
  switch (pname) {
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE_EXT: *params = (GLint)a->type; return;
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME_EXT:
      *params = a->type == GL_TEXTURE ? (GLint)a->tex->name : a->type == GL_RENDERBUFFER_EXT ? (GLint)a->rb->name : 0;
      return;
    default: break;
  }
  if (a->type != GL_TEXTURE) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (pname) {
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL_EXT: *params = a->level; break;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE_EXT:
      *params = a->tex->target == GL_TEXTURE_CUBE_MAP ? (GLint)a->textarget : 0;
      break;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_3D_ZOFFSET_EXT: *params = a->zoffset; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* Sets the draw buffer or the read buffer of the bound framebuffer to
 * mode, from glDrawBuffer and glReadBuffer. Gives 0 when mode is not a
 * buffer of the framebuffer, with the error. */
int sgl_fb_buffer(sgl_context *c, GLenum mode) {
  if (mode == GL_NONE || color_index(mode) >= 0) {
    c->fb_dirty = 1;
    return 1;
  }
  sgl_error(mode >= GL_COLOR_ATTACHMENT0_EXT && mode <= GL_COLOR_ATTACHMENT0_EXT + 15 ? GL_INVALID_VALUE
                                                                                     : GL_INVALID_OPERATION);
  return 0;
}

/* Gives a value of glGet for the framebuffer objects (see sgl.h). Gives
 * the number of values, or 0 when pname is not one of them. */
int sgl_fb_get(sgl_context *c, GLenum pname, GLdouble *v) {
  switch (pname) {
    case GL_FRAMEBUFFER_BINDING_EXT: v[0] = c->fbo ? c->fbo->name : 0; return 1;
    case GL_READ_FRAMEBUFFER_BINDING: v[0] = c->read_fbo ? c->read_fbo->name : 0; return 1;
    case GL_RENDERBUFFER_BINDING_EXT: v[0] = c->rbo ? c->rbo->name : 0; return 1;
    case GL_MAX_COLOR_ATTACHMENTS_EXT: v[0] = SGL_MAX_DRAW_BUFFERS; return 1;
    case GL_MAX_RENDERBUFFER_SIZE_EXT: v[0] = SGL_MAX_RENDERBUFFER_SIZE; return 1;
    case GL_MAX_SAMPLES: v[0] = SGL_MS_SAMPLES; return 1;
    default: break;
  }
  if (!c->fbo) return 0;
  /* The sizes of the buffers of the bound framebuffer. */
  switch (pname) {
    case GL_RED_BITS: case GL_GREEN_BITS: case GL_BLUE_BITS: case GL_ALPHA_BITS:
      v[0] = c->fbo->att[ATT_COLOR].type != GL_NONE ? 8 : 0;
      return 1;
    case GL_DEPTH_BITS: v[0] = c->fbo->att[ATT_DEPTH].type != GL_NONE ? SGL_DEPTH_BITS : 0; return 1;
    case GL_STENCIL_BITS: v[0] = c->fbo->att[ATT_STENCIL].type != GL_NONE ? 8 : 0; return 1;
    case GL_ACCUM_RED_BITS: case GL_ACCUM_GREEN_BITS: case GL_ACCUM_BLUE_BITS: case GL_ACCUM_ALPHA_BITS:
      v[0] = 0;
      return 1;
    default: return 0;
  }
}

/* glGenerateMipmapEXT: makes the levels of the bound texture of target
 * from its base level. */
void APIENTRY sgl_GenerateMipmapEXT(GLenum target) {
  sgl_context *c = outside();
  if (!c) return;
  if (target != GL_TEXTURE_1D && target != GL_TEXTURE_2D && target != GL_TEXTURE_3D &&
      target != GL_TEXTURE_CUBE_MAP && target != GL_TEXTURE_1D_ARRAY && target != GL_TEXTURE_2D_ARRAY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  /* The texture can be the image of the bound framebuffer. */
  resolve(c);
  sgl_texture_generate_mipmap(c, target);
}
