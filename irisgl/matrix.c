/* matrix.c - the IRIS GL matrices, the viewport and the screen mask.
 *
 * An IRIS GL Matrix has the same memory layout as an OpenGL matrix:
 * IRIS GL multiplies row vectors on the left, and OpenGL multiplies
 * column vectors on the right of the transposed matrix. So loadmatrix
 * and multmatrix are glLoadMatrixf and glMultMatrixf.
 *
 * In single matrix mode (MSINGLE) the OpenGL projection matrix stays
 * the identity, and the modelview stack is the single stack: ortho,
 * window and perspective replace its top matrix. In the other modes
 * they replace the projection matrix.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <string.h>

#include "irisgl_int.h"

#define IRIS_PI 3.14159265358979323846

/* Gives the OpenGL matrix mode of an IRIS GL matrix mode. */
static GLenum gl_mode(short mode) {
  switch (mode) {
  case MPROJECTION: return GL_PROJECTION;
  case MTEXTURE: return GL_TEXTURE;
  default: return GL_MODELVIEW;
  }
}

/* Selects the matrix that ortho, window and perspective replace and
 * sets it to the identity. Gives the OpenGL matrix mode to select after
 * the projection. */
static GLenum begin_projection(void) {
  GLenum back = gl_mode(iris_cur ? iris_cur->mmode : MSINGLE);
  if (iris_cur && iris_cur->mmode != MSINGLE) glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  iris_pick_matrix();
  return back;
}

void mmode(short mode) {
  GLfloat m[16];
  iris_window *w = iris_cur;
  if (!w || mode == w->mmode) return;
  if (w->mmode == MSINGLE) {
    /* The single matrix becomes the projection matrix, and the viewing
     * matrix starts as the identity. */
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(m);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
  } else if (mode == MSINGLE) {
    /* The single matrix is the viewing matrix after the projection. */
    glGetFloatv(GL_PROJECTION_MATRIX, m);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    {
      GLfloat v[16];
      glGetFloatv(GL_MODELVIEW_MATRIX, v);
      glLoadMatrixf(m);
      glMultMatrixf(v);
    }
  }
  w->mmode = mode;
  glMatrixMode(gl_mode(mode));
}

long getmmode(void) { return iris_cur ? iris_cur->mmode : MSINGLE; }

void ortho(Coord left, Coord right, Coord bottom, Coord top, Coord near_, Coord far_) {
  GLenum back;
  IRIS_ITEM();
  back = begin_projection();
  glOrtho(left, right, bottom, top, near_, far_);
  glMatrixMode(back);
}

void ortho2(Coord left, Coord right, Coord bottom, Coord top) {
  ortho(left, right, bottom, top, -1.0f, 1.0f);
}

void window(Coord left, Coord right, Coord bottom, Coord top, Coord near_, Coord far_) {
  GLenum back;
  IRIS_ITEM();
  back = begin_projection();
  glFrustum(left, right, bottom, top, near_, far_);
  glMatrixMode(back);
}

void perspective(Angle fovy, float aspect, Coord near_, Coord far_) {
  double t = near_ * tan((double)fovy / 10.0 * IRIS_PI / 360.0);
  window((Coord)(-t * aspect), (Coord)(t * aspect), (Coord)-t, (Coord)t, near_, far_);
}

/* Gives the OpenGL axis of an IRIS GL axis letter in x, y and z. Gives 0
 * for a letter that is not an axis. */
static int axis_vector(char axis, float *x, float *y, float *z) {
  *x = *y = *z = 0.0f;
  switch (axis) {
  case 'x': case 'X': *x = 1.0f; return 1;
  case 'y': case 'Y': *y = 1.0f; return 1;
  case 'z': case 'Z': *z = 1.0f; return 1;
  default: return 0;
  }
}

/* Turns the current matrix by a degrees about an axis, without an
 * object item: rot, rotate, polarview and lookat use it. */
static void turn(float a, char axis) {
  float x, y, z;
  if (axis_vector(axis, &x, &y, &z)) glRotatef(a, x, y, z);
}

void rot(float a, char axis) {
  IRIS_ITEM();
  turn(a, axis);
}

void rotate(Angle a, char axis) { rot((float)a / 10.0f, axis); }

void translate(Coord x, Coord y, Coord z) {
  IRIS_ITEM();
  glTranslatef(x, y, z);
}

void scale(float x, float y, float z) {
  IRIS_ITEM();
  glScalef(x, y, z);
}

/* The viewer is at distance dist from the origin, at azimuth azim in the
 * x-y plane from the y axis, and at incidence inc from the z axis. */
void polarview(Coord dist, Angle azim, Angle inc, Angle twist) {
  IRIS_ITEM();
  glTranslatef(0.0f, 0.0f, -dist);
  turn(-twist / 10.0f, 'z');
  turn(-inc / 10.0f, 'x');
  turn(-azim / 10.0f, 'z');
}

/* The viewer is at vx, vy, vz and looks at px, py, pz, with y up. When
 * the viewer looks along the y axis, z is the up direction on the
 * screen. */
void lookat(Coord vx, Coord vy, Coord vz, Coord px, Coord py, Coord pz, Angle twist) {
  double f[3] = {px - vx, py - vy, pz - vz}, up[3] = {0.0, 1.0, 0.0}, s[3], u[3], len;
  GLfloat m[16];
  int i;
  IRIS_ITEM();
  len = sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  if (len == 0.0) return;
  for (i = 0; i < 3; i++) f[i] /= len;
  if (fabs(f[0]) < 1e-6 && fabs(f[2]) < 1e-6) {
    up[1] = 0.0;
    up[2] = f[1] < 0.0 ? -1.0 : 1.0;
  }
  /* s = f x up, u = s x f */
  s[0] = f[1] * up[2] - f[2] * up[1];
  s[1] = f[2] * up[0] - f[0] * up[2];
  s[2] = f[0] * up[1] - f[1] * up[0];
  len = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
  for (i = 0; i < 3; i++) s[i] /= len;
  u[0] = s[1] * f[2] - s[2] * f[1];
  u[1] = s[2] * f[0] - s[0] * f[2];
  u[2] = s[0] * f[1] - s[1] * f[0];
  memset(m, 0, sizeof m);
  for (i = 0; i < 3; i++) {
    m[i * 4 + 0] = (GLfloat)s[i];
    m[i * 4 + 1] = (GLfloat)u[i];
    m[i * 4 + 2] = (GLfloat)-f[i];
  }
  m[15] = 1.0f;
  turn(-twist / 10.0f, 'z');
  glMultMatrixf(m);
  glTranslatef(-vx, -vy, -vz);
}

void pushmatrix(void) {
  IRIS_ITEM();
  glPushMatrix();
}

void popmatrix(void) {
  IRIS_ITEM();
  glPopMatrix();
}

void loadmatrix(const Matrix m) {
  IRIS_ITEM();
  glLoadMatrixf(&m[0][0]);
}

void multmatrix(const Matrix m) {
  IRIS_ITEM();
  glMultMatrixf(&m[0][0]);
}

void getmatrix(Matrix m) {
  short mode = iris_cur ? iris_cur->mmode : MSINGLE;
  GLenum q = mode == MPROJECTION ? GL_PROJECTION_MATRIX : mode == MTEXTURE ? GL_TEXTURE_MATRIX : GL_MODELVIEW_MATRIX;
  glGetFloatv(q, &m[0][0]);
}

/* The viewport and the screen mask. */

void iris_apply_mask(iris_window *w) {
  glScissor(w->mask[0], w->mask[2], w->mask[1] - w->mask[0] + 1, w->mask[3] - w->mask[2] + 1);
}

/* viewport also sets the screen mask to the same rectangle. */
void viewport(Screencoord left, Screencoord right, Screencoord bottom, Screencoord top) {
  iris_window *w = iris_cur;
  IRIS_ITEM();
  if (!w) return;
  w->vp[0] = w->mask[0] = left;
  w->vp[1] = w->mask[1] = right;
  w->vp[2] = w->mask[2] = bottom;
  w->vp[3] = w->mask[3] = top;
  glViewport(left, bottom, right - left + 1, top - bottom + 1);
  iris_apply_mask(w);
}

void getviewport(Screencoord *left, Screencoord *right, Screencoord *bottom, Screencoord *top) {
  static const Screencoord none[4] = {0, 0, 0, 0};
  const Screencoord *v = iris_cur ? iris_cur->vp : none;
  *left = v[0];
  *right = v[1];
  *bottom = v[2];
  *top = v[3];
}

/* The stack keeps the viewport and the screen mask. */
void pushviewport(void) {
  iris_window *w = iris_cur;
  if (!w || w->vpdepth >= VPSTACKDEPTH) return;
  memcpy(w->vpstack[w->vpdepth], w->vp, sizeof w->vp);
  memcpy(w->vpstack[w->vpdepth] + 4, w->mask, sizeof w->mask);
  w->vpdepth++;
}

void popviewport(void) {
  iris_window *w = iris_cur;
  const Screencoord *v;
  if (!w || w->vpdepth == 0) return;
  w->vpdepth--;
  v = w->vpstack[w->vpdepth];
  viewport(v[0], v[1], v[2], v[3]);
  scrmask(v[4], v[5], v[6], v[7]);
}

void scrmask(Screencoord left, Screencoord right, Screencoord bottom, Screencoord top) {
  iris_window *w = iris_cur;
  IRIS_ITEM();
  if (!w) return;
  w->mask[0] = left;
  w->mask[1] = right;
  w->mask[2] = bottom;
  w->mask[3] = top;
  iris_apply_mask(w);
}

void getscrmask(Screencoord *left, Screencoord *right, Screencoord *bottom, Screencoord *top) {
  static const Screencoord none[4] = {0, 0, 0, 0};
  const Screencoord *m = iris_cur ? iris_cur->mask : none;
  *left = m[0];
  *right = m[1];
  *bottom = m[2];
  *top = m[3];
}
