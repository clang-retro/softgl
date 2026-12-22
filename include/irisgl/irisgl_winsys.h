/* irisgl_winsys.h - the window system interface of the IRIS GL calls of
 * softgl.
 *
 * The IRIS GL layer (libsoftgl-irisgl.a) does not know a window system.
 * A window system library gives it windows, GL contexts and events
 * through the table irisgl_winsys_default. Link one of these libraries
 * after libsoftgl-irisgl.a:
 *
 *   libsoftgl-irisgl-mem.a  windows in memory, for tests and programs
 *                           without a display
 *   libsoftgl-irisgl-x11.a  X11 windows, on the GLX calls of softgl
 *
 * A port to a different window system gives its own table with the same
 * name. A program that uses only IRIS GL does not include this header.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_WINSYS_H
#define IRISGL_WINSYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The configuration of a new window, from prefsize, prefposition,
 * RGBmode, doublebuffer and zbuffer. */
typedef struct irisgl_wincfg {
  const char *title;
  long x, y;          /* the bottom-left corner on the screen, y up */
  long width, height; /* the size in pixels */
  int has_position;   /* 1: prefposition gave x and y */
  int doublebuffer;   /* 1: double buffered */
  int depth_bits;     /* the bits of the depth buffer, 0 for none */
  void *share;        /* a window whose display lists and textures the new
                       * context must share, or NULL */
} irisgl_wincfg;

/* An event of the window system. dev is a device number of
 * <gl/device.h> and val is its value. For MOUSEX and MOUSEY, val is the
 * position on the screen, with y up. For REDRAW and INPUTCHANGE, the
 * layer replaces val with the number of the window. */
typedef struct irisgl_event {
  void *win;          /* the window of the event, or NULL */
  unsigned short dev;
  short val;
} irisgl_event;

/* The calls of a window system. A window is a pointer of the window
 * system. */
typedef struct irisgl_winsys {
  const char *name;
  /* Opens a window with its GL context and makes the context current.
   * Gives NULL on failure. */
  void *(*open)(const irisgl_wincfg *cfg);
  /* Closes a window and destroys its context. */
  void (*close)(void *win);
  /* Makes the context of win current. */
  void (*make_current)(void *win);
  /* Gives win a new buffer configuration (gconfig) and makes its
   * context current. The GL state of the context can be lost. Gives 1
   * on success. */
  int (*reconfigure)(void *win, const irisgl_wincfg *cfg);
  /* Shows the back buffer (swapbuffers). */
  void (*swap)(void *win);
  /* Shows the frame of a single-buffered window (gflush, finish). */
  void (*flush)(void *win);
  /* Gives the bottom-left corner on the screen (y up) and the size. */
  void (*geometry)(void *win, long *x, long *y, long *width, long *height);
  /* Changes the title (wintitle). Can be NULL. */
  void (*set_title)(void *win, const char *title);
  /* Gives the next event in *ev and 1, or 0 when there is none. With
   * wait 1, it waits for an event. */
  int (*next_event)(int wait, irisgl_event *ev);
  /* Gives the size of the screen in pixels. */
  void (*screen_size)(long *width, long *height);
  /* Gives a time in milliseconds, for the timer devices. Can be NULL:
   * then the timers give no events. */
  unsigned long (*milliseconds)(void);
  /* Sets the cursor of win to a glyph of width x height pixels (bits:
   * one bit for each pixel, rows bottom first, each row a multiple of
   * 16 bits) with its hot spot at xorig, yorig, in the color r, g, b.
   * bits NULL gives the default cursor; visible 0 hides the cursor. Can
   * be NULL. */
  void (*set_cursor)(void *win, const unsigned short *bits, int width, int height, int xorig, int yorig,
                     int r, int g, int b, int visible);
} irisgl_winsys;

/* The window system of the program. The window system library gives
 * it. */
extern const irisgl_winsys irisgl_winsys_default;

/* The calls of the memory window system (libsoftgl-irisgl-mem.a), for
 * tests. */

/* Gives the shown frame of window gid: the front buffer of a
 * double-buffered window, after the last swapbuffers. Each pixel is
 * 0xAARRGGBB, the top row first. Gives NULL for an incorrect gid. */
const uint32_t *irisgl_mem_frame(long gid, int *width, int *height);

/* Puts an event in the input of the memory window system, as if a
 * person pressed a key or moved the mouse. gid is the window number,
 * or 0 for no window. */
void irisgl_mem_post(long gid, unsigned short dev, short val);

/* Moves the clock of the memory window system forward, for the timer
 * devices. */
void irisgl_mem_advance(unsigned long milliseconds);

#ifdef __cplusplus
}
#endif

#endif /* IRISGL_WINSYS_H */
