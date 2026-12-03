/* fprog.c - the tests of the ARB fragment programs in softgl
 * (GL_ARB_fragment_program): the instructions, the texture samples,
 * KIL, result.depth, the fog options and the primitives.
 *
 *     fprog [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

static GLuint prog, tex;

/* Loads the text src into the bound fragment program. Gives 1 when it
 * is valid. */
static int load(const char *src) {
  GLint pos = 0;
  glProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(src), src);
  glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &pos);
  if (pos != -1) {
    glGetError();
    return 0;
  }
  return 1;
}

/* Loads src, or records a failure named what. Gives 1 when it is valid. */
static int need(const char *what, const char *src) {
  if (load(src)) return 1;
  printf("FAIL %s: the program is not valid: %s\n", what, (const char *)glGetString(GL_PROGRAM_ERROR_STRING_ARB));
  failures++;
  return 0;
}

/* Draws a quad from -1 to 1 with the texture coordinates 0 to 1 and the
 * current color, with the fragment program on. */
static void draw_quad(void) {
  reset();
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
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
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glFinish();
}

/* Loads a program of body, draws the quad and examines the pixel at
 * 32, 32. */
static void expect_body(const char *what, const char *body, uint32_t want, int tol) {
  char src[2048];
  snprintf(src, sizeof src, "!!ARBfp1.0\n%sEND\n", body);
  if (!need(what, src)) return;
  draw_quad();
  dump("quad");
  expect(what, 32, 32, want, tol);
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

/* Tests the queries and the errors. */
static void test_objects(void) {
  GLint v = 0;
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS_ARB, &v);
  check("GL_MAX_TEXTURE_IMAGE_UNITS_ARB", v >= 1);
  glGetIntegerv(GL_MAX_TEXTURE_COORDS_ARB, &v);
  check("GL_MAX_TEXTURE_COORDS_ARB", v >= 1);
  glGetProgramivARB(GL_FRAGMENT_PROGRAM_ARB, GL_MAX_PROGRAM_TEX_INSTRUCTIONS_ARB, &v);
  check("GL_MAX_PROGRAM_TEX_INSTRUCTIONS_ARB", v > 0);
  glGenProgramsARB(1, &prog);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  check("a valid program",
        load("!!ARBfp1.0\nTEMP t;\nTEX t, fragment.texcoord[0], texture[0], 2D;\n"
             "MUL result.color, t, fragment.color;\nEND\n"));
  glGetProgramivARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_TEX_INSTRUCTIONS_ARB, &v);
  check("GL_PROGRAM_TEX_INSTRUCTIONS_ARB is 1", v == 1);
  glGetProgramivARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_ALU_INSTRUCTIONS_ARB, &v);
  check("GL_PROGRAM_ALU_INSTRUCTIONS_ARB is 1", v == 1);
  check("ARL in a fragment program: not valid",
        !load("!!ARBfp1.0\nADDRESS a;\nARL a.x, 1;\nMOV result.color, 1;\nEND\n"));
  check("a vertex attribute: not valid", !load("!!ARBfp1.0\nMOV result.color, vertex.color;\nEND\n"));
  check("a bad texture target: not valid",
        !load("!!ARBfp1.0\nTEX result.color, fragment.texcoord, texture[0], 4D;\nEND\n"));
  check("two fog options: not valid",
        !load("!!ARBfp1.0\nOPTION ARB_fog_exp;\nOPTION ARB_fog_linear;\nMOV result.color, 1;\nEND\n"));
  check("no error after the objects", glGetError() == GL_NO_ERROR);
}

/* Tests the instructions and the inputs. */
static void test_instructions(void) {
  glColor4f(0.25f, 0.5f, 0.75f, 1);
  expect_body("fragment.color", "MOV result.color, fragment.color;\n", 0x4080BF, 1);
  glColor4f(1, 1, 1, 1);
  glSecondaryColor3f(0, 0.5f, 0);
  expect_body("fragment.color.secondary", "MOV result.color, fragment.color.secondary;\n", 0x008000, 1);
  glSecondaryColor3f(0, 0, 0);
  expect_body("CMP", "CMP result.color, {-1, 1, -1, 1}, {1, 1, 1, 1}, {0, 0, 0, 0};\n", 0xFF00FF, 0);
  expect_body("LRP", "LRP result.color, 0.25, {1, 1, 1, 1}, {0, 0.5, 1, 1};\n", 0x409FFF, 1);
  expect_body("SIN, COS", "TEMP t;\nSIN t.x, 0;\nCOS t.y, 0;\nMOV t.zw, {0, 0, 0.5, 1};\n"
              "MOV result.color, t;\n", 0x00FF80, 1);
  expect_body("SCS", "TEMP t;\nSCS t.xy, 1.5707963;\nMOV t.zw, {0, 0, 0.5, 1};\n"
              "MOV result.color, t;\n", 0x00FF80, 1);
  expect_body("_SAT", "ADD_SAT result.color, {0.75, 0.75, -1, 1}, {0.75, 0, 0, 0};\n", 0xFFBF00, 1);
  expect_body("rgba swizzle", "MOV result.color, {0.25, 0.5, 1, 1}.bgra;\n", 0xFF8040, 1);
  glProgramEnvParameter4fARB(GL_FRAGMENT_PROGRAM_ARB, 0, 0, 0.5f, 0.5f, 1);
  expect_body("program.env", "MOV result.color, program.env[0];\n", 0x008080, 1);
  glProgramLocalParameter4fARB(GL_FRAGMENT_PROGRAM_ARB, 1, 0.5f, 0, 0, 1);
  expect_body("program.local", "MOV result.color, program.local[1];\n", 0x800000, 1);
  glProgramEnvParameter4fARB(GL_FRAGMENT_PROGRAM_ARB, 0, 0, 0, 0, 0);

  /* fragment.position: x and y at the center of the pixel. */
  if (need("fragment.position", "!!ARBfp1.0\nMUL result.color, fragment.position, {0.015625, 0.015625, 0, 0};\nEND\n")) {
    draw_quad();
    expect("fragment.position at 16, 48", 16, 48, 0x42C200, 1);
  }
}

/* Tests the texture samples. */
static void test_textures(void) {
  make_texture();
  if (need("TEX", "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[0], 2D;\nEND\n")) {
    draw_quad();
    expect("TEX: bottom left", 16, 16, 0xFF0000, 0);
    expect("TEX: bottom right", 48, 16, 0x00FF00, 0);
    expect("TEX: top left", 16, 48, 0x0000FF, 0);
    expect("TEX: top right", 48, 48, 0xFFFFFF, 0);
    dump("tex");
  }
  /* The texture is not enabled for the fixed function: the program
   * still samples it. */
  check("GL_TEXTURE_2D is off", !glIsEnabled(GL_TEXTURE_2D));
  if (need("TXP", "!!ARBfp1.0\nTEMP c;\nMUL c, fragment.texcoord[0], {2, 2, 0, 0};\nMOV c.w, 4;\n"
                  "TXP result.color, c, texture[0], 2D;\nEND\n")) {
    draw_quad();
    expect("TXP: the left half of the texture", 48, 48, 0xFF0000, 0);
  }
  if (need("TXB", "!!ARBfp1.0\nTEMP c;\nMOV c, fragment.texcoord[0];\nMOV c.w, 0.5;\n"
                  "TXB result.color, c, texture[0], 2D;\nEND\n")) {
    draw_quad();
    expect("TXB with a bias: no mipmaps, the same texel", 48, 16, 0x00FF00, 0);
  }
  /* A unit with no texture gives (0, 0, 0, 1). */
  if (need("no texture", "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[1], 2D;\nEND\n")) {
    draw_quad();
    expect("a unit with no texture gives black", 32, 32, 0x000000, 0);
  }
  /* An alpha texture: the color is 0. */
  {
    static const GLubyte alpha[4] = {128, 128, 128, 128};
    GLuint t2;
    glGenTextures(1, &t2);
    glBindTexture(GL_TEXTURE_2D, t2);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, 2, 2, 0, GL_ALPHA, GL_UNSIGNED_BYTE, alpha);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    if (need("alpha texture", "!!ARBfp1.0\nTEMP t;\nTEX t, fragment.texcoord[0], texture[0], 2D;\n"
                              "ADD result.color, t, t.a;\nEND\n")) {
      draw_quad();
      expect("an alpha texture has color 0", 32, 32, 0x808080, 1);
    }
    glDeleteTextures(1, &t2);
    glBindTexture(GL_TEXTURE_2D, tex);
  }
}

/* Tests KIL, result.depth, the alpha test, the fog options and the
 * vertex program with the fragment program. */
static void test_fragments(void) {
  GLuint vp;
  if (need("KIL", "!!ARBfp1.0\nTEMP t;\nSUB t, fragment.texcoord[0], 0.5;\nKIL t.x;\n"
                  "MOV result.color, {0, 1, 0, 1};\nEND\n")) {
    draw_quad();
    expect("KIL: left half killed", 16, 32, 0x000000, 0);
    expect("KIL: right half drawn", 48, 32, 0x00FF00, 0);
  }

  /* result.depth: a quad at depth 0.25 hides a quad at depth 0.5. */
  if (need("result.depth", "!!ARBfp1.0\nMOV result.color, {0, 0, 1, 1};\nMOV result.depth.z, 0.25;\nEND\n")) {
    reset();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glColor3f(1, 0, 0);
    glRectf(-1, -1, 0, 1); /* z 0 is window depth 0.5 */
    glBegin(GL_QUADS);
    glColor3f(0, 1, 0);
    glVertex3f(0, -1, -0.8f); /* window depth 0.1 */
    glVertex3f(1, -1, -0.8f);
    glVertex3f(1, 1, -0.8f);
    glVertex3f(0, 1, -0.8f);
    glEnd();
    glColor3f(1, 1, 1);
    glDisable(GL_DEPTH_TEST);
    expect("result.depth hides a farther quad", 16, 32, 0x0000FF, 0);
    expect("result.depth is behind a nearer quad", 48, 32, 0x00FF00, 0);
  }

  /* The alpha test comes after the program. */
  if (need("alpha", "!!ARBfp1.0\nMOV result.color, {1, 1, 1, 0.25};\nEND\n")) {
    reset();
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glDisable(GL_ALPHA_TEST);
    expect("the alpha test after the program", 32, 32, 0x000000, 0);
  }

  /* OPTION ARB_fog_linear with the fog coordinate. */
  if (need("fog", "!!ARBfp1.0\nOPTION ARB_fog_linear;\nMOV result.color, {1, 1, 1, 1};\nEND\n")) {
    glFogi(GL_FOG_MODE, GL_EXP); /* the option sets the mode */
    glFogf(GL_FOG_START, 0);
    glFogf(GL_FOG_END, 1);
    glFogfv(GL_FOG_COLOR, (const GLfloat[]){0, 0, 0, 1});
    glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
    reset();
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glFogCoordf(0.75f);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glFogi(GL_FOG_COORDINATE_SOURCE, GL_FRAGMENT_DEPTH);
    expect("OPTION ARB_fog_linear", 32, 32, 0x404040, 2);
  }
  /* Fog is off without the option, also with GL_FOG on. */
  if (need("no fog", "!!ARBfp1.0\nMOV result.color, {1, 1, 1, 1};\nEND\n")) {
    reset();
    glEnable(GL_FOG);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glDisable(GL_FOG);
    expect("no fog option: no fog", 32, 32, 0xFFFFFF, 0);
  }

  /* A vertex program gives the texture coordinates of the fragment
   * program. */
  glGenProgramsARB(1, &vp);
  glBindProgramARB(GL_VERTEX_PROGRAM_ARB, vp);
  {
    static const char vsrc[] =
        "!!ARBvp1.0\nOPTION ARB_position_invariant;\nMOV result.texcoord[1], {0.25, 0.75, 0, 1};\nEND\n";
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(vsrc), vsrc);
  }
  if (need("vp and fp", "!!ARBfp1.0\nTEX result.color, fragment.texcoord[1], texture[0], 2D;\nEND\n")) {
    reset();
    glEnable(GL_VERTEX_PROGRAM_ARB);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glRectf(-1, -1, 1, 1);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    glDisable(GL_VERTEX_PROGRAM_ARB);
    expect("a vertex program and a fragment program", 32, 32, 0x0000FF, 0);
  }
  glDeleteProgramsARB(1, &vp);
}

/* Tests points and lines with a fragment program. */
static void test_primitives(void) {
  if (!need("points", "!!ARBfp1.0\nMOV result.color, fragment.texcoord[0];\nEND\n")) return;
  reset();
  glMatrixMode(GL_PROJECTION);
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glPointSize(8);
  glBegin(GL_POINTS);
  glTexCoord2f(1, 0);
  glVertex2f(16, 16);
  glEnd();
  /* A point sprite: s from 0 to 1 from left to right. */
  glEnable(GL_POINT_SPRITE_ARB);
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE);
  glBegin(GL_POINTS);
  glVertex2f(48, 48);
  glEnd();
  glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_FALSE);
  glDisable(GL_POINT_SPRITE_ARB);
  glPointSize(1);
  glBegin(GL_LINES);
  glTexCoord2f(0, 1);
  glVertex2f(0, 32.5f);
  glVertex2f(64, 32.5f);
  glEnd();
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  dump("prims");
  expect("a point", 17, 17, 0xFF0000, 0);
  expect("outside the point", 22, 22, 0x000000, 0);
  expect("a sprite: left", 45, 48, 0x306F00, 2);
  expect("a sprite: right", 51, 48, 0xEF6F00, 2);
  expect("a line", 10, 32, 0x00FF00, 0);
}

/* Draws a tilted quad in perspective with a checker texture, with the
 * fragment program on or off. */
static void draw_tilted(int fp) {
  reset();
  glMatrixMode(GL_PROJECTION);
  glFrustum(-1, 1, -1, 1, 1, 10);
  glMatrixMode(GL_MODELVIEW);
  glTranslatef(0, 0, -1.8f);
  glRotatef(-60, 1, 0, 0);
  if (fp)
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
  else
    glEnable(GL_TEXTURE_2D);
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
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDisable(GL_TEXTURE_2D);
  glFinish();
}

/* Tests that the perspective correction of a fragment program gives the
 * image of the fixed function. */
static void test_perspective(void) {
  static GLubyte img[8 * 8 * 3];
  static uint32_t fixed_img[W * H];
  GLuint t;
  int i, bad = 0;
  for (i = 0; i < 64; i++) memset(img + i * 3, ((i % 8) / 2 + (i / 16)) & 1 ? 255 : 0, 3);
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 8, 8, 0, GL_RGB, GL_UNSIGNED_BYTE, img);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
  draw_tilted(0);
  memcpy(fixed_img, pixels, sizeof fixed_img);
  if (need("perspective", "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[0], 2D;\nEND\n")) {
    draw_tilted(1);
    dump("tilted");
    for (i = 0; i < W * H; i++)
      if ((pixels[i] & 0xFFFFFF) != (fixed_img[i] & 0xFFFFFF)) bad++;
    if (bad > W * H / 200) {
      printf("FAIL perspective: %d pixels differ from the fixed function\n", bad);
      failures++;
    }
  }
  glDeleteTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, tex);
}

/* Sets a window projection and the raster position x, y. */
static void raster_at(GLfloat x, GLfloat y) {
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glRasterPos2f(x, y);
}

/* Tests the pixel rectangles: glDrawPixels, glCopyPixels and glBitmap
 * go through the fragment program. */
static void test_pixels(void) {
  static GLubyte img[8 * 8 * 4];
  static const GLubyte bits[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  GLuint empty;
  memset(img, 255, sizeof img);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  /* glDrawPixels: the color of the image is fragment.color. */
  if (need("draw pixels", "!!ARBfp1.0\nMUL result.color, fragment.color, {0, 1, 0.5, 1};\nEND\n")) {
    reset();
    raster_at(8, 8);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    expect("glDrawPixels through the program", 12, 12, 0x00FF80, 1);
    expect("glDrawPixels: outside the image", 20, 20, 0x000000, 0);
  }

  /* The texture coordinates of the raster position. */
  if (need("raster texcoord", "!!ARBfp1.0\nTEX result.color, fragment.texcoord[0], texture[0], 2D;\nEND\n")) {
    reset();
    glTexCoord2f(0.75f, 0.75f);
    raster_at(8, 8);
    glTexCoord2f(0, 0);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    expect("glDrawPixels samples at the raster texture coordinates", 12, 12, 0xFFFFFF, 0);
  }

  /* KIL with fragment.position: the left half of the image is killed. */
  if (need("pixels kil", "!!ARBfp1.0\nTEMP t;\nSUB t, fragment.position, 12;\nKIL t.x;\n"
                         "MOV result.color, {1, 0, 0, 1};\nEND\n")) {
    reset();
    raster_at(8, 8);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    expect("glDrawPixels with KIL: killed", 10, 12, 0x000000, 0);
    expect("glDrawPixels with KIL: drawn", 14, 12, 0xFF0000, 0);
  }

  /* glBitmap: the color is the raster color. */
  if (need("bitmap", "!!ARBfp1.0\nMUL result.color, fragment.color, program.env[1];\nEND\n")) {
    glProgramEnvParameter4fARB(GL_FRAGMENT_PROGRAM_ARB, 1, 1, 0.5f, 0, 1);
    reset();
    glColor3f(1, 1, 1);
    raster_at(40, 40);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glBitmap(8, 8, 0, 0, 0, 0, bits);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    expect("glBitmap through the program", 44, 44, 0xFF8000, 1);
  }

  /* glCopyPixels: the copied color goes through the program. */
  if (need("copy", "!!ARBfp1.0\nMOV result.color, fragment.color.bgra;\nEND\n")) {
    reset();
    raster_at(8, 8);
    glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glColor3f(1, 0, 0);
    glRectf(8, 8, 16, 16);
    glColor3f(1, 1, 1);
    raster_at(40, 8);
    glEnable(GL_FRAGMENT_PROGRAM_ARB);
    glCopyPixels(8, 8, 8, 8, GL_COLOR);
    glDisable(GL_FRAGMENT_PROGRAM_ARB);
    expect("glCopyPixels through the program", 44, 12, 0x0000FF, 0);
  }

  /* A fragment program that is not valid: GL_INVALID_OPERATION. */
  glGenProgramsARB(1, &empty);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, empty);
  glEnable(GL_FRAGMENT_PROGRAM_ARB);
  glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glDrawPixels with no valid program gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glBitmap(8, 8, 0, 0, 0, 0, bits);
  check("glBitmap with no valid program gives GL_INVALID_OPERATION", glGetError() == GL_INVALID_OPERATION);
  glDisable(GL_FRAGMENT_PROGRAM_ARB);
  glDrawPixels(8, 8, GL_RGBA, GL_UNSIGNED_BYTE, img);
  check("glDrawPixels with the program off", glGetError() == GL_NO_ERROR);
  glBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, prog);
  glDeleteProgramsARB(1, &empty);
}

/* Runs the tests. */
int main(int argc, char **argv) {
  sgl_context *ctx;
  const char *ext;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  ext = (const char *)glGetString(GL_EXTENSIONS);
  check("GL_ARB_fragment_program", ext && strstr(ext, "GL_ARB_fragment_program") != NULL);
  test_objects();
  test_instructions();
  test_textures();
  test_fragments();
  test_primitives();
  test_perspective();
  test_pixels();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  glDeleteProgramsARB(1, &prog);
  glDeleteTextures(1, &tex);
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl fprog\n");
  return 0;
}
