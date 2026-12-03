/* nvvp.c - the tests of the NVIDIA vertex programs in softgl
 * (GL_NV_vertex_program and GL_NV_vertex_program1_1): the loads and
 * their errors, the tracked matrices, the program parameters, the
 * relative addresses, the vertex state programs, the attribute arrays
 * and the display lists.
 *
 *     nvvp [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>
#include <math.h>

#include "harness.h"

/* A program that transforms the position by the tracked matrix in c[0]
 * to c[3] and copies the color. */
static const char *transform =
    "!!VP1.0\n"
    "# the position\n"
    "DP4 o[HPOS].x, c[0], v[OPOS];\n"
    "DP4 o[HPOS].y, c[1], v[OPOS];\n"
    "DP4 o[HPOS].z, c[2], v[OPOS];\n"
    "DP4 o[HPOS].w, c[3], v[OPOS];\n"
    "MOV o[COL0], v[COL0];\n"
    "END";

/* Loads text into program id for target. Gives 1 when it is valid. */
static int load(GLenum target, GLuint id, const char *text) {
  GLint pos = 0;
  glLoadProgramNV(target, id, (GLsizei)strlen(text), (const GLubyte *)text);
  glGetIntegerv(GL_PROGRAM_ERROR_POSITION_NV, &pos);
  if (glGetError() != GL_NO_ERROR || pos != -1) return 0;
  return 1;
}

/* Loads text into id, or records a failure named what. */
static int need(const char *what, GLenum target, GLuint id, const char *text) {
  if (load(target, id, text)) return 1;
  printf("FAIL %s: the program is not valid: %s\n", what, (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB));
  failures++;
  return 0;
}

/* Draws a quad from -1 to 1 with color r, g, b and the vertex program
 * on. */
static void quad(GLfloat r, GLfloat g, GLfloat b) {
  glEnable(GL_VERTEX_PROGRAM_NV);
  glColor3f(r, g, b);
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
  glDisable(GL_VERTEX_PROGRAM_NV);
  glFinish();
}

/* Tests the loads, the queries and the load errors. */
static void test_load(void) {
  GLint v = 0;
  GLubyte buf[512];
  GLuint ids[2];
  GLboolean res[2];
  glGenProgramsNV(2, ids);
  check("glGenProgramsNV gives programs 1 and 2", ids[0] == 1 && ids[1] == 2);
  check("glLoadProgramNV of a vertex program", need("transform", GL_VERTEX_PROGRAM_NV, 1, transform));
  check("glIsProgramNV", glIsProgramNV(1));
  glGetProgramivNV(1, GL_PROGRAM_TARGET_NV, &v);
  check("GL_PROGRAM_TARGET_NV", v == GL_VERTEX_PROGRAM_NV);
  glGetProgramivNV(1, GL_PROGRAM_LENGTH_NV, &v);
  check("GL_PROGRAM_LENGTH_NV", v == (GLint)strlen(transform));
  glGetProgramivNV(1, GL_PROGRAM_RESIDENT_NV, &v);
  check("GL_PROGRAM_RESIDENT_NV", v == GL_TRUE);
  memset(buf, 0, sizeof buf);
  glGetProgramStringNV(1, GL_PROGRAM_STRING_NV, buf);
  check("glGetProgramStringNV", strcmp((const char *)buf, transform) == 0);
  {
    GLuint one = 1;
    check("glAreProgramsResidentNV", glAreProgramsResidentNV(1, &one, res));
    one = 999;
    check("glAreProgramsResidentNV of no program", !glAreProgramsResidentNV(1, &one, res));
    check("glAreProgramsResidentNV of no program gives GL_INVALID_VALUE", glGetError() == GL_INVALID_VALUE);
  }
  glRequestResidentProgramsNV(2, ids);
  check("glRequestResidentProgramsNV", glGetError() == GL_NO_ERROR);

  check("a program without o[HPOS] is not valid",
        !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nMOV o[COL0], v[COL0];\nEND"));
  check("a program without END is not valid", !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nMOV o[HPOS], v[OPOS];\n"));
  check("an unknown register is not valid", !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nMOV o[HPOS], R12;\nEND"));
  check("an unknown output is not valid", !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nMOV o[XYZW], v[0];\nEND"));
  check("an instruction of VP1.1 in VP1.0 is not valid",
        !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nSUB o[HPOS], v[0], v[0];\nEND"));
  check("a write of a parameter in a vertex program is not valid",
        !load(GL_VERTEX_PROGRAM_NV, 2, "!!VP1.0\nMOV o[HPOS], v[0];\nMOV c[1], v[0];\nEND"));
  check("a vertex state program header for a vertex program is not valid",
        !load(GL_VERTEX_PROGRAM_NV, 2, "!!VSP1.0\nMOV c[1], v[0];\nEND"));
  check("a vertex program header for a state program is not valid",
        !load(GL_VERTEX_STATE_PROGRAM_NV, 2, "!!VP1.0\nMOV o[HPOS], v[0];\nEND"));
  check("an output in a state program is not valid",
        !load(GL_VERTEX_STATE_PROGRAM_NV, 2, "!!VSP1.0\nMOV o[COL0], v[0];\nEND"));
  {
    const char *bad = "!!VP1.0\nMOV o[HPOS], v[OPOS];\nFOO R0, R1;\nEND";
    GLint pos = -1;
    glLoadProgramNV(GL_VERTEX_PROGRAM_NV, 2, (GLsizei)strlen(bad), (const GLubyte *)bad);
    check("a load error gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_NV, &pos);
    check("the error position is at the bad instruction", pos >= 29 && pos <= 33);
  }
  glLoadProgramNV(GL_FRAGMENT_PROGRAM_ARB, 2, 4, (const GLubyte *)"!!VP");
  check("glLoadProgramNV of a bad target", glGetError() == GL_INVALID_ENUM);
  glLoadProgramNV(GL_VERTEX_PROGRAM_NV, 0, 4, (const GLubyte *)"!!VP");
  check("glLoadProgramNV of program 0", glGetError() == GL_INVALID_VALUE);
  glGetProgramivNV(12345, GL_PROGRAM_TARGET_NV, &v);
  check("glGetProgramivNV of no program", glGetError() == GL_INVALID_OPERATION);
  glDeleteProgramsNV(1, &ids[1]);
}

/* Tests the tracked matrices and the program parameters. */
static void test_track(void) {
  GLfloat p[4] = {0, 0, 0, 0};
  GLdouble d[4] = {0, 0, 0, 0};
  GLint v = 0;
  reset();
  glBindProgramNV(GL_VERTEX_PROGRAM_NV, 1);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 0, GL_MODELVIEW_PROJECTION_NV, GL_IDENTITY_NV);
  glGetTrackMatrixivNV(GL_VERTEX_PROGRAM_NV, 0, GL_TRACK_MATRIX_NV, &v);
  check("GL_TRACK_MATRIX_NV", v == GL_MODELVIEW_PROJECTION_NV);
  glGetTrackMatrixivNV(GL_VERTEX_PROGRAM_NV, 0, GL_TRACK_MATRIX_TRANSFORM_NV, &v);
  check("GL_TRACK_MATRIX_TRANSFORM_NV", v == GL_IDENTITY_NV);
  glScalef(0.5f, 0.5f, 1.0f);
  quad(1, 0.5f, 0);
  dump("track");
  expect("the tracked matrix scales the quad: in", 32, 32, 0xFF8000, 2);
  expect("the tracked matrix scales the quad: out", 4, 4, 0x000000, 0);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 0, GL_PROGRAM_PARAMETER_NV, p);
  check("c[0] is row 0 of the tracked matrix", p[0] == 0.5f && p[1] == 0 && p[3] == 0);
  glGetProgramParameterdvNV(GL_VERTEX_PROGRAM_NV, 3, GL_PROGRAM_PARAMETER_NV, d);
  check("c[3] is row 3 of the tracked matrix", d[3] == 1.0 && d[0] == 0.0);
  glProgramParameter4fNV(GL_VERTEX_PROGRAM_NV, 1, 1, 2, 3, 4);
  check("a tracked parameter can not be set", glGetError() == GL_INVALID_OPERATION);

  /* The inverse and the transpose. */
  glLoadIdentity();
  glTranslatef(1, 2, 3);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 8, GL_MODELVIEW, GL_INVERSE_NV);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 12, GL_MODELVIEW, GL_TRANSPOSE_NV);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 8, GL_PROGRAM_PARAMETER_NV, p);
  check("the inverse of a translation", p[0] == 1.0f && p[3] == -1.0f);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 15, GL_PROGRAM_PARAMETER_NV, p);
  check("the transpose of a translation", p[0] == 1.0f && p[1] == 2.0f && p[2] == 3.0f && p[3] == 1.0f);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 8, GL_NONE, GL_IDENTITY_NV);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 12, GL_NONE, GL_IDENTITY_NV);

  /* GL_MATRIX0_NV. */
  glMatrixMode(GL_MATRIX0_NV);
  glLoadIdentity();
  glScalef(2, 3, 4);
  glMatrixMode(GL_MODELVIEW);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 8, GL_MATRIX0_NV, GL_IDENTITY_NV);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 9, GL_PROGRAM_PARAMETER_NV, p);
  check("GL_MATRIX0_NV is tracked", p[1] == 3.0f);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 8, GL_NONE, GL_IDENTITY_NV);
  glGetIntegerv(GL_MAX_TRACK_MATRICES_NV, &v);
  check("GL_MAX_TRACK_MATRICES_NV is 8 or more", v >= 8);
  glGetIntegerv(GL_MAX_TRACK_MATRIX_STACK_DEPTH_NV, &v);
  check("GL_MAX_TRACK_MATRIX_STACK_DEPTH_NV is 1 or more", v >= 1);

  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 2, GL_MODELVIEW, GL_IDENTITY_NV);
  check("a tracked address that is not a multiple of 4", glGetError() == GL_INVALID_VALUE);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 4, GL_LIGHT0, GL_IDENTITY_NV);
  check("a tracked matrix that is not a matrix", glGetError() == GL_INVALID_ENUM);

  /* The parameters. */
  glProgramParameter4fNV(GL_VERTEX_PROGRAM_NV, 40, 0.25f, 0.5f, 0.75f, 1);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 40, GL_PROGRAM_PARAMETER_NV, p);
  check("glProgramParameter4fNV", p[0] == 0.25f && p[2] == 0.75f);
  glGetProgramEnvParameterfvARB(GL_VERTEX_PROGRAM_ARB, 40, p);
  check("the parameters are the environment parameters of the ARB programs", p[1] == 0.5f);
  {
    GLdouble two[8] = {1, 0, 0, 1, 0, 1, 0, 1};
    glProgramParameters4dvNV(GL_VERTEX_PROGRAM_NV, 41, 2, two);
    glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 42, GL_PROGRAM_PARAMETER_NV, p);
    check("glProgramParameters4dvNV", p[1] == 1.0f && p[0] == 0.0f);
  }
  glProgramParameter4fNV(GL_VERTEX_PROGRAM_NV, 96, 0, 0, 0, 0);
  check("parameter 96", glGetError() == GL_INVALID_VALUE);
  glLoadIdentity();
}

/* Tests the instructions of VP1.1, the position invariant option and
 * the relative addresses. */
static void test_programs(void) {
  static const char *v11 =
      "!!VP1.1\n"
      "OPTION NV_position_invariant;\n"
      "SUB R0, c[40], c[40];\n"         /* 0 */
      "ABS R1, -c[40];\n"               /* 0.25, 0.5, 0.75, 1 */
      "RCC R2.x, c[40].w;\n"            /* 1 */
      "DPH R3.x, R0, R0;\n"             /* 0 * 0 + 0 + 0 + 0 + w (0) = 0 */
      "ADD R1.x, R1.x, R3.x;\n"
      "MUL o[COL0], R1, R2.x;\n"
      "END";
  static const char *rel =
      "!!VP1.0\n"
      "DP4 o[HPOS].x, c[0], v[OPOS];\n"
      "DP4 o[HPOS].y, c[1], v[OPOS];\n"
      "DP4 o[HPOS].z, c[2], v[OPOS];\n"
      "DP4 o[HPOS].w, c[3], v[OPOS];\n"
      "ARL A0.x, v[TEX0].x;\n"
      "MOV o[COL0], c[A0.x + 41];\n"
      "END";
  reset();
  if (need("VP1.1", GL_VERTEX_PROGRAM_NV, 3, v11)) {
    glBindProgramNV(GL_VERTEX_PROGRAM_NV, 3);
    quad(0, 0, 0);
    dump("vp11");
    expect("VP1.1 with the position invariant option", 32, 32, 0x4080BF, 2);
  }
  reset();
  if (need("relative", GL_VERTEX_PROGRAM_NV, 4, rel)) {
    glBindProgramNV(GL_VERTEX_PROGRAM_NV, 4);
    glMultiTexCoord1fARB(GL_TEXTURE0_ARB, 1.0f);
    glEnable(GL_VERTEX_PROGRAM_NV);
    glColor3f(0, 0, 0);
    glBegin(GL_QUADS);
    glVertex2f(-1, -1);
    glVertex2f(1, -1);
    glVertex2f(1, 1);
    glVertex2f(-1, 1);
    glEnd();
    glDisable(GL_VERTEX_PROGRAM_NV);
    glFinish();
    expect("a relative address", 32, 32, 0x00FF00, 2);
  }
  glBindProgramNV(GL_VERTEX_PROGRAM_NV, 1);
}

/* Tests the vertex state programs. */
static void test_state_programs(void) {
  static const char *vsp =
      "!!VSP1.0\n"
      "MOV c[20], v[0];\n"
      "ADD c[21], c[20], c[20];\n"
      "MOV R0, c[A0.x + 20];\n"
      "MUL c[22].xy, v[0], c[40];\n"
      "END";
  GLfloat in[4] = {0.25f, 1, 2, 3}, p[4] = {0, 0, 0, 0};
  GLuint list;
  glProgramParameter4fNV(GL_VERTEX_PROGRAM_NV, 22, 9, 9, 9, 9);
  if (!need("vsp", GL_VERTEX_STATE_PROGRAM_NV, 5, vsp)) return;
  glExecuteProgramNV(GL_VERTEX_STATE_PROGRAM_NV, 5, in);
  check("glExecuteProgramNV", glGetError() == GL_NO_ERROR);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 20, GL_PROGRAM_PARAMETER_NV, p);
  check("a state program writes c[20]", p[0] == 0.25f && p[3] == 3.0f);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 21, GL_PROGRAM_PARAMETER_NV, p);
  check("a state program reads what it wrote", p[0] == 0.5f && p[1] == 2.0f);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 22, GL_PROGRAM_PARAMETER_NV, p);
  check("a state program keeps the components that it does not write",
        p[0] == 0.0625f && p[1] == 0.5f && p[2] == 9.0f && p[3] == 9.0f);
  glExecuteProgramNV(GL_VERTEX_PROGRAM_NV, 5, in);
  check("glExecuteProgramNV of the vertex program target", glGetError() == GL_INVALID_ENUM);
  glExecuteProgramNV(GL_VERTEX_STATE_PROGRAM_NV, 1, in);
  check("glExecuteProgramNV of a vertex program", glGetError() == GL_INVALID_OPERATION);
  glBindProgramNV(GL_VERTEX_PROGRAM_NV, 5);
  check("glBindProgramNV of a state program", glGetError() == GL_INVALID_OPERATION);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 20, GL_MODELVIEW, GL_IDENTITY_NV);
  glExecuteProgramNV(GL_VERTEX_STATE_PROGRAM_NV, 5, in);
  check("a state program can not write a tracked parameter", glGetError() == GL_INVALID_OPERATION);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 20, GL_NONE, GL_IDENTITY_NV);

  /* glLoadProgramNV and glExecuteProgramNV in a display list. */
  in[0] = 0.5f;
  list = glGenLists(1);
  glNewList(list, GL_COMPILE);
  glLoadProgramNV(GL_VERTEX_STATE_PROGRAM_NV, 6, (GLsizei)strlen(vsp), (const GLubyte *)vsp);
  glExecuteProgramNV(GL_VERTEX_STATE_PROGRAM_NV, 6, in);
  glEndList();
  in[0] = 7.0f;
  check("GL_COMPILE does not load the program", !glIsProgramNV(6));
  glCallList(list);
  glGetProgramParameterfvNV(GL_VERTEX_PROGRAM_NV, 20, GL_PROGRAM_PARAMETER_NV, p);
  check("the list loads and runs the state program", glIsProgramNV(6) && p[0] == 0.5f);
  glDeleteLists(list, 1);
  {
    GLuint ids[2] = {5, 6};
    glDeleteProgramsNV(2, ids);
  }
}

/* Tests the arrays and the functions of the vertex attributes. */
static void test_attribs(void) {
  static const GLfloat pos[4 * 2] = {-1, -1, 1, -1, 1, 1, -1, 1};
  static const GLubyte col[4 * 4] = {0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255};
  GLfloat v[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  GLint n = 0;
  reset();
  glBindProgramNV(GL_VERTEX_PROGRAM_NV, 1);
  glTrackMatrixNV(GL_VERTEX_PROGRAM_NV, 0, GL_MODELVIEW_PROJECTION_NV, GL_IDENTITY_NV);
  glVertexAttribPointerNV(0, 2, GL_FLOAT, 0, pos);
  glVertexAttribPointerNV(3, 4, GL_UNSIGNED_BYTE, 0, col);
  glEnableClientState(GL_VERTEX_ATTRIB_ARRAY0_NV);
  glEnableClientState(GL_VERTEX_ATTRIB_ARRAY3_NV);
  check("glIsEnabled(GL_VERTEX_ATTRIB_ARRAY3_NV)", glIsEnabled(GL_VERTEX_ATTRIB_ARRAY3_NV));
  glEnable(GL_VERTEX_PROGRAM_NV);
  glDrawArrays(GL_QUADS, 0, 4);
  glDisable(GL_VERTEX_PROGRAM_NV);
  glDisableClientState(GL_VERTEX_ATTRIB_ARRAY0_NV);
  glDisableClientState(GL_VERTEX_ATTRIB_ARRAY3_NV);
  glFinish();
  dump("arrays");
  expect("the attribute arrays", 32, 32, 0x0000FF, 2);
  glGetVertexAttribivNV(3, GL_ATTRIB_ARRAY_SIZE_NV, &n);
  check("GL_ATTRIB_ARRAY_SIZE_NV", n == 4);
  glVertexAttribPointerNV(3, 3, GL_UNSIGNED_BYTE, 0, col);
  check("an unsigned byte array of size 3", glGetError() == GL_INVALID_OPERATION);
  glVertexAttribPointerNV(3, 4, GL_INT, 0, col);
  check("an int array", glGetError() == GL_INVALID_ENUM);
  {
    GLfloat two[6] = {0.25f, 0.5f, 0.75f, 0.125f, 0.375f, 0.625f};
    glVertexAttribs3fvNV(6, 2, two);
    glGetVertexAttribfvNV(7, GL_CURRENT_ATTRIB_NV, v);
    check("glVertexAttribs3fvNV", v[0] == 0.125f && v[3] == 1.0f);
    glVertexAttrib4ubNV(6, 255, 0, 255, 0);
    glGetVertexAttribfvNV(6, GL_CURRENT_ATTRIB_NV, v);
    check("glVertexAttrib4ubNV is normalized", v[0] == 1.0f && v[1] == 0.0f);
  }
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_NV_vertex_program", ext && strstr(ext, "GL_NV_vertex_program ") != NULL);
  check("GL_NV_vertex_program1_1", ext && strstr(ext, "GL_NV_vertex_program1_1") != NULL);
  test_load();
  test_track();
  test_programs();
  test_state_programs();
  test_attribs();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  {
    GLuint ids[3] = {1, 3, 4};
    glDeleteProgramsNV(3, ids);
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl nvvp\n");
  return 0;
}
