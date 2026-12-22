/* egl.c - EGL 1.4 for the software OpenGL: the display, the configs,
 * the window and pbuffer surfaces and the OpenGL ES and OpenGL
 * contexts.
 *
 * There is one display. Each surface is memory of 0xAARRGGBB pixels that
 * the context draws into (sgl_set_buffer). A window surface gives its
 * memory to the present function of its struct sgl_egl_window at
 * eglSwapBuffers. The memory is not changed by the swap, thus the swap
 * behavior is EGL_BUFFER_PRESERVED.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include <EGL/egl.h>

#include "sgl.h"

/* The values that mark the objects of EGL, to find bad handles. */
#define SURFACE_MAGIC 0x45474C53u
#define CONTEXT_MAGIC 0x45474C43u

/* The largest pbuffer side (the limit of sgl_set_buffer). */
#define MAX_PBUFFER 16384

/* A config: its id, the sizes of the color components, and if it has
 * depth, stencil and multisample buffers. */
typedef struct egl_config {
  EGLint id;
  EGLint red, green, blue, alpha;
  int depth, stencil, samples;
} egl_config;

/* The configs, in the order of eglGetConfigs. */
static const egl_config configs[] = {
    {1, 8, 8, 8, 8, 1, 1, 0},
    {2, 8, 8, 8, 8, 0, 0, 0},
    {3, 8, 8, 8, 0, 1, 1, 0},
    {4, 8, 8, 8, 8, 1, 1, 4},
};
#define NCONFIGS ((int)(sizeof configs / sizeof configs[0]))

/* The APIs that the configs can make contexts for. */
#define RENDERABLE (EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_BIT)

/* A surface. */
typedef struct egl_surface {
  unsigned magic;
  const egl_config *config;
  struct sgl_egl_window *win; /* NULL for a pbuffer */
  int width, height;
  uint32_t *pixels;
  int current;                /* the number of threads that have it current */
  int doomed;                 /* destroyed while current: freed when released */
  EGLint swap_behavior;
  struct egl_surface *next;
} egl_surface;

/* A context. */
typedef struct egl_context {
  unsigned magic;
  const egl_config *config;
  sgl_context *ctx;
  EGLenum api;                /* EGL_OPENGL_ES_API or EGL_OPENGL_API */
  EGLint version;             /* the OpenGL ES version, 1 or 2 */
  int current;
  int doomed;
  struct egl_context *next;
} egl_context;

/* The display. */
static struct {
  int initialized;
  egl_surface *surfaces;
  egl_context *contexts;
} display;

/* The state of each thread. */
static SGL_THREAD EGLint thread_error = EGL_SUCCESS;
static SGL_THREAD EGLenum thread_api = EGL_OPENGL_ES_API;
static SGL_THREAD egl_context *cur_context;
static SGL_THREAD egl_surface *cur_draw, *cur_read;

/* Records error e for the thread and gives value v, for the returns. */
#define FAIL(e, v) (thread_error = (e), (v))

/* Gives the depth bits of a config. */
static EGLint depth_size(const egl_config *c) { return c->depth ? (sgl_depth_bits() == 16 ? 16 : 24) : 0; }

/* Tells if dpy is the display, and records the error when it is not or
 * when it is not initialized and init is required. */
static int good_display(EGLDisplay dpy, int init) {
  if (dpy != (EGLDisplay)&display) return FAIL(EGL_BAD_DISPLAY, 0);
  if (init && !display.initialized) return FAIL(EGL_NOT_INITIALIZED, 0);
  return 1;
}

/* Gives the config of a handle, or NULL with EGL_BAD_CONFIG. */
static const egl_config *find_config(EGLConfig config) {
  const egl_config *c = (const egl_config *)config;
  if (c < configs || c >= configs + NCONFIGS) return FAIL(EGL_BAD_CONFIG, (const egl_config *)NULL);
  return c;
}

/* Gives the surface of a handle, or NULL with EGL_BAD_SURFACE. */
static egl_surface *find_surface(EGLSurface surface) {
  egl_surface *s;
  for (s = display.surfaces; s; s = s->next)
    if ((EGLSurface)s == surface && s->magic == SURFACE_MAGIC && !s->doomed) return s;
  return FAIL(EGL_BAD_SURFACE, (egl_surface *)NULL);
}

/* Gives the context of a handle, or NULL with EGL_BAD_CONTEXT. */
static egl_context *find_context(EGLContext context) {
  egl_context *k;
  for (k = display.contexts; k; k = k->next)
    if ((EGLContext)k == context && k->magic == CONTEXT_MAGIC && !k->doomed) return k;
  return FAIL(EGL_BAD_CONTEXT, (egl_context *)NULL);
}

/* Gives the value of attribute a of config c, or 0 with
 * EGL_BAD_ATTRIBUTE for an unknown attribute. */
static int config_attrib(const egl_config *c, EGLint a, EGLint *v) {
  switch (a) {
    case EGL_BUFFER_SIZE: *v = c->red + c->green + c->blue + c->alpha; break;
    case EGL_RED_SIZE: *v = c->red; break;
    case EGL_GREEN_SIZE: *v = c->green; break;
    case EGL_BLUE_SIZE: *v = c->blue; break;
    case EGL_ALPHA_SIZE: *v = c->alpha; break;
    case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE: case EGL_LEVEL: case EGL_NATIVE_VISUAL_ID: *v = 0; break;
    case EGL_DEPTH_SIZE: *v = depth_size(c); break;
    case EGL_STENCIL_SIZE: *v = c->stencil ? 8 : 0; break;
    case EGL_SAMPLES: *v = c->samples; break;
    case EGL_SAMPLE_BUFFERS: *v = c->samples ? 1 : 0; break;
    case EGL_CONFIG_ID: *v = c->id; break;
    case EGL_CONFIG_CAVEAT: case EGL_NATIVE_VISUAL_TYPE: case EGL_TRANSPARENT_TYPE: *v = EGL_NONE; break;
    case EGL_TRANSPARENT_RED_VALUE: case EGL_TRANSPARENT_GREEN_VALUE: case EGL_TRANSPARENT_BLUE_VALUE: *v = 0; break;
    case EGL_COLOR_BUFFER_TYPE: *v = EGL_RGB_BUFFER; break;
    case EGL_SURFACE_TYPE: *v = EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_SWAP_BEHAVIOR_PRESERVED_BIT; break;
    case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: *v = RENDERABLE; break;
    case EGL_NATIVE_RENDERABLE: case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: *v = EGL_FALSE; break;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: *v = MAX_PBUFFER; break;
    case EGL_MAX_PBUFFER_PIXELS: *v = MAX_PBUFFER * MAX_PBUFFER; break;
    case EGL_MIN_SWAP_INTERVAL: *v = 0; break;
    case EGL_MAX_SWAP_INTERVAL: *v = 1; break;
    default: return FAIL(EGL_BAD_ATTRIBUTE, 0);
  }
  return 1;
}

/* eglGetError: gives the last error of the thread and clears it. */
EGLint EGLAPIENTRY eglGetError(void) {
  EGLint e = thread_error;
  thread_error = EGL_SUCCESS;
  return e;
}

/* eglGetDisplay: gives the display. All the native displays are the
 * same display. */
EGLDisplay EGLAPIENTRY eglGetDisplay(EGLNativeDisplayType display_id) {
  (void)display_id;
  return (EGLDisplay)&display;
}

/* eglInitialize: starts EGL on the display, and gives the version 1.4. */
EGLBoolean EGLAPIENTRY eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor) {
  if (!good_display(dpy, 0)) return EGL_FALSE;
  display.initialized = 1;
  if (major) *major = 1;
  if (minor) *minor = 4;
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglTerminate: stops EGL on the display. The surfaces and contexts that
 * are not current are freed; the others are freed when they are no
 * longer current. */
EGLBoolean EGLAPIENTRY eglTerminate(EGLDisplay dpy) {
  egl_surface *s;
  egl_context *k;
  if (!good_display(dpy, 0)) return EGL_FALSE;
  for (s = display.surfaces; s; s = s->next)
    if (!s->doomed) eglDestroySurface(dpy, (EGLSurface)s);
  for (k = display.contexts; k; k = k->next)
    if (!k->doomed) eglDestroyContext(dpy, (EGLContext)k);
  display.initialized = 0;
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglQueryString: gives the vendor, the version, the extensions or the
 * client APIs. */
const char *EGLAPIENTRY eglQueryString(EGLDisplay dpy, EGLint name) {
  if (!good_display(dpy, 1)) return NULL;
  switch (name) {
    case EGL_VENDOR: return "clang-retro";
    case EGL_VERSION: return "1.4 softgl";
    case EGL_EXTENSIONS: return "";
    case EGL_CLIENT_APIS: return "OpenGL_ES OpenGL";
    default: return FAIL(EGL_BAD_PARAMETER, (const char *)NULL);
  }
}

/* eglGetConfigs: gives the configs. */
EGLBoolean EGLAPIENTRY eglGetConfigs(EGLDisplay dpy, EGLConfig *out, EGLint config_size, EGLint *num_config) {
  int i, n = 0;
  if (!good_display(dpy, 1)) return EGL_FALSE;
  if (!num_config) return FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
  for (i = 0; i < NCONFIGS; i++) {
    if (out && n >= config_size) break;
    if (out) out[n] = (EGLConfig)&configs[i];
    n++;
  }
  *num_config = n;
  return EGL_TRUE;
}

/* The requested color sizes of the eglChooseConfig that is sorting. The
 * configs with more bits of those components come first. */
static EGLint want_rgba[4];

/* Gives the bits of config c in the color components that the caller
 * asked for. */
static EGLint wanted_bits(const egl_config *c) {
  return (want_rgba[0] > 0 ? c->red : 0) + (want_rgba[1] > 0 ? c->green : 0) + (want_rgba[2] > 0 ? c->blue : 0) +
         (want_rgba[3] > 0 ? c->alpha : 0);
}

/* Compares two configs in the sort order of eglChooseConfig. */
static int compare_configs(const void *pa, const void *pb) {
  const egl_config *a = *(const egl_config *const *)pa, *b = *(const egl_config *const *)pb;
  EGLint d;
  if ((d = wanted_bits(b) - wanted_bits(a)) != 0) return d;
  if ((d = (a->red + a->green + a->blue + a->alpha) - (b->red + b->green + b->blue + b->alpha)) != 0) return d;
  if ((d = a->samples - b->samples) != 0) return d;
  if ((d = a->depth - b->depth) != 0) return d;
  if ((d = a->stencil - b->stencil) != 0) return d;
  return a->id - b->id;
}

/* Tells if attribute a with the value want matches the value have of a
 * config: at least, an exact value or a mask, as EGL tells. */
static int match(EGLint a, EGLint want, EGLint have) {
  if (want == EGL_DONT_CARE) return 1;
  switch (a) {
    case EGL_SURFACE_TYPE: case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: return (have & want) == want;
    case EGL_BUFFER_SIZE: case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: case EGL_ALPHA_SIZE:
    case EGL_DEPTH_SIZE: case EGL_STENCIL_SIZE: case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS:
    case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE:
      return have >= want;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: case EGL_MAX_PBUFFER_PIXELS:
    case EGL_NATIVE_VISUAL_ID: case EGL_MATCH_NATIVE_PIXMAP:
      return 1; /* EGL ignores these */
    default: return have == want;
  }
}

/* eglChooseConfig: gives the configs that match the attributes, in the
 * sort order of EGL. */
EGLBoolean EGLAPIENTRY eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list, EGLConfig *out, EGLint config_size,
                                       EGLint *num_config) {
  /* The attributes and their values: the defaults, then the list. */
  EGLint keys[64], vals[64];
  const egl_config *found[NCONFIGS];
  int nk = 0, i, j, n = 0, by_id = 0;
  EGLint id = EGL_DONT_CARE;
  if (!good_display(dpy, 1)) return EGL_FALSE;
  if (!num_config) return FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
  keys[nk] = EGL_SURFACE_TYPE, vals[nk++] = EGL_WINDOW_BIT;
  keys[nk] = EGL_RENDERABLE_TYPE, vals[nk++] = EGL_OPENGL_ES_BIT;
  keys[nk] = EGL_COLOR_BUFFER_TYPE, vals[nk++] = EGL_RGB_BUFFER;
  memset(want_rgba, 0, sizeof want_rgba);
  for (i = 0; attrib_list && attrib_list[i] != EGL_NONE; i += 2) {
    EGLint a = attrib_list[i], v = attrib_list[i + 1], dummy;
    if (a == EGL_CONFIG_ID) {
      id = v;
      by_id = v != EGL_DONT_CARE;
      continue;
    }
    if (!config_attrib(&configs[0], a, &dummy) && a != EGL_MATCH_NATIVE_PIXMAP) return EGL_FALSE;
    if (a == EGL_RED_SIZE) want_rgba[0] = v;
    if (a == EGL_GREEN_SIZE) want_rgba[1] = v;
    if (a == EGL_BLUE_SIZE) want_rgba[2] = v;
    if (a == EGL_ALPHA_SIZE) want_rgba[3] = v;
    for (j = 0; j < nk && keys[j] != a; j++) {
    }
    if (j == nk) {
      if (nk == 64) return FAIL(EGL_BAD_ATTRIBUTE, EGL_FALSE);
      nk++;
    }
    keys[j] = a;
    vals[j] = v;
  }
  for (i = 0; i < NCONFIGS; i++) {
    int ok = 1;
    if (by_id) {
      ok = configs[i].id == id;
    } else {
      for (j = 0; j < nk && ok; j++) {
        EGLint have = 0;
        if (keys[j] != EGL_MATCH_NATIVE_PIXMAP) config_attrib(&configs[i], keys[j], &have);
        ok = match(keys[j], vals[j], have);
      }
    }
    if (ok) found[n++] = &configs[i];
  }
  qsort(found, (size_t)n, sizeof found[0], compare_configs);
  if (out) {
    if (n > config_size) n = config_size < 0 ? 0 : config_size;
    for (i = 0; i < n; i++) out[i] = (EGLConfig)found[i];
  }
  *num_config = n;
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglGetConfigAttrib: gives an attribute of a config. */
EGLBoolean EGLAPIENTRY eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint *value) {
  const egl_config *c;
  if (!good_display(dpy, 1) || !(c = find_config(config))) return EGL_FALSE;
  return config_attrib(c, attribute, value) ? EGL_TRUE : EGL_FALSE;
}

/* Gives surface s memory of w x h pixels, and keeps the old picture when
 * the size does not change. Gives 0 when there is no memory. */
static int size_surface(egl_surface *s, int w, int h) {
  uint32_t *p;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (s->pixels && s->width == w && s->height == h) return 1;
  p = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof *p);
  if (!p) return 0;
  free(s->pixels);
  s->pixels = p;
  s->width = w;
  s->height = h;
  return 1;
}

/* Makes a surface of config c for window win (NULL for a pbuffer) of
 * w x h pixels. */
static EGLSurface new_surface(const egl_config *c, struct sgl_egl_window *win, int w, int h) {
  egl_surface *s = (egl_surface *)calloc(1, sizeof *s);
  if (!s || !size_surface(s, w, h)) {
    free(s);
    return FAIL(EGL_BAD_ALLOC, EGL_NO_SURFACE);
  }
  s->magic = SURFACE_MAGIC;
  s->config = c;
  s->win = win;
  s->swap_behavior = EGL_BUFFER_PRESERVED;
  s->next = display.surfaces;
  display.surfaces = s;
  thread_error = EGL_SUCCESS;
  return (EGLSurface)s;
}

/* eglCreateWindowSurface: makes a surface for a struct sgl_egl_window.
 * The window must have a present function. */
EGLSurface EGLAPIENTRY eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win,
                                              const EGLint *attrib_list) {
  const egl_config *c;
  int i;
  if (!good_display(dpy, 1) || !(c = find_config(config))) return EGL_NO_SURFACE;
  if (!win || !win->present || win->width < 1 || win->height < 1 || win->width > MAX_PBUFFER ||
      win->height > MAX_PBUFFER)
    return FAIL(EGL_BAD_NATIVE_WINDOW, EGL_NO_SURFACE);
  for (i = 0; attrib_list && attrib_list[i] != EGL_NONE; i += 2) {
    if (attrib_list[i] != EGL_RENDER_BUFFER) return FAIL(EGL_BAD_ATTRIBUTE, EGL_NO_SURFACE);
    if (attrib_list[i + 1] != EGL_BACK_BUFFER) return FAIL(EGL_BAD_MATCH, EGL_NO_SURFACE);
  }
  return new_surface(c, win, win->width, win->height);
}

/* eglCreatePbufferSurface: makes a surface in memory of EGL_WIDTH x
 * EGL_HEIGHT pixels. */
EGLSurface EGLAPIENTRY eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint *attrib_list) {
  const egl_config *c;
  EGLint w = 0, h = 0, largest = EGL_FALSE;
  int i;
  if (!good_display(dpy, 1) || !(c = find_config(config))) return EGL_NO_SURFACE;
  for (i = 0; attrib_list && attrib_list[i] != EGL_NONE; i += 2) {
    EGLint v = attrib_list[i + 1];
    switch (attrib_list[i]) {
      case EGL_WIDTH: w = v; break;
      case EGL_HEIGHT: h = v; break;
      case EGL_LARGEST_PBUFFER: largest = v; break;
      case EGL_TEXTURE_FORMAT: case EGL_TEXTURE_TARGET:
        if (v != EGL_NO_TEXTURE) return FAIL(EGL_BAD_MATCH, EGL_NO_SURFACE);
        break;
      case EGL_MIPMAP_TEXTURE: case EGL_VG_COLORSPACE: case EGL_VG_ALPHA_FORMAT: break;
      default: return FAIL(EGL_BAD_ATTRIBUTE, EGL_NO_SURFACE);
    }
  }
  if (w < 0 || h < 0) return FAIL(EGL_BAD_PARAMETER, EGL_NO_SURFACE);
  if (w > MAX_PBUFFER || h > MAX_PBUFFER) {
    if (!largest) return FAIL(EGL_BAD_ALLOC, EGL_NO_SURFACE);
    if (w > MAX_PBUFFER) w = MAX_PBUFFER;
    if (h > MAX_PBUFFER) h = MAX_PBUFFER;
  }
  return new_surface(c, NULL, w, h);
}

/* eglCreatePixmapSurface: softgl has no native pixmaps. */
EGLSurface EGLAPIENTRY eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig config, EGLNativePixmapType pixmap,
                                              const EGLint *attrib_list) {
  (void)pixmap;
  (void)attrib_list;
  if (!good_display(dpy, 1) || !find_config(config)) return EGL_NO_SURFACE;
  return FAIL(EGL_BAD_NATIVE_PIXMAP, EGL_NO_SURFACE);
}

/* Frees surface s and removes it from the display. */
static void free_surface(egl_surface *s) {
  egl_surface **pp;
  for (pp = &display.surfaces; *pp; pp = &(*pp)->next)
    if (*pp == s) {
      *pp = s->next;
      break;
    }
  s->magic = 0;
  free(s->pixels);
  free(s);
}

/* eglDestroySurface: destroys a surface, at once or when it is no longer
 * current. */
EGLBoolean EGLAPIENTRY eglDestroySurface(EGLDisplay dpy, EGLSurface surface) {
  egl_surface *s;
  if (!good_display(dpy, 1) || !(s = find_surface(surface))) return EGL_FALSE;
  if (s->current)
    s->doomed = 1;
  else
    free_surface(s);
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglQuerySurface: gives an attribute of a surface. */
EGLBoolean EGLAPIENTRY eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint *value) {
  egl_surface *s;
  if (!good_display(dpy, 1) || !(s = find_surface(surface))) return EGL_FALSE;
  switch (attribute) {
    case EGL_WIDTH: *value = s->width; break;
    case EGL_HEIGHT: *value = s->height; break;
    case EGL_CONFIG_ID: *value = s->config->id; break;
    case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
    case EGL_SWAP_BEHAVIOR: *value = s->swap_behavior; break;
    case EGL_LARGEST_PBUFFER: case EGL_MIPMAP_TEXTURE: case EGL_MIPMAP_LEVEL: *value = 0; break;
    case EGL_TEXTURE_FORMAT: case EGL_TEXTURE_TARGET: *value = EGL_NO_TEXTURE; break;
    case EGL_HORIZONTAL_RESOLUTION: case EGL_VERTICAL_RESOLUTION: *value = EGL_UNKNOWN; break;
    case EGL_PIXEL_ASPECT_RATIO: *value = EGL_DISPLAY_SCALING; break;
    case EGL_MULTISAMPLE_RESOLVE: *value = EGL_MULTISAMPLE_RESOLVE_DEFAULT; break;
    case EGL_VG_COLORSPACE: *value = EGL_VG_COLORSPACE_sRGB; break;
    case EGL_VG_ALPHA_FORMAT: *value = EGL_VG_ALPHA_FORMAT_NONPRE; break;
    default: return FAIL(EGL_BAD_ATTRIBUTE, EGL_FALSE);
  }
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglSurfaceAttrib: sets an attribute of a surface. The swap behavior is
 * kept; the picture stays after a swap in both modes. */
EGLBoolean EGLAPIENTRY eglSurfaceAttrib(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint value) {
  egl_surface *s;
  if (!good_display(dpy, 1) || !(s = find_surface(surface))) return EGL_FALSE;
  switch (attribute) {
    case EGL_SWAP_BEHAVIOR:
      if (value != EGL_BUFFER_PRESERVED && value != EGL_BUFFER_DESTROYED) return FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
      s->swap_behavior = value;
      break;
    case EGL_MIPMAP_LEVEL: break;
    case EGL_MULTISAMPLE_RESOLVE:
      if (value != EGL_MULTISAMPLE_RESOLVE_DEFAULT) return FAIL(EGL_BAD_MATCH, EGL_FALSE);
      break;
    default: return FAIL(EGL_BAD_ATTRIBUTE, EGL_FALSE);
  }
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglBindAPI: sets the API of the contexts that the thread makes. */
EGLBoolean EGLAPIENTRY eglBindAPI(EGLenum api) {
  if (api != EGL_OPENGL_ES_API && api != EGL_OPENGL_API) return FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
  thread_api = api;
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglQueryAPI: gives the API of eglBindAPI. */
EGLenum EGLAPIENTRY eglQueryAPI(void) { return thread_api; }

/* eglWaitClient: finishes the drawing of the current context. softgl
 * draws before each call returns, other than the work of a back end. */
EGLBoolean EGLAPIENTRY eglWaitClient(void) {
  if (cur_context) sgl_Finish();
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglWaitGL: as eglWaitClient. */
EGLBoolean EGLAPIENTRY eglWaitGL(void) { return eglWaitClient(); }

/* eglWaitNative: there is no native drawing to wait for. */
EGLBoolean EGLAPIENTRY eglWaitNative(EGLint engine) {
  if (engine != EGL_CORE_NATIVE_ENGINE) return FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglCreatePbufferFromClientBuffer: there are no client buffers (OpenVG
 * images). */
EGLSurface EGLAPIENTRY eglCreatePbufferFromClientBuffer(EGLDisplay dpy, EGLenum buftype, EGLClientBuffer buffer,
                                                        EGLConfig config, const EGLint *attrib_list) {
  (void)buftype;
  (void)buffer;
  (void)config;
  (void)attrib_list;
  if (!good_display(dpy, 1)) return EGL_NO_SURFACE;
  return FAIL(EGL_BAD_PARAMETER, EGL_NO_SURFACE);
}

/* eglBindTexImage: no config can bind a surface to a texture. */
EGLBoolean EGLAPIENTRY eglBindTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
  (void)buffer;
  if (!good_display(dpy, 1) || !find_surface(surface)) return EGL_FALSE;
  return FAIL(EGL_BAD_MATCH, EGL_FALSE);
}

/* eglReleaseTexImage: as eglBindTexImage. */
EGLBoolean EGLAPIENTRY eglReleaseTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
  return eglBindTexImage(dpy, surface, buffer);
}

/* eglSwapInterval: the swaps do not wait for the screen; the present
 * function of the window does what it needs. */
EGLBoolean EGLAPIENTRY eglSwapInterval(EGLDisplay dpy, EGLint interval) {
  (void)interval;
  if (!good_display(dpy, 1)) return EGL_FALSE;
  if (!cur_context || !cur_draw) return FAIL(EGL_BAD_SURFACE, EGL_FALSE);
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglCreateContext: makes a context of the API of eglBindAPI. For
 * OpenGL ES, EGL_CONTEXT_CLIENT_VERSION is 1 (the default) or 2. */
EGLContext EGLAPIENTRY eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context,
                                        const EGLint *attrib_list) {
  const egl_config *c;
  egl_context *share = NULL, *k;
  EGLint version = 1;
  int i;
  if (!good_display(dpy, 1) || !(c = find_config(config))) return EGL_NO_CONTEXT;
  if (share_context != EGL_NO_CONTEXT && !(share = find_context(share_context))) return EGL_NO_CONTEXT;
  for (i = 0; attrib_list && attrib_list[i] != EGL_NONE; i += 2) {
    if (attrib_list[i] != EGL_CONTEXT_CLIENT_VERSION || thread_api != EGL_OPENGL_ES_API)
      return FAIL(EGL_BAD_ATTRIBUTE, EGL_NO_CONTEXT);
    version = attrib_list[i + 1];
  }
  if (thread_api == EGL_OPENGL_ES_API && version != 1 && version != 2) return FAIL(EGL_BAD_MATCH, EGL_NO_CONTEXT);
  if (share && share->api != thread_api) return FAIL(EGL_BAD_MATCH, EGL_NO_CONTEXT);
  k = (egl_context *)calloc(1, sizeof *k);
  if (!k) return FAIL(EGL_BAD_ALLOC, EGL_NO_CONTEXT);
  k->ctx = thread_api == EGL_OPENGL_ES_API ? sgl_create_es_context(share ? share->ctx : NULL, (int)version)
                                           : sgl_create_context(share ? share->ctx : NULL);
  if (!k->ctx || (c->samples && !sgl_set_samples(k->ctx, c->samples))) {
    if (k->ctx) sgl_destroy_context(k->ctx);
    free(k);
    return FAIL(EGL_BAD_ALLOC, EGL_NO_CONTEXT);
  }
  k->magic = CONTEXT_MAGIC;
  k->config = c;
  k->api = thread_api;
  k->version = thread_api == EGL_OPENGL_ES_API ? version : 0;
  k->next = display.contexts;
  display.contexts = k;
  thread_error = EGL_SUCCESS;
  return (EGLContext)k;
}

/* Frees context k and removes it from the display. */
static void free_context(egl_context *k) {
  egl_context **pp;
  for (pp = &display.contexts; *pp; pp = &(*pp)->next)
    if (*pp == k) {
      *pp = k->next;
      break;
    }
  k->magic = 0;
  sgl_destroy_context(k->ctx);
  free(k);
}

/* eglDestroyContext: destroys a context, at once or when it is no longer
 * current. */
EGLBoolean EGLAPIENTRY eglDestroyContext(EGLDisplay dpy, EGLContext ctx) {
  egl_context *k;
  if (!good_display(dpy, 1) || !(k = find_context(ctx))) return EGL_FALSE;
  if (k->current)
    k->doomed = 1;
  else
    free_context(k);
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* Lets the thread's current context and surfaces go, and frees those
 * that were destroyed while current. */
static void release_current(void) {
  if (cur_context) {
    cur_context->current = 0;
    if (cur_context->doomed) free_context(cur_context);
  }
  if (cur_draw && --cur_draw->current == 0 && cur_draw->doomed) free_surface(cur_draw);
  if (cur_read && cur_read != cur_draw && --cur_read->current == 0 && cur_read->doomed) free_surface(cur_read);
  cur_context = NULL;
  cur_draw = cur_read = NULL;
  sgl_make_current(NULL);
}

/* Points the context of the thread at the memory of its draw surface. */
static int attach(egl_context *k, egl_surface *s) {
  return sgl_set_buffer(k->ctx, s->width, s->height, s->pixels, s->width);
}

/* eglMakeCurrent: makes ctx current in the thread, with the surface
 * draw. The read surface must be draw or a surface of its config; the
 * reads come from draw. */
EGLBoolean EGLAPIENTRY eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
  egl_context *k;
  egl_surface *d, *r;
  if (!good_display(dpy, 1)) return EGL_FALSE;
  if (ctx == EGL_NO_CONTEXT) {
    if (draw != EGL_NO_SURFACE || read != EGL_NO_SURFACE) return FAIL(EGL_BAD_MATCH, EGL_FALSE);
    release_current();
    thread_error = EGL_SUCCESS;
    return EGL_TRUE;
  }
  if (!(k = find_context(ctx))) return EGL_FALSE;
  if (draw == EGL_NO_SURFACE || read == EGL_NO_SURFACE) return FAIL(EGL_BAD_MATCH, EGL_FALSE);
  if (!(d = find_surface(draw)) || !(r = find_surface(read))) return EGL_FALSE;
  if (k->current && k != cur_context) return FAIL(EGL_BAD_ACCESS, EGL_FALSE);
  if (d->config != k->config || r->config != k->config) return FAIL(EGL_BAD_MATCH, EGL_FALSE);
  /* A window surface takes the new size of its window. */
  if (d->win && !size_surface(d, d->win->width, d->win->height)) return FAIL(EGL_BAD_ALLOC, EGL_FALSE);
  if (!attach(k, d)) return FAIL(EGL_BAD_ALLOC, EGL_FALSE);
  /* Take the new objects before letting the old ones go: they can be
   * the same. */
  k->current++;
  d->current++;
  if (r != d) r->current++;
  release_current();
  k->current = 1;
  cur_context = k;
  cur_draw = d;
  cur_read = r;
  sgl_make_current(k->ctx);
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglGetCurrentContext: gives the current context of the thread. */
EGLContext EGLAPIENTRY eglGetCurrentContext(void) { return (EGLContext)cur_context; }

/* eglGetCurrentSurface: gives the current draw or read surface. */
EGLSurface EGLAPIENTRY eglGetCurrentSurface(EGLint readdraw) {
  if (readdraw == EGL_DRAW) return (EGLSurface)cur_draw;
  if (readdraw == EGL_READ) return (EGLSurface)cur_read;
  return FAIL(EGL_BAD_PARAMETER, EGL_NO_SURFACE);
}

/* eglGetCurrentDisplay: gives the display while a context is current. */
EGLDisplay EGLAPIENTRY eglGetCurrentDisplay(void) { return cur_context ? (EGLDisplay)&display : EGL_NO_DISPLAY; }

/* eglQueryContext: gives an attribute of a context. */
EGLBoolean EGLAPIENTRY eglQueryContext(EGLDisplay dpy, EGLContext ctx, EGLint attribute, EGLint *value) {
  egl_context *k;
  if (!good_display(dpy, 1) || !(k = find_context(ctx))) return EGL_FALSE;
  switch (attribute) {
    case EGL_CONFIG_ID: *value = k->config->id; break;
    case EGL_CONTEXT_CLIENT_TYPE: *value = (EGLint)k->api; break;
    case EGL_CONTEXT_CLIENT_VERSION: *value = k->version; break;
    case EGL_RENDER_BUFFER: *value = k == cur_context ? EGL_BACK_BUFFER : EGL_NONE; break;
    default: return FAIL(EGL_BAD_ATTRIBUTE, EGL_FALSE);
  }
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglSwapBuffers: shows the picture of a window surface through the
 * present function of its window, and takes the new size of the window.
 * A pbuffer has nothing to show. */
EGLBoolean EGLAPIENTRY eglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
  egl_surface *s;
  if (!good_display(dpy, 1) || !(s = find_surface(surface))) return EGL_FALSE;
  if (!cur_context || s != cur_draw) return FAIL(EGL_BAD_SURFACE, EGL_FALSE);
  if (!s->win) {
    thread_error = EGL_SUCCESS;
    return EGL_TRUE;
  }
  sgl_Finish();
  s->win->present(s->win, s->pixels, s->width);
  if (s->win->width != s->width || s->win->height != s->height) {
    if (s->win->width < 1 || s->win->height < 1 || s->win->width > MAX_PBUFFER || s->win->height > MAX_PBUFFER)
      return FAIL(EGL_BAD_NATIVE_WINDOW, EGL_FALSE);
    if (!size_surface(s, s->win->width, s->win->height) || !attach(cur_context, s))
      return FAIL(EGL_BAD_ALLOC, EGL_FALSE);
  }
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglCopyBuffers: softgl has no native pixmaps. */
EGLBoolean EGLAPIENTRY eglCopyBuffers(EGLDisplay dpy, EGLSurface surface, EGLNativePixmapType target) {
  (void)target;
  if (!good_display(dpy, 1) || !find_surface(surface)) return EGL_FALSE;
  return FAIL(EGL_BAD_NATIVE_PIXMAP, EGL_FALSE);
}

/* eglReleaseThread: lets the current context of the thread go and sets
 * the state of the thread back to its start. */
EGLBoolean EGLAPIENTRY eglReleaseThread(void) {
  release_current();
  thread_api = EGL_OPENGL_ES_API;
  thread_error = EGL_SUCCESS;
  return EGL_TRUE;
}

/* eglGetProcAddress: gives the address of a gl function (the OpenGL,
 * OpenGL ES and extension functions), or NULL. */
__eglMustCastToProperFunctionPointerType EGLAPIENTRY eglGetProcAddress(const char *procname) {
  __eglMustCastToProperFunctionPointerType f = NULL;
  void *p = procname ? sgl_get_proc(procname) : NULL;
  /* A data pointer and a function pointer have the same size on the
   * systems of softgl. */
  if (p) memcpy(&f, &p, sizeof f);
  return f;
}
