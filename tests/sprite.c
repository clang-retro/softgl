/* sprite.c - the tests of point sprites in softgl: GL_ARB_point_sprite,
 * GL_NV_point_sprite and the sprite origin of OpenGL 2.0.
 *
 *     sprite [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

#define RED 0xFF0000
#define GREEN 0x00FF00
#define BLUE 0x0000FF
#define WHITE 0xFFFFFF

/* Makes a 2 x 2 texture with nearest filters. Row 0 (t = 0) is red and
 * green, row 1 (t = 1) is blue and white. */
static void make_texture(void) {
  static const GLubyte img[2 * 2 * 3] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255};
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
}

/* Sets a window projection and the texture, and draws a point of size
 * 16 at 32, 32 with the texture coordinate (0.75, 0.25). The point
 * covers the pixels 24 to 39. */
static void draw_sprite(void) {
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glEnable(GL_TEXTURE_2D);
  glPointSize(16);
  glBegin(GL_POINTS);
  glTexCoord2f(0.75f, 0.25f);
  glVertex2f(32, 32);
  glEnd();
  glFinish();
}

/* Examines the four corners of the sprite: tl, tr, bl and br are the
 * colors at the top left, top right, bottom left and bottom right. */
static void corners(const char *what, uint32_t tl, uint32_t tr, uint32_t bl, uint32_t br) {
  char buf[128];
  snprintf(buf, sizeof buf, "%s, top left", what);
  expect(buf, 25, 38, tl, 0);
  snprintf(buf, sizeof buf, "%s, top right", what);
  expect(buf, 38, 38, tr, 0);
  snprintf(buf, sizeof buf, "%s, bottom left", what);
  expect(buf, 25, 25, bl, 0);
  snprintf(buf, sizeof buf, "%s, bottom right", what);
  expect(buf, 38, 25, br, 0);
  expect("outside the sprite", 22, 32, 0x000000, 0);
  expect("outside the sprite", 41, 32, 0x000000, 0);
}

/* Examines the point without sprites, with sprites, with the two
 * origins and with GL_COORD_REPLACE off. */
static void test_draw(void) {
  GLint v = -1;
  make_texture();

  draw_sprite();
  dump("point");
  corners("a point without a sprite", GREEN, GREEN, GREEN, GREEN);

  glEnable(GL_POINT_SPRITE_ARB);
  draw_sprite();
  corners("a sprite without GL_COORD_REPLACE", GREEN, GREEN, GREEN, GREEN);

  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
  glGetTexEnviv(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, &v);
  check("GL_COORD_REPLACE_ARB is true", v == GL_TRUE);
  draw_sprite();
  dump("sprite");
  corners("a sprite", RED, GREEN, BLUE, WHITE);

  glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT);
  draw_sprite();
  dump("lower-left");
  corners("a sprite with GL_LOWER_LEFT", BLUE, WHITE, RED, GREEN);
  glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_UPPER_LEFT);

  glDisable(GL_POINT_SPRITE_ARB);
  draw_sprite();
  corners("GL_COORD_REPLACE without GL_POINT_SPRITE", GREEN, GREEN, GREEN, GREEN);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_FALSE);
}

/* Examines a sprite on texture unit 1 only: unit 0 keeps the
 * coordinate of the vertex. */
static void test_units(void) {
  GLuint tex[2];
  glGenTextures(2, tex);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex[0]);
  make_texture();
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, tex[1]);
  make_texture();
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
  glActiveTexture(GL_TEXTURE0);
  glEnable(GL_POINT_SPRITE_ARB);
  draw_sprite();
  /* Unit 0 gives green to all the pixels, unit 1 adds the sprite. */
  corners("a sprite on unit 1", 0xFFFF00, GREEN, 0x00FFFF, WHITE);
  glDisable(GL_POINT_SPRITE_ARB);
  glActiveTexture(GL_TEXTURE1);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_FALSE);
  glDisable(GL_TEXTURE_2D);
  glActiveTexture(GL_TEXTURE0);
  glDeleteTextures(2, tex);
}

/* Examines the state: the default values, the errors, glPushAttrib,
 * the NV r mode and a display list. */
static void test_state(void) {
  GLint v = -1;
  GLuint list;
  check("GL_POINT_SPRITE_ARB is off", !glIsEnabled(GL_POINT_SPRITE_ARB));
  glGetIntegerv(GL_POINT_SPRITE_COORD_ORIGIN, &v);
  check("the origin is GL_UPPER_LEFT", v == GL_UPPER_LEFT);
  glGetIntegerv(GL_POINT_SPRITE_R_MODE_NV, &v);
  check("the r mode is GL_ZERO", v == GL_ZERO);

  glTexEnvi(GL_POINT_SPRITE_ARB, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  check("a bad sprite parameter", glGetError() == GL_INVALID_ENUM);
  glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_ZERO);
  check("a bad origin", glGetError() == GL_INVALID_ENUM);
  glPointParameteriNV(GL_POINT_SPRITE_R_MODE_NV, GL_T);
  check("a bad r mode", glGetError() == GL_INVALID_ENUM);
  glPointParameteriNV(GL_POINT_SPRITE_R_MODE_NV, GL_S);
  glGetIntegerv(GL_POINT_SPRITE_R_MODE_NV, &v);
  check("glPointParameteriNV", v == GL_S);

  glPushAttrib(GL_POINT_BIT);
  glEnable(GL_POINT_SPRITE_ARB);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
  glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT);
  glPointParameteriNV(GL_POINT_SPRITE_R_MODE_NV, GL_R);
  glPopAttrib();
  check("glPopAttrib restores GL_POINT_SPRITE_ARB", !glIsEnabled(GL_POINT_SPRITE_ARB));
  glGetTexEnviv(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, &v);
  check("glPopAttrib restores GL_COORD_REPLACE_ARB", v == GL_FALSE);
  glGetIntegerv(GL_POINT_SPRITE_COORD_ORIGIN, &v);
  check("glPopAttrib restores the origin", v == GL_UPPER_LEFT);
  glGetIntegerv(GL_POINT_SPRITE_R_MODE_NV, &v);
  check("glPopAttrib restores the r mode", v == GL_S);
  glPointParameteriNV(GL_POINT_SPRITE_R_MODE_NV, GL_ZERO);

  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  glEnable(GL_POINT_SPRITE_ARB);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
  glEndList();
  check("glNewList does not execute", !glIsEnabled(GL_POINT_SPRITE_ARB));
  glCallList(list);
  glGetTexEnviv(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, &v);
  check("a list sets GL_COORD_REPLACE_ARB", v == GL_TRUE && glIsEnabled(GL_POINT_SPRITE_ARB));
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_FALSE);
  glDisable(GL_POINT_SPRITE_ARB);
  glDeleteLists(list, 1);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_ARB_point_sprite", ext && strstr(ext, "GL_ARB_point_sprite ") != NULL);
  check("GL_NV_point_sprite", ext && strstr(ext, "GL_NV_point_sprite ") != NULL);
  check("glPointParameteriNV", sgl_get_proc("glPointParameteriNV") != NULL);
  test_state();
  test_draw();
  test_units();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl sprite\n");
  return 0;
}
