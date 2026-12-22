/* vertex.c - the vertices of the software OpenGL: glBegin and glEnd,
 * the current values, lighting, texture coordinate generation, fog,
 * primitive assembly, clipping and culling.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>

#include "sgl.h"

/* The bits of the clip mask: the six planes of the view volume, then
 * the user planes. */
#define CLIP_LEFT 0x01
#define CLIP_RIGHT 0x02
#define CLIP_BOTTOM 0x04
#define CLIP_TOP 0x08
#define CLIP_NEAR 0x10
#define CLIP_FAR 0x20
#define CLIP_USER0 0x40

/* Makes the vertex buffer of a new context. */
void sgl_vertex_init(sgl_context *c) {
  c->maxverts = 64;
  c->verts = (sgl_vertex *)malloc((size_t)c->maxverts * sizeof(sgl_vertex));
  if (!c->verts) c->maxverts = 0;
  c->light_dirty = 1;
}

/* Computes the values of a light that do not change from vertex to
 * vertex. */
void sgl_light_changed(sgl_light *l) {
  GLfloat len;
  if (l->spot_cutoff >= 180.0f)
    l->cos_cutoff = -1.0f;
  else
    l->cos_cutoff = cosf(l->spot_cutoff * 3.14159265358979f / 180.0f);
  len = sqrtf(l->position[0] * l->position[0] + l->position[1] * l->position[1] +
              l->position[2] * l->position[2]);
  if (len > 0.0f) {
    l->vp_unit[0] = l->position[0] / len;
    l->vp_unit[1] = l->position[1] / len;
    l->vp_unit[2] = l->position[2] / len;
  } else {
    l->vp_unit[0] = l->vp_unit[1] = 0.0f;
    l->vp_unit[2] = 1.0f;
  }
  l->half_inf[0] = l->vp_unit[0];
  l->half_inf[1] = l->vp_unit[1];
  l->half_inf[2] = l->vp_unit[2] + 1.0f;
  len = sqrtf(l->half_inf[0] * l->half_inf[0] + l->half_inf[1] * l->half_inf[1] +
              l->half_inf[2] * l->half_inf[2]);
  if (len > 0.0f) {
    l->half_inf[0] /= len;
    l->half_inf[1] /= len;
    l->half_inf[2] /= len;
  }
}

/* Gives x to the power n for a whole number n >= 0, by repeated squaring:
 * much faster than powf without an FPU. */
static GLfloat ipow(GLfloat x, unsigned n) {
  GLfloat r = 1.0f;
  while (n) {
    if (n & 1) r *= x;
    x *= x;
    n >>= 1;
  }
  return r;
}

/* Selects the table of x to the power of the shininess, and computes it
 * when no table of the cache has that shininess. */
void sgl_material_changed(sgl_material *m) {
  int i, k;
  GLfloat n = m->shininess;
  GLfloat *t;
  if (m->shine_of[m->shine_cur] == n) return;
  for (k = 0; k < SGL_SHINE_CACHE; k++) {
    if (m->shine_of[k] == n) {
      m->shine_cur = k;
      return;
    }
  }
  k = m->shine_next;
  m->shine_next = (k + 1) % SGL_SHINE_CACHE;
  m->shine_cur = k;
  m->shine_of[k] = n;
  t = m->shine_table[k];
  for (i = 0; i <= SGL_SHINE_TABLE; i++) {
    GLfloat x = (GLfloat)i / SGL_SHINE_TABLE;
    if (n == 0.0f)
      t[i] = 1.0f;
    else if (n == (GLfloat)(unsigned)n)
      t[i] = ipow(x, (unsigned)n);
    else
      t[i] = powf(x, n);
  }
}

/* Gives x to the power of the shininess of m, for x in [0, 1], from the
 * table. */
static GLfloat shine(const sgl_material *m, GLfloat x) {
  const GLfloat *t = m->shine_table[m->shine_cur];
  GLfloat f = x * SGL_SHINE_TABLE;
  int i = (int)f;
  if (i >= SGL_SHINE_TABLE) return t[SGL_SHINE_TABLE];
  f -= (GLfloat)i;
  return t[i] + (t[i + 1] - t[i]) * f;
}

/* Computes the products of the lights and the materials, when a light
 * or a material changed. */
static void update_lighting(sgl_context *c) {
  int side, i, k;
  c->nlights = 0;
  for (i = 0; i < SGL_MAX_LIGHTS; i++)
    if (c->a.enabled[SGL_LIGHT0 + i]) c->light_index[c->nlights++] = i;
  for (side = 0; side < 2; side++) {
    const sgl_material *m = &c->a.material[side];
    for (k = 0; k < 3; k++)
      c->base_color[side][k] = m->emission[k] + c->a.model_ambient[k] * m->ambient[k];
    c->base_color[side][3] = m->diffuse[3];
    for (i = 0; i < c->nlights; i++) {
      const sgl_light *l = &c->a.light[c->light_index[i]];
      for (k = 0; k < 3; k++) {
        c->light_amb[side][i][k] = l->ambient[k] * m->ambient[k];
        c->light_diff[side][i][k] = l->diffuse[k] * m->diffuse[k];
        c->light_spec[side][i][k] = l->specular[k] * m->specular[k];
      }
    }
  }
  /* Color index mode: the brightness of the diffuse and specular color
   * of each light. */
  for (i = 0; i < c->nlights; i++) {
    const sgl_light *l = &c->a.light[c->light_index[i]];
    c->light_ci[i][0] = 0.30f * l->diffuse[0] + 0.59f * l->diffuse[1] + 0.11f * l->diffuse[2];
    c->light_ci[i][1] = 0.30f * l->specular[0] + 0.59f * l->specular[1] + 0.11f * l->specular[2];
  }
  c->light_dirty = 0;
}

/* Gives the direction to light l from eye position eye as a unit
 * vector in l_out, and the attenuation and spot factor. Gives 0 when
 * the vertex is outside the cone of a spot light. */
static int light_dir(const sgl_light *l, const GLfloat eye[4], GLfloat l_out[3], GLfloat *att_out) {
  GLfloat lx, ly, lz, att = 1.0f;
  if (l->position[3] != 0.0f) {
    GLfloat d2, d, inv;
    lx = l->position[0] - eye[0];
    ly = l->position[1] - eye[1];
    lz = l->position[2] - eye[2];
    d2 = lx * lx + ly * ly + lz * lz;
    d = sqrtf(d2);
    inv = d > 0.0f ? 1.0f / d : 0.0f;
    lx *= inv;
    ly *= inv;
    lz *= inv;
    if (l->attenuation[1] != 0.0f || l->attenuation[2] != 0.0f || l->attenuation[0] != 1.0f) {
      GLfloat den = l->attenuation[0] + l->attenuation[1] * d + l->attenuation[2] * d2;
      att = den > 0.0f ? 1.0f / den : 1.0f;
    }
    if (l->cos_cutoff > -1.0f) {
      GLfloat sp = -(lx * l->spot_dir[0] + ly * l->spot_dir[1] + lz * l->spot_dir[2]);
      if (sp < l->cos_cutoff) return 0;
      if (l->spot_exponent != 0.0f) att *= powf(sp, l->spot_exponent);
    }
  } else {
    lx = l->vp_unit[0];
    ly = l->vp_unit[1];
    lz = l->vp_unit[2];
  }
  l_out[0] = lx;
  l_out[1] = ly;
  l_out[2] = lz;
  *att_out = att;
  return 1;
}

/* Computes the color index of one side of a lit vertex in color index
 * mode, at eye position eye with unit eye normal n (OpenGL 1.1, 2.13.5). */
static GLfloat light_vertex_index(sgl_context *c, int side, const GLfloat eye[4], const GLfloat n[3]) {
  const sgl_material *m = &c->a.material[side];
  GLfloat sd = 0.0f, ss = 0.0f, vx = 0.0f, vy = 0.0f, vz = 1.0f;
  GLfloat ma = m->indexes[0], md = m->indexes[1], ms = m->indexes[2];
  int i;
  if (c->a.local_viewer) {
    GLfloat len = sqrtf(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
    if (len > 0.0f) {
      vx = -eye[0] / len;
      vy = -eye[1] / len;
      vz = -eye[2] / len;
    }
  }
  for (i = 0; i < c->nlights; i++) {
    const sgl_light *l = &c->a.light[c->light_index[i]];
    GLfloat ld[3], att, ndotl, hx, hy, hz, len, ndoth;
    if (!light_dir(l, eye, ld, &att)) continue;
    ndotl = n[0] * ld[0] + n[1] * ld[1] + n[2] * ld[2];
    if (ndotl <= 0.0f) continue;
    sd += att * ndotl * c->light_ci[i][0];
    hx = ld[0] + vx;
    hy = ld[1] + vy;
    hz = ld[2] + vz;
    len = sqrtf(hx * hx + hy * hy + hz * hz);
    ndoth = len > 0.0f ? (n[0] * hx + n[1] * hy + n[2] * hz) / len : 0.0f;
    if (ndoth > 0.0f) ss += att * shine(m, ndoth > 1.0f ? 1.0f : ndoth) * c->light_ci[i][1];
  }
  if (ss > 1.0f) ss = 1.0f;
  {
    GLfloat idx = ma + sd * (1.0f - ss) * (md - ma) + ss * (ms - ma);
    return idx > ms ? ms : idx;
  }
}

/* Computes the color of one side of a lit vertex at eye position eye
 * with unit eye normal n. spec, when not NULL, gets the specular part
 * (GL_SEPARATE_SPECULAR_COLOR); else the specular part is in out. */
static void light_vertex(sgl_context *c, int side, const GLfloat eye[4], const GLfloat n[3],
                         GLfloat out[4], GLfloat *spec) {
  const sgl_material *m = &c->a.material[side];
  GLfloat r = c->base_color[side][0], g = c->base_color[side][1], b = c->base_color[side][2];
  GLfloat sr = 0.0f, sg = 0.0f, sb = 0.0f;
  GLfloat vx = 0.0f, vy = 0.0f, vz = 1.0f;
  int i;
  if (c->a.local_viewer) {
    GLfloat len = sqrtf(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
    if (len > 0.0f) {
      vx = -eye[0] / len;
      vy = -eye[1] / len;
      vz = -eye[2] / len;
    }
  }
  for (i = 0; i < c->nlights; i++) {
    const sgl_light *l = &c->a.light[c->light_index[i]];
    GLfloat lx, ly, lz, att = 1.0f, ndotl, hx, hy, hz;
    if (l->position[3] != 0.0f) {
      GLfloat d2, d, inv;
      lx = l->position[0] - eye[0];
      ly = l->position[1] - eye[1];
      lz = l->position[2] - eye[2];
      d2 = lx * lx + ly * ly + lz * lz;
      d = sqrtf(d2);
      inv = d > 0.0f ? 1.0f / d : 0.0f;
      lx *= inv;
      ly *= inv;
      lz *= inv;
      if (l->attenuation[1] != 0.0f || l->attenuation[2] != 0.0f || l->attenuation[0] != 1.0f) {
        GLfloat den = l->attenuation[0] + l->attenuation[1] * d + l->attenuation[2] * d2;
        att = den > 0.0f ? 1.0f / den : 1.0f;
      }
      if (l->cos_cutoff > -1.0f) {
        GLfloat sp = -(lx * l->spot_dir[0] + ly * l->spot_dir[1] + lz * l->spot_dir[2]);
        if (sp < l->cos_cutoff) continue;
        if (l->spot_exponent != 0.0f) att *= powf(sp, l->spot_exponent);
      }
    } else {
      lx = l->vp_unit[0];
      ly = l->vp_unit[1];
      lz = l->vp_unit[2];
    }
    r += att * c->light_amb[side][i][0];
    g += att * c->light_amb[side][i][1];
    b += att * c->light_amb[side][i][2];
    ndotl = n[0] * lx + n[1] * ly + n[2] * lz;
    if (ndotl <= 0.0f) continue;
    r += att * ndotl * c->light_diff[side][i][0];
    g += att * ndotl * c->light_diff[side][i][1];
    b += att * ndotl * c->light_diff[side][i][2];
    if (l->position[3] == 0.0f && !c->a.local_viewer) {
      hx = l->half_inf[0];
      hy = l->half_inf[1];
      hz = l->half_inf[2];
    } else {
      GLfloat len;
      hx = lx + vx;
      hy = ly + vy;
      hz = lz + vz;
      len = sqrtf(hx * hx + hy * hy + hz * hz);
      if (len > 0.0f) {
        hx /= len;
        hy /= len;
        hz /= len;
      }
    }
    {
      GLfloat ndoth = n[0] * hx + n[1] * hy + n[2] * hz;
      if (ndoth > 0.0f) {
        GLfloat s = att * shine(m, ndoth > 1.0f ? 1.0f : ndoth);
        sr += s * c->light_spec[side][i][0];
        sg += s * c->light_spec[side][i][1];
        sb += s * c->light_spec[side][i][2];
      }
    }
  }
  if (spec) {
    spec[0] = sgl_clamp01(sr);
    spec[1] = sgl_clamp01(sg);
    spec[2] = sgl_clamp01(sb);
  } else {
    r += sr;
    g += sg;
    b += sb;
  }
  out[0] = sgl_clamp01(r);
  out[1] = sgl_clamp01(g);
  out[2] = sgl_clamp01(b);
  out[3] = sgl_clamp01(c->base_color[side][3]);
}

/* Gives the eye normal of the current normal, made a unit vector when
 * GL_NORMALIZE or GL_RESCALE_NORMAL is on. GL_RESCALE_NORMAL is done
 * as GL_NORMALIZE: for a unit normal the result is the same. */
static void eye_normal(sgl_context *c, GLfloat out[3]) {
  const GLfloat *m = c->inv_modelview.m;
  const GLfloat *n = c->a.normal;
  out[0] = m[0] * n[0] + m[1] * n[1] + m[2] * n[2];
  out[1] = m[4] * n[0] + m[5] * n[1] + m[6] * n[2];
  out[2] = m[8] * n[0] + m[9] * n[1] + m[10] * n[2];
  if (c->a.enabled[SGL_NORMALIZE] || c->a.enabled[SGL_RESCALE_NORMAL]) {
    GLfloat len = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (len > 0.0f) {
      len = 1.0f / len;
      out[0] *= len;
      out[1] *= len;
      out[2] *= len;
    }
  }
}

/* Computes the texture coordinates of texture unit u of a vertex:
 * generation, then the texture matrix. */
static void tex_coords(sgl_context *c, int u, const GLfloat obj[4], const GLfloat eye[4],
                       const GLfloat n[3], GLfloat out[4]) {
  const sgl_attrib *a = &c->a;
  const sgl_unit_attrib *ua = &a->unit[u];
  int i;
  out[0] = a->tex[u][0];
  out[1] = a->tex[u][1];
  out[2] = a->tex[u][2];
  out[3] = a->tex[u][3];
  for (i = 0; i < 4; i++) {
    if (!a->enabled[SGL_UCAP(u, SGL_U_GEN_S + i)]) continue;
    switch (ua->gen_mode[i]) {
      case GL_OBJECT_LINEAR: {
        const GLfloat *p = ua->gen_object[i];
        out[i] = p[0] * obj[0] + p[1] * obj[1] + p[2] * obj[2] + p[3] * obj[3];
        break;
      }
      case GL_EYE_LINEAR: {
        const GLfloat *p = ua->gen_eye[i];
        out[i] = p[0] * eye[0] + p[1] * eye[1] + p[2] * eye[2] + p[3] * eye[3];
        break;
      }
      case GL_SPHERE_MAP: {
        GLfloat ux = eye[0], uy = eye[1], uz = eye[2], len, d, rx, ry, rz, mm;
        len = sqrtf(ux * ux + uy * uy + uz * uz);
        if (len > 0.0f) {
          ux /= len;
          uy /= len;
          uz /= len;
        }
        d = 2.0f * (n[0] * ux + n[1] * uy + n[2] * uz);
        rx = ux - n[0] * d;
        ry = uy - n[1] * d;
        rz = uz - n[2] * d + 1.0f;
        mm = 2.0f * sqrtf(rx * rx + ry * ry + rz * rz);
        if (mm == 0.0f) mm = 1.0f;
        if (i == 0) out[0] = rx / mm + 0.5f;
        if (i == 1) out[1] = ry / mm + 0.5f;
        break;
      }
      case GL_NORMAL_MAP:
        if (i < 3) out[i] = n[i];
        break;
      case GL_REFLECTION_MAP: {
        /* r = u - 2 n (n . u), with u the unit vector to the vertex. */
        GLfloat ux = eye[0], uy = eye[1], uz = eye[2], len, d;
        len = sqrtf(ux * ux + uy * uy + uz * uz);
        if (len > 0.0f) {
          ux /= len;
          uy /= len;
          uz /= len;
        }
        d = 2.0f * (n[0] * ux + n[1] * uy + n[2] * uz);
        if (i == 0) out[0] = ux - n[0] * d;
        if (i == 1) out[1] = uy - n[1] * d;
        if (i == 2) out[2] = uz - n[2] * d;
        break;
      }
      default:
        break;
    }
  }
  if (!c->texture_identity[u]) {
    GLfloat t[4];
    sgl_matrix_apply(c->texture[u].top, out, t);
    out[0] = t[0];
    out[1] = t[1];
    out[2] = t[2];
    out[3] = t[3];
  }
}

/* Gives the fog factor at eye position eye: 1 is no fog. The distance
 * is the eye z, or the current fog coordinate when GL_FOG_COORDINATE_SOURCE
 * is GL_FOG_COORDINATE (OpenGL 1.4). */
static GLfloat fog_factor(const sgl_context *c, const GLfloat eye[4]) {
  return sgl_fog_of(c, c->a.fog_mode, c->a.fog_source == GL_FOG_COORDINATE ? c->a.fog_coord : eye[2]);
}

/* Gives the fog factor of fog mode mode (GL_LINEAR, GL_EXP or GL_EXP2)
 * at distance z, with the fog parameters of c: 1 is no fog. */
GLfloat sgl_fog_of(const sgl_context *c, GLenum mode, GLfloat z) {
  GLfloat f;
  if (z < 0.0f) z = -z;
  switch (mode) {
    case GL_LINEAR:
      if (c->a.fog_end == c->a.fog_start) return 1.0f;
      f = (c->a.fog_end - z) / (c->a.fog_end - c->a.fog_start);
      break;
    case GL_EXP:
      f = expf(-c->a.fog_density * z);
      break;
    default: {
      GLfloat dz = c->a.fog_density * z;
      f = expf(-dz * dz);
      break;
    }
  }
  return sgl_clamp01(f);
}

/* Tells if the vertex shader writes gl_ClipDistance (GLSL 1.30): then
 * the user planes use the distances of the vertices. */
static int clip_dist(const sgl_context *c) { return c->vp && sgl_program_writes(c->vp, SGL_VP_OUT_CLIPD); }

/* Gives the distance of v from user plane i (negative outside). */
static GLfloat user_dist(const sgl_context *c, const sgl_vertex *v, int i) {
  const GLdouble *p = c->a.clip_plane[i];
  if (clip_dist(c)) return v->cdist[i];
  return (GLfloat)(p[0] * v->eye[0] + p[1] * v->eye[1] + p[2] * v->eye[2] + p[3] * v->eye[3]);
}

/* Computes the clip mask of a vertex. */
static unsigned clip_mask(const sgl_context *c, const sgl_vertex *v) {
  GLfloat x = v->clip[0], y = v->clip[1], z = v->clip[2], w = v->clip[3];
  unsigned m = 0;
  if (x < -w) m |= CLIP_LEFT;
  if (x > w) m |= CLIP_RIGHT;
  if (y < -w) m |= CLIP_BOTTOM;
  if (y > w) m |= CLIP_TOP;
  if (z < -w) m |= CLIP_NEAR;
  if (z > w) m |= CLIP_FAR;
  if (c->clip_user) {
    int i;
    for (i = 0; i < SGL_MAX_CLIP_PLANES; i++)
      if ((c->clip_user & (1u << i)) && user_dist(c, v, i) < 0.0f) m |= CLIP_USER0 << i;
  }
  return m;
}

/* Copies the color v (n values) to out, clamped to [0, 1]. */
static void clamp_color(GLfloat *out, const GLfloat *v, int n) {
  int i;
  for (i = 0; i < n; i++) out[i] = sgl_clamp01(v[i]);
}

/* Runs the vertex program of the primitive on a vertex at object
 * position obj with the current attributes (GL_ARB_vertex_program). The
 * program replaces the transformation, the lighting, the texture
 * coordinate generation and the texture matrices. */
static void program_vertex(sgl_context *c, const GLfloat obj[4], sgl_vertex *v) {
  GLfloat in[SGL_VP_INPUTS][4], out[SGL_VP_OUTPUTS][4];
  int i;
  sgl_program_inputs(c, obj, in);
  memset(out, 0, sizeof out);
  for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) out[SGL_VP_OUT_TEX0 + i][3] = 1.0f;
  out[SGL_VP_OUT_COL0][3] = out[SGL_VP_OUT_BFC0][3] = 1.0f;
  out[SGL_VP_OUT_PSIZ][0] = c->a.point_size;
  sgl_program_run(c->vp, (const GLfloat(*)[4])in, out, sgl_vertex_sample, c);
  if (sgl_program_invariant(c->vp))
    sgl_matrix_apply(&c->mvp, obj, v->clip);
  else
    memcpy(v->clip, out[SGL_VP_OUT_HPOS], sizeof v->clip);
  /* The user clip planes are on only with ARB_position_invariant, or
   * with gl_ClipVertex of GLSL. */
  if (sgl_program_writes(c->vp, SGL_VP_OUT_CLIPV))
    memcpy(v->eye, out[SGL_VP_OUT_CLIPV], sizeof v->eye);
  else if (sgl_program_writes(c->vp, SGL_VP_OUT_CLIPD))
    memcpy(v->cdist, out[SGL_VP_OUT_CLIPD], sizeof v->cdist);
  else if (c->need_eye)
    sgl_matrix_apply(c->modelview.top, obj, v->eye);
  clamp_color(v->color[0], out[SGL_VP_OUT_COL0], 4);
  clamp_color(v->spec[0], out[SGL_VP_OUT_COL1], 3);
  if (c->two_sided) {
    clamp_color(v->color[1], out[SGL_VP_OUT_BFC0], 4);
    clamp_color(v->spec[1], out[SGL_VP_OUT_BFC1], 3);
  }
  for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) memcpy(v->tex[i], out[SGL_VP_OUT_TEX0 + i], sizeof v->tex[i]);
  if (sgl_program_varyings(c->vp)) memcpy(v->var, out[SGL_VP_OUT_VAR0], sizeof v->var);
  v->fogc = fabsf(out[SGL_VP_OUT_FOGC][0]);
  if (c->fp) {
    GLenum mode = sgl_program_fog(c->fp);
    v->fog = mode ? sgl_fog_of(c, mode, v->fogc) : 1.0f;
  } else {
    v->fog = c->a.enabled[SGL_FOG] ? sgl_fog_of(c, c->a.fog_mode, v->fogc) : 1.0f;
  }
  v->psize = out[SGL_VP_OUT_PSIZ][0];
  v->edge = c->a.edge;
  v->clipmask = clip_mask(c, v);
  if (c->xfb.active) sgl_xfb_record(c, v, out);
}

/* Transforms and lights a vertex at object position obj, with the
 * current normal, color and texture coordinates (see sgl.h). */
void sgl_transform_vertex(sgl_context *c, const GLfloat obj[4], sgl_vertex *v) {
  GLfloat n[3];
  if (c->vp) {
    program_vertex(c, obj, v);
    return;
  }
  sgl_matrix_apply(&c->mvp, obj, v->clip);
  /* GL_OES_point_size_array: the size of each point. */
  if (c->c.psize.enabled) v->psize = c->array_psize;
  if (c->need_eye) sgl_matrix_apply(c->modelview.top, obj, v->eye);
  if (c->lit || c->need_normal) eye_normal(c, n);
  if (c->lit && c->index_mode) {
    if (c->light_dirty) update_lighting(c);
    v->color[0][0] = light_vertex_index(c, 0, v->eye, n);
    if (c->a.two_side) {
      GLfloat back[3];
      back[0] = -n[0];
      back[1] = -n[1];
      back[2] = -n[2];
      v->color[1][0] = light_vertex_index(c, 1, v->eye, back);
    }
  } else if (c->index_mode) {
    v->color[0][0] = c->a.index;
  } else if (c->lit) {
    /* A fragment program reads the secondary color also when it is
     * not separate: then it is 0. */
    int sep = c->sec_on && c->a.color_control == GL_SEPARATE_SPECULAR_COLOR;
    if (c->light_dirty) update_lighting(c);
    if (c->sec_on && !sep) memset(v->spec, 0, sizeof v->spec);
    light_vertex(c, 0, v->eye, n, v->color[0], sep ? v->spec[0] : NULL);
    if (c->a.two_side) {
      GLfloat back[3];
      back[0] = -n[0];
      back[1] = -n[1];
      back[2] = -n[2];
      light_vertex(c, 1, v->eye, back, v->color[1], sep ? v->spec[1] : NULL);
    }
  } else {
    memcpy(v->color[0], c->a.color, sizeof v->color[0]);
    if (c->sec_on) {
      /* GL_COLOR_SUM without lighting: the current secondary color. */
      memcpy(v->spec[0], c->a.color2, sizeof v->spec[0]);
      memcpy(v->spec[1], c->a.color2, sizeof v->spec[1]);
    }
  }
  if (c->tex_coords) {
    unsigned m = c->tex_coords;
    int u;
    for (u = 0; m; u++, m >>= 1)
      if (m & 1) tex_coords(c, u, obj, v->eye, n, v->tex[u]);
  }
  if (c->fp) {
    /* The fog coordinate of a fragment program, and the fog of its
     * fog option. */
    GLenum mode = sgl_program_fog(c->fp);
    v->fogc = c->a.fog_source == GL_FOG_COORDINATE ? c->a.fog_coord : v->eye[2];
    if (v->fogc < 0.0f) v->fogc = -v->fogc;
    v->fog = mode ? sgl_fog_of(c, mode, v->fogc) : 1.0f;
  } else {
    v->fog = c->a.enabled[SGL_FOG] ? fog_factor(c, v->eye) : 1.0f;
  }
  v->edge = c->a.edge;
  v->clipmask = clip_mask(c, v);
}

/* Computes the window coordinates of a vertex that is in the view
 * volume. */
void sgl_compute_window(sgl_context *c, sgl_vertex *v) {
  GLfloat iw = v->clip[3] != 0.0f ? 1.0f / v->clip[3] : 1.0f;
  const GLint *vp = c->a.viewport;
  GLfloat zs = (GLfloat)(c->a.depth_far - c->a.depth_near) * 0.5f;
  GLfloat zb = (GLfloat)(c->a.depth_far + c->a.depth_near) * 0.5f;
  v->win[0] = (v->clip[0] * iw + 1.0f) * (GLfloat)vp[2] * 0.5f + (GLfloat)vp[0];
  v->win[1] = (v->clip[1] * iw + 1.0f) * (GLfloat)vp[3] * 0.5f + (GLfloat)vp[1];
  v->win[2] = v->clip[2] * iw * zs + zb;
  v->win[3] = iw;
}

/* Gives the signed distance of v from clip plane bit (positive inside). */
static GLfloat plane_dist(const sgl_context *c, const sgl_vertex *v, unsigned bit) {
  switch (bit) {
    case CLIP_LEFT: return v->clip[3] + v->clip[0];
    case CLIP_RIGHT: return v->clip[3] - v->clip[0];
    case CLIP_BOTTOM: return v->clip[3] + v->clip[1];
    case CLIP_TOP: return v->clip[3] - v->clip[1];
    case CLIP_NEAR: return v->clip[3] + v->clip[2];
    case CLIP_FAR: return v->clip[3] - v->clip[2];
    default: {
      int i = 0;
      while ((unsigned)(CLIP_USER0 << i) != bit) i++;
      return user_dist(c, v, i);
    }
  }
}

/* Gives a new vertex of the clipping buffer, growing it, or NULL. */
static sgl_vertex *new_clip_vertex(sgl_context *c) {
  if (c->nclip >= c->maxclip) return NULL;
  return &c->clipverts[c->nclip++];
}

/* Makes sure the clipping buffer has space for n vertices. Pointers
 * into the buffer stay good, as the buffer is only grown between
 * primitives. */
static int reserve_clip(sgl_context *c, int n) {
  if (n <= c->maxclip) return 1;
  {
    sgl_vertex *p = (sgl_vertex *)realloc(c->clipverts, (size_t)n * sizeof(sgl_vertex));
    if (!p) return 0;
    c->clipverts = p;
    c->maxclip = n;
  }
  return 1;
}

/* Sets out to the vertex at t from a to b. */
static void lerp_vertex(const sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, GLfloat t,
                        sgl_vertex *out) {
  int i, u;
  unsigned m;
  for (i = 0; i < 4; i++) {
    out->clip[i] = a->clip[i] + (b->clip[i] - a->clip[i]) * t;
    out->color[0][i] = a->color[0][i] + (b->color[0][i] - a->color[0][i]) * t;
    out->eye[i] = a->eye[i] + (b->eye[i] - a->eye[i]) * t;
  }
  for (u = 0, m = c->tex_coords; m; u++, m >>= 1)
    if (m & 1)
      for (i = 0; i < 4; i++) out->tex[u][i] = a->tex[u][i] + (b->tex[u][i] - a->tex[u][i]) * t;
  if (c->two_sided)
    for (i = 0; i < 4; i++) out->color[1][i] = a->color[1][i] + (b->color[1][i] - a->color[1][i]) * t;
  if (c->sec_on)
    for (i = 0; i < 3; i++) {
      out->spec[0][i] = a->spec[0][i] + (b->spec[0][i] - a->spec[0][i]) * t;
      if (c->two_sided) out->spec[1][i] = a->spec[1][i] + (b->spec[1][i] - a->spec[1][i]) * t;
    }
  if (c->clip_user && clip_dist(c))
    for (i = 0; i < SGL_MAX_CLIP_PLANES; i++) out->cdist[i] = a->cdist[i] + (b->cdist[i] - a->cdist[i]) * t;
  if (c->vp && sgl_program_varyings(c->vp))
    for (u = 0; u < SGL_MAX_VARYINGS; u++)
      for (i = 0; i < 4; i++) out->var[u][i] = a->var[u][i] + (b->var[u][i] - a->var[u][i]) * t;
  out->fog = a->fog + (b->fog - a->fog) * t;
  out->fogc = a->fogc + (b->fogc - a->fogc) * t;
  out->psize = a->psize + (b->psize - a->psize) * t;
  out->edge = a->edge;
  out->clipmask = clip_mask(c, out);
}

/* Clips the polygon in[0..n-1] by each plane in mask. Gives the number
 * of vertices in out, which holds pointers to in's vertices or to new
 * vertices of the clipping buffer. */
static int clip_polygon(sgl_context *c, sgl_vertex **in, int n, unsigned mask, sgl_vertex **out) {
  sgl_vertex **src = in, **dst;
  sgl_vertex *bufa[64 + 16], *bufb[64 + 16];
  sgl_vertex **tmp_a = n + 16 <= 80 ? bufa : (sgl_vertex **)malloc((size_t)(n + 16) * sizeof(void *));
  sgl_vertex **tmp_b = n + 16 <= 80 ? bufb : (sgl_vertex **)malloc((size_t)(n + 16) * sizeof(void *));
  unsigned bit;
  int count = n, i;
  if (!tmp_a || !tmp_b) {
    if (tmp_a != bufa) free(tmp_a);
    if (tmp_b != bufb) free(tmp_b);
    return 0;
  }
  dst = tmp_a;
  for (bit = 1; bit <= (CLIP_USER0 << (SGL_MAX_CLIP_PLANES - 1)) && count >= 3; bit <<= 1) {
    int k = 0;
    if (!(mask & bit)) continue;
    for (i = 0; i < count; i++) {
      sgl_vertex *a = src[i], *b = src[(i + 1) % count];
      GLfloat da = plane_dist(c, a, bit), db = plane_dist(c, b, bit);
      if (da >= 0.0f) dst[k++] = a;
      if ((da >= 0.0f) != (db >= 0.0f)) {
        sgl_vertex *nv = new_clip_vertex(c);
        if (!nv) continue;
        lerp_vertex(c, a, b, da / (da - db), nv);
        /* A new edge along the clip plane is drawn in line mode only when
         * the edge it cuts is drawn. */
        nv->edge = da >= 0.0f ? a->edge : GL_TRUE;
        dst[k++] = nv;
      }
    }
    count = k;
    src = dst;
    dst = dst == tmp_a ? tmp_b : tmp_a;
  }
  for (i = 0; i < count; i++) out[i] = src[i];
  if (tmp_a != bufa) free(tmp_a);
  if (tmp_b != bufb) free(tmp_b);
  return count < 3 ? 0 : count;
}

/* Draws the outline of a polygon (GL_LINE mode), side gives the color. */
static void outline(sgl_context *c, sgl_vertex **v, int n, int side, const GLfloat *flat) {
  int i;
  int offset = c->a.enabled[SGL_POLYGON_OFFSET_LINE];
  for (i = 0; i < n; i++)
    if (v[i]->edge) sgl_raster_line(c, v[i], v[(i + 1) % n], side, flat, offset ? 1.0f : 0.0f);
}

/* Draws a polygon of n vertices (in the order of the primitive). The
 * vertex provoking gives the color of flat shading. See sgl.h. */
void sgl_draw_polygon(sgl_context *c, sgl_vertex **v, int n, int provoking) {
  sgl_vertex *small[80];
  sgl_vertex **p = v;
  unsigned all_and = ~0u, all_or = 0;
  GLfloat area = 0.0f;
  int i, side, front, mode;
  const GLfloat *flat = NULL;
  sgl_vertex *prov = v[provoking];
  for (i = 0; i < n; i++) {
    all_and &= v[i]->clipmask;
    all_or |= v[i]->clipmask;
  }
  if (all_and) return; /* all outside one plane */
  c->nclip = 0;
  if (all_or) {
    if (!reserve_clip(c, n + 32)) return;
    p = n + 16 <= 80 ? small : (sgl_vertex **)malloc((size_t)(n + 16) * sizeof(void *));
    if (!p) return;
    n = clip_polygon(c, v, n, all_or, p);
    if (n < 3) {
      if (p != small) free(p);
      return;
    }
  }
  for (i = 0; i < n; i++) sgl_compute_window(c, p[i]);
  for (i = 0; i < n; i++) {
    const sgl_vertex *a = p[i], *b = p[(i + 1) % n];
    area += a->win[0] * b->win[1] - b->win[0] * a->win[1];
  }
  front = (area > 0.0f) == (c->a.front_face == GL_CCW);
  if (area == 0.0f) goto done;
  if (c->a.enabled[SGL_CULL_FACE]) {
    if (c->a.cull_face == GL_FRONT_AND_BACK) goto done;
    if (front && c->a.cull_face == GL_FRONT) goto done;
    if (!front && c->a.cull_face == GL_BACK) goto done;
  }
  side = (!front && c->two_sided) ? 1 : 0;
  c->prov_vertex = prov;
  if (c->a.shade_model == GL_FLAT) {
    flat = prov->color[side];
    c->flat_spec = prov->spec[side];
  }
  mode = c->a.polygon_mode[front ? 0 : 1];
  c->back_facing = !front;
  if (c->render_mode != GL_RENDER) {
    sgl_feedback_polygon(c, p, n, side, flat, (GLenum)mode);
  } else if (mode == GL_FILL) {
    GLfloat off = c->a.enabled[SGL_POLYGON_OFFSET_FILL] ? 1.0f : 0.0f;
    for (i = 1; i + 1 < n; i++) sgl_raster_triangle(c, p[0], p[i], p[i + 1], side, flat, off);
  } else if (mode == GL_LINE) {
    outline(c, p, n, side, flat);
  } else {
    for (i = 0; i < n; i++)
      if (p[i]->edge) sgl_raster_point(c, p[i], side, c->a.enabled[SGL_POLYGON_OFFSET_POINT] ? 1.0f : 0.0f);
  }
done:
  c->back_facing = 0;
  if (p != v && p != small) free(p);
}

/* Draws a line from a to b; the vertex provoking (0 for a, 1 for b)
 * gives the color of flat shading. */
void sgl_draw_line(sgl_context *c, sgl_vertex *a, sgl_vertex *b, int provoking) {
  sgl_vertex ca, cb;
  const GLfloat *flat = NULL;
  GLfloat t0 = 0.0f, t1 = 1.0f;
  unsigned m = a->clipmask | b->clipmask, bit;
  if (a->clipmask & b->clipmask) return;
  c->prov_vertex = provoking ? b : a;
  if (c->a.shade_model == GL_FLAT) {
    flat = (provoking ? b : a)->color[0];
    c->flat_spec = (provoking ? b : a)->spec[0];
  }
  if (m) {
    for (bit = 1; bit <= (CLIP_USER0 << (SGL_MAX_CLIP_PLANES - 1)); bit <<= 1) {
      GLfloat da, db, t;
      if (!(m & bit)) continue;
      da = plane_dist(c, a, bit);
      db = plane_dist(c, b, bit);
      if (da < 0.0f && db < 0.0f) return;
      if (da < 0.0f) {
        t = da / (da - db);
        if (t > t0) t0 = t;
      } else if (db < 0.0f) {
        t = da / (da - db);
        if (t < t1) t1 = t;
      }
      if (t0 > t1) return;
    }
    lerp_vertex(c, a, b, t0, &ca);
    lerp_vertex(c, a, b, t1, &cb);
    a = &ca;
    b = &cb;
  }
  sgl_compute_window(c, a);
  sgl_compute_window(c, b);
  if (c->render_mode != GL_RENDER)
    sgl_feedback_line(c, a, b, flat);
  else
    sgl_raster_line(c, a, b, 0, flat, 0.0f);
}

/* Draws a point. */
void sgl_draw_point(sgl_context *c, sgl_vertex *a) {
  if (a->clipmask) return;
  sgl_compute_window(c, a);
  if (c->render_mode == GL_SELECT) {
    sgl_select_hit(c, a->win[2]);
  } else if (c->render_mode == GL_FEEDBACK) {
    sgl_feedback_token(c, (GLfloat)GL_POINT_TOKEN);
    sgl_feedback_vertex(c, a, a->color[0]);
  } else {
    sgl_raster_point(c, a, 0, 0.0f);
  }
}

/* glBegin: starts a primitive. */
void APIENTRY sgl_Begin(GLenum mode) {
  sgl_context *c = sgl_ctx;
  int i;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (mode > GL_POLYGON) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (!sgl_xfb_mode_ok(c, mode)) {
    /* OpenGL 3.0: the mode does not agree with transform feedback. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (!sgl_fb_ready(c)) return;
  if (!sgl_program_begin(c)) {
    /* A program is on, but it is not valid. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  sgl_update_matrices(c);
  c->lit = c->a.enabled[SGL_LIGHTING];
  /* The secondary color: of the lighting with GL_SEPARATE_SPECULAR_COLOR,
   * or the current one with GL_COLOR_SUM and no lighting. */
  c->sec_on = !c->index_mode && (c->lit ? c->a.color_control == GL_SEPARATE_SPECULAR_COLOR
                                         : c->a.enabled[SGL_COLOR_SUM]);
  c->point_atten = c->a.point_atten[0] != 1.0f || c->a.point_atten[1] != 0.0f ||
                   c->a.point_atten[2] != 0.0f;
  c->clip_user = 0;
  for (i = 0; i < SGL_MAX_CLIP_PLANES; i++)
    if (c->a.enabled[SGL_CLIP_PLANE0 + i]) c->clip_user |= 1u << i;
  c->need_normal = 0;
  c->need_eye = c->lit || c->a.enabled[SGL_FOG] || c->clip_user || c->point_atten;
  /* The units with a texture on need texture coordinates; feedback
   * needs those of unit 0. */
  c->tex_units = sgl_texture_units(c);
  c->tex_coords = c->tex_units;
  sgl_palette_sync(c);
  if (c->render_mode == GL_FEEDBACK && !c->index_mode) c->tex_coords |= 1u;
  {
    int u;
    for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
      if (!(c->tex_coords & (1u << u))) continue;
      for (i = 0; i < 4; i++) {
        GLenum gm = c->a.unit[u].gen_mode[i];
        if (!c->a.enabled[SGL_UCAP(u, SGL_U_GEN_S + i)]) continue;
        if (gm != GL_OBJECT_LINEAR) c->need_eye = 1;
        if (gm == GL_SPHERE_MAP || gm == GL_NORMAL_MAP || gm == GL_REFLECTION_MAP) c->need_normal = 1;
      }
    }
  }
  c->two_sided = c->lit && c->a.two_side;
  if (c->vp) {
    /* The vertex program replaces the lighting and the texture
     * coordinates: the vertices have all the outputs. The user clip
     * planes are on only with ARB_position_invariant, gl_ClipVertex or
     * gl_ClipDistance. */
    c->lit = 0;
    c->need_normal = 0;
    c->sec_on = !c->index_mode;
    c->tex_coords = (1u << SGL_MAX_TEXTURE_UNITS) - 1u;
    if (!sgl_program_invariant(c->vp) && !sgl_program_writes(c->vp, SGL_VP_OUT_CLIPV) && !clip_dist(c))
      c->clip_user = 0;
    c->need_eye = c->clip_user != 0;
    c->point_atten = 0;
    c->two_sided = c->a.enabled[SGL_VERTEX_PROGRAM_TWO_SIDE];
  }
  if (c->fp) {
    /* The fragment program can read all the texture coordinates, the
     * secondary color and the fog coordinate. */
    c->tex_coords = (1u << SGL_MAX_TEXTURE_UNITS) - 1u;
    c->sec_on = !c->index_mode;
    if (!c->vp) c->need_eye = 1;
  }
  if (c->lit || c->need_normal) sgl_update_inverse(c);
  if (c->lit) {
    /* The lights that are on can change between primitives. */
    c->light_dirty = 1;
  }
  c->prim = mode;
  c->nverts = 0;
  c->line_reset = 1;
}

/* Sends a point, a line or a triangle (n vertices at v) to transform
 * feedback and to the primitive query, before clipping. Tells if the
 * renderer draws it: not with GL_RASTERIZER_DISCARD. */
static int capture(sgl_context *c, sgl_vertex *const *v, int n) {
  if (c->xfb.active || c->prim_query[0]) sgl_xfb_primitive(c, v, n);
  return !c->a.enabled[SGL_RASTERIZER_DISCARD];
}

/* Captures and draws a point (see capture). */
static void emit_point(sgl_context *c, sgl_vertex *a) {
  if (capture(c, &a, 1)) sgl_draw_point(c, a);
}

/* Captures and draws a line from a to b (see capture). */
static void emit_line(sgl_context *c, sgl_vertex *a, sgl_vertex *b) {
  sgl_vertex *p[2];
  p[0] = a;
  p[1] = b;
  if (capture(c, p, 2)) sgl_draw_line(c, a, b, 1);
}

/* Captures a polygon of n vertices as the triangles of a fan, and draws
 * it (see capture). */
static void emit_polygon(sgl_context *c, sgl_vertex **v, int n, int provoking) {
  int draw = 1, i;
  for (i = 1; i + 1 < n; i++) {
    sgl_vertex *t[3];
    t[0] = v[0];
    t[1] = v[i];
    t[2] = v[i + 1];
    draw = capture(c, t, 3);
  }
  if (draw) sgl_draw_polygon(c, v, n, provoking);
}

/* Draws the vertices of the primitive that glEnd ends. */
static void assemble(sgl_context *c) {
  sgl_vertex *v = c->verts;
  sgl_vertex *p[4];
  int n = c->nverts, i;
  switch (c->prim) {
    case GL_POINTS:
      for (i = 0; i < n; i++) emit_point(c, &v[i]);
      break;
    case GL_LINES:
      for (i = 0; i + 1 < n; i += 2) {
        c->line_reset = 1;
        emit_line(c, &v[i], &v[i + 1]);
      }
      break;
    case GL_LINE_STRIP:
    case GL_LINE_LOOP:
      for (i = 0; i + 1 < n; i++) emit_line(c, &v[i], &v[i + 1]);
      if (c->prim == GL_LINE_LOOP && n > 2) emit_line(c, &v[n - 1], &v[0]);
      break;
    case GL_TRIANGLES:
      for (i = 0; i + 2 < n; i += 3) {
        p[0] = &v[i];
        p[1] = &v[i + 1];
        p[2] = &v[i + 2];
        emit_polygon(c, p, 3, 2);
      }
      break;
    case GL_TRIANGLE_STRIP:
      for (i = 0; i + 2 < n; i++) {
        if (i & 1) {
          p[0] = &v[i + 1];
          p[1] = &v[i];
          p[2] = &v[i + 2];
        } else {
          p[0] = &v[i];
          p[1] = &v[i + 1];
          p[2] = &v[i + 2];
        }
        emit_polygon(c, p, 3, 2);
      }
      break;
    case GL_TRIANGLE_FAN:
      for (i = 1; i + 1 < n; i++) {
        p[0] = &v[0];
        p[1] = &v[i];
        p[2] = &v[i + 1];
        emit_polygon(c, p, 3, 2);
      }
      break;
    case GL_QUADS:
      for (i = 0; i + 3 < n; i += 4) {
        p[0] = &v[i];
        p[1] = &v[i + 1];
        p[2] = &v[i + 2];
        p[3] = &v[i + 3];
        emit_polygon(c, p, 4, 3);
      }
      break;
    case GL_QUAD_STRIP:
      for (i = 0; i + 3 < n; i += 2) {
        p[0] = &v[i];
        p[1] = &v[i + 1];
        p[2] = &v[i + 3];
        p[3] = &v[i + 2];
        emit_polygon(c, p, 4, 2);
      }
      break;
    case GL_POLYGON:
      if (n >= 3) {
        sgl_vertex *small[64];
        sgl_vertex **pp = n <= 64 ? small : (sgl_vertex **)malloc((size_t)n * sizeof(void *));
        if (!pp) break;
        for (i = 0; i < n; i++) pp[i] = &v[i];
        emit_polygon(c, pp, n, 0);
        if (pp != small) free(pp);
      }
      break;
    default:
      break;
  }
}

/* glEnd: draws the primitive that glBegin started. */
void APIENTRY sgl_End(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim == SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  /* OpenGL 3.0: conditional rendering can discard the primitive. */
  if (c->render_mode != GL_RENDER || (c->color && !sgl_cond_discard(c))) assemble(c);
  c->prim = SGL_NO_PRIM;
  c->nverts = 0;
}

/* glVertex4f: adds a vertex to the primitive. */
void APIENTRY sgl_Vertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  sgl_context *c = sgl_ctx;
  GLfloat obj[4];
  if (c->prim == SGL_NO_PRIM) return;
  if (c->nverts >= c->maxverts) {
    int n = c->maxverts ? c->maxverts * 2 : 64;
    sgl_vertex *p = (sgl_vertex *)realloc(c->verts, (size_t)n * sizeof(sgl_vertex));
    if (!p) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    c->verts = p;
    c->maxverts = n;
  }
  obj[0] = x;
  obj[1] = y;
  obj[2] = z;
  obj[3] = w;
  sgl_transform_vertex(c, obj, &c->verts[c->nverts++]);
}

/* Applies the current color to the material when GL_COLOR_MATERIAL is on. */
static void color_material(sgl_context *c) {
  int side;
  for (side = 0; side < 2; side++) {
    sgl_material *m = &c->a.material[side];
    if (side == 0 && c->a.color_material_face == GL_BACK) continue;
    if (side == 1 && c->a.color_material_face == GL_FRONT) continue;
    switch (c->a.color_material_mode) {
      case GL_AMBIENT: memcpy(m->ambient, c->a.color, sizeof m->ambient); break;
      case GL_DIFFUSE: memcpy(m->diffuse, c->a.color, sizeof m->diffuse); break;
      case GL_SPECULAR: memcpy(m->specular, c->a.color, sizeof m->specular); break;
      case GL_EMISSION: memcpy(m->emission, c->a.color, sizeof m->emission); break;
      default:
        memcpy(m->ambient, c->a.color, sizeof m->ambient);
        memcpy(m->diffuse, c->a.color, sizeof m->diffuse);
        break;
    }
  }
  c->light_dirty = 1;
}

/* glColor4f: sets the current color. */
void APIENTRY sgl_Color4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  sgl_context *c = sgl_ctx;
  c->a.color[0] = r;
  c->a.color[1] = g;
  c->a.color[2] = b;
  c->a.color[3] = a;
  if (c->a.enabled[SGL_COLOR_MATERIAL]) color_material(c);
}

/* glSecondaryColor3f (OpenGL 1.4): sets the current secondary color. */
void APIENTRY sgl_SecondaryColor3f(GLfloat r, GLfloat g, GLfloat b) {
  GLfloat *v = sgl_ctx->a.color2;
  v[0] = r;
  v[1] = g;
  v[2] = b;
}

/* glFogCoordf (OpenGL 1.4): sets the current fog coordinate. */
void APIENTRY sgl_FogCoordf(GLfloat coord) { sgl_ctx->a.fog_coord = coord; }

/* glNormal3f: sets the current normal. */
void APIENTRY sgl_Normal3f(GLfloat x, GLfloat y, GLfloat z) {
  GLfloat *n = sgl_ctx->a.normal;
  n[0] = x;
  n[1] = y;
  n[2] = z;
}

/* glTexCoord4f: sets the current texture coordinates of texture unit
 * 0. */
void APIENTRY sgl_TexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q) {
  GLfloat *v = sgl_ctx->a.tex[0];
  v[0] = s;
  v[1] = t;
  v[2] = r;
  v[3] = q;
}

/* glEdgeFlag: sets the current edge flag. */
void APIENTRY sgl_EdgeFlag(GLboolean flag) { sgl_ctx->a.edge = flag; }

/* glRectf: draws a rectangle in the plane z = 0. */
void APIENTRY sgl_Rectf(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2) {
  sgl_Begin(GL_POLYGON);
  sgl_Vertex4f(x1, y1, 0.0f, 1.0f);
  sgl_Vertex4f(x2, y1, 0.0f, 1.0f);
  sgl_Vertex4f(x2, y2, 0.0f, 1.0f);
  sgl_Vertex4f(x1, y2, 0.0f, 1.0f);
  sgl_End();
}

/* glRasterPos4f: sets the raster position, its color and its texture
 * coordinates. */
void APIENTRY sgl_RasterPos4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  sgl_context *c = sgl_ctx;
  sgl_vertex v;
  GLfloat obj[4];
  int i, vp_on;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  sgl_Begin(GL_POINTS);
  if (c->prim == SGL_NO_PRIM) return; /* a program that is not valid */
  c->prim = SGL_NO_PRIM;
  obj[0] = x;
  obj[1] = y;
  obj[2] = z;
  obj[3] = w;
  c->need_eye = 1;
  sgl_transform_vertex(c, obj, &v);
  vp_on = c->vp != NULL;
  if (v.clipmask & 0x3F) {
    c->a.raster_valid = GL_FALSE;
    return;
  }
  sgl_compute_window(c, &v);
  c->a.raster_valid = GL_TRUE;
  for (i = 0; i < 3; i++) c->a.raster_pos[i] = v.win[i];
  c->a.raster_pos[3] = v.clip[3];
  if (c->index_mode) {
    c->a.raster_index = v.color[0][0];
  } else {
    memcpy(c->a.raster_color, v.color[0], sizeof c->a.raster_color);
    /* OpenGL 2.1: the secondary color of the vertex. Lighting without
     * the separate specular color gives 0. */
    if (vp_on || (c->lit && c->sec_on && c->a.color_control == GL_SEPARATE_SPECULAR_COLOR))
      memcpy(c->a.raster_sec, v.spec[0], sizeof v.spec[0]);
    else if (c->lit)
      memset(c->a.raster_sec, 0, sizeof v.spec[0]);
    else
      memcpy(c->a.raster_sec, c->a.color2, sizeof v.spec[0]);
    c->a.raster_sec[3] = 1.0f;
  }
  /* A vertex program gives the texture coordinates. */
  if (vp_on)
    memcpy(c->a.raster_tex, v.tex, sizeof c->a.raster_tex);
  else
    memcpy(c->a.raster_tex, c->a.tex, sizeof c->a.raster_tex);
  c->a.raster_distance = sqrtf(v.eye[0] * v.eye[0] + v.eye[1] * v.eye[1] + v.eye[2] * v.eye[2]);
}

/* glWindowPos3f (OpenGL 1.4): sets the raster position in window
 * coordinates, without the transformation, the lighting and the
 * clipping. z is mapped by the depth range. */
void APIENTRY sgl_WindowPos3f(GLfloat x, GLfloat y, GLfloat z) {
  sgl_context *c = sgl_ctx;
  GLfloat n = (GLfloat)c->a.depth_near, f = (GLfloat)c->a.depth_far;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->a.raster_valid = GL_TRUE;
  c->a.raster_pos[0] = x;
  c->a.raster_pos[1] = y;
  c->a.raster_pos[2] = n + sgl_clamp01(z) * (f - n);
  c->a.raster_pos[3] = 1.0f;
  if (c->index_mode) {
    c->a.raster_index = c->a.index;
  } else {
    memcpy(c->a.raster_color, c->a.color, sizeof c->a.raster_color);
    memcpy(c->a.raster_sec, c->a.color2, 3 * sizeof(GLfloat));
    c->a.raster_sec[3] = 1.0f;
  }
  memcpy(c->a.raster_tex, c->a.tex, sizeof c->a.raster_tex);
  c->a.raster_distance = c->a.fog_source == GL_FOG_COORDINATE ? c->a.fog_coord : 0.0f;
}

/* Gives the sides (bit 0 front, bit 1 back) of a face of glMaterial,
 * or 0 for an invalid face. */
static int faces(GLenum face) {
  switch (face) {
    case GL_FRONT: return 1;
    case GL_BACK: return 2;
    case GL_FRONT_AND_BACK: return 3;
    default: return 0;
  }
}

/* glMaterialfv: sets a parameter of the material of one or both sides. */
void APIENTRY sgl_Materialfv(GLenum face, GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  int sides = faces(face), side;
  if (!sides) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (side = 0; side < 2; side++) {
    sgl_material *m = &c->a.material[side];
    if (!(sides & (1 << side))) continue;
    switch (pname) {
      case GL_AMBIENT: memcpy(m->ambient, params, sizeof m->ambient); break;
      case GL_DIFFUSE: memcpy(m->diffuse, params, sizeof m->diffuse); break;
      case GL_SPECULAR: memcpy(m->specular, params, sizeof m->specular); break;
      case GL_EMISSION: memcpy(m->emission, params, sizeof m->emission); break;
      case GL_SHININESS:
        m->shininess = params[0] < 0.0f ? 0.0f : (params[0] > 128.0f ? 128.0f : params[0]);
        sgl_material_changed(m);
        break;
      case GL_AMBIENT_AND_DIFFUSE:
        memcpy(m->ambient, params, sizeof m->ambient);
        memcpy(m->diffuse, params, sizeof m->diffuse);
        break;
      case GL_COLOR_INDEXES: memcpy(m->indexes, params, sizeof m->indexes); break;
      default: sgl_error(GL_INVALID_ENUM); return;
    }
  }
  c->light_dirty = 1;
}

/* glGetMaterialfv: gives a parameter of the material of one side. */
void APIENTRY sgl_GetMaterialfv(GLenum face, GLenum pname, GLfloat *params) {
  const sgl_material *m = &sgl_ctx->a.material[face == GL_BACK ? 1 : 0];
  switch (pname) {
    case GL_AMBIENT: memcpy(params, m->ambient, sizeof m->ambient); break;
    case GL_DIFFUSE: memcpy(params, m->diffuse, sizeof m->diffuse); break;
    case GL_SPECULAR: memcpy(params, m->specular, sizeof m->specular); break;
    case GL_EMISSION: memcpy(params, m->emission, sizeof m->emission); break;
    case GL_SHININESS: params[0] = m->shininess; break;
    case GL_COLOR_INDEXES: memcpy(params, m->indexes, sizeof m->indexes); break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetMaterialiv: gives a parameter of the material of one side as
 * integers. */
void APIENTRY sgl_GetMaterialiv(GLenum face, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i, n = sgl_pname_count(pname);
  sgl_GetMaterialfv(face, pname, f);
  for (i = 0; i < n; i++)
    params[i] = sgl_pname_is_color(pname) ? (GLint)(f[i] * 2147483647.0f) : (GLint)f[i];
}

/* glLightfv: sets a parameter of a light. Positions and directions are
 * changed to eye coordinates by the current modelview matrix. */
void APIENTRY sgl_Lightfv(GLenum light, GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  sgl_light *l;
  if (light < GL_LIGHT0 || light >= GL_LIGHT0 + SGL_MAX_LIGHTS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  l = &c->a.light[light - GL_LIGHT0];
  switch (pname) {
    case GL_AMBIENT: memcpy(l->ambient, params, sizeof l->ambient); break;
    case GL_DIFFUSE: memcpy(l->diffuse, params, sizeof l->diffuse); break;
    case GL_SPECULAR: memcpy(l->specular, params, sizeof l->specular); break;
    case GL_POSITION:
      sgl_matrix_apply(c->modelview.top, params, l->position);
      break;
    case GL_SPOT_DIRECTION: {
      const GLfloat *m = c->modelview.top->m;
      GLfloat d[3];
      d[0] = m[0] * params[0] + m[4] * params[1] + m[8] * params[2];
      d[1] = m[1] * params[0] + m[5] * params[1] + m[9] * params[2];
      d[2] = m[2] * params[0] + m[6] * params[1] + m[10] * params[2];
      {
        GLfloat len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len > 0.0f) {
          d[0] /= len;
          d[1] /= len;
          d[2] /= len;
        }
      }
      memcpy(l->spot_dir, d, sizeof d);
      break;
    }
    case GL_SPOT_EXPONENT: l->spot_exponent = params[0]; break;
    case GL_SPOT_CUTOFF: l->spot_cutoff = params[0]; break;
    case GL_CONSTANT_ATTENUATION: l->attenuation[0] = params[0]; break;
    case GL_LINEAR_ATTENUATION: l->attenuation[1] = params[0]; break;
    case GL_QUADRATIC_ATTENUATION: l->attenuation[2] = params[0]; break;
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  sgl_light_changed(l);
  c->light_dirty = 1;
}

/* glGetLightfv: gives a parameter of a light. */
void APIENTRY sgl_GetLightfv(GLenum light, GLenum pname, GLfloat *params) {
  const sgl_light *l;
  if (light < GL_LIGHT0 || light >= GL_LIGHT0 + SGL_MAX_LIGHTS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  l = &sgl_ctx->a.light[light - GL_LIGHT0];
  switch (pname) {
    case GL_AMBIENT: memcpy(params, l->ambient, sizeof l->ambient); break;
    case GL_DIFFUSE: memcpy(params, l->diffuse, sizeof l->diffuse); break;
    case GL_SPECULAR: memcpy(params, l->specular, sizeof l->specular); break;
    case GL_POSITION: memcpy(params, l->position, sizeof l->position); break;
    case GL_SPOT_DIRECTION: memcpy(params, l->spot_dir, sizeof l->spot_dir); break;
    case GL_SPOT_EXPONENT: params[0] = l->spot_exponent; break;
    case GL_SPOT_CUTOFF: params[0] = l->spot_cutoff; break;
    case GL_CONSTANT_ATTENUATION: params[0] = l->attenuation[0]; break;
    case GL_LINEAR_ATTENUATION: params[0] = l->attenuation[1]; break;
    case GL_QUADRATIC_ATTENUATION: params[0] = l->attenuation[2]; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glGetLightiv: gives a parameter of a light as integers. */
void APIENTRY sgl_GetLightiv(GLenum light, GLenum pname, GLint *params) {
  GLfloat f[4];
  int i, n = sgl_pname_count(pname);
  sgl_GetLightfv(light, pname, f);
  for (i = 0; i < n; i++)
    params[i] = sgl_pname_is_color(pname) ? (GLint)(f[i] * 2147483647.0f) : (GLint)f[i];
}

/* glLightModelfv: sets a parameter of the light model. */
void APIENTRY sgl_LightModelfv(GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  switch (pname) {
    case GL_LIGHT_MODEL_AMBIENT: memcpy(c->a.model_ambient, params, sizeof c->a.model_ambient); break;
    case GL_LIGHT_MODEL_LOCAL_VIEWER: c->a.local_viewer = params[0] != 0.0f; break;
    case GL_LIGHT_MODEL_TWO_SIDE: c->a.two_side = params[0] != 0.0f; break;
    case GL_LIGHT_MODEL_COLOR_CONTROL: {
      GLenum v = sgl_enum(params[0]);
      if (v != GL_SINGLE_COLOR && v != GL_SEPARATE_SPECULAR_COLOR) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      c->a.color_control = v;
      break;
    }
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  c->light_dirty = 1;
}

/* glColorMaterial: sets the material parameter that follows the color. */
void APIENTRY sgl_ColorMaterial(GLenum face, GLenum mode) {
  sgl_context *c = sgl_ctx;
  if (!faces(face)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.color_material_face = face;
  c->a.color_material_mode = mode;
  if (c->a.enabled[SGL_COLOR_MATERIAL]) color_material(c);
}

/* glFogfv: sets a parameter of the fog. */
void APIENTRY sgl_Fogfv(GLenum pname, const GLfloat *params) {
  sgl_context *c = sgl_ctx;
  switch (pname) {
    case GL_FOG_MODE: c->a.fog_mode = sgl_enum(params[0]); break;
    case GL_FOG_DENSITY: c->a.fog_density = params[0]; break;
    case GL_FOG_START: c->a.fog_start = params[0]; break;
    case GL_FOG_END: c->a.fog_end = params[0]; break;
    case GL_FOG_COLOR: {
      int i;
      for (i = 0; i < 4; i++) c->a.fog_color[i] = sgl_clamp01(params[i]);
      break;
    }
    case GL_FOG_INDEX: c->a.fog_index = params[0]; break;
    case GL_FOG_COORDINATE_SOURCE: {
      GLenum v = sgl_enum(params[0]);
      if (v != GL_FOG_COORDINATE && v != GL_FRAGMENT_DEPTH) {
        sgl_error(GL_INVALID_ENUM);
        break;
      }
      c->a.fog_source = v;
      break;
    }
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}
