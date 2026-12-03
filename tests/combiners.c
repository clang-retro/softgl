/* combiners.c - the tests of the register combiners in softgl
 * (GL_NV_register_combiners and GL_NV_register_combiners2): the
 * default state, the input mappings, the dot products, the mux, the
 * scale and bias, the final combiner, the fog, the constants of each
 * stage, the errors, glPushAttrib and the display lists.
 *
 *     combiners [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

static GLuint tex;
static int use_tex; /* the quads have texture 0 on */

/* Draws a quad from -1 to 1 at depth z with the texture coordinates 0
 * to 1 and color r, g, b, with the register combiners on. */
static void quad_z(GLfloat r, GLfloat g, GLfloat b, GLfloat z) {
  reset();
  if (use_tex) glEnable(GL_TEXTURE_2D);
  glEnable(GL_REGISTER_COMBINERS_NV);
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
  glDisable(GL_REGISTER_COMBINERS_NV);
  glFinish();
}

/* Draws the quad at depth 0. */
static void quad(GLfloat r, GLfloat g, GLfloat b) { quad_z(r, g, b, 0.0f); }

/* Sets the constant colors 0 and 1. */
static void constants(GLfloat r0, GLfloat g0, GLfloat b0, GLfloat a0, GLfloat r1, GLfloat g1, GLfloat b1,
                      GLfloat a1) {
  GLfloat c0[4], c1[4];
  c0[0] = r0;
  c0[1] = g0;
  c0[2] = b0;
  c0[3] = a0;
  c1[0] = r1;
  c1[1] = g1;
  c1[2] = b1;
  c1[3] = a1;
  glCombinerParameterfvNV(GL_CONSTANT_COLOR0_NV, c0);
  glCombinerParameterfvNV(GL_CONSTANT_COLOR1_NV, c1);
}

/* Sets general stage s to spare0 = A * B (RGB) with A and B given, and
 * C and D zero. */
static void stage_ab(GLenum s, GLenum a, GLenum am, GLenum b, GLenum bm) {
  glCombinerInputNV(s, GL_RGB, GL_VARIABLE_A_NV, a, am, GL_RGB);
  glCombinerInputNV(s, GL_RGB, GL_VARIABLE_B_NV, b, bm, GL_RGB);
  glCombinerInputNV(s, GL_RGB, GL_VARIABLE_C_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glCombinerInputNV(s, GL_RGB, GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glCombinerOutputNV(s, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE, GL_FALSE, GL_FALSE,
                     GL_FALSE);
}

/* Sets the first state of the combiners again. */
static void defaults(void) {
  int i;
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 1);
  glCombinerParameteriNV(GL_COLOR_SUM_CLAMP_NV, GL_TRUE);
  constants(0, 0, 0, 0, 0, 0, 0, 0);
  for (i = 0; i < 2; i++) {
    GLenum s = GL_COMBINER0_NV + (GLenum)i;
    glCombinerInputNV(s, GL_RGB, GL_VARIABLE_A_NV, GL_PRIMARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(s, GL_RGB, GL_VARIABLE_B_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB);
    glCombinerInputNV(s, GL_RGB, GL_VARIABLE_C_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(s, GL_RGB, GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glCombinerInputNV(s, GL_ALPHA, GL_VARIABLE_A_NV, GL_PRIMARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glCombinerInputNV(s, GL_ALPHA, GL_VARIABLE_B_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA);
    glCombinerInputNV(s, GL_ALPHA, GL_VARIABLE_C_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glCombinerInputNV(s, GL_ALPHA, GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
    glCombinerOutputNV(s, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE, GL_FALSE,
                       GL_FALSE, GL_FALSE);
    glCombinerOutputNV(s, GL_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE, GL_FALSE,
                       GL_FALSE, GL_FALSE);
  }
  glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
  glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_SPARE0_PLUS_SECONDARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_C_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_E_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_F_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
  glDisable(GL_TEXTURE_2D);
  glDisable(GL_FOG);
  glDisable(GL_PER_STAGE_CONSTANTS_NV);
}

/* Tests the first state and the queries. */
static void test_state(void) {
  GLint v = 0;
  GLfloat f[4] = {1, 1, 1, 1};
  glGetIntegerv(GL_MAX_GENERAL_COMBINERS_NV, &v);
  check("GL_MAX_GENERAL_COMBINERS_NV is 8", v == 8);
  glGetIntegerv(GL_NUM_GENERAL_COMBINERS_NV, &v);
  check("GL_NUM_GENERAL_COMBINERS_NV is 1 at first", v == 1);
  glGetIntegerv(GL_COLOR_SUM_CLAMP_NV, &v);
  check("GL_COLOR_SUM_CLAMP_NV is true at first", v == GL_TRUE);
  glGetFloatv(GL_CONSTANT_COLOR0_NV, f);
  check("GL_CONSTANT_COLOR0_NV is 0 at first", f[0] == 0 && f[3] == 0);
  check("GL_REGISTER_COMBINERS_NV is off at first", !glIsEnabled(GL_REGISTER_COMBINERS_NV));
  glGetCombinerInputParameterivNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_B_NV, GL_COMBINER_MAPPING_NV, &v);
  check("the mapping of B is GL_UNSIGNED_INVERT_NV at first", v == GL_UNSIGNED_INVERT_NV);
  glGetCombinerInputParameterivNV(GL_COMBINER0_NV, GL_ALPHA, GL_VARIABLE_A_NV, GL_COMBINER_COMPONENT_USAGE_NV, &v);
  check("the usage of alpha A is GL_ALPHA at first", v == GL_ALPHA);
  glGetCombinerOutputParameterivNV(GL_COMBINER0_NV, GL_RGB, GL_COMBINER_SUM_OUTPUT_NV, &v);
  check("the sum output is GL_SPARE0_NV at first", v == GL_SPARE0_NV);
  glGetFinalCombinerInputParameterivNV(GL_VARIABLE_B_NV, GL_COMBINER_INPUT_NV, &v);
  check("final B is GL_SPARE0_PLUS_SECONDARY_COLOR_NV at first", v == GL_SPARE0_PLUS_SECONDARY_COLOR_NV);
  glGetFinalCombinerInputParameterfvNV(GL_VARIABLE_G_NV, GL_COMBINER_INPUT_NV, f);
  check("final G is GL_SPARE0_NV at first (float)", f[0] == (GLfloat)GL_SPARE0_NV);
  check("no error after the queries", glGetError() == GL_NO_ERROR);
}

/* Tests the combiners on primitives. */
static void test_draw(void) {
  defaults();
  quad(1.0f, 0.5f, 0.0f);
  dump("default");
  expect("the first state gives the primary color", 32, 32, 0xFF8000, 2);

  /* A texture times the primary color. */
  use_tex = 1;
  stage_ab(GL_COMBINER0_NV, GL_TEXTURE0_ARB, GL_UNSIGNED_IDENTITY_NV, GL_PRIMARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV);
  quad(0.5f, 0.5f, 0.5f);
  dump("modulate");
  expect("texture 0 times the primary color: red", 16, 16, 0x800000, 2);
  expect("texture 0 times the primary color: white", 48, 48, 0x808080, 2);
  use_tex = 0;
  stage_ab(GL_COMBINER0_NV, GL_TEXTURE0_ARB, GL_UNSIGNED_IDENTITY_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV);
  quad(1, 1, 1);
  expect("a disabled texture register is 0", 32, 32, 0x000000, 0);

  /* Expanded normals and a dot product. */
  defaults();
  constants(1.0f, 0.5f, 0.5f, 1.0f, 0.75f, 0.5f, 0.5f, 1.0f);
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_CONSTANT_COLOR0_NV, GL_EXPAND_NORMAL_NV, GL_RGB);
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_B_NV, GL_CONSTANT_COLOR1_NV, GL_EXPAND_NORMAL_NV, GL_RGB);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE, GL_TRUE,
                     GL_FALSE, GL_FALSE);
  quad(0, 0, 0);
  dump("dot");
  expect("the dot product of (1, 0, 0) and (0.5, 0, 0)", 32, 32, 0x808080, 2);

  /* The scale and the bias. */
  defaults();
  constants(0.5f, 0.25f, 0.75f, 1, 0, 0, 0, 0);
  stage_ab(GL_COMBINER0_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_SCALE_BY_TWO_NV,
                     GL_NONE, GL_FALSE, GL_FALSE, GL_FALSE);
  quad(0, 0, 0);
  expect("a scale by two", 32, 32, 0xFF80FF, 2);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_SCALE_BY_TWO_NV,
                     GL_BIAS_BY_NEGATIVE_ONE_HALF_NV, GL_FALSE, GL_FALSE, GL_FALSE);
  quad(0, 0, 0);
  expect("a bias and a scale by two", 32, 32, 0x000080, 2);
  /* A negative register value, then the final mapping makes it 0. */
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_CONSTANT_COLOR0_NV, GL_SIGNED_NEGATE_NV, GL_RGB);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE,
                     GL_FALSE, GL_FALSE, GL_FALSE);
  glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_A_NV, GL_SPARE0_NV, GL_SIGNED_NEGATE_NV, GL_RGB);
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
  stage_ab(GL_COMBINER1_NV, GL_SPARE0_NV, GL_SIGNED_NEGATE_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV);
  quad(0, 0, 0);
  dump("negate");
  expect("two negations keep the signed value", 32, 32, 0x8040BF, 2);

  /* The mux of the sum: spare0 alpha selects AB or CD. */
  defaults();
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
  glCombinerInputNV(GL_COMBINER0_NV, GL_ALPHA, GL_VARIABLE_A_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV,
                    GL_ALPHA);
  glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_A_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV,
                    GL_RGB);
  glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_C_NV, GL_CONSTANT_COLOR1_NV, GL_UNSIGNED_IDENTITY_NV,
                    GL_RGB);
  glCombinerInputNV(GL_COMBINER1_NV, GL_RGB, GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB);
  glCombinerOutputNV(GL_COMBINER1_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE,
                     GL_FALSE, GL_FALSE, GL_TRUE);
  constants(1, 0, 0, 0.25f, 0, 0, 1, 0);
  quad(0, 0, 0);
  expect("the mux gives AB when spare0 alpha is less than 0.5", 32, 32, 0xFF0000, 2);
  constants(1, 0, 0, 0.75f, 0, 0, 1, 0);
  quad(0, 0, 0);
  dump("mux");
  expect("the mux gives CD when spare0 alpha is 0.5 or more", 32, 32, 0x0000FF, 2);

  /* The final combiner: E times F in D. */
  defaults();
  constants(1, 0.5f, 0, 1, 0.5f, 1, 1, 1);
  glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_C_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_E_TIMES_F_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_E_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_F_NV, GL_CONSTANT_COLOR1_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  quad(0, 0, 0);
  dump("final");
  expect("final D is E times F", 32, 32, 0x808000, 2);
  glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_CONSTANT_COLOR1_NV, GL_UNSIGNED_INVERT_NV, GL_RGB);
  glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  quad(0, 0, 0);
  expect("final A times B with the inverted mapping", 32, 32, 0x800000, 2);

  /* The color sum and its clamp. */
  defaults();
  glEnable(GL_COLOR_SUM);
  glSecondaryColor3f(0.75f, 0.0f, 0.0f);
  quad(0.5f, 0, 0);
  expect("spare0 plus the secondary color is clamped", 32, 32, 0xFF0000, 2);
  glDisable(GL_COLOR_SUM);
  glSecondaryColor3f(0, 0, 0);

  /* The fog in the final combiner. */
  defaults();
  {
    GLfloat blue[4] = {0, 0, 1, 1};
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0.0f);
    glFogf(GL_FOG_END, 2.0f);
    glFogfv(GL_FOG_COLOR, blue);
    quad_z(1, 0, 0, -1.0f);
    dump("fog");
    expect("the final combiner applies the fog", 32, 32, 0x800080, 3);
    glDisable(GL_FOG);
  }

  /* The constant colors of each stage. */
  defaults();
  {
    GLfloat green[4] = {0, 1, 0, 1}, got[4] = {0, 0, 0, 0};
    constants(1, 0, 0, 1, 0, 0, 0, 0);
    glCombinerStageParameterfvNV(GL_COMBINER0_NV, GL_CONSTANT_COLOR0_NV, green);
    glGetCombinerStageParameterfvNV(GL_COMBINER0_NV, GL_CONSTANT_COLOR0_NV, got);
    check("glGetCombinerStageParameterfvNV", got[1] == 1.0f && got[0] == 0.0f);
    stage_ab(GL_COMBINER0_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV);
    quad(0, 0, 0);
    expect("without per-stage constants, the global constant", 32, 32, 0xFF0000, 2);
    glEnable(GL_PER_STAGE_CONSTANTS_NV);
    quad(0, 0, 0);
    dump("perstage");
    expect("with per-stage constants, the constant of the stage", 32, 32, 0x00FF00, 2);
    glDisable(GL_PER_STAGE_CONSTANTS_NV);
  }

  /* The pixel rectangles go through the combiners too. */
  defaults();
  {
    static const GLubyte img[4 * 4 * 4] = {0};
    constants(0, 0, 1, 1, 0, 0, 0, 0);
    stage_ab(GL_COMBINER0_NV, GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV);
    reset();
    glEnable(GL_REGISTER_COMBINERS_NV);
    glRasterPos2f(0, 0);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glDisable(GL_REGISTER_COMBINERS_NV);
    glFinish();
    expect("glDrawPixels goes through the combiners", 33, 33, 0x0000FF, 2);
  }
  defaults();
}

/* Tests the errors. */
static void test_errors(void) {
  GLfloat zero = 0.0f;
  glCombinerInputNV(GL_COMBINER0_NV, GL_ALPHA, GL_VARIABLE_A_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("an RGB usage in the alpha portion", glGetError() == GL_INVALID_OPERATION);
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_BLUE);
  check("a BLUE usage in the RGB portion", glGetError() == GL_INVALID_OPERATION);
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_A_NV, GL_FOG, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA);
  check("the fog alpha in a general stage", glGetError() == GL_INVALID_OPERATION);
  glCombinerInputNV(GL_COMBINER0_NV + 8, GL_RGB, GL_VARIABLE_A_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("stage 8", glGetError() == GL_INVALID_ENUM);
  glCombinerInputNV(GL_COMBINER0_NV, GL_RGB, GL_VARIABLE_E_NV, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("variable E in a general stage", glGetError() == GL_INVALID_ENUM);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_ALPHA, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, GL_NONE, GL_NONE,
                     GL_TRUE, GL_FALSE, GL_FALSE);
  check("a dot product in the alpha portion", glGetError() == GL_INVALID_VALUE);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_SCALE_BY_FOUR_NV,
                     GL_BIAS_BY_NEGATIVE_ONE_HALF_NV, GL_FALSE, GL_FALSE, GL_FALSE);
  check("a bias with a scale by four", glGetError() == GL_INVALID_OPERATION);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE,
                     GL_FALSE, GL_FALSE, GL_FALSE);
  check("two outputs to the same register", glGetError() == GL_INVALID_OPERATION);
  glCombinerOutputNV(GL_COMBINER0_NV, GL_RGB, GL_FOG, GL_DISCARD_NV, GL_SPARE0_NV, GL_NONE, GL_NONE, GL_FALSE,
                     GL_FALSE, GL_FALSE);
  check("an output to a register that can not be written", glGetError() == GL_INVALID_ENUM);
  glCombinerParameterfvNV(GL_NUM_GENERAL_COMBINERS_NV, &zero);
  check("zero general stages", glGetError() == GL_INVALID_VALUE);
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 9);
  check("nine general stages", glGetError() == GL_INVALID_VALUE);
  glFinalCombinerInputNV(GL_VARIABLE_E_NV, GL_E_TIMES_F_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("final E is E times F", glGetError() == GL_INVALID_OPERATION);
  glFinalCombinerInputNV(GL_VARIABLE_A_NV, GL_SPARE0_PLUS_SECONDARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("final A is spare0 plus the secondary color", glGetError() == GL_INVALID_OPERATION);
  glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
  check("final G with an RGB usage", glGetError() == GL_INVALID_OPERATION);
  glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_BLUE);
  check("final B with a BLUE usage", glGetError() == GL_INVALID_OPERATION);
  glFinalCombinerInputNV(GL_VARIABLE_B_NV, GL_SPARE0_NV, GL_EXPAND_NORMAL_NV, GL_RGB);
  check("an expanded mapping in the final stage", glGetError() == GL_INVALID_ENUM);
  glBegin(GL_POINTS);
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 2);
  glEnd();
  check("glCombinerParameteriNV in glBegin", glGetError() == GL_INVALID_OPERATION);
}

/* Tests glPushAttrib and the display lists. */
static void test_state_groups(void) {
  GLint v = 0;
  GLuint list;
  defaults();
  glPushAttrib(GL_TEXTURE_BIT);
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 3);
  glEnable(GL_REGISTER_COMBINERS_NV);
  glPopAttrib();
  glGetIntegerv(GL_NUM_GENERAL_COMBINERS_NV, &v);
  check("glPopAttrib(GL_TEXTURE_BIT) gives back the combiners", v == 1);
  check("glPopAttrib(GL_TEXTURE_BIT) gives back the enable", !glIsEnabled(GL_REGISTER_COMBINERS_NV));

  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 4);
  glCombinerInputNV(GL_COMBINER2_NV, GL_RGB, GL_VARIABLE_C_NV, GL_SPARE1_NV, GL_EXPAND_NORMAL_NV, GL_RGB);
  glEndList();
  glGetIntegerv(GL_NUM_GENERAL_COMBINERS_NV, &v);
  check("GL_COMPILE does not run the commands", v == 1);
  glCallList(list);
  glGetIntegerv(GL_NUM_GENERAL_COMBINERS_NV, &v);
  check("the list sets the number of stages", v == 4);
  glGetCombinerInputParameterivNV(GL_COMBINER2_NV, GL_RGB, GL_VARIABLE_C_NV, GL_COMBINER_INPUT_NV, &v);
  check("the list sets an input", v == GL_SPARE1_NV);
  glDeleteLists(list, 1);
  defaults();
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
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_NV_register_combiners", ext && strstr(ext, "GL_NV_register_combiners ") != NULL);
  check("GL_NV_register_combiners2", ext && strstr(ext, "GL_NV_register_combiners2") != NULL);
  make_texture();
  test_state();
  test_draw();
  test_errors();
  test_state_groups();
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
  printf("PASS softgl combiners\n");
  return 0;
}
