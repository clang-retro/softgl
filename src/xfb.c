/* xfb.c - transform feedback of the software OpenGL (OpenGL 3.0,
 * GL_EXT_transform_feedback).
 *
 * The vertex stage keeps the output registers of each vertex of a
 * primitive that transform feedback captures (sgl_xfb_record). glEnd
 * cuts the primitive into points, lines or triangles, and each part
 * goes to sgl_xfb_primitive before clipping. Thus the buffers get the
 * vertices in the order of the primitive, with the values that the
 * vertex shader wrote.
 *
 * A primitive that does not fit in each buffer is not written, and the
 * primitives after it also are not written.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "sgl.h"

/* Gives the current context, and records GL_INVALID_OPERATION when the
 * call is between glBegin and glEnd. Gives NULL then. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* Gives the floats that varying x writes for each vertex. */
static int floats_of(const sgl_xfb_varying *x) { return x->nregs * x->comps; }

/* Keeps the captured output registers out of vertex v of the primitive
 * (see sgl.h). A vertex that is not in the primitive (as the vertex of
 * glRasterPos) is not kept. */
void sgl_xfb_record(sgl_context *c, const sgl_vertex *v, GLfloat (*out)[4]) {
  sgl_xfb *x = &c->xfb;
  ptrdiff_t k = v - c->verts;
  GLfloat *rec;
  int i, r;
  if (k < 0 || k >= c->maxverts) return;
  if (x->cap < c->maxverts) {
    GLfloat *p = (GLfloat *)realloc(x->rec, (size_t)c->maxverts * (size_t)x->floats * sizeof(GLfloat));
    if (!p) return;
    x->rec = p;
    x->cap = c->maxverts;
  }
  /* The position is the clip position of the vertex: a program with
   * ARB_position_invariant does not write the output. */
  memcpy(out[SGL_VP_OUT_HPOS], v->clip, sizeof v->clip);
  rec = x->rec + (size_t)k * (size_t)x->floats;
  for (i = 0; i < x->nvars; i++) {
    const sgl_xfb_varying *var = &x->vars[i];
    for (r = 0; r < var->nregs; r++, rec += var->comps)
      memcpy(rec, out[var->reg + r], (size_t)var->comps * sizeof(GLfloat));
  }
}

/* Writes the n vertices of v (a point, a line or a triangle) to the
 * buffers of transform feedback, and counts the primitive for the
 * queries (see sgl.h). */
void sgl_xfb_primitive(sgl_context *c, sgl_vertex *const *v, int n) {
  sgl_xfb *x = &c->xfb;
  int b, i, k;
  if (c->prim_query[0]) c->prim_query[0]->result++;
  if (!x->active || !x->rec) return;
  /* All of the primitive must fit in each buffer. */
  for (b = 0; b < x->nbufs; b++) {
    const sgl_buffer *buf = x->bind[b].buf;
    size_t stride = (size_t)(x->separate ? floats_of(&x->vars[b]) : x->floats) * sizeof(GLfloat);
    size_t need = (size_t)n * stride;
    if (!buf->data || x->at[b] + need > x->end[b] || x->at[b] + need > buf->size) return;
  }
  for (i = 0; i < n; i++) {
    ptrdiff_t vi = v[i] - c->verts;
    const GLfloat *rec;
    if (vi < 0 || vi >= x->cap) return;
    rec = x->rec + (size_t)vi * (size_t)x->floats;
    if (!x->separate) {
      size_t bytes = (size_t)x->floats * sizeof(GLfloat);
      memcpy(x->bind[0].buf->data + x->at[0], rec, bytes);
      x->at[0] += bytes;
      continue;
    }
    /* GL_SEPARATE_ATTRIBS: varying k goes to buffer k. */
    for (k = 0; k < x->nvars; k++) {
      size_t bytes = (size_t)floats_of(&x->vars[k]) * sizeof(GLfloat);
      memcpy(x->bind[k].buf->data + x->at[k], rec, bytes);
      x->at[k] += bytes;
      rec += floats_of(&x->vars[k]);
    }
  }
  if (c->prim_query[1]) c->prim_query[1]->result++;
}

/* Tells if glBegin can use mode while transform feedback is active:
 * the primitives of mode must become the primitives of the feedback. */
int sgl_xfb_mode_ok(const sgl_context *c, GLenum mode) {
  if (!c->xfb.active) return 1;
  switch (c->xfb.mode) {
    case GL_POINTS: return mode == GL_POINTS;
    case GL_LINES: return mode == GL_LINES || mode == GL_LINE_LOOP || mode == GL_LINE_STRIP;
    default: return mode >= GL_TRIANGLES && mode <= GL_POLYGON;
  }
}

/* Removes buffer b from the bindings of transform feedback of context c
 * (glDeleteBuffers). */
void sgl_xfb_unbind(sgl_context *c, const sgl_buffer *b) {
  int i;
  if (c->xfb.generic == b) sgl_buffer_set(&c->xfb.generic, NULL);
  for (i = 0; i < SGL_MAX_XFB_BUFFERS; i++)
    if (c->xfb.bind[i].buf == b) {
      sgl_buffer_set(&c->xfb.bind[i].buf, NULL);
      c->xfb.bind[i].offset = c->xfb.bind[i].size = 0;
    }
}

/* Frees the transform feedback state of context c. */
void sgl_xfb_free(sgl_context *c) {
  int i;
  sgl_buffer_set(&c->xfb.generic, NULL);
  for (i = 0; i < SGL_MAX_XFB_BUFFERS; i++) sgl_buffer_set(&c->xfb.bind[i].buf, NULL);
  free(c->xfb.rec);
  memset(&c->xfb, 0, sizeof c->xfb);
}

/* Binds buffer to binding point index of target, and to the generic
 * binding: all of the buffer from offset when size is 0. The caller
 * checks the range. */
static void bind_range(GLenum target, GLuint index, GLuint buffer, size_t offset, size_t size) {
  sgl_context *c = outside();
  sgl_xfb_binding *b;
  if (!c) return;
  if (target != GL_TRANSFORM_FEEDBACK_BUFFER) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (index >= SGL_MAX_XFB_BUFFERS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (c->xfb.active) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  /* glBindBuffer makes the buffer object of a new name. */
  sgl_BindBuffer(target, buffer);
  if (buffer && !c->xfb.generic) return;
  b = &c->xfb.bind[index];
  sgl_buffer_set(&b->buf, c->xfb.generic);
  b->offset = buffer ? offset : 0;
  b->size = buffer ? size : 0;
}

/* glBindBufferRange (OpenGL 3.0): binds a range of a buffer to a
 * binding point of transform feedback. offset and size must be
 * multiples of 4. */
void APIENTRY sgl_BindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
  if (buffer && (size <= 0 || offset < 0 || (offset & 3) || (size & 3))) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  bind_range(target, index, buffer, (size_t)offset, (size_t)size);
}

/* glBindBufferBase (OpenGL 3.0): binds all of a buffer to a binding
 * point of transform feedback. */
void APIENTRY sgl_BindBufferBase(GLenum target, GLuint index, GLuint buffer) {
  bind_range(target, index, buffer, 0, 0);
}

/* glBeginTransformFeedback (OpenGL 3.0): starts to capture the
 * varyings of the current program in the bound buffers. The primitives
 * of the draws must become primitives of primitiveMode. */
void APIENTRY sgl_BeginTransformFeedback(GLenum primitiveMode) {
  sgl_context *c = outside();
  sgl_xfb *x;
  int b;
  if (!c) return;
  x = &c->xfb;
  if (primitiveMode != GL_POINTS && primitiveMode != GL_LINES && primitiveMode != GL_TRIANGLES) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (x->active || !(x->nvars = sgl_glsl_xfb(c, &x->vars, &x->separate))) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  x->nbufs = x->separate ? x->nvars : 1;
  for (b = 0; b < x->nbufs; b++)
    if (!x->bind[b].buf) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  x->floats = 0;
  for (b = 0; b < x->nvars; b++) x->floats += floats_of(&x->vars[b]);
  /* The vertex records have a new size. */
  free(x->rec);
  x->rec = NULL;
  x->cap = 0;
  for (b = 0; b < x->nbufs; b++) {
    const sgl_xfb_binding *p = &x->bind[b];
    size_t end = p->size ? p->offset + p->size : p->buf->size;
    x->at[b] = p->offset;
    x->end[b] = end < p->buf->size ? end : p->buf->size;
  }
  x->mode = primitiveMode;
  x->active = 1;
}

/* glEndTransformFeedback (OpenGL 3.0): stops the capture. */
void APIENTRY sgl_EndTransformFeedback(void) {
  sgl_context *c = outside();
  if (!c) return;
  if (!c->xfb.active) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->xfb.active = 0;
  c->xfb.vars = NULL;
}
