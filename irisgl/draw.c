/* draw.c - the old IRIS GL drawing calls: the current graphics position
 * (move, draw, pnt), rectangles, circles, arcs, polygons, and text in
 * the built-in font.
 *
 * Each call has variants for Coord (float), Icoord (long) and Scoord
 * (short) arguments, and 2D variants with z 0. Macros make the variants
 * from one float function.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"
#include "font.h"

#define IRIS_PI 3.14159265358979323846

/* The segments of a full circle. */
#define CIRCLE_SEGMENTS 64

/* Makes the Icoord and Scoord variants of a call with 3 coordinates,
 * and the 2D variants of all three. */
#define IRIS_XYZ(name, fn)                                                                    \
  void name##i(Icoord x, Icoord y, Icoord z) { fn((float)x, (float)y, (float)z); }            \
  void name##s(Scoord x, Scoord y, Scoord z) { fn((float)x, (float)y, (float)z); }            \
  void name##2(Coord x, Coord y) { fn(x, y, 0.0f); }                                          \
  void name##2i(Icoord x, Icoord y) { fn((float)x, (float)y, 0.0f); }                         \
  void name##2s(Scoord x, Scoord y) { fn((float)x, (float)y, 0.0f); }

/* Makes the Icoord and Scoord variants of a call with 4 coordinates. */
#define IRIS_RECT(name)                                                                          \
  void name##i(Icoord x1, Icoord y1, Icoord x2, Icoord y2) {                                     \
    name((float)x1, (float)y1, (float)x2, (float)y2);                                           \
  }                                                                                              \
  void name##s(Scoord x1, Scoord y1, Scoord x2, Scoord y2) { name((float)x1, (float)y1, (float)x2, (float)y2); }

/* Makes the Icoord and Scoord variants of a circle call. */
#define IRIS_CIRC(name)                                                                       \
  void name##i(Icoord x, Icoord y, Icoord r) { name((float)x, (float)y, (float)r); }          \
  void name##s(Scoord x, Scoord y, Scoord r) { name((float)x, (float)y, (float)r); }

/* Makes the Icoord and Scoord variants of an arc call. */
#define IRIS_ARC(name)                                                                                   \
  void name##i(Icoord x, Icoord y, Icoord r, Angle a, Angle b) { name((float)x, (float)y, (float)r, a, b); } \
  void name##s(Scoord x, Scoord y, Scoord r, Angle a, Angle b) { name((float)x, (float)y, (float)r, a, b); }

/* Sends a vertex with z 0. */
static void iris_vertex2(float x, float y) { iris_vertex4(x, y, 0.0f, 1.0f); }

/* The current graphics position. */

/* Sets the current graphics position. */
static void set_gpos(float x, float y, float z) {
  if (!iris_cur) return;
  iris_cur->gpos[0] = x;
  iris_cur->gpos[1] = y;
  iris_cur->gpos[2] = z;
}

void move(Coord x, Coord y, Coord z) { set_gpos(x, y, z); }
IRIS_XYZ(move, move)

void rmv(Coord dx, Coord dy, Coord dz) {
  if (iris_cur) set_gpos(iris_cur->gpos[0] + dx, iris_cur->gpos[1] + dy, iris_cur->gpos[2] + dz);
}
IRIS_XYZ(rmv, rmv)

/* Draws a line from the current graphics position to x, y, z, which
 * becomes the new position. */
void draw(Coord x, Coord y, Coord z) {
  if (!iris_cur) return;
  iris_begin(GL_LINES);
  iris_vertex4(iris_cur->gpos[0], iris_cur->gpos[1], iris_cur->gpos[2], 1.0f);
  iris_vertex4(x, y, z, 1.0f);
  iris_end();
  set_gpos(x, y, z);
}
IRIS_XYZ(draw, draw)

void rdr(Coord dx, Coord dy, Coord dz) {
  if (iris_cur) draw(iris_cur->gpos[0] + dx, iris_cur->gpos[1] + dy, iris_cur->gpos[2] + dz);
}
IRIS_XYZ(rdr, rdr)

void pnt(Coord x, Coord y, Coord z) {
  iris_begin(GL_POINTS);
  iris_vertex4(x, y, z, 1.0f);
  iris_end();
  set_gpos(x, y, z);
}
IRIS_XYZ(pnt, pnt)

/* Rectangles. sbox and sboxf are rectangles too: softgl has no faster
 * path for rectangles that stay aligned with the screen. */

void rect(Coord x1, Coord y1, Coord x2, Coord y2) {
  iris_begin(GL_LINE_LOOP);
  iris_vertex2(x1, y1);
  iris_vertex2(x2, y1);
  iris_vertex2(x2, y2);
  iris_vertex2(x1, y2);
  iris_end();
}
IRIS_RECT(rect)

void rectf(Coord x1, Coord y1, Coord x2, Coord y2) {
  iris_begin(GL_QUADS);
  iris_vertex2(x1, y1);
  iris_vertex2(x2, y1);
  iris_vertex2(x2, y2);
  iris_vertex2(x1, y2);
  iris_end();
}
IRIS_RECT(rectf)

void sbox(Coord x1, Coord y1, Coord x2, Coord y2) { rect(x1, y1, x2, y2); }
IRIS_RECT(sbox)

void sboxf(Coord x1, Coord y1, Coord x2, Coord y2) { rectf(x1, y1, x2, y2); }
IRIS_RECT(sboxf)

/* Circles and arcs. */

/* Sends the points of an arc of radius r about x, y from angle a to
 * angle b (radians, b > a). */
static void arc_points(float x, float y, float r, double a, double b) {
  int n = (int)ceil((b - a) * CIRCLE_SEGMENTS / (2.0 * IRIS_PI)), i;
  if (n < 1) n = 1;
  for (i = 0; i <= n; i++) {
    double t = a + (b - a) * i / n;
    iris_vertex2(x + r * (float)cos(t), y + r * (float)sin(t));
  }
}

/* Gives the end angle of an arc in radians: the arc goes counterclockwise
 * from start to end, so an end before the start goes past 360 degrees. */
static void arc_range(Angle start, Angle end, double *a, double *b) {
  long e = end;
  while (e <= start) e += 3600;
  *a = start * IRIS_PI / 1800.0;
  *b = e * IRIS_PI / 1800.0;
}

void circ(Coord x, Coord y, Coord r) {
  iris_begin(GL_LINE_LOOP);
  arc_points(x, y, r, 0.0, 2.0 * IRIS_PI * (CIRCLE_SEGMENTS - 1) / CIRCLE_SEGMENTS);
  iris_end();
}
IRIS_CIRC(circ)

void circf(Coord x, Coord y, Coord r) {
  iris_begin(GL_POLYGON);
  arc_points(x, y, r, 0.0, 2.0 * IRIS_PI * (CIRCLE_SEGMENTS - 1) / CIRCLE_SEGMENTS);
  iris_end();
}
IRIS_CIRC(circf)

void arc(Coord x, Coord y, Coord r, Angle start, Angle end) {
  double a, b;
  arc_range(start, end, &a, &b);
  iris_begin(GL_LINE_STRIP);
  arc_points(x, y, r, a, b);
  iris_end();
}
IRIS_ARC(arc)

/* A filled arc is a pie slice from the center. */
void arcf(Coord x, Coord y, Coord r, Angle start, Angle end) {
  double a, b;
  arc_range(start, end, &a, &b);
  iris_begin(GL_TRIANGLE_FAN);
  iris_vertex2(x, y);
  arc_points(x, y, r, a, b);
  iris_end();
}
IRIS_ARC(arcf)

/* Polygons from arrays. */

/* Makes a polygon call for an array of points with dim coordinates of
 * type T, drawn as the OpenGL primitive prim. */
#define IRIS_POLY(name, T, dim, prim)                         \
  void name(long n, const T p[][dim]) {                       \
    long i;                                                   \
    iris_begin(prim);                                            \
    for (i = 0; i < n; i++)                                   \
      iris_vertex4((float)p[i][0], (float)p[i][1], dim == 3 ? (float)p[i][dim - 1] : 0.0f, 1.0f); \
    iris_end();                                                  \
  }
IRIS_POLY(poly, Coord, 3, GL_LINE_LOOP)
IRIS_POLY(polyi, Icoord, 3, GL_LINE_LOOP)
IRIS_POLY(polys, Scoord, 3, GL_LINE_LOOP)
IRIS_POLY(poly2, Coord, 2, GL_LINE_LOOP)
IRIS_POLY(poly2i, Icoord, 2, GL_LINE_LOOP)
IRIS_POLY(poly2s, Scoord, 2, GL_LINE_LOOP)
IRIS_POLY(polf, Coord, 3, GL_POLYGON)
IRIS_POLY(polfi, Icoord, 3, GL_POLYGON)
IRIS_POLY(polfs, Scoord, 3, GL_POLYGON)
IRIS_POLY(polf2, Coord, 2, GL_POLYGON)
IRIS_POLY(polf2i, Icoord, 2, GL_POLYGON)
IRIS_POLY(polf2s, Scoord, 2, GL_POLYGON)

/* Filled polygons from pmv, pdr and pclos. */

/* Adds a vertex to the polygon of pmv and pdr. */
static void poly_add(float x, float y, float z) {
  iris_window *w = iris_cur;
  if (!w) return;
  if (w->poly_count == w->poly_cap) {
    int cap = w->poly_cap ? w->poly_cap * 2 : 16;
    float *p = (float *)realloc(w->poly, (size_t)cap * 3 * sizeof(float));
    if (!p) return;
    w->poly = p;
    w->poly_cap = cap;
  }
  w->poly[w->poly_count * 3 + 0] = x;
  w->poly[w->poly_count * 3 + 1] = y;
  w->poly[w->poly_count * 3 + 2] = z;
  w->poly_count++;
}

/* Starts a polygon at x, y, z. */
void pmv(Coord x, Coord y, Coord z) {
  if (!iris_cur) return;
  iris_cur->poly_count = 0;
  poly_add(x, y, z);
}
IRIS_XYZ(pmv, pmv)

void pdr(Coord x, Coord y, Coord z) { poly_add(x, y, z); }
IRIS_XYZ(pdr, pdr)

/* Closes and fills the polygon. */
void pclos(void) {
  iris_window *w = iris_cur;
  int i;
  if (!w || w->poly_count == 0) return;
  iris_begin(GL_POLYGON);
  for (i = 0; i < w->poly_count; i++) iris_vertex4(w->poly[i * 3], w->poly[i * 3 + 1], w->poly[i * 3 + 2], 1.0f);
  iris_end();
  w->poly_count = 0;
}

/* Text. The character position is the OpenGL raster position. */

void cmov(Coord x, Coord y, Coord z) {
  IRIS_ITEM();
  glRasterPos3f(x, y, z);
}
IRIS_XYZ(cmov, cmov)

/* Draws str at the character position in the current color, and moves
 * the position to the end of the string. */
void charstr(const char *str) {
  GLfloat pos[4];
  GLboolean valid = GL_FALSE;
  IRIS_ITEM();
  glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
  if (!valid) return;
  /* glWindowPos takes the raster color from the current color, as
   * IRIS GL draws text in the current color and not in the color at
   * cmov. */
  glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
  glWindowPos3f(pos[0], pos[1], pos[2]);
  for (; *str; str++) {
    unsigned char c = (unsigned char)*str;
    if (c < IRIS_FONT_FIRST || c > IRIS_FONT_LAST) c = '?';
    glBitmap(IRIS_FONT_WIDTH, IRIS_FONT_HEIGHT, 0.0f, (float)IRIS_FONT_DESCENT, (float)IRIS_FONT_WIDTH, 0.0f,
             iris_font[c - IRIS_FONT_FIRST]);
  }
}

long strwidth(const char *str) { return (long)strlen(str) * IRIS_FONT_WIDTH; }
long getheight(void) { return IRIS_FONT_HEIGHT; }
long getdescender(void) { return IRIS_FONT_DESCENT; }

void getcpos(Screencoord *x, Screencoord *y) {
  GLfloat pos[4] = {0, 0, 0, 0};
  glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
  *x = (Screencoord)floor(pos[0]);
  *y = (Screencoord)floor(pos[1]);
}
