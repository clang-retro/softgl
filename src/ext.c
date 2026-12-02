/* ext.c - small extensions of the period that the programs look for:
 * GL_EXT_compiled_vertex_array, GL_EXT_polygon_offset and
 * GL_SGIS_multitexture.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "sgl.h"

/* The values of the 3Dfx MiniGL for GL_TEXTURE0_SGIS. The programs for
 * the MiniGL give these values, not the values of the specification. */
#define SGL_MINIGL_TEXTURE0_SGIS 0x835E

/* glLockArraysEXT: records that the elements [first, first + count) of
 * the arrays do not change until glUnlockArraysEXT. The renderer reads
 * the arrays when it draws, so the lock is only a record. */
void APIENTRY sgl_LockArraysEXT(GLint first, GLsizei count) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM || c->lock_count > 0) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (first < 0 || count <= 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  c->lock_first = first;
  c->lock_count = count;
}

/* glUnlockArraysEXT: removes the lock of glLockArraysEXT. */
void APIENTRY sgl_UnlockArraysEXT(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM || c->lock_count == 0) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  c->lock_first = 0;
  c->lock_count = 0;
}

/* Gives the number of depth units in the window z range [0, 1]: one
 * unit is the step of glPolygonOffset. */
GLfloat sgl_depth_units(void) {
  GLfloat r = (GLfloat)(1u << (31 - SGL_DEPTH_BITS + (SGL_DEPTH_BITS == 32 ? 8 : 0)));
  return (GLfloat)SGL_Z_MAX / r;
}

/* glPolygonOffsetEXT: the polygon offset of GL_EXT_polygon_offset. The
 * bias is a window z value. glPolygonOffset of OpenGL 1.1 has units
 * of the depth buffer in its place. */
void APIENTRY sgl_PolygonOffsetEXT(GLfloat factor, GLfloat bias) {
  SGL_DISPATCH->PolygonOffset(factor, bias * sgl_depth_units());
}

/* Gives the texture unit of a GL_SGIS_multitexture target as a
 * GL_TEXTUREn value of OpenGL 1.3, or 0 (with GL_INVALID_ENUM) for an
 * invalid target. Both the values of the specification and the values
 * of the 3Dfx MiniGL are accepted. */
static GLenum sgis_unit(GLenum target) {
  if (target >= GL_TEXTURE0_SGIS && target < GL_TEXTURE0_SGIS + SGL_MAX_TEXTURE_UNITS)
    return GL_TEXTURE0 + (target - GL_TEXTURE0_SGIS);
  if (target >= SGL_MINIGL_TEXTURE0_SGIS && target < SGL_MINIGL_TEXTURE0_SGIS + SGL_MAX_TEXTURE_UNITS)
    return GL_TEXTURE0 + (target - SGL_MINIGL_TEXTURE0_SGIS);
  if (target >= GL_TEXTURE0 && target < GL_TEXTURE0 + SGL_MAX_TEXTURE_UNITS) return target;
  sgl_error(GL_INVALID_ENUM);
  return 0;
}

/* glSelectTextureSGIS: selects the texture unit that the texture state
 * functions change. The MiniGL programs expect that it also selects the
 * coordinate set and the texture matrix, thus it does all three. */
void APIENTRY sgl_SelectTextureSGIS(GLenum target) {
  GLenum u = sgis_unit(target);
  if (!u) return;
  SGL_DISPATCH->ActiveTexture(u);
  SGL_DISPATCH->ClientActiveTexture(u);
}

/* glSelectTextureCoordSetSGIS: selects the coordinate set that the
 * texture coordinate array uses. */
void APIENTRY sgl_SelectTextureCoordSetSGIS(GLenum target) {
  GLenum u = sgis_unit(target);
  if (u) SGL_DISPATCH->ClientActiveTexture(u);
}

/* glSelectTextureTransformSGIS: selects the texture matrix. The texture
 * matrix follows the active texture unit in this renderer. */
void APIENTRY sgl_SelectTextureTransformSGIS(GLenum target) {
  GLenum u = sgis_unit(target);
  if (u) SGL_DISPATCH->ActiveTexture(u);
}

/* glMultiTexCoord2fSGIS (glMTexCoord2fSGIS of the MiniGL): sets the
 * current texture coordinates of a unit. */
void APIENTRY sgl_MultiTexCoord2fSGIS(GLenum target, GLfloat s, GLfloat t) {
  GLenum u = sgis_unit(target);
  if (u) SGL_DISPATCH->MultiTexCoord4f(u, s, t, 0.0f, 1.0f);
}

/* glMultiTexCoord2fvSGIS: as glMultiTexCoord2fSGIS, from an array. */
void APIENTRY sgl_MultiTexCoord2fvSGIS(GLenum target, const GLfloat *v) {
  sgl_MultiTexCoord2fSGIS(target, v[0], v[1]);
}
