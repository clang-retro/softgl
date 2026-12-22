/* curves.c - the IRIS GL cubic curves and patches: defbasis, crv, crvn,
 * rcrv, rcrvn and patch, rpatch.
 *
 * A point of a curve is T B G, with T = [t^3 t^2 t 1], B the basis
 * matrix of defbasis, and G the 4 control points. softgl draws each
 * curve as a line strip of curveprecision segments. A patch is a mesh
 * of patchcurves curves in each direction, each of patchprecision
 * segments, as IRIS GL draws it: lines, not a surface.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "irisgl_int.h"

typedef struct iris_basis {
  int defined;
  Matrix m;
} iris_basis;

static iris_table bases;
static long curve_basis, patch_ubasis, patch_vbasis;
static short curve_segments = 10;
static long patch_usegments = 10, patch_vsegments = 10;
static long patch_ucurves = 5, patch_vcurves = 5;

void defbasis(long id, const Matrix mat) {
  iris_basis *b = (iris_basis *)iris_table_get(&bases, (int)id, sizeof(iris_basis));
  int r, c;
  if (!b) return;
  b->defined = 1;
  for (r = 0; r < 4; r++)
    for (c = 0; c < 4; c++) b->m[r][c] = mat[r][c];
}

/* Gives the basis matrix of id, or NULL. */
static const iris_basis *basis(long id) {
  const iris_basis *b = (const iris_basis *)iris_table_find(&bases, (int)id);
  return b && b->defined ? b : NULL;
}

void curvebasis(short id) { curve_basis = id; }
void curveprecision(short nsegments) { curve_segments = nsegments > 0 ? nsegments : 1; }
void patchbasis(long uid, long vid) {
  patch_ubasis = uid;
  patch_vbasis = vid;
}
void patchprecision(long usegments, long vsegments) {
  patch_usegments = usegments > 0 ? usegments : 1;
  patch_vsegments = vsegments > 0 ? vsegments : 1;
}
void patchcurves(long ucurves, long vcurves) {
  patch_ucurves = ucurves > 1 ? ucurves : 2;
  patch_vcurves = vcurves > 1 ? vcurves : 2;
}

/* Gives the 4 weights of T B at t: the weight of each control point. */
static void weights(const Matrix b, double t, double w[4]) {
  double tv[4] = {t * t * t, t * t, t, 1.0};
  int r, c;
  for (c = 0; c < 4; c++) {
    w[c] = 0.0;
    for (r = 0; r < 4; r++) w[c] += tv[r] * b[r][c];
  }
}

/* Draws one curve from 4 control points of dim (3 or 4) coordinates.
 * With 4 coordinates the curve is rational: w divides x, y and z. */
static void curve(const float *g, int dim) {
  const iris_basis *b = basis(curve_basis);
  int i, k, j;
  if (!b) return;
  iris_begin(GL_LINE_STRIP);
  for (i = 0; i <= curve_segments; i++) {
    double w[4], p[4] = {0, 0, 0, 1};
    weights(b->m, (double)i / curve_segments, w);
    if (dim == 4) p[3] = 0.0;
    for (k = 0; k < dim; k++)
      for (j = 0, p[k] = 0.0; j < 4; j++) p[k] += w[j] * g[j * dim + k];
    iris_vertex4((float)p[0], (float)p[1], (float)p[2], (float)p[3]);
  }
  iris_end();
}

void crv(const Coord geom[4][3]) { curve(&geom[0][0], 3); }
void rcrv(const Coord geom[4][4]) { curve(&geom[0][0], 4); }

/* A series of curves: each 4 consecutive points make one curve. */
void crvn(long n, const Coord geom[][3]) {
  long i;
  for (i = 0; i + 4 <= n; i++) curve(&geom[i][0], 3);
}

void rcrvn(long n, const Coord geom[][4]) {
  long i;
  for (i = 0; i + 4 <= n; i++) curve(&geom[i][0], 4);
}

/* Gives a point of a patch at u, v from the weights of each direction. */
static void patch_point(const double wu[4], const double wv[4], const Matrix *g, int dim, float out[4]) {
  int k, i, j;
  out[3] = 1.0f;
  for (k = 0; k < dim; k++) {
    double s = 0.0;
    for (i = 0; i < 4; i++)
      for (j = 0; j < 4; j++) s += wu[i] * g[k][i][j] * wv[j];
    out[k] = (float)s;
  }
}

/* Draws the curves of a patch. g holds the x, y, z (and w) control
 * point matrices. */
static void draw_patch(const Matrix *g, int dim) {
  const iris_basis *bu = basis(patch_ubasis), *bv = basis(patch_vbasis);
  long c, s;
  if (!bu || !bv) return;
  /* The curves of constant u, then of constant v. */
  for (c = 0; c < patch_ucurves; c++) {
    double wu[4];
    weights(bu->m, (double)c / (patch_ucurves - 1), wu);
    iris_begin(GL_LINE_STRIP);
    for (s = 0; s <= patch_vsegments; s++) {
      double wv[4];
      float p[4];
      weights(bv->m, (double)s / patch_vsegments, wv);
      patch_point(wu, wv, g, dim, p);
      iris_vertex4(p[0], p[1], p[2], p[3]);
    }
    iris_end();
  }
  for (c = 0; c < patch_vcurves; c++) {
    double wv[4];
    weights(bv->m, (double)c / (patch_vcurves - 1), wv);
    iris_begin(GL_LINE_STRIP);
    for (s = 0; s <= patch_usegments; s++) {
      double wu[4];
      float p[4];
      weights(bu->m, (double)s / patch_usegments, wu);
      patch_point(wu, wv, g, dim, p);
      iris_vertex4(p[0], p[1], p[2], p[3]);
    }
    iris_end();
  }
}

void patch(const Matrix geomx, const Matrix geomy, const Matrix geomz) {
  Matrix g[3];
  int i, j;
  for (i = 0; i < 4; i++)
    for (j = 0; j < 4; j++) {
      g[0][i][j] = geomx[i][j];
      g[1][i][j] = geomy[i][j];
      g[2][i][j] = geomz[i][j];
    }
  draw_patch((const Matrix *)g, 3);
}

void rpatch(const Matrix geomx, const Matrix geomy, const Matrix geomz, const Matrix geomw) {
  Matrix g[4];
  int i, j;
  for (i = 0; i < 4; i++)
    for (j = 0; j < 4; j++) {
      g[0][i][j] = geomx[i][j];
      g[1][i][j] = geomy[i][j];
      g[2][i][j] = geomz[i][j];
      g[3][i][j] = geomw[i][j];
    }
  draw_patch((const Matrix *)g, 4);
}
