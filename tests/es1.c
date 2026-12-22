/* es1.c - the tests of the OpenGL ES 1.1 features of softgl, through
 * the OpenGL headers: the version strings, the fixed-point functions,
 * GL_FIXED arrays, glGetFixedv, the matrix queries, the point size
 * array, paletted textures and texture rectangles (glDrawTex*OES).
 *
 *     es1 [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The fixed-point value of the integer n. */
#define X(n) ((GLfixed)((n) * 65536))

/* Tests the version strings and the extension list of an OpenGL ES 1.1
 * context. */
static void test_strings(void) {
  const char *v = (const char *)glGetString(GL_VERSION);
  const char *e = (const char *)glGetString(GL_EXTENSIONS);
  GLint n = 0, i, found = 0;
  check("GL_VERSION is OpenGL ES-CM 1.1", v && strncmp(v, "OpenGL ES-CM 1.1", 16) == 0);
  check("GL_EXTENSIONS has GL_OES_fixed_point", e && strstr(e, "GL_OES_fixed_point") != NULL);
  check("GL_EXTENSIONS has GL_OES_draw_texture", e && strstr(e, "GL_OES_draw_texture") != NULL);
  check("GL_EXTENSIONS has no GL_ARB_ names", e && strstr(e, "GL_ARB_") == NULL);
  check("no error after the strings", glGetError() == GL_NO_ERROR);
  check("no shading language", glGetString(GL_SHADING_LANGUAGE_VERSION) == NULL);
  check("GL_SHADING_LANGUAGE_VERSION is GL_INVALID_ENUM", glGetError() == GL_INVALID_ENUM);
  glGetIntegerv(GL_NUM_EXTENSIONS, &n);
  for (i = 0; i < n; i++)
    if (strcmp((const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i), "GL_OES_query_matrix") == 0) found = 1;
  check("glGetStringi gives GL_OES_query_matrix", found);
}

/* Tests the fixed-point functions: a clear color, an orthographic
 * matrix, a color and a GL_FIXED vertex array draw a quad. */
static void test_fixed(void) {
  static const GLfixed quad[8] = {X(16), X(16), X(48), X(16), X(48), X(48), X(16), X(48)};
  GLfixed f[4];
  GLint mode = 0;
  reset();
  glClearColorxOES(0, 0, X(1), X(1));
  glClear(GL_COLOR_BUFFER_BIT);
  glMatrixMode(GL_PROJECTION);
  glOrthoxOES(0, X(W), 0, X(H), X(-1), X(1));
  glMatrixMode(GL_MODELVIEW);
  glColor4xOES(X(1), 0x8000, 0, X(1));
  glVertexPointer(2, GL_FIXED, 0, quad);
  glEnableClientState(GL_VERTEX_ARRAY);
  glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
  glDisableClientState(GL_VERTEX_ARRAY);
  dump("fixed");
  expect("fixed-point quad", 32, 32, 0xFF8000, 2);
  expect("fixed-point clear color", 4, 4, 0x0000FF, 0);
  glGetFixedvOES(GL_COLOR_CLEAR_VALUE, f);
  check("glGetFixedv of the clear color", f[0] == 0 && f[2] == X(1) && f[3] == X(1));
  glGetFixedvOES(GL_DEPTH_FUNC, f);
  check("glGetFixedv of an enum is not scaled", f[0] == GL_LESS);
  /* An enum parameter keeps its value. */
  glTexParameterxOES(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &mode);
  check("glTexParameterx of an enum", mode == GL_NEAREST);
  glLineWidthxOES(X(3));
  glGetFixedvOES(GL_LINE_WIDTH, f);
  check("glLineWidthx", f[0] == X(3));
  glLineWidthxOES(X(1));
  check("no error after the fixed-point functions", glGetError() == GL_NO_ERROR);
}

/* Tests the float functions of GL_OES_single_precision and the
 * fixed-point clip plane query. */
static void test_single(void) {
  static const GLfloat eq[4] = {1, 0, 0, -0.5f};
  GLfloat got[4] = {0, 0, 0, 0};
  GLfixed gx[4] = {0, 0, 0, 0};
  GLfloat range[2] = {0, 0};
  reset();
  glClipPlanefOES(GL_CLIP_PLANE0, eq);
  glGetClipPlanefOES(GL_CLIP_PLANE0, got);
  check("glGetClipPlanef", got[0] == 1 && got[3] == -0.5f);
  glGetClipPlanexOES(GL_CLIP_PLANE0, gx);
  check("glGetClipPlanex", gx[0] == X(1) && gx[3] == -0x8000);
  glDepthRangefOES(0.25f, 0.75f);
  glGetFloatv(GL_DEPTH_RANGE, range);
  check("glDepthRangef", range[0] == 0.25f && range[1] == 0.75f);
  glDepthRangefOES(0, 1);
}

/* Tests glQueryMatrixxOES and the FLOAT_AS_INT_BITS matrix queries of
 * GL_OES_matrix_get. */
static void test_matrix(void) {
  GLfixed m[16];
  GLint e[16], bits[16];
  GLfloat two = 2.0f;
  GLint two_bits;
  GLbitfield bad;
  reset();
  glTranslatexOES(X(2), 0, 0);
  bad = glQueryMatrixxOES(m, e);
  check("glQueryMatrixx status", bad == 0);
  check("glQueryMatrixx values", m[0] == X(1) && m[12] == X(2) && m[13] == 0 && e[12] == 0);
  glScalef(1e6f, 1, 1);
  bad = glQueryMatrixxOES(m, e);
  check("glQueryMatrixx marks a value that does not fit", bad == 1u);
  glLoadIdentity();
  glTranslatef(2, 0, 0);
  glGetIntegerv(GL_MODELVIEW_MATRIX_FLOAT_AS_INT_BITS_OES, bits);
  memcpy(&two_bits, &two, sizeof two_bits);
  check("GL_MODELVIEW_MATRIX_FLOAT_AS_INT_BITS_OES", bits[12] == two_bits);
}

/* Tests the point size array: a point of size 1 and a point of size 9
 * from a GL_FIXED array. */
static void test_point_size(void) {
  static const GLfloat pts[4] = {16.5f, 32.5f, 48.5f, 32.5f};
  static const GLfixed sizes[2] = {X(1), X(9)};
  GLint type = 0;
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glColor3f(1, 1, 1);
  glVertexPointer(2, GL_FLOAT, 0, pts);
  glPointSizePointerOES(GL_FIXED, 0, sizes);
  glEnableClientState(GL_VERTEX_ARRAY);
  glEnableClientState(GL_POINT_SIZE_ARRAY_OES);
  glDrawArrays(GL_POINTS, 0, 2);
  glDisableClientState(GL_POINT_SIZE_ARRAY_OES);
  glDisableClientState(GL_VERTEX_ARRAY);
  dump("psize");
  expect("point of size 1", 16, 32, 0xFFFFFF, 0);
  expect("point of size 1 is small", 18, 32, 0x000000, 0);
  expect("point of size 9", 48, 32, 0xFFFFFF, 0);
  expect("point of size 9 is large", 51, 35, 0xFFFFFF, 0);
  glGetIntegerv(GL_POINT_SIZE_ARRAY_TYPE_OES, &type);
  check("GL_POINT_SIZE_ARRAY_TYPE_OES", type == GL_FIXED);
  glPointSizePointerOES(GL_SHORT, 0, sizes);
  check("glPointSizePointerOES of GL_SHORT", glGetError() == GL_INVALID_ENUM);
}

/* Makes a 2 x 2 GL_PALETTE4_RGBA8_OES texture with the texels red,
 * green (bottom row), blue and white (top row). */
static void palette4_texture(void) {
  GLubyte data[16 * 4 + 2];
  memset(data, 0, sizeof data);
  memcpy(data, "\xFF\x00\x00\xFF" "\x00\xFF\x00\xFF" "\x00\x00\xFF\xFF" "\xFF\xFF\xFF\xFF", 16);
  data[64] = 0x01; /* the high nibble comes first */
  data[65] = 0x23;
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_PALETTE4_RGBA8_OES, 2, 2, 0, (GLsizei)sizeof data, data);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

/* Tests paletted textures and texture rectangles: a 2 x 2 paletted
 * texture fills the window, and then a crop rectangle shows one texel
 * in a smaller rectangle. */
static void test_palette_drawtex(void) {
  static const GLint crop_all[4] = {0, 0, 2, 2}, crop_one[4] = {1, 1, 1, 1};
  GLubyte mip[256 * 3 + 4 * 4 + 2 * 2 + 1];
  GLint got[4] = {0, 0, 0, 0};
  GLuint tex;
  reset();
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  palette4_texture();
  check("no error after the paletted texture", glGetError() == GL_NO_ERROR);
  glEnable(GL_TEXTURE_2D);
  glColor3f(1, 1, 1);
  glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, crop_all);
  glDrawTexiOES(0, 0, 0, W, H);
  dump("palette");
  expect("texel 0", 16, 16, 0xFF0000, 0);
  expect("texel 1", 48, 16, 0x00FF00, 0);
  expect("texel 2", 16, 48, 0x0000FF, 0);
  expect("texel 3", 48, 48, 0xFFFFFF, 0);
  /* A crop rectangle of one texel, drawn at 8, 8 with fixed-point
   * values. */
  glClear(GL_COLOR_BUFFER_BIT);
  glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, crop_one);
  glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, got);
  check("glGetTexParameteriv of the crop rectangle", got[0] == 1 && got[1] == 1 && got[2] == 1 && got[3] == 1);
  glDrawTexxOES(X(8), X(8), 0, X(16), X(16));
  dump("drawtex");
  expect("cropped texel", 16, 16, 0xFFFFFF, 0);
  expect("outside the rectangle", 30, 30, 0x000000, 0);
  glDrawTexiOES(0, 0, 0, 0, 4);
  check("glDrawTexi of width 0", glGetError() == GL_INVALID_VALUE);
  glDisable(GL_TEXTURE_2D);
  /* A GL_PALETTE8_RGB8_OES texture with all levels of a 4 x 4 image:
   * the palette, then 16 + 4 + 1 indices. */
  memset(mip, 0, sizeof mip);
  glCompressedTexImage2D(GL_TEXTURE_2D, -2, GL_PALETTE8_RGB8_OES, 4, 4, 0, 256 * 3 + 16 + 4 + 1, mip);
  check("paletted texture with all levels", glGetError() == GL_NO_ERROR);
  glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_PALETTE8_RGB8_OES, 4, 4, 0, 256 * 3 + 15, mip);
  check("paletted texture too small", glGetError() == GL_INVALID_VALUE);
  glDeleteTextures(1, &tex);
}

/* Runs the tests on an OpenGL ES 1.1 context. */
int main(int argc, char **argv) {
  sgl_context *ctx = sgl_create_es_context(NULL, 1);
  prefix = argc > 1 ? argv[1] : NULL;
  check("no ES 2.0 context yet", sgl_create_es_context(NULL, 3) == NULL);
  if (!ctx || !sgl_set_buffer(ctx, W, H, pixels, W) || !sgl_make_current(ctx)) {
    printf("FAIL: no context\n");
    return 1;
  }
  test_strings();
  test_fixed();
  test_single();
  test_matrix();
  test_point_size();
  test_palette_drawtex();
  sgl_make_current(NULL);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl es1\n");
  return 0;
}
