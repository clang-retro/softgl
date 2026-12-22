/* fm.c - the IRIS font manager calls of softgl, on the built-in font.
 *
 * Each font name gives the 6 x 13 pixel font of the IRIS GL calls. A
 * font of fmscalefont has the scale as its height in pixels (the
 * ascent and the descent). softgl makes the characters of each size
 * from the built-in characters, with the nearest pixel, the first time
 * that a program draws them.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"
#include "../include/irisgl/fmclient.h"
#include "font.h"

#define NCHARS (IRIS_FONT_LAST - IRIS_FONT_FIRST + 1)

typedef struct fm_font {
  char name[64];
  int height;              /* the height of the cell in pixels */
  int width;               /* the width of each character */
  int descent;
  double matrix[2][2];
  unsigned char *bits;     /* the characters at this size, or NULL until used */
  int row_bytes;           /* the bytes of one row of a character */
} fm_font;

static fm_font *current;
static char font_path[256] = "";

/* Makes a font of the built-in characters at height pixels. */
static fm_font *new_font(const char *name, int height) {
  fm_font *f = (fm_font *)calloc(1, sizeof *f);
  if (!f) return NULL;
  strncpy(f->name, name ? name : "", sizeof f->name - 1);
  f->height = height < 1 ? 1 : height;
  f->width = (IRIS_FONT_WIDTH * f->height + IRIS_FONT_HEIGHT / 2) / IRIS_FONT_HEIGHT;
  if (f->width < 1) f->width = 1;
  f->descent = (IRIS_FONT_DESCENT * f->height + IRIS_FONT_HEIGHT / 2) / IRIS_FONT_HEIGHT;
  f->matrix[0][0] = f->matrix[1][1] = f->height;
  f->row_bytes = (f->width + 7) / 8;
  return f;
}

/* Makes the characters of f at its size: each pixel takes the nearest
 * pixel of the built-in character. Gives 0 when there is not
 * sufficient memory. */
static int make_bits(fm_font *f) {
  int c, x, y;
  size_t size = (size_t)f->row_bytes * (size_t)f->height;
  if (f->bits) return 1;
  f->bits = (unsigned char *)calloc(NCHARS, size);
  if (!f->bits) return 0;
  for (c = 0; c < NCHARS; c++) {
    unsigned char *d = f->bits + (size_t)c * size;
    for (y = 0; y < f->height; y++) {
      const unsigned char row = iris_font[c][y * IRIS_FONT_HEIGHT / f->height];
      for (x = 0; x < f->width; x++)
        if (row & (0x80 >> (x * IRIS_FONT_WIDTH / f->width))) d[y * f->row_bytes + x / 8] |= (unsigned char)(0x80 >> (x & 7));
    }
  }
  return 1;
}

void fminit(void) {}

fmfonthandle fmfindfont(const char *face) { return new_font(face, IRIS_FONT_HEIGHT); }

fmfonthandle fmscalefont(fmfonthandle fh, double scale) {
  const fm_font *f = (const fm_font *)fh;
  return f ? new_font(f->name, (int)floor(scale + 0.5)) : NULL;
}

/* softgl cannot turn or slant the characters: the matrix gives the size
 * only (the length of its second row). */
fmfonthandle fmmakefont(fmfonthandle fh, double matrix[3][2]) {
  const fm_font *f = (const fm_font *)fh;
  fm_font *n;
  if (!f) return NULL;
  n = new_font(f->name, (int)floor(sqrt(matrix[1][0] * matrix[1][0] + matrix[1][1] * matrix[1][1]) + 0.5));
  if (n) {
    n->matrix[0][0] = matrix[0][0];
    n->matrix[0][1] = matrix[0][1];
    n->matrix[1][0] = matrix[1][0];
    n->matrix[1][1] = matrix[1][1];
  }
  return n;
}

void fmsetfont(fmfonthandle fh) { current = (fm_font *)fh; }

void fmfreefont(fmfonthandle fh) {
  fm_font *f = (fm_font *)fh;
  if (!f) return;
  if (current == f) current = NULL;
  free(f->bits);
  free(f);
}

/* Draws one character at the character position. */
static void draw_char(const fm_font *f, unsigned char c) {
  if (c < IRIS_FONT_FIRST || c > IRIS_FONT_LAST) c = '?';
  glBitmap(f->width, f->height, 0.0f, (float)f->descent, (float)f->width, 0.0f,
           f->bits + (size_t)(c - IRIS_FONT_FIRST) * (size_t)f->row_bytes * (size_t)f->height);
}

long fmprstr(const char *str) {
  GLfloat pos[4];
  GLboolean valid = GL_FALSE;
  IRIS_ITEM();
  if (!current || !make_bits(current)) return -1;
  glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
  if (!valid) return -1;
  /* The current color, as for charstr. */
  glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
  glWindowPos3f(pos[0], pos[1], pos[2]);
  for (; *str; str++) draw_char(current, (unsigned char)*str);
  return 0;
}

void fmprchar(char c) {
  char s[2] = {c, 0};
  fmprstr(s);
}

long fmgetstrwidth(fmfonthandle fh, const char *str) {
  const fm_font *f = (const fm_font *)fh;
  return f ? (long)strlen(str) * f->width : 0;
}

long fmgetchrwidth(fmfonthandle fh, unsigned int c) {
  const fm_font *f = (const fm_font *)fh;
  (void)c;
  return f ? f->width : 0;
}

long fmgetfontinfo(fmfonthandle fh, fmfontinfo *info) {
  const fm_font *f = (const fm_font *)fh;
  if (!f) return -1;
  memset(info, 0, sizeof *info);
  info->fixed_width = 1;
  info->xorig = 0;
  info->yorig = f->descent;
  info->xsize = f->width;
  info->ysize = f->height;
  info->height = f->height;
  info->nglyphs = NCHARS;
  info->matrix00 = f->matrix[0][0];
  info->matrix01 = f->matrix[0][1];
  info->matrix10 = f->matrix[1][0];
  info->matrix11 = f->matrix[1][1];
  info->resolution = 72;
  return 0;
}

/* Copies the font name to str (len bytes). Gives the length. */
long fmgetfontname(fmfonthandle fh, long len, char *str) {
  const fm_font *f = (const fm_font *)fh;
  if (!f || len < 1) return -1;
  strncpy(str, f->name, (size_t)len - 1);
  str[len - 1] = '\0';
  return (long)strlen(str);
}

long fmgetcomment(fmfonthandle fh, long len, char *str) {
  static const char comment[] = "softgl built-in font (X11 misc-misc 6x13, public domain)";
  if (!fh || len < 1) return -1;
  strncpy(str, comment, (size_t)len - 1);
  str[len - 1] = '\0';
  return (long)strlen(str);
}

/* softgl has one font. Its usual IRIS names all give it. */
void fmenumerate(void (*callback)(char *name)) {
  static char name[] = "Screen";
  callback(name);
}

void fmsetpath(const char *path) {
  strncpy(font_path, path ? path : "", sizeof font_path - 1);
}

char *fmfontpath(void) { return font_path; }

void fmcachelimit(long limit) { (void)limit; }

long fmgetcacheused(void) { return 0; }
