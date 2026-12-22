/* atifs.c - the tests of the ATI fragment shaders in softgl
 * (GL_ATI_fragment_shader): the objects, the texture samples, the
 * instructions and their modifiers, the pairs, the constants, two
 * passes, the fog, the errors and the display lists.
 *
 *     atifs [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

static GLuint tex, first;

/* Draws a quad from -1 to 1 at depth z with the texture coordinates 0
 * to 1 and color r, g, b, with texture 0 and the shader on. */
static void quad_z(GLfloat r, GLfloat g, GLfloat b, GLfloat z) {
  reset();
  glEnable(GL_TEXTURE_2D);
  glEnable(GL_FRAGMENT_SHADER_ATI);
  glColor3f(r, g, b);
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glVertex3f(-1, -1, z);
  glTexCoord2f(1, 0);
  glVertex3f(1, -1, z);
  glTexCoord2f(1, 1);
  glVertex3f(1, 1, z);
  glTexCoord2f(0, 1);
  glVertex3f(-1, 1, z);
  glEnd();
  glDisable(GL_FRAGMENT_SHADER_ATI);
  glDisable(GL_TEXTURE_2D);
  glFinish();
}

/* Draws the quad at depth 0. */
static void quad(GLfloat r, GLfloat g, GLfloat b) { quad_z(r, g, b, 0.0f); }

/* Sets constant i of the shader that is defined, or the global
 * constant i outside a definition. */
static void con(int i, GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  GLfloat v[4];
  v[0] = r;
  v[1] = g;
  v[2] = b;
  v[3] = a;
  glSetFragmentShaderConstantATI(GL_CON_0_ATI + (GLuint)i, v);
}

/* Defines shader id: REG_0 = op(arg1, arg2, arg3) with the modifiers
 * given, and alpha 1. */
static void define3(GLuint id, GLenum op, GLuint mod, GLuint a1, GLuint r1, GLuint m1, GLuint a2, GLuint r2,
                    GLuint m2, GLuint a3, GLuint r3, GLuint m3) {
  glBindFragmentShaderATI(id);
  glBeginFragmentShaderATI();
  glColorFragmentOp3ATI(op, GL_REG_0_ATI, GL_NONE, mod, a1, r1, m1, a2, r2, m2, a3, r3, m3);
  glAlphaFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_ONE, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
}

/* Tests the objects and the queries. */
static void test_objects(void) {
  GLint v = 0;
  first = glGenFragmentShadersATI(8);
  check("glGenFragmentShadersATI", first != 0);
  glGenFragmentShadersATI(0);
  check("glGenFragmentShadersATI(0)", glGetError() == GL_INVALID_VALUE);
  glGetIntegerv(GL_NUM_FRAGMENT_REGISTERS_ATI, &v);
  check("GL_NUM_FRAGMENT_REGISTERS_ATI", v == 6);
  glGetIntegerv(GL_NUM_FRAGMENT_CONSTANTS_ATI, &v);
  check("GL_NUM_FRAGMENT_CONSTANTS_ATI", v == 8);
  glGetIntegerv(GL_NUM_PASSES_ATI, &v);
  check("GL_NUM_PASSES_ATI", v == 2);
  glGetIntegerv(GL_NUM_INSTRUCTIONS_PER_PASS_ATI, &v);
  check("GL_NUM_INSTRUCTIONS_PER_PASS_ATI", v == 8);
  glGetIntegerv(GL_COLOR_ALPHA_PAIRING_ATI, &v);
  check("GL_COLOR_ALPHA_PAIRING_ATI", v == GL_TRUE);
  check("GL_FRAGMENT_SHADER_ATI is off at first", !glIsEnabled(GL_FRAGMENT_SHADER_ATI));
  check("no error after the queries", glGetError() == GL_NO_ERROR);
}

/* Tests the texture samples and the instructions. */
static void test_draw(void) {
  /* A texture sample times the primary color. */
  glBindFragmentShaderATI(first);
  glBeginFragmentShaderATI();
  glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
  glColorFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE,
                        GL_PRIMARY_COLOR_ARB, GL_NONE, GL_NONE);
  glAlphaFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_PRIMARY_COLOR_ARB, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  check("a valid shader", glGetError() == GL_NO_ERROR);
  quad(0.5f, 0.5f, 0.5f);
  dump("modulate");
  expect("the texture times the primary color: red", 16, 16, 0x800000, 2);
  expect("the texture times the primary color: white", 48, 48, 0x808080, 2);

  /* A projected sample: (s / q, t / q). */
  glBindFragmentShaderATI(first + 1);
  glBeginFragmentShaderATI();
  glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STQ_DQ_ATI);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  reset();
  glEnable(GL_TEXTURE_2D);
  glEnable(GL_FRAGMENT_SHADER_ATI);
  glBegin(GL_QUADS);
  glTexCoord4f(1.5f, 0.5f, 0, 2);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
  glDisable(GL_FRAGMENT_SHADER_ATI);
  glDisable(GL_TEXTURE_2D);
  glFinish();
  expect("SWIZZLE_STQ_DQ_ATI divides by q", 32, 32, 0x00FF00, 2);

  /* The constants of the shader and the global constants. */
  glBindFragmentShaderATI(first + 2);
  glBeginFragmentShaderATI();
  con(0, 0, 1, 0, 1);
  glColorFragmentOp2ATI(GL_ADD_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_CON_0_ATI, GL_NONE, GL_NONE, GL_CON_1_ATI,
                        GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  con(0, 1, 0, 0, 1);
  con(1, 0, 0, 1, 1);
  quad(0, 0, 0);
  dump("constants");
  expect("a constant of the shader replaces the global constant", 32, 32, 0x00FFFF, 2);

  /* The argument modifiers, in the order COMP, BIAS, 2X, NEGATE. */
  con(2, 0.25f, 0.75f, 0.5f, 1);
  define3(first + 3, GL_MAD_ATI, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_COMP_BIT_ATI, GL_ONE, GL_NONE, GL_NONE, GL_ZERO,
          GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("GL_COMP_BIT_ATI", 32, 32, 0xBF4080, 2);
  define3(first + 3, GL_MAD_ATI, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_BIAS_BIT_ATI | GL_2X_BIT_ATI, GL_ONE, GL_NONE,
          GL_NONE, GL_ZERO, GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("GL_BIAS_BIT_ATI and GL_2X_BIT_ATI", 32, 32, 0x008000, 2);
  define3(first + 3, GL_MAD_ATI, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NEGATE_BIT_ATI, GL_ONE, GL_NONE, GL_NONE,
          GL_ONE, GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("GL_NEGATE_BIT_ATI", 32, 32, 0xBF4080, 2);
  define3(first + 3, GL_MAD_ATI, GL_NONE, GL_CON_2_ATI, GL_GREEN, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_ZERO,
          GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("the replication of green", 32, 32, 0xBFBFBF, 2);

  /* The destination modifiers. */
  define3(first + 3, GL_MAD_ATI, GL_HALF_BIT_ATI, GL_CON_2_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_ZERO,
          GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("GL_HALF_BIT_ATI", 32, 32, 0x206040, 2);
  define3(first + 3, GL_MAD_ATI, GL_4X_BIT_ATI | GL_SATURATE_BIT_ATI, GL_CON_2_ATI, GL_NONE, GL_NONE, GL_ONE,
          GL_NONE, GL_NONE, GL_ZERO, GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("GL_4X_BIT_ATI and GL_SATURATE_BIT_ATI", 32, 32, 0xFFFFFF, 2);

  /* The other instructions. */
  con(3, 1, 0, 0, 1);
  con(4, 0, 0, 1, 1);
  define3(first + 4, GL_CND_ATI, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_CON_3_ATI, GL_NONE, GL_NONE, GL_CON_2_ATI,
          GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("CND_ATI", 32, 32, 0xFFFF00, 2); /* 0.25 and 0.5: arg2; 0.75: arg1 */
  define3(first + 4, GL_CND0_ATI, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_CON_3_ATI, GL_NONE, GL_NONE, GL_CON_2_ATI,
          GL_NONE, GL_BIAS_BIT_ATI);
  quad(0, 0, 0);
  expect("CND0_ATI", 32, 32, 0xFFFFFF, 2); /* -0.25: arg2; 0.25 and 0: arg1 */
  define3(first + 4, GL_LERP_ATI, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NONE, GL_CON_3_ATI, GL_NONE, GL_NONE, GL_ONE,
          GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("LERP_ATI", 32, 32, 0xFF4080, 2);
  check("no error in the definitions", glGetError() == GL_NO_ERROR);
  define3(first + 4, GL_DOT2_ADD_ATI, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NONE,
          GL_CON_2_ATI, GL_NONE, GL_NONE);
  quad(0, 0, 0);
  expect("DOT2_ADD_ATI", 32, 32, 0xFFFFFF, 2); /* 0.0625 + 0.5625 + 0.5 = 1.125 */
  glBindFragmentShaderATI(first + 4);
  glBeginFragmentShaderATI();
  glColorFragmentOp2ATI(GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NONE, GL_CON_3_ATI,
                        GL_NONE, GL_NONE);
  glAlphaFragmentOp2ATI(GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_ZERO, GL_NONE, GL_NONE, GL_ZERO, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  check("DOT3_ATI in a pair", glGetError() == GL_NO_ERROR);
  quad(0, 0, 0);
  expect("DOT3_ATI", 32, 32, 0x404040, 2);

  /* The color and alpha instructions of a pair read the registers
   * before the pair. */
  glBindFragmentShaderATI(first + 5);
  glBeginFragmentShaderATI();
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE);
  glAlphaFragmentOp1ATI(GL_MOV_ATI, GL_REG_1_ATI, GL_NONE, GL_REG_0_ATI, GL_BLUE, GL_NONE);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_GREEN_BIT_ATI, GL_NONE, GL_REG_1_ATI, GL_ALPHA, GL_NONE);
  glEndFragmentShaderATI();
  quad(0, 0, 0);
  dump("pair");
  expect("the alpha instruction of a pair reads the old register", 32, 32, 0xFF00FF, 2);

  /* Two passes: a dependent texture read. */
  glBindFragmentShaderATI(first + 6);
  glBeginFragmentShaderATI();
  glPassTexCoordATI(GL_REG_1_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_1_ATI, GL_RED_BIT_ATI, GL_NONE, GL_CON_2_ATI, GL_GREEN, GL_NONE);
  glSampleMapATI(GL_REG_0_ATI, GL_REG_1_ATI, GL_SWIZZLE_STR_ATI);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  check("a shader of two passes", glGetError() == GL_NO_ERROR);
  quad(0, 0, 0);
  dump("twopass");
  expect("a dependent read in the second pass", 16, 16, 0x00FF00, 2);
  expect("a dependent read in the second pass, top", 16, 48, 0xFFFFFF, 2);

  /* The fog comes after the shader. */
  {
    GLfloat blue[4] = {0, 0, 1, 1};
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0.0f);
    glFogf(GL_FOG_END, 2.0f);
    glFogfv(GL_FOG_COLOR, blue);
    define3(first + 7, GL_MAD_ATI, GL_NONE, GL_CON_3_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_ZERO,
            GL_NONE, GL_NONE);
    quad_z(0, 0, 0, -1.0f);
    dump("fog");
    expect("the fog after the shader", 32, 32, 0x800080, 3);
    glDisable(GL_FOG);
  }
}

/* Tests the errors. */
static void test_errors(void) {
  int i;
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE);
  check("an instruction outside a definition", glGetError() == GL_INVALID_OPERATION);
  glEndFragmentShaderATI();
  check("glEndFragmentShaderATI outside a definition", glGetError() == GL_INVALID_OPERATION);
  glBindFragmentShaderATI(first + 7);
  glBeginFragmentShaderATI();
  glBeginFragmentShaderATI();
  check("glBeginFragmentShaderATI in a definition", glGetError() == GL_INVALID_OPERATION);
  glBindFragmentShaderATI(first);
  check("glBindFragmentShaderATI in a definition", glGetError() == GL_INVALID_OPERATION);
  glPassTexCoordATI(GL_REG_0_ATI, GL_REG_1_ATI, GL_SWIZZLE_STR_ATI);
  check("a register as coordinates in the first pass", glGetError() == GL_INVALID_OPERATION);
  {
    /* A register past the last texture unit (only with fewer units than
     * registers), and a register past REG_5_ATI. */
    GLint units = 0;
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    if (units < 6) {
      glSampleMapATI(GL_REG_0_ATI + (GLuint)units, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
      check("a sample into a register with no texture unit", glGetError() == GL_INVALID_ENUM);
    }
    glSampleMapATI(GL_REG_5_ATI + 1, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
    check("a sample into a register past REG_5_ATI", glGetError() == GL_INVALID_ENUM);
  }
  glColorFragmentOp3ATI(GL_MAD_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_CON_0_ATI, GL_NONE, GL_NONE, GL_CON_1_ATI,
                        GL_NONE, GL_NONE, GL_CON_2_ATI, GL_NONE, GL_NONE);
  check("three different constants", glGetError() == GL_INVALID_OPERATION);
  glAlphaFragmentOp2ATI(GL_DOT3_ATI, GL_REG_0_ATI, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE);
  check("an alpha DOT3_ATI with no color DOT3_ATI", glGetError() == GL_INVALID_OPERATION);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_SECONDARY_INTERPOLATOR_ATI, GL_ALPHA,
                        GL_NONE);
  check("the alpha of the secondary color", glGetError() == GL_INVALID_OPERATION);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_2X_BIT_ATI | GL_4X_BIT_ATI, GL_ONE, GL_NONE, GL_NONE);
  check("two scales", glGetError() == GL_INVALID_ENUM);
  glEndFragmentShaderATI();
  glBindFragmentShaderATI(first + 7);
  glBeginFragmentShaderATI();
  for (i = 0; i < 9; i++)
    glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE);
  check("nine pairs in a pass", glGetError() == GL_INVALID_OPERATION);
  glEndFragmentShaderATI();
  glBeginFragmentShaderATI();
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_PRIMARY_COLOR_ARB, GL_NONE, GL_NONE);
  glSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI);
  glColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE);
  glEndFragmentShaderATI();
  check("the primary color in the first pass of two", glGetError() == GL_INVALID_OPERATION);
  /* An invalid shader: the fixed functions draw. */
  quad(0, 1, 0);
  expect("a shader that is not valid is not used", 48, 48, 0x00FF00, 2);
  glGenFragmentShadersATI(0);
  glGetError();
}

/* Tests the display lists and the delete. */
static void test_lists(void) {
  GLuint list = glGenLists(1);
  define3(first + 3, GL_MAD_ATI, GL_NONE, GL_CON_5_ATI, GL_NONE, GL_NONE, GL_ONE, GL_NONE, GL_NONE, GL_ZERO,
          GL_NONE, GL_NONE);
  glBindFragmentShaderATI(first);
  glNewList(list, GL_COMPILE);
  glBindFragmentShaderATI(first + 3);
  con(5, 1, 0, 1, 1);
  glEndList();
  con(5, 0, 0, 0, 1);
  glCallList(list);
  quad(0, 0, 0);
  expect("glBindFragmentShaderATI and the constant in a list", 32, 32, 0xFF00FF, 2);
  glDeleteLists(list, 1);
  glDeleteFragmentShaderATI(first + 3);
  quad(0, 1, 0);
  expect("a deleted shader is not used", 48, 48, 0x00FF00, 2);
}

/* Makes the 2 x 2 texture of unit 0: red, green (row t = 0), blue,
 * white (row t = 1), with nearest filters. */
static void make_texture(void) {
  static const GLubyte img[2 * 2 * 3] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255};
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_ATI_fragment_shader", ext && strstr(ext, "GL_ATI_fragment_shader") != NULL);
  make_texture();
  test_objects();
  test_draw();
  test_errors();
  test_lists();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  glDeleteTextures(1, &tex);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl atifs\n");
  return 0;
}
