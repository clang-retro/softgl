/* gl30.c - the vertex array objects and the conditional rendering of the
 * software OpenGL (OpenGL 3.0, GL_ARB_vertex_array_object and
 * GL_NV_conditional_render).
 *
 * The bound vertex array object is the vertex array state of the client
 * (sgl_client), thus the renderer reads the arrays as before. A bind
 * moves the arrays of the old object out of the client state into its
 * sgl_vao, and the arrays of the new object in. The references to the
 * buffers move with the arrays.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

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

/* Gives the vertex array object of a name, or NULL. */
static sgl_vao *find_vao(sgl_context *c, GLuint name) {
  sgl_vao *v;
  for (v = c->vaos[name & 15]; v; v = v->next)
    if (v->name == name) return v;
  return NULL;
}

/* Moves the arrays and the element buffer of the client state of c into
 * v. The client state keeps copies without references. */
static void move_out(sgl_context *c, sgl_vao *v) {
  sgl_array *arr[SGL_VAO_ARRAYS];
  int i, n = sgl_client_arrays(&c->c, arr);
  for (i = 0; i < n; i++) v->arrays[i] = *arr[i];
  v->element_buffer = c->c.element_buffer;
}

/* Moves the arrays and the element buffer of v into the client state of
 * c. v is then empty. */
static void move_in(sgl_context *c, sgl_vao *v) {
  sgl_array *arr[SGL_VAO_ARRAYS];
  int i, n = sgl_client_arrays(&c->c, arr);
  for (i = 0; i < n; i++) *arr[i] = v->arrays[i];
  c->c.element_buffer = v->element_buffer;
  memset(v->arrays, 0, sizeof v->arrays);
  v->element_buffer = NULL;
}

/* Lets go of the references to the buffers that v holds. */
static void release_vao(sgl_vao *v) {
  int i;
  for (i = 0; i < SGL_VAO_ARRAYS; i++) sgl_buffer_release(v->arrays[i].buf);
  sgl_buffer_release(v->element_buffer);
  memset(v->arrays, 0, sizeof v->arrays);
  v->element_buffer = NULL;
}

/* Binds vertex array object v (NULL for object 0) in c. */
static void bind_vao(sgl_context *c, sgl_vao *v) {
  if (c->vao == v) return;
  move_out(c, c->vao ? c->vao : &c->vao0);
  move_in(c, v ? v : &c->vao0);
  c->vao = v;
}

/* Frees the vertex array objects of context c, with their references.
 * The bound object is in the client state, which the caller frees. */
void sgl_vao_free_all(sgl_context *c) {
  int i;
  for (i = 0; i < 16; i++) {
    sgl_vao *v = c->vaos[i];
    while (v) {
      sgl_vao *next = v->next;
      release_vao(v);
      free(v);
      v = next;
    }
    c->vaos[i] = NULL;
  }
  release_vao(&c->vao0);
  c->vao = NULL;
}

/* glGenVertexArrays: makes n vertex array objects with the initial
 * state, and gives their names. */
void APIENTRY sgl_GenVertexArrays(GLsizei n, GLuint *arrays) {
  sgl_context *c = outside();
  sgl_client init;
  sgl_array *arr[SGL_VAO_ARRAYS];
  GLsizei i;
  int k, m;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  sgl_init_client(&init);
  m = sgl_client_arrays(&init, arr);
  for (i = 0; i < n; i++) {
    sgl_vao *v = (sgl_vao *)calloc(1, sizeof *v);
    if (!v) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    do {
      v->name = c->next_vao++;
    } while (v->name == 0 || find_vao(c, v->name));
    for (k = 0; k < m; k++) v->arrays[k] = *arr[k];
    v->next = c->vaos[v->name & 15];
    c->vaos[v->name & 15] = v;
    arrays[i] = v->name;
  }
}

/* glBindVertexArray: binds the vertex array object of a name. Name 0
 * is the object of the context. */
void APIENTRY sgl_BindVertexArray(GLuint array) {
  sgl_context *c = outside();
  sgl_vao *v = NULL;
  if (!c) return;
  if (array) {
    v = find_vao(c, array);
    if (!v) {
      /* Only the names of glGenVertexArrays have objects. */
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  }
  bind_vao(c, v);
}

/* glDeleteVertexArrays: deletes vertex array objects. When the bound
 * object is deleted, object 0 becomes bound. */
void APIENTRY sgl_DeleteVertexArrays(GLsizei n, const GLuint *arrays) {
  sgl_context *c = outside();
  GLsizei i;
  if (!c) return;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    sgl_vao *v = arrays[i] ? find_vao(c, arrays[i]) : NULL, **pp;
    if (!v) continue;
    if (c->vao == v) bind_vao(c, NULL);
    for (pp = &c->vaos[v->name & 15]; *pp; pp = &(*pp)->next)
      if (*pp == v) {
        *pp = v->next;
        break;
      }
    release_vao(v);
    free(v);
  }
}

/* glIsVertexArray: tells if a name has a vertex array object. */
GLboolean APIENTRY sgl_IsVertexArray(GLuint array) {
  sgl_context *c = outside();
  if (!c || !array) return GL_FALSE;
  return find_vao(c, array) ? GL_TRUE : GL_FALSE;
}

/* glBeginConditionalRender: until glEndConditionalRender, the commands
 * that draw do nothing when query id counted no samples. The result is
 * ready at once, thus all the modes wait for it. */
void APIENTRY sgl_BeginConditionalRender(GLuint id, GLenum mode) {
  sgl_context *c = outside();
  sgl_query *q;
  if (!c) return;
  if (mode != GL_QUERY_WAIT && mode != GL_QUERY_NO_WAIT && mode != GL_QUERY_BY_REGION_WAIT &&
      mode != GL_QUERY_BY_REGION_NO_WAIT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (q = c->queries[id & 15]; q; q = q->next)
    if (q->name == id) break;
  if (!id || !q) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (c->cond_query || c->query == q) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->cond_query = q;
}

/* glEndConditionalRender: ends the conditional rendering. */
void APIENTRY sgl_EndConditionalRender(void) {
  sgl_context *c = outside();
  if (!c) return;
  if (!c->cond_query) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->cond_query = NULL;
}
