/* vprog.c - the tests of the ARB vertex programs in softgl
 * (GL_ARB_vertex_program): the parser, the instructions, the
 * parameters, the generic attributes and the outputs.
 *
 *     vprog [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The start of each test program: the position through the
 * modelview-projection matrix. */
#define HEAD                                   \
  "!!ARBvp1.0\n"                               \
  "PARAM mvp[4] = { state.matrix.mvp };\n"     \
  "DP4 result.position.x, mvp[0], vertex.position;\n" \
  "DP4 result.position.y, mvp[1], vertex.position;\n" \
  "DP4 result.position.z, mvp[2], vertex.position;\n" \
  "DP4 result.position.w, mvp[3], vertex.position;\n"

static GLuint prog;

/* Loads the text src into the bound vertex program. Gives 1 when it is
 * valid. */
static int load(const char *src) {
  GLint pos = 0;
  glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(src), src);
  glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &pos);
  if (pos != -1) {
    glGetError();
    return 0;
  }
  return 1;
}

/* Draws a quad that covers the window, with the vertex program on. */
static void draw_quad(void) {
  reset();
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glBegin(GL_QUADS);
  glVertex2f(-1, -1);
  glVertex2f(1, -1);
  glVertex2f(1, 1);
  glVertex2f(-1, 1);
  glEnd();
  glDisable(GL_VERTEX_PROGRAM_ARB);
  glFinish();
}

/* Loads a program of HEAD and body, draws the quad and examines the
 * pixel in the middle. */
static void expect_body(const char *what, const char *body, uint32_t want, int tol) {
  char src[2048];
  snprintf(src, sizeof src, "%s%sEND\n", HEAD, body);
  if (!load(src)) {
    printf("FAIL %s: the program is not valid: %s\n", what,
           (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB));
    failures++;
    return;
  }
  draw_quad();
  dump("quad");
  expect(what, 32, 32, want, tol);
}

/* Tests the queries, the objects and the errors. */
static void test_objects(void) {
  GLint v = 0;
  GLuint names[2];
  char text[1024];
  static const char good[] = HEAD "MOV result.color, vertex.color;\nEND\n";
  glGenProgramsARB(2, names);
  check("glGenProgramsARB gives two names", names[0] != 0 && names[1] != 0 && names[0] != names[1]);
  check("not a program before the bind", !glIsProgramARB(names[0]));
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, names[0]);
  check("a program after the bind", glIsProgramARB(names[0]));
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_BINDING_ARB, &v);
  check("GL_PROGRAM_BINDING_ARB", v == (GLint)names[0]);
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_MAX_PROGRAM_ENV_PARAMETERS_ARB, &v);
  check("GL_MAX_PROGRAM_ENV_PARAMETERS_ARB is 96 or more", v >= 96);
  glGetIntegerv(GL_MAX_VERTEX_ATTRIBS_ARB, &v);
  check("GL_MAX_VERTEX_ATTRIBS_ARB is 16", v == 16);
  glGetIntegerv(GL_MAX_PROGRAM_MATRICES_ARB, &v);
  check("GL_MAX_PROGRAM_MATRICES_ARB is 8 or more", v >= 8);
  check("a valid program", load(good));
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_LENGTH_ARB, &v);
  check("GL_PROGRAM_LENGTH_ARB", v == (GLint)strlen(good));
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_INSTRUCTIONS_ARB, &v);
  check("GL_PROGRAM_INSTRUCTIONS_ARB is 5", v == 5);
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB, &v);
  check("GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB", v == 1);
  memset(text, 0, sizeof text);
  glGetProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_STRING_ARB, text);
  check("glGetProgramStringARB gives the text", strcmp(text, good) == 0);
  check("no error yet", glGetError() == GL_NO_ERROR);

  /* Errors of the parser. */
  glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, 22, "!!ARBvp1.0\nFOO r;\nEND\n");
  check("a bad program gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &v);
  check("the error position is in the text", v >= 11 && v <= 22);
  check("an error string", *(const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB) != 0);
  check("no position: not valid", !load("!!ARBvp1.0\nMOV result.color, vertex.color;\nEND\n"));
  check("a fragment instruction: not valid",
        !load(HEAD "TEX result.color, vertex.texcoord, texture[0], 2D;\nEND\n"));
  check("a write to an input: not valid", !load(HEAD "MOV vertex.color, vertex.normal;\nEND\n"));
  check("two parameters in one instruction are good",
        load(HEAD "PARAM a = {1,2,3,4};\nPARAM b = {1,1,1,1};\nADD result.color, a, b;\nEND\n"));
  check("a bad header: not valid", !load("!!ARBfp1.0\nEND\n"));

  /* A failed load keeps the program that was there. */
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glBegin(GL_TRIANGLES);
  glEnd();
  check("a failed load keeps the valid program", glGetError() == GL_NO_ERROR);

  /* glBegin with a program that is not valid: a program with no text. */
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, names[1]);
  glBegin(GL_TRIANGLES);
  check("glBegin with no valid program gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glEnd();
  glGetError();
  glDisable(GL_VERTEX_PROGRAM_ARB);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, names[0]);

  /* Delete: the binding goes back to 0. */
  glDeleteProgramsARB(1, &names[0]);
  check("deleted", !glIsProgramARB(names[0]));
  glGetProgramivARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_BINDING_ARB, &v);
  check("binding 0 after delete", v == 0);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, names[1]);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, names[1]);
  check("a program of the other target gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glDeleteProgramsARB(1, &names[1]);
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, prog);
  check("no error after the objects", glGetError() == GL_NO_ERROR);
}

/* Tests the instructions. */
static void test_instructions(void) {
  expect_body("MOV of a constant", "MOV result.color, {0.25, 0.5, 1.0, 1.0};\n", 0x4080FF, 1);
  expect_body("ADD and swizzle", "PARAM a = {0.1, 0.2, 0.3, 1};\nADD result.color, a.zyxw, a.xxxw;\n",
              0x664D33, 2);
  expect_body("SUB and negate", "PARAM a = {1, 0.5, 0.25, 1};\nADD result.color, a, -a.yzwx;\n",
              0x804000, 2);
  expect_body("MUL, MAD", "TEMP t;\nMUL t, {0.5, 0.5, 0.5, 1}, {1, 0.5, 0.25, 1};\n"
              "MAD result.color, t, {2, 2, 2, 1}, {0, 0.25, 0, 0};\n", 0xFFBF40, 2);
  expect_body("DP3, DPH", "TEMP t;\nDP3 t.x, {0.1, 0.2, 0.3, 9}, {1, 1, 1, 9};\n"
              "DPH t.y, {0.1, 0.1, 0.1, 9}, {1, 1, 1, 0.2};\nMOV t.zw, {0, 0, 0, 1};\nMOV result.color, t;\n",
              0x998000, 2);
  expect_body("MIN, MAX", "TEMP t;\nMIN t, {0.2, 0.9, 0.5, 1}, {0.4, 0.1, 0.5, 1};\n"
              "MAX result.color, t, {0, 0.3, 0, 0};\n", 0x334D80, 2);
  expect_body("SGE, SLT", "TEMP t;\nSGE t.xy, {1, 0, 0, 0}, {0.5, 0.5, 0, 0};\n"
              "SLT t.z, 0.25, 0.5;\nMOV t.w, 1;\nMOV result.color, t;\n", 0xFF00FF, 0);
  expect_body("RCP, RSQ", "TEMP t;\nRCP t.x, 4;\nRSQ t.y, 16;\nRCP t.z, -2;\nMOV t.w, 1;\nMOV result.color, t;\n",
              0x404000, 1);
  expect_body("EX2, LG2, POW", "TEMP t;\nEX2 t.x, -1;\nLG2 t.y, 1.5;\nPOW t.z, 0.25, 0.5;\nMOV t.w, 1;\n"
              "MOV result.color, t;\n", 0x809680, 2);
  expect_body("FLR, FRC", "TEMP t;\nFRC t.xy, {1.25, -0.25, 0, 0};\nFLR t.z, 1.5;\nMOV t.w, 1;\n"
              "MOV result.color, t;\n", 0x40C0FF, 1);
  expect_body("ABS", "ABS result.color, {-0.5, 0.25, -1, 1};\n", 0x8040FF, 1);
  expect_body("EXP, LOG", "TEMP t, u;\nEXP t, 1.5;\nLOG u, 6;\n"
              "MOV result.color, {0, 0, 0, 1};\nMUL result.color.x, t.y, 1;\n"
              "MUL result.color.y, u.y, 0.5;\nMUL result.color.z, t.z, 0.25;\n",
              0x80BFB4, 2);
  expect_body("LIT", "TEMP t;\nLIT t, {0.5, 0.25, 0, 2};\nMUL result.color, t, {1, 1, 1, 1};\n", 0xFF8010, 2);
  expect_body("DST", "TEMP t;\nDST t, {9, 0.5, 0.25, 9}, {9, 2, 9, 0.75};\nMUL result.color, t, 1;\n",
              0xFFFF40, 2);
  expect_body("XPD", "TEMP t;\nXPD t, {1, 0, 0, 0}, {0, 1, 0, 0};\nMOV t.w, 1;\nMOV result.color, t.yxzw;\n",
              0x0000FF, 0);
  expect_body("SWZ", "SWZ result.color, {0.5, 0.25, 0, 0}, 1, -x, 0, y;\n", 0xFF0000, 1);
  expect_body("write masks", "TEMP t;\nMOV t, 0;\nMOV t.xz, {1, 1, 0.5, 1};\nMOV t.w, 1;\n"
              "MOV result.color, t;\n", 0xFF0080, 1);
  expect_body("ARL and relative addressing",
              "PARAM a[3] = { {1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1} };\nADDRESS r;\n"
              "ARL r.x, 1.7;\nMOV result.color, a[r.x + 1];\n", 0x0000FF, 0);
  expect_body("ALIAS and comments", "# a comment\nTEMP t;\nALIAS u = t;\nMOV u, {0, 1, 0, 1}; # here\n"
              "MOV result.color, t;\n", 0x00FF00, 0);
  expect_body("clamped color", "MOV result.color, {2, -1, 0.5, 1};\n", 0xFF0080, 1);
}

/* Tests the parameters: environment, local and state. */
static void test_params(void) {
  GLfloat v[4];
  glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 3, 0.25f, 0.5f, 0.75f, 1);
  expect_body("program.env", "MOV result.color, program.env[3];\n", 0x4080BF, 1);
  glGetProgramEnvParameterfvARB(GL_VERTEX_PROGRAM_ARB, 3, v);
  check("glGetProgramEnvParameterfvARB", v[0] == 0.25f && v[2] == 0.75f);
  expect_body("program.local",
              "PARAM l = program.local[2];\nMOV result.color, l;\n", 0x000000, 0);
  glProgramLocalParameter4fARB(GL_VERTEX_PROGRAM_ARB, 2, 1, 0, 1, 1);
  draw_quad();
  expect("program.local after a change", 32, 32, 0xFF00FF, 0);
  glProgramEnvParameter4dARB(GL_VERTEX_PROGRAM_ARB, 4, 0.0, 1.0, 0.0, 1.0);
  expect_body("glProgramEnvParameter4dARB", "MOV result.color, program.env[4];\n", 0x00FF00, 0);
  glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 96, 0, 0, 0, 0);
  check("env index 96 gives GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);

  glMaterialfv(GL_FRONT, GL_DIFFUSE, (const GLfloat[]){0.5f, 0.25f, 1, 1});
  expect_body("state.material.diffuse", "MOV result.color, state.material.diffuse;\n", 0x8040FF, 1);
  glLightfv(GL_LIGHT1, GL_AMBIENT, (const GLfloat[]){0, 0.5f, 0, 1});
  expect_body("state.light[1].ambient", "MOV result.color, state.light[1].ambient;\n", 0x008000, 1);
  glFogfv(GL_FOG_COLOR, (const GLfloat[]){0.25f, 0.25f, 0.75f, 1});
  expect_body("state.fog.color", "MOV result.color, state.fog.color;\n", 0x4040BF, 1);
  glDepthRange(0.25, 0.75);
  expect_body("state.depth.range", "MOV result.color, state.depth.range;\n", 0x40BF80, 1);
  glDepthRange(0, 1);

  /* A program matrix and its modifiers. */
  glMatrixMode(GL_MATRIX0_ARB);
  glLoadIdentity();
  glScalef(0.5f, 0.25f, 1);
  {
    GLint mode = 0;
    glGetIntegerv(GL_MATRIX_MODE, &mode);
    check("GL_MATRIX_MODE is GL_MATRIX0_ARB", mode == GL_MATRIX0_ARB);
    GLfloat m[16];
    glGetFloatv(GL_CURRENT_MATRIX_ARB, m);
    check("GL_CURRENT_MATRIX_ARB", m[0] == 0.5f && m[5] == 0.25f);
  }
  glMatrixMode(GL_MODELVIEW);
  expect_body("state.matrix.program[0]",
              "PARAM m[4] = { state.matrix.program[0] };\nTEMP t;\n"
              "DP4 t.x, m[0], {1, 1, 1, 1};\nDP4 t.y, m[1], {1, 1, 1, 1};\nMOV t.zw, {0, 0, 0, 1};\n"
              "MOV result.color, t;\n", 0x804000, 1);
  expect_body("state.matrix.program[0].inverse.row[0]",
              "PARAM r = state.matrix.program[0].inverse.row[0];\nMUL result.color, r, {0.25, 1, 1, 1};\n",
              0x800000, 1);
}

/* Tests the generic attributes and the arrays. */
static void test_attribs(void) {
  static const GLfloat pos[] = {-1, -1, 1, -1, 1, 1, -1, 1};
  static const GLubyte col[] = {0, 128, 255, 255, 0, 128, 255, 255, 0, 128, 255, 255, 0, 128, 255, 255};
  GLfloat v[4];
  GLint e = 0;
  if (!load(HEAD "MOV result.color, vertex.attrib[6];\nEND\n")) {
    printf("FAIL attrib program\n");
    failures++;
    return;
  }
  reset();
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glBegin(GL_QUADS);
  glVertexAttrib4fARB(6, 1, 0.5f, 0, 1);
  glVertexAttrib2fARB(0, -1, -1);
  glVertexAttrib2fARB(0, 1, -1);
  glVertexAttrib2fARB(0, 1, 1);
  glVertexAttrib2fARB(0, -1, 1);
  glEnd();
  glDisable(GL_VERTEX_PROGRAM_ARB);
  expect("glVertexAttrib with attribute 0 as the vertex", 32, 32, 0xFF8000, 1);
  glGetVertexAttribfvARB(6, GL_CURRENT_VERTEX_ATTRIB_ARB, v);
  check("GL_CURRENT_VERTEX_ATTRIB_ARB", v[0] == 1 && v[1] == 0.5f && v[3] == 1);
  glVertexAttrib4NubARB(6, 0, 255, 0, 255);
  glGetVertexAttribfvARB(6, GL_CURRENT_VERTEX_ATTRIB_ARB, v);
  check("glVertexAttrib4NubARB normalizes", v[1] == 1.0f && v[0] == 0.0f);

  /* The arrays: attribute 0 and a normalized attribute 6. */
  glVertexAttribPointerARB(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
  glVertexAttribPointerARB(6, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, col);
  glEnableVertexAttribArrayARB(0);
  glEnableVertexAttribArrayARB(6);
  glGetVertexAttribivARB(6, GL_VERTEX_ATTRIB_ARRAY_ENABLED_ARB, &e);
  check("GL_VERTEX_ATTRIB_ARRAY_ENABLED_ARB", e == 1);
  glGetVertexAttribivARB(6, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED_ARB, &e);
  check("GL_VERTEX_ATTRIB_ARRAY_NORMALIZED_ARB", e == 1);
  reset();
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glDrawArrays(GL_QUADS, 0, 4);
  glDisable(GL_VERTEX_PROGRAM_ARB);
  expect("generic arrays", 32, 32, 0x0080FF, 1);
  glDisableVertexAttribArrayARB(0);
  glDisableVertexAttribArrayARB(6);

  /* The aliases: attribute 3 is the color. */
  glVertexAttrib4fARB(3, 0, 0, 1, 1);
  glGetFloatv(GL_CURRENT_COLOR, v);
  check("attribute 3 is the color", v[2] == 1 && v[0] == 0);
  glVertexAttrib4fARB(16, 0, 0, 0, 0);
  check("attribute 16 gives GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);
  glColor3f(1, 1, 1);
}

/* Tests the outputs: two-sided color, texture coordinates, point size,
 * fog and the position-invariant option. */
static void test_outputs(void) {
  static const GLubyte tex[2 * 2 * 3] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255};
  GLuint t;
  /* Two-sided color: a clockwise quad is a back face. */
  if (load(HEAD "MOV result.color.front, {1, 0, 0, 1};\nMOV result.color.back, {0, 0, 1, 1};\nEND\n")) {
    reset();
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glEnable(GL_VERTEX_PROGRAM_TWO_SIDE_ARB);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(-1, 1);
    glVertex2f(1, 1);
    glVertex2f(1, -1);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_TWO_SIDE_ARB);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    expect("GL_VERTEX_PROGRAM_TWO_SIDE_ARB: the back color", 32, 32, 0x0000FF, 0);
    draw_quad();
    expect("the front color", 32, 32, 0xFF0000, 0);
  } else {
    check("two-sided program", 0);
  }

  /* The texture coordinates go to the fixed fragment operations. */
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  if (load(HEAD "MOV result.texcoord[0], {0.75, 0.75, 0, 1};\nMOV result.color, 1;\nEND\n")) {
    reset();
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glDisable(GL_TEXTURE_2D);
    expect("result.texcoord", 32, 32, 0xFFFFFF, 0);
  } else {
    check("texcoord program", 0);
  }
  glDeleteTextures(1, &t);

  /* The point size. */
  if (load(HEAD "MOV result.pointsize, 9;\nMOV result.color, 1;\nEND\n")) {
    reset();
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glEnable(GL_VERTEX_PROGRAM_POINT_SIZE_ARB);
    glBegin(GL_POINTS);
    glVertex2f(0, 0);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_POINT_SIZE_ARB);
    expect("result.pointsize: inside", 35, 35, 0xFFFFFF, 0);
    expect("result.pointsize: outside", 38, 38, 0x000000, 0);
    reset();
    glBegin(GL_POINTS);
    glVertex2f(0, 0);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_ARB);
    expect("no GL_VERTEX_PROGRAM_POINT_SIZE_ARB: size 1", 33, 33, 0x000000, 0);
  } else {
    check("point size program", 0);
  }

  /* The fog coordinate with linear fog from 0 to 1. */
  if (load(HEAD "MOV result.fogcoord.x, 0.5;\nMOV result.color, {1, 1, 1, 1};\nEND\n")) {
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 1);
    glFogfv(GL_FOG_COLOR, (const GLfloat[]){0, 0, 0, 1});
    reset();
    glEnable(GL_FOG);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_ARB);
    glDisable(GL_FOG);
    expect("result.fogcoord", 32, 32, 0x808080, 2);
  } else {
    check("fog program", 0);
  }

  /* ARB_position_invariant: the fixed transformation. */
  if (load("!!ARBvp1.0\nOPTION ARB_position_invariant;\nMOV result.color, {0, 1, 0, 1};\nEND\n")) {
    reset();
    glMatrixMode(GL_MODELVIEW);
    glScalef(0.25f, 0.25f, 1);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_ARB);
    expect("ARB_position_invariant: inside", 32, 32, 0x00FF00, 0);
    expect("ARB_position_invariant: outside", 50, 50, 0x000000, 0);
  } else {
    check("invariant program", 0);
  }
}

/* Tests display lists and glPushAttrib. */
static void test_lists(void) {
  GLuint list = glGenLists(1);
  static const char src[] = HEAD "MOV result.color, program.env[7];\nEND\n";
  glNewList(list, GL_COMPILE);
  glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(src), src);
  glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 7, 1, 1, 0, 1);
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glEndList();
  check("glNewList does not execute", !glIsEnabled(GL_VERTEX_PROGRAM_ARB));
  load(HEAD "MOV result.color, 0;\nEND\n");
  glCallList(list);
  check("a list enables GL_VERTEX_PROGRAM_ARB", glIsEnabled(GL_VERTEX_PROGRAM_ARB));
  draw_quad();
  expect("a list loads the program and the parameter", 32, 32, 0xFFFF00, 0);
  glDeleteLists(list, 1);

  glPushAttrib(GL_ENABLE_BIT);
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glPopAttrib();
  check("glPopAttrib(GL_ENABLE_BIT) restores GL_VERTEX_PROGRAM_ARB", !glIsEnabled(GL_VERTEX_PROGRAM_ARB));
  glPushAttrib(GL_LIGHTING_BIT);
  glEnable(GL_VERTEX_PROGRAM_ARB);
  glPopAttrib();
  check("glPopAttrib(GL_LIGHTING_BIT) keeps GL_VERTEX_PROGRAM_ARB", glIsEnabled(GL_VERTEX_PROGRAM_ARB));
  glDisable(GL_VERTEX_PROGRAM_ARB);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_ARB_vertex_program", ext && strstr(ext, "GL_ARB_vertex_program") != NULL);
  check("glProgramStringARB", sgl_get_proc("glProgramStringARB") != NULL);
  check("glVertexAttrib4NubvARB", sgl_get_proc("glVertexAttrib4NubvARB") != NULL);
  test_objects();
  test_instructions();
  test_params();
  test_attribs();
  test_outputs();
  test_lists();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  glDeleteProgramsARB(1, &prog);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl vprog\n");
  return 0;
}
