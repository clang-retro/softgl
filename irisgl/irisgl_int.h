/* irisgl_int.h - the internal state of the IRIS GL calls of softgl.
 *
 * Each IRIS GL window has an OpenGL context of the window system and an
 * iris_window with the IRIS GL state that OpenGL does not keep: the
 * color mode, the current color, the matrix mode, the viewport stack,
 * the bound lighting definitions and the triangle mesh. The color map,
 * the lighting definitions, the line styles, the patterns and the event
 * queue are global, as on an IRIS workstation.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_INT_H
#define IRISGL_INT_H

#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>

/* The IRIS GL headers by their path: on a file system that ignores case,
 * <gl/gl.h> can find <GL/gl.h>. */
#include "../include/irisgl/gl/gl.h"
#include "../include/irisgl/gl/device.h"
#include "../include/irisgl/irisgl_winsys.h"

/* The most windows at the same time. */
#define IRIS_MAX_WINDOWS 32

/* The entries of the color map (12 bits of color index). */
#define IRIS_COLORMAP_SIZE 4096

/* The device numbers that the event queue knows: 0 to IRIS_MAX_DEVICE - 1. */
#define IRIS_MAX_DEVICE 1024

/* A vertex of a triangle mesh with its attributes. */
typedef struct iris_vertex {
  float pos[4];
  float color[4];
  float normal[3];
  float tex[4];
} iris_vertex;

/* A growable array of the definitions of one kind (materials, lights,
 * texture objects). Index 0 is not used. */
typedef struct iris_table {
  void *items;
  int count;          /* the number of items, including index 0 */
  int item_size;      /* the size of one item in bytes */
} iris_table;

/* The IRIS GL state of one window. */
typedef struct iris_window {
  void *ws;                     /* the window of the window system */
  irisgl_wincfg cfg;            /* the active buffer configuration */
  int rgb;                      /* 1: RGB mode, 0: color map mode */
  int want_rgb, want_dbl;       /* the modes for the next gconfig */
  int want_zbits;

  float color[4];               /* the current color, 0 to 1 */
  float normal[3];              /* the current normal */
  float tex[4];                 /* the current texture coordinates */
  Colorindex index;             /* the current color index */
  long shade;                   /* FLAT or GOURAUD */
  long zfunc;                   /* the ZF_ value of zfunction */
  long znear, zfar;             /* the lsetdepth range */

  short mmode;                  /* MSINGLE, MPROJECTION, MVIEWING, MTEXTURE */
  Screencoord vp[4];            /* the viewport: left, right, bottom, top */
  Screencoord vpstack[VPSTACKDEPTH][8]; /* the viewport, then the screen mask */
  int vpdepth;
  Screencoord mask[4];          /* the screen mask */

  float gpos[3];                /* the current graphics position (move, draw) */
  float *poly;                  /* the vertices of pmv and pdr: x, y, z each */
  int poly_count, poly_cap;

  int in_tmesh;                 /* 1: between bgntmesh and endtmesh */
  iris_vertex mesh[2];          /* the two kept vertices of the mesh */
  int mesh_count;               /* the vertices since bgntmesh (at most 2 kept) */
  int mesh_odd;                 /* 1: the next triangle has the other winding */
  int mesh_strip;               /* 1: no swaptmesh yet, the mesh is a GL_TRIANGLE_STRIP */

  short material, backmaterial, lmodel; /* the bound definitions, 0 for none */
  short light[MAXLIGHTS];
  long lmc;                     /* the lmcolor mode */
  unsigned short linestyle;     /* the bound line style */
  long lsrepeat;
  short pattern;                /* the bound pattern */

  iris_table textures;          /* texdef2d index -> GLuint texture object */
  long texture, tev;            /* the bound texture and environment, 0 for none */
  Object open_obj;              /* the object between makeobj and closeobj */
} iris_window;

/* The current window, or NULL. */
extern iris_window *iris_cur;

/* The global color map: r, g, b of each index, 0 to 255. */
extern unsigned char iris_colormap[IRIS_COLORMAP_SIZE][3];

/* Gives the window of a window number, or NULL. */
iris_window *iris_window_of(long gid);

/* Gives the window number of a window of the window system, or 0. */
long iris_gid_of(void *ws);

/* Gives the window system of the program. */
const irisgl_winsys *iris_winsys(void);

/* Gives item index of a table, and makes the table larger when needed.
 * New items are all zero bytes. Gives NULL for an index under 1 or when
 * there is not sufficient memory. */
void *iris_table_get(iris_table *t, int index, int item_size);

/* Gives item index of a table, or NULL when the table does not have it. */
void *iris_table_find(const iris_table *t, int index);

/* Frees the items of a table. */
void iris_table_free(iris_table *t);

/* Sets the default IRIS GL state in the current context of w (at
 * winopen and after gconfig). */
void iris_reset_state(iris_window *w);

/* Gives the current color to OpenGL (after color, cpack and the other
 * color calls). */
void iris_apply_color(iris_window *w);

/* Sets the OpenGL scissor rectangle to the screen mask of w. */
void iris_apply_mask(iris_window *w);

/* Gives the bound lighting definitions to OpenGL again (after lmdef of
 * a bound definition and after gconfig). */
void iris_apply_lighting(iris_window *w);

/* Gives a depth value of lsetdepth or czclear as 0 to 1. */
double iris_depth01(long z);

/* Sends one vertex to OpenGL or to the triangle mesh. */
void iris_vertex4(float x, float y, float z, float w);

/* Packs r, g, b and a (0 to 255) as an IRIS GL color: 0xAABBGGRR. */
#define IRIS_PACK(r, g, b, a) \
  ((unsigned long)(r) | ((unsigned long)(g) << 8) | ((unsigned long)(b) << 16) | ((unsigned long)(a) << 24))

#endif /* IRISGL_INT_H */
