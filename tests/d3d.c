/* d3d.c - the tests of the softgl features that a Direct3D layer
 * (softgfx) uses: eight texture units and depth and stencil memory of
 * the caller.
 *
 *     d3d [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* Draws a quad that covers the window at object z z. */
static void full_quad(GLfloat z) {
  glBegin(GL_QUADS);
  glVertex3f(-1, -1, z);
  glVertex3f(1, -1, z);
  glVertex3f(1, 1, z);
  glVertex3f(-1, 1, z);
  glEnd();
}

/* Tests eight texture units: each unit adds a 1x1 texture of a
 * different value to the color, through the fixed function and through
 * an ARB fragment program that reads the coordinates of unit 7. */
static void test_units(void) {
  static const char fp[] = "!!ARBfp1.0\n"
                           "TEX result.color, fragment.texcoord[7], texture[7], 2D;\n"
                           "END\n";
  GLuint tex[8], prog;
  GLint n = 0, u;
  reset();
  glGetIntegerv(GL_MAX_TEXTURE_UNITS, &n);
  /* A build for a small machine can have fewer units. */
  check("GL_MAX_TEXTURE_UNITS is 1 or more", n >= 1);
  if (n < 8) return;
  glGenTextures(8, tex);
  for (u = 0; u < 8; u++) {
    /* Unit u adds 0x10 to red for even units, and to green for odd. */
    GLubyte texel[4] = {(GLubyte)(u & 1 ? 0 : 0x10), (GLubyte)(u & 1 ? 0x10 : 0), 0, 0xFF};
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    glBindTexture(GL_TEXTURE_2D, tex[u]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
    glEnable(GL_TEXTURE_2D);
  }
  glColor3f(0, 0, 0);
  full_quad(0);
  dump("units");
  expect("eight units add their textures", 32, 32, 0x404000, 1);
  /* Turn off the units and read unit 7 from a fragment program. */
  for (u = 0; u < 8; u++) {
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    glDisable(GL_TEXTURE_2D);
  }
  glActiveTexture(GL_TEXTURE0);
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)(sizeof fp - 1), fp);
  check("the fragment program with unit 7 loads", glGetError() == GL_NO_ERROR);
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glMultiTexCoord2f(GL_TEXTURE7, 0.5f, 0.5f);
  full_quad(0);
  expect("a fragment program reads unit 7", 32, 32, 0x001000, 1);
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDeleteProgramsARB(1, &prog);
  glDeleteTextures(8, tex);
  check("no error with eight units", glGetError() == GL_NO_ERROR);
}

/* Gives element i of the depth buffer d of sgl_depth_bits() bits as a
 * value from 0 (near) to 1 (far). */
static double depth_at(const void *d, int i) {
  if (sgl_depth_bits() == 16) return (double)((const uint16_t *)d)[i] / 65535.0;
  return (double)((const uint32_t *)d)[i] / 2147483647.0;
}

/* Tests depth and stencil memory of the caller: each of two depth
 * buffers keeps its contents when the context changes between them. */
static void test_depth_memory(sgl_context *ctx) {
  size_t bytes = (size_t)W * H * (size_t)(sgl_depth_bits() / 8);
  void *a = malloc(bytes), *b = malloc(bytes);
  uint8_t *st = (uint8_t *)malloc((size_t)W * H);
  int centre = (H / 2) * W + W / 2;
  reset();
  check("the depth bits are 16 or 32", sgl_depth_bits() == 16 || sgl_depth_bits() == 32);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);
  /* Buffer a: cleared to 0.25. Buffer b: cleared to 1. */
  check("depth buffer a", sgl_set_depth_buffer(ctx, a, NULL));
  glClearDepth(0.25);
  glClear(GL_DEPTH_BUFFER_BIT);
  check("depth buffer b", sgl_set_depth_buffer(ctx, b, NULL));
  glClearDepth(1.0);
  glClear(GL_DEPTH_BUFFER_BIT);
  check("buffer a keeps 0.25", depth_at(a, centre) > 0.24 && depth_at(a, centre) < 0.26);
  check("buffer b has 1", depth_at(b, centre) > 0.99);
  /* z 0 is window depth 0.5: it passes on b and not on a. */
  glColor3f(1, 0, 0);
  full_quad(0);
  expect("the quad passes on buffer b", 32, 32, 0xFF0000, 0);
  check("buffer b has the depth of the quad", depth_at(b, centre) > 0.49 && depth_at(b, centre) < 0.51);
  sgl_set_depth_buffer(ctx, a, NULL);
  glColor3f(0, 1, 0);
  full_quad(0);
  expect("the quad fails on buffer a", 32, 32, 0xFF0000, 0);
  /* glReadPixels reads the memory of the caller. */
  {
    GLfloat z = 0.0f;
    glReadPixels(32, 32, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
    check("glReadPixels reads buffer a", z > 0.24f && z < 0.26f);
  }
  /* Stencil memory of the caller. */
  memset(st, 0, (size_t)W * H);
  check("stencil memory", sgl_set_depth_buffer(ctx, a, st));
  glClearStencil(5);
  glClear(GL_STENCIL_BUFFER_BIT);
  check("the stencil clear writes the memory of the caller", st[centre] == 5 && st[0] == 5);
  glEnable(GL_STENCIL_TEST);
  glStencilFunc(GL_ALWAYS, 9, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
  glDepthFunc(GL_ALWAYS);
  full_quad(0);
  check("the stencil test writes the memory of the caller", st[centre] == 9);
  glDisable(GL_STENCIL_TEST);
  glDepthFunc(GL_LESS);
  /* NULL gives the buffers back to softgl: a new depth buffer is far. */
  check("buffers of softgl again", sgl_set_depth_buffer(ctx, NULL, NULL));
  glColor3f(0, 0, 1);
  full_quad(0.5f);
  expect("the new depth buffer is far", 32, 32, 0x0000FF, 0);
  /* A new size gives the buffers back to softgl, and does not free the
   * memory of the caller. */
  sgl_set_depth_buffer(ctx, b, st);
  check("a new size", sgl_set_buffer(ctx, W / 2, H / 2, pixels, W));
  check("the old size again", sgl_set_buffer(ctx, W, H, pixels, W));
  glDisable(GL_DEPTH_TEST);
  check("no error with depth memory", glGetError() == GL_NO_ERROR);
  free(a);
  free(b);
  free(st);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_units();
  test_depth_memory(ctx);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl d3d\n");
  return 0;
}
