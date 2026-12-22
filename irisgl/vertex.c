/* vertex.c - the IRIS GL primitives from vertices: bgnpoint to
 * endqstrip, and the v, n and t calls.
 *
 * Most primitives are the OpenGL primitive of the same shape. A
 * triangle mesh (bgntmesh) is a GL_TRIANGLE_STRIP until its first
 * swaptmesh. swaptmesh changes which kept vertex the next vertex
 * replaces, which a strip cannot do: from there, softgl sends each
 * triangle as GL_TRIANGLES from the two kept vertices and their
 * attributes. A strip sends a third of the vertices of GL_TRIANGLES.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <string.h>

#include "irisgl_int.h"

/* Sends a kept mesh vertex with its attributes. */
static void send_mesh_vertex(const iris_vertex *v) {
  glColor4fv(v->color);
  glNormal3fv(v->normal);
  glTexCoord4fv(v->tex);
  if (iris_cur->depthcue) glFogCoordf(v->fog);
  glVertex4fv(v->pos);
}

void iris_vertex4(float x, float y, float z, float w) {
  iris_window *win = iris_cur;
  iris_vertex v;
  float fog = win && win->depthcue ? iris_depthcue_vertex(win, x, y, z, w) : 0.0f;
  if (!win || !win->in_tmesh) {
    glVertex4f(x, y, z, w);
    return;
  }
  v.pos[0] = x;
  v.pos[1] = y;
  v.pos[2] = z;
  v.pos[3] = w;
  memcpy(v.color, win->color, sizeof v.color);
  memcpy(v.normal, win->normal, sizeof v.normal);
  memcpy(v.tex, win->tex, sizeof v.tex);
  v.fog = fog;
  if (win->mesh_count < 2) {
    if (win->mesh_strip) glVertex4f(x, y, z, w);
    win->mesh[win->mesh_count++] = v;
    return;
  }
  if (win->mesh_strip) {
    glVertex4f(x, y, z, w);
  } else {
    /* A triangle of the two kept vertices and v. Every second triangle
     * has the kept vertices in the other order, as in a triangle strip,
     * so that all triangles have the same winding. */
    if (win->mesh_odd) {
      send_mesh_vertex(&win->mesh[1]);
      send_mesh_vertex(&win->mesh[0]);
    } else {
      send_mesh_vertex(&win->mesh[0]);
      send_mesh_vertex(&win->mesh[1]);
    }
    send_mesh_vertex(&v);
  }
  /* v replaces the older kept vertex. */
  win->mesh[0] = win->mesh[1];
  win->mesh[1] = v;
  win->mesh_odd = !win->mesh_odd;
}

/* Exchanges the kept vertices: the next vertex then replaces the newer
 * one. The winding parity changes too, so that a fan made with
 * swaptmesh keeps one winding. */
void swaptmesh(void) {
  iris_vertex t;
  if (!iris_cur || !iris_cur->in_tmesh || iris_cur->mesh_count < 2) return;
  if (iris_cur->mesh_strip) {
    /* The strip ends here: the next triangles are separate. */
    glEnd();
    glBegin(GL_TRIANGLES);
    iris_cur->mesh_strip = 0;
  }
  t = iris_cur->mesh[0];
  iris_cur->mesh[0] = iris_cur->mesh[1];
  iris_cur->mesh[1] = t;
  iris_cur->mesh_odd = !iris_cur->mesh_odd;
}

void iris_begin(GLenum prim) {
  IRIS_ITEM();
  if (iris_cur) {
    iris_cur->in_prim = 1;
    if (iris_cur->depthcue) iris_depthcue_matrix(iris_cur);
  }
  glBegin(prim);
}

void iris_end(void) {
  glEnd();
  if (iris_cur) iris_cur->in_prim = 0;
}

void bgntmesh(void) {
  if (!iris_cur) return;
  iris_begin(GL_TRIANGLE_STRIP);
  iris_cur->in_tmesh = 1;
  iris_cur->mesh_count = 0;
  iris_cur->mesh_odd = 0;
  iris_cur->mesh_strip = 1;
}

void endtmesh(void) {
  if (!iris_cur || !iris_cur->in_tmesh) return;
  iris_end();
  iris_cur->in_tmesh = 0;
  /* The kept vertices of GL_TRIANGLES changed the OpenGL attributes:
   * give back the current ones. */
  if (iris_cur->mesh_strip) return;
  glColor4fv(iris_cur->color);
  glNormal3fv(iris_cur->normal);
  glTexCoord4fv(iris_cur->tex);
}

/* The other primitives are the OpenGL primitive of the same shape. */
void bgnpoint(void) { iris_begin(GL_POINTS); }
void endpoint(void) { iris_end(); }
void bgnline(void) { iris_begin(GL_LINE_STRIP); }
void endline(void) { iris_end(); }
void bgnclosedline(void) { iris_begin(GL_LINE_LOOP); }
void endclosedline(void) { iris_end(); }
void bgnpolygon(void) { iris_begin(GL_POLYGON); }
void endpolygon(void) { iris_end(); }
void bgnqstrip(void) { iris_begin(GL_QUAD_STRIP); }
void endqstrip(void) { iris_end(); }

/* The v calls: 2, 3 or 4 coordinates of each type. */
#define IRIS_V(sfx, T)                                                                                  \
  void v2##sfx(const T v[2]) { iris_vertex4((float)v[0], (float)v[1], 0.0f, 1.0f); }                   \
  void v3##sfx(const T v[3]) { iris_vertex4((float)v[0], (float)v[1], (float)v[2], 1.0f); }             \
  void v4##sfx(const T v[4]) { iris_vertex4((float)v[0], (float)v[1], (float)v[2], (float)v[3]); }
IRIS_V(s, short)
IRIS_V(i, long)
IRIS_V(f, float)
IRIS_V(d, double)

/* Sets the current texture coordinates. */
static void set_tex(float s, float t, float r, float q) {
  IRIS_ITEM();
  if (iris_cur) {
    iris_cur->tex[0] = s;
    iris_cur->tex[1] = t;
    iris_cur->tex[2] = r;
    iris_cur->tex[3] = q;
  }
  glTexCoord4f(s, t, r, q);
}

/* The t calls: 2, 3 or 4 texture coordinates of each type. */
#define IRIS_T(sfx, T)                                                                         \
  void t2##sfx(const T t[2]) { set_tex((float)t[0], (float)t[1], 0.0f, 1.0f); }               \
  void t3##sfx(const T t[3]) { set_tex((float)t[0], (float)t[1], (float)t[2], 1.0f); }         \
  void t4##sfx(const T t[4]) { set_tex((float)t[0], (float)t[1], (float)t[2], (float)t[3]); }
IRIS_T(s, short)
IRIS_T(i, long)
IRIS_T(f, float)
IRIS_T(d, double)

void n3f(const float n[3]) {
  IRIS_ITEM();
  if (iris_cur) memcpy(iris_cur->normal, n, sizeof iris_cur->normal);
  glNormal3fv(n);
}
