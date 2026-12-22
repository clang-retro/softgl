/* winsys_mem.c - the memory window system of the IRIS GL calls of
 * softgl (libsoftgl-irisgl-mem.a).
 *
 * Each window is a softgl context with a color buffer in memory. A
 * double-buffered window also has a front buffer: swapbuffers copies the
 * drawn buffer to it. irisgl_mem_frame gives the shown buffer to the
 * program, and irisgl_mem_post gives the event queue input. The screen
 * is 1280 x 1024 pixels. qread does not wait: with no input it gives 0.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"
#include "softgl.h"

#define SCREEN_W 1280
#define SCREEN_H 1024

typedef struct mem_window {
  sgl_context *ctx;
  long x, y;
  int width, height;
  int doublebuffer;
  uint32_t *back;   /* the buffer that softgl draws */
  uint32_t *front;  /* the shown buffer of a double-buffered window */
} mem_window;

/* The input that irisgl_mem_post gave. */
#define INPUT_SIZE 64
static irisgl_event input[INPUT_SIZE];
static int in_head, in_count;

/* The clock of irisgl_mem_advance. */
static unsigned long clock_ms;

static unsigned long mem_milliseconds(void) { return clock_ms; }

void irisgl_mem_advance(unsigned long milliseconds) { clock_ms += milliseconds; }

/* Gives win the buffers of cfg. Gives 1 on success. */
static int mem_buffers(mem_window *win, const irisgl_wincfg *cfg) {
  size_t n = (size_t)cfg->width * (size_t)cfg->height;
  uint32_t *back = (uint32_t *)calloc(n, sizeof *back), *front = NULL;
  if (!back) return 0;
  if (cfg->doublebuffer && !(front = (uint32_t *)calloc(n, sizeof *front))) {
    free(back);
    return 0;
  }
  if (!sgl_set_buffer(win->ctx, (int)cfg->width, (int)cfg->height, back, cfg->width)) {
    free(back);
    free(front);
    return 0;
  }
  free(win->back);
  free(win->front);
  win->back = back;
  win->front = front;
  win->width = (int)cfg->width;
  win->height = (int)cfg->height;
  win->doublebuffer = cfg->doublebuffer;
  win->x = cfg->has_position ? cfg->x : 0;
  win->y = cfg->has_position ? cfg->y : 0;
  return 1;
}

static void mem_close(void *w) {
  mem_window *win = (mem_window *)w;
  sgl_destroy_context(win->ctx);
  free(win->back);
  free(win->front);
  free(win);
}

static void *mem_open(const irisgl_wincfg *cfg) {
  mem_window *win = (mem_window *)calloc(1, sizeof *win);
  if (!win) return NULL;
  win->ctx = sgl_create_context(cfg->share ? ((mem_window *)cfg->share)->ctx : NULL);
  if (!win->ctx || !mem_buffers(win, cfg) || !sgl_make_current(win->ctx)) {
    if (win->ctx) sgl_destroy_context(win->ctx);
    free(win->back);
    free(win);
    return NULL;
  }
  return win;
}

static void mem_make_current(void *w) { sgl_make_current(((mem_window *)w)->ctx); }

/* The context keeps its state: only the buffers change. */
static int mem_reconfigure(void *w, const irisgl_wincfg *cfg) {
  mem_window *win = (mem_window *)w;
  int ok = mem_buffers(win, cfg);
  sgl_make_current(win->ctx);
  return ok;
}

static void mem_swap(void *w) {
  mem_window *win = (mem_window *)w;
  glFinish();
  if (win->front) memcpy(win->front, win->back, (size_t)win->width * (size_t)win->height * sizeof *win->back);
}

static void mem_flush(void *w) { (void)w; }

static void mem_geometry(void *w, long *x, long *y, long *width, long *height) {
  mem_window *win = (mem_window *)w;
  *x = win->x;
  *y = win->y;
  *width = win->width;
  *height = win->height;
}

static int mem_next_event(int wait, irisgl_event *ev) {
  (void)wait;
  if (!in_count) return 0;
  *ev = input[in_head];
  in_head = (in_head + 1) % INPUT_SIZE;
  in_count--;
  return 1;
}

static void mem_screen_size(long *width, long *height) {
  *width = SCREEN_W;
  *height = SCREEN_H;
}

const irisgl_winsys irisgl_winsys_default = {
    "memory",     mem_open,     mem_close,      mem_make_current, mem_reconfigure, mem_swap,
    mem_flush,    mem_geometry, NULL,           mem_next_event,   mem_screen_size,
    mem_milliseconds, NULL,
};

const uint32_t *irisgl_mem_frame(long gid, int *width, int *height) {
  iris_window *w = iris_window_of(gid);
  mem_window *win;
  if (!w) return NULL;
  win = (mem_window *)w->ws;
  *width = win->width;
  *height = win->height;
  if (!win->doublebuffer) glFinish();
  return win->doublebuffer ? win->front : win->back;
}

void irisgl_mem_post(long gid, unsigned short dev, short val) {
  iris_window *w = iris_window_of(gid);
  if (in_count == INPUT_SIZE) return;
  input[(in_head + in_count) % INPUT_SIZE].win = w ? w->ws : NULL;
  input[(in_head + in_count) % INPUT_SIZE].dev = dev;
  input[(in_head + in_count) % INPUT_SIZE].val = val;
  in_count++;
}
