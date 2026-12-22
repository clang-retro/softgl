/* window.c - the IRIS GL windows, the frame buffer configuration, the
 * inquiries of getgdesc and the event queue.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"

iris_window *iris_cur;
unsigned char iris_colormap[IRIS_COLORMAP_SIZE][3];

/* The windows by number: windows[gid - 1]. */
static iris_window *windows[IRIS_MAX_WINDOWS];

/* The preferences of the next winopen. */
static irisgl_wincfg next_cfg;
static int colormap_ready;

/* The event queue: a ring of device and value pairs. */
#define QUEUE_SIZE 256
static struct {
  unsigned short dev;
  short val;
} queue[QUEUE_SIZE];
static int q_head, q_count;
static unsigned char queued[IRIS_MAX_DEVICE];   /* 1: qdevice gave the device */
static short dev_state[IRIS_MAX_DEVICE];        /* the last value of each device */

const irisgl_winsys *iris_winsys(void) { return &irisgl_winsys_default; }

iris_window *iris_window_of(long gid) {
  return gid >= 1 && gid <= IRIS_MAX_WINDOWS ? windows[gid - 1] : NULL;
}

long iris_gid_of(void *ws) {
  int i;
  for (i = 0; i < IRIS_MAX_WINDOWS; i++)
    if (windows[i] && windows[i]->ws == ws) return i + 1;
  return 0;
}

/* Tables of definitions. */

void *iris_table_get(iris_table *t, int index, int item_size) {
  if (index < 1) return NULL;
  if (index >= t->count) {
    /* Grow to at least double, so that a run of new indices is cheap. */
    int n = t->count * 2 > index + 1 ? t->count * 2 : index + 1;
    void *p = realloc(t->items, (size_t)n * (size_t)item_size);
    if (!p) return NULL;
    memset((char *)p + (size_t)t->count * (size_t)item_size, 0, (size_t)(n - t->count) * (size_t)item_size);
    t->items = p;
    t->count = n;
    t->item_size = item_size;
  }
  return (char *)t->items + (size_t)index * (size_t)t->item_size;
}

void *iris_table_find(const iris_table *t, int index) {
  if (index < 1 || index >= t->count) return NULL;
  return (char *)t->items + (size_t)index * (size_t)t->item_size;
}

void iris_table_free(iris_table *t) {
  free(t->items);
  t->items = NULL;
  t->count = 0;
}

/* Fills the default color map: the 8 named colors, then a gray ramp. */
static void init_colormap(void) {
  int i;
  for (i = 0; i < 8; i++) {
    iris_colormap[i][0] = (i & 1) ? 255 : 0;
    iris_colormap[i][1] = (i & 2) ? 255 : 0;
    iris_colormap[i][2] = (i & 4) ? 255 : 0;
  }
  for (i = 8; i < IRIS_COLORMAP_SIZE; i++) {
    unsigned char v = (unsigned char)(((i - 8) * 255) / (IRIS_COLORMAP_SIZE - 9));
    iris_colormap[i][0] = iris_colormap[i][1] = iris_colormap[i][2] = v;
  }
  colormap_ready = 1;
}

/* Gives the default size of a window when prefsize did not give one:
 * half of the screen in each direction. */
static void default_size(irisgl_wincfg *cfg) {
  long sw = 0, sh = 0;
  iris_winsys()->screen_size(&sw, &sh);
  if (cfg->width <= 0) cfg->width = sw > 1 ? sw / 2 : 64;
  if (cfg->height <= 0) cfg->height = sh > 1 ? sh / 2 : 64;
}

/* Puts an event in the queue. When the queue is full, the event is
 * lost and QFULL is put in the last place, as IRIS GL does. */
static void enqueue(unsigned short dev, short val) {
  if (q_count == QUEUE_SIZE) {
    queue[(q_head + QUEUE_SIZE - 1) % QUEUE_SIZE].dev = QFULL;
    return;
  }
  queue[(q_head + q_count) % QUEUE_SIZE].dev = dev;
  queue[(q_head + q_count) % QUEUE_SIZE].val = val;
  q_count++;
}

/* Takes the events of the window system into the device state and the
 * queue. With wait 1, waits until the queue has an event or the window
 * system has no more. */
static void pump(int wait) {
  irisgl_event ev;
  while (iris_winsys()->next_event(wait && q_count == 0, &ev)) {
    long gid = ev.win ? iris_gid_of(ev.win) : 0;
    /* The window pseudo devices give the window number. */
    if (ev.dev == REDRAW || ev.dev == WINQUIT || ev.dev == WINSHUT || ev.dev == WINFREEZE || ev.dev == WINTHAW)
      ev.val = (short)gid;
    else if (ev.dev == INPUTCHANGE)
      ev.val = ev.val ? (short)gid : 0;
    if (ev.dev < IRIS_MAX_DEVICE) {
      dev_state[ev.dev] = ev.val;
      if (queued[ev.dev]) enqueue(ev.dev, ev.val);
    }
    if (q_count && wait) break;
  }
}

/* Windows. */

void prefsize(long x, long y) {
  next_cfg.width = x;
  next_cfg.height = y;
}

void prefposition(long x1, long x2, long y1, long y2) {
  next_cfg.x = x1 < x2 ? x1 : x2;
  next_cfg.y = y1 < y2 ? y1 : y2;
  next_cfg.width = labs(x2 - x1) + 1;
  next_cfg.height = labs(y2 - y1) + 1;
  next_cfg.has_position = 1;
}

/* The window manager hints that softgl does not use. */
void minsize(long x, long y) { (void)x, (void)y; }
void maxsize(long x, long y) { (void)x, (void)y; }
void keepaspect(long x, long y) { (void)x, (void)y; }
void stepunit(long x, long y) { (void)x, (void)y; }
void foreground(void) {}
void noport(void) {}
void winpop(void) {}
void winpush(void) {}
void ginit(void) {}

/* Applies the preferences given since the last winopen to the current
 * window (winconstraints). */
void winconstraints(void) {
  if (!iris_cur || (next_cfg.width <= 0 && !next_cfg.has_position)) return;
  if (next_cfg.width > 0) iris_cur->cfg.width = next_cfg.width;
  if (next_cfg.height > 0) iris_cur->cfg.height = next_cfg.height;
  memset(&next_cfg, 0, sizeof next_cfg);
  iris_winsys()->reconfigure(iris_cur->ws, &iris_cur->cfg);
  reshapeviewport();
}

long winopen(const char *title) {
  iris_window *w;
  int slot;
  if (!colormap_ready) init_colormap();
  for (slot = 0; slot < IRIS_MAX_WINDOWS && windows[slot]; slot++) {
  }
  if (slot == IRIS_MAX_WINDOWS) return -1;
  w = (iris_window *)calloc(1, sizeof *w);
  if (!w) return -1;
  /* A new window is single buffered, in color map mode, without a
   * depth buffer: gconfig changes that. */
  w->cfg = next_cfg;
  w->cfg.title = title ? title : "";
  w->cfg.doublebuffer = 0;
  w->cfg.depth_bits = 0;
  default_size(&w->cfg);
  w->want_zbits = 24;
  memset(&next_cfg, 0, sizeof next_cfg);
  w->ws = iris_winsys()->open(&w->cfg);
  if (!w->ws) {
    free(w);
    return -1;
  }
  windows[slot] = w;
  iris_cur = w;
  iris_reset_state(w);
  /* IRIS GL queues REDRAW and INPUTCHANGE for each program, and a new
   * window gets a REDRAW and the input focus. */
  queued[REDRAW] = queued[INPUTCHANGE] = 1;
  enqueue(INPUTCHANGE, (short)(slot + 1));
  enqueue(REDRAW, (short)(slot + 1));
  return slot + 1;
}

void winclose(long gid) {
  iris_window *w = iris_window_of(gid);
  if (!w) return;
  iris_winsys()->close(w->ws);
  iris_table_free(&w->textures);
  free(w->poly);
  free(w);
  windows[gid - 1] = NULL;
  if (iris_cur == w) iris_cur = NULL;
}

void gexit(void) {
  long gid;
  for (gid = 1; gid <= IRIS_MAX_WINDOWS; gid++) winclose(gid);
}

void winset(long gid) {
  iris_window *w = iris_window_of(gid);
  if (!w) return;
  iris_cur = w;
  iris_winsys()->make_current(w->ws);
}

long winget(void) { return iris_cur ? iris_gid_of(iris_cur->ws) : 0; }

void wintitle(const char *title) {
  if (!iris_cur) return;
  iris_cur->cfg.title = title;
  if (iris_winsys()->set_title) iris_winsys()->set_title(iris_cur->ws, title);
}

void getsize(long *x, long *y) {
  long ox = 0, oy = 0, w = 0, h = 0;
  if (iris_cur) iris_winsys()->geometry(iris_cur->ws, &ox, &oy, &w, &h);
  *x = w;
  *y = h;
}

void getorigin(long *x, long *y) {
  long w = 0, h = 0;
  *x = *y = 0;
  if (iris_cur) iris_winsys()->geometry(iris_cur->ws, x, y, &w, &h);
}

void reshapeviewport(void) {
  long w, h;
  getsize(&w, &h);
  viewport(0, (Screencoord)(w - 1), 0, (Screencoord)(h - 1));
}

/* The buffer configuration. */

void doublebuffer(void) {
  if (iris_cur) iris_cur->want_dbl = 1;
}

void singlebuffer(void) {
  if (iris_cur) iris_cur->want_dbl = 0;
}

void RGBmode(void) {
  if (iris_cur) iris_cur->want_rgb = 1;
}

void cmode(void) {
  if (iris_cur) iris_cur->want_rgb = 0;
}

void gconfig(void) {
  iris_window *w = iris_cur;
  if (!w) return;
  w->rgb = w->want_rgb;
  w->cfg.doublebuffer = w->want_dbl;
  w->cfg.depth_bits = w->want_zbits;
  iris_winsys()->reconfigure(w->ws, &w->cfg);
  /* The context can be new: give it the IRIS GL state again. */
  iris_reset_state(w);
  iris_apply_lighting(w);
}

long getdisplaymode(void) {
  if (!iris_cur) return DMSINGLE;
  if (iris_cur->rgb) return iris_cur->cfg.doublebuffer ? DMRGBDOUBLE : DMRGB;
  return iris_cur->cfg.doublebuffer ? DMDOUBLE : DMSINGLE;
}

void swapbuffers(void) {
  if (iris_cur && iris_cur->cfg.doublebuffer) iris_winsys()->swap(iris_cur->ws);
}

void gflush(void) {
  glFlush();
  if (iris_cur && !iris_cur->cfg.doublebuffer) iris_winsys()->flush(iris_cur->ws);
}

void finish(void) {
  glFinish();
  if (iris_cur && !iris_cur->cfg.doublebuffer) iris_winsys()->flush(iris_cur->ws);
}

/* The values of getgdesc for softgl: 8 bits for each component, a
 * 12-bit color map, a 24-bit depth buffer with values 0 to 0x7FFFFF,
 * and no overlay, underlay or stereo. */
long getgdesc(long inquiry) {
  long sw = 0, sh = 0;
  switch (inquiry) {
  case GD_XPMAX:
  case GD_YPMAX:
    iris_winsys()->screen_size(&sw, &sh);
    return inquiry == GD_XPMAX ? sw : sh;
  case GD_XMMAX: return 360;
  case GD_YMMAX: return 290;
  case GD_ZMIN: return 0;
  case GD_ZMAX: return 0x7FFFFF;
  case GD_BITS_NORM_SNG_RED: case GD_BITS_NORM_SNG_GREEN: case GD_BITS_NORM_SNG_BLUE:
  case GD_BITS_NORM_DBL_RED: case GD_BITS_NORM_DBL_GREEN: case GD_BITS_NORM_DBL_BLUE:
  case GD_BITS_NORM_SNG_ALPHA: case GD_BITS_NORM_DBL_ALPHA: case GD_BITS_STENCIL:
    return 8;
  case GD_BITS_NORM_SNG_CMODE: case GD_BITS_NORM_DBL_CMODE: return 12;
  case GD_BITS_NORM_SNG_MMAP: case GD_BITS_NORM_DBL_MMAP: return 0;
  case GD_BITS_NORM_ZBUFFER: return 24;
  case GD_BITS_ACBUF: return 16;
  case GD_NVERTEX_POLY: return GD_NOLIMIT;
  case GD_CLIPPLANES: return 6;
  case GD_NSCRNS: return 1;
  case GD_WSYS: return GD_WSYS_4S;
  case GD_SCRNTYPE: return GD_SCRNTYPE_WM;
  case GD_BLEND: case GD_DITHER: case GD_LINESMOOTH_RGB: case GD_LOGICOP: case GD_PNTSMOOTH_RGB:
  case GD_READSOURCE: case GD_AFUNCTION: case GD_LIGHTING_TWOSIDE: case GD_POLYMODE:
  case GD_TEXTURE: case GD_TEXTURE_PERSP:
    return 1;
  default: return 0;
  }
}

/* The event queue. */

void qdevice(Device dev) {
  if (dev < IRIS_MAX_DEVICE) queued[dev] = 1;
}

void unqdevice(Device dev) {
  if (dev < IRIS_MAX_DEVICE) queued[dev] = 0;
}

Boolean isqueued(Device dev) { return dev < IRIS_MAX_DEVICE && queued[dev]; }

void qenter(Device dev, short val) { enqueue(dev, val); }

void qreset(void) {
  pump(0);
  q_head = q_count = 0;
}

long qtest(void) {
  pump(0);
  return q_count ? queue[q_head].dev : 0;
}

long qread(short *val) {
  unsigned short dev;
  pump(1);
  if (!q_count) {
    /* The window system cannot wait (memory windows): no event. */
    *val = 0;
    return 0;
  }
  dev = queue[q_head].dev;
  *val = queue[q_head].val;
  q_head = (q_head + 1) % QUEUE_SIZE;
  q_count--;
  return dev;
}

long getvaluator(Device dev) {
  pump(0);
  return dev < IRIS_MAX_DEVICE ? dev_state[dev] : 0;
}

Boolean getbutton(Device dev) {
  pump(0);
  return dev < IRIS_MAX_DEVICE && dev_state[dev] != 0;
}
