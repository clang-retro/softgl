/* winsys_x11.c - the X11 window system of the IRIS GL calls of softgl
 * (libsoftgl-irisgl-x11.a).
 *
 * Each IRIS GL window is an X11 window with a GLX context of softgl
 * (libsoftgl-x11.a). The X server does not need the GLX extension. The
 * X events become IRIS GL devices:
 *
 *   Expose, a change of size   REDRAW
 *   a key                      KEYBD (the ASCII code) and the key device
 *   a mouse button             LEFTMOUSE, MIDDLEMOUSE, RIGHTMOUSE
 *   pointer motion             MOUSEX, MOUSEY (screen position, y up)
 *   the pointer goes in, out   INPUTCHANGE
 *   the window manager closes  WINQUIT
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include <GL/glx.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "irisgl_int.h"

typedef struct x11_window {
  Window win;
  GLXContext ctx;
  int width, height;
  Cursor cursor;     /* the cursor of setcursor, or None */
} x11_window;

static Display *dpy;
static Atom wm_delete;

/* IRIS GL events made from one X event, and not yet given. */
#define PENDING_SIZE 8
static irisgl_event pending[PENDING_SIZE];
static int pend_head, pend_count;

/* The key devices of the X11 keys. */
static const struct {
  KeySym sym;
  unsigned short dev;
} keymap[] = {
    {XK_Escape, ESCKEY},       {XK_Tab, TABKEY},           {XK_Return, RETKEY},
    {XK_space, SPACEKEY},      {XK_BackSpace, BACKSPACEKEY}, {XK_Delete, DELKEY},
    {XK_Left, LEFTARROWKEY},   {XK_Right, RIGHTARROWKEY},  {XK_Up, UPARROWKEY},
    {XK_Down, DOWNARROWKEY},   {XK_Shift_L, LEFTSHIFTKEY}, {XK_Shift_R, RIGHTSHIFTKEY},
    {XK_Control_L, LEFTCTRLKEY}, {XK_Control_R, RIGHTCTRLKEY}, {XK_Alt_L, LEFTALTKEY},
    {XK_Alt_R, RIGHTALTKEY},   {XK_Caps_Lock, CAPSLOCKKEY}, {XK_Home, HOMEKEY},
    {XK_End, ENDKEY},          {XK_Prior, PAGEUPKEY},      {XK_Next, PAGEDOWNKEY},
    {XK_Insert, INSERTKEY},    {XK_minus, MINUSKEY},       {XK_equal, EQUALKEY},
    {XK_comma, COMMAKEY},      {XK_period, PERIODKEY},     {XK_slash, VIRGULEKEY},
    {XK_semicolon, SEMICOLONKEY}, {XK_apostrophe, QUOTEKEY}, {XK_grave, ACCENTGRAVEKEY},
    {XK_backslash, BACKSLASHKEY}, {XK_bracketleft, LEFTBRACKETKEY}, {XK_bracketright, RIGHTBRACKETKEY},
};

/* The devices of the letters a to z and the digits 0 to 9. */
static const unsigned short letter_dev[26] = {AKEY, BKEY, CKEY, DKEY, EKEY, FKEY, GKEY, HKEY, IKEY,
                                              JKEY, KKEY, LKEY, MKEY, NKEY, OKEY, PKEY, QKEY, RKEY,
                                              SKEY, TKEY, UKEY, VKEY, WKEY, XKEY, YKEY, ZKEY};
static const unsigned short digit_dev[10] = {ZEROKEY, ONEKEY, TWOKEY,   THREEKEY, FOURKEY,
                                             FIVEKEY, SIXKEY, SEVENKEY, EIGHTKEY, NINEKEY};

/* Gives the IRIS GL device of a key, or 0. */
static unsigned short key_device(KeySym sym) {
  size_t i;
  if (sym >= XK_a && sym <= XK_z) return letter_dev[sym - XK_a];
  if (sym >= XK_A && sym <= XK_Z) return letter_dev[sym - XK_A];
  if (sym >= XK_0 && sym <= XK_9) return digit_dev[sym - XK_0];
  if (sym >= XK_F1 && sym <= XK_F12) return (unsigned short)(F1KEY + (sym - XK_F1));
  for (i = 0; i < sizeof keymap / sizeof keymap[0]; i++)
    if (keymap[i].sym == sym) return keymap[i].dev;
  return 0;
}

/* Opens the display when it is not open. Gives 1 when it is open. */
static int open_display(void) {
  if (dpy) return 1;
  dpy = XOpenDisplay(NULL);
  if (!dpy) return 0;
  wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
  return 1;
}

/* Makes a GLX context for cfg on the visual of the window, with the
 * display lists and textures of share. */
static GLXContext make_context(const irisgl_wincfg *cfg, GLXContext share, XVisualInfo **vis_out) {
  int attribs[8], n = 0;
  XVisualInfo *vis;
  GLXContext ctx;
  attribs[n++] = GLX_RGBA;
  if (cfg->doublebuffer) attribs[n++] = GLX_DOUBLEBUFFER;
  attribs[n++] = GLX_DEPTH_SIZE;
  attribs[n++] = cfg->depth_bits > 0 ? cfg->depth_bits : 16;
  attribs[n] = None;
  vis = glXChooseVisual(dpy, DefaultScreen(dpy), attribs);
  if (!vis) return NULL;
  ctx = glXCreateContext(dpy, vis, share, True);
  if (vis_out)
    *vis_out = vis;
  else
    XFree(vis);
  return ctx;
}

static void *x11_open(const irisgl_wincfg *cfg) {
  x11_window *w;
  XVisualInfo *vis;
  XSetWindowAttributes swa;
  XSizeHints hints;
  long y;
  if (!open_display() || !(w = (x11_window *)calloc(1, sizeof *w))) return NULL;
  w->ctx = make_context(cfg, cfg->share ? ((x11_window *)cfg->share)->ctx : NULL, &vis);
  if (!w->ctx) {
    free(w);
    return NULL;
  }
  w->width = (int)cfg->width;
  w->height = (int)cfg->height;
  /* IRIS GL counts y up from the bottom of the screen. */
  y = DisplayHeight(dpy, vis->screen) - cfg->y - cfg->height;
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vis->screen), vis->visual, AllocNone);
  swa.border_pixel = 0;
  swa.event_mask = ExposureMask | StructureNotifyMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                   ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask;
  w->win = XCreateWindow(dpy, RootWindow(dpy, vis->screen), cfg->has_position ? (int)cfg->x : 0,
                         cfg->has_position ? (int)y : 0, (unsigned)w->width, (unsigned)w->height, 0, vis->depth,
                         InputOutput, vis->visual, CWColormap | CWBorderPixel | CWEventMask, &swa);
  XFree(vis);
  hints.flags = PSize | (cfg->has_position ? USPosition : 0);
  hints.x = (int)cfg->x;
  hints.y = (int)y;
  hints.width = w->width;
  hints.height = w->height;
  XSetWMNormalHints(dpy, w->win, &hints);
  XStoreName(dpy, w->win, cfg->title ? cfg->title : "");
  XSetWMProtocols(dpy, w->win, &wm_delete, 1);
  XMapWindow(dpy, w->win);
  glXMakeCurrent(dpy, w->win, w->ctx);
  return w;
}

static void x11_close(void *p) {
  x11_window *w = (x11_window *)p;
  if (w->cursor) XFreeCursor(dpy, w->cursor);
  if (glXGetCurrentContext() == w->ctx) glXMakeCurrent(dpy, None, NULL);
  glXDestroyContext(dpy, w->ctx);
  XDestroyWindow(dpy, w->win);
  XFlush(dpy);
  free(w);
}

static void x11_make_current(void *p) {
  x11_window *w = (x11_window *)p;
  glXMakeCurrent(dpy, w->win, w->ctx);
}

/* A new context for the new buffers. It shares the display lists and
 * textures of the old one. */
static int x11_reconfigure(void *p, const irisgl_wincfg *cfg) {
  x11_window *w = (x11_window *)p;
  GLXContext ctx = make_context(cfg, w->ctx, NULL);
  if (cfg->width != w->width || cfg->height != w->height) {
    XResizeWindow(dpy, w->win, (unsigned)cfg->width, (unsigned)cfg->height);
    w->width = (int)cfg->width;
    w->height = (int)cfg->height;
  }
  if (!ctx) {
    glXMakeCurrent(dpy, w->win, w->ctx);
    return 0;
  }
  glXMakeCurrent(dpy, w->win, ctx);
  glXDestroyContext(dpy, w->ctx);
  w->ctx = ctx;
  return 1;
}

static void x11_swap(void *p) { glXSwapBuffers(dpy, ((x11_window *)p)->win); }

/* gflush and finish already called glFlush or glFinish, which show a
 * single-buffered frame. */
static void x11_flush(void *p) { (void)p; }

static void x11_geometry(void *p, long *x, long *y, long *width, long *height) {
  x11_window *w = (x11_window *)p;
  XWindowAttributes a;
  Window child;
  int rx = 0, ry = 0;
  XGetWindowAttributes(dpy, w->win, &a);
  XTranslateCoordinates(dpy, w->win, a.root, 0, 0, &rx, &ry, &child);
  *width = a.width;
  *height = a.height;
  *x = rx;
  *y = DisplayHeight(dpy, DefaultScreen(dpy)) - ry - a.height;
}

static void x11_set_title(void *p, const char *title) { XStoreName(dpy, ((x11_window *)p)->win, title); }

/* Adds an IRIS GL event for the X window xw. */
static void add_event(Window xw, unsigned short dev, short val) {
  long gid;
  irisgl_event *e;
  if (pend_count == PENDING_SIZE) return;
  e = &pending[(pend_head + pend_count++) % PENDING_SIZE];
  e->win = NULL;
  e->dev = dev;
  e->val = val;
  for (gid = 1; gid <= IRIS_MAX_WINDOWS; gid++) {
    iris_window *iw = iris_window_of(gid);
    if (iw && ((x11_window *)iw->ws)->win == xw) e->win = iw->ws;
  }
}

/* Changes one X event to IRIS GL events. */
static void translate_event(XEvent *ev) {
  Window xw = ev->xany.window;
  switch (ev->type) {
  case Expose:
    if (ev->xexpose.count == 0) add_event(xw, REDRAW, 0);
    break;
  case ConfigureNotify: add_event(xw, REDRAW, 0); break;
  case KeyPress:
  case KeyRelease: {
    char text[8];
    KeySym sym = NoSymbol;
    int n = XLookupString(&ev->xkey, text, sizeof text, &sym, NULL);
    unsigned short dev = key_device(sym);
    if (ev->type == KeyPress && n == 1) add_event(xw, KEYBD, (short)(unsigned char)text[0]);
    if (dev) add_event(xw, dev, ev->type == KeyPress);
    break;
  }
  case ButtonPress:
  case ButtonRelease: {
    static const unsigned short buttons[4] = {0, LEFTMOUSE, MIDDLEMOUSE, RIGHTMOUSE};
    if (ev->xbutton.button <= 3) add_event(xw, buttons[ev->xbutton.button], ev->type == ButtonPress);
    break;
  }
  case MotionNotify:
    add_event(xw, MOUSEX, (short)ev->xmotion.x_root);
    add_event(xw, MOUSEY, (short)(DisplayHeight(dpy, DefaultScreen(dpy)) - 1 - ev->xmotion.y_root));
    break;
  case EnterNotify: add_event(xw, INPUTCHANGE, 1); break;
  case LeaveNotify: add_event(xw, INPUTCHANGE, 0); break;
  case ClientMessage:
    if ((Atom)ev->xclient.data.l[0] == wm_delete) add_event(xw, WINQUIT, 0);
    break;
  }
}

static int x11_next_event(int wait, irisgl_event *out) {
  if (!dpy) return 0;
  while (!pend_count && (wait || XPending(dpy))) {
    XEvent ev;
    XNextEvent(dpy, &ev);
    translate_event(&ev);
  }
  if (!pend_count) return 0;
  *out = pending[pend_head];
  pend_head = (pend_head + 1) % PENDING_SIZE;
  pend_count--;
  return 1;
}

static void x11_screen_size(long *width, long *height) {
  *width = *height = 0;
  if (!open_display()) return;
  *width = DisplayWidth(dpy, DefaultScreen(dpy));
  *height = DisplayHeight(dpy, DefaultScreen(dpy));
}

static unsigned long x11_milliseconds(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (unsigned long)tv.tv_sec * 1000UL + (unsigned long)tv.tv_usec / 1000UL;
}

/* Makes an X cursor from the IRIS GL glyph: rows bottom first, 16 bits
 * for each row part, the leftmost pixel in the top bit. X wants rows top
 * first, the leftmost pixel in the low bit. */
static void x11_set_cursor(void *p, const unsigned short *bits, int width, int height, int xorig, int yorig, int r,
                           int g, int b, int visible) {
  x11_window *w = (x11_window *)p;
  unsigned char data[32 * 4], mask[32 * 4];
  int words = width / 16, row_bytes = width / 8, y, x;
  Pixmap src, msk;
  XColor fg, bg;
  if (w->cursor) {
    XFreeCursor(dpy, w->cursor);
    w->cursor = None;
  }
  if (visible && !bits) {
    XUndefineCursor(dpy, w->win);
    return;
  }
  memset(data, 0, sizeof data);
  memset(mask, 0, sizeof mask);
  if (visible) {
    for (y = 0; y < height; y++)
      for (x = 0; x < width; x++) {
        unsigned short word = bits[(height - 1 - y) * words + x / 16];
        if (word & (0x8000 >> (x & 15))) {
          data[y * row_bytes + x / 8] |= (unsigned char)(1 << (x & 7));
          mask[y * row_bytes + x / 8] |= (unsigned char)(1 << (x & 7));
        }
      }
  }
  src = XCreateBitmapFromData(dpy, w->win, (const char *)data, (unsigned)width ? (unsigned)width : 16,
                              (unsigned)height ? (unsigned)height : 16);
  msk = XCreateBitmapFromData(dpy, w->win, (const char *)mask, (unsigned)width ? (unsigned)width : 16,
                              (unsigned)height ? (unsigned)height : 16);
  fg.red = (unsigned short)(r * 257);
  fg.green = (unsigned short)(g * 257);
  fg.blue = (unsigned short)(b * 257);
  bg.red = bg.green = bg.blue = 0;
  w->cursor = XCreatePixmapCursor(dpy, src, msk, &fg, &bg, (unsigned)xorig, (unsigned)(height - 1 - yorig));
  XFreePixmap(dpy, src);
  XFreePixmap(dpy, msk);
  XDefineCursor(dpy, w->win, w->cursor);
}

const irisgl_winsys irisgl_winsys_default = {
    "x11",     x11_open,     x11_close,     x11_make_current, x11_reconfigure, x11_swap,
    x11_flush, x11_geometry, x11_set_title, x11_next_event,   x11_screen_size,
    x11_milliseconds, x11_set_cursor,
};
