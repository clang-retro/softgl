/* glx.c - the GLX calls (OpenGL in X11 windows) on softgl.
 *
 * softgl draws into a color buffer in memory. glXSwapBuffers (and, for
 * a single-buffered configuration, glFlush and glFinish) copies the
 * buffer to the drawable with XPutImage. The X server does not need the
 * GLX extension: the calls use only Xlib. When the size of a window
 * changes, the buffers get the new size at the next glXMakeCurrent or
 * glXSwapBuffers.
 *
 * Each configuration is an X visual of the screen with one set of
 * buffers: a TrueColor or DirectColor visual gives RGBA configurations,
 * and a PseudoColor visual of 8 bits or less gives color index
 * configurations. Each visual has a single-buffered and a
 * double-buffered configuration.
 *
 * The current context is the same for all the threads of the program.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <GL/glx.h>

#include "softgl.h"

/* The most configurations for each screen. */
#define MAX_CONFIGS 64

/* A frame buffer configuration (GLXFBConfig). */
struct __GLXFBConfigRec {
  int id;           /* GLX_FBCONFIG_ID, from 1 */
  int screen;
  VisualID visualid;
  int vclass;       /* the class of the visual: TrueColor, ... */
  int depth;        /* the depth of the visual */
  int rgba;         /* 1: RGBA, 0: color index */
  int dbl;          /* 1: double buffered */
  int red, green, blue, alpha; /* the bits of each component */
  int buffer_size;
};

/* The configurations of one screen of one display. */
typedef struct screen_configs {
  Display *dpy;
  int screen;
  int count;
  struct __GLXFBConfigRec cfg[MAX_CONFIGS];
  /* The configuration that glXChooseVisual or glXGetVisualFromFBConfig
   * gave last for each visual: glXGetConfig and glXCreateContext use
   * it. */
  VisualID chosen_vid[MAX_CONFIGS];
  int chosen_cfg[MAX_CONFIGS];
  int chosen_count;
  struct screen_configs *next;
} screen_configs;

/* A drawable: a window, a pixmap or a pbuffer, with its color buffer. */
typedef struct glx_drawable {
  Display *dpy;
  XID id;            /* the GLX drawable */
  Drawable target;   /* the X drawable that shows the buffer, or 0 for a pbuffer */
  int kind;          /* GLX_WINDOW, GLX_PIXMAP_BIT or GLX_PBUFFER */
  const struct __GLXFBConfigRec *cfg;
  uint32_t *pixels;  /* the color buffer, row 0 at the top */
  int width, height;
  GC gc;             /* the GC of XPutImage, or 0 */
  unsigned long event_mask;
  struct glx_drawable *next;
} glx_drawable;

/* A rendering context. */
struct __GLXcontextRec {
  sgl_context *ctx;
  const struct __GLXFBConfigRec *cfg;
  Display *dpy;
  sgl_backend be;
  glx_drawable *draw; /* the drawable it is current on, or NULL */
  GLXDrawable read;
  int single_set;     /* the draw and read buffers are set to GL_FRONT */
};

static screen_configs *all_configs;
static glx_drawable *all_drawables;
static GLXContext current;
static Display *current_dpy;

/* Gives the number of bits that are 1 in m. */
static int bit_count(unsigned long m) {
  int n = 0;
  for (; m; m >>= 1) n += (int)(m & 1);
  return n;
}

/* Gives the position of the lowest bit that is 1 in m, or 0. */
static int low_bit(unsigned long m) {
  int n = 0;
  if (!m) return 0;
  while (!(m & 1)) {
    m >>= 1;
    n++;
  }
  return n;
}

/* Adds the single-buffered and the double-buffered configurations of
 * a visual to sc. */
static void add_visual(screen_configs *sc, const XVisualInfo *v) {
  int dbl, rgba;
  if (v->class == TrueColor || v->class == DirectColor) {
    if (v->depth < 8) return;
    rgba = 1;
  } else if (v->class == PseudoColor && v->depth <= 8) {
    rgba = 0;
  } else {
    return;
  }
  for (dbl = 0; dbl < 2 && sc->count < MAX_CONFIGS; dbl++) {
    struct __GLXFBConfigRec *c = &sc->cfg[sc->count];
    memset(c, 0, sizeof *c);
    c->id = sc->count + 1;
    c->screen = sc->screen;
    c->visualid = v->visualid;
    c->vclass = v->class;
    c->depth = v->depth;
    c->rgba = rgba;
    c->dbl = dbl;
    if (rgba) {
      c->red = bit_count(v->red_mask);
      c->green = bit_count(v->green_mask);
      c->blue = bit_count(v->blue_mask);
      /* softgl keeps 8 bits of alpha in memory for each pixel. */
      c->alpha = 8;
      c->buffer_size = c->red + c->green + c->blue + c->alpha;
    } else {
      c->buffer_size = v->depth;
    }
    sc->count++;
  }
}

/* Gives the configurations of a screen of a display: the first call
 * for the screen finds them. Gives NULL when there is no memory. */
static screen_configs *configs_of(Display *dpy, int screen) {
  screen_configs *sc;
  XVisualInfo tmpl, *vis;
  int n = 0, i, pass;
  for (sc = all_configs; sc; sc = sc->next)
    if (sc->dpy == dpy && sc->screen == screen) return sc;
  sc = (screen_configs *)calloc(1, sizeof *sc);
  if (!sc) return NULL;
  sc->dpy = dpy;
  sc->screen = screen;
  tmpl.screen = screen;
  vis = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &n);
  /* The RGBA visuals of 24 bits and more first, then the others. */
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < n; i++) {
      int deep = (vis[i].class == TrueColor || vis[i].class == DirectColor) && vis[i].depth >= 24;
      if (deep == (pass == 0)) add_visual(sc, &vis[i]);
    }
  if (vis) XFree(vis);
  sc->next = all_configs;
  all_configs = sc;
  return sc;
}

/* Records that cfg is the configuration of its visual. */
static void choose(screen_configs *sc, const struct __GLXFBConfigRec *cfg) {
  int i;
  for (i = 0; i < sc->chosen_count; i++)
    if (sc->chosen_vid[i] == cfg->visualid) break;
  if (i == MAX_CONFIGS) return;
  sc->chosen_vid[i] = cfg->visualid;
  sc->chosen_cfg[i] = cfg->id - 1;
  if (i == sc->chosen_count) sc->chosen_count++;
}

/* Gives the configuration of a visual: the one chosen last, else the
 * double-buffered one. Gives NULL for a visual that softgl cannot use. */
static const struct __GLXFBConfigRec *config_of_visual(Display *dpy, const XVisualInfo *vis) {
  screen_configs *sc;
  const struct __GLXFBConfigRec *found = NULL;
  int i;
  if (!vis) return NULL;
  sc = configs_of(dpy, vis->screen);
  if (!sc) return NULL;
  for (i = 0; i < sc->chosen_count; i++)
    if (sc->chosen_vid[i] == vis->visualid) return &sc->cfg[sc->chosen_cfg[i]];
  for (i = 0; i < sc->count; i++)
    if (sc->cfg[i].visualid == vis->visualid) found = &sc->cfg[i];
  return found;
}

/* Gives the X visual of a configuration, as XGetVisualInfo gives it
 * (free it with XFree), or NULL. */
static XVisualInfo *visual_of(Display *dpy, const struct __GLXFBConfigRec *cfg) {
  XVisualInfo tmpl;
  int n = 0;
  tmpl.screen = cfg->screen;
  tmpl.visualid = cfg->visualid;
  return XGetVisualInfo(dpy, VisualScreenMask | VisualIDMask, &tmpl, &n);
}

/* Gives the value of the attribute attrib of a configuration in
 * *value. Gives 0, or GLX_BAD_ATTRIBUTE. */
static int config_attrib(const struct __GLXFBConfigRec *c, int attrib, int *value) {
  switch (attrib) {
    case GLX_USE_GL: *value = 1; break;
    case GLX_BUFFER_SIZE: *value = c->buffer_size; break;
    case GLX_LEVEL: *value = 0; break;
    case GLX_RGBA: *value = c->rgba; break;
    case GLX_DOUBLEBUFFER: *value = c->dbl; break;
    case GLX_STEREO: *value = 0; break;
    case GLX_AUX_BUFFERS: *value = 0; break;
    case GLX_RED_SIZE: *value = c->red; break;
    case GLX_GREEN_SIZE: *value = c->green; break;
    case GLX_BLUE_SIZE: *value = c->blue; break;
    case GLX_ALPHA_SIZE: *value = c->alpha; break;
    case GLX_DEPTH_SIZE: *value = 24; break;
    case GLX_STENCIL_SIZE: *value = 8; break;
    case GLX_ACCUM_RED_SIZE: case GLX_ACCUM_GREEN_SIZE: case GLX_ACCUM_BLUE_SIZE:
    case GLX_ACCUM_ALPHA_SIZE: *value = c->rgba ? 16 : 0; break;
    case GLX_CONFIG_CAVEAT: *value = GLX_NONE; break;
    case GLX_X_VISUAL_TYPE:
      *value = c->vclass == TrueColor ? GLX_TRUE_COLOR : c->vclass == DirectColor ? GLX_DIRECT_COLOR : GLX_PSEUDO_COLOR;
      break;
    case GLX_TRANSPARENT_TYPE: *value = GLX_NONE; break;
    case GLX_TRANSPARENT_INDEX_VALUE: case GLX_TRANSPARENT_RED_VALUE: case GLX_TRANSPARENT_GREEN_VALUE:
    case GLX_TRANSPARENT_BLUE_VALUE: case GLX_TRANSPARENT_ALPHA_VALUE: *value = 0; break;
    case GLX_VISUAL_ID: *value = (int)c->visualid; break;
    case GLX_SCREEN: *value = c->screen; break;
    case GLX_DRAWABLE_TYPE: *value = GLX_WINDOW_BIT | GLX_PIXMAP_BIT | GLX_PBUFFER_BIT; break;
    case GLX_RENDER_TYPE: *value = c->rgba ? GLX_RGBA_BIT : GLX_COLOR_INDEX_BIT; break;
    case GLX_X_RENDERABLE: *value = 1; break;
    case GLX_FBCONFIG_ID: *value = c->id; break;
    case GLX_MAX_PBUFFER_WIDTH: case GLX_MAX_PBUFFER_HEIGHT: *value = 4096; break;
    case GLX_MAX_PBUFFER_PIXELS: *value = 4096 * 4096; break;
    case GLX_SAMPLE_BUFFERS: case GLX_SAMPLES: *value = 0; break;
    default: return GLX_BAD_ATTRIBUTE;
  }
  return 0;
}

/* Finds the record of a drawable, or gives NULL. */
static glx_drawable *find_drawable(Display *dpy, XID id) {
  glx_drawable *d;
  for (d = all_drawables; d; d = d->next)
    if (d->dpy == dpy && d->id == id) return d;
  return NULL;
}

/* Makes the record of a drawable. target is the X drawable, or 0 for
 * a pbuffer. Gives NULL when there is no memory. */
static glx_drawable *add_drawable(Display *dpy, XID id, Drawable target, int kind,
                                  const struct __GLXFBConfigRec *cfg) {
  glx_drawable *d = (glx_drawable *)calloc(1, sizeof *d);
  if (!d) return NULL;
  d->dpy = dpy;
  d->id = id;
  d->target = target;
  d->kind = kind;
  d->cfg = cfg;
  d->next = all_drawables;
  all_drawables = d;
  return d;
}

/* Removes the record of a drawable and frees its buffer. A context that
 * is current on it stops being current. */
static void remove_drawable(glx_drawable *d) {
  glx_drawable **pp;
  if (!d) return;
  if (current && current->draw == d) {
    sgl_make_current(NULL);
    current->draw = NULL;
    current = NULL;
  }
  for (pp = &all_drawables; *pp; pp = &(*pp)->next)
    if (*pp == d) {
      *pp = d->next;
      break;
    }
  if (d->gc) XFreeGC(d->dpy, d->gc);
  free(d->pixels);
  free(d);
}

/* Gives d a color buffer of w x h pixels. Gives 0 when there is no
 * memory. */
static int size_buffer(glx_drawable *d, int w, int h) {
  uint32_t *p;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (w > 32767) w = 32767;
  if (h > 32767) h = 32767;
  if (d->pixels && w == d->width && h == d->height) return 1;
  p = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof *p);
  if (!p) return 0;
  free(d->pixels);
  d->pixels = p;
  d->width = w;
  d->height = h;
  return 1;
}

/* Gives d a color buffer of the size of its X drawable. A pbuffer keeps
 * its size. Gives 0 when there is no memory. */
static int fit_drawable(glx_drawable *d) {
  Window root;
  int x, y;
  unsigned int w = 1, h = 1, bw, depth;
  if (!d->target) return size_buffer(d, d->width, d->height);
  if (!XGetGeometry(d->dpy, d->target, &root, &x, &y, &w, &h, &bw, &depth)) return 0;
  return size_buffer(d, (int)w, (int)h);
}

/* Copies the color buffer of d to its X drawable with XPutImage. */
static void put_image(glx_drawable *d) {
  XVisualInfo *vis;
  XImage *img;
  int x, y;
  if (!d || !d->target || !d->pixels) return;
  vis = visual_of(d->dpy, d->cfg);
  if (!vis) return;
  if (!d->gc) d->gc = XCreateGC(d->dpy, d->target, 0, NULL);
  img = XCreateImage(d->dpy, vis->visual, (unsigned)vis->depth, ZPixmap, 0, NULL, (unsigned)d->width,
                     (unsigned)d->height, 32, 0);
  if (!img) {
    XFree(vis);
    return;
  }
  {
    static const uint16_t one = 1;
    int host = *(const uint8_t *)&one ? LSBFirst : MSBFirst;
    if (d->cfg->rgba && img->bits_per_pixel == 32 && img->byte_order == host && vis->red_mask == 0xFF0000 &&
        vis->green_mask == 0xFF00 && vis->blue_mask == 0xFF && img->bytes_per_line == d->width * 4) {
      /* The pixels of softgl are already in the format of the image. */
      img->data = (char *)d->pixels;
      XPutImage(d->dpy, d->target, d->gc, img, 0, 0, 0, 0, (unsigned)d->width, (unsigned)d->height);
      img->data = NULL;
      XDestroyImage(img);
      XFree(vis);
      return;
    }
  }
  img->data = (char *)malloc((size_t)img->bytes_per_line * (size_t)d->height);
  if (!img->data) {
    XDestroyImage(img);
    XFree(vis);
    return;
  }
  if (d->cfg->rgba) {
    /* Each component goes to the bits of its mask. */
    int rs = low_bit(vis->red_mask), gs = low_bit(vis->green_mask), bs = low_bit(vis->blue_mask);
    int rn = bit_count(vis->red_mask), gn = bit_count(vis->green_mask), bn = bit_count(vis->blue_mask);
    if (rn > 8) rn = 8;
    if (gn > 8) gn = 8;
    if (bn > 8) bn = 8;
    for (y = 0; y < d->height; y++) {
      const uint32_t *src = d->pixels + (size_t)y * (size_t)d->width;
      for (x = 0; x < d->width; x++) {
        uint32_t p = src[x];
        unsigned long v = ((unsigned long)((p >> 16) & 0xFF) >> (8 - rn)) << rs |
                          ((unsigned long)((p >> 8) & 0xFF) >> (8 - gn)) << gs |
                          ((unsigned long)(p & 0xFF) >> (8 - bn)) << bs;
        XPutPixel(img, x, y, v);
      }
    }
  } else {
    /* A color index is the pixel value of the colormap of the window. */
    for (y = 0; y < d->height; y++) {
      const uint32_t *src = d->pixels + (size_t)y * (size_t)d->width;
      for (x = 0; x < d->width; x++) XPutPixel(img, x, y, src[x] & 0xFF);
    }
  }
  XPutImage(d->dpy, d->target, d->gc, img, 0, 0, 0, 0, (unsigned)d->width, (unsigned)d->height);
  XDestroyImage(img);
  XFree(vis);
}

/* The back end entry of sgl_present: shows the frame. */
static void be_present(void *user, sgl_context *c, const uint32_t *pixels, int width, int height,
                       long rowpixels) {
  GLXContext gc = (GLXContext)user;
  (void)c, (void)pixels, (void)width, (void)height, (void)rowpixels;
  put_image(gc->draw);
}

/* The back end entry of glFlush and glFinish: a single-buffered
 * context shows what it drew. */
static void be_flush(void *user, int finish) {
  GLXContext gc = (GLXContext)user;
  (void)finish;
  if (gc->draw && !gc->cfg->dbl) put_image(gc->draw);
}

/* Makes a context for a configuration. Gives NULL on failure. */
static GLXContext new_context(Display *dpy, const struct __GLXFBConfigRec *cfg, GLXContext share) {
  GLXContext gc;
  if (!cfg) return NULL;
  gc = (GLXContext)calloc(1, sizeof *gc);
  if (!gc) return NULL;
  gc->dpy = dpy;
  gc->cfg = cfg;
  gc->ctx = cfg->rgba ? sgl_create_context(share ? share->ctx : NULL)
                      : sgl_create_index_context(share ? share->ctx : NULL, cfg->buffer_size);
  if (!gc->ctx) {
    free(gc);
    return NULL;
  }
  gc->be.present = be_present;
  gc->be.flush = be_flush;
  if (!sgl_set_backend(gc->ctx, &gc->be, gc)) {
    sgl_destroy_context(gc->ctx);
    free(gc);
    return NULL;
  }
  return gc;
}

/* Makes gc current on the drawable draw (a window, a GLX pixmap or a
 * pbuffer). A window or pixmap that has no record gets one now, with
 * the configuration of gc. */
static Bool make_current(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext gc) {
  glx_drawable *d;
  if (!gc) {
    if (current) glFinish();
    sgl_make_current(NULL);
    if (current) current->draw = NULL;
    current = NULL;
    current_dpy = NULL;
    return True;
  }
  if (!draw) return False;
  d = find_drawable(dpy, draw);
  if (!d) {
    /* GLX 1.2 takes an X window as a drawable. */
    d = add_drawable(dpy, draw, draw, GLX_WINDOW, gc->cfg);
    if (!d) return False;
  }
  if (current && current != gc) {
    glFinish();
    current->draw = NULL;
  }
  if (!fit_drawable(d) || !sgl_set_buffer(gc->ctx, d->width, d->height, d->pixels, d->width) ||
      !sgl_make_current(gc->ctx))
    return False;
  gc->draw = d;
  gc->read = read;
  current = gc;
  current_dpy = dpy;
  if (!gc->cfg->dbl && !gc->single_set) {
    /* A single-buffered context draws in the front buffer. */
    glDrawBuffer(GL_FRONT);
    glReadBuffer(GL_FRONT);
    gc->single_set = 1;
  }
  return True;
}

/* Gives the first configuration of a screen that has the attributes of
 * attribList (as glXChooseVisual takes them), or NULL. */
XVisualInfo *glXChooseVisual(Display *dpy, int screen, int *attribList) {
  screen_configs *sc = configs_of(dpy, screen);
  int rgba = 0, dbl = 0, need[GLX_ACCUM_ALPHA_SIZE + 1];
  int i;
  memset(need, 0, sizeof need);
  if (!sc) return NULL;
  for (i = 0; attribList && attribList[i] != None; i++) {
    int a = attribList[i];
    switch (a) {
      case GLX_USE_GL: break;
      case GLX_RGBA: rgba = 1; break;
      case GLX_DOUBLEBUFFER: dbl = 1; break;
      case GLX_STEREO: return NULL;
      case GLX_BUFFER_SIZE: case GLX_LEVEL: case GLX_AUX_BUFFERS: case GLX_RED_SIZE: case GLX_GREEN_SIZE:
      case GLX_BLUE_SIZE: case GLX_ALPHA_SIZE: case GLX_DEPTH_SIZE: case GLX_STENCIL_SIZE:
      case GLX_ACCUM_RED_SIZE: case GLX_ACCUM_GREEN_SIZE: case GLX_ACCUM_BLUE_SIZE: case GLX_ACCUM_ALPHA_SIZE:
        need[a] = attribList[++i];
        break;
      case GLX_SAMPLE_BUFFERS: case GLX_SAMPLES:
        if (attribList[++i] > 0) return NULL;
        break;
      default: return NULL;
    }
  }
  for (i = 0; i < sc->count; i++) {
    const struct __GLXFBConfigRec *c = &sc->cfg[i];
    int k, ok = 1;
    /* Without GLX_DOUBLEBUFFER, only single-buffered visuals are
     * considered. */
    if (c->rgba != rgba || c->dbl != dbl || need[GLX_LEVEL] != 0) continue;
    for (k = GLX_BUFFER_SIZE; k <= GLX_ACCUM_ALPHA_SIZE && ok; k++) {
      int v = 0;
      if (k == GLX_LEVEL || k == GLX_RGBA || k == GLX_DOUBLEBUFFER || k == GLX_STEREO) continue;
      config_attrib(c, k, &v);
      if (need[k] > v) ok = 0;
    }
    if (!ok) continue;
    choose(sc, c);
    return visual_of(dpy, c);
  }
  return NULL;
}

/* Makes a context for the configuration of a visual. shareList, when
 * not NULL, gives its display lists and textures to the new context.
 * The rendering is always direct. */
GLXContext glXCreateContext(Display *dpy, XVisualInfo *vis, GLXContext shareList, Bool direct) {
  (void)direct;
  return new_context(dpy, config_of_visual(dpy, vis), shareList);
}

/* Destroys a context. The context stops being current first. */
void glXDestroyContext(Display *dpy, GLXContext ctx) {
  (void)dpy;
  if (!ctx) return;
  if (current == ctx) {
    sgl_make_current(NULL);
    current = NULL;
    current_dpy = NULL;
  }
  sgl_destroy_context(ctx->ctx);
  free(ctx);
}

/* Makes ctx the current context on drawable. NULL for ctx (and None
 * for drawable) makes no context current. */
Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx) {
  return make_current(dpy, drawable, drawable, ctx);
}

/* Copies the groups of state in mask (the GL_..._BIT values of
 * glPushAttrib) from src to dst. */
void glXCopyContext(Display *dpy, GLXContext src, GLXContext dst, unsigned long mask) {
  (void)dpy;
  if (src && dst) sgl_copy_context(src->ctx, dst->ctx, mask);
}

/* Shows the back buffer of drawable. When the current context draws in
 * it, softgl finishes the drawing first. Then the buffers get the size
 * of the window, if it changed. */
void glXSwapBuffers(Display *dpy, GLXDrawable drawable) {
  glx_drawable *d = find_drawable(dpy, drawable);
  if (!d) return;
  if (current && current->draw == d) {
    sgl_present(current->ctx);
    if (fit_drawable(d)) sgl_set_buffer(current->ctx, d->width, d->height, d->pixels, d->width);
  } else {
    put_image(d);
  }
}

/* Makes a GLX pixmap for an X pixmap: softgl draws into memory, and
 * glFlush, glFinish or glXSwapBuffers copies the frame to the pixmap. */
GLXPixmap glXCreateGLXPixmap(Display *dpy, XVisualInfo *vis, Pixmap pixmap) {
  const struct __GLXFBConfigRec *cfg = config_of_visual(dpy, vis);
  if (!cfg || !add_drawable(dpy, pixmap, pixmap, GLX_PIXMAP_BIT, cfg)) return None;
  return pixmap;
}

/* Destroys a GLX pixmap. The X pixmap stays. */
void glXDestroyGLXPixmap(Display *dpy, GLXPixmap pixmap) { remove_drawable(find_drawable(dpy, pixmap)); }

/* Tells that GLX is available. softgl does not use the GLX extension of
 * the server, so there are no GLX errors or events. */
Bool glXQueryExtension(Display *dpy, int *errorBase, int *eventBase) {
  (void)dpy;
  if (errorBase) *errorBase = 0;
  if (eventBase) *eventBase = 0;
  return True;
}

/* Gives the version of GLX: 1.3. */
Bool glXQueryVersion(Display *dpy, int *major, int *minor) {
  (void)dpy;
  if (major) *major = 1;
  if (minor) *minor = 3;
  return True;
}

/* Tells that the rendering of a context is direct: it always is. */
Bool glXIsDirect(Display *dpy, GLXContext ctx) {
  (void)dpy;
  return ctx ? True : False;
}

/* Gives an attribute of the configuration of a visual. A visual that
 * softgl cannot use gives GLX_USE_GL 0 and GLX_BAD_VISUAL for the
 * other attributes. */
int glXGetConfig(Display *dpy, XVisualInfo *vis, int attrib, int *value) {
  const struct __GLXFBConfigRec *cfg = config_of_visual(dpy, vis);
  if (!cfg) {
    if (attrib == GLX_USE_GL) {
      *value = 0;
      return 0;
    }
    return GLX_BAD_VISUAL;
  }
  if (attrib < GLX_USE_GL || attrib > GLX_ACCUM_ALPHA_SIZE) {
    if (attrib != GLX_SAMPLE_BUFFERS && attrib != GLX_SAMPLES) return GLX_BAD_ATTRIBUTE;
  }
  return config_attrib(cfg, attrib, value);
}

/* Gives the current context, or NULL. */
GLXContext glXGetCurrentContext(void) { return current; }

/* Gives the drawable of the current context, or None. */
GLXDrawable glXGetCurrentDrawable(void) { return current && current->draw ? current->draw->id : None; }

/* Gives the read drawable of the current context, or None. */
GLXDrawable glXGetCurrentReadDrawable(void) { return current && current->draw ? current->read : None; }

/* Gives the display of the current context, or NULL. */
Display *glXGetCurrentDisplay(void) { return current ? current_dpy : NULL; }

/* Waits until OpenGL completes its drawing, before X draws. */
void glXWaitGL(void) {
  if (current) glFinish();
}

/* Waits until X completes its drawing, before OpenGL draws. */
void glXWaitX(void) {
  if (current_dpy) XSync(current_dpy, False);
}

/* Makes the display lists listBase to listBase + count - 1: each one
 * draws a character (first to first + count - 1) of the X font with
 * glBitmap, and moves the raster position by its width. */
void glXUseXFont(Font font, int first, int count, int listBase) {
  Display *dpy = current_dpy;
  XFontStruct *fs;
  Pixmap pm;
  GC gc;
  XGCValues gv;
  int i, maxw, maxh;
  GLubyte *bits;
  if (!dpy || !current || count <= 0) return;
  fs = XQueryFont(dpy, font);
  if (!fs) return;
  maxw = fs->max_bounds.rbearing - fs->min_bounds.lbearing;
  maxh = fs->max_bounds.ascent + fs->max_bounds.descent;
  if (maxw < 1) maxw = 1;
  if (maxh < 1) maxh = 1;
  pm = XCreatePixmap(dpy, RootWindow(dpy, DefaultScreen(dpy)), (unsigned)maxw, (unsigned)maxh, 1);
  gv.font = font;
  gv.foreground = 0;
  gv.background = 0;
  gc = XCreateGC(dpy, pm, GCFont | GCForeground | GCBackground, &gv);
  bits = (GLubyte *)malloc((size_t)((maxw + 7) / 8) * (size_t)maxh);
  if (!bits) {
    XFreeGC(dpy, gc);
    XFreePixmap(dpy, pm);
    XFreeFontInfo(NULL, fs, 1);
    return;
  }
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
  glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
  glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
  glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
  for (i = 0; i < count; i++) {
    unsigned int ch = (unsigned int)(first + i);
    const XCharStruct *cs = &fs->max_bounds;
    int w, h, x, y, stride;
    XImage *img;
    glNewList((GLuint)(listBase + i), GL_COMPILE);
    if (fs->per_char && ch >= fs->min_char_or_byte2 && ch <= fs->max_char_or_byte2)
      cs = &fs->per_char[ch - fs->min_char_or_byte2];
    else if (fs->per_char || ch < fs->min_char_or_byte2 || ch > fs->max_char_or_byte2)
      cs = NULL;
    if (!cs) {
      glEndList();
      continue;
    }
    w = cs->rbearing - cs->lbearing;
    h = cs->ascent + cs->descent;
    if (w <= 0 || h <= 0 || w > maxw || h > maxh) {
      glBitmap(0, 0, 0, 0, (GLfloat)cs->width, 0, NULL);
      glEndList();
      continue;
    }
    /* Draw the character in the pixmap, then read it back. */
    XSetForeground(dpy, gc, 0);
    XFillRectangle(dpy, pm, gc, 0, 0, (unsigned)maxw, (unsigned)maxh);
    XSetForeground(dpy, gc, 1);
    {
      char c8 = (char)ch;
      XDrawString(dpy, pm, gc, -cs->lbearing, cs->ascent, &c8, 1);
    }
    img = XGetImage(dpy, pm, 0, 0, (unsigned)w, (unsigned)h, 1, XYPixmap);
    stride = (w + 7) / 8;
    memset(bits, 0, (size_t)stride * (size_t)h);
    if (img) {
      /* glBitmap takes the bottom row first. */
      for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
          if (XGetPixel(img, x, y)) bits[(size_t)(h - 1 - y) * (size_t)stride + (size_t)(x / 8)] |= (GLubyte)(0x80 >> (x % 8));
      XDestroyImage(img);
    }
    glBitmap(w, h, (GLfloat)-cs->lbearing, (GLfloat)cs->descent, (GLfloat)cs->width, 0, bits);
    glEndList();
  }
  glPopClientAttrib();
  free(bits);
  XFreeGC(dpy, gc);
  XFreePixmap(dpy, pm);
  XFreeFontInfo(NULL, fs, 1);
}

/* The extension string of GLX. */
static const char glx_extensions[] = "GLX_ARB_get_proc_address";

/* Gives the GLX extensions of a screen. */
const char *glXQueryExtensionsString(Display *dpy, int screen) {
  (void)dpy, (void)screen;
  return glx_extensions;
}

/* Gives the vendor, the version or the extensions of the server side
 * of GLX: in softgl, the same as the client side. */
const char *glXQueryServerString(Display *dpy, int screen, int name) {
  (void)screen;
  return glXGetClientString(dpy, name);
}

/* Gives the vendor, the version or the extensions of the client side
 * of GLX. */
const char *glXGetClientString(Display *dpy, int name) {
  (void)dpy;
  switch (name) {
    case GLX_VENDOR: return "clang-retro softgl";
    case GLX_VERSION: return "1.3";
    case GLX_EXTENSIONS: return glx_extensions;
    default: return NULL;
  }
}

/* Tells if configuration c has all the attributes of a GLX 1.3 list
 * (pairs of an attribute and a value, which ends with None). */
static int config_matches(const struct __GLXFBConfigRec *c, const int *attribList) {
  int i;
  int render = GLX_RGBA_BIT, dbl = (int)GLX_DONT_CARE;
  for (i = 0; attribList && attribList[i] != None; i += 2) {
    int a = attribList[i], want = attribList[i + 1], have = 0;
    if (want == (int)GLX_DONT_CARE) continue;
    switch (a) {
      case GLX_RENDER_TYPE: render = want; break;
      case GLX_DOUBLEBUFFER: dbl = want; break;
      case GLX_DRAWABLE_TYPE:
        config_attrib(c, a, &have);
        if ((have & want) != want) return 0;
        break;
      case GLX_X_VISUAL_TYPE: case GLX_CONFIG_CAVEAT: case GLX_TRANSPARENT_TYPE: case GLX_LEVEL:
      case GLX_FBCONFIG_ID: case GLX_STEREO: case GLX_X_RENDERABLE:
        if (config_attrib(c, a, &have) || have != want) return 0;
        break;
      case GLX_BUFFER_SIZE: case GLX_AUX_BUFFERS: case GLX_RED_SIZE: case GLX_GREEN_SIZE: case GLX_BLUE_SIZE:
      case GLX_ALPHA_SIZE: case GLX_DEPTH_SIZE: case GLX_STENCIL_SIZE: case GLX_ACCUM_RED_SIZE:
      case GLX_ACCUM_GREEN_SIZE: case GLX_ACCUM_BLUE_SIZE: case GLX_ACCUM_ALPHA_SIZE: case GLX_SAMPLE_BUFFERS:
      case GLX_SAMPLES:
        if (config_attrib(c, a, &have) || have < want) return 0;
        break;
      default: break;
    }
  }
  if (!(render & (c->rgba ? GLX_RGBA_BIT : GLX_COLOR_INDEX_BIT))) return 0;
  if (dbl != (int)GLX_DONT_CARE && (dbl != 0) != (c->dbl != 0)) return 0;
  return 1;
}

/* Gives the configurations of a screen that have the attributes of
 * attribList, as an array that XFree frees, or NULL. */
GLXFBConfig *glXChooseFBConfig(Display *dpy, int screen, const int *attribList, int *nitems) {
  screen_configs *sc = configs_of(dpy, screen);
  GLXFBConfig *list;
  int i, n = 0;
  if (nitems) *nitems = 0;
  if (!sc || sc->count == 0) return NULL;
  list = (GLXFBConfig *)malloc(sizeof *list * (size_t)sc->count);
  if (!list) return NULL;
  for (i = 0; i < sc->count; i++)
    if (config_matches(&sc->cfg[i], attribList)) list[n++] = &sc->cfg[i];
  if (n == 0) {
    free(list);
    return NULL;
  }
  if (nitems) *nitems = n;
  return list;
}

/* Gives all the configurations of a screen, as an array that XFree
 * frees, or NULL. */
GLXFBConfig *glXGetFBConfigs(Display *dpy, int screen, int *nelements) {
  return glXChooseFBConfig(dpy, screen, NULL, nelements);
}

/* Gives an attribute of a configuration. */
int glXGetFBConfigAttrib(Display *dpy, GLXFBConfig config, int attribute, int *value) {
  (void)dpy;
  if (!config) return GLX_BAD_VALUE;
  return config_attrib(config, attribute, value);
}

/* Gives the X visual of a configuration (free it with XFree). */
XVisualInfo *glXGetVisualFromFBConfig(Display *dpy, GLXFBConfig config) {
  screen_configs *sc;
  if (!config) return NULL;
  sc = configs_of(dpy, config->screen);
  if (sc) choose(sc, config);
  return visual_of(dpy, config);
}

/* Makes a GLX window for an X window. The id is the id of the X
 * window. */
GLXWindow glXCreateWindow(Display *dpy, GLXFBConfig config, Window win, const int *attribList) {
  glx_drawable *d;
  (void)attribList;
  if (!config) return None;
  d = find_drawable(dpy, win);
  if (d) {
    d->cfg = config;
    return win;
  }
  return add_drawable(dpy, win, win, GLX_WINDOW, config) ? win : None;
}

/* Destroys a GLX window. The X window stays. */
void glXDestroyWindow(Display *dpy, GLXWindow win) { remove_drawable(find_drawable(dpy, win)); }

/* Makes a GLX pixmap for an X pixmap (GLX 1.3). */
GLXPixmap glXCreatePixmap(Display *dpy, GLXFBConfig config, Pixmap pixmap, const int *attribList) {
  (void)attribList;
  if (!config || !add_drawable(dpy, pixmap, pixmap, GLX_PIXMAP_BIT, config)) return None;
  return pixmap;
}

/* Destroys a GLX pixmap (GLX 1.3). */
void glXDestroyPixmap(Display *dpy, GLXPixmap pixmap) { remove_drawable(find_drawable(dpy, pixmap)); }

/* Makes a pbuffer: a drawable in memory only. GLX_PBUFFER_WIDTH and
 * GLX_PBUFFER_HEIGHT in attribList give its size. */
GLXPbuffer glXCreatePbuffer(Display *dpy, GLXFBConfig config, const int *attribList) {
  int i, w = 0, h = 0;
  glx_drawable *d;
  XID id;
  if (!config) return None;
  for (i = 0; attribList && attribList[i] != None; i += 2) {
    if (attribList[i] == GLX_PBUFFER_WIDTH) w = attribList[i + 1];
    if (attribList[i] == GLX_PBUFFER_HEIGHT) h = attribList[i + 1];
  }
  if (w < 0 || h < 0 || w > 4096 || h > 4096) return None;
  id = XAllocID(dpy);
  d = add_drawable(dpy, id, 0, GLX_PBUFFER, config);
  if (!d) return None;
  if (!size_buffer(d, w, h)) {
    remove_drawable(d);
    return None;
  }
  return id;
}

/* Destroys a pbuffer. */
void glXDestroyPbuffer(Display *dpy, GLXPbuffer pbuf) { remove_drawable(find_drawable(dpy, pbuf)); }

/* Gives an attribute of a drawable. */
void glXQueryDrawable(Display *dpy, GLXDrawable draw, int attribute, unsigned int *value) {
  glx_drawable *d = find_drawable(dpy, draw);
  if (!d || !value) return;
  if (d->target) fit_drawable(d);
  switch (attribute) {
    case GLX_WIDTH: *value = (unsigned)d->width; break;
    case GLX_HEIGHT: *value = (unsigned)d->height; break;
    case GLX_PRESERVED_CONTENTS: *value = 1; break;
    case GLX_LARGEST_PBUFFER: *value = 0; break;
    case GLX_FBCONFIG_ID: *value = (unsigned)d->cfg->id; break;
    default: break;
  }
}

/* Makes a context for a configuration (GLX 1.3). */
GLXContext glXCreateNewContext(Display *dpy, GLXFBConfig config, int renderType, GLXContext shareList,
                               Bool direct) {
  (void)direct;
  if (!config || (renderType == GLX_RGBA_TYPE) != (config->rgba != 0)) return NULL;
  return new_context(dpy, config, shareList);
}

/* Makes ctx the current context on draw (GLX 1.3). softgl reads from
 * draw: read must be draw. */
Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx) {
  if (ctx && read != draw) return False;
  return make_current(dpy, draw, read, ctx);
}

/* Gives an attribute of a context. */
int glXQueryContext(Display *dpy, GLXContext ctx, int attribute, int *value) {
  (void)dpy;
  if (!ctx) return GLX_BAD_CONTEXT;
  switch (attribute) {
    case GLX_FBCONFIG_ID: *value = ctx->cfg->id; return 0;
    case GLX_RENDER_TYPE: *value = ctx->cfg->rgba ? GLX_RGBA_TYPE : GLX_COLOR_INDEX_TYPE; return 0;
    case GLX_SCREEN: *value = ctx->cfg->screen; return 0;
    default: return GLX_BAD_ATTRIBUTE;
  }
}

/* Keeps the GLX events that a drawable selects. softgl sends no GLX
 * events: a pbuffer is never clobbered. */
void glXSelectEvent(Display *dpy, GLXDrawable draw, unsigned long eventMask) {
  glx_drawable *d = find_drawable(dpy, draw);
  if (d) d->event_mask = eventMask;
}

/* Gives the GLX events that a drawable selects. */
void glXGetSelectedEvent(Display *dpy, GLXDrawable draw, unsigned long *eventMask) {
  glx_drawable *d = find_drawable(dpy, draw);
  if (eventMask) *eventMask = d ? d->event_mask : 0;
}

/* The GLX calls by name, for glXGetProcAddress. */
static const struct {
  const char *name;
  __GLXextFuncPtr proc;
} glx_procs[] = {
    {"glXChooseVisual", (__GLXextFuncPtr)glXChooseVisual},
    {"glXCreateContext", (__GLXextFuncPtr)glXCreateContext},
    {"glXDestroyContext", (__GLXextFuncPtr)glXDestroyContext},
    {"glXMakeCurrent", (__GLXextFuncPtr)glXMakeCurrent},
    {"glXCopyContext", (__GLXextFuncPtr)glXCopyContext},
    {"glXSwapBuffers", (__GLXextFuncPtr)glXSwapBuffers},
    {"glXCreateGLXPixmap", (__GLXextFuncPtr)glXCreateGLXPixmap},
    {"glXDestroyGLXPixmap", (__GLXextFuncPtr)glXDestroyGLXPixmap},
    {"glXQueryExtension", (__GLXextFuncPtr)glXQueryExtension},
    {"glXQueryVersion", (__GLXextFuncPtr)glXQueryVersion},
    {"glXIsDirect", (__GLXextFuncPtr)glXIsDirect},
    {"glXGetConfig", (__GLXextFuncPtr)glXGetConfig},
    {"glXGetCurrentContext", (__GLXextFuncPtr)glXGetCurrentContext},
    {"glXGetCurrentDrawable", (__GLXextFuncPtr)glXGetCurrentDrawable},
    {"glXWaitGL", (__GLXextFuncPtr)glXWaitGL},
    {"glXWaitX", (__GLXextFuncPtr)glXWaitX},
    {"glXUseXFont", (__GLXextFuncPtr)glXUseXFont},
    {"glXQueryExtensionsString", (__GLXextFuncPtr)glXQueryExtensionsString},
    {"glXQueryServerString", (__GLXextFuncPtr)glXQueryServerString},
    {"glXGetClientString", (__GLXextFuncPtr)glXGetClientString},
    {"glXGetCurrentDisplay", (__GLXextFuncPtr)glXGetCurrentDisplay},
    {"glXChooseFBConfig", (__GLXextFuncPtr)glXChooseFBConfig},
    {"glXGetFBConfigs", (__GLXextFuncPtr)glXGetFBConfigs},
    {"glXGetFBConfigAttrib", (__GLXextFuncPtr)glXGetFBConfigAttrib},
    {"glXGetVisualFromFBConfig", (__GLXextFuncPtr)glXGetVisualFromFBConfig},
    {"glXCreateWindow", (__GLXextFuncPtr)glXCreateWindow},
    {"glXDestroyWindow", (__GLXextFuncPtr)glXDestroyWindow},
    {"glXCreatePixmap", (__GLXextFuncPtr)glXCreatePixmap},
    {"glXDestroyPixmap", (__GLXextFuncPtr)glXDestroyPixmap},
    {"glXCreatePbuffer", (__GLXextFuncPtr)glXCreatePbuffer},
    {"glXDestroyPbuffer", (__GLXextFuncPtr)glXDestroyPbuffer},
    {"glXQueryDrawable", (__GLXextFuncPtr)glXQueryDrawable},
    {"glXCreateNewContext", (__GLXextFuncPtr)glXCreateNewContext},
    {"glXMakeContextCurrent", (__GLXextFuncPtr)glXMakeContextCurrent},
    {"glXGetCurrentReadDrawable", (__GLXextFuncPtr)glXGetCurrentReadDrawable},
    {"glXQueryContext", (__GLXextFuncPtr)glXQueryContext},
    {"glXSelectEvent", (__GLXextFuncPtr)glXSelectEvent},
    {"glXGetSelectedEvent", (__GLXextFuncPtr)glXGetSelectedEvent},
    {"glXGetProcAddressARB", (__GLXextFuncPtr)glXGetProcAddressARB},
    {"glXGetProcAddress", (__GLXextFuncPtr)glXGetProcAddress},
};

/* Gives a GL or GLX function by name, or NULL. The GL functions are
 * those of sgl_get_proc: the extensions, and the core functions by
 * their names. */
__GLXextFuncPtr glXGetProcAddressARB(const GLubyte *procName) {
  const char *name = (const char *)procName;
  size_t i;
  if (!name) return NULL;
  for (i = 0; i < sizeof glx_procs / sizeof glx_procs[0]; i++)
    if (strcmp(glx_procs[i].name, name) == 0) return glx_procs[i].proc;
  return (__GLXextFuncPtr)sgl_get_proc(name);
}

/* Gives a GL or GLX function by name, or NULL (GLX 1.4). */
__GLXextFuncPtr glXGetProcAddress(const GLubyte *procName) { return glXGetProcAddressARB(procName); }
