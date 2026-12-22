/* nurbs.c - the IRIS GL NURBS curves, surfaces and trims, on the NURBS
 * of GLU.
 *
 * IRIS GL gives the knots and control points as doubles, with the
 * distances between control points in bytes. GLU takes floats, with the
 * distances in floats. Each call copies its data as floats, and the end
 * call frees the copies. A surface has automatic normals, as in IRIS
 * GL.
 *
 * The NURBS of GLU are in C++: a program that uses these calls links
 * with the C++ compiler, and the build must have NURBS=1.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include <GL/glu.h>

#include "irisgl_int.h"

static GLUnurbs *nurb;
static GLboolean had_autonormal;
static int depth;           /* 1: in a surface or a curve; 2: also in a trim */

/* The float copies of the current surface or curve. */
#define MAX_COPIES 64
static float *copies[MAX_COPIES];
static int ncopies;

/* Gives the renderer, and makes it the first time. */
static GLUnurbs *renderer(void) {
  if (!nurb) nurb = gluNewNurbsRenderer();
  return nurb;
}

/* Gives a new array of n floats that the end call frees, or NULL. */
static float *copy_array(size_t n) {
  float *p;
  if (ncopies == MAX_COPIES || !(p = (float *)malloc(n * sizeof(float)))) return NULL;
  copies[ncopies++] = p;
  return p;
}

static void free_copies(void) {
  while (ncopies) free(copies[--ncopies]);
}

/* Gives the coordinates of a type and its GLU type. Gives 0 for a type
 * that softgl does not know. */
static int type_info(long type, GLenum *glu_type) {
  switch (type) {
  case N_V3D: *glu_type = GL_MAP2_VERTEX_3; return 3;
  case N_V3DR: *glu_type = GL_MAP2_VERTEX_4; return 4;
  case N_C4D: *glu_type = GL_MAP2_COLOR_4; return 4;
  case N_T2D: *glu_type = GL_MAP2_TEXTURE_COORD_2; return 2;
  case N_T2DR: *glu_type = GL_MAP2_TEXTURE_COORD_3; return 3;
  case N_P2D: *glu_type = GLU_MAP1_TRIM_2; return 2;
  case N_P2DR: *glu_type = GLU_MAP1_TRIM_3; return 3;
  default: return 0;
  }
}

/* Changes a surface type (GL_MAP2_...) to the curve type (GL_MAP1_...). */
static GLenum curve_type(GLenum t) {
  switch (t) {
  case GL_MAP2_VERTEX_3: return GL_MAP1_VERTEX_3;
  case GL_MAP2_VERTEX_4: return GL_MAP1_VERTEX_4;
  case GL_MAP2_COLOR_4: return GL_MAP1_COLOR_4;
  case GL_MAP2_TEXTURE_COORD_2: return GL_MAP1_TEXTURE_COORD_2;
  case GL_MAP2_TEXTURE_COORD_3: return GL_MAP1_TEXTURE_COORD_3;
  default: return t;
  }
}

/* Copies n doubles to floats. */
static float *copy_knots(long n, const double *k) {
  float *f = copy_array((size_t)n);
  long i;
  if (f)
    for (i = 0; i < n; i++) f[i] = (float)k[i];
  return f;
}

/* Starts a surface or a curve. The primitive stays one object item. */
static void begin_nurbs(void) {
  IRIS_ITEM();
  if (iris_cur) iris_cur->in_prim = 1;
  depth = 1;
}

/* Ends a surface or a curve. */
static void end_nurbs(void) {
  free_copies();
  depth = 0;
  if (iris_cur) iris_cur->in_prim = 0;
}

void bgnsurface(void) {
  begin_nurbs();
  had_autonormal = glIsEnabled(GL_AUTO_NORMAL);
  glEnable(GL_AUTO_NORMAL);
  gluBeginSurface(renderer());
}

void endsurface(void) {
  gluEndSurface(renderer());
  if (!had_autonormal) glDisable(GL_AUTO_NORMAL);
  end_nurbs();
}

void bgncurve(void) {
  if (depth == 2) {
    /* A trim curve. */
    return;
  }
  begin_nurbs();
  gluBeginCurve(renderer());
}

void endcurve(void) {
  if (depth == 2) return;
  gluEndCurve(renderer());
  end_nurbs();
}

void bgntrim(void) {
  depth = 2;
  gluBeginTrim(renderer());
}

void endtrim(void) {
  gluEndTrim(renderer());
  depth = 1;
}

void nurbssurface(long scount, const double sknot[], long tcount, const double tknot[], long s_offset,
                  long t_offset, const double *ctlarray, long sorder, long torder, long type) {
  GLenum gt;
  int n = type_info(type, &gt), k;
  long ns = scount - sorder, nt = tcount - torder, s, t;
  float *sk, *tk, *ctl;
  if (!n || ns < 1 || nt < 1) return;
  sk = copy_knots(scount, sknot);
  tk = copy_knots(tcount, tknot);
  ctl = copy_array((size_t)(ns * nt * n));
  if (!sk || !tk || !ctl) return;
  /* The control points, t fastest, n floats each. */
  for (s = 0; s < ns; s++)
    for (t = 0; t < nt; t++) {
      const double *src = (const double *)((const char *)ctlarray + s * s_offset + t * t_offset);
      for (k = 0; k < n; k++) ctl[(s * nt + t) * n + k] = (float)src[k];
    }
  gluNurbsSurface(renderer(), (GLint)scount, sk, (GLint)tcount, tk, (GLint)(nt * n), n, ctl, (GLint)sorder,
                  (GLint)torder, gt);
}

void nurbscurve(long knot_count, const double *knot_list, long offset, const double *ctlarray, long order,
                long type) {
  GLenum gt;
  int n = type_info(type, &gt), k;
  long np = knot_count - order, i;
  float *kn, *ctl;
  if (!n || np < 1) return;
  kn = copy_knots(knot_count, knot_list);
  ctl = copy_array((size_t)(np * n));
  if (!kn || !ctl) return;
  for (i = 0; i < np; i++) {
    const double *src = (const double *)((const char *)ctlarray + i * offset);
    for (k = 0; k < n; k++) ctl[i * n + k] = (float)src[k];
  }
  gluNurbsCurve(renderer(), (GLint)knot_count, kn, n, ctl, (GLint)order, curve_type(gt));
}

void pwlcurve(long n, const double *data_array, long byte_size, long type) {
  GLenum gt;
  int c = type_info(type, &gt), k;
  long i;
  float *pts;
  if (!c || n < 1 || !(pts = copy_array((size_t)(n * c)))) return;
  for (i = 0; i < n; i++) {
    const double *src = (const double *)((const char *)data_array + i * byte_size);
    for (k = 0; k < c; k++) pts[i * c + k] = (float)src[k];
  }
  gluPwlCurve(renderer(), (GLint)n, pts, c, gt);
}

/* The properties: N_PIXEL_TOLERANCE, N_DISPLAY, N_CULLING, N_S_STEPS and
 * N_T_STEPS. N_ERRORCHECKING has no effect. */
static float props[16] = {0, 50.0f, 0.0f, N_FILL, 0, 0, 100, 100};

void setnurbsproperty(long property, float value) {
  GLUnurbs *r = renderer();
  if (property < 1 || property > 8) return;
  props[property] = value;
  switch (property) {
  case N_PIXEL_TOLERANCE:
    gluNurbsProperty(r, GLU_SAMPLING_METHOD, GLU_PATH_LENGTH);
    gluNurbsProperty(r, GLU_SAMPLING_TOLERANCE, value);
    break;
  case N_CULLING: gluNurbsProperty(r, GLU_CULLING, value != 0.0f ? GL_TRUE : GL_FALSE); break;
  case N_DISPLAY:
    gluNurbsProperty(r, GLU_DISPLAY_MODE,
                     value == N_OUTLINE_POLY ? GLU_OUTLINE_POLYGON
                     : value == N_OUTLINE_PATCH ? GLU_OUTLINE_PATCH : GLU_FILL);
    break;
  case N_S_STEPS:
  case N_T_STEPS:
    gluNurbsProperty(r, GLU_SAMPLING_METHOD, GLU_DOMAIN_DISTANCE);
    gluNurbsProperty(r, property == N_S_STEPS ? GLU_U_STEP : GLU_V_STEP, value);
    break;
  }
}

void getnurbsproperty(long property, float *value) {
  *value = property >= 1 && property <= 8 ? props[property] : 0.0f;
}
