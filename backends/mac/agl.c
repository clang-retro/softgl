/* agl.c - the AGL calls (OpenGL in Mac OS windows) on softgl, for 68k
 * Macs, which have no Apple OpenGL. The header is AGL/agl.h of mac-sdk.
 *
 * softgl draws into a color buffer in memory. aglSwapBuffers (and, for
 * a single-buffered pixel format, glFlush and glFinish) copies the
 * buffer to the port of the drawable with CopyBits. With 32-Bit
 * QuickDraw, the buffer is a 32-bit direct PixMap: a pixel of softgl
 * (0xAARRGGBB, big endian) is a pixel of QuickDraw. Without it (a Mac
 * Plus, SE or Classic), softgl dithers the buffer to black and white,
 * one row at a time.
 *
 * aglSetOffScreen draws into the memory of the program: a 32-bit ARGB
 * pixel, the top row first, which is the format of softgl.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <AGL/agl.h>
#include <AGL/aglRenderers.h>
#include <Gestalt.h>
#include <Memory.h>
#include <Quickdraw.h>

#include "softgl.h"

#ifndef RGBDirect
#define RGBDirect 16
#endif

/* A pixel format. softgl has one renderer and RGBA formats only. */
struct __AGLPixelFormatRec {
  int dbl;       /* 1: double buffered */
  int offscreen; /* 1: AGL_OFFSCREEN was asked */
};

/* The renderer information of aglQueryRendererInfo. */
struct __AGLRendererInfoRec {
  int unused;
};

/* A rendering context. */
struct __AGLContextRec {
  sgl_context *ctx;
  struct __AGLPixelFormatRec fmt;
  sgl_backend be;
  CGrafPtr port;      /* the drawable, or NULL */
  int offscreen;      /* the buffer is the memory of aglSetOffScreen */
  uint32_t *pixels;   /* the color buffer of a window, top row first */
  int width, height;  /* the size of the buffer */
  int x, y;           /* the place of the buffer in the port (from the top left) */
  GLint buffer_rect[4]; /* AGL_BUFFER_RECT: x, y (from the bottom left), width, height */
  GLint swap_rect[4];   /* AGL_SWAP_RECT, the same */
  int buffer_rect_on, swap_rect_on;
  int rasterization, state_validation, colormap_tracking;
  GLint swap_interval;
};

static AGLContext current;
static GLenum last_error = AGL_NO_ERROR;
static struct __AGLRendererInfoRec the_renderer;

/* 0: not known yet, 1: 32-Bit QuickDraw, 2: black and white only. */
static int qd_kind;

/* The color table of a direct PixMap: CopyBits does not read it, but it
 * must be there. */
static CTabHandle direct_table;

/* Records an error for aglGetError. Gives GL_FALSE. */
static GLboolean fail(GLenum code) {
  last_error = code;
  return GL_FALSE;
}

/* Tells if the Mac has 32-Bit QuickDraw, which copies direct PixMaps. */
static int has_32bit_qd(void) {
  if (!qd_kind) {
    LONGINT qd = 0;
    qd_kind = Gestalt(gestaltQuickdrawVersion, &qd) == noErr && qd >= gestalt32BitQD ? 1 : 2;
    if (qd_kind == 1) {
      direct_table = (CTabHandle)NewHandleClear(sizeof(ColorTable));
      if (direct_table)
        (**direct_table).ctSeed = 32;
      else
        qd_kind = 2;
    }
  }
  return qd_kind == 1;
}

/* The 4 x 4 ordered dither of the black and white copy (0 to 255). */
static const uint8_t dither[4][4] = {
    {8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}};

/* Sets the bits of row (1 is black) from n pixels of src at row y of
 * the port, with the ordered dither. */
static void to_mono(const uint32_t *src, int n, int y, uint8_t *row) {
  int x;
  memset(row, 0, (size_t)((n + 15) / 16) * 2);
  for (x = 0; x < n; x++) {
    uint32_t p = src[x];
    int lum = (int)((((p >> 16) & 0xFF) * 77 + ((p >> 8) & 0xFF) * 151 + (p & 0xFF) * 28) >> 8);
    if (lum < dither[y & 3][x & 3]) row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
  }
}

/* Copies the rectangle x, y, w, h (from the top left of the buffer) of
 * the color buffer of a context to its port with CopyBits. */
static void blit_rect(AGLContext c, int x, int y, int w, int h) {
  GrafPtr was, port;
  if (!c->port || c->offscreen || !c->pixels) return;
  if (x < 0) w += x, x = 0;
  if (y < 0) h += y, y = 0;
  if (x + w > c->width) w = c->width - x;
  if (y + h > c->height) h = c->height - y;
  if (w <= 0 || h <= 0) return;
  port = (GrafPtr)c->port;
  GetPort(&was);
  SetPort(port);
  ForeColor(blackColor);
  BackColor(whiteColor);
  if (has_32bit_qd() && c->width * 4 < 0x2000) {
    PixMap pm;
    Rect src, dst;
    memset(&pm, 0, sizeof pm);
    pm.baseAddr = (Ptr)c->pixels;
    pm.rowBytes = (INTEGER)(0x8000 | (c->width * 4));
    pm.bounds.right = (INTEGER)c->width;
    pm.bounds.bottom = (INTEGER)c->height;
    pm.hRes = pm.vRes = 72L << 16;
    pm.pixelType = RGBDirect;
    pm.pixelSize = 32;
    pm.cmpCount = 3;
    pm.cmpSize = 8;
    pm.pmTable = direct_table;
    src.left = (INTEGER)x;
    src.top = (INTEGER)y;
    src.right = (INTEGER)(x + w);
    src.bottom = (INTEGER)(y + h);
    dst.left = (INTEGER)(port->portRect.left + c->x + x);
    dst.top = (INTEGER)(port->portRect.top + c->y + y);
    dst.right = (INTEGER)(dst.left + w);
    dst.bottom = (INTEGER)(dst.top + h);
    CopyBits((BitMap *)&pm, &port->portBits, &src, &dst, srcCopy, NULL);
  } else {
    /* One row at a time through a 1-bit BitMap. */
    int rowbytes = ((w + 15) / 16) * 2, j;
    uint8_t *row = (uint8_t *)malloc((size_t)rowbytes);
    if (row) {
      for (j = 0; j < h; j++) {
        BitMap bm;
        Rect src, dst;
        to_mono(c->pixels + (size_t)(y + j) * (size_t)c->width + x, w, y + j, row);
        bm.baseAddr = (Ptr)row;
        bm.rowBytes = (INTEGER)rowbytes;
        bm.bounds.left = 0;
        bm.bounds.top = 0;
        bm.bounds.right = (INTEGER)(rowbytes * 8);
        bm.bounds.bottom = 1;
        src.left = 0;
        src.top = 0;
        src.right = (INTEGER)w;
        src.bottom = 1;
        dst.left = (INTEGER)(port->portRect.left + c->x + x);
        dst.top = (INTEGER)(port->portRect.top + c->y + y + j);
        dst.right = (INTEGER)(dst.left + w);
        dst.bottom = (INTEGER)(dst.top + 1);
        CopyBits(&bm, &port->portBits, &src, &dst, srcCopy, NULL);
      }
      free(row);
    }
  }
  SetPort(was);
}

/* Copies the frame of a context to its port: all of it, or the swap
 * rectangle when AGL_SWAP_RECT is on. */
static void blit(AGLContext c) {
  if (c->swap_rect_on) {
    /* The swap rectangle counts from the bottom left. */
    blit_rect(c, c->swap_rect[0], c->height - c->swap_rect[1] - c->swap_rect[3], c->swap_rect[2],
              c->swap_rect[3]);
  } else {
    blit_rect(c, 0, 0, c->width, c->height);
  }
}

/* The back end entry of sgl_present: shows the frame. */
static void be_present(void *user, sgl_context *ctx, const uint32_t *pixels, int width, int height,
                       long rowpixels) {
  (void)ctx, (void)pixels, (void)width, (void)height, (void)rowpixels;
  blit((AGLContext)user);
}

/* The back end entry of glFlush and glFinish: a single-buffered context
 * shows what it drew. */
static void be_flush(void *user, int finish) {
  AGLContext c = (AGLContext)user;
  (void)finish;
  if (!c->fmt.dbl) blit(c);
}

/* Gives the color buffer of a context the size of its port, or of
 * AGL_BUFFER_RECT. Gives GL_FALSE when there is not enough memory. */
static GLboolean fit_port(AGLContext c) {
  GrafPtr port = (GrafPtr)c->port;
  int pw, ph, w, h;
  uint32_t *p;
  if (!port) return GL_TRUE;
  pw = port->portRect.right - port->portRect.left;
  ph = port->portRect.bottom - port->portRect.top;
  if (c->buffer_rect_on) {
    w = c->buffer_rect[2];
    h = c->buffer_rect[3];
    c->x = c->buffer_rect[0];
    c->y = ph - c->buffer_rect[1] - h;
  } else {
    w = pw;
    h = ph;
    c->x = c->y = 0;
  }
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (c->pixels && w == c->width && h == c->height) return GL_TRUE;
  p = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof *p);
  if (!p) return fail(AGL_BAD_ALLOC);
  if (!sgl_set_buffer(c->ctx, w, h, p, w)) {
    free(p);
    return fail(AGL_BAD_ALLOC);
  }
  free(c->pixels);
  c->pixels = p;
  c->width = w;
  c->height = h;
  return GL_TRUE;
}

/* Gives a pixel format with the attributes of attribs, or NULL. gdevs
 * is not used: softgl draws on all the screens. */
AGLPixelFormat aglChoosePixelFormat(const AGLDevice *gdevs, GLint ndev, const GLint *attribs) {
  struct __AGLPixelFormatRec want = {0, 0};
  AGLPixelFormat pix;
  int rgba = 0, i;
  (void)gdevs, (void)ndev;
  for (i = 0; attribs && attribs[i] != AGL_NONE; i++) {
    GLint a = attribs[i];
    switch (a) {
      case AGL_RGBA: rgba = 1; break;
      case AGL_DOUBLEBUFFER: want.dbl = 1; break;
      case AGL_OFFSCREEN: want.offscreen = 1; break;
      case AGL_STEREO: case AGL_FULLSCREEN: case AGL_ACCELERATED:
        last_error = AGL_NO_ERROR;
        return NULL;
      case AGL_ALL_RENDERERS: case AGL_MINIMUM_POLICY: case AGL_MAXIMUM_POLICY: case AGL_CLOSEST_POLICY:
      case AGL_SINGLE_RENDERER: case AGL_NO_RECOVERY: case AGL_ROBUST: case AGL_BACKING_STORE:
      case AGL_MP_SAFE: case AGL_WINDOW: case AGL_MULTISCREEN: case AGL_COMPLIANT: case AGL_AUX_DEPTH_STENCIL:
        break;
      case AGL_LEVEL: case AGL_AUX_BUFFERS: case AGL_SAMPLE_BUFFERS_ARB: case AGL_SAMPLES_ARB:
        if (attribs[++i] != 0) return NULL;
        break;
      case AGL_RENDERER_ID:
        if (attribs[++i] != AGL_RENDERER_GENERIC_ID) return NULL;
        break;
      case AGL_BUFFER_SIZE: case AGL_RED_SIZE: case AGL_GREEN_SIZE: case AGL_BLUE_SIZE: case AGL_ALPHA_SIZE:
      case AGL_PIXEL_SIZE:
        if (attribs[++i] > 32 || (a != AGL_BUFFER_SIZE && a != AGL_PIXEL_SIZE && attribs[i] > 8)) return NULL;
        break;
      case AGL_DEPTH_SIZE:
        if (attribs[++i] > 32) return NULL;
        break;
      case AGL_STENCIL_SIZE:
        if (attribs[++i] > 8) return NULL;
        break;
      case AGL_ACCUM_RED_SIZE: case AGL_ACCUM_GREEN_SIZE: case AGL_ACCUM_BLUE_SIZE: case AGL_ACCUM_ALPHA_SIZE:
        if (attribs[++i] > 16) return NULL;
        break;
      default:
        fail(AGL_BAD_ATTRIBUTE);
        return NULL;
    }
  }
  /* softgl has no color index formats on the Mac. */
  if (!rgba) return NULL;
  pix = (AGLPixelFormat)malloc(sizeof *pix);
  if (!pix) {
    fail(AGL_BAD_ALLOC);
    return NULL;
  }
  *pix = want;
  return pix;
}

/* Frees a pixel format. */
void aglDestroyPixelFormat(AGLPixelFormat pix) { free(pix); }

/* Gives the next pixel format of a list: there is only one. */
AGLPixelFormat aglNextPixelFormat(AGLPixelFormat pix) {
  (void)pix;
  return NULL;
}

/* Gives an attribute of a pixel format. */
GLboolean aglDescribePixelFormat(AGLPixelFormat pix, GLint attrib, GLint *value) {
  if (!pix) return fail(AGL_BAD_PIXELFMT);
  switch (attrib) {
    case AGL_RGBA: case AGL_WINDOW: case AGL_COMPLIANT: case AGL_SINGLE_RENDERER: case AGL_MULTISCREEN:
    case AGL_BACKING_STORE: case AGL_ROBUST: *value = 1; break;
    case AGL_DOUBLEBUFFER: *value = pix->dbl; break;
    case AGL_OFFSCREEN: *value = pix->offscreen; break;
    case AGL_ALL_RENDERERS: case AGL_LEVEL: case AGL_STEREO: case AGL_AUX_BUFFERS: case AGL_FULLSCREEN:
    case AGL_ACCELERATED: case AGL_NO_RECOVERY: case AGL_MP_SAFE: case AGL_SAMPLE_BUFFERS_ARB:
    case AGL_SAMPLES_ARB: case AGL_VIRTUAL_SCREEN: *value = 0; break;
    case AGL_BUFFER_SIZE: case AGL_PIXEL_SIZE: *value = 32; break;
    case AGL_RED_SIZE: case AGL_GREEN_SIZE: case AGL_BLUE_SIZE: case AGL_ALPHA_SIZE: *value = 8; break;
    case AGL_DEPTH_SIZE: *value = 32; break;
    case AGL_STENCIL_SIZE: *value = 8; break;
    case AGL_ACCUM_RED_SIZE: case AGL_ACCUM_GREEN_SIZE: case AGL_ACCUM_BLUE_SIZE: case AGL_ACCUM_ALPHA_SIZE:
      *value = 16;
      break;
    case AGL_RENDERER_ID: *value = AGL_RENDERER_GENERIC_ID; break;
    default: return fail(AGL_BAD_ATTRIBUTE);
  }
  return GL_TRUE;
}

/* Gives the devices of a pixel format: softgl draws on all of them, so
 * the list is empty. */
AGLDevice *aglDevicesOfPixelFormat(AGLPixelFormat pix, GLint *ndevs) {
  (void)pix;
  if (ndevs) *ndevs = 0;
  return NULL;
}

/* Gives the information of the renderers: softgl is the only one. */
AGLRendererInfo aglQueryRendererInfo(const AGLDevice *gdevs, GLint ndev) {
  (void)gdevs, (void)ndev;
  return &the_renderer;
}

/* Frees the renderer information: it is static. */
void aglDestroyRendererInfo(AGLRendererInfo rend) { (void)rend; }

/* Gives the next renderer: there is none. */
AGLRendererInfo aglNextRendererInfo(AGLRendererInfo rend) {
  (void)rend;
  return NULL;
}

/* Gives a property of the renderer. */
GLboolean aglDescribeRenderer(AGLRendererInfo rend, GLint prop, GLint *value) {
  if (!rend) return fail(AGL_BAD_RENDINFO);
  switch (prop) {
    case AGL_RENDERER_ID: *value = AGL_RENDERER_GENERIC_ID; break;
    case AGL_OFFSCREEN: case AGL_WINDOW: case AGL_COMPLIANT: case AGL_ROBUST: case AGL_BACKING_STORE:
    case AGL_MULTISCREEN: *value = 1; break;
    case AGL_FULLSCREEN: case AGL_ACCELERATED: case AGL_MP_SAFE: case AGL_MIN_LEVEL: case AGL_MAX_LEVEL:
    case AGL_MAX_AUX_BUFFERS: case AGL_VIDEO_MEMORY: case AGL_TEXTURE_MEMORY: *value = 0; break;
    case AGL_BUFFER_MODES: *value = AGL_MONOSCOPIC_BIT | AGL_SINGLEBUFFER_BIT | AGL_DOUBLEBUFFER_BIT; break;
    case AGL_COLOR_MODES: *value = AGL_ARGB8888_BIT; break;
    case AGL_ACCUM_MODES: *value = AGL_ARGB16161616_BIT; break;
    case AGL_DEPTH_MODES: *value = AGL_0_BIT | AGL_16_BIT | AGL_24_BIT | AGL_32_BIT; break;
    case AGL_STENCIL_MODES: *value = AGL_0_BIT | AGL_8_BIT; break;
    default: return fail(AGL_BAD_PROPERTY);
  }
  return GL_TRUE;
}

/* Makes a context for a pixel format. share, when not NULL, gives its
 * display lists and textures to the new context. */
AGLContext aglCreateContext(AGLPixelFormat pix, AGLContext share) {
  AGLContext c;
  if (!pix) {
    fail(AGL_BAD_PIXELFMT);
    return NULL;
  }
  c = (AGLContext)calloc(1, sizeof *c);
  if (!c) {
    fail(AGL_BAD_ALLOC);
    return NULL;
  }
  c->fmt = *pix;
  c->rasterization = 1;
  c->ctx = sgl_create_context(share ? share->ctx : NULL);
  if (!c->ctx) {
    free(c);
    fail(AGL_BAD_ALLOC);
    return NULL;
  }
  c->be.present = be_present;
  c->be.flush = be_flush;
  if (!sgl_set_backend(c->ctx, &c->be, c)) {
    sgl_destroy_context(c->ctx);
    free(c);
    fail(AGL_BAD_ALLOC);
    return NULL;
  }
  if (!c->fmt.dbl) {
    /* A single-buffered context draws in the front buffer. */
    sgl_context *keep = sgl_get_current();
    sgl_make_current(c->ctx);
    glDrawBuffer(GL_FRONT);
    glReadBuffer(GL_FRONT);
    sgl_make_current(keep);
  }
  return c;
}

/* Destroys a context. The context stops being current first. */
GLboolean aglDestroyContext(AGLContext ctx) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  if (current == ctx) {
    sgl_make_current(NULL);
    current = NULL;
  }
  sgl_destroy_context(ctx->ctx);
  free(ctx->pixels);
  free(ctx);
  return GL_TRUE;
}

/* Copies the groups of state in mask (the GL_..._BIT values of
 * glPushAttrib) from src to dst. */
GLboolean aglCopyContext(AGLContext src, AGLContext dst, GLuint mask) {
  if (!src || !dst) return fail(AGL_BAD_CONTEXT);
  return sgl_copy_context(src->ctx, dst->ctx, mask) ? GL_TRUE : fail(AGL_BAD_MATCH);
}

/* Gives the buffers the size of the port again, after the window moved
 * or changed size. */
GLboolean aglUpdateContext(AGLContext ctx) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  return fit_port(ctx);
}

/* Makes ctx the current context of the program, or no context. */
GLboolean aglSetCurrentContext(AGLContext ctx) {
  if (!ctx) {
    if (current) glFinish();
    sgl_make_current(NULL);
    current = NULL;
    return GL_TRUE;
  }
  if (current && current != ctx) glFinish();
  if (!sgl_make_current(ctx->ctx)) return fail(AGL_BAD_CONTEXT);
  current = ctx;
  return GL_TRUE;
}

/* Gives the current context, or NULL. */
AGLContext aglGetCurrentContext(void) { return current; }

/* Makes the port draw the drawable of ctx. NULL detaches the context. */
GLboolean aglSetDrawable(AGLContext ctx, AGLDrawable draw) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  if (current == ctx) glFinish();
  ctx->offscreen = 0;
  ctx->port = draw;
  if (!draw) {
    sgl_set_buffer(ctx->ctx, 1, 1, NULL, 1);
    free(ctx->pixels);
    ctx->pixels = NULL;
    ctx->width = ctx->height = 0;
    return GL_TRUE;
  }
  return fit_port(ctx);
}

/* Makes ctx draw into memory: width x height pixels of 32 bits (ARGB),
 * rowbytes from one row to the next, the top row first. */
GLboolean aglSetOffScreen(AGLContext ctx, GLsizei width, GLsizei height, GLsizei rowbytes, GLvoid *baseaddr) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  if (!baseaddr || width <= 0 || height <= 0 || rowbytes < width * 4 || (rowbytes & 3))
    return fail(AGL_BAD_OFFSCREEN);
  if (!sgl_set_buffer(ctx->ctx, width, height, baseaddr, rowbytes / 4)) return fail(AGL_BAD_OFFSCREEN);
  free(ctx->pixels);
  ctx->pixels = NULL;
  ctx->port = NULL;
  ctx->offscreen = 1;
  ctx->width = width;
  ctx->height = height;
  return GL_TRUE;
}

/* Full screen needs a hardware renderer: softgl does not have it. */
GLboolean aglSetFullScreen(AGLContext ctx, GLsizei width, GLsizei height, GLsizei freq, GLint device) {
  (void)ctx, (void)width, (void)height, (void)freq, (void)device;
  return fail(AGL_BAD_FULLSCREEN);
}

/* Gives the port of a context, or NULL. */
AGLDrawable aglGetDrawable(AGLContext ctx) {
  if (!ctx) {
    fail(AGL_BAD_CONTEXT);
    return NULL;
  }
  return ctx->port;
}

/* Selects the virtual screen: there is only screen 0. */
GLboolean aglSetVirtualScreen(AGLContext ctx, GLint screen) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  return screen == 0 ? GL_TRUE : fail(AGL_BAD_VALUE);
}

/* Gives the virtual screen: 0. */
GLint aglGetVirtualScreen(AGLContext ctx) {
  (void)ctx;
  return 0;
}

/* Gives the version of AGL: 2.0. */
void aglGetVersion(GLint *major, GLint *minor) {
  if (major) *major = 2;
  if (minor) *minor = 0;
}

/* Sets a global option. softgl keeps no pixel formats or renderers, so
 * the options have no effect. */
GLboolean aglConfigure(GLenum pname, GLuint param) {
  (void)param;
  switch (pname) {
    case AGL_FORMAT_CACHE_SIZE: case AGL_CLEAR_FORMAT_CACHE: case AGL_RETAIN_RENDERERS: return GL_TRUE;
    default: return fail(AGL_BAD_ENUM);
  }
}

/* Shows the back buffer of ctx. */
void aglSwapBuffers(AGLContext ctx) {
  if (!ctx) {
    fail(AGL_BAD_CONTEXT);
    return;
  }
  if (current == ctx)
    sgl_present(ctx->ctx);
  else
    blit(ctx);
}

/* Gives the address of the switch of an option, or NULL. */
static int *option(AGLContext ctx, GLenum pname) {
  switch (pname) {
    case AGL_SWAP_RECT: return &ctx->swap_rect_on;
    case AGL_BUFFER_RECT: return &ctx->buffer_rect_on;
    case AGL_RASTERIZATION: return &ctx->rasterization;
    case AGL_STATE_VALIDATION: return &ctx->state_validation;
    case AGL_COLORMAP_TRACKING: return &ctx->colormap_tracking;
    default: return NULL;
  }
}

/* Sets an option of a context on or off. */
static GLboolean set_option(AGLContext ctx, GLenum pname, int on) {
  int *p;
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  p = option(ctx, pname);
  if (!p) return fail(AGL_BAD_ENUM);
  *p = on;
  if (pname == AGL_BUFFER_RECT) return fit_port(ctx);
  return GL_TRUE;
}

/* Sets an option of a context on. */
GLboolean aglEnable(AGLContext ctx, GLenum pname) { return set_option(ctx, pname, 1); }

/* Sets an option of a context off. */
GLboolean aglDisable(AGLContext ctx, GLenum pname) { return set_option(ctx, pname, 0); }

/* Tells if an option of a context is on. */
GLboolean aglIsEnabled(AGLContext ctx, GLenum pname) {
  int *p;
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  p = option(ctx, pname);
  if (!p) return fail(AGL_BAD_ENUM);
  return *p ? GL_TRUE : GL_FALSE;
}

/* Sets the values of an option of a context. */
GLboolean aglSetInteger(AGLContext ctx, GLenum pname, const GLint *params) {
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  if (!params) return fail(AGL_BAD_POINTER);
  switch (pname) {
    case AGL_SWAP_RECT: memcpy(ctx->swap_rect, params, sizeof ctx->swap_rect); return GL_TRUE;
    case AGL_BUFFER_RECT:
      if (params[2] <= 0 || params[3] <= 0) return fail(AGL_BAD_VALUE);
      memcpy(ctx->buffer_rect, params, sizeof ctx->buffer_rect);
      return ctx->buffer_rect_on ? fit_port(ctx) : GL_TRUE;
    case AGL_SWAP_INTERVAL: ctx->swap_interval = params[0]; return GL_TRUE;
    case AGL_SWAP_LIMIT: case AGL_COLORMAP_ENTRY: case AGL_CLIP_REGION: return GL_TRUE;
    default: return fail(AGL_BAD_ENUM);
  }
}

/* Gives the values of an option of a context. */
GLboolean aglGetInteger(AGLContext ctx, GLenum pname, GLint *params) {
  int *p;
  if (!ctx) return fail(AGL_BAD_CONTEXT);
  if (!params) return fail(AGL_BAD_POINTER);
  switch (pname) {
    case AGL_SWAP_RECT: memcpy(params, ctx->swap_rect, sizeof ctx->swap_rect); return GL_TRUE;
    case AGL_BUFFER_RECT: memcpy(params, ctx->buffer_rect, sizeof ctx->buffer_rect); return GL_TRUE;
    case AGL_SWAP_INTERVAL: params[0] = ctx->swap_interval; return GL_TRUE;
    default: break;
  }
  p = option(ctx, pname);
  if (!p) return fail(AGL_BAD_ENUM);
  params[0] = *p;
  return GL_TRUE;
}

/* Makes the display lists base to base + count - 1: each one draws a
 * character (first to first + count - 1) of a Font Manager font with
 * glBitmap, and moves the raster position by its width. QuickDraw draws
 * each character into a 1-bit BitMap of a port of its own. */
GLboolean aglUseFont(AGLContext ctx, GLint fontID, Style face, GLint size, GLint first, GLint count,
                     GLint base) {
  GrafPort gp;
  GrafPtr was;
  FontInfo fi;
  BitMap bm;
  int w, h, rowbytes, i;
  uint8_t *bits, *flipped;
  if (!ctx || ctx != current) return fail(AGL_BAD_CONTEXT);
  if (count <= 0) return GL_TRUE;
  GetPort(&was);
  OpenPort(&gp);
  TextFont((INTEGER)fontID);
  TextFace(face);
  TextSize((INTEGER)size);
  GetFontInfo(&fi);
  /* Room for the widest character, with its kern on the left. */
  w = fi.widMax * 2 + 8;
  h = fi.ascent + fi.descent;
  if (w < 8) w = 8;
  if (h < 1) h = 1;
  rowbytes = ((w + 15) / 16) * 2;
  bits = (uint8_t *)calloc((size_t)rowbytes, (size_t)h);
  flipped = (uint8_t *)malloc((size_t)rowbytes * (size_t)h);
  if (!bits || !flipped) {
    free(bits);
    free(flipped);
    ClosePort(&gp);
    SetPort(was);
    return fail(AGL_BAD_ALLOC);
  }
  bm.baseAddr = (Ptr)bits;
  bm.rowBytes = (INTEGER)rowbytes;
  bm.bounds.left = 0;
  bm.bounds.top = 0;
  bm.bounds.right = (INTEGER)w;
  bm.bounds.bottom = (INTEGER)h;
  SetPortBits(&bm);
  gp.portRect = bm.bounds;
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
  glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
  glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
  for (i = 0; i < count; i++) {
    int ch = (int)(first + i), y, origin = fi.widMax / 2 + 2;
    INTEGER adv = CharWidth((CharParameter)(ch & 0xFF));
    memset(bits, 0, (size_t)rowbytes * (size_t)h);
    MoveTo((INTEGER)origin, (INTEGER)fi.ascent);
    DrawChar((CharParameter)(ch & 0xFF));
    /* glBitmap takes the bottom row first. */
    for (y = 0; y < h; y++) memcpy(flipped + (size_t)y * rowbytes, bits + (size_t)(h - 1 - y) * rowbytes, (size_t)rowbytes);
    glNewList((GLuint)(base + i), GL_COMPILE);
    glBitmap(w, h, (GLfloat)origin, (GLfloat)fi.descent, (GLfloat)adv, 0, flipped);
    glEndList();
  }
  glPopClientAttrib();
  free(bits);
  free(flipped);
  ClosePort(&gp);
  SetPort(was);
  return GL_TRUE;
}

/* Gives the last error and clears it. */
GLenum aglGetError(void) {
  GLenum e = last_error;
  last_error = AGL_NO_ERROR;
  return e;
}

/* Gives the text of an error. */
const GLubyte *aglErrorString(GLenum code) {
  static const struct {
    GLenum code;
    const char *text;
  } texts[] = {
      {AGL_NO_ERROR, "no error"},          {AGL_BAD_ATTRIBUTE, "invalid pixel format attribute"},
      {AGL_BAD_PROPERTY, "invalid renderer property"}, {AGL_BAD_PIXELFMT, "invalid pixel format"},
      {AGL_BAD_RENDINFO, "invalid renderer info"},    {AGL_BAD_CONTEXT, "invalid context"},
      {AGL_BAD_DRAWABLE, "invalid drawable"},         {AGL_BAD_GDEV, "invalid graphics device"},
      {AGL_BAD_STATE, "invalid context state"},       {AGL_BAD_VALUE, "invalid numerical value"},
      {AGL_BAD_MATCH, "invalid share context"},       {AGL_BAD_ENUM, "invalid enumerant"},
      {AGL_BAD_OFFSCREEN, "invalid offscreen drawable"}, {AGL_BAD_FULLSCREEN, "invalid full screen drawable"},
      {AGL_BAD_WINDOW, "invalid window"},             {AGL_BAD_POINTER, "invalid pointer"},
      {AGL_BAD_MODULE, "invalid code module"},        {AGL_BAD_ALLOC, "memory allocation failure"},
  };
  size_t i;
  for (i = 0; i < sizeof texts / sizeof texts[0]; i++)
    if (texts[i].code == code) return (const GLubyte *)texts[i].text;
  return (const GLubyte *)"unknown error";
}

/* Frees what AGL keeps: the color table of the direct PixMaps. */
void aglResetLibrary(void) {
  if (direct_table) DisposeHandle((Handle)direct_table);
  direct_table = NULL;
  qd_kind = 0;
}
