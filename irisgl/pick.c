/* pick.c - the IRIS GL picking and selection: pick, gselect and the
 * name stack, on the OpenGL selection mode.
 *
 * pick limits the next projection (ortho, window or perspective) to a
 * small region about the cursor. gselect does not change the
 * projection: a hit is a primitive in the viewing volume. Each hit in
 * the buffer is the number of names, then the names, as IRIS GL gives
 * it. OpenGL also gives the depth of each hit: softgl removes it.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include "irisgl_int.h"

static GLuint *select_buf;
static long select_size;       /* the size of the buffer of the program, in shorts */
static int picking;            /* 1: pick, 0: gselect or none */
static short pick_dx = 10, pick_dy = 10;

/* Starts the OpenGL selection mode with space for numnam names. */
static void start_select(long numnam, int is_pick) {
  /* Each hit needs two more values in OpenGL (the depths). */
  GLsizei n = (GLsizei)(numnam * 3 + 16);
  free(select_buf);
  select_buf = (GLuint *)malloc((size_t)n * sizeof(GLuint));
  if (!select_buf) return;
  select_size = numnam;
  picking = is_pick;
  glSelectBuffer(n, select_buf);
  glRenderMode(GL_SELECT);
  glInitNames();
}

/* Ends the selection mode and copies the hits to buffer in the IRIS GL
 * form. Gives the number of hits, or a negative number when buffer was
 * too small. */
static long end_select(short buffer[], long numnam) {
  GLint hits = glRenderMode(GL_RENDER);
  long out = 0, i, h;
  const GLuint *p = select_buf;
  int overflow = hits < 0;
  picking = 0;
  if (!select_buf) return 0;
  if (overflow) hits = -hits;
  for (h = 0; h < hits; h++) {
    GLuint n = p[0];
    if (out + 1 + (long)n > numnam) {
      overflow = 1;
      break;
    }
    buffer[out++] = (short)n;
    for (i = 0; i < (long)n; i++) buffer[out++] = (short)p[3 + i];
    p += 3 + n;
  }
  free(select_buf);
  select_buf = NULL;
  return overflow ? -h : h;
}

void pick(short buffer[], long numnam) {
  (void)buffer;
  start_select(numnam, 1);
}

long endpick(short buffer[]) { return end_select(buffer, select_size); }

void gselect(short buffer[], long numnam) {
  (void)buffer;
  start_select(numnam, 0);
}

long endselect(short buffer[]) { return endpick(buffer); }

void picksize(short deltax, short deltay) {
  pick_dx = deltax;
  pick_dy = deltay;
}

/* Multiplies the matrix of the projection by the pick region, while
 * pick is on: the region of picksize about the cursor fills the
 * viewport. */
void iris_pick_matrix(void) {
  long ox, oy;
  float cx, cy, vx, vy, vw, vh;
  Screencoord l, r, b, t;
  if (!picking || !iris_cur) return;
  getorigin(&ox, &oy);
  getviewport(&l, &r, &b, &t);
  cx = (float)(getvaluator(MOUSEX) - ox);
  cy = (float)(getvaluator(MOUSEY) - oy);
  vx = l;
  vy = b;
  vw = (float)(r - l + 1);
  vh = (float)(t - b + 1);
  glTranslatef((vw - 2.0f * (cx - vx)) / pick_dx, (vh - 2.0f * (cy - vy)) / pick_dy, 0.0f);
  glScalef(vw / pick_dx, vh / pick_dy, 1.0f);
}

/* The name stack. */

void initnames(void) {
  IRIS_ITEM();
  glInitNames();
}

void pushname(short name) {
  IRIS_ITEM();
  glPushName((GLuint)(unsigned short)name);
}

void popname(void) {
  IRIS_ITEM();
  glPopName();
}

/* loadname on an empty stack puts the name on it. */
void loadname(short name) {
  GLint depth = 0;
  IRIS_ITEM();
  glGetIntegerv(GL_NAME_STACK_DEPTH, &depth);
  if (depth == 0)
    glPushName((GLuint)(unsigned short)name);
  else
    glLoadName((GLuint)(unsigned short)name);
}
