/* shader.c - the shader and program objects of OpenGL 2.0 and of
 * GL_ARB_shader_objects, GL_ARB_vertex_shader and GL_ARB_fragment_shader:
 * the source of the shaders, compilation, linking, the uniforms and the
 * attributes. The compiler is in glslpp.c, glslparse.c and glslgen.c.
 *
 * Shader objects and program objects share one namespace in the shared
 * state of the contexts. An object is freed when its name is deleted
 * and no other object or context uses it: a program holds its attached
 * shaders, and a context holds its current program.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "glsl.h"
#include "sgl.h"

/* A shader object or a program object. */
struct sgl_glsl_obj {
  struct sgl_glsl_obj *next; /* the next object in the hash chain */
  GLuint name;
  int is_program;
  int refs;                  /* the name, the attachments and the contexts */
  int deleted;               /* glDeleteShader or glDeleteProgram was called */
  sgl_strbuf log;            /* the info log */
  /* A shader. */
  GLenum type;               /* GL_VERTEX_SHADER or GL_FRAGMENT_SHADER */
  char *source;
  int compiled;
  glsl_unit *unit;
  char *compiled_source;     /* the source of the last compilation, or NULL */
  int es;                    /* compiled in an OpenGL ES 2.0 context */
  /* A program. */
  struct sgl_glsl_obj **attached;
  int nattached, capattached;
  glsl_binding *bindings;
  int linked, validated;
  int has_exe;               /* exe has a program: a link succeeded one time */
  glsl_linked exe;           /* the programs of the last link that succeeded */
  unsigned char *binary;     /* the program binary of exe, or NULL */
  size_t binary_size;
  glsl_xfb_request xfb;      /* glTransformFeedbackVaryings, for the next link */
  glsl_binding *fragdata;    /* glBindFragDataLocation, for the next link */
};

typedef struct sgl_glsl_obj obj;

/* ---- Objects ---- */

/* Gives the object with name, or NULL. */
static obj *find(sgl_shared *s, GLuint name) {
  obj *o;
  if (!name) return NULL;
  for (o = s->glsl[name & 63]; o; o = o->next)
    if (o->name == name) return o;
  return NULL;
}

/* Frees a list of bindings. */
static void free_bindings(glsl_binding *b) {
  while (b) {
    glsl_binding *n = b->next;
    free(b->name);
    free(b);
    b = n;
  }
}

/* Gives a new copy of the string s, or NULL with no memory. */
static char *dup_string(const char *s) {
  size_t n = strlen(s) + 1;
  char *d = (char *)malloc(n);
  if (d) memcpy(d, s, n);
  return d;
}

/* Lets go of a reference to an object, and frees it at the last. */
/* Frees the names of a transform feedback request. */
static void free_names(glsl_xfb_request *r) {
  int i;
  for (i = 0; i < r->n; i++) free(r->names[i]);
  free(r->names);
  r->names = NULL;
  r->n = 0;
}

static void release(sgl_shared *s, obj *o) {
  obj **pp;
  int i;
  if (!o || --o->refs > 0) return;
  for (pp = &s->glsl[o->name & 63]; *pp; pp = &(*pp)->next)
    if (*pp == o) {
      *pp = o->next;
      break;
    }
  free(o->log.s);
  free(o->source);
  free(o->compiled_source);
  free(o->binary);
  glsl_unit_free(o->unit);
  for (i = 0; i < o->nattached; i++) release(s, o->attached[i]);
  free(o->attached);
  free_bindings(o->bindings);
  free_bindings(o->fragdata);
  free_names(&o->xfb);
  if (o->has_exe) glsl_linked_free(&o->exe);
  free(o);
}

/* Makes an object and gives its name, or 0. */
static GLuint create(int is_program, GLenum type) {
  sgl_context *c = sgl_ctx;
  sgl_shared *s = c->shared;
  obj *o = (obj *)calloc(1, sizeof *o);
  if (!o) {
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  if (!s->next_glsl) s->next_glsl = 1;
  while (find(s, s->next_glsl) || !s->next_glsl) s->next_glsl++;
  o->name = s->next_glsl++;
  o->is_program = is_program;
  o->type = type;
  o->refs = 1;
  o->next = s->glsl[o->name & 63];
  s->glsl[o->name & 63] = o;
  return o->name;
}

/* Frees the objects of a set of shared state (from release_shared). */
void sgl_glsl_free_shared(sgl_shared *s) {
  int i;
  for (i = 0; i < 64; i++)
    while (s->glsl[i]) {
      obj *o = s->glsl[i];
      o->refs = 1;
      /* The attachments go too: they do not hold the object again. */
      o->nattached = 0;
      release(s, o);
    }
}

/* Lets go of the current program of a context (from the free of the
 * context). */
void sgl_glsl_free(sgl_context *c) {
  if (c->glsl_program) release(c->shared, c->glsl_program);
  c->glsl_program = NULL;
}

/* Gives the current context outside glBegin and glEnd, or records
 * GL_INVALID_OPERATION and gives NULL. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* Gives the object with name: a shader when want is 0, a program when
 * want is 1, or either when want is -1. Records GL_INVALID_VALUE for a
 * name that is not an object, and GL_INVALID_OPERATION for an object of
 * the other kind. */
static obj *lookup(sgl_context *c, GLuint name, int want) {
  obj *o = find(c->shared, name);
  if (!o) {
    sgl_error(GL_INVALID_VALUE);
    return NULL;
  }
  if (want >= 0 && o->is_program != want) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return o;
}

/* Deletes the name of an object: the object goes when nothing uses it. */
static void delete_name(sgl_context *c, obj *o) {
  if (o->deleted) return;
  o->deleted = 1;
  release(c->shared, o);
}

/* Copies string s into buf (size bytes, with a 0 at the end), and gives
 * the length in *length. */
static void copy_out(const char *s, GLsizei size, GLsizei *length, GLchar *buf) {
  GLsizei n = 0;
  if (!s) s = "";
  if (size > 0 && buf) {
    n = (GLsizei)strlen(s);
    if (n > size - 1) n = size - 1;
    memcpy(buf, s, (size_t)n);
    buf[n] = 0;
  }
  if (length) *length = n;
}

/* ---- Shaders ---- */

/* glCreateShader: makes a shader object. */
GLuint APIENTRY sgl_CreateShader(GLenum type) {
  if (!outside()) return 0;
  if (type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  return create(0, type);
}

/* glCreateProgram: makes a program object. */
GLuint APIENTRY sgl_CreateProgram(void) {
  if (!outside()) return 0;
  return create(1, 0);
}

/* glShaderSource: sets the source of a shader: the strings one after
 * the other. A length below 0 (or no lengths) is a string with a 0 at
 * its end. */
void APIENTRY sgl_ShaderSource(GLuint shader, GLsizei count, const GLchar **string, const GLint *length) {
  sgl_context *c = outside();
  obj *o;
  size_t total = 0, at = 0;
  char *src;
  GLsizei i;
  if (!c || !(o = lookup(c, shader, 0))) return;
  if (count < 0 || (count > 0 && !string)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < count; i++)
    if (string[i]) total += length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
  src = (char *)malloc(total + 1);
  if (!src) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  for (i = 0; i < count; i++) {
    size_t n;
    if (!string[i]) continue;
    n = length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
    memcpy(src + at, string[i], n);
    at += n;
  }
  src[at] = 0;
  free(o->source);
  o->source = src;
}

/* glCompileShader: compiles the source of a shader. */
void APIENTRY sgl_CompileShader(GLuint shader) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, shader, 0))) return;
  free(o->log.s);
  memset(&o->log, 0, sizeof o->log);
  glsl_unit_free(o->unit);
  o->es = c->profile == SGL_PROFILE_ES2 || c->profile == SGL_PROFILE_SC2;
  o->unit = glsl_compile(o->type == GL_FRAGMENT_SHADER, o->source ? o->source : "", o->es, &o->log);
  o->compiled = o->unit != NULL;
  free(o->compiled_source);
  o->compiled_source = NULL;
  if (o->compiled) o->compiled_source = dup_string(o->source ? o->source : "");
}

/* glReleaseShaderCompiler (OpenGL ES 2.0): the compiler keeps no
 * memory between compilations, thus this does nothing. */
void APIENTRY sgl_ReleaseShaderCompiler(void) {}

/* glShaderBinary (OpenGL ES 2.0): softgl has no shader binary formats
 * (GL_NUM_SHADER_BINARY_FORMATS is 0), thus each format is wrong. */
void APIENTRY sgl_ShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryformat, const void *binary,
                               GLsizei length) {
  (void)shaders;
  (void)binaryformat;
  (void)binary;
  if (!outside()) return;
  sgl_error(count < 0 || length < 0 ? GL_INVALID_VALUE : GL_INVALID_ENUM);
}

/* glGetShaderPrecisionFormat (OpenGL ES 2.0): gives the range (as
 * powers of 2) and the precision (in bits) of a precision qualifier.
 * All the precisions are the same: a float is a float of 32 bits, and
 * an int is a float with an exact integer value. */
void APIENTRY sgl_GetShaderPrecisionFormat(GLenum shadertype, GLenum precisiontype, GLint *range,
                                           GLint *precision) {
  if (!outside()) return;
  if ((shadertype != GL_VERTEX_SHADER && shadertype != GL_FRAGMENT_SHADER) || precisiontype < GL_LOW_FLOAT ||
      precisiontype > GL_HIGH_INT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (precisiontype <= GL_HIGH_FLOAT) {
    range[0] = range[1] = 127;
    *precision = 23;
  } else {
    /* An int has 32 bits: -2^31 to 2^31 - 1. */
    range[0] = 31;
    range[1] = 30;
    *precision = 0;
  }
}

/* glDeleteShader: deletes a shader. An attached shader stays until it
 * is detached. */
void APIENTRY sgl_DeleteShader(GLuint shader) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !shader || !(o = lookup(c, shader, 0))) return;
  delete_name(c, o);
}

/* glDeleteProgram: deletes a program. The current program stays until
 * it is not current. */
void APIENTRY sgl_DeleteProgram(GLuint program) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !program || !(o = lookup(c, program, 1))) return;
  delete_name(c, o);
}

/* glDeleteObjectARB: deletes a shader or a program. */
void APIENTRY sgl_DeleteObjectARB(GLhandleARB obj_) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !obj_ || !(o = lookup(c, obj_, -1))) return;
  delete_name(c, o);
}

/* glIsShader: tells if name is a shader. */
GLboolean APIENTRY sgl_IsShader(GLuint shader) {
  obj *o;
  if (!outside()) return GL_FALSE;
  o = find(sgl_ctx->shared, shader);
  return o && !o->is_program ? GL_TRUE : GL_FALSE;
}

/* glIsProgram: tells if name is a program. */
GLboolean APIENTRY sgl_IsProgram(GLuint program) {
  obj *o;
  if (!outside()) return GL_FALSE;
  o = find(sgl_ctx->shared, program);
  return o && o->is_program ? GL_TRUE : GL_FALSE;
}

/* glGetShaderSource: copies the source of a shader. */
void APIENTRY sgl_GetShaderSource(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *source) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, shader, 0))) return;
  if (bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  copy_out(o->source, bufSize, length, source);
}

/* ---- Programs ---- */

/* glAttachShader: attaches a shader to a program. */
void APIENTRY sgl_AttachShader(GLuint program, GLuint shader) {
  sgl_context *c = outside();
  obj *p, *s;
  int i;
  if (!c || !(p = lookup(c, program, 1)) || !(s = lookup(c, shader, 0))) return;
  for (i = 0; i < p->nattached; i++)
    if (p->attached[i] == s) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
  if (p->nattached == p->capattached) {
    int nc = p->capattached ? p->capattached * 2 : 4;
    obj **q = (obj **)realloc(p->attached, (size_t)nc * sizeof *q);
    if (!q) {
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    p->attached = q;
    p->capattached = nc;
  }
  p->attached[p->nattached++] = s;
  s->refs++;
}

/* glDetachShader: detaches a shader from a program. */
void APIENTRY sgl_DetachShader(GLuint program, GLuint shader) {
  sgl_context *c = outside();
  obj *p, *s;
  int i;
  if (!c || !(p = lookup(c, program, 1)) || !(s = lookup(c, shader, 0))) return;
  for (i = 0; i < p->nattached; i++)
    if (p->attached[i] == s) {
      memmove(p->attached + i, p->attached + i + 1, (size_t)(p->nattached - i - 1) * sizeof *p->attached);
      p->nattached--;
      release(c->shared, s);
      return;
    }
  sgl_error(GL_INVALID_OPERATION);
}

/* glGetAttachedShaders: gives the names of the shaders of a program. */
void APIENTRY sgl_GetAttachedShaders(GLuint program, GLsizei maxCount, GLsizei *count, GLuint *shaders) {
  sgl_context *c = outside();
  obj *p;
  GLsizei i, n = 0;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (maxCount < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < p->nattached && n < maxCount; i++) shaders[n++] = p->attached[i]->name;
  if (count) *count = n;
}

/* glGetAttachedObjectsARB: gives the handles of the shaders of a
 * program. */
void APIENTRY sgl_GetAttachedObjectsARB(GLhandleARB containerObj, GLsizei maxCount, GLsizei *count,
                                        GLhandleARB *obj_) {
  sgl_GetAttachedShaders(containerObj, maxCount, count, obj_);
}

/* Sets the binding of name to index in *list: a new binding, or a
 * change of the binding of the same name. Gives 0 (with the error) when
 * there is no memory. */
static int set_binding(glsl_binding **list, const char *name, int index) {
  glsl_binding *b;
  size_t len;
  for (b = *list; b; b = b->next)
    if (strcmp(b->name, name) == 0) {
      b->index = index;
      return 1;
    }
  len = strlen(name);
  b = (glsl_binding *)calloc(1, sizeof *b);
  if (b) b->name = (char *)malloc(len + 1);
  if (!b || !b->name) {
    free(b);
    sgl_error(GL_OUT_OF_MEMORY);
    return 0;
  }
  memcpy(b->name, name, len + 1);
  b->index = index;
  b->next = *list;
  *list = b;
  return 1;
}

/* Binds the attribute (attrib 1) or the fragment output (attrib 0) name
 * of program to index, for the next link. */
static void bind_name(GLuint program, GLuint index, const GLchar *name, int attrib) {
  sgl_context *c = outside();
  obj *p;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (index >= (GLuint)(attrib ? SGL_MAX_VERTEX_ATTRIBS : SGL_MAX_DRAW_BUFFERS)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!name || strncmp(name, "gl_", 3) == 0) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  set_binding(attrib ? &p->bindings : &p->fragdata, name, (int)index);
}

/* glBindAttribLocation: binds an attribute name to a generic attribute
 * index, for the next link. */
void APIENTRY sgl_BindAttribLocation(GLuint program, GLuint index, const GLchar *name) {
  bind_name(program, index, name, 1);
}

/* glBindFragDataLocation (OpenGL 3.0): binds an "out" variable of the
 * fragment shader to a draw buffer, for the next link. */
void APIENTRY sgl_BindFragDataLocation(GLuint program, GLuint color, const GLchar *name) {
  bind_name(program, color, name, 0);
}

/* glGetFragDataLocation (OpenGL 3.0): gives the draw buffer of an "out"
 * variable of the fragment shader of the last link, or -1. */
GLint APIENTRY sgl_GetFragDataLocation(GLuint program, const GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  int i;
  if (!c || !(p = lookup(c, program, 1))) return -1;
  if (!p->linked) {
    sgl_error(GL_INVALID_OPERATION);
    return -1;
  }
  for (i = 0; i < p->exe.nfragouts; i++)
    if (strcmp(p->exe.fragouts[i].name, name) == 0) return p->exe.fragouts[i].location;
  return -1;
}

/* Puts the result of a link that succeeded into program p. */
static void set_exe(obj *p, glsl_linked *out) {
  if (p->has_exe) glsl_linked_free(&p->exe);
  p->exe = *out;
  p->has_exe = 1;
}

/* ---- Program binaries ----
 *
 * The program binary of softgl (SGL_PROGRAM_BINARY_FORMAT) keeps the
 * text of the shaders of a link and the attribute bindings, not the
 * instructions. glProgramBinary compiles and links the text again. A
 * binary is a list of 32-bit values in the byte order of the system:
 *
 *   "SGLB", 1 (the version of the format), the number of bindings,
 *   for each binding: its index, the length of its name, the name;
 *   the number of shaders,
 *   for each shader: its stage (0 vertex, 1 fragment), 1 for GLSL ES,
 *   the length of its text, the text.
 *
 * Each name and text is padded with zeros to a multiple of 4 bytes. */

#define BINARY_MAGIC 0x424C4753u /* "SGLB" in memory on a little-endian system */

/* A writer or a reader of a program binary. */
typedef struct binbuf {
  unsigned char *p;
  size_t at, size;
  int bad;                   /* a value was not in the buffer */
} binbuf;

/* Writes the 32-bit value v (or counts its size when b->p is NULL). */
static void put_u32(binbuf *b, uint32_t v) {
  if (b->p) memcpy(b->p + b->at, &v, 4);
  b->at += 4;
}

/* Writes the n bytes of s with their length, padded to 4 bytes. */
static void put_text(binbuf *b, const char *s, size_t n) {
  put_u32(b, (uint32_t)n);
  if (b->p) {
    memcpy(b->p + b->at, s, n);
    memset(b->p + b->at + n, 0, (4 - (n & 3)) & 3);
  }
  b->at += (n + 3) & ~(size_t)3;
}

/* Reads a 32-bit value. */
static uint32_t get_u32(binbuf *b) {
  uint32_t v = 0;
  if (b->at > b->size || b->size - b->at < 4) {
    b->bad = 1;
    return 0;
  }
  memcpy(&v, b->p + b->at, 4);
  b->at += 4;
  return v;
}

/* Reads a text into a new string, or gives NULL. */
static char *get_text(binbuf *b) {
  uint32_t n = get_u32(b);
  size_t padded = ((size_t)n + 3) & ~(size_t)3;
  char *s;
  if (b->bad || padded < n || padded > b->size - b->at) {
    b->bad = 1;
    return NULL;
  }
  s = (char *)malloc((size_t)n + 1);
  if (!s) {
    b->bad = 1;
    return NULL;
  }
  memcpy(s, b->p + b->at, n);
  s[n] = 0;
  b->at += padded;
  return s;
}

/* Writes the binary of program p with the bindings b (or counts its
 * size when out->p is NULL). */
static void write_binary(const obj *p, const glsl_binding *b, binbuf *out) {
  const glsl_binding *k;
  uint32_t n = 0;
  int i;
  put_u32(out, BINARY_MAGIC);
  put_u32(out, 1);
  for (k = b; k; k = k->next) n++;
  put_u32(out, n);
  for (k = b; k; k = k->next) {
    put_u32(out, (uint32_t)k->index);
    put_text(out, k->name, strlen(k->name));
  }
  put_u32(out, (uint32_t)p->nattached);
  for (i = 0; i < p->nattached; i++) {
    const obj *s = p->attached[i];
    put_u32(out, s->type == GL_FRAGMENT_SHADER);
    put_u32(out, (uint32_t)s->es);
    put_text(out, s->compiled_source, strlen(s->compiled_source));
  }
}

/* Makes the binary of program p after a link with the bindings b. With
 * no memory, the program has no binary (GL_PROGRAM_BINARY_LENGTH is 0). */
static void make_binary(obj *p, const glsl_binding *b) {
  binbuf out;
  int i;
  free(p->binary);
  p->binary = NULL;
  p->binary_size = 0;
  for (i = 0; i < p->nattached; i++)
    if (!p->attached[i]->compiled_source) return;
  memset(&out, 0, sizeof out);
  write_binary(p, b, &out);
  out.p = (unsigned char *)malloc(out.at);
  if (!out.p) return;
  out.size = out.at;
  out.at = 0;
  write_binary(p, b, &out);
  p->binary = out.p;
  p->binary_size = out.size;
}

/* glGetProgramBinary (OpenGL ES 3.0, GL_OES_get_program_binary): gives
 * the binary of the last link that succeeded. */
void APIENTRY sgl_GetProgramBinary(GLuint program, GLsizei bufSize, GLsizei *length, GLenum *binaryFormat,
                                   void *binary) {
  sgl_context *c = outside();
  obj *p;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!p->linked || !p->binary || (size_t)bufSize < p->binary_size) {
    if (length) *length = 0;
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  memcpy(binary, p->binary, p->binary_size);
  if (length) *length = (GLsizei)p->binary_size;
  *binaryFormat = SGL_PROGRAM_BINARY_FORMAT;
}

/* glProgramBinary (OpenGL SC 2.0, OpenGL ES 3.0,
 * GL_OES_get_program_binary): compiles and links the shaders of a
 * binary of glGetProgramBinary. A binary that is not correct makes the
 * link fail, which is not an error. */
void APIENTRY sgl_ProgramBinary(GLuint program, GLenum binaryFormat, const void *binary, GLsizei length) {
  sgl_context *c = outside();
  obj *p;
  binbuf in;
  glsl_binding *bindings = NULL, **tail = &bindings;
  glsl_unit *units[2][64];
  int nunits[2] = {0, 0}, ok, i, k;
  uint32_t n;
  glsl_linked out;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (binaryFormat != SGL_PROGRAM_BINARY_FORMAT) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (length < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  free(p->log.s);
  memset(&p->log, 0, sizeof p->log);
  p->validated = 0;
  memset(&in, 0, sizeof in);
  in.p = (unsigned char *)binary;
  in.size = binary ? (size_t)length : 0;
  in.bad = get_u32(&in) != BINARY_MAGIC || get_u32(&in) != 1;
  /* The bindings. */
  for (n = get_u32(&in); !in.bad && n > 0; n--) {
    glsl_binding *b = (glsl_binding *)calloc(1, sizeof *b);
    if (!b) {
      in.bad = 1;
      break;
    }
    *tail = b;
    tail = &b->next;
    b->index = (int)get_u32(&in);
    b->name = get_text(&in);
  }
  /* The shaders. */
  for (n = get_u32(&in); !in.bad && n > 0; n--) {
    uint32_t stage = get_u32(&in), es = get_u32(&in);
    char *src = get_text(&in);
    if (in.bad || stage > 1 || nunits[stage] == 64) {
      in.bad = 1;
    } else if (!(units[stage][nunits[stage]] = glsl_compile((int)stage, src, es != 0, &p->log))) {
      in.bad = 1;
    } else {
      nunits[stage]++;
    }
    free(src);
  }
  if (in.bad) glsl_log(&p->log, "ERROR", 0, "the program binary is not correct");
  {
    glsl_link_opts o;
    o.attribs = bindings;
    o.fragdata = p->fragdata;
    o.xfb = &p->xfb;
    ok = !in.bad && glsl_link(units[0], nunits[0], units[1], nunits[1], &o, &out, &p->log);
  }
  for (k = 0; k < 2; k++)
    for (i = 0; i < nunits[k]; i++) glsl_unit_free(units[k][i]);
  p->linked = ok;
  if (ok) {
    set_exe(p, &out);
    free(p->binary);
    p->binary = (unsigned char *)malloc((size_t)length);
    p->binary_size = p->binary ? (size_t)length : 0;
    if (p->binary) memcpy(p->binary, binary, (size_t)length);
  }
  free_bindings(bindings);
}

/* glLinkProgram: links the shaders of a program. When the link fails,
 * the programs of the last link stay in use. */
void APIENTRY sgl_LinkProgram(GLuint program) {
  sgl_context *c = outside();
  obj *p;
  glsl_unit *vs[64], *fs[64];
  int nvs = 0, nfs = 0, i, ok = 1;
  glsl_linked out;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (c->xfb.active && p == c->glsl_program) {
    /* OpenGL 3.0: transform feedback uses the program. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  free(p->log.s);
  memset(&p->log, 0, sizeof p->log);
  p->validated = 0;
  for (i = 0; i < p->nattached; i++) {
    obj *s = p->attached[i];
    if (!s->compiled) {
      glsl_log(&p->log, "ERROR", 0, "shader %u is not compiled", s->name);
      ok = 0;
    } else if (s->type == GL_VERTEX_SHADER) {
      if (nvs < 64) vs[nvs++] = s->unit;
    } else if (nfs < 64) {
      fs[nfs++] = s->unit;
    }
  }
  if (ok) {
    glsl_link_opts o;
    o.attribs = p->bindings;
    o.fragdata = p->fragdata;
    o.xfb = &p->xfb;
    ok = glsl_link(vs, nvs, fs, nfs, &o, &out, &p->log);
  }
  p->linked = ok;
  if (!ok) return;
  set_exe(p, &out);
  make_binary(p, p->bindings);
}

/* glUseProgram: makes a program current, or none with 0. */
void APIENTRY sgl_UseProgram(GLuint program) {
  sgl_context *c = outside();
  obj *p = NULL;
  if (!c) return;
  if (c->xfb.active) {
    /* OpenGL 3.0: the program cannot change during transform feedback. */
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (program) {
    if (!(p = lookup(c, program, 1))) return;
    if (!p->linked) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
    p->refs++;
  }
  if (c->glsl_program) release(c->shared, c->glsl_program);
  c->glsl_program = p;
}

/* glGetHandleARB: gives the current program for GL_PROGRAM_OBJECT_ARB. */
GLhandleARB APIENTRY sgl_GetHandleARB(GLenum pname) {
  sgl_context *c = outside();
  if (!c) return 0;
  if (pname != GL_PROGRAM_OBJECT_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  return c->glsl_program ? c->glsl_program->name : 0;
}

/* Tells if two samplers of other targets use one texture unit in the
 * programs of p. Writes the log when they do. */
static int sampler_conflict(obj *p) {
  int unit_target[32], s, i;
  for (i = 0; i < 32; i++) unit_target[i] = -1;
  for (i = 0; i < p->exe.nuniforms; i++) {
    const glsl_uniform *u = &p->exe.uniforms[i];
    int e;
    if (u->type.base != B_SAMPLER) continue;
    for (s = 0; s < 2; s++) {
      if (u->sampler[s] < 0 || !p->exe.prog[s]) continue;
      for (e = 0; e < u->size; e++) {
        int unit = p->exe.prog[s]->sampler_unit[u->sampler[s] + e] & 31;
        int target = u->type.sampler;
        if (unit_target[unit] >= 0 && unit_target[unit] != target) {
          glsl_log(&p->log, "ERROR", 0, "samplers of two types use texture unit %d", unit);
          return 1;
        }
        unit_target[unit] = target;
      }
    }
  }
  return 0;
}

/* glValidateProgram: tells in the log and in GL_VALIDATE_STATUS if the
 * program can run with the current state. */
void APIENTRY sgl_ValidateProgram(GLuint program) {
  sgl_context *c = outside();
  obj *p;
  if (!c || !(p = lookup(c, program, 1))) return;
  free(p->log.s);
  memset(&p->log, 0, sizeof p->log);
  if (!p->linked) {
    glsl_log(&p->log, "ERROR", 0, "the program is not linked");
    p->validated = 0;
    return;
  }
  p->validated = !sampler_conflict(p);
}

/* Gives the length of the longest name of a list, with its 0. */
#define MAX_NAME_LENGTH(list, n, out)                          \
  do {                                                        \
    int i_;                                                   \
    (out) = 0;                                                \
    for (i_ = 0; i_ < (n); i_++) {                            \
      int l_ = (int)strlen((list)[i_].name) + 1;              \
      if (l_ > (out)) (out) = l_;                             \
    }                                                         \
  } while (0)

/* Gives the value of parameter pname of object o in *v. Gives 0 (and
 * records GL_INVALID_ENUM) for a pname that o does not have. */
static int object_param(obj *o, GLenum pname, GLint *v) {
  switch (pname) {
    case GL_OBJECT_TYPE_ARB: *v = o->is_program ? GL_PROGRAM_OBJECT_ARB : GL_SHADER_OBJECT_ARB; return 1;
    case GL_DELETE_STATUS: *v = o->deleted; return 1;
    case GL_INFO_LOG_LENGTH: *v = o->log.n ? (GLint)o->log.n + 1 : 0; return 1;
    default: break;
  }
  if (!o->is_program) {
    switch (pname) {
      case GL_SHADER_TYPE: *v = (GLint)o->type; return 1;
      case GL_COMPILE_STATUS: *v = o->compiled; return 1;
      case GL_SHADER_SOURCE_LENGTH: *v = o->source ? (GLint)strlen(o->source) + 1 : 0; return 1;
      default: break;
    }
  } else {
    int has = o->has_exe;
    switch (pname) {
      case GL_LINK_STATUS: *v = o->linked; return 1;
      case GL_PROGRAM_BINARY_LENGTH: *v = o->linked ? (GLint)o->binary_size : 0; return 1;
      case GL_VALIDATE_STATUS: *v = o->validated; return 1;
      case GL_ATTACHED_SHADERS: *v = o->nattached; return 1;
      case GL_ACTIVE_UNIFORMS: *v = has ? o->exe.nuniforms : 0; return 1;
      case GL_ACTIVE_ATTRIBUTES: *v = has ? o->exe.nattribs : 0; return 1;
      case GL_ACTIVE_UNIFORM_MAX_LENGTH:
        *v = 0;
        if (has) MAX_NAME_LENGTH(o->exe.uniforms, o->exe.nuniforms, *v);
        return 1;
      case GL_ACTIVE_ATTRIBUTE_MAX_LENGTH:
        *v = 0;
        if (has) MAX_NAME_LENGTH(o->exe.attribs, o->exe.nattribs, *v);
        return 1;
      /* OpenGL 3.0: the transform feedback varyings of the last link. */
      case GL_TRANSFORM_FEEDBACK_VARYINGS: *v = has ? o->exe.nxfb : 0; return 1;
      case GL_TRANSFORM_FEEDBACK_BUFFER_MODE:
        *v = (has ? o->exe.xfb_separate : o->xfb.separate) ? GL_SEPARATE_ATTRIBS : GL_INTERLEAVED_ATTRIBS;
        return 1;
      case GL_TRANSFORM_FEEDBACK_VARYING_MAX_LENGTH:
        *v = 0;
        if (has) MAX_NAME_LENGTH(o->exe.xfb, o->exe.nxfb, *v);
        return 1;
      default: break;
    }
  }
  sgl_error(GL_INVALID_ENUM);
  return 0;
}

/* glGetShaderiv: gives a parameter of a shader. */
void APIENTRY sgl_GetShaderiv(GLuint shader, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, shader, 0))) return;
  if (pname == GL_OBJECT_TYPE_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  object_param(o, pname, params);
}

/* glGetProgramiv: gives a parameter of a program. */
void APIENTRY sgl_GetProgramiv(GLuint program, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, program, 1))) return;
  if (pname == GL_OBJECT_TYPE_ARB) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  object_param(o, pname, params);
}

/* glGetObjectParameterivARB: gives a parameter of a shader or a
 * program. */
void APIENTRY sgl_GetObjectParameterivARB(GLhandleARB obj_, GLenum pname, GLint *params) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, obj_, -1))) return;
  if (pname == GL_OBJECT_SUBTYPE_ARB && !o->is_program) {
    *params = (GLint)o->type;
    return;
  }
  object_param(o, pname, params);
}

/* glGetObjectParameterfvARB: gives a parameter of a shader or a program
 * as a float. */
void APIENTRY sgl_GetObjectParameterfvARB(GLhandleARB obj_, GLenum pname, GLfloat *params) {
  GLint v = 0;
  GLenum before = sgl_ctx->error;
  sgl_GetObjectParameterivARB(obj_, pname, &v);
  if (sgl_ctx->error == before) *params = (GLfloat)v;
}

/* glGetShaderInfoLog: copies the info log of a shader. */
void APIENTRY sgl_GetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, shader, 0))) return;
  if (bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  copy_out(o->log.s, bufSize, length, infoLog);
}

/* glGetProgramInfoLog: copies the info log of a program. */
void APIENTRY sgl_GetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, program, 1))) return;
  if (bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  copy_out(o->log.s, bufSize, length, infoLog);
}

/* glGetInfoLogARB: copies the info log of a shader or a program. */
void APIENTRY sgl_GetInfoLogARB(GLhandleARB obj_, GLsizei maxLength, GLsizei *length, GLcharARB *infoLog) {
  sgl_context *c = outside();
  obj *o;
  if (!c || !(o = lookup(c, obj_, -1))) return;
  if (maxLength < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  copy_out(o->log.s, maxLength, length, infoLog);
}

/* ---- Uniforms ---- */

/* Gives the GLenum of the type of a uniform or an attribute. */
GLenum glsl_type_enum(const glsl_type *t) {
  static const GLenum floats[4] = {GL_FLOAT, GL_FLOAT_VEC2, GL_FLOAT_VEC3, GL_FLOAT_VEC4};
  static const GLenum ints[4] = {GL_INT, GL_INT_VEC2, GL_INT_VEC3, GL_INT_VEC4};
  static const GLenum bools[4] = {GL_BOOL, GL_BOOL_VEC2, GL_BOOL_VEC3, GL_BOOL_VEC4};
  /* The matrices by columns and rows (2 to 4). */
  static const GLenum mats[3][3] = {{GL_FLOAT_MAT2, GL_FLOAT_MAT2x3, GL_FLOAT_MAT2x4},
                                    {GL_FLOAT_MAT3x2, GL_FLOAT_MAT3, GL_FLOAT_MAT3x4},
                                    {GL_FLOAT_MAT4x2, GL_FLOAT_MAT4x3, GL_FLOAT_MAT4}};
  /* The samplers by target: float, int (isampler) and uint (usampler). */
  static const GLenum samplers[SGL_TT_COUNT][3] = {
      {GL_SAMPLER_1D, GL_INT_SAMPLER_1D, GL_UNSIGNED_INT_SAMPLER_1D},
      {GL_SAMPLER_2D, GL_INT_SAMPLER_2D, GL_UNSIGNED_INT_SAMPLER_2D},
      {GL_SAMPLER_3D, GL_INT_SAMPLER_3D, GL_UNSIGNED_INT_SAMPLER_3D},
      {GL_SAMPLER_CUBE, GL_INT_SAMPLER_CUBE, GL_UNSIGNED_INT_SAMPLER_CUBE},
      {GL_SAMPLER_2D_RECT, GL_INT_SAMPLER_2D_RECT, GL_UNSIGNED_INT_SAMPLER_2D_RECT},
      {GL_SAMPLER_1D_ARRAY, GL_INT_SAMPLER_1D_ARRAY, GL_UNSIGNED_INT_SAMPLER_1D_ARRAY},
      {GL_SAMPLER_2D_ARRAY, GL_INT_SAMPLER_2D_ARRAY, GL_UNSIGNED_INT_SAMPLER_2D_ARRAY}};
  static const GLenum shadows[SGL_TT_COUNT] = {GL_SAMPLER_1D_SHADOW, GL_SAMPLER_2D_SHADOW, 0,
                                               GL_SAMPLER_CUBE_SHADOW, GL_SAMPLER_2D_RECT_SHADOW,
                                               GL_SAMPLER_1D_ARRAY_SHADOW, GL_SAMPLER_2D_ARRAY_SHADOW};
  static const GLenum uints[4] = {GL_UNSIGNED_INT, GL_UNSIGNED_INT_VEC2, GL_UNSIGNED_INT_VEC3,
                                  GL_UNSIGNED_INT_VEC4};
  if (t->base == B_SAMPLER) {
    int k = t->sampler < SGL_TT_COUNT ? t->sampler : SGL_TT_2D;
    if (t->shadow && shadows[k]) return shadows[k];
    return samplers[k][t->sint == B_INT ? 1 : t->sint == B_UINT ? 2 : 0];
  }
  if (t->cols > 1) return mats[t->cols - 2][t->rows - 2];
  if (t->base == B_INT) return ints[t->rows - 1];
  if (t->base == B_UINT) return uints[t->rows - 1];
  if (t->base == B_BOOL) return bools[t->rows - 1];
  return floats[t->rows - 1];
}

/* Gives the linked current program, or records GL_INVALID_OPERATION and
 * gives NULL. */
static obj *current(sgl_context *c) {
  if (!c->glsl_program || !c->glsl_program->has_exe) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c->glsl_program;
}

/* Gives the uniform of location loc of linked program p, and its
 * element in *e, or NULL. */
static const glsl_uniform *at_location(obj *p, GLint loc, int *e) {
  int i;
  for (i = 0; i < p->exe.nuniforms; i++) {
    const glsl_uniform *u = &p->exe.uniforms[i];
    if (loc >= u->location && loc < u->location + u->size) {
      *e = loc - u->location;
      return u;
    }
  }
  return NULL;
}

/* Writes count elements of a uniform at loc in the current program from
 * the values v: comps values for each element (rows * cols for a
 * matrix). is_int tells that the values come from glUniform*i (they
 * are then GLint). mcols is the columns of a matrix, or 0 for a value
 * that is not a matrix; transpose tells that a matrix has rows in v. */
static void set_uniform(GLint loc, GLsizei count, int comps, int is_int, int mcols, int transpose,
                        const void *v) {
  sgl_context *c = outside();
  obj *p;
  const glsl_uniform *u;
  int e, k, s, rows, cols;
  if (!c || !(p = current(c))) return;
  if (loc == -1) return;
  if (count < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  if (!(u = at_location(p, loc, &e))) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  rows = u->type.rows;
  cols = u->type.cols;
  /* The call must agree with the type of the uniform. */
  if (rows * cols != comps || (mcols ? cols != mcols : cols > 1) || (count > 1 && u->size == 1) ||
      (u->type.base == B_FLOAT && is_int) || (u->type.base == B_INT && is_int != 1) ||
      (u->type.base == B_UINT && is_int != 2) || (u->type.base == B_SAMPLER && (is_int != 1 || comps != 1))) {
    sgl_error(GL_INVALID_OPERATION);
    return;
  }
  if (count > u->size - e) count = u->size - e;
  for (k = 0; k < count; k++, e++) {
    GLfloat f[16];
    GLint unit = 0;
    int i;
    for (i = 0; i < comps; i++) {
      int src = i;
      if (mcols && transpose) src = (i % rows) * cols + i / rows;
      if (is_int) {
        /* An int or a uint uniform holds the bits (see IOP_ in
         * progir.h); a bool holds 1 or 0. */
        uint32_t w = is_int == 2 ? ((const GLuint *)v)[k * comps + src]
                                 : (uint32_t)((const GLint *)v)[k * comps + src];
        if (u->type.base == B_BOOL)
          f[i] = w ? 1.0f : 0.0f;
        else
          memcpy(&f[i], &w, sizeof w);
        unit = (GLint)w;
      } else {
        GLfloat x = ((const GLfloat *)v)[k * comps + src];
        f[i] = u->type.base == B_BOOL ? (x != 0.0f ? 1.0f : 0.0f) : x;
      }
    }
    if (u->type.base == B_SAMPLER) {
      if (unit < 0 || unit >= SGL_MAX_TEXTURE_UNITS) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      for (s = 0; s < 2; s++)
        if (u->sampler[s] >= 0 && p->exe.prog[s]) p->exe.prog[s]->sampler_unit[u->sampler[s] + e] = (uint8_t)unit;
      continue;
    }
    for (s = 0; s < 2; s++) {
      int col;
      if (u->param[s] < 0 || !p->exe.prog[s]) continue;
      for (col = 0; col < cols; col++) {
        sgl_param *q = &p->exe.prog[s]->params[u->param[s] + e * cols + col];
        memcpy(q->v, f + col * rows, (size_t)rows * sizeof(GLfloat));
      }
    }
  }
}

/* glUniform1f to glUniform4f, glUniform1i to glUniform4i and their
 * vector forms: set a uniform of the current program. */
void APIENTRY sgl_Uniform1f(GLint location, GLfloat v0) { set_uniform(location, 1, 1, 0, 0, 0, &v0); }
void APIENTRY sgl_Uniform2f(GLint location, GLfloat v0, GLfloat v1) {
  GLfloat v[2];
  v[0] = v0;
  v[1] = v1;
  set_uniform(location, 1, 2, 0, 0, 0, v);
}
void APIENTRY sgl_Uniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) {
  GLfloat v[3];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  set_uniform(location, 1, 3, 0, 0, 0, v);
}
void APIENTRY sgl_Uniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) {
  GLfloat v[4];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  v[3] = v3;
  set_uniform(location, 1, 4, 0, 0, 0, v);
}
void APIENTRY sgl_Uniform1i(GLint location, GLint v0) { set_uniform(location, 1, 1, 1, 0, 0, &v0); }
void APIENTRY sgl_Uniform2i(GLint location, GLint v0, GLint v1) {
  GLint v[2];
  v[0] = v0;
  v[1] = v1;
  set_uniform(location, 1, 2, 1, 0, 0, v);
}
void APIENTRY sgl_Uniform3i(GLint location, GLint v0, GLint v1, GLint v2) {
  GLint v[3];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  set_uniform(location, 1, 3, 1, 0, 0, v);
}
void APIENTRY sgl_Uniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3) {
  GLint v[4];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  v[3] = v3;
  set_uniform(location, 1, 4, 1, 0, 0, v);
}
void APIENTRY sgl_Uniform1fv(GLint location, GLsizei count, const GLfloat *value) {
  set_uniform(location, count, 1, 0, 0, 0, value);
}
void APIENTRY sgl_Uniform2fv(GLint location, GLsizei count, const GLfloat *value) {
  set_uniform(location, count, 2, 0, 0, 0, value);
}
void APIENTRY sgl_Uniform3fv(GLint location, GLsizei count, const GLfloat *value) {
  set_uniform(location, count, 3, 0, 0, 0, value);
}
void APIENTRY sgl_Uniform4fv(GLint location, GLsizei count, const GLfloat *value) {
  set_uniform(location, count, 4, 0, 0, 0, value);
}
void APIENTRY sgl_Uniform1iv(GLint location, GLsizei count, const GLint *value) {
  set_uniform(location, count, 1, 1, 0, 0, value);
}
void APIENTRY sgl_Uniform2iv(GLint location, GLsizei count, const GLint *value) {
  set_uniform(location, count, 2, 1, 0, 0, value);
}
void APIENTRY sgl_Uniform3iv(GLint location, GLsizei count, const GLint *value) {
  set_uniform(location, count, 3, 1, 0, 0, value);
}
void APIENTRY sgl_Uniform4iv(GLint location, GLsizei count, const GLint *value) {
  set_uniform(location, count, 4, 1, 0, 0, value);
}

/* glUniform1ui to glUniform4ui and their vector forms (OpenGL 3.0): set
 * a uint uniform of the current program. */
void APIENTRY sgl_Uniform1ui(GLint location, GLuint v0) { set_uniform(location, 1, 1, 2, 0, 0, &v0); }
void APIENTRY sgl_Uniform2ui(GLint location, GLuint v0, GLuint v1) {
  GLuint v[2];
  v[0] = v0;
  v[1] = v1;
  set_uniform(location, 1, 2, 2, 0, 0, v);
}
void APIENTRY sgl_Uniform3ui(GLint location, GLuint v0, GLuint v1, GLuint v2) {
  GLuint v[3];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  set_uniform(location, 1, 3, 2, 0, 0, v);
}
void APIENTRY sgl_Uniform4ui(GLint location, GLuint v0, GLuint v1, GLuint v2, GLuint v3) {
  GLuint v[4];
  v[0] = v0;
  v[1] = v1;
  v[2] = v2;
  v[3] = v3;
  set_uniform(location, 1, 4, 2, 0, 0, v);
}
void APIENTRY sgl_Uniform1uiv(GLint location, GLsizei count, const GLuint *value) {
  set_uniform(location, count, 1, 2, 0, 0, value);
}
void APIENTRY sgl_Uniform2uiv(GLint location, GLsizei count, const GLuint *value) {
  set_uniform(location, count, 2, 2, 0, 0, value);
}
void APIENTRY sgl_Uniform3uiv(GLint location, GLsizei count, const GLuint *value) {
  set_uniform(location, count, 3, 2, 0, 0, value);
}
void APIENTRY sgl_Uniform4uiv(GLint location, GLsizei count, const GLuint *value) {
  set_uniform(location, count, 4, 2, 0, 0, value);
}

/* glUniformMatrix2fv to glUniformMatrix4fv, and glUniformMatrix2x3fv
 * to glUniformMatrix4x3fv (OpenGL 2.1, columns x rows): set a matrix
 * uniform. The values have columns, or rows with transpose. */
#define UNIFORM_MATRIX(name, cols, rows)                                                              \
  void APIENTRY sgl_UniformMatrix##name##fv(GLint location, GLsizei count, GLboolean transpose,       \
                                            const GLfloat *value) {                                   \
    set_uniform(location, count, (cols) * (rows), 0, cols, transpose, value);                         \
  }
UNIFORM_MATRIX(2, 2, 2)
UNIFORM_MATRIX(3, 3, 3)
UNIFORM_MATRIX(4, 4, 4)
UNIFORM_MATRIX(2x3, 2, 3)
UNIFORM_MATRIX(3x2, 3, 2)
UNIFORM_MATRIX(2x4, 2, 4)
UNIFORM_MATRIX(4x2, 4, 2)
UNIFORM_MATRIX(3x4, 3, 4)
UNIFORM_MATRIX(4x3, 4, 3)
#undef UNIFORM_MATRIX

/* Gives the linked program with name for a query, or records an error
 * and gives NULL. */
static obj *linked_program(sgl_context *c, GLuint program) {
  obj *p = lookup(c, program, 1);
  if (p && !p->linked) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return p;
}

/* glGetUniformLocation: gives the location of a uniform: its name, or
 * an element of an array as "name[i]". Gives -1 for a name that is not
 * an active uniform. */
GLint APIENTRY sgl_GetUniformLocation(GLuint program, const GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  int i;
  if (!c || !(p = linked_program(c, program))) return -1;
  if (!name || strncmp(name, "gl_", 3) == 0) return -1;
  for (i = 0; i < p->exe.nuniforms; i++) {
    const glsl_uniform *u = &p->exe.uniforms[i];
    size_t n = strlen(u->name);
    if (strcmp(u->name, name) == 0) return u->location;
    if (strncmp(u->name, name, n) == 0 && name[n] == '[') {
      /* An element: digits, then ']' at the end. */
      const char *d = name + n + 1;
      long e = 0;
      if (*d < '0' || *d > '9') continue;
      while (*d >= '0' && *d <= '9' && e < 100000) e = e * 10 + (*d++ - '0');
      if (d[0] == ']' && d[1] == 0 && e < u->size) return u->location + (GLint)e;
    }
  }
  return -1;
}

/* glGetActiveUniform: gives the name, the size and the type of active
 * uniform index. */
void APIENTRY sgl_GetActiveUniform(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size,
                                   GLenum *type, GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  const glsl_uniform *u;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (!p->has_exe || index >= (GLuint)p->exe.nuniforms || bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  u = &p->exe.uniforms[index];
  copy_out(u->name, bufSize, length, name);
  if (size) *size = u->size;
  if (type) *type = glsl_type_enum(&u->type);
}

/* Reads the value of a uniform of a program into d as numbers; gives
 * the number of values, or 0 after an error. A double holds each int
 * and uint exactly. */
static int get_uniform(GLuint program, GLint location, double *d) {
  sgl_context *c = outside();
  obj *p;
  const glsl_uniform *u;
  int e, s, col, i, n = 0;
  if (!c || !(p = linked_program(c, program))) return 0;
  if (!(u = at_location(p, location, &e))) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  for (s = 0; s < 2; s++) {
    if (u->type.base == B_SAMPLER) {
      if (u->sampler[s] < 0 || !p->exe.prog[s]) continue;
      d[0] = p->exe.prog[s]->sampler_unit[u->sampler[s] + e];
      return 1;
    }
    if (u->param[s] < 0 || !p->exe.prog[s]) continue;
    for (col = 0; col < u->type.cols; col++) {
      const sgl_param *q = &p->exe.prog[s]->params[u->param[s] + e * u->type.cols + col];
      for (i = 0; i < u->type.rows; i++, n++) {
        uint32_t w;
        memcpy(&w, &q->v[i], sizeof w);
        d[n] = u->type.base == B_INT ? (double)(int32_t)w : u->type.base == B_UINT ? (double)w : (double)q->v[i];
      }
    }
    return n;
  }
  return 0;
}

/* Gives the number x as a GLint, clamped. */
static GLint to_glint(double x) { return x <= -2147483648.0 ? INT32_MIN : x >= 2147483647.0 ? INT32_MAX : (GLint)x; }

/* Reads a uniform as get_uniform does; gives the number of values, or
 * 0 after an error or when they do not fit in limit bytes of each bytes
 * each (glGetnUniform*; a limit of -1 for no limit). */
static int get_uniform_n(GLuint program, GLint location, long limit, size_t each, double *d) {
  int n = get_uniform(program, location, d);
  if (n && limit >= 0 && (long)((size_t)n * each) > limit) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  return n;
}

/* Gives the value of a uniform as floats, in at most limit bytes (see
 * get_uniform_n). */
static void uniform_fv(GLuint program, GLint location, long limit, GLfloat *params) {
  double d[16];
  int n = get_uniform_n(program, location, limit, sizeof(GLfloat), d), i;
  for (i = 0; i < n; i++) params[i] = (GLfloat)d[i];
}

/* Gives the value of a uniform as integers, in at most limit bytes (see
 * get_uniform_n). */
static void uniform_iv(GLuint program, GLint location, long limit, GLint *params) {
  double d[16];
  int n = get_uniform_n(program, location, limit, sizeof(GLint), d), i;
  for (i = 0; i < n; i++) params[i] = to_glint(d[i]);
}

/* glGetUniformfv: gives the value of a uniform. */
void APIENTRY sgl_GetUniformfv(GLuint program, GLint location, GLfloat *params) {
  uniform_fv(program, location, -1, params);
}

/* glGetUniformiv: gives the value of a uniform as integers. */
void APIENTRY sgl_GetUniformiv(GLuint program, GLint location, GLint *params) {
  uniform_iv(program, location, -1, params);
}

/* glGetUniformuiv (OpenGL 3.0): gives the value of a uniform as
 * unsigned integers. */
void APIENTRY sgl_GetUniformuiv(GLuint program, GLint location, GLuint *params) {
  double d[16];
  int n = get_uniform(program, location, d), i;
  for (i = 0; i < n; i++) params[i] = d[i] <= 0.0 ? 0u : d[i] >= 4294967295.0 ? 0xFFFFFFFFu : (GLuint)d[i];
}

/* glGetnUniformfv (OpenGL SC 2.0, GL_KHR_robustness): gives the value
 * of a uniform, when it fits in bufSize bytes. */
void APIENTRY sgl_GetnUniformfv(GLuint program, GLint location, GLsizei bufSize, GLfloat *params) {
  uniform_fv(program, location, bufSize > 0 ? bufSize : 0, params);
}

/* glGetnUniformiv (OpenGL SC 2.0, GL_KHR_robustness): gives the value
 * of a uniform as integers, when it fits in bufSize bytes. */
void APIENTRY sgl_GetnUniformiv(GLuint program, GLint location, GLsizei bufSize, GLint *params) {
  uniform_iv(program, location, bufSize > 0 ? bufSize : 0, params);
}

/* ---- Attributes ---- */

/* glGetActiveAttrib: gives the name, the size and the type of active
 * attribute index. */
void APIENTRY sgl_GetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size,
                                  GLenum *type, GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  const glsl_attrib *a;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (!p->has_exe || index >= (GLuint)p->exe.nattribs || bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  a = &p->exe.attribs[index];
  copy_out(a->name, bufSize, length, name);
  if (size) *size = 1;
  if (type) *type = glsl_type_enum(&a->type);
}

/* glGetAttribLocation: gives the location of an active attribute, or
 * -1. */
GLint APIENTRY sgl_GetAttribLocation(GLuint program, const GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  int i;
  if (!c || !(p = linked_program(c, program))) return -1;
  if (!name) return -1;
  for (i = 0; i < p->exe.nattribs; i++)
    if (strcmp(p->exe.attribs[i].name, name) == 0) return p->exe.attribs[i].location;
  return -1;
}

/* ---- The pipeline ---- */

/* Gives the program of stage t (0 vertex, 1 fragment) of the current
 * GLSL program of c, or NULL when it has no shader of that stage. */
sgl_program *sgl_glsl_stage(sgl_context *c, int t) {
  obj *p = c->glsl_program;
  if (!p || !p->has_exe || c->index_mode) return NULL;
  return p->exe.prog[t];
}

/* Gives a value of the GLSL state for glGet: the limits, the current
 * program and the hint. Gives the number of values, or 0 for another
 * pname. */
int sgl_glsl_get(sgl_context *c, GLenum pname, GLfloat *v) {
  switch (pname) {
    case GL_CURRENT_PROGRAM: v[0] = c->glsl_program ? (GLfloat)c->glsl_program->name : 0.0f; return 1;
    case GL_MAX_VERTEX_UNIFORM_COMPONENTS: case GL_MAX_FRAGMENT_UNIFORM_COMPONENTS:
      v[0] = SGL_MAX_GLSL_UNIFORMS * 4;
      return 1;
    case GL_MAX_VARYING_FLOATS: v[0] = SGL_MAX_VARYINGS * 4; return 1;
    /* GLSL 1.30: the limits of the offsets of textureOffset. */
    case GL_MIN_PROGRAM_TEXEL_OFFSET: v[0] = -8.0f; return 1;
    case GL_MAX_PROGRAM_TEXEL_OFFSET: v[0] = 7.0f; return 1;
    case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: v[0] = SGL_MAX_TEXTURE_UNITS; return 1;
    case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: v[0] = SGL_MAX_TEXTURE_UNITS; return 1;
    case GL_FRAGMENT_SHADER_DERIVATIVE_HINT: v[0] = (GLfloat)c->a.hint_derivative; return 1;
    /* OpenGL ES 2.0 (GL_ARB_ES2_compatibility). */
    case GL_MAX_VERTEX_UNIFORM_VECTORS: case GL_MAX_FRAGMENT_UNIFORM_VECTORS: v[0] = SGL_MAX_GLSL_UNIFORMS; return 1;
    case GL_MAX_VARYING_VECTORS: v[0] = SGL_MAX_VARYINGS; return 1;
    case GL_SHADER_COMPILER: v[0] = 1.0f; return 1;
    case GL_NUM_SHADER_BINARY_FORMATS: v[0] = 0.0f; return 1;
    case GL_NUM_PROGRAM_BINARY_FORMATS: v[0] = 1.0f; return 1;
    case GL_PROGRAM_BINARY_FORMATS: v[0] = SGL_PROGRAM_BINARY_FORMAT; return 1;
    default: return 0;
  }
}

/* ---- Transform feedback (OpenGL 3.0) ---- */

/* glTransformFeedbackVaryings: sets the varyings that transform
 * feedback captures, and the buffer mode, for the next link of a
 * program. */
void APIENTRY sgl_TransformFeedbackVaryings(GLuint program, GLsizei count, const GLchar *const *varyings,
                                            GLenum bufferMode) {
  sgl_context *c = outside();
  obj *p;
  glsl_xfb_request r;
  int i;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (bufferMode != GL_INTERLEAVED_ATTRIBS && bufferMode != GL_SEPARATE_ATTRIBS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (count < 0 || (bufferMode == GL_SEPARATE_ATTRIBS && count > SGL_MAX_XFB_BUFFERS)) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  memset(&r, 0, sizeof r);
  r.separate = bufferMode == GL_SEPARATE_ATTRIBS;
  r.names = count ? (char **)calloc((size_t)count, sizeof *r.names) : NULL;
  if (count && !r.names) {
    sgl_error(GL_OUT_OF_MEMORY);
    return;
  }
  for (i = 0; i < count; i++) {
    if (!(r.names[r.n] = dup_string(varyings[i]))) {
      free_names(&r);
      sgl_error(GL_OUT_OF_MEMORY);
      return;
    }
    r.n++;
  }
  free_names(&p->xfb);
  p->xfb = r;
}

/* glGetTransformFeedbackVarying: gives the name, the size and the type
 * of captured varying index of the last link of a program. */
void APIENTRY sgl_GetTransformFeedbackVarying(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length,
                                              GLsizei *size, GLenum *type, GLchar *name) {
  sgl_context *c = outside();
  obj *p;
  const sgl_xfb_varying *x;
  if (!c || !(p = lookup(c, program, 1))) return;
  if (!p->has_exe || index >= (GLuint)p->exe.nxfb || bufSize < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  x = &p->exe.xfb[index];
  copy_out(x->name, bufSize, length, name);
  if (size) *size = x->size;
  if (type) *type = x->type;
}

/* Gives the transform feedback varyings of the current program in *v,
 * and 1 in *separate for GL_SEPARATE_ATTRIBS. Gives their number: 0
 * when no program is current or the program has no vertex shader. */
int sgl_glsl_xfb(sgl_context *c, const sgl_xfb_varying **v, int *separate) {
  obj *p = c->glsl_program;
  if (!p || !p->has_exe || !p->exe.prog[0]) return 0;
  *v = p->exe.xfb;
  *separate = p->exe.xfb_separate;
  return p->exe.nxfb;
}
