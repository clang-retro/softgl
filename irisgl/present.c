/* present.c - the bit planes of an IRIS GL window and how softgl shows
 * them: color map mode, the overlay and underlay planes, the pop-up
 * planes, drawmode, and the cursor.
 *
 * In RGB mode, the normal planes are the window context. In color map
 * mode, they are a softgl color index context in memory. The overlay
 * planes (also for PUPDRAW) and the underlay planes are color index
 * contexts too. To show a frame, softgl composes the planes into the
 * window context through their color maps:
 *
 *   an overlay index that is not 0          the overlay color
 *   else, in color map mode:
 *     a normal index 0 and an underlay index that is not 0
 *                                           the underlay color
 *     else                                  the color map color
 *   else (RGB mode)                         the RGB pixel
 *
 * Thus mapcolor changes the colors of pixels that are already drawn, as
 * on IRIS hardware. In RGB mode, softgl draws only the overlay pixels on
 * the window. For a single-buffered window, it puts the RGB pixels back
 * after the window shows the frame.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"
#include "softgl.h"

/* The bits of the planes in memory. */
#define CMODE_BITS 12
#define PUP_BITS 2

unsigned char iris_overmap[256][3], iris_undermap[256][3], iris_cursormap[4][3];

int iris_index_target(const iris_window *w) { return !w->rgb || w->drawmode != NORMALDRAW; }

/* Gives the plane of the current drawmode of w, or NULL for the window
 * context. */
static iris_plane *target_plane(iris_window *w) {
  switch (w->drawmode) {
  case OVERDRAW:
  case PUPDRAW: return &w->over;
  case UNDERDRAW: return &w->under;
  default: return w->rgb ? NULL : &w->ci;
  }
}

/* Gives the plane the size of the window, and makes its context when it
 * is new. share is the softgl context of the window. Gives 1 on
 * success. */
static int fit_plane(iris_window *w, iris_plane *p, int bits, sgl_context *share) {
  long x, y, width, height;
  iris_winsys()->geometry(w->ws, &x, &y, &width, &height);
  if (width < 1) width = 1;
  if (height < 1) height = 1;
  if (p->ctx && p->bits == bits && p->width == width && p->height == height) return 1;
  if (!p->ctx || p->bits != bits) {
    if (p->ctx) sgl_destroy_context(p->ctx);
    p->ctx = sgl_create_index_context(share, bits);
    p->bits = bits;
    if (!p->ctx) {
      p->bits = 0;
      return 0;
    }
  }
  free(p->buf);
  p->buf = (uint32_t *)calloc((size_t)width * (size_t)height, sizeof *p->buf);
  p->width = (int)width;
  p->height = (int)height;
  return p->buf && sgl_set_buffer(p->ctx, p->width, p->height, p->buf, p->width);
}

/* The view state that the planes of a window share: the matrices, the
 * viewport and the screen mask. */
typedef struct view_state {
  GLfloat proj[16], model[16];
  GLint viewport[4], scissor[4];
  GLint mode;
} view_state;

static void save_view(view_state *v) {
  glGetFloatv(GL_PROJECTION_MATRIX, v->proj);
  glGetFloatv(GL_MODELVIEW_MATRIX, v->model);
  glGetIntegerv(GL_VIEWPORT, v->viewport);
  glGetIntegerv(GL_SCISSOR_BOX, v->scissor);
  glGetIntegerv(GL_MATRIX_MODE, &v->mode);
}

static void load_view(const view_state *v) {
  glMatrixMode(GL_PROJECTION);
  glLoadMatrixf(v->proj);
  glMatrixMode(GL_MODELVIEW);
  glLoadMatrixf(v->model);
  glMatrixMode((GLenum)v->mode);
  glViewport(v->viewport[0], v->viewport[1], v->viewport[2], v->viewport[3]);
  glScissor(v->scissor[0], v->scissor[1], v->scissor[2], v->scissor[3]);
  glEnable(GL_SCISSOR_TEST);
}

/* Sets the state of a new plane context that the IRIS GL defaults need. */
static void init_plane_state(void) {
  glEnable(GL_SCISSOR_TEST);
  glDisable(GL_DITHER);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
}

void iris_target(iris_window *w) {
  iris_plane *p = target_plane(w);
  sgl_context *share;
  int bits, fresh;
  iris_winsys()->make_current(w->ws);
  if (!p) return;
  share = sgl_get_current();
  bits = p == &w->ci ? CMODE_BITS : p == &w->over ? (w->want_over > 0 ? w->want_over : PUP_BITS) : w->want_under;
  if (bits < 1) bits = PUP_BITS;
  fresh = !p->ctx;
  if (!fit_plane(w, p, bits, share)) return;
  sgl_make_current(p->ctx);
  if (fresh) init_plane_state();
}

/* Changes the drawing target and gives the new target the view state of
 * the old one. */
void drawmode(long mode) {
  iris_window *w = iris_cur;
  view_state v;
  if (!w || mode == w->drawmode) return;
  if (mode == CURSORDRAW) {
    /* The cursor planes have no drawing: only mapcolor uses the mode. */
    w->drawmode = mode;
    return;
  }
  save_view(&v);
  w->drawmode = mode;
  iris_target(w);
  load_view(&v);
}

long getdrawmode(void) { return iris_cur ? iris_cur->drawmode : NORMALDRAW; }

void overlay(long planes) {
  if (iris_cur) iris_cur->want_over = planes > 8 ? 8 : (int)planes;
}

void underlay(long planes) {
  if (iris_cur) iris_cur->want_under = planes > 8 ? 8 : (int)planes;
}

/* The color of the pop-up planes: index 1 to 3 of the overlay map. */
void pupcolor(unsigned long c) {
  IRIS_ITEM();
  if (iris_cur && (iris_cur->drawmode == PUPDRAW || iris_cur->drawmode == OVERDRAW)) glIndexi((GLint)c);
}

void iris_planes_config(iris_window *w) {
  /* A new configuration makes new planes the next time they are used. */
  iris_planes_free(w);
  w->drawmode = NORMALDRAW;
  if (!w->rgb) iris_target(w);
}

/* Frees one plane. */
static void free_plane(iris_plane *p) {
  if (p->ctx) {
    if (sgl_get_current() == p->ctx) sgl_make_current(NULL);
    sgl_destroy_context(p->ctx);
  }
  free(p->buf);
  memset(p, 0, sizeof *p);
}

void iris_planes_free(iris_window *w) {
  free_plane(&w->ci);
  free_plane(&w->over);
  free_plane(&w->under);
  free(w->image);
  w->image = NULL;
  w->image_size = 0;
}

/* Gives 1 when a plane has a pixel that is not 0. */
static int plane_used(const iris_plane *p) {
  size_t i, n = (size_t)p->width * (size_t)p->height;
  if (!p->ctx) return 0;
  for (i = 0; i < n; i++)
    if (p->buf[i]) return 1;
  return 0;
}

/* Gives the RGBA image of the planes of w, bottom row first, in
 * w->image. The alpha is 0 where the window pixel must stay (RGB mode
 * without an overlay pixel). Gives NULL when there is not sufficient
 * memory. */
static unsigned char *compose(iris_window *w, int width, int height) {
  size_t need = (size_t)width * (size_t)height * 4;
  int x, y, over = plane_used(&w->over), under = !w->rgb && plane_used(&w->under);
  uint32_t omask = w->over.bits ? (1u << w->over.bits) - 1u : 0;
  uint32_t umask = w->under.bits ? (1u << w->under.bits) - 1u : 0;
  if (w->image_size < need) {
    unsigned char *p = (unsigned char *)realloc(w->image, need);
    if (!p) return NULL;
    w->image = p;
    w->image_size = need;
  }
  for (y = 0; y < height; y++) {
    unsigned char *d = w->image + (size_t)(height - 1 - y) * (size_t)width * 4;
    for (x = 0; x < width; x++, d += 4) {
      const unsigned char *c = NULL;
      uint32_t o = over && y < w->over.height && x < w->over.width ? w->over.buf[y * w->over.width + x] & omask : 0;
      if (o) {
        c = iris_overmap[o];
      } else if (!w->rgb) {
        uint32_t n = y < w->ci.height && x < w->ci.width ? w->ci.buf[y * w->ci.width + x] % IRIS_COLORMAP_SIZE : 0;
        uint32_t u = under && n == 0 ? w->under.buf[y * w->under.width + x] & umask : 0;
        c = u ? iris_undermap[u] : iris_colormap[n];
      }
      if (c) {
        d[0] = c[0];
        d[1] = c[1];
        d[2] = c[2];
        d[3] = 255;
      } else {
        d[3] = 0;
      }
    }
  }
  return w->image;
}

/* Draws an RGBA image on the window context with its bottom-left corner
 * at x, y. With masked 1, only the pixels with alpha 255 change. */
static void draw_image(const unsigned char *image, int x, int y, int width, int height, int masked) {
  glPushAttrib(GL_ALL_ATTRIB_BITS);
  glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_STENCIL_TEST);
  glDisable(GL_BLEND);
  glDisable(GL_FOG);
  glDisable(GL_TEXTURE_2D);
  glDisable(GL_COLOR_LOGIC_OP);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glPixelZoom(1.0f, 1.0f);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  if (masked) {
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_ALPHA_TEST);
  } else {
    glDisable(GL_ALPHA_TEST);
  }
  glWindowPos2i(x, y);
  glDrawPixels(width, height, GL_RGBA, GL_UNSIGNED_BYTE, image);
  glPopClientAttrib();
  glPopAttrib();
}

void iris_present(iris_window *w, int swap) {
  long x, y, width, height;
  int need = !w->rgb || plane_used(&w->over);
  unsigned char *saved = NULL;
  if (!need) {
    if (swap)
      iris_winsys()->swap(w->ws);
    else
      iris_winsys()->flush(w->ws);
    return;
  }
  iris_winsys()->make_current(w->ws);
  iris_winsys()->geometry(w->ws, &x, &y, &width, &height);
  /* An RGB window keeps its pixels under the overlay. The back buffer of
   * a double-buffered window keeps them through the swap too. */
  if (w->rgb && (saved = (unsigned char *)malloc((size_t)width * (size_t)height * 4)) != NULL)
    glReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, saved);
  if (compose(w, (int)width, (int)height)) draw_image(w->image, 0, 0, (int)width, (int)height, w->rgb);
  if (swap) {
    iris_winsys()->swap(w->ws);
  } else {
    glFlush();
    iris_winsys()->flush(w->ws);
  }
  if (saved) {
    draw_image(saved, 0, 0, (int)width, (int)height, 0);
    free(saved);
  }
  iris_target(w);
}

/* Pop-up menus (pup.c) draw on the window context and put the pixels
 * back after. */

static struct {
  unsigned char *saved;
  int x, y, width, height;
} menu;

/* Shows the window after a change of its pixels. */
static void show_window(iris_window *w) {
  if (w->cfg.doublebuffer) {
    iris_winsys()->swap(w->ws);
  } else {
    glFlush();
    iris_winsys()->flush(w->ws);
  }
}

void iris_menu_show(iris_window *w, int x, int y, int width, int height, const unsigned char *rgba) {
  iris_winsys()->make_current(w->ws);
  if (!rgba) {
    /* The first call keeps the window pixels under the menu. */
    free(menu.saved);
    menu.saved = (unsigned char *)malloc((size_t)width * (size_t)height * 4);
    menu.x = x;
    menu.y = y;
    menu.width = width;
    menu.height = height;
    if (menu.saved) glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, menu.saved);
    return;
  }
  draw_image(rgba, x, y, width, height, 0);
  show_window(w);
}

void iris_menu_hide(iris_window *w) {
  iris_winsys()->make_current(w->ws);
  if (menu.saved) {
    draw_image(menu.saved, menu.x, menu.y, menu.width, menu.height, 0);
    show_window(w);
    free(menu.saved);
    menu.saved = NULL;
  }
  iris_target(w);
}

/* Cursors. */

typedef struct iris_cursor {
  int defined;
  unsigned short bits[64]; /* 16 x 16 or 32 x 32 pixels, rows bottom first */
  int size;                /* 16 or 32 */
  short xorig, yorig;
} iris_cursor;

static iris_table cursors;
static long cursor_type = C16X1;
static int cursor_visible = 1;
static int cursor_rgb[3] = {255, 0, 0};

/* Gives the cursor of the current window to the window system. */
static void apply_cursor(void) {
  const iris_cursor *c;
  if (!iris_cur || !iris_winsys()->set_cursor) return;
  c = (const iris_cursor *)iris_table_find(&cursors, iris_cur->cursor);
  if (c && c->defined)
    iris_winsys()->set_cursor(iris_cur->ws, c->bits, c->size, c->size, c->xorig, c->yorig, cursor_rgb[0],
                              cursor_rgb[1], cursor_rgb[2], cursor_visible);
  else
    iris_winsys()->set_cursor(iris_cur->ws, NULL, 0, 0, 0, 0, 0, 0, 0, cursor_visible);
}

void curstype(long type) { cursor_type = type; }

/* A cursor of C16X1 or C16X2 is 16 shorts; of C32X1 or C32X2, 64 shorts
 * (two for each row). The second plane of the X2 types is not used. */
void defcursor(short n, const unsigned short *curs) {
  iris_cursor *c;
  int size = cursor_type == C32X1 || cursor_type == C32X2 ? 32 : 16;
  if (n < 1 || !(c = (iris_cursor *)iris_table_get(&cursors, n, sizeof(iris_cursor)))) return;
  c->defined = 1;
  c->size = size;
  memcpy(c->bits, curs, (size_t)(size == 32 ? 64 : 16) * sizeof *curs);
}

void curorigin(short n, short xorigin, short yorigin) {
  iris_cursor *c = (iris_cursor *)iris_table_find(&cursors, n);
  if (!c) return;
  c->xorig = xorigin;
  c->yorig = yorigin;
}

/* The color of the cursor is entry 1 of the cursor map (mapcolor in
 * CURSORDRAW mode) when color is 1, else entry color of the color map. */
void setcursor(short index, Colorindex color, Colorindex wtm) {
  const unsigned char *rgb = color < 4 ? iris_cursormap[color ? color : 1] : iris_colormap[color % IRIS_COLORMAP_SIZE];
  (void)wtm;
  if (!iris_cur) return;
  iris_cur->cursor = index;
  cursor_rgb[0] = rgb[0];
  cursor_rgb[1] = rgb[1];
  cursor_rgb[2] = rgb[2];
  apply_cursor();
}

void RGBcursor(short index, short red, short green, short blue, short redm, short greenm, short bluem) {
  (void)redm, (void)greenm, (void)bluem;
  if (!iris_cur) return;
  iris_cur->cursor = index;
  cursor_rgb[0] = red;
  cursor_rgb[1] = green;
  cursor_rgb[2] = blue;
  apply_cursor();
}

void curson(void) {
  cursor_visible = 1;
  apply_cursor();
}

void cursoff(void) {
  cursor_visible = 0;
  apply_cursor();
}

void getcursor(short *index, Colorindex *color, Colorindex *wtm, Boolean *b) {
  *index = iris_cur ? iris_cur->cursor : 0;
  *color = 1;
  *wtm = 0;
  *b = cursor_visible;
}
