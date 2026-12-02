/* glext.c - the tests of the period extensions of softgl:
 * GL_EXT_abgr, GL_EXT_texture, GL_EXT_texture_object,
 * GL_EXT_polygon_offset, GL_EXT_compiled_vertex_array,
 * GL_EXT_shared_texture_palette, GL_SGIS_multitexture and
 * GL_EXT_clip_volume_hint.
 *
 *     glext [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The value of GL_TEXTURE0_SGIS in the 3Dfx MiniGL. */
#define MINIGL_TEXTURE0_SGIS 0x835E

/* Draws a quad over the buffer with texture coordinates 0 to 1. */
static void quad(void) {
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex2f(-1, -1);
  glTexCoord2f(1, 0);
  glVertex2f(1, -1);
  glTexCoord2f(1, 1);
  glVertex2f(1, 1);
  glTexCoord2f(0, 1);
  glVertex2f(-1, 1);
  glEnd();
}

/* Tells if the extension string has name. */
static int has_extension(const char *name) {
  const char *s = (const char *)glGetString(GL_EXTENSIONS);
  size_t n = strlen(name);
  while (s && (s = strstr(s, name)) != NULL) {
    if (s[n] == ' ' || s[n] == '\0') return 1;
    s += n;
  }
  return 0;
}

/* The extension string and the functions of sgl_get_proc. */
static void test_names(void) {
  static const char *const exts[] = {
      "GL_EXT_abgr", "GL_EXT_texture", "GL_EXT_texture_object", "GL_EXT_copy_texture",
      "GL_EXT_subtexture", "GL_EXT_polygon_offset", "GL_EXT_compiled_vertex_array",
      "GL_EXT_shared_texture_palette", "GL_SGIS_multitexture", "GL_NV_texgen_reflection",
      "GL_EXT_clip_volume_hint"};
  static const char *const procs[] = {
      "glBindTextureEXT", "glGenTexturesEXT", "glCopyTexSubImage2DEXT", "glTexSubImage2DEXT",
      "glPolygonOffsetEXT", "glLockArraysEXT", "glUnlockArraysEXT", "glSelectTextureSGIS",
      "glMTexCoord2fSGIS", "glMultiTexCoord2fSGIS"};
  size_t i;
  for (i = 0; i < sizeof exts / sizeof exts[0]; i++) {
    if (!has_extension(exts[i])) {
      printf("FAIL extension %s is not in the string\n", exts[i]);
      failures++;
    }
  }
  for (i = 0; i < sizeof procs / sizeof procs[0]; i++) {
    if (!sgl_get_proc(procs[i])) {
      printf("FAIL sgl_get_proc does not give %s\n", procs[i]);
      failures++;
    }
  }
}

/* GL_EXT_abgr: glDrawPixels and glReadPixels with GL_ABGR_EXT. */
static void test_abgr(void) {
  static const GLubyte red[4] = {255, 0, 0, 255}; /* A, B, G, R */
  GLubyte back[4] = {0, 0, 0, 0};
  reset();
  glRasterPos2f(-1 + 2.0f * 5 / W, -1 + 2.0f * 5 / H);
  glDrawPixels(1, 1, GL_ABGR_EXT, GL_UNSIGNED_BYTE, red);
  expect("ABGR draw", 5, 5, 0xFF0000, 0);
  glReadPixels(5, 5, 1, 1, GL_ABGR_EXT, GL_UNSIGNED_BYTE, back);
  check("ABGR read", back[0] == 255 && back[1] == 0 && back[2] == 0 && back[3] == 255);
}

/* GL_EXT_texture_object and GL_EXT_texture: the EXT names of the
 * texture objects, and GL_REPLACE_EXT. */
static void test_texture_object(void) {
  static const GLubyte green[4] = {0, 255, 0, 255};
  GLuint t = 0;
  reset();
  glGenTexturesEXT(1, &t);
  glBindTextureEXT(GL_TEXTURE_2D, t);
  check("glIsTextureEXT", glIsTextureEXT(t) == GL_TRUE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE_EXT);
  glEnable(GL_TEXTURE_2D);
  glColor3f(1, 0, 0);
  quad();
  expect("GL_REPLACE_EXT", 32, 32, 0x00FF00, 0);
  glDisable(GL_TEXTURE_2D);
  glColor3f(1, 1, 1);
  glDeleteTexturesEXT(1, &t);
  check("glDeleteTexturesEXT", glIsTextureEXT(t) == GL_FALSE);
}

/* GL_EXT_polygon_offset: the bias is a window z value. */
static void test_polygon_offset(void) {
  GLfloat bias = 0.0f, units = 0.0f;
  glPolygonOffsetEXT(1.0f, 0.25f);
  glGetFloatv(GL_POLYGON_OFFSET_BIAS_EXT, &bias);
  glGetFloatv(GL_POLYGON_OFFSET_UNITS, &units);
  check("GL_POLYGON_OFFSET_BIAS_EXT", bias > 0.2499f && bias < 0.2501f);
  check("glPolygonOffsetEXT gives units", units > 1000.0f);
  glPolygonOffset(0.0f, 0.0f);
}

/* GL_EXT_compiled_vertex_array: the lock, its state and its errors. */
static void test_compiled_arrays(void) {
  static const GLfloat v[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
  GLint first = -1, count = -1;
  reset();
  glVertexPointer(2, GL_FLOAT, 0, v);
  glEnableClientState(GL_VERTEX_ARRAY);
  glLockArraysEXT(0, 4);
  glGetIntegerv(GL_ARRAY_ELEMENT_LOCK_FIRST_EXT, &first);
  glGetIntegerv(GL_ARRAY_ELEMENT_LOCK_COUNT_EXT, &count);
  check("lock state", first == 0 && count == 4);
  glLockArraysEXT(0, 4);
  check("lock twice is an error", glGetError() == GL_INVALID_OPERATION);
  glColor3f(0, 0, 1);
  glDrawArrays(GL_QUADS, 0, 4);
  expect("draw while locked", 32, 32, 0x0000FF, 0);
  glUnlockArraysEXT();
  glGetIntegerv(GL_ARRAY_ELEMENT_LOCK_COUNT_EXT, &count);
  check("unlock state", count == 0);
  glUnlockArraysEXT();
  check("unlock twice is an error", glGetError() == GL_INVALID_OPERATION);
  glLockArraysEXT(0, 0);
  check("lock of no elements is an error", glGetError() == GL_INVALID_VALUE);
  glDisableClientState(GL_VERTEX_ARRAY);
  glColor3f(1, 1, 1);
}

/* GL_EXT_shared_texture_palette: a paletted texture shows its own
 * palette, then the shared palette while it is on. */
static void test_shared_palette(void) {
  static const GLubyte own[4 * 2] = {255, 0, 0, 255, 255, 0, 0, 255};
  static const GLubyte shared[4 * 2] = {0, 0, 255, 255, 0, 0, 255, 255};
  static const GLubyte idx[8] = {1, 1, 0, 0, 1, 1, 0, 0}; /* rows of 4 bytes */
  GLuint t;
  GLint width = 0;
  reset();
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glColorTableEXT(GL_TEXTURE_2D, GL_RGBA, 2, GL_RGBA, GL_UNSIGNED_BYTE, own);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_COLOR_INDEX8_EXT, 2, 2, 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, idx);
  glColorTableEXT(GL_SHARED_TEXTURE_PALETTE_EXT, GL_RGBA, 2, GL_RGBA, GL_UNSIGNED_BYTE, shared);
  glGetColorTableParameterivEXT(GL_SHARED_TEXTURE_PALETTE_EXT, GL_COLOR_TABLE_WIDTH_EXT, &width);
  check("shared palette width", width == 2);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_2D);
  quad();
  expect("own palette", 32, 32, 0xFF0000, 0);
  glEnable(GL_SHARED_TEXTURE_PALETTE_EXT);
  check("shared palette is on", glIsEnabled(GL_SHARED_TEXTURE_PALETTE_EXT) == GL_TRUE);
  quad();
  expect("shared palette", 32, 32, 0x0000FF, 0);
  dump("shared-palette");
  /* A change of the shared palette changes the texture. */
  {
    static const GLubyte white[4] = {255, 255, 255, 255};
    glColorSubTableEXT(GL_SHARED_TEXTURE_PALETTE_EXT, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, white);
  }
  quad();
  expect("changed shared palette", 32, 32, 0xFFFFFF, 0);
  glDisable(GL_SHARED_TEXTURE_PALETTE_EXT);
  quad();
  expect("own palette again", 32, 32, 0xFF0000, 0);
  glDisable(GL_TEXTURE_2D);
  glDeleteTextures(1, &t);
}

/* Makes a 1 x 1 texture of color rgba on the active unit. */
static GLuint solid_texture(const GLubyte rgba[4]) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  return t;
}

/* GL_SGIS_multitexture with the values of the 3Dfx MiniGL, as the
 * Quake engines use it: a light map on unit 1 modulates unit 0. */
static void test_sgis(void) {
  static const GLubyte yellow[4] = {255, 255, 0, 255};
  static const GLubyte half[4] = {128, 128, 128, 255};
  GLuint t0, t1;
  GLint sel = 0;
  reset();
  glSelectTextureSGIS(MINIGL_TEXTURE0_SGIS);
  t0 = solid_texture(yellow);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glEnable(GL_TEXTURE_2D);
  glSelectTextureSGIS(MINIGL_TEXTURE0_SGIS + 1);
  t1 = solid_texture(half);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
  glEnable(GL_TEXTURE_2D);
  glGetIntegerv(GL_SELECTED_TEXTURE_SGIS, &sel);
  check("GL_SELECTED_TEXTURE_SGIS", sel == GL_TEXTURE1_SGIS);
  glBegin(GL_QUADS);
  glMTexCoord2fSGIS(MINIGL_TEXTURE0_SGIS, 0, 0);
  glMTexCoord2fSGIS(MINIGL_TEXTURE0_SGIS + 1, 0, 0);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
  expect("SGIS multitexture", 32, 32, 0x808000, 2);
  dump("sgis");
  glDisable(GL_TEXTURE_2D);
  glSelectTextureSGIS(GL_TEXTURE0_SGIS);
  glDisable(GL_TEXTURE_2D);
  glSelectTextureSGIS(0x1234);
  check("invalid SGIS unit is an error", glGetError() == GL_INVALID_ENUM);
  glDeleteTextures(1, &t0);
  glDeleteTextures(1, &t1);
}

/* GL_EXT_clip_volume_hint: the hint is kept. */
static void test_clip_volume_hint(void) {
  GLint v = 0;
  glHint(GL_CLIP_VOLUME_CLIPPING_HINT_EXT, GL_FASTEST);
  glGetIntegerv(GL_CLIP_VOLUME_CLIPPING_HINT_EXT, &v);
  check("GL_CLIP_VOLUME_CLIPPING_HINT_EXT", v == GL_FASTEST);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_names();
  test_abgr();
  test_texture_object();
  test_polygon_offset();
  test_compiled_arrays();
  test_shared_palette();
  test_sgis();
  test_clip_volume_hint();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl glext\n");
  return 0;
}
