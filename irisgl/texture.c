/* texture.c - the IRIS GL textures: texdef2d, texbind, tevdef and
 * tevbind.
 *
 * texdef2d makes an OpenGL texture object in the context of the current
 * window. The image has nc components for each texel:
 *
 *   nc 1 and 2: one byte for each component, rows padded to 4 bytes
 *   nc 3 and 4: one unsigned long for each texel, 0xAABBGGRR
 *
 * Texturing is on when a texture and a texture environment are bound.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>

#include <GL/glu.h>

#include "irisgl_int.h"

/* A texture environment of tevdef. */
typedef struct iris_tev {
  int defined;
  GLint mode;
  float color[4];
} iris_tev;

static iris_table tevs;

/* Gives the OpenGL value of a TX_ filter or wrap value. */
static GLint tx_value(int v) {
  switch (v) {
  case TX_POINT: return GL_NEAREST;
  case TX_BILINEAR: return GL_LINEAR;
  case TX_MIPMAP:
  case TX_MIPMAP_POINT: return GL_NEAREST_MIPMAP_NEAREST;
  case TX_MIPMAP_LINEAR: return GL_NEAREST_MIPMAP_LINEAR;
  case TX_MIPMAP_BILINEAR: return GL_LINEAR_MIPMAP_NEAREST;
  case TX_MIPMAP_TRILINEAR: return GL_LINEAR_MIPMAP_LINEAR;
  case TX_CLAMP: return GL_CLAMP;
  default: return GL_REPEAT;
  }
}

/* Changes the image to RGBA bytes. Gives NULL when there is not
 * sufficient memory. */
static unsigned char *to_rgba(long nc, long width, long height, const unsigned long *image) {
  unsigned char *rgba = (unsigned char *)malloc((size_t)width * (size_t)height * 4);
  const unsigned char *bytes = (const unsigned char *)image;
  long row = (width * nc + 3) & ~3L, x, y;
  if (!rgba) return NULL;
  for (y = 0; y < height; y++) {
    for (x = 0; x < width; x++) {
      unsigned char *d = rgba + (y * width + x) * 4;
      if (nc >= 3) {
        unsigned long t = image[y * width + x];
        d[0] = (unsigned char)(t & 0xFF);
        d[1] = (unsigned char)((t >> 8) & 0xFF);
        d[2] = (unsigned char)((t >> 16) & 0xFF);
        d[3] = nc == 4 ? (unsigned char)((t >> 24) & 0xFF) : 255;
      } else {
        /* An intensity, and an alpha for nc 2. */
        const unsigned char *s = bytes + y * row + x * nc;
        d[0] = d[1] = d[2] = s[0];
        d[3] = nc == 2 ? s[1] : 255;
      }
    }
  }
  return rgba;
}

void texdef2d(long index, long nc, long width, long height, const unsigned long *image, long np,
              const float props[]) {
  GLuint *name;
  GLint minf = GL_NEAREST_MIPMAP_LINEAR, magf = GL_LINEAR, wrap_s = GL_REPEAT, wrap_t = GL_REPEAT;
  unsigned char *rgba;
  long i = 0, limit = np > 0 ? np : 0x7FFF;
  if (!iris_cur || nc < 1 || nc > 4 || width < 1 || height < 1) return;
  name = (GLuint *)iris_table_get(&iris_cur->textures, (int)index, sizeof(GLuint));
  if (!name) return;
  /* The properties: each token has one value. */
  while (props && i + 1 < limit && (int)props[i] != TX_NULL) {
    GLint v = tx_value((int)props[i + 1]);
    switch ((int)props[i]) {
    case TX_MINFILTER: minf = v; break;
    case TX_MAGFILTER: magf = v == GL_NEAREST ? GL_NEAREST : GL_LINEAR; break;
    case TX_WRAP: wrap_s = wrap_t = v; break;
    case TX_WRAP_S: wrap_s = v; break;
    case TX_WRAP_T: wrap_t = v; break;
    }
    i += 2;
  }
  rgba = to_rgba(nc, width, height, image);
  if (!rgba) return;
  if (!*name) glGenTextures(1, name);
  glBindTexture(GL_TEXTURE_2D, *name);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magf);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_s);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_t);
  if (minf == GL_NEAREST || minf == GL_LINEAR)
    glTexImage2D(GL_TEXTURE_2D, 0, (GLint)nc, (GLsizei)width, (GLsizei)height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, rgba);
  else
    gluBuild2DMipmaps(GL_TEXTURE_2D, (GLint)nc, (GLint)width, (GLint)height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  free(rgba);
  /* Give back the bound texture. */
  name = (GLuint *)iris_table_find(&iris_cur->textures, (int)iris_cur->texture);
  glBindTexture(GL_TEXTURE_2D, name ? *name : 0);
}

/* Turns texturing on when a texture and an environment are bound. */
static void apply_texturing(iris_window *w) {
  if (w->texture && w->tev)
    glEnable(GL_TEXTURE_2D);
  else
    glDisable(GL_TEXTURE_2D);
}

void texbind(long target, long index) {
  IRIS_ITEM();
  const GLuint *name;
  if (!iris_cur || target != TX_TEXTURE_0) return;
  name = (const GLuint *)iris_table_find(&iris_cur->textures, (int)index);
  iris_cur->texture = name && *name ? index : 0;
  glBindTexture(GL_TEXTURE_2D, iris_cur->texture ? *name : 0);
  apply_texturing(iris_cur);
}

/* Defines a texture environment. TV_MODULATE, TV_BLEND and TV_DECAL
 * have no value. TV_COLOR has 4 values, the color of TV_BLEND. */
void tevdef(long index, long np, const float props[]) {
  iris_tev *t = (iris_tev *)iris_table_get(&tevs, (int)index, sizeof(iris_tev));
  long i = 0, limit = np > 0 ? np : 0x7FFF;
  if (!t) return;
  t->defined = 1;
  t->mode = GL_MODULATE;
  while (props && i < limit && (int)props[i] != TV_NULL) {
    switch ((int)props[i]) {
    case TV_MODULATE: t->mode = GL_MODULATE; break;
    case TV_BLEND: t->mode = GL_BLEND; break;
    case TV_DECAL: t->mode = GL_DECAL; break;
    case TV_COLOR:
      if (i + 4 >= limit) return;
      t->color[0] = props[i + 1];
      t->color[1] = props[i + 2];
      t->color[2] = props[i + 3];
      t->color[3] = props[i + 4];
      i += 4;
      break;
    default: return;
    }
    i++;
  }
}

void tevbind(long target, long index) {
  IRIS_ITEM();
  const iris_tev *t;
  if (!iris_cur || target != TV_ENV0) return;
  t = (const iris_tev *)iris_table_find(&tevs, (int)index);
  iris_cur->tev = t && t->defined ? index : 0;
  if (iris_cur->tev) {
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, t->mode);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, t->color);
  }
  apply_texturing(iris_cur);
}
