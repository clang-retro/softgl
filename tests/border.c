/* border.c - the tests of texture borders in softgl: GL_CLAMP with the
 * border texels of a level, and with the border color.
 *
 *     border [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "harness.h"


/* Gives the red, green and blue of the pixel at x, y. */
static void rgb_at(int x, int y, int *r, int *g, int *b) {
  uint32_t p = at(x, y);
  *r = (int)((p >> 16) & 0xFF);
  *g = (int)((p >> 8) & 0xFF);
  *b = (int)(p & 0xFF);
}

/* Fills an image of w x h RGBA pixels: the inside is inside, the edge
 * pixels (when border is 1) are edge. */
static void fill(GLubyte *img, int w, int h, int border, const GLubyte inside[4], const GLubyte edge[4]) {
  int x, y;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++) {
      int is_edge = border && (x == 0 || x == w - 1 || (h > 1 && (y == 0 || y == h - 1)));
      memcpy(img + ((size_t)y * w + x) * 4, is_edge ? edge : inside, 4);
    }
}

/* Draws a textured quad over the full viewport with s and t from lo to
 * hi. */
static void textured_quad(GLfloat lo, GLfloat hi) {
  glBegin(GL_QUADS);
  glTexCoord2f(lo, lo);
  glVertex2f(-1, -1);
  glTexCoord2f(hi, lo);
  glVertex2f(1, -1);
  glTexCoord2f(hi, hi);
  glVertex2f(1, 1);
  glTexCoord2f(lo, hi);
  glVertex2f(-1, 1);
  glEnd();
}

/* Sets the filter and the wrap mode of the bound texture of target. */
static void params(GLenum target, GLenum filter, GLenum wrap) {
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, filter);
  glTexParameteri(target, GL_TEXTURE_WRAP_S, wrap);
  glTexParameteri(target, GL_TEXTURE_WRAP_T, wrap);
}

static const GLubyte red[4] = {255, 0, 0, 255}, green[4] = {0, 255, 0, 255}, blue[4] = {0, 0, 255, 255};

/* A 2D texture with a green border around red texels: GL_CLAMP with
 * the linear filter mixes the border into the edge pixels. */
static void test_2d(void) {
  GLubyte img[4 * 4 * 4];
  GLint v = 0;
  int r, g, b;
  reset();
  fill(img, 4, 4, 1, red, green);
  glEnable(GL_TEXTURE_2D);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &v);
  check("GL_TEXTURE_WIDTH with a border", v == 4);
  glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_BORDER, &v);
  check("GL_TEXTURE_BORDER", v == 1);

  params(GL_TEXTURE_2D, GL_LINEAR, GL_CLAMP);
  textured_quad(0, 1);
  dump("clamp-linear");
  expect("GL_CLAMP: the middle is red", W / 2, H / 2, 0xFF0000, 8);
  rgb_at(0, H / 2, &r, &g, &b);
  check("GL_CLAMP: the left edge mixes the green border", g > 0x50 && r > 0x50);
  rgb_at(W - 1, H / 2, &r, &g, &b);
  check("GL_CLAMP: the right edge mixes the green border", g > 0x50 && r > 0x50);
  rgb_at(0, 0, &r, &g, &b);
  check("GL_CLAMP: the corner mixes the green border", g > 0x80);

  /* Past the edge, the coordinate is clamped: half border, half edge. */
  textured_quad(-1, 2);
  rgb_at(1, H / 2, &r, &g, &b);
  check("GL_CLAMP: past the edge is half border", g > 0x60 && g < 0xA0 && r > 0x60 && r < 0xA0);

  params(GL_TEXTURE_2D, GL_LINEAR, GL_CLAMP_TO_EDGE);
  textured_quad(0, 1);
  expect("GL_CLAMP_TO_EDGE does not use the border", 0, H / 2, 0xFF0000, 8);

  params(GL_TEXTURE_2D, GL_NEAREST, GL_CLAMP);
  textured_quad(-1, 2);
  expect("GL_CLAMP with the nearest filter gives the edge texel", 0, 0, 0xFF0000, 0);

  /* glTexSubImage2D can change the border: offsets start at -1. */
  {
    GLubyte row[4 * 4];
    fill(row, 4, 1, 0, blue, blue);
    glTexSubImage2D(GL_TEXTURE_2D, 0, -1, -1, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
    check("glTexSubImage2D at -1", glGetError() == GL_NO_ERROR);
    params(GL_TEXTURE_2D, GL_LINEAR, GL_CLAMP);
    textured_quad(0, 1);
    dump("sub-border");
    rgb_at(W / 2, 0, &r, &g, &b);
    check("glTexSubImage2D: the bottom border is blue", b > 0x50 && g < 0x10);
    rgb_at(W / 2, H - 1, &r, &g, &b);
    check("glTexSubImage2D: the top border stays green", g > 0x50 && b < 0x10);
    expect("glTexSubImage2D: the middle stays red", W / 2, H / 2, 0xFF0000, 8);
    glTexSubImage2D(GL_TEXTURE_2D, 0, -2, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
    check("glTexSubImage2D at -2 is an error", glGetError() == GL_INVALID_VALUE);
  }
  glDisable(GL_TEXTURE_2D);
}

/* A 2D texture with no border: GL_CLAMP mixes the border color. */
static void test_color(void) {
  GLubyte img[2 * 2 * 4];
  GLfloat color[4] = {0, 0, 1, 1};
  int r, g, b;
  reset();
  fill(img, 2, 2, 0, red, red);
  glEnable(GL_TEXTURE_2D);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
  glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, color);
  params(GL_TEXTURE_2D, GL_LINEAR, GL_CLAMP);
  textured_quad(0, 1);
  dump("clamp-color");
  rgb_at(0, H / 2, &r, &g, &b);
  check("GL_CLAMP with no border texels mixes the border color", b > 0x50 && r > 0x50);
  expect("GL_CLAMP with no border texels: the middle is red", W / 2, H / 2, 0xFF0000, 8);
  glDisable(GL_TEXTURE_2D);
}

/* A 1D texture with a border: one row, a border texel at each end. */
static void test_1d(void) {
  GLubyte img[4 * 4];
  GLint v = 0;
  int r, g, b;
  reset();
  fill(img, 4, 1, 1, red, green);
  glEnable(GL_TEXTURE_1D);
  glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glTexImage1D with a border", glGetError() == GL_NO_ERROR);
  glGetTexLevelParameteriv(GL_TEXTURE_1D, 0, GL_TEXTURE_HEIGHT, &v);
  check("GL_TEXTURE_HEIGHT of a 1D texture with a border", v == 1);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  params(GL_TEXTURE_1D, GL_LINEAR, GL_CLAMP);
  textured_quad(0, 1);
  dump("clamp-1d");
  expect("1D GL_CLAMP: the middle is red", W / 2, H / 2, 0xFF0000, 8);
  rgb_at(0, H / 2, &r, &g, &b);
  check("1D GL_CLAMP: the left edge mixes the green border", g > 0x50 && r > 0x50);
  rgb_at(W / 2, 0, &r, &g, &b);
  check("1D GL_CLAMP: t does not use the border", g < 0x10);

  /* glCopyTexImage1D with a border takes width pixels from one row. */
  glClearColor(0, 0, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glCopyTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA, 0, 0, 6, 1);
  check("glCopyTexImage1D with a border", glGetError() == GL_NO_ERROR);
  glGetTexLevelParameteriv(GL_TEXTURE_1D, 0, GL_TEXTURE_WIDTH, &v);
  check("glCopyTexImage1D: GL_TEXTURE_WIDTH", v == 6);
  glDisable(GL_TEXTURE_1D);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_2d();
  test_color();
  test_1d();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl border\n");
  return 0;
}
