/* pup.c - the IRIS GL pop-up menus: newpup, addtopup, defpup, setpup,
 * dopup and freepup.
 *
 * A menu string has items separated by "|". Each item can have these
 * marks:
 *
 *   %t      the item is the title of the menu
 *   %x<n>   the item gives the value n (else its number, from 1)
 *   %F      the menu calls a function with the value (an argument)
 *   %f      the item calls a function with the value (an argument)
 *   %m      the item opens a submenu (an argument)
 *   %n      the item does not call the function of %F
 *   %l      a line follows the item
 *
 * dopup shows the menu at the cursor and waits until a mouse button
 * goes up. softgl draws the menu on the window with its own pixels, and
 * puts the window pixels back after. dopup gives the value of the item
 * under the cursor, or -1.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"
#include "font.h"

#define MAX_TEXT 64

typedef long (*pup_fn)(long);

typedef struct pup_item {
  char text[MAX_TEXT];
  long value;
  long submenu;
  pup_fn fn;
  int nofn;           /* %n */
  int line;           /* %l */
  unsigned long mode; /* PUP_NONE, PUP_GREY, PUP_BOX, PUP_CHECK */
} pup_item;

typedef struct pup_menu {
  int defined;
  char title[MAX_TEXT];
  pup_fn fn;          /* %F */
  pup_item *items;
  int count;
} pup_menu;

static iris_table menus;
static long next_menu = 1;

/* The layout of a shown menu, in window pixels. */
#define ROW_H (IRIS_FONT_HEIGHT + 4)
#define PAD 6

/* Gives a menu by its number, or NULL. */
static pup_menu *menu_of(long pup) {
  pup_menu *m = (pup_menu *)iris_table_find(&menus, (int)pup);
  return m && m->defined ? m : NULL;
}

long newpup(void) {
  pup_menu *m;
  while (menu_of(next_menu)) next_menu++;
  m = (pup_menu *)iris_table_get(&menus, (int)next_menu, sizeof(pup_menu));
  if (!m) return -1;
  m->defined = 1;
  return next_menu++;
}

/* Adds the items of str to m, and takes the arguments of %F, %f and %m
 * from ap. */
static void add_items(pup_menu *m, const char *str, va_list ap) {
  const char *p = str;
  while (*p) {
    pup_item it;
    int is_title = 0, n = 0;
    memset(&it, 0, sizeof it);
    it.value = m->count + 1;
    while (*p && *p != '|') {
      if (*p == '%' && p[1]) {
        switch (p[1]) {
        case 't': is_title = 1; break;
        case 'F': m->fn = va_arg(ap, pup_fn); break;
        case 'f': it.fn = va_arg(ap, pup_fn); break;
        case 'm': it.submenu = va_arg(ap, long); break;
        case 'n': it.nofn = 1; break;
        case 'l': it.line = 1; break;
        case 'x':
          it.value = strtol(p + 2, (char **)&p, 10);
          continue;
        default: break;
        }
        p += 2;
        continue;
      }
      if (n < MAX_TEXT - 1) it.text[n++] = *p;
      p++;
    }
    /* The text ends without the spaces before a mark. */
    while (n > 0 && it.text[n - 1] == ' ') it.text[--n] = '\0';
    if (*p == '|') p++;
    if (is_title) {
      memcpy(m->title, it.text, sizeof m->title);
      continue;
    }
    {
      pup_item *items = (pup_item *)realloc(m->items, (size_t)(m->count + 1) * sizeof *items);
      if (!items) return;
      m->items = items;
      m->items[m->count++] = it;
    }
  }
}

void addtopup(long pup, const char *str, ...) {
  pup_menu *m = menu_of(pup);
  va_list ap;
  if (!m) return;
  va_start(ap, str);
  add_items(m, str, ap);
  va_end(ap);
}

long defpup(const char *str, ...) {
  long pup = newpup();
  pup_menu *m = menu_of(pup);
  va_list ap;
  if (!m) return -1;
  va_start(ap, str);
  add_items(m, str, ap);
  va_end(ap);
  return pup;
}

/* entry counts from 1. */
void setpup(long pup, long entry, unsigned long mode) {
  pup_menu *m = menu_of(pup);
  if (m && entry >= 1 && entry <= m->count) m->items[entry - 1].mode = mode;
}

void freepup(long pup) {
  pup_menu *m = menu_of(pup);
  if (!m) return;
  free(m->items);
  memset(m, 0, sizeof *m);
}

/* Drawing of a menu in an RGBA image (bottom row first). */

typedef struct menu_image {
  unsigned char *px;
  int width, height;
} menu_image;

/* Fills a rectangle of the image (y from the bottom) with a gray. */
static void fill(menu_image *im, int x0, int y0, int w, int h, unsigned char gray) {
  int x, y;
  for (y = y0; y < y0 + h; y++)
    for (x = x0; x < x0 + w; x++) {
      unsigned char *d = im->px + ((size_t)y * (size_t)im->width + (size_t)x) * 4;
      d[0] = d[1] = d[2] = gray;
      d[3] = 255;
    }
}

/* Draws a string with its base line at y. */
static void text(menu_image *im, int x, int y, const char *s, unsigned char gray) {
  int r, c;
  for (; *s; s++, x += IRIS_FONT_WIDTH) {
    unsigned char ch = (unsigned char)*s;
    const unsigned char *g;
    if (ch < IRIS_FONT_FIRST || ch > IRIS_FONT_LAST) ch = '?';
    g = iris_font[ch - IRIS_FONT_FIRST];
    for (r = 0; r < IRIS_FONT_HEIGHT; r++)
      for (c = 0; c < IRIS_FONT_WIDTH; c++) {
        int px = x + c, py = y - IRIS_FONT_DESCENT + r;
        if ((g[r] & (0x80 >> c)) && px >= 0 && py >= 0 && px < im->width && py < im->height) {
          unsigned char *d = im->px + ((size_t)py * (size_t)im->width + (size_t)px) * 4;
          d[0] = d[1] = d[2] = gray;
        }
      }
  }
}

/* Draws menu m with item hi (from 0, or -1) in light text on dark. The
 * title is at the top; item 0 is under it. */
static void draw_menu(menu_image *im, const pup_menu *m, int hi) {
  int i, top = im->height - 1, has_title = m->title[0] != '\0';
  fill(im, 0, 0, im->width, im->height, 0);
  fill(im, 1, 1, im->width - 2, im->height - 2, 200);
  if (has_title) {
    fill(im, 1, top - ROW_H, im->width - 2, ROW_H, 90);
    text(im, PAD, top - ROW_H + 4 + IRIS_FONT_DESCENT, m->title, 255);
    top -= ROW_H;
  }
  for (i = 0; i < m->count; i++) {
    const pup_item *it = &m->items[i];
    int y = top - (i + 1) * ROW_H, fg = it->mode == PUP_GREY ? 140 : 0;
    if (i == hi && it->mode != PUP_GREY) {
      fill(im, 1, y, im->width - 2, ROW_H, 60);
      fg = 255;
    }
    text(im, PAD + 10, y + 4 + IRIS_FONT_DESCENT, it->text, (unsigned char)fg);
    if (it->mode == PUP_CHECK) text(im, PAD, y + 4 + IRIS_FONT_DESCENT, "*", (unsigned char)fg);
    if (it->mode == PUP_BOX || it->mode == PUP_CHECK) {
      fill(im, PAD - 1, y + 3, 7, 1, (unsigned char)fg);
      fill(im, PAD - 1, y + ROW_H - 4, 7, 1, (unsigned char)fg);
    }
    if (it->submenu) text(im, im->width - PAD - IRIS_FONT_WIDTH, y + 4 + IRIS_FONT_DESCENT, ">", (unsigned char)fg);
    if (it->line) fill(im, 1, y, im->width - 2, 1, 0);
  }
}

/* Gives the item (from 0) at window position x, y of a menu at mx, my
 * (bottom-left), or -1. */
static int item_at(const pup_menu *m, const menu_image *im, int mx, int my, long x, long y) {
  int top = my + im->height - 1 - (m->title[0] ? ROW_H : 0), i;
  if (x < mx || x >= mx + im->width) return -1;
  i = (int)((top - y) / ROW_H);
  return y <= top && i >= 0 && i < m->count ? i : -1;
}

long dopup(long pup) {
  pup_menu *m = menu_of(pup);
  iris_window *w = iris_cur;
  menu_image im;
  long ox, oy, ww, wh, mx, my, x, y, result = -1;
  int i, maxlen = 0, hi = -1, started_down;
  unsigned short dev;
  short val;
  if (!m || !w || m->count == 0) return -1;
  for (i = 0; i < m->count; i++) {
    int n = (int)strlen(m->items[i].text);
    if (n > maxlen) maxlen = n;
  }
  if ((int)strlen(m->title) > maxlen) maxlen = (int)strlen(m->title);
  im.width = maxlen * IRIS_FONT_WIDTH + 2 * PAD + 20;
  im.height = (m->count + (m->title[0] ? 1 : 0)) * ROW_H + 2;
  im.px = (unsigned char *)malloc((size_t)im.width * (size_t)im.height * 4);
  if (!im.px) return -1;
  /* The menu goes at the cursor, inside the window. */
  getorigin(&ox, &oy);
  getsize(&ww, &wh);
  x = getvaluator(MOUSEX) - ox;
  y = getvaluator(MOUSEY) - oy;
  mx = x - 4;
  my = y - im.height + 1 + 4;
  if (mx + im.width > ww) mx = ww - im.width;
  if (my < 0) my = 0;
  if (mx < 0) mx = 0;
  started_down = getbutton(RIGHTMOUSE) || getbutton(LEFTMOUSE) || getbutton(MIDDLEMOUSE);
  iris_menu_show(w, (int)mx, (int)my, im.width, im.height, NULL);
  for (;;) {
    hi = item_at(m, &im, (int)mx, (int)my, x, y);
    draw_menu(&im, m, hi);
    iris_menu_show(w, (int)mx, (int)my, im.width, im.height, im.px);
    if (!iris_menu_event(&dev, &val)) break;
    if (dev == MOUSEX) x = val - ox;
    if (dev == MOUSEY) y = val - oy;
    if (dev == RIGHTMOUSE || dev == LEFTMOUSE || dev == MIDDLEMOUSE) {
      if (val == 0 || !started_down) {
        hi = item_at(m, &im, (int)mx, (int)my, x, y);
        if (val == 0) break;
      }
    }
  }
  iris_menu_hide(w);
  free(im.px);
  if (hi >= 0 && m->items[hi].mode != PUP_GREY) {
    const pup_item *it = &m->items[hi];
    if (it->submenu) return dopup(it->submenu);
    result = it->value;
    if (it->fn) result = it->fn(result);
    if (m->fn && !it->nofn) result = m->fn(result);
  }
  return result;
}
