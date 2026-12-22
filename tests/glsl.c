/* glsl.c - the tests of GLSL 1.10 in softgl: the shader and program
 * objects, the compiler, the linker, the uniforms, the attributes and
 * the shaders in the pipeline.
 *
 *     glsl [prefix]
 *
 * With a prefix, each scene is also written as prefix-name.ppm.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <GL/glext.h>

#include "harness.h"

/* The info log of the last shader or program that failed. */
static char info[4096];

/* Compiles a shader of type from src. Gives its name, or 0 (and writes
 * the log in info) when it does not compile. */
static GLuint shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  GLint ok = 0;
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderInfoLog(s, sizeof info, NULL, info);
    glDeleteShader(s);
    return 0;
  }
  return s;
}

/* Links a program from a vertex shader and a fragment shader (either
 * can be NULL). Gives its name, or 0 when it does not link; with quiet
 * 0, a failure is a test failure. */
static GLuint program_q(const char *vs, const char *fs, int quiet) {
  GLuint p = glCreateProgram(), v = 0, f = 0;
  GLint ok = 0;
  if (vs && !(v = shader(GL_VERTEX_SHADER, vs))) goto fail;
  if (fs && !(f = shader(GL_FRAGMENT_SHADER, fs))) goto fail;
  if (v) glAttachShader(p, v);
  if (f) glAttachShader(p, f);
  /* The shaders go with the program. */
  if (v) glDeleteShader(v);
  if (f) glDeleteShader(f);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (ok) return p;
  glGetProgramInfoLog(p, sizeof info, NULL, info);
fail:
  if (!quiet) printf("FAIL: shader or program: %s\n", info);
  if (!quiet) failures++;
  glDeleteProgram(p);
  return 0;
}

/* Links a program; a failure is a test failure. */
static GLuint program(const char *vs, const char *fs) { return program_q(vs, fs, 0); }

/* Sets a window projection and fills the window with a rectangle. */
static void fill(void) {
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(0, W, 0, H, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glBegin(GL_QUADS);
  glTexCoord2f(0, 0);
  glColor3f(1, 0, 0);
  glVertex2f(0, 0);
  glTexCoord2f(1, 0);
  glColor3f(0, 1, 0);
  glVertex2f(W, 0);
  glTexCoord2f(1, 1);
  glColor3f(0, 0, 1);
  glVertex2f(W, H);
  glTexCoord2f(0, 1);
  glColor3f(1, 1, 1);
  glVertex2f(0, H);
  glEnd();
  glFinish();
}

/* A vertex shader that does what the fixed functions do for the
 * position, the color and texture coordinate 0. */
static const char *pass_vs =
    "void main() {\n"
    "  gl_Position = ftransform();\n"
    "  gl_FrontColor = gl_Color;\n"
    "  gl_TexCoord[0] = gl_MultiTexCoord0;\n"
    "}\n";

/* The strings, the extensions and the limits. */
static void test_strings(void) {
  const char *ext = (const char *)glGetString(GL_EXTENSIONS);
  GLint v = 0;
  check("version 2.1", strncmp((const char *)glGetString(GL_VERSION), "2.1", 3) == 0);
  check("shading language 1.20",
        strcmp((const char *)glGetString(GL_SHADING_LANGUAGE_VERSION), "1.20") == 0);
  check("GL_ARB_shader_objects", strstr(ext, "GL_ARB_shader_objects ") != NULL);
  check("GL_ARB_vertex_shader", strstr(ext, "GL_ARB_vertex_shader ") != NULL);
  check("GL_ARB_fragment_shader", strstr(ext, "GL_ARB_fragment_shader ") != NULL);
  check("GL_ARB_shading_language_100", strstr(ext, "GL_ARB_shading_language_100") != NULL);
  glGetIntegerv(GL_MAX_VARYING_FLOATS, &v);
  check("max varying floats", v >= 32);
  glGetIntegerv(GL_MAX_VERTEX_UNIFORM_COMPONENTS, &v);
  check("max vertex uniform components", v >= 512);
  glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &v);
  check("max fragment uniform components", v >= 64);
  glGetIntegerv(GL_CURRENT_PROGRAM, &v);
  check("no current program", v == 0);
  check("proc glCreateShaderObjectARB", sgl_get_proc("glCreateShaderObjectARB") != NULL);
  check("proc glUniform4fARB", sgl_get_proc("glUniform4fARB") != NULL);
  check("proc glGetObjectParameterivARB", sgl_get_proc("glGetObjectParameterivARB") != NULL);
}

/* The compiler finds errors and writes them in the log. */
static void test_errors(void) {
  static const char *bad[] = {
      "void main() { gl_FragColor = 1.0; }",                      /* no implicit conversion */
      "void main() { int x = 1.0; }",                             /* no float to int */
      "void main() { gl_FragColor = vec4(undefined); }",          /* not declared */
      "void main() { vec2 v; v.xx = vec2(1.0); }",                /* swizzle written two times */
      "uniform float u; void main() { u = 1.0; }",                /* a uniform cannot change */
      "void main() { int i = 1 % 2; }",                           /* reserved operator */
      "#version 130\nvoid main() {}",                             /* version */
      "void main() { for (;;) { } break; }",                      /* break outside a loop */
      "struct S { float a; }; void main() { S s; s.b = 1.0; }",   /* no member */
      "void main() { gl_FragColor = vec4(1.0) }",                 /* syntax */
      "#extension GL_FOO : require\nvoid main() {}",              /* extension */
      "float f(float x); void main() { float y = f(true); }",     /* no overload */
      "void main() { float a[2]; a.size(); }",                    /* no such method */
      "uniform float u = gl_FragCoord.x; void main() {}",         /* uniform initializer not constant */
      "centroid uniform float u; void main() {}",                 /* centroid needs varying */
      "void main() { float a[2]; a[2] = 1.0; }",                  /* constant index out of range */
  };
  size_t i;
  for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    char what[64];
    GLuint s;
    info[0] = 0;
    s = shader(GL_FRAGMENT_SHADER, bad[i]);
    snprintf(what, sizeof what, "compile error %d", (int)i);
    check(what, s == 0 && strstr(info, "ERROR") != NULL);
  }
  /* A link error: a varying that the vertex shader does not have. */
  check("link error: varying",
        program_q(pass_vs, "varying vec4 v; void main() { gl_FragColor = v; }", 1) == 0 &&
            strstr(info, "varying") != NULL);
  check("link error: no main", program_q("void f() {}", NULL, 1) == 0);
  check("link error: no definition",
        program_q("void f(); void main() { f(); gl_Position = ftransform(); }", NULL, 1) == 0);
  while (glGetError() != GL_NO_ERROR) {
  }
}

/* The objects: their names, their parameters and their deletion. */
static void test_objects(void) {
  GLuint v = shader(GL_VERTEX_SHADER, pass_vs), p = glCreateProgram(), list[4];
  GLint n = -1;
  GLsizei count = 0;
  char src[512];
  check("is shader", glIsShader(v) && !glIsProgram(v));
  check("is program", glIsProgram(p) && !glIsShader(p));
  glGetShaderiv(v, GL_SHADER_TYPE, &n);
  check("shader type", n == GL_VERTEX_SHADER);
  glGetShaderiv(v, GL_SHADER_SOURCE_LENGTH, &n);
  check("source length", n == (GLint)strlen(pass_vs) + 1);
  glGetShaderSource(v, sizeof src, &count, src);
  check("source", strcmp(src, pass_vs) == 0 && count == (GLsizei)strlen(pass_vs));
  glAttachShader(p, v);
  glAttachShader(p, v);
  check("attach two times", glGetError() == GL_INVALID_OPERATION);
  glGetAttachedShaders(p, 4, &count, list);
  check("attached shaders", count == 1 && list[0] == v);
  glGetProgramiv(p, GL_ATTACHED_SHADERS, &n);
  check("attached count", n == 1);
  glDeleteShader(v);
  glGetShaderiv(v, GL_DELETE_STATUS, &n);
  check("delete status", n == GL_TRUE);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &n);
  check("link", n == GL_TRUE);
  glUseProgram(p);
  glGetIntegerv(GL_CURRENT_PROGRAM, &n);
  check("current program", (GLuint)n == p);
  glDetachShader(p, v);
  check("detached shader is gone", !glIsShader(v));
  glDeleteProgram(p);
  check("current program stays", glIsProgram(p));
  glUseProgram(0);
  check("program is gone", !glIsProgram(p));
  glUseProgram(12345);
  check("use bad name", glGetError() == GL_INVALID_VALUE);
  {
    GLuint q = glCreateProgram();
    glCompileShader(q);
    check("compile a program", glGetError() == GL_INVALID_OPERATION);
    glDeleteProgram(q);
  }
  {
    /* A program that did not link cannot be current. */
    GLuint q = glCreateProgram();
    glUseProgram(q);
    check("use unlinked", glGetError() == GL_INVALID_OPERATION);
    glDeleteProgram(q);
  }
}

/* A fragment shader with a uniform color, and the fixed vertex
 * functions. */
static void test_uniform_color(void) {
  GLuint p = program(NULL,
                     "uniform vec4 color;\n"
                     "void main() { gl_FragColor = color; }\n");
  GLint loc, n = 0;
  GLfloat got[4] = {0, 0, 0, 0};
  reset();
  if (!p) return;
  glUseProgram(p);
  loc = glGetUniformLocation(p, "color");
  check("uniform location", loc >= 0);
  check("unknown uniform", glGetUniformLocation(p, "nothing") == -1);
  glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
  check("active uniforms", n == 1);
  {
    char name[32];
    GLint size = 0;
    GLenum type = 0;
    glGetActiveUniform(p, 0, sizeof name, NULL, &size, &type, name);
    check("active uniform", strcmp(name, "color") == 0 && size == 1 && type == GL_FLOAT_VEC4);
  }
  glUniform4f(loc, 0.0f, 0.5f, 1.0f, 1.0f);
  glGetUniformfv(p, loc, got);
  check("get uniform", got[0] == 0.0f && got[1] == 0.5f && got[2] == 1.0f && got[3] == 1.0f);
  glUniform3f(loc, 1, 1, 1);
  check("uniform size mismatch", glGetError() == GL_INVALID_OPERATION);
  glUniform4i(loc, 1, 1, 1, 1);
  check("uniform type mismatch", glGetError() == GL_INVALID_OPERATION);
  glUniform4f(-1, 1, 1, 1, 1);
  check("location -1 is ignored", glGetError() == GL_NO_ERROR);
  fill();
  dump("uniform");
  expect("uniform color", 32, 32, 0x0080FF, 1);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* A vertex shader and a fragment shader with a varying. */
static void test_varying(void) {
  GLuint p = program(
      "varying vec3 c;\n"
      "void main() { gl_Position = ftransform(); c = gl_Color.rgb; }\n",
      "varying vec3 c;\n"
      "void main() { gl_FragColor = vec4(c.bgr, 1.0); }\n");
  reset();
  if (!p) return;
  glUseProgram(p);
  fill();
  dump("varying");
  /* The corners: red at the lower left becomes blue. */
  expect("varying: lower left", 0, 0, 0x0000FF, 12);
  expect("varying: lower right", W - 1, 0, 0x00FF00, 12);
  expect("varying: upper right", W - 1, H - 1, 0xFF0000, 12);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* Control flow: loops, conditions, functions with out parameters,
 * arrays with an index that is not a constant, and discard. */
static void test_control(void) {
  GLuint p = program(pass_vs,
                     "uniform float k[4];\n"
                     "void split(in float x, out float lo, inout float hi) { lo = x * 0.5; hi += lo; }\n"
                     "float sum(int n) {\n"
                     "  float s = 0.0;\n"
                     "  for (int i = 0; i < n; i++) { if (i == 2) continue; s += k[i]; }\n"
                     "  return s;\n"
                     "}\n"
                     "void main() {\n"
                     "  if (gl_TexCoord[0].x < 0.25) discard;\n"
                     "  float a[3];\n"
                     "  int j = 0;\n"
                     "  while (true) { a[j] = float(j) * 0.25; j++; if (j >= 3) break; }\n"
                     "  float lo, hi = 0.25;\n"
                     "  split(a[2], lo, hi);\n"
                     "  float g = sum(4);\n"
                     "  gl_FragColor = vec4(lo, hi, g, 1.0);\n"
                     "}\n");
  GLfloat k[4] = {0.125f, 0.25f, 100.0f, 0.125f};
  reset();
  if (!p) return;
  glUseProgram(p);
  glUniform1fv(glGetUniformLocation(p, "k"), 4, k);
  glUniform1f(glGetUniformLocation(p, "k[2]"), 50.0f);
  {
    GLfloat v = 0;
    glGetUniformfv(p, glGetUniformLocation(p, "k[2]"), &v);
    check("array element uniform", v == 50.0f);
  }
  fill();
  dump("control");
  /* lo = 0.25, hi = 0.5, sum = 0.125 + 0.25 + 0.125 = 0.5. */
  expect("control: computed", 48, 32, 0x408080, 1);
  expect("control: discarded", 4, 32, 0x000000, 0);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* A texture with a sampler on texture unit 1. */
static void test_texture(void) {
  static const GLubyte texels[4 * 4] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
  GLuint p = program(pass_vs,
                     "uniform sampler2D tex;\n"
                     "void main() { gl_FragColor = texture2D(tex, gl_TexCoord[0].st); }\n");
  GLuint t;
  reset();
  if (!p) return;
  glGenTextures(1, &t);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
  glActiveTexture(GL_TEXTURE0);
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "tex"), 1);
  glUniform1i(glGetUniformLocation(p, "tex"), 99);
  check("sampler out of range", glGetError() == GL_INVALID_VALUE);
  glUniform1f(glGetUniformLocation(p, "tex"), 1.0f);
  check("sampler with a float", glGetError() == GL_INVALID_OPERATION);
  fill();
  dump("texture");
  expect("texture: lower left", 8, 8, 0xFF0000, 0);
  expect("texture: lower right", 56, 8, 0x00FF00, 0);
  expect("texture: upper left", 8, 56, 0x0000FF, 0);
  expect("texture: upper right", 56, 56, 0xFFFFFF, 0);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteTextures(1, &t);
}

/* A shadow sampler with the compare mode of a depth texture. */
static void test_shadow(void) {
  static const GLfloat depths[2] = {0.25f, 0.75f};
  GLuint p = program(pass_vs,
                     "uniform sampler2DShadow s;\n"
                     "void main() { gl_FragColor = shadow2D(s, vec3(gl_TexCoord[0].st, 0.5)); }\n");
  GLuint t;
  reset();
  if (!p) return;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 2, 1, 0, GL_DEPTH_COMPONENT, GL_FLOAT, depths);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  glUseProgram(p);
  fill();
  dump("shadow");
  /* r = 0.5: more than 0.25 at the left (0), less than 0.75 at the
   * right (1). */
  expect("shadow: left", 8, 32, 0x000000, 0);
  expect("shadow: right", 56, 32, 0xFFFFFF, 0);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteTextures(1, &t);
}

/* A generic attribute with glBindAttribLocation, a matrix uniform and a
 * structure uniform. */
static void test_attribs_matrix(void) {
  static const char *vs =
      "attribute vec2 pos;\n"
      "attribute float shade;\n"
      "uniform mat4 m;\n"
      "struct S { vec3 color; float scale; };\n"
      "uniform S s;\n"
      "varying vec4 c;\n"
      "void main() {\n"
      "  gl_Position = m * vec4(pos, 0.0, 1.0);\n"
      "  c = vec4(s.color * s.scale * shade, 1.0);\n"
      "}\n";
  static const char *fs = "varying vec4 c; void main() { gl_FragColor = c; }\n";
  /* A matrix that maps 0..1 to -1..1, by columns. */
  static const GLfloat m[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, -1, -1, 0, 1};
  GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
  GLint ok = 0, shade;
  reset();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "pos");
  glBindAttribLocation(p, 0, "gl_Vertex");
  check("bind gl_ name", glGetError() == GL_INVALID_OPERATION);
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  check("attribs: link", ok);
  if (!ok) return;
  check("attrib location of pos", glGetAttribLocation(p, "pos") == 0);
  shade = glGetAttribLocation(p, "shade");
  check("attrib location of shade", shade > 0 && shade < 16);
  {
    GLint n = 0;
    glGetProgramiv(p, GL_ACTIVE_ATTRIBUTES, &n);
    check("active attributes", n == 2);
  }
  glUseProgram(p);
  glUniformMatrix4fv(glGetUniformLocation(p, "m"), 1, GL_FALSE, m);
  glUniform3f(glGetUniformLocation(p, "s.color"), 1.0f, 0.5f, 0.0f);
  glUniform1f(glGetUniformLocation(p, "s.scale"), 0.5f);
  glVertexAttrib1f(shade, 1.0f);
  glBegin(GL_QUADS);
  glVertexAttrib2f(0, 0.5f, 0.0f);
  glVertexAttrib2f(0, 1.0f, 0.0f);
  glVertexAttrib2f(0, 1.0f, 1.0f);
  glVertexAttrib1f(shade, 0.0f);
  glVertexAttrib2f(0, 0.5f, 1.0f);
  glEnd();
  glFinish();
  dump("attribs");
  expect("attribs: left half is empty", 16, 32, 0x000000, 0);
  expect("attribs: shaded", 48, 2, 0x804000, 4);
  glUseProgram(0);
  glDeleteShader(v);
  glDeleteShader(f);
  glDeleteProgram(p);
}

/* The built-in uniforms of the OpenGL state: a light, a material and
 * the matrices. */
static void test_state(void) {
  static const GLfloat diffuse[4] = {0.5f, 0.25f, 1.0f, 1.0f};
  static const GLfloat mat[4] = {1.0f, 1.0f, 0.5f, 1.0f};
  GLuint p = program(
      "void main() {\n"
      "  gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
      "  gl_FrontColor = gl_LightSource[0].diffuse * gl_FrontMaterial.diffuse;\n"
      "}\n",
      NULL);
  reset();
  if (!p) return;
  glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
  glMaterialfv(GL_FRONT, GL_DIFFUSE, mat);
  glUseProgram(p);
  fill();
  dump("state");
  expect("state: light times material", 32, 32, 0x804080, 1);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* gl_FragCoord, gl_FrontFacing and the built-in functions. */
static void test_builtins(void) {
  GLuint p = program(pass_vs,
                     "void main() {\n"
                     "  float r = gl_FragCoord.x < 32.0 ? 0.0 : 1.0;\n"
                     "  float g = gl_FrontFacing ? 1.0 : 0.0;\n"
                     "  vec3 n = normalize(vec3(3.0, 0.0, 4.0));\n"
                     "  float b = clamp(dot(n, vec3(0.0, 0.0, 1.0)), 0.0, 1.0) * step(0.5, 0.75)\n"
                     "            + length(vec2(0.0)) + max(sign(-2.0), 0.0) + mod(4.5, 2.0) - 0.5;\n"
                     "  bvec2 t = lessThan(vec2(1.0, 2.0), vec2(2.0, 1.0));\n"
                     "  if (!(t.x && !t.y) || !any(t) || all(t)) b = 0.0;\n"
                     "  gl_FragColor = vec4(r, g, b, 1.0);\n"
                     "}\n");
  reset();
  if (!p) return;
  glUseProgram(p);
  fill();
  dump("builtins");
  /* b = 0.8 + 0 + 0 + 0.5 - 0.5 = 0.8. */
  expect("builtins: left", 8, 32, 0x00FFCC, 1);
  expect("builtins: right", 56, 32, 0xFFFFCC, 1);
  /* A back face. */
  glFrontFace(GL_CW);
  fill();
  expect("builtins: back face", 8, 32, 0x0000CC, 1);
  glFrontFace(GL_CCW);
  glUseProgram(0);
  glDeleteProgram(p);
}

/* glUseProgram and glUniform in a display list. */
static void test_list(void) {
  GLuint p = program(NULL, "uniform vec4 color; void main() { gl_FragColor = color; }\n");
  GLuint l = glGenLists(1);
  GLint loc;
  reset();
  if (!p) return;
  glUseProgram(p);
  loc = glGetUniformLocation(p, "color");
  glUseProgram(0);
  glNewList(l, GL_COMPILE);
  glUseProgram(p);
  glUniform4f(loc, 1.0f, 0.0f, 1.0f, 1.0f);
  glEndList();
  glCallList(l);
  fill();
  dump("list");
  expect("list: program and uniform", 32, 32, 0xFF00FF, 0);
  glUseProgram(0);
  glDeleteLists(l, 1);
  glDeleteProgram(p);
}

/* The entry points of GL_ARB_shader_objects. */
static void test_arb(void) {
  typedef GLhandleARB(APIENTRY * create_fn)(GLenum);
  typedef void(APIENTRY * param_fn)(GLhandleARB, GLenum, GLint *);
  typedef void(APIENTRY * del_fn)(GLhandleARB);
  create_fn create = (create_fn)sgl_get_proc("glCreateShaderObjectARB");
  param_fn param = (param_fn)sgl_get_proc("glGetObjectParameterivARB");
  del_fn del = (del_fn)sgl_get_proc("glDeleteObjectARB");
  GLhandleARB h;
  GLint v = 0;
  if (!create || !param || !del) {
    check("ARB entry points", 0);
    return;
  }
  h = create(GL_FRAGMENT_SHADER_ARB);
  param(h, GL_OBJECT_TYPE_ARB, &v);
  check("ARB object type", v == GL_SHADER_OBJECT_ARB);
  param(h, GL_OBJECT_SUBTYPE_ARB, &v);
  check("ARB object subtype", v == GL_FRAGMENT_SHADER_ARB);
  del(h);
  check("ARB delete", !glIsShader(h));
}

/* The language: each fragment shader gives green when its checks pass
 * and red when one fails. */
static void test_language(void) {
  static const char *cases[] = {
      /* Matrices: column vectors, products, a matrix from a vector. */
      "mat2 m = mat2(1.0, 2.0, 3.0, 4.0); vec2 v = vec2(1.0, 1.0);\n"
      "ok = m * v == vec2(4.0, 6.0) && v * m == vec2(3.0, 7.0) && m[1] == vec2(3.0, 4.0)\n"
      "  && (m * m)[0] == vec2(7.0, 10.0) && mat2(vec4(1.0, 2.0, 3.0, 4.0)) == m\n"
      "  && matrixCompMult(m, m)[1].y == 16.0 && mat3(2.0)[1] == vec3(0.0, 2.0, 0.0);",
      /* Vectors with an index that is not a constant. */
      "vec4 v = vec4(1.0, 2.0, 3.0, 4.0); int i = int(gl_FragCoord.x) / 1000 + 2;\n"
      "float a = v[i]; v[i] = 9.0;\n"
      "ok = a == 3.0 && v == vec4(1.0, 2.0, 9.0, 4.0);",
      /* Arrays of structures, and equality of structures. */
      "struct P { vec2 xy; float w[2]; }; P p[3]; int i = int(gl_FragCoord.y) / 1000 + 1;\n"
      "p[i].xy = vec2(5.0, 6.0); p[i].w[1] = 7.0; p[0] = p[i];\n"
      "ok = p[0].xy.y == 6.0 && p[0].w[1] == 7.0 && p[0] == p[1] && !(p[0] != p[1]);",
      /* Integers: division cuts toward 0, and conversions. */
      "int a = 7, b = -7; ivec2 v = ivec2(vec2(2.9, -2.9));\n"
      "int c = 49; ok = c / c == 1 && 48 / c == 0 && a / 2 == 3 && b / 2 == -3 && v == ivec2(2, -2) && float(a) == 7.0 && bool(a) && !bool(0);",
      /* ++, --, compound assignments and the comma operator. */
      "int i = 1; int j = i++; int k = ++i; float f = 2.0; f *= 3.0; f -= 1.0; f /= 5.0;\n"
      "vec3 v = vec3(1.0); v += 1.0; v.y--; int n = (i = 5, i + 1);\n"
      "ok = j == 1 && k == 3 && i == 5 && n == 6 && f == 1.0 && v == vec3(2.0, 1.0, 2.0);",
      /* && and || find the right side only when needed. */
      "int n = 0; bool t = true, f = false;\n"
      "bool a = f && (++n > 0); bool b = t || (++n > 0); bool c = t && (++n > 0);\n"
      "ok = !a && b && c && n == 1 && (t ^^ f) && !(t ^^ t) && (f ? 0 : 1) == 1;",
      /* Loops: do-while, nested loops with break and continue. */
      "int s = 0, i = 0; do { s += i; i++; } while (i < 4);\n"
      "int c = 0; for (int x = 0; x < 4; x++) { for (int y = 0; y < 4; y++) { if (y > x) break;\n"
      "  if (y == 1) continue; c++; } }\n"
      "ok = s == 6 && c == 7;",
      /* Functions: overloads, return in a loop, and an array parameter. */
      "ok = twice(2.0) == 4.0 && twice(vec2(1.0, 2.0)) == vec2(2.0, 4.0) && first(3) == 3\n"
      "  && (g[0] = 1.0, g[1] = 2.0, g[2] = 3.0, total(g)) == 6.0 && base == 1.0;",
      /* Constants and swizzles. */
      "const int N = 3; float a[N + 1]; const vec3 c = vec3(1.0, 2.0, 3.0);\n"
      "vec4 v = c.zyxx; v.wx = vec2(8.0, 9.0);\n"
      "a[N] = 1.0;\n"
      "ok = v == vec4(9.0, 2.0, 1.0, 8.0) && a[3] == 1.0 && c.yz == vec2(2.0, 3.0);",
      /* Built-in functions. */
      "ok = abs(pow(2.0, 3.0) - 8.0) < 0.001 && abs(exp2(3.0) - 8.0) < 0.001 && abs(log2(8.0) - 3.0) < 0.001\n"
      "  && abs(sqrt(16.0) - 4.0) < 0.001 && abs(inversesqrt(4.0) - 0.5) < 0.001\n"
      "  && floor(-1.5) == -2.0 && ceil(-1.5) == -1.0 && fract(1.25) == 0.25\n"
      "  && min(vec2(1.0, 5.0), 2.0) == vec2(1.0, 2.0) && mix(0.0, 4.0, 0.25) == 1.0\n"
      "  && smoothstep(0.0, 1.0, 0.5) == 0.5 && cross(vec3(1, 0, 0), vec3(0, 1, 0)) == vec3(0, 0, 1)\n"
      "  && distance(vec2(0.0), vec2(3.0, 4.0)) == 5.0 && reflect(vec2(1.0, -1.0), vec2(0.0, 1.0)) == vec2(1.0, 1.0)\n"
      "  && faceforward(vec2(0.0, 1.0), vec2(0.0, 1.0), vec2(0.0, 1.0)) == vec2(0.0, -1.0)\n"
      "  && abs(radians(180.0) - 3.14159) < 0.001 && abs(degrees(3.14159) - 180.0) < 0.01\n"
      "  && abs(atan(1.0, 1.0) - 0.785398) < 0.001 && abs(sin(0.0)) < 0.001 && abs(cos(0.0) - 1.0) < 0.001\n"
      "  && refract(vec2(0.0, -1.0), vec2(0.0, 1.0), 1.0) == vec2(0.0, -1.0)\n"
      "  && all(equal(ivec2(1, 2), ivec2(1, 2))) && not(bvec2(true, false)) == bvec2(false, true);",
  };
  static const char *head =
      "float twice(float x) { return x * 2.0; }\n"
      "vec2 twice(vec2 x) { return x * 2.0; }\n"
      "int first(int n) { for (int i = 0; i < 10; i++) { if (i == n) return i; } return -1; }\n"
      "float total(float a[3]) { return a[0] + a[1] + a[2]; }\n"
      "float g[3];\n"
      "float base = 1.0;\n"
      "void main() {\n"
      "  bool ok;\n";
  size_t i;
  reset();
  for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    char src[4096], what[64];
    GLuint p;
    snprintf(src, sizeof src, "%s%s\n  gl_FragColor = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n}\n",
             head, cases[i]);
    p = program(pass_vs, src);
    snprintf(what, sizeof what, "language %d", (int)i);
    if (!p) {
      printf("  (case %d)\n", (int)i);
      continue;
    }
    glUseProgram(p);
    fill();
    expect(what, 32, 32, 0x00FF00, 0);
    glUseProgram(0);
    glDeleteProgram(p);
  }
}

/* GLSL 1.20: matrices that are not square, matrix functions, arrays,
 * implicit conversions, #version 120, invariant and centroid. Each case
 * sets ok as test_language does. */
static void test_glsl120(void) {
  static const char *cases[] = {
      /* mat2x3: 2 columns of 3 rows. */
      "mat2x3 m = mat2x3(1, 2, 3, 4, 5, 6);\n"
      "ok = m[1] == vec3(4.0, 5.0, 6.0) && m * vec2(1.0) == vec3(5.0, 7.0, 9.0) && vec3(1.0, 0.0, 0.0) * m == vec2(1.0, 4.0)\n"
      "  && transpose(m)[0] == vec2(1.0, 4.0) && (transpose(m) * m)[1] == vec2(32.0, 77.0)\n"
      "  && outerProduct(vec3(1.0, 2.0, 3.0), vec2(1.0, 2.0))[1] == vec3(2.0, 4.0, 6.0)\n"
      "  && mat2x3(2.0)[1] == vec3(0.0, 2.0, 0.0) && matrixCompMult(m, m)[0] == vec3(1.0, 4.0, 9.0);",
      /* A matrix from a matrix: the identity fills the rest. */
      "mat2 a = mat2(1.0, 2.0, 3.0, 4.0); mat3 b = mat3(a); mat4x2 c = mat4x2(b);\n"
      "ok = b[0] == vec3(1.0, 2.0, 0.0) && b[2] == vec3(0.0, 0.0, 1.0) && mat2(mat3(5.0)) == mat2(5.0)\n"
      "  && c[1] == vec2(3.0, 4.0) && c[3] == vec2(0.0) && mat2(transpose(mat3x2(a))) == mat2(1.0, 3.0, 2.0, 4.0);",
      /* Arrays: constructors, the size from the initializer, length(),
       * assignment and equality. */
      "float a[3] = float[3](1.0, 2.0, 3.0); float b[] = float[](1.0, 2.0, 3.0); float c[3];\n"
      "c = a; c[0] = 5.0; const vec2 k[2] = vec2[2](vec2(1.0), vec2(2.0));\n"
      "ok = a == b && a.length() == 3 && b[2] == 3.0 && c != a && c[0] == 5.0 && a[0] == 1.0 && k[1].y == 2.0;",
      /* Implicit conversions from int to float. */
      "float f = 1; f += 2; vec2 v = ivec2(1, 2); float g = 2 * 1.5;\n"
      "ok = f == 3.0 && v == vec2(1.0, 2.0) && g == 3.0 && twice(3) == 6.0 && (true ? 1 : 2.0) == 1.0\n"
      "  && abs(pow(2, 3) - 8.0) < 0.001 && 1 < 1.5 && halve(3) == 1.5;",
      /* The preprocessor knows the version. */
      "ok = __VERSION__ == 120;",
  };
  static const char *head =
      "#version 120\n"
      "centroid varying vec4 cv;\n"
      "invariant varying vec4 iv;\n"
      "float twice(float x) { return x * 2.0; }\n"
      "float halve(float x) { return x / 2; }\n"
      "void main() {\n"
      "  bool ok;\n";
  static const char *vs =
      "#version 120\n"
      "invariant gl_Position;\n"
      "centroid varying vec4 cv;\n"
      "invariant varying vec4 iv;\n"
      "void main() { gl_Position = ftransform(); cv = vec4(1.0); iv = vec4(1.0); }\n";
  static const GLfloat cols[6] = {0, 1, 0, 0, 0, 1};       /* columns (0,1,0) and (0,0,1) */
  static const GLfloat rows[6] = {0, 0, 1, 0, 0, 1};       /* the same matrix by rows */
  size_t i;
  GLuint p;
  GLint loc, size = 0;
  GLenum type = 0;
  GLfloat v[6];
  char name[32];
  reset();
  for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    char src[4096], what[64];
    snprintf(src, sizeof src, "%s%s\n  gl_FragColor = ok ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(1.0, 0.0, 0.0, 1.0);\n}\n",
             head, cases[i]);
    p = program(vs, src);
    snprintf(what, sizeof what, "glsl 1.20 case %d", (int)i);
    if (!p) {
      printf("  (case %d)\n", (int)i);
      continue;
    }
    glUseProgram(p);
    fill();
    expect(what, 32, 32, 0x00FF00, 0);
    glUseProgram(0);
    glDeleteProgram(p);
  }
  /* A uniform with an initializer, until the application sets it. */
  p = program(pass_vs, "uniform vec4 tint = vec4(0.0, 1.0, 0.0, 1.0);\nvoid main() { gl_FragColor = tint; }\n");
  if (p) {
    glUseProgram(p);
    loc = glGetUniformLocation(p, "tint");
    glGetUniformfv(p, loc, v);
    check("glGetUniformfv gives the initializer", v[0] == 0.0f && v[1] == 1.0f && v[3] == 1.0f);
    fill();
    expect("a uniform initializer", 32, 32, 0x00FF00, 0);
    glUniform4f(loc, 0, 0, 1, 1);
    fill();
    expect("the application sets the uniform", 32, 32, 0x0000FF, 0);
    glUseProgram(0);
    glDeleteProgram(p);
  }
  /* A mat2x3 uniform, by columns and by rows. */
  p = program(pass_vs, "uniform mat2x3 m;\nvoid main() { gl_FragColor = vec4(m * vec2(1.0, 0.0), 1.0); }\n");
  if (p) {
    glUseProgram(p);
    glGetActiveUniform(p, 0, sizeof name, NULL, &size, &type, name);
    check("the type of a mat2x3 uniform", type == GL_FLOAT_MAT2x3 && size == 1);
    loc = glGetUniformLocation(p, "m");
    glUniformMatrix2x3fv(loc, 1, GL_FALSE, cols);
    fill();
    expect("glUniformMatrix2x3fv", 32, 32, 0x00FF00, 0);
    glUniformMatrix2x3fv(loc, 1, GL_TRUE, rows);
    glGetUniformfv(p, loc, v);
    check("glUniformMatrix2x3fv with transpose", memcmp(v, cols, sizeof cols) == 0);
    glUniformMatrix3x2fv(loc, 1, GL_FALSE, cols);
    check("glUniformMatrix3x2fv on a mat2x3 is an error", glGetError() == GL_INVALID_OPERATION);
    glUseProgram(0);
    glDeleteProgram(p);
  }
  check("proc glUniformMatrix4x3fv", sgl_get_proc("glUniformMatrix4x3fv") != NULL);
}

/* dFdx, dFdy and fwidth: texture coordinate 0 goes from 0 to 1 over the
 * 64 pixels, thus its change for one pixel is 1 / 64. */
static void test_derivatives(void) {
  GLuint p = program(pass_vs,
                     "void main() {\n"
                     "  vec2 t = gl_TexCoord[0].st;\n"
                     "  float sq = t.s * t.s * 64.0;\n"
                     "  gl_FragColor = vec4(dFdx(t.s) * 32.0, dFdy(t.t) * 32.0 + dFdy(t.s) * 64.0, dFdx(sq) * 0.5, 1.0);\n"
                     "}\n");
  GLuint q = program(pass_vs,
                     "void main() {\n"
                     "  vec2 w = fwidth(gl_FragCoord.xy);\n"
                     "  if (gl_FragCoord.x > 32.0) w = fwidth(-gl_FragCoord.xy * 0.5);\n"
                     "  gl_FragColor = vec4(w * 0.25, dFdx(gl_FragCoord.y), 1.0);\n"
                     "}\n");
  reset();
  if (!p || !q) return;
  glUseProgram(p);
  fill();
  dump("derivatives");
  /* dFdx(s * s * 64) at x 32 is ((s + d)^2 - s^2) * 64 = 1.03. */
  expect("dFdx, dFdy and a product", 32, 32, 0x808083, 2);
  glUseProgram(q);
  fill();
  expect("fwidth of gl_FragCoord", 16, 32, 0x404000, 1);
  expect("fwidth of a scaled value", 48, 32, 0x202000, 1);
  /* A line has derivatives of its window position too. */
  glBegin(GL_LINES);
  glVertex2f(0, 10.5f);
  glVertex2f(W, 10.5f);
  glEnd();
  expect("fwidth on a line", 16, 10, 0x404000, 1);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteProgram(q);
}

/* noise1 to noise4: 0 at the integer points, from -1 to 1, smooth, and
 * the same for each run. */
static void test_noise(void) {
  GLuint p = program(pass_vs,
                     "void main() {\n"
                     "  gl_FragColor = vec4(noise1(vec2(3.0, 5.0)) + 0.5, noise2(vec3(1.0, 2.0, 3.0)).y + 0.5,\n"
                     "                      noise4(vec4(-2.0)).w + 0.5, 1.0);\n"
                     "}\n");
  GLuint q = program(pass_vs,
                     "void main() {\n"
                     "  vec3 n = noise3(gl_TexCoord[0].st * 6.0);\n"
                     "  gl_FragColor = vec4(n * 0.5 + 0.5, 1.0);\n"
                     "}\n");
  static uint32_t first[W * H];
  long sum = 0;
  int lo = 255, hi = 0, i, same = 1;
  reset();
  if (!p || !q) return;
  glUseProgram(p);
  fill();
  expect("noise is 0 at integer points", 32, 32, 0x808080, 1);
  glUseProgram(q);
  fill();
  dump("noise");
  memcpy(first, pixels, sizeof first);
  for (i = 0; i < W * H; i++) {
    int r = (int)((pixels[i] >> 16) & 0xFF);
    sum += r;
    if (r < lo) lo = r;
    if (r > hi) hi = r;
  }
  check("noise has a mean near 0", sum / (W * H) > 0x70 && sum / (W * H) < 0x90);
  check("noise changes", hi - lo > 60);
  /* Neighbor pixels are near: the noise is smooth. */
  for (i = 0; i + 1 < W; i++) {
    int a = (int)((pixels[32 * W + i] >> 16) & 0xFF), b = (int)((pixels[32 * W + i + 1] >> 16) & 0xFF);
    if (a - b > 24 || b - a > 24) same = 0;
  }
  check("noise is smooth", same);
  fill();
  check("noise is the same for each run", memcmp(first, pixels, sizeof first) == 0);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteProgram(q);
}

/* A vertex shader reads a texture (texture2D and texture2DLod). */
static void test_vertex_texture(void) {
  static const GLubyte texels[4 * 4] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
  GLuint p = program("uniform sampler2D tex;\n"
                     "void main() {\n"
                     "  gl_Position = ftransform();\n"
                     "  gl_FrontColor = texture2D(tex, vec2(0.75, 0.25)) * 0.5 +\n"
                     "                  texture2DLod(tex, vec2(0.25, 0.75), 0.0) * 0.5;\n"
                     "}\n",
                     "void main() { gl_FragColor = gl_Color; }\n");
  GLint n = 0;
  GLuint t;
  reset();
  glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &n);
  {
    GLint units = 0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
    check("vertex texture units", n >= 1 && n == units);
  }
  if (!p) return;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "tex"), 0);
  fill();
  dump("vertex-texture");
  /* Green (lower right) plus blue (upper left), each at half. */
  expect("a vertex shader reads a texture", 32, 32, 0x008080, 1);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteTextures(1, &t);
}

/* A fragment shader reads a mipmap level (texture2DLod), and a vertex
 * shader reads a uniform array of 300 vectors. */
static void test_fragment_lod(void) {
  GLubyte lvl0[4 * 4 * 4], lvl1[2 * 2 * 4];
  GLuint p = program("uniform vec4 k[300];\n"
                     "void main() {\n"
                     "  gl_Position = ftransform();\n"
                     "  gl_TexCoord[0] = gl_MultiTexCoord0;\n"
                     "  gl_FrontColor = k[299];\n"
                     "}\n",
                     "uniform sampler2D tex;\n"
                     "void main() { gl_FragColor = texture2DLod(tex, gl_TexCoord[0].xy, 1.0) + gl_Color; }\n");
  GLfloat blue[4] = {0.0f, 0.0f, 1.0f, 0.0f};
  GLuint t;
  int i;
  for (i = 0; i < 16; i++) {
    lvl0[4 * i] = 255, lvl0[4 * i + 1] = 0, lvl0[4 * i + 2] = 0, lvl0[4 * i + 3] = 255;
    if (i < 4) lvl1[4 * i] = 0, lvl1[4 * i + 1] = 255, lvl1[4 * i + 2] = 0, lvl1[4 * i + 3] = 255;
  }
  reset();
  if (!p) return;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, lvl0);
  glTexImage2D(GL_TEXTURE_2D, 1, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, lvl1);
  {
    GLubyte one[4] = {0, 255, 0, 255};
    glTexImage2D(GL_TEXTURE_2D, 2, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, one);
  }
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "tex"), 0);
  glUniform4fv(glGetUniformLocation(p, "k[299]"), 1, blue);
  fill();
  dump("fragment-lod");
  /* Level 1 is green; uniform 299 adds blue. */
  expect("a fragment shader reads level 1", 32, 32, 0x00FFFF, 1);
  glUseProgram(0);
  glDeleteProgram(p);
  glDeleteTextures(1, &t);
}

/* Runs the tests. */
/* The window color buffers 1 and 2 of sgl_set_color_buffers get
 * gl_FragData[1] and gl_FragData[2], and glClear clears them. */
static void test_window_mrt(sgl_context *ctx) {
  static uint32_t b1[W * H], b2[W * H];
  void *bufs[2];
  long rows[2] = {W, W};
  GLuint p = program(NULL, "void main() {\n"
                           "  gl_FragData[0] = vec4(1.0, 0.0, 0.0, 1.0);\n"
                           "  gl_FragData[1] = vec4(0.0, 1.0, 0.0, 1.0);\n"
                           "  gl_FragData[2] = vec4(0.0, 0.0, 1.0, 1.0);\n"
                           "}\n");
  bufs[0] = b1;
  bufs[1] = b2;
  memset(b1, 0x55, sizeof b1);
  memset(b2, 0x55, sizeof b2);
  reset();
  check("a long row is refused", !sgl_set_color_buffers(ctx, 4, bufs, rows));
  check("two extra color buffers", sgl_set_color_buffers(ctx, 2, bufs, rows));
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  check("glClear clears buffer 1", (b1[5] & 0xFFFFFF) == 0);
  if (p) {
    glUseProgram(p);
    fill();
    glUseProgram(0);
    glDeleteProgram(p);
  }
  expect("buffer 0 gets gl_FragData[0]", 32, 32, 0xFF0000, 0);
  check("buffer 1 gets gl_FragData[1]", (b1[32 * W + 32] & 0xFFFFFF) == 0x00FF00);
  check("buffer 2 gets gl_FragData[2]", (b2[32 * W + 32] & 0xFFFFFF) == 0x0000FF);
  check("no extra color buffers", sgl_set_color_buffers(ctx, 0, NULL, NULL));
  b1[0] = 0x123456;
  glClear(GL_COLOR_BUFFER_BIT);
  check("buffer 1 is no longer cleared", b1[0] == 0x123456);
}

int main(int argc, char **argv) {
  sgl_context *ctx;
  if (argc > 1) prefix = argv[1];
  ctx = make_context(0);
  test_strings();
  test_errors();
  test_objects();
  while (glGetError() != GL_NO_ERROR) {
  }
  test_uniform_color();
  test_varying();
  test_control();
  test_texture();
  test_shadow();
  test_attribs_matrix();
  test_state();
  test_builtins();
  test_list();
  test_arb();
  test_language();
  test_derivatives();
  test_noise();
  test_vertex_texture();
  test_fragment_lod();
  test_window_mrt(ctx);
  test_glsl120();
  {
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
      printf("FAIL: error %04x was recorded\n", e);
      failures++;
    }
  }
  sgl_destroy_context(ctx);
  if (failures) return 1;
  printf("PASS softgl glsl\n");
  return 0;
}
