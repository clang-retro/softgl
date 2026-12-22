/* es.c - the OpenGL ES 1.1 functions of the software OpenGL that are not
 * in OpenGL: the fixed-point functions (GL_OES_fixed_point), the float
 * functions of GL_OES_single_precision, the point size array
 * (GL_OES_point_size_array), the texture rectangles of
 * GL_OES_draw_texture and glQueryMatrixxOES.
 *
 * A fixed-point value (GLfixed) is a 32-bit integer with 16 fraction
 * bits. Each function changes its values to floats and calls the float
 * function through the current dispatch table. Thus a display list
 * records the float function. A parameter that is an enum or a
 * boolean (such as GL_TEXTURE_MIN_FILTER) does not change scale, as the
 * OpenGL ES specification tells.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "sgl.h"

/* Gives the float value of the fixed-point value x. */
static GLfloat fx(GLfixed x) { return (GLfloat)x * (1.0f / 65536.0f); }

/* Gives the fixed-point value of f, limited to the range of GLfixed. */
GLfixed sgl_to_fixed(GLdouble f) {
  f *= 65536.0;
  if (f >= 2147483647.0) return 0x7FFFFFFF;
  if (f <= -2147483648.0) return (GLfixed)(-0x7FFFFFFF - 1);
  return (GLfixed)(f < 0.0 ? f - 0.5 : f + 0.5);
}

/* Tells if the parameter pname of glTexParameter, glTexEnv, glFog,
 * glLightModel or glPointParameter has an enum or a boolean value,
 * which does not change scale. */
int sgl_enum_param(GLenum pname) {
  switch (pname) {
    case GL_FOG_MODE: case GL_FOG_COORDINATE_SOURCE:
    case GL_TEXTURE_ENV_MODE: case GL_COMBINE_RGB: case GL_COMBINE_ALPHA:
    case GL_SOURCE0_RGB: case GL_SOURCE1_RGB: case GL_SOURCE2_RGB:
    case GL_SOURCE0_ALPHA: case GL_SOURCE1_ALPHA: case GL_SOURCE2_ALPHA:
    case GL_OPERAND0_RGB: case GL_OPERAND1_RGB: case GL_OPERAND2_RGB:
    case GL_OPERAND0_ALPHA: case GL_OPERAND1_ALPHA: case GL_OPERAND2_ALPHA:
    case GL_TEXTURE_MIN_FILTER: case GL_TEXTURE_MAG_FILTER:
    case GL_TEXTURE_WRAP_S: case GL_TEXTURE_WRAP_T: case GL_TEXTURE_WRAP_R:
    case GL_GENERATE_MIPMAP: case GL_TEXTURE_COMPARE_MODE: case GL_TEXTURE_COMPARE_FUNC:
    case GL_DEPTH_TEXTURE_MODE: case GL_COORD_REPLACE_ARB: case GL_POINT_SPRITE_COORD_ORIGIN:
    case GL_LIGHT_MODEL_TWO_SIDE: case GL_LIGHT_MODEL_LOCAL_VIEWER: case GL_LIGHT_MODEL_COLOR_CONTROL:
      return 1;
    default:
      return 0;
  }
}

/* Gives the float of the fixed-point value v of parameter pname. */
static GLfloat param(GLenum pname, GLfixed v) { return sgl_enum_param(pname) ? (GLfloat)v : fx(v); }

/* Gives the fixed-point value of the float value v of parameter pname. */
static GLfixed param_x(GLenum pname, GLfloat v) { return sgl_enum_param(pname) ? (GLfixed)v : sgl_to_fixed(v); }

/* Changes the n fixed-point values of x into floats in f. */
static void to_floats(const GLfixed *x, GLfloat *f, int n) {
  int i;
  for (i = 0; i < n; i++) f[i] = fx(x[i]);
}

/* Changes the n float values of parameter pname into fixed-point values. */
static void to_fixed(GLenum pname, const GLfloat *f, GLfixed *x, int n) {
  int i;
  for (i = 0; i < n; i++) x[i] = param_x(pname, f[i]);
}

/* The functions with a parameter vector: the vector has 4 values at
 * most, other than a matrix. */
#define VEC_MAX 4

/* Changes the values of parameter pname into floats in f. */
static void params(GLenum pname, const GLfixed *x, GLfloat *f) {
  int i, n = sgl_pname_count(pname);
  if (n < 1 || n > VEC_MAX) n = 1;
  for (i = 0; i < n; i++) f[i] = param(pname, x[i]);
}

/* glAlphaFuncx: glAlphaFunc with a fixed-point reference. */
void APIENTRY sgl_AlphaFuncx(GLenum func, GLfixed ref) { SGL_DISPATCH->AlphaFunc(func, fx(ref)); }

/* glClearColorx: glClearColor with fixed-point values. */
void APIENTRY sgl_ClearColorx(GLfixed r, GLfixed g, GLfixed b, GLfixed a) {
  SGL_DISPATCH->ClearColor(fx(r), fx(g), fx(b), fx(a));
}

/* glClearDepthx: glClearDepth with a fixed-point value. */
void APIENTRY sgl_ClearDepthx(GLfixed depth) { SGL_DISPATCH->ClearDepth(fx(depth)); }

/* glClearDepthf: glClearDepth with a float. */
void APIENTRY sgl_ClearDepthf(GLclampf depth) { SGL_DISPATCH->ClearDepth(depth); }

/* glClipPlanex: glClipPlane with fixed-point values. */
void APIENTRY sgl_ClipPlanex(GLenum plane, const GLfixed *equation) {
  GLdouble e[4];
  int i;
  for (i = 0; i < 4; i++) e[i] = fx(equation[i]);
  SGL_DISPATCH->ClipPlane(plane, e);
}

/* glClipPlanef: glClipPlane with floats. */
void APIENTRY sgl_ClipPlanef(GLenum plane, const GLfloat *equation) {
  GLdouble e[4];
  int i;
  for (i = 0; i < 4; i++) e[i] = equation[i];
  SGL_DISPATCH->ClipPlane(plane, e);
}

/* glGetClipPlanex: glGetClipPlane with fixed-point values. */
void APIENTRY sgl_GetClipPlanex(GLenum plane, GLfixed *equation) {
  GLdouble e[4] = {0, 0, 0, 0};
  int i;
  SGL_DISPATCH->GetClipPlane(plane, e);
  for (i = 0; i < 4; i++) equation[i] = sgl_to_fixed(e[i]);
}

/* glGetClipPlanef: glGetClipPlane with floats. */
void APIENTRY sgl_GetClipPlanef(GLenum plane, GLfloat *equation) {
  GLdouble e[4] = {0, 0, 0, 0};
  int i;
  SGL_DISPATCH->GetClipPlane(plane, e);
  for (i = 0; i < 4; i++) equation[i] = (GLfloat)e[i];
}

/* glColor4x: the current color from fixed-point values. */
void APIENTRY sgl_Color4x(GLfixed r, GLfixed g, GLfixed b, GLfixed a) {
  SGL_DISPATCH->Color4f(fx(r), fx(g), fx(b), fx(a));
}

/* glDepthRangex: glDepthRange with fixed-point values. */
void APIENTRY sgl_DepthRangex(GLfixed n, GLfixed f) { SGL_DISPATCH->DepthRange(fx(n), fx(f)); }

/* glDepthRangef: glDepthRange with floats. */
void APIENTRY sgl_DepthRangef(GLclampf n, GLclampf f) { SGL_DISPATCH->DepthRange(n, f); }

/* glFogx: glFogf with a fixed-point value. */
void APIENTRY sgl_Fogx(GLenum pname, GLfixed v) { SGL_DISPATCH->Fogf(pname, param(pname, v)); }

/* glFogxv: glFogfv with fixed-point values. */
void APIENTRY sgl_Fogxv(GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->Fogfv(pname, f);
}

/* glFrustumx: glFrustum with fixed-point values. */
void APIENTRY sgl_Frustumx(GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f) {
  SGL_DISPATCH->Frustum(fx(l), fx(r), fx(b), fx(t), fx(n), fx(f));
}

/* glFrustumf: glFrustum with floats. */
void APIENTRY sgl_Frustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) {
  SGL_DISPATCH->Frustum(l, r, b, t, n, f);
}

/* glOrthox: glOrtho with fixed-point values. */
void APIENTRY sgl_Orthox(GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f) {
  SGL_DISPATCH->Ortho(fx(l), fx(r), fx(b), fx(t), fx(n), fx(f));
}

/* glOrthof: glOrtho with floats. */
void APIENTRY sgl_Orthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f) {
  SGL_DISPATCH->Ortho(l, r, b, t, n, f);
}

/* glGetLightxv: glGetLightfv with fixed-point values. */
void APIENTRY sgl_GetLightxv(GLenum light, GLenum pname, GLfixed *v) {
  GLfloat f[VEC_MAX];
  int n = sgl_pname_count(pname);
  SGL_DISPATCH->GetLightfv(light, pname, f);
  to_fixed(pname, f, v, n < 1 || n > VEC_MAX ? 1 : n);
}

/* glGetMaterialxv: glGetMaterialfv with fixed-point values. */
void APIENTRY sgl_GetMaterialxv(GLenum face, GLenum pname, GLfixed *v) {
  GLfloat f[VEC_MAX];
  int n = sgl_pname_count(pname);
  SGL_DISPATCH->GetMaterialfv(face, pname, f);
  to_fixed(pname, f, v, n < 1 || n > VEC_MAX ? 1 : n);
}

/* glGetTexEnvxv: glGetTexEnvfv with fixed-point values. */
void APIENTRY sgl_GetTexEnvxv(GLenum target, GLenum pname, GLfixed *v) {
  GLfloat f[VEC_MAX];
  int n = sgl_pname_count(pname);
  SGL_DISPATCH->GetTexEnvfv(target, pname, f);
  to_fixed(pname, f, v, n < 1 || n > VEC_MAX ? 1 : n);
}

/* glGetTexParameterxv: glGetTexParameterfv with fixed-point values. */
void APIENTRY sgl_GetTexParameterxv(GLenum target, GLenum pname, GLfixed *v) {
  GLfloat f[VEC_MAX];
  int n = sgl_pname_count(pname);
  SGL_DISPATCH->GetTexParameterfv(target, pname, f);
  to_fixed(pname, f, v, n < 1 || n > VEC_MAX ? 1 : n);
}

/* glLightModelx: glLightModelf with a fixed-point value. */
void APIENTRY sgl_LightModelx(GLenum pname, GLfixed v) { SGL_DISPATCH->LightModelf(pname, param(pname, v)); }

/* glLightModelxv: glLightModelfv with fixed-point values. */
void APIENTRY sgl_LightModelxv(GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->LightModelfv(pname, f);
}

/* glLightx: glLightf with a fixed-point value. */
void APIENTRY sgl_Lightx(GLenum light, GLenum pname, GLfixed v) { SGL_DISPATCH->Lightf(light, pname, fx(v)); }

/* glLightxv: glLightfv with fixed-point values. */
void APIENTRY sgl_Lightxv(GLenum light, GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->Lightfv(light, pname, f);
}

/* glLineWidthx: glLineWidth with a fixed-point value. */
void APIENTRY sgl_LineWidthx(GLfixed width) { SGL_DISPATCH->LineWidth(fx(width)); }

/* glLoadMatrixx: glLoadMatrixf with fixed-point values. */
void APIENTRY sgl_LoadMatrixx(const GLfixed *m) {
  GLfloat f[16];
  to_floats(m, f, 16);
  SGL_DISPATCH->LoadMatrixf(f);
}

/* glMultMatrixx: glMultMatrixf with fixed-point values. */
void APIENTRY sgl_MultMatrixx(const GLfixed *m) {
  GLfloat f[16];
  to_floats(m, f, 16);
  SGL_DISPATCH->MultMatrixf(f);
}

/* glMaterialx: glMaterialf with a fixed-point value. */
void APIENTRY sgl_Materialx(GLenum face, GLenum pname, GLfixed v) {
  SGL_DISPATCH->Materialf(face, pname, fx(v));
}

/* glMaterialxv: glMaterialfv with fixed-point values. */
void APIENTRY sgl_Materialxv(GLenum face, GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->Materialfv(face, pname, f);
}

/* glMultiTexCoord4x: the texture coordinates of a unit from fixed-point
 * values. */
void APIENTRY sgl_MultiTexCoord4x(GLenum texture, GLfixed s, GLfixed t, GLfixed r, GLfixed q) {
  SGL_DISPATCH->MultiTexCoord4f(texture, fx(s), fx(t), fx(r), fx(q));
}

/* glNormal3x: the current normal from fixed-point values. */
void APIENTRY sgl_Normal3x(GLfixed nx, GLfixed ny, GLfixed nz) { SGL_DISPATCH->Normal3f(fx(nx), fx(ny), fx(nz)); }

/* glPointParameterx: glPointParameterf with a fixed-point value. */
void APIENTRY sgl_PointParameterx(GLenum pname, GLfixed v) {
  SGL_DISPATCH->PointParameterf(pname, param(pname, v));
}

/* glPointParameterxv: glPointParameterfv with fixed-point values. */
void APIENTRY sgl_PointParameterxv(GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->PointParameterfv(pname, f);
}

/* glPointSizex: glPointSize with a fixed-point value. */
void APIENTRY sgl_PointSizex(GLfixed size) { SGL_DISPATCH->PointSize(fx(size)); }

/* glPolygonOffsetx: glPolygonOffset with fixed-point values. */
void APIENTRY sgl_PolygonOffsetx(GLfixed factor, GLfixed units) {
  SGL_DISPATCH->PolygonOffset(fx(factor), fx(units));
}

/* glRotatex: glRotatef with fixed-point values. */
void APIENTRY sgl_Rotatex(GLfixed angle, GLfixed x, GLfixed y, GLfixed z) {
  SGL_DISPATCH->Rotatef(fx(angle), fx(x), fx(y), fx(z));
}

/* glSampleCoveragex: glSampleCoverage with a fixed-point value. */
void APIENTRY sgl_SampleCoveragex(GLclampx value, GLboolean invert) {
  SGL_DISPATCH->SampleCoverage(fx(value), invert);
}

/* glScalex: glScalef with fixed-point values. */
void APIENTRY sgl_Scalex(GLfixed x, GLfixed y, GLfixed z) { SGL_DISPATCH->Scalef(fx(x), fx(y), fx(z)); }

/* glTranslatex: glTranslatef with fixed-point values. */
void APIENTRY sgl_Translatex(GLfixed x, GLfixed y, GLfixed z) { SGL_DISPATCH->Translatef(fx(x), fx(y), fx(z)); }

/* glTexEnvx: glTexEnvf with a fixed-point value. */
void APIENTRY sgl_TexEnvx(GLenum target, GLenum pname, GLfixed v) {
  SGL_DISPATCH->TexEnvf(target, pname, param(pname, v));
}

/* glTexEnvxv: glTexEnvfv with fixed-point values. */
void APIENTRY sgl_TexEnvxv(GLenum target, GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  params(pname, v, f);
  SGL_DISPATCH->TexEnvfv(target, pname, f);
}

/* glTexParameterx: glTexParameterf with a fixed-point value. */
void APIENTRY sgl_TexParameterx(GLenum target, GLenum pname, GLfixed v) {
  SGL_DISPATCH->TexParameterf(target, pname, param(pname, v));
}

/* glTexParameterxv: glTexParameterfv with fixed-point values. The crop
 * rectangle of GL_OES_draw_texture is integers. */
void APIENTRY sgl_TexParameterxv(GLenum target, GLenum pname, const GLfixed *v) {
  GLfloat f[VEC_MAX];
  if (pname == GL_TEXTURE_CROP_RECT_OES) {
    SGL_DISPATCH->TexParameteriv(target, pname, v);
    return;
  }
  params(pname, v, f);
  SGL_DISPATCH->TexParameterfv(target, pname, f);
}

/* glPointSizePointerOES: sets the point size array, which gives the
 * size of each point that the arrays draw. */
void APIENTRY sgl_PointSizePointerOES(GLenum type, GLsizei stride, const void *pointer) {
  sgl_context *c = sgl_ctx;
  if (type != GL_FLOAT && type != GL_FIXED) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (stride < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  c->c.psize.size = 1;
  c->c.psize.type = type;
  c->c.psize.stride = stride;
  c->c.psize.pointer = pointer;
  sgl_buffer_set(&c->c.psize.buf, c->c.array_buffer);
}

/* glQueryMatrixxOES: gives the current matrix as 16 fixed-point values
 * (the exponents are 0). Gives a bit for each value that does not fit
 * or is not a number. */
GLbitfield APIENTRY sgl_QueryMatrixxOES(GLfixed *mantissa, GLint *exponent) {
  GLfloat m[16];
  GLbitfield bad = 0;
  int i;
  sgl_context *c = sgl_ctx;
  GLenum pname = c->a.matrix_mode == GL_PROJECTION ? GL_PROJECTION_MATRIX
                 : c->a.matrix_mode == GL_TEXTURE  ? GL_TEXTURE_MATRIX
                 : c->a.matrix_mode == GL_COLOR    ? GL_COLOR_MATRIX
                                                   : GL_MODELVIEW_MATRIX;
  sgl_GetFloatv(pname, m);
  for (i = 0; i < 16; i++) {
    exponent[i] = 0;
    if (m[i] != m[i] || m[i] >= 32768.0f || m[i] < -32768.0f) bad |= 1u << i;
    mantissa[i] = m[i] == m[i] ? sgl_to_fixed(m[i]) : 0;
  }
  return bad;
}

/* Draws the texture rectangle of glDrawTex*OES: a rectangle of width x
 * height pixels at window x, y and window z z (mapped by the depth
 * range). Each texture unit that is on gets the coordinates of its crop
 * rectangle. The matrices, lighting and texture generation do not
 * apply; the color is the current color. */
static void draw_tex(GLfloat x, GLfloat y, GLfloat z, GLfloat w, GLfloat h) {
  sgl_context *c = sgl_ctx;
  sgl_vertex v[4];
  sgl_vertex *p[4];
  GLfloat zw;
  int i, u;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (w <= 0.0f || h <= 0.0f) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!sgl_fb_ready(c) || !c->color || c->render_mode != GL_RENDER || sgl_cond_discard(c)) return;
  z = sgl_clamp01(z);
  zw = (GLfloat)(c->a.depth_near + z * (c->a.depth_far - c->a.depth_near));
  memset(v, 0, sizeof v);
  for (i = 0; i < 4; i++) {
    sgl_vertex *q = &v[i];
    GLfloat px = x + ((i == 1 || i == 2) ? w : 0.0f), py = y + (i >= 2 ? h : 0.0f);
    q->win[0] = px;
    q->win[1] = py;
    q->win[2] = zw;
    q->win[3] = 1.0f;
    q->clip[3] = 1.0f;
    memcpy(q->color[0], c->a.color, sizeof q->color[0]);
    memcpy(q->color[1], c->a.color, sizeof q->color[1]);
    q->fog = 1.0f;
    q->edge = GL_TRUE;
    for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
      const sgl_texture *t = sgl_unit_texture(c, u);
      const sgl_level *lv = sgl_base_level(t);
      GLfloat tw, th;
      const GLint *crop;
      if (!lv) continue;
      crop = t->crop;
      tw = (GLfloat)(lv->width > 0 ? lv->width : 1);
      th = (GLfloat)(lv->height > 0 ? lv->height : 1);
      q->tex[u][0] = ((GLfloat)crop[0] + ((i == 1 || i == 2) ? (GLfloat)crop[2] : 0.0f)) / tw;
      q->tex[u][1] = ((GLfloat)crop[1] + (i >= 2 ? (GLfloat)crop[3] : 0.0f)) / th;
      q->tex[u][3] = 1.0f;
    }
    p[i] = q;
  }
  c->back_facing = 0;
  sgl_raster_triangle(c, p[0], p[1], p[2], 0, c->a.shade_model == GL_FLAT ? c->a.color : NULL, 0.0f);
  sgl_raster_triangle(c, p[0], p[2], p[3], 0, c->a.shade_model == GL_FLAT ? c->a.color : NULL, 0.0f);
}

/* glDrawTexfOES: draws a texture rectangle with float values. */
void APIENTRY sgl_DrawTexfOES(GLfloat x, GLfloat y, GLfloat z, GLfloat w, GLfloat h) { draw_tex(x, y, z, w, h); }

/* glDrawTexfvOES: as glDrawTexfOES. */
void APIENTRY sgl_DrawTexfvOES(const GLfloat *v) { draw_tex(v[0], v[1], v[2], v[3], v[4]); }

/* glDrawTexiOES: draws a texture rectangle with integer values. */
void APIENTRY sgl_DrawTexiOES(GLint x, GLint y, GLint z, GLint w, GLint h) {
  draw_tex((GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w, (GLfloat)h);
}

/* glDrawTexivOES: as glDrawTexiOES. */
void APIENTRY sgl_DrawTexivOES(const GLint *v) { sgl_DrawTexiOES(v[0], v[1], v[2], v[3], v[4]); }

/* glDrawTexsOES: draws a texture rectangle with short values. */
void APIENTRY sgl_DrawTexsOES(GLshort x, GLshort y, GLshort z, GLshort w, GLshort h) {
  draw_tex((GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w, (GLfloat)h);
}

/* glDrawTexsvOES: as glDrawTexsOES. */
void APIENTRY sgl_DrawTexsvOES(const GLshort *v) { sgl_DrawTexsOES(v[0], v[1], v[2], v[3], v[4]); }

/* glDrawTexxOES: draws a texture rectangle with fixed-point values. */
void APIENTRY sgl_DrawTexxOES(GLfixed x, GLfixed y, GLfixed z, GLfixed w, GLfixed h) {
  draw_tex(fx(x), fx(y), fx(z), fx(w), fx(h));
}

/* glDrawTexxvOES: as glDrawTexxOES. */
void APIENTRY sgl_DrawTexxvOES(const GLfixed *v) { sgl_DrawTexxOES(v[0], v[1], v[2], v[3], v[4]); }
