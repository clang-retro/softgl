/* array.c - the vertex arrays of the software OpenGL (OpenGL 1.1 and
 * GL_EXT_vertex_array).
 *
 * glArrayElement, glDrawArrays and glDrawElements call glBegin, the
 * current value functions and glVertex through the current dispatch
 * table. Thus in a display list they are recorded as the vertices that
 * they give, as the specification tells.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "sgl.h"

/* Gives the size in bytes of one element of an array type, or 0. */
static int elem_size(GLenum type) {
  switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_HALF_FLOAT: return 2;
    case GL_INT: case GL_UNSIGNED_INT: case GL_FLOAT: case GL_FIXED: return 4;
    case GL_DOUBLE: return 8;
    default: return 0;
  }
}

/* Gives the value of the 16-bit float h (OpenGL 3.0 GL_HALF_FLOAT): 1
 * sign bit, 5 exponent bits and 10 fraction bits. */
GLfloat sgl_half_to_float(GLushort h) {
  uint32_t sign = (uint32_t)(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 1023u, bits;
  GLfloat v;
  if (e == 0) {
    /* Zero or a denormal: m * 2^-24. */
    v = (GLfloat)m * (1.0f / 16777216.0f);
    return sign ? -v : v;
  }
  /* The exponent bias changes from 15 to 127; 31 is infinity or NaN. */
  bits = sign | (e == 31 ? 0x7F800000u : (e + 112u) << 23) | (m << 13);
  memcpy(&v, &bits, sizeof v);
  return v;
}

/* Gives the 16-bit float nearest to v (the inverse of
 * sgl_half_to_float). A value too large becomes infinity, and a value
 * too small becomes a denormal or 0. */
GLushort sgl_float_to_half(GLfloat v) {
  uint32_t bits, sign, e, m;
  memcpy(&bits, &v, sizeof bits);
  sign = (bits >> 16) & 0x8000u;
  e = (bits >> 23) & 255u;
  m = bits & 0x7FFFFFu;
  if (e == 255) return (GLushort)(sign | 0x7C00u | (m ? 0x200u : 0)); /* infinity or NaN */
  if (e > 142) return (GLushort)(sign | 0x7C00u);                     /* too large */
  if (e < 113) {
    /* A denormal half: m * 2^-24, rounded to the nearest. */
    if (e < 102) return (GLushort)sign;
    m |= 0x800000u;
    return (GLushort)(sign | ((m + (1u << (125 - e)) ) >> (126 - e)));
  }
  /* Round the fraction to 10 bits; a carry goes into the exponent. */
  return (GLushort)(sign + (((e - 112u) << 10) | (m >> 13)) + ((m >> 12) & 1u));
}

/* Gives the type of an array: GL_HALF_FLOAT_OES (OpenGL ES 2.0) is
 * GL_HALF_FLOAT. */
GLenum sgl_array_type(GLenum type) { return type == GL_HALF_FLOAT_OES ? GL_HALF_FLOAT : type; }

/* Sets the values of an array. */
static void set_array(sgl_array *a, GLint size, GLenum type, GLsizei stride, const void *p) {
  type = sgl_array_type(type);
  if (stride < 0 || elem_size(type) == 0) {
    sgl_error(stride < 0 ? GL_INVALID_VALUE : GL_INVALID_ENUM);
    return;
  }
  a->size = size;
  a->type = type;
  a->stride = stride;
  a->pointer = p;
  /* OpenGL 1.5: with a buffer bound to GL_ARRAY_BUFFER, p is an offset
   * in it. */
  sgl_buffer_set(&a->buf, sgl_ctx->c.array_buffer);
}

/* glVertexPointer: sets the vertex array. */
void APIENTRY sgl_VertexPointer(GLint size, GLenum type, GLsizei stride, const void *p) {
  if (size < 2 || size > 4) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  set_array(&sgl_ctx->c.vertex, size, type, stride, p);
}

/* glNormalPointer: sets the normal array. */
void APIENTRY sgl_NormalPointer(GLenum type, GLsizei stride, const void *p) {
  set_array(&sgl_ctx->c.normal, 3, type, stride, p);
}

/* glColorPointer: sets the color array. */
void APIENTRY sgl_ColorPointer(GLint size, GLenum type, GLsizei stride, const void *p) {
  if (size < 3 || size > 4) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  set_array(&sgl_ctx->c.color, size, type, stride, p);
}

/* glSecondaryColorPointer (OpenGL 1.4): sets the secondary color
 * array. */
void APIENTRY sgl_SecondaryColorPointer(GLint size, GLenum type, GLsizei stride, const void *p) {
  if (size != 3) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  set_array(&sgl_ctx->c.color2, size, type, stride, p);
}

/* glFogCoordPointer (OpenGL 1.4): sets the fog coordinate array. */
void APIENTRY sgl_FogCoordPointer(GLenum type, GLsizei stride, const void *p) {
  if (type != GL_FLOAT && type != GL_DOUBLE && type != GL_HALF_FLOAT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_array(&sgl_ctx->c.fog, 1, type, stride, p);
}

/* glIndexPointer: sets the color index array (not used in RGBA mode). */
void APIENTRY sgl_IndexPointer(GLenum type, GLsizei stride, const void *p) {
  if (type == GL_HALF_FLOAT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  set_array(&sgl_ctx->c.index, 1, type, stride, p);
}

/* glTexCoordPointer: sets the texture coordinate array of the texture
 * unit of glClientActiveTexture. */
void APIENTRY sgl_TexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *p) {
  if (size < 1 || size > 4) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  set_array(&sgl_ctx->c.tex[sgl_ctx->c.client_active], size, type, stride, p);
}

/* glEdgeFlagPointer: sets the edge flag array. */
void APIENTRY sgl_EdgeFlagPointer(GLsizei stride, const void *p) {
  set_array(&sgl_ctx->c.edge, 1, GL_UNSIGNED_BYTE, stride, p);
}

/* glVertexPointerEXT: as glVertexPointer; count is not used. */
void APIENTRY sgl_VertexPointerEXT(GLint size, GLenum type, GLsizei stride, GLsizei count, const void *p) {
  (void)count;
  sgl_VertexPointer(size, type, stride, p);
}

/* glNormalPointerEXT: as glNormalPointer. */
void APIENTRY sgl_NormalPointerEXT(GLenum type, GLsizei stride, GLsizei count, const void *p) {
  (void)count;
  sgl_NormalPointer(type, stride, p);
}

/* glColorPointerEXT: as glColorPointer. */
void APIENTRY sgl_ColorPointerEXT(GLint size, GLenum type, GLsizei stride, GLsizei count, const void *p) {
  (void)count;
  sgl_ColorPointer(size, type, stride, p);
}

/* glIndexPointerEXT: as glIndexPointer. */
void APIENTRY sgl_IndexPointerEXT(GLenum type, GLsizei stride, GLsizei count, const void *p) {
  (void)count;
  sgl_IndexPointer(type, stride, p);
}

/* glTexCoordPointerEXT: as glTexCoordPointer. */
void APIENTRY sgl_TexCoordPointerEXT(GLint size, GLenum type, GLsizei stride, GLsizei count, const void *p) {
  (void)count;
  sgl_TexCoordPointer(size, type, stride, p);
}

/* glEdgeFlagPointerEXT: as glEdgeFlagPointer. */
void APIENTRY sgl_EdgeFlagPointerEXT(GLsizei stride, GLsizei count, const GLboolean *p) {
  (void)count;
  sgl_EdgeFlagPointer(stride, p);
}

/* OpenGL 3.0: reads the values of element i of integer array a into
 * out without a change to float. The unsigned values keep their bits. */
static void fetch_int(const sgl_array *a, GLint i, GLint *out) {
  int size = elem_size(a->type), k;
  long stride = a->stride ? a->stride : (long)size * a->size;
  const unsigned char *p = sgl_array_base(a);
  if (!p) {
    /* An empty buffer. */
    memset(out, 0, sizeof(GLint) * (size_t)a->size);
    return;
  }
  p += stride * i;
  for (k = 0; k < a->size; k++, p += size) {
    switch (a->type) {
      case GL_BYTE: out[k] = *(const GLbyte *)p; break;
      case GL_UNSIGNED_BYTE: out[k] = *p; break;
      case GL_SHORT: { GLshort v; memcpy(&v, p, 2); out[k] = v; break; }
      case GL_UNSIGNED_SHORT: { GLushort v; memcpy(&v, p, 2); out[k] = v; break; }
      default: memcpy(&out[k], p, 4); break; /* GL_INT and GL_UNSIGNED_INT */
    }
  }
}

/* Reads n values of element i of array a into out, as floats. When
 * normalize is true, integer types map to [-1, 1] or [0, 1]. */
static void fetch(const sgl_array *a, GLint i, int n, int normalize, GLfloat *out) {
  int size = elem_size(a->type), k;
  long stride = a->stride ? a->stride : (long)size * a->size;
  const unsigned char *p = sgl_array_base(a);
  if (!p) {
    /* An empty buffer. */
    for (k = 0; k < n; k++) out[k] = 0.0f;
    return;
  }
  p += stride * i;
  for (k = 0; k < n; k++, p += size) {
    switch (a->type) {
      case GL_BYTE: {
        GLbyte v = *(const GLbyte *)p;
        out[k] = normalize ? (GLfloat)v / 127.0f : (GLfloat)v;
        break;
      }
      case GL_UNSIGNED_BYTE: {
        GLubyte v = *p;
        out[k] = normalize ? (GLfloat)v / 255.0f : (GLfloat)v;
        break;
      }
      case GL_SHORT: {
        GLshort v;
        memcpy(&v, p, 2);
        out[k] = normalize ? (GLfloat)v / 32767.0f : (GLfloat)v;
        break;
      }
      case GL_UNSIGNED_SHORT: {
        GLushort v;
        memcpy(&v, p, 2);
        out[k] = normalize ? (GLfloat)v / 65535.0f : (GLfloat)v;
        break;
      }
      case GL_INT: {
        GLint v;
        memcpy(&v, p, 4);
        out[k] = normalize ? (GLfloat)v / 2147483647.0f : (GLfloat)v;
        break;
      }
      case GL_UNSIGNED_INT: {
        GLuint v;
        memcpy(&v, p, 4);
        out[k] = normalize ? (GLfloat)v / 4294967295.0f : (GLfloat)v;
        break;
      }
      case GL_DOUBLE: {
        GLdouble v;
        memcpy(&v, p, 8);
        out[k] = (GLfloat)v;
        break;
      }
      case GL_FIXED: {
        /* OpenGL ES: 16 fraction bits. */
        GLint v;
        memcpy(&v, p, 4);
        out[k] = (GLfloat)v * (1.0f / 65536.0f);
        break;
      }
      case GL_HALF_FLOAT: {
        GLushort v;
        memcpy(&v, p, 2);
        out[k] = sgl_half_to_float(v);
        break;
      }
      default: {
        GLfloat v;
        memcpy(&v, p, 4);
        out[k] = v;
        break;
      }
    }
  }
}

/* glArrayElement: gives the values of element i of the arrays that are
 * on, through the current table. */
void APIENTRY sgl_ArrayElement(GLint i) {
  sgl_context *c = sgl_ctx;
  const struct sgl_dispatch *d = SGL_DISPATCH;
  GLfloat v[4];
  int u;
  c->vertex_id = i;
  if (c->c.edge.enabled && sgl_array_base(&c->c.edge))
    d->EdgeFlag(sgl_array_base(&c->c.edge)[(c->c.edge.stride ? c->c.edge.stride : 1) * i]);
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    const sgl_array *t = &c->c.tex[u];
    if (!t->enabled) continue;
    v[1] = v[2] = 0.0f;
    v[3] = 1.0f;
    fetch(t, i, t->size, 0, v);
    if (u == 0)
      d->TexCoord4f(v[0], v[1], v[2], v[3]);
    else
      d->MultiTexCoord4f(GL_TEXTURE0 + (GLenum)u, v[0], v[1], v[2], v[3]);
  }
  if (c->c.color.enabled) {
    v[3] = 1.0f;
    fetch(&c->c.color, i, c->c.color.size, 1, v);
    d->Color4f(v[0], v[1], v[2], v[3]);
  }
  if (c->c.color2.enabled) {
    fetch(&c->c.color2, i, 3, 1, v);
    d->SecondaryColor3f(v[0], v[1], v[2]);
  }
  if (c->c.fog.enabled) {
    fetch(&c->c.fog, i, 1, 0, v);
    d->FogCoordf(v[0]);
  }
  if (c->c.psize.enabled) {
    fetch(&c->c.psize, i, 1, 0, v);
    c->array_psize = v[0];
  }
  if (c->c.normal.enabled) {
    fetch(&c->c.normal, i, 3, 1, v);
    d->Normal3f(v[0], v[1], v[2]);
  }
  /* GL_ARB_vertex_program: the generic attributes. Array 0 is the
   * position: it takes the place of the vertex array. */
  for (u = 1; u < SGL_MAX_VERTEX_ATTRIBS; u++) {
    const sgl_array *g = &c->c.attrib[u];
    if (!g->enabled) continue;
    if (g->integer) {
      GLint iv[4] = {0, 0, 0, 1};
      fetch_int(g, i, iv);
      d->VertexAttribI4i((GLuint)u, iv[0], iv[1], iv[2], iv[3]);
      continue;
    }
    v[1] = v[2] = 0.0f;
    v[3] = 1.0f;
    fetch(g, i, g->size, g->normalized, v);
    d->VertexAttrib4fARB((GLuint)u, v[0], v[1], v[2], v[3]);
  }
  if (c->c.attrib[0].enabled) {
    const sgl_array *g = &c->c.attrib[0];
    v[1] = v[2] = 0.0f;
    v[3] = 1.0f;
    fetch(g, i, g->size, g->normalized, v);
    d->Vertex4f(v[0], v[1], v[2], v[3]);
  } else if (c->c.vertex.enabled) {
    v[2] = 0.0f;
    v[3] = 1.0f;
    fetch(&c->c.vertex, i, c->c.vertex.size, 0, v);
    d->Vertex4f(v[0], v[1], v[2], v[3]);
  }
  /* gl_VertexID is 0 for a vertex that is not from the arrays. */
  c->vertex_id = 0;
}

/* glArrayElementEXT: as glArrayElement. */
void APIENTRY sgl_ArrayElementEXT(GLint i) { sgl_ArrayElement(i); }

/* glDrawArrays: draws count elements of the arrays from first. */
void APIENTRY sgl_DrawArrays(GLenum mode, GLint first, GLsizei count) {
  const struct sgl_dispatch *d = SGL_DISPATCH;
  int i;
  if (count < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  d->Begin(mode);
  for (i = 0; i < count; i++) sgl_ArrayElement(first + i);
  d->End();
}

/* glDrawArraysEXT: as glDrawArrays. */
void APIENTRY sgl_DrawArraysEXT(GLenum mode, GLint first, GLsizei count) { sgl_DrawArrays(mode, first, count); }

/* glDrawElements: draws the elements of the arrays that indices name. */
void APIENTRY sgl_DrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
  const struct sgl_dispatch *d = SGL_DISPATCH;
  int i;
  if (count < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (sgl_ctx->c.element_buffer) {
    /* OpenGL 1.5: indices is an offset in the buffer of the elements. */
    const uint8_t *base = sgl_ctx->c.element_buffer->data;
    if (!base) return;
    indices = base + (size_t)(uintptr_t)indices;
  }
  d->Begin(mode);
  for (i = 0; i < count; i++) {
    GLint k;
    if (type == GL_UNSIGNED_BYTE)
      k = ((const GLubyte *)indices)[i];
    else if (type == GL_UNSIGNED_SHORT)
      k = ((const GLushort *)indices)[i];
    else
      k = (GLint)((const GLuint *)indices)[i];
    sgl_ArrayElement(k);
  }
  d->End();
}

/* glDrawRangeElements (OpenGL 1.2): as glDrawElements. The indices
 * must be in [start, end]; the renderer does not need to know this. */
void APIENTRY sgl_DrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type,
                                    const void *indices) {
  if (end < start) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  sgl_DrawElements(mode, count, type, indices);
}

/* glMultiDrawArrays (OpenGL 1.4): draws n ranges of the arrays, as n
 * calls of glDrawArrays. */
void APIENTRY sgl_MultiDrawArrays(GLenum mode, const GLint *first, const GLsizei *count, GLsizei n) {
  GLsizei i;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++)
    if (count[i] > 0) sgl_DrawArrays(mode, first[i], count[i]);
}

/* glMultiDrawElements (OpenGL 1.4): draws n lists of elements, as n
 * calls of glDrawElements. */
void APIENTRY sgl_MultiDrawElements(GLenum mode, const GLsizei *count, GLenum type,
                                    const void *const *indices, GLsizei n) {
  GLsizei i;
  if (n < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++)
    if (count[i] > 0) sgl_DrawElements(mode, count[i], type, indices[i]);
}

/* glInterleavedArrays: sets and turns on the arrays for one of the
 * interleaved formats. */
void APIENTRY sgl_InterleavedArrays(GLenum format, GLsizei stride, const void *pointer) {
  sgl_context *c = sgl_ctx;
  const unsigned char *p = (const unsigned char *)pointer;
  int tc = 0, cc = 0, nc = 0, vc = 0, cub = 0, size;
  const int f = (int)sizeof(GLfloat);
  switch (format) {
    case GL_V2F: vc = 2; break;
    case GL_V3F: vc = 3; break;
    case GL_C4UB_V2F: cc = 4; cub = 1; vc = 2; break;
    case GL_C4UB_V3F: cc = 4; cub = 1; vc = 3; break;
    case GL_C3F_V3F: cc = 3; vc = 3; break;
    case GL_N3F_V3F: nc = 3; vc = 3; break;
    case GL_C4F_N3F_V3F: cc = 4; nc = 3; vc = 3; break;
    case GL_T2F_V3F: tc = 2; vc = 3; break;
    case GL_T4F_V4F: tc = 4; vc = 4; break;
    case GL_T2F_C4UB_V3F: tc = 2; cc = 4; cub = 1; vc = 3; break;
    case GL_T2F_C3F_V3F: tc = 2; cc = 3; vc = 3; break;
    case GL_T2F_N3F_V3F: tc = 2; nc = 3; vc = 3; break;
    case GL_T2F_C4F_N3F_V3F: tc = 2; cc = 4; nc = 3; vc = 3; break;
    case GL_T4F_C4F_N3F_V4F: tc = 4; cc = 4; nc = 3; vc = 4; break;
    default: sgl_error(GL_INVALID_ENUM); return;
  }
  size = tc * f + (cub ? 4 : cc * f) + nc * f + vc * f;
  if (stride == 0) stride = size;
  c->c.edge.enabled = GL_FALSE;
  c->c.index.enabled = GL_FALSE;
  {
    sgl_array *t = &c->c.tex[c->c.client_active];
    t->enabled = tc != 0;
    if (tc) set_array(t, tc, GL_FLOAT, stride, p);
  }
  p += tc * f;
  c->c.color.enabled = cc != 0;
  if (cc) set_array(&c->c.color, cc, cub ? GL_UNSIGNED_BYTE : GL_FLOAT, stride, p);
  p += cub ? 4 : cc * f;
  c->c.normal.enabled = nc != 0;
  if (nc) set_array(&c->c.normal, 3, GL_FLOAT, stride, p);
  p += nc * f;
  c->c.vertex.enabled = GL_TRUE;
  set_array(&c->c.vertex, vc, GL_FLOAT, stride, p);
}
