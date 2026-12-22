/* glslgen.c - the linker of the GLSL 1.10 compiler of the software
 * OpenGL (see glsl.h).
 *
 * The linker changes the syntax trees of the shaders of each stage
 * into one program for the interpreter of program.c (progir.h):
 *
 * - All the functions are put in line: GLSL has no recursion.
 * - if, loops, break, continue and return become jumps (OP_JMP and
 *   OP_JZ). && and || become jumps too.
 * - A variable has one or more temporary registers: one for a scalar
 *   or a vector, one for each column of a matrix, and the sum of the
 *   members for a structure or the elements for an array.
 * - The uniforms are parameters (P_UNIFORM); the built-in uniforms are
 *   parameters of the OpenGL state (P_STATE).
 * - The outputs (gl_Position, the varyings, gl_FragColor) are
 *   temporary registers until the end of the program, which copies
 *   them to the output registers.
 * - An index that is not a constant uses the address register: an
 *   element that is read is copied to a temporary register first.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glsl.h"

/* An operand file of the linker only: a sampler. index is its first
 * sampler slot. */
#define RF_SAMPLER 15

/* The first input register of the user attributes before the linker
 * gives them their locations: attribute i, column c is ATTR_BASE + 4 i
 * + c. */
#define ATTR_BASE 64

/* A value or a place of the code: the registers of a value of type. */
typedef struct opnd {
  int file, index;            /* the first register */
  unsigned char swz[4];       /* a scalar or a vector: its components */
  glsl_type type;
  /* An index that is not a constant: the register is index plus the x
   * of temporary dyn; base and size are the registers of the array. */
  int dyn, base, size;
  /* A component of a vector with an index that is not a constant: the
   * index is the x of temporary cdyn, and swz has the vn components of
   * the vector. */
  int cdyn, vn;
} opnd;

/* A global variable of a stage, found by its name. */
typedef struct gvar {
  const char *name;
  glsl_type type;
  int qual, builtin;
  opnd o;                     /* its registers */
  struct gvar *next;
} gvar;

/* An output: a temporary that the end of the program copies to output
 * registers. */
typedef struct output {
  int temp, out, regs;
  int mask;                   /* the components of each output register */
  int from;                   /* a scalar: the component that it goes to */
  struct output *next;
} output;

/* A uniform of the program, in the two stages. */
typedef struct ustore {
  const char *name;
  glsl_type type;
  int param[2], sampler[2];
  struct ustore *next;
} ustore;

/* An attribute of the vertex shader. */
typedef struct astore {
  const char *name;
  glsl_type type;
  int id, location;
  struct astore *next;
} astore;

/* A varying: its slot (SGL_VP_OUT_VAR0 + slot in the vertex program,
 * SGL_FP_IN_VAR0 + slot in the fragment program). */
typedef struct vstore {
  const char *name;
  glsl_type type;
  int slot;
  int interp;                 /* INTERP_ (GLSL 1.30) */
  struct vstore *next;
} vstore;

/* GLSL 1.30: an "out" variable of the fragment shader and its first
 * draw buffer. */
typedef struct fstore {
  const char *name;
  glsl_type type;
  int location;
  struct fstore *next;
} fstore;

/* A list of jumps that go to one place, when it is known. */
typedef struct patch {
  int at;
  struct patch *next;
} patch;

/* A loop: the jumps of break and continue. A switch (GLSL 1.30) is a
 * loop for break only. */
typedef struct loop {
  patch *breaks, *conts;
  int is_switch;
  struct loop *outer;
} loop;

/* A function that is put in line: the place of its value and the jumps
 * of return. */
typedef struct frame {
  opnd result;
  int has_result;
  patch *returns;
  struct frame *outer;
} frame;

/* The state of the linker. */
typedef struct linker {
  glsl_arena arena;           /* the memory of the link */
  sgl_strbuf *log;
  int errors;
  ustore *uniforms;
  astore *attribs;
  int nattribs;
  vstore *varyings;
  int nslots;
  fstore *fragouts;
  int builtin_out;            /* the fragment shader writes gl_FragColor or gl_FragData */
} linker;

/* The state of the code of one stage. */
typedef struct gen {
  linker *L;
  int stage;
  glsl_unit **units;
  int nunits;
  inst *code, *pro;           /* the code and the prologue */
  int ncode, capcode, npro, cappro;
  sgl_param *params;
  int nparams, capparams;
  int uniform_regs;
  int top, maxtemps;
  int samplers;
  unsigned char sampler_target[SGL_MAX_SAMPLERS];
  gvar *globals;
  output *outputs;
  loop *loop;
  frame *frame;
  int pass;                   /* marks the symbols of this stage */
  int label;                  /* the last instruction that a jump goes to */
} gen;

/* Writes a link error. */
static void link_error(linker *L, const char *fmt, ...) {
  char buf[300];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (L->errors < 50) glsl_log(L->log, "ERROR", 0, "%s", buf);
  L->errors++;
}

/* Gives memory from the arena of the link. */
static void *lalloc(linker *L, size_t n) { return glsl_alloc(&L->arena, n); }

/* ---- Registers and instructions ---- */

/* Gives n new temporary registers. */
static int temp(gen *g, int n) {
  int r = g->top;
  g->top += n > 0 ? n : 1;
  if (g->top > g->maxtemps) {
    g->maxtemps = g->top;
    if (g->maxtemps > SGL_MAX_RUN_TEMPS && g->maxtemps - (n > 0 ? n : 1) <= SGL_MAX_RUN_TEMPS)
      link_error(g->L, "the %s shader needs more than %d temporary registers",
                 g->stage ? "fragment" : "vertex", SGL_MAX_RUN_TEMPS);
  }
  return r;
}

/* Makes an operand of the registers at file and index for type t, with
 * the components in order. */
static opnd mk_opnd(int file, int index, glsl_type t) {
  opnd o;
  memset(&o, 0, sizeof o);
  o.file = file;
  o.index = index;
  o.type = t;
  o.swz[0] = 0;
  o.swz[1] = 1;
  o.swz[2] = 2;
  o.swz[3] = 3;
  o.dyn = o.cdyn = -1;
  return o;
}

/* Gives the number of components of a value of type t in one register. */
static int comps(const glsl_type *t) { return t->rows ? t->rows : 1; }

/* Gives a new temporary value of type t. */
static opnd new_temp(gen *g, glsl_type t) { return mk_opnd(RF_TEMP, temp(g, glsl_regs(&t)), t); }

/* Makes a type of base with rows and cols. */
static glsl_type ty(int base, int rows, int cols) {
  glsl_type t;
  memset(&t, 0, sizeof t);
  t.base = (unsigned char)base;
  t.rows = (unsigned char)rows;
  t.cols = (unsigned char)cols;
  return t;
}

/* Adds an instruction to the code (or the prologue). Gives its place. */
static int push(gen *g, const inst *x, int prologue) {
  inst **code = prologue ? &g->pro : &g->code;
  int *n = prologue ? &g->npro : &g->ncode, *cap = prologue ? &g->cappro : &g->capcode;
  if (*n == *cap) {
    int nc = *cap ? *cap * 2 : 64;
    inst *p = (inst *)realloc(*code, (size_t)nc * sizeof *p);
    if (!p) {
      link_error(g->L, "out of memory");
      return *n - 1 < 0 ? 0 : *n - 1;
    }
    *code = p;
    *cap = nc;
  }
  (*code)[*n] = *x;
  return (*n)++;
}

/* A source operand of register reg of o, with the components of o for
 * n components (the last one again after them). */
static src_op src_n(const opnd *o, int reg, int n) {
  src_op s;
  int i, rows = o->type.rows ? o->type.rows : 1;
  memset(&s, 0, sizeof s);
  s.file = (uint8_t)o->file;
  s.index = (int16_t)(o->index + reg);
  if (o->type.cols > 1 || o->type.base == B_STRUCT || o->type.array) rows = 4; /* a whole register */
  for (i = 0; i < 4; i++) {
    int k = i < n ? i : n - 1;
    s.swz[i] = o->swz[rows == 1 ? 0 : (k < rows ? k : rows - 1)];
  }
  return s;
}

/* A source operand of the value o (a scalar or a vector) for n
 * components. */
static src_op sv(const opnd *o, int n) { return src_n(o, 0, n); }

/* A source operand of component i of o, in all the components. */
static src_op sc(const opnd *o, int i) {
  src_op s = sv(o, 4);
  s.swz[0] = s.swz[1] = s.swz[2] = s.swz[3] = o->swz[o->type.rows > 1 ? i : 0];
  return s;
}

/* A source operand of register reg of o, all its components in order. */
static src_op sreg(const opnd *o, int reg) {
  src_op s;
  memset(&s, 0, sizeof s);
  s.file = (uint8_t)o->file;
  s.index = (int16_t)(o->index + reg);
  s.swz[0] = 0;
  s.swz[1] = 1;
  s.swz[2] = 2;
  s.swz[3] = 3;
  return s;
}

/* A source operand that gives the constant v (0 or 1) in all the
 * components. */
static src_op sk(int one) {
  src_op s;
  memset(&s, 0, sizeof s);
  s.file = RF_TEMP;
  s.swz[0] = s.swz[1] = s.swz[2] = s.swz[3] = (uint8_t)(one ? SWZ_ONE : SWZ_ZERO);
  return s;
}

/* A destination operand. */
static dst_op dst(int file, int index, int mask) {
  dst_op d;
  memset(&d, 0, sizeof d);
  d.file = (uint8_t)file;
  d.index = (int16_t)index;
  d.mask = (uint8_t)mask;
  return d;
}

/* The write mask of the first n components. */
static int mask_n(int n) { return (1 << n) - 1; }

/* Adds an instruction with up to three sources. */
static void emit(gen *g, int op, dst_op d, src_op a, src_op b, src_op c) {
  inst x;
  memset(&x, 0, sizeof x);
  x.op = (uint8_t)op;
  x.d = d;
  x.s[0] = a;
  x.s[1] = b;
  x.s[2] = c;
  push(g, &x, 0);
}

/* Adds an instruction with one or two sources. */
static void emit1(gen *g, int op, dst_op d, src_op a) { emit(g, op, d, a, sk(0), sk(0)); }
static void emit2(gen *g, int op, dst_op d, src_op a, src_op b) { emit(g, op, d, a, b, sk(0)); }

/* Adds instruction op with the unit unit and the sources a and b. */
static void emit_unit(gen *g, int op, int unit, dst_op d, src_op a, src_op b) {
  inst x;
  memset(&x, 0, sizeof x);
  x.op = (uint8_t)op;
  x.unit = (uint8_t)unit;
  x.d = d;
  x.s[0] = a;
  x.s[1] = b;
  x.s[2] = sk(0);
  push(g, &x, 0);
}

/* Adds a function instruction (OP_FN1 or OP_FN2) with function fn. */
static void emit_fn(gen *g, int fn, dst_op d, src_op a, src_op b, int two) {
  emit_unit(g, two ? OP_FN2 : OP_FN1, fn, d, a, b);
}

/* Adds an integer instruction (OP_IOP1 or OP_IOP2) with function iop. */
static void emit_iop(gen *g, int iop, dst_op d, src_op a, src_op b) {
  emit_unit(g, iop < IOP_ADD ? OP_IOP1 : OP_IOP2, iop, d, a, b);
}

/* Tells if base is int or uint: its registers hold 32 bits, not a
 * float value (see IOP_ in progir.h). */
static int is_int_base(int base) { return base == B_INT || base == B_UINT; }

/* Changes the bools (1 or 0) of register reg with mask into int masks
 * of all bits (-1 or 0), in place. */
static void int_mask(gen *g, int reg, int mask) {
  src_op s;
  memset(&s, 0, sizeof s);
  s.file = RF_TEMP;
  s.index = (int16_t)reg;
  s.swz[0] = 0;
  s.swz[1] = 1;
  s.swz[2] = 2;
  s.swz[3] = 3;
  emit_iop(g, IOP_F2I, dst(RF_TEMP, reg, mask), s, sk(0));
  emit_iop(g, IOP_NEG, dst(RF_TEMP, reg, mask), s, sk(0));
}

/* Adds a jump (OP_JMP, or OP_JZ on the x of cond). Gives its place, for
 * patch_to. */
static int emit_jump(gen *g, int op, const opnd *cond) {
  inst x;
  memset(&x, 0, sizeof x);
  x.op = (uint8_t)op;
  x.s[0] = cond ? sc(cond, 0) : sk(0);
  x.s[1] = x.s[2] = sk(0);
  return push(g, &x, 0);
}

/* Sets the target of the jump at to here. */
static void patch_here(gen *g, int at) {
  if (at < g->ncode) g->code[at].d.index = (int16_t)g->ncode;
  g->label = g->ncode;
}

/* Adds a jump to a patch list. */
static void add_patch(gen *g, patch **list, int at) {
  patch *p = (patch *)lalloc(g->L, sizeof *p);
  if (!p) return;
  p->at = at;
  p->next = *list;
  *list = p;
}

/* Sets the targets of the jumps of list to instruction to. */
static void patch_list(gen *g, patch *list, int to) {
  if (list && to > g->label) g->label = to;
  for (; list; list = list->next)
    if (list->at < g->ncode) g->code[list->at].d.index = (int16_t)to;
}

/* ---- Parameters ---- */

/* Adds a parameter. Gives its index. */
static int add_param(gen *g, const sgl_param *p) {
  if (g->nparams == g->capparams) {
    int nc = g->capparams ? g->capparams * 2 : 32;
    sgl_param *q = (sgl_param *)realloc(g->params, (size_t)nc * sizeof *q);
    if (!q) {
      link_error(g->L, "out of memory");
      return 0;
    }
    g->params = q;
    g->capparams = nc;
  }
  g->params[g->nparams] = *p;
  return g->nparams++;
}

/* Gives a constant parameter with value v; a constant that is there
 * already is used again. */
static int const_param(gen *g, const GLfloat v[4]) {
  sgl_param p;
  int i;
  for (i = 0; i < g->nparams; i++)
    if (g->params[i].kind == P_CONST && memcmp(g->params[i].v, v, 16) == 0) return i;
  memset(&p, 0, sizeof p);
  p.kind = P_CONST;
  memcpy(p.v, v, 16);
  return add_param(g, &p);
}

/* Gives a source operand of the constant vector (x, y, z, w). */
static src_op skv(gen *g, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
  GLfloat v[4];
  opnd o;
  v[0] = x;
  v[1] = y;
  v[2] = z;
  v[3] = w;
  o = mk_opnd(RF_PARAM, const_param(g, v), ty(B_FLOAT, 4, 1));
  return sv(&o, 4);
}

/* Gives a source operand of the constant s in all the components. */
static src_op sks(gen *g, GLfloat s) { return skv(g, s, s, s, s); }

/* Gives a source operand of the int constant s in all the components. */
static src_op ski(gen *g, int32_t s) {
  GLfloat v[4];
  opnd o;
  int i;
  for (i = 0; i < 4; i++) memcpy(&v[i], &s, sizeof s);
  o = mk_opnd(RF_PARAM, const_param(g, v), ty(B_INT, 4, 1));
  return sv(&o, 4);
}

/* Gives the operand of a constant node. */
static opnd const_opnd(gen *g, const glsl_node *n) {
  const glsl_type *t = &n->type;
  int c, base = -1;
  for (c = 0; c < t->cols; c++) {
    GLfloat v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int k;
    sgl_param p;
    /* A copy of the bits: an int keeps its value. */
    memcpy(v, n->value + c * t->rows, (size_t)t->rows * sizeof(GLfloat));
    if (t->cols == 1) {
      base = const_param(g, v);
      break;
    }
    /* A matrix: its columns are in order. */
    memset(&p, 0, sizeof p);
    p.kind = P_CONST;
    memcpy(p.v, v, 16);
    k = add_param(g, &p);
    if (c == 0) base = k;
  }
  return mk_opnd(RF_PARAM, base, *t);
}

/* ---- The state of OpenGL ---- */

/* Fills the parameter of register reg of element e of built-in uniform
 * bv. */
static void state_param(int bv, int e, int reg, sgl_param *p) {
  static const int light_parts[7] = {L_AMBIENT, L_DIFFUSE, L_SPECULAR, L_POSITION, L_HALF, L_SPOT, L_ATTEN};
  static const int material_parts[5] = {L_EMISSION, L_AMBIENT, L_DIFFUSE, L_SPECULAR, L_SHININESS};
  static const int product_parts[3] = {L_AMBIENT, L_DIFFUSE, L_SPECULAR};
  memset(p, 0, sizeof *p);
  p->kind = P_STATE;
  if (bv >= BV_MODELVIEW && bv < BV_NORMALMATRIX) {
    /* Column reg of a matrix: GLSL matrices have columns, the
     * parameters of the state have rows. */
    static const int mods[4] = {MOD_TRANSPOSE, MOD_INVTRANS, MOD_NONE, MOD_INVERSE};
    static const int mats[4] = {M_MODELVIEW, M_PROJECTION, M_MVP, M_TEXTURE};
    p->state = S_MATRIX;
    p->a = (int16_t)mats[(bv - BV_MODELVIEW) % 4];
    p->b = (int16_t)e;
    p->k = (int16_t)mods[(bv - BV_MODELVIEW) / 4];
    p->row = (int16_t)reg;
    return;
  }
  switch (bv) {
    case BV_NORMALMATRIX:
      p->state = S_MATRIX;
      p->a = M_MODELVIEW;
      p->k = MOD_INVERSE;
      p->row = (int16_t)reg;
      break;
    case BV_NORMALSCALE: p->state = S_NORMAL_SCALE; break;
    case BV_DEPTHRANGE: p->state = S_DEPTH_RANGE; break;
    case BV_CLIPPLANE: p->state = S_CLIP; p->a = (int16_t)e; break;
    case BV_POINT: p->state = reg ? S_POINT_ATTEN : S_POINT_SIZE; break;
    case BV_FRONTMATERIAL: case BV_BACKMATERIAL:
      p->state = S_MATERIAL;
      p->b = bv == BV_BACKMATERIAL;
      p->k = (int16_t)material_parts[reg < 5 ? reg : 4];
      break;
    case BV_LIGHTSOURCE:
      p->a = (int16_t)e;
      if (reg == 7) {
        p->state = S_LIGHT_CUTOFF;
      } else {
        p->state = S_LIGHT;
        p->k = (int16_t)light_parts[reg];
      }
      break;
    case BV_LIGHTMODEL: p->state = S_LIGHTMODEL_AMBIENT; break;
    case BV_FRONTLIGHTMODELPRODUCT: case BV_BACKLIGHTMODELPRODUCT:
      p->state = S_SCENECOLOR;
      p->b = bv == BV_BACKLIGHTMODELPRODUCT;
      break;
    case BV_FRONTLIGHTPRODUCT: case BV_BACKLIGHTPRODUCT:
      p->state = S_LIGHTPROD;
      p->a = (int16_t)e;
      p->b = bv == BV_BACKLIGHTPRODUCT;
      p->k = (int16_t)product_parts[reg < 3 ? reg : 2];
      break;
    case BV_TEXTUREENVCOLOR: p->state = S_TEXENV; p->a = (int16_t)e; break;
    case BV_EYEPLANES: case BV_EYEPLANET: case BV_EYEPLANER: case BV_EYEPLANEQ:
      p->state = S_TEXGEN;
      p->a = (int16_t)e;
      p->k = (int16_t)(bv - BV_EYEPLANES);
      break;
    case BV_OBJECTPLANES: case BV_OBJECTPLANET: case BV_OBJECTPLANER: case BV_OBJECTPLANEQ:
      p->state = S_TEXGEN;
      p->a = (int16_t)e;
      p->b = 1;
      p->k = (int16_t)(bv - BV_OBJECTPLANES);
      break;
    default: /* BV_FOG */ p->state = reg ? S_FOG_PARAMS : S_FOG_COLOR; break;
  }
}

/* ---- Global variables ---- */

/* Adds an output: temporary t goes to the output registers from out. */
static void add_output(gen *g, int t, int out, int regs, int mask, int from) {
  output *o = (output *)lalloc(g->L, sizeof *o);
  if (!o) return;
  o->temp = t;
  o->out = out;
  o->regs = regs;
  o->mask = mask;
  o->from = from;
  o->next = g->outputs;
  g->outputs = o;
}

/* Gives the registers of a built-in variable of the stage. */
static opnd builtin_storage(gen *g, const glsl_symbol *s) {
  const glsl_type *t = &s->type;
  int regs = glsl_regs(t), units = SGL_MAX_TEXTURE_UNITS, i, e, r;
  int out = -1, mask = 0xF, from = -1, in = -1;
  opnd o;
  switch (s->builtin) {
    /* The outputs of the vertex shader. */
    case BV_POSITION: out = SGL_VP_OUT_HPOS; break;
    case BV_POINTSIZE: out = SGL_VP_OUT_PSIZ; mask = 1; from = 0; break;
    case BV_CLIPVERTEX: out = SGL_VP_OUT_CLIPV; break;
    case BV_CLIPDISTANCE:
      /* GLSL 1.30: each element (a temporary with the value in x) goes
       * to one component of the two output registers. */
      o = new_temp(g, *t);
      for (e = 0; e < t->array; e++) add_output(g, o.index + e, SGL_VP_OUT_CLIPD + e / 4, 1, 1 << (e % 4), 0);
      return o;
    case BV_FRONTCOLOR: out = SGL_VP_OUT_COL0; break;
    case BV_BACKCOLOR: out = SGL_VP_OUT_BFC0; break;
    case BV_FRONTSECONDARYCOLOR: out = SGL_VP_OUT_COL1; break;
    case BV_BACKSECONDARYCOLOR: out = SGL_VP_OUT_BFC1; break;
    case BV_FOGFRAGCOORD:
      if (g->stage == 0) {
        out = SGL_VP_OUT_FOGC;
        mask = 1;
        from = 0;
      } else {
        in = SGL_FP_IN_FOGC;
      }
      break;
    case BV_TEXCOORD:
      if (g->stage == 0)
        out = SGL_VP_OUT_TEX0;
      else
        in = SGL_FP_IN_TEX0;
      break;
    /* The outputs of the fragment shader. */
    case BV_FRAGCOLOR: case BV_FRAGDATA:
      out = SGL_FP_OUT_COLOR;
      g->L->builtin_out = 1;
      break;
    case BV_FRAGDEPTH: {
      /* The depth of the fragment, until the shader changes it. */
      inst x;
      opnd wpos = mk_opnd(RF_INPUT, SGL_FP_IN_WPOS, ty(B_FLOAT, 4, 1));
      int tr = temp(g, 1);
      memset(&x, 0, sizeof x);
      x.op = OP_MOV;
      x.d = dst(RF_TEMP, tr, 0xF);
      x.s[0] = sc(&wpos, 2);
      push(g, &x, 1);
      add_output(g, tr, SGL_FP_OUT_DEPTH, 1, 4, 0);
      return mk_opnd(RF_TEMP, tr, *t);
    }
    /* The attributes. */
    case BV_VERTEX: in = SGL_VP_IN_POS; break;
    case BV_NORMAL: in = SGL_VP_IN_NORMAL; break;
    case BV_COLOR_IN: in = SGL_VP_IN_COLOR0; break;
    case BV_SECONDARYCOLOR_IN: in = SGL_VP_IN_COLOR1; break;
    case BV_FOGCOORD: in = SGL_VP_IN_FOG; break;
    /* The inputs of the fragment shader. */
    case BV_FRAGCOORD: in = SGL_FP_IN_WPOS; break;
    case BV_FRONTFACING: in = SGL_FP_IN_FACE; break;
    case BV_COLOR: in = SGL_FP_IN_COL0; break;
    case BV_SECONDARYCOLOR: in = SGL_FP_IN_COL1; break;
    case BV_POINTCOORD: in = SGL_FP_IN_PNTC; break;
    case BV_VERTEXID: in = SGL_VP_IN_VERTEXID; break;
    default:
      if (s->builtin >= BV_MULTITEXCOORD0 && s->builtin < BV_MULTITEXCOORD0 + 8) {
        in = SGL_VP_IN_TEX0 + (s->builtin - BV_MULTITEXCOORD0);
        break;
      }
      /* A uniform of the OpenGL state: all its elements. */
      {
        int n = t->array ? t->array : 1, er = glsl_elem_regs(t), first = -1;
        for (e = 0; e < n; e++)
          for (r = 0; r < er; r++) {
            sgl_param p;
            int k;
            state_param(s->builtin, e, r, &p);
            k = add_param(g, &p);
            if (first < 0) first = k;
          }
        return mk_opnd(RF_PARAM, first, *t);
      }
  }
  if (in >= 0) return mk_opnd(RF_INPUT, in, *t);
  o = new_temp(g, *t);
  if (s->builtin == BV_TEXCOORD) regs = units;
  for (i = 0; i < regs; i++)
    if (i == 0 || from < 0) add_output(g, o.index + i, out + i, 1, mask, from);
  return o;
}

/* Gives the uniform of the program with name, or adds it. */
static ustore *find_uniform(gen *g, const glsl_symbol *s) {
  ustore *u;
  for (u = g->L->uniforms; u; u = u->next)
    if (strcmp(u->name, s->name) == 0) {
      if (!glsl_same_type(&u->type, &s->type)) link_error(g->L, "uniform '%s' has two types", s->name);
      return u;
    }
  u = (ustore *)lalloc(g->L, sizeof *u);
  if (!u) return NULL;
  u->name = s->name;
  u->type = s->type;
  u->param[0] = u->param[1] = u->sampler[0] = u->sampler[1] = -1;
  u->next = g->L->uniforms;
  g->L->uniforms = u;
  return u;
}

/* Gives the registers of a user uniform. */
static opnd uniform_storage(gen *g, const glsl_symbol *s) {
  ustore *u = find_uniform(g, s);
  int n = glsl_regs(&s->type), i, first = g->nparams;
  if (s->type.base == B_SAMPLER) {
    int k = s->type.array ? s->type.array : 1;
    if (g->samplers + k > SGL_MAX_SAMPLERS) {
      link_error(g->L, "too many samplers");
      return mk_opnd(RF_SAMPLER, 0, s->type);
    }
    for (i = 0; i < k; i++) g->sampler_target[g->samplers + i] = s->type.sampler;
    if (u) u->sampler[g->stage] = g->samplers;
    g->samplers += k;
    return mk_opnd(RF_SAMPLER, g->samplers - k, s->type);
  }
  for (i = 0; i < n; i++) {
    sgl_param p;
    memset(&p, 0, sizeof p);
    p.kind = P_UNIFORM;
    if (s->init) {
      /* GLSL 1.20: the initializer. A matrix has a column in each
       * register. */
      int rows = s->type.rows;
      memcpy(p.v, s->init + i * rows, (size_t)rows * sizeof(GLfloat)); /* the bits of an int */
    }
    add_param(g, &p);
  }
  g->uniform_regs += n;
  if (g->uniform_regs > SGL_MAX_GLSL_UNIFORMS)
    link_error(g->L, "the %s shader has more than %d uniform components", g->stage ? "fragment" : "vertex",
               SGL_MAX_GLSL_UNIFORMS * 4);
  if (u) u->param[g->stage] = first;
  return mk_opnd(RF_PARAM, first, s->type);
}

/* Gives the registers of a user attribute (placeholders until the
 * linker gives the locations). */
static opnd attrib_storage(gen *g, const glsl_symbol *s) {
  astore *a = (astore *)lalloc(g->L, sizeof *a);
  if (!a) return mk_opnd(RF_INPUT, 0, s->type);
  a->name = s->name;
  a->type = s->type;
  a->id = g->L->nattribs++;
  a->location = -1;
  a->next = g->L->attribs;
  g->L->attribs = a;
  if (a->id >= 16) link_error(g->L, "too many attributes");
  return mk_opnd(RF_INPUT, ATTR_BASE + 4 * a->id, s->type);
}

/* Gives the varying of the program with name, or NULL. */
static vstore *find_varying(linker *L, const char *name) {
  vstore *v;
  for (v = L->varyings; v; v = v->next)
    if (strcmp(v->name, name) == 0) return v;
  return NULL;
}

/* Gives a new varying with name, type t and interpolation interp in
 * the next slots, or NULL with no memory. */
static vstore *new_varying(linker *L, const char *name, const glsl_type *t, int interp) {
  vstore *v = (vstore *)lalloc(L, sizeof *v);
  if (!v) return NULL;
  v->name = name;
  v->type = *t;
  v->interp = interp;
  v->slot = L->nslots;
  v->next = L->varyings;
  L->varyings = v;
  L->nslots += glsl_regs(t);
  if (L->nslots > SGL_MAX_VARYINGS) link_error(L, "the varyings need more than %d floats", SGL_MAX_VARYINGS * 4);
  return v;
}

/* Gives the registers of a user varying. The fragment stage gives the
 * slots (it is linked first); the vertex stage writes them. */
static opnd varying_storage(gen *g, const glsl_symbol *s) {
  linker *L = g->L;
  int n = glsl_regs(&s->type);
  vstore *v = find_varying(L, s->name);
  if (g->stage == 1) {
    if (!v && !(v = new_varying(L, s->name, &s->type, s->interp))) return mk_opnd(RF_TEMP, 0, s->type);
    if (v->slot + n > SGL_MAX_VARYINGS) return new_temp(g, s->type);
    return mk_opnd(RF_INPUT, SGL_FP_IN_VAR0 + v->slot, s->type);
  } else {
    opnd o = new_temp(g, s->type);
    int i;
    if (v) {
      if (!glsl_same_type(&v->type, &s->type))
        link_error(L, "varying '%s' has other types in the two shaders", s->name);
      else if (v->interp != s->interp)
        link_error(L, "varying '%s' has other interpolation qualifiers in the two shaders", s->name);
      else if (v->slot + n <= SGL_MAX_VARYINGS)
        for (i = 0; i < n; i++) add_output(g, o.index + i, SGL_VP_OUT_VAR0 + v->slot + i, 1, 0xF, -1);
    }
    return o;
  }
}

/* GLSL 1.30: gives the registers of an "out" variable of the fragment
 * shader. They go to the draw buffers of its location (place_fragouts). */
static opnd fragout_storage(gen *g, const glsl_symbol *s) {
  opnd o = new_temp(g, s->type);
  fstore *f;
  int i;
  for (f = g->L->fragouts; f; f = f->next)
    if (strcmp(f->name, s->name) == 0) break;
  if (f)
    for (i = 0; i < (s->type.array ? s->type.array : 1); i++)
      add_output(g, o.index + i, SGL_FP_OUT_COLOR + f->location + i, 1, 0xF, -1);
  return o;
}

/* Finds the registers of the global variable s of the stage, by its
 * name: the shaders of a stage share their globals. */
static void bind_global(gen *g, glsl_symbol *s) {
  gvar *v;
  if (s->gen == g->pass) return;
  for (v = g->globals; v; v = v->next)
    if (strcmp(v->name, s->name) == 0) break;
  if (v) {
    if (!glsl_same_type(&v->type, &s->type) || v->qual != s->qual)
      link_error(g->L, "'%s' is declared in two ways", s->name);
  } else {
    v = (gvar *)lalloc(g->L, sizeof *v);
    if (!v) return;
    v->name = s->name;
    v->type = s->type;
    v->qual = s->qual;
    v->builtin = s->builtin;
    if (s->builtin)
      v->o = builtin_storage(g, s);
    else if (s->qual == Q_UNIFORM)
      v->o = uniform_storage(g, s);
    else if (s->qual == Q_ATTRIBUTE)
      v->o = attrib_storage(g, s);
    else if (s->qual == Q_VARYING)
      v->o = varying_storage(g, s);
    else if (s->qual == Q_FRAGOUT)
      v->o = fragout_storage(g, s);
    else
      v->o = new_temp(g, s->type);
    v->next = g->globals;
    g->globals = v;
  }
  s->gen = g->pass;
  s->file = v->o.file;
  s->index = v->o.index;
}

/* Finds the globals that the node tree n uses. */
static void find_globals(gen *g, glsl_node *n) {
  for (; n; n = n->next) {
    if (n->kind == N_VAR && n->sym->depth == 0 && !n->sym->has_value) bind_global(g, n->sym);
    if (n->kind == N_DECL && n->sym->depth == 0) bind_global(g, n->sym);
    find_globals(g, n->a);
    find_globals(g, n->b);
    find_globals(g, n->c);
    find_globals(g, n->d);
    find_globals(g, n->list);
  }
}

/* ---- Expressions ---- */

static opnd expr(gen *g, glsl_node *n);
static void stmt(gen *g, glsl_node *n);

/* Gives the operand of a variable. */
static opnd var_opnd(gen *g, const glsl_symbol *s) {
  opnd o = mk_opnd(s->file, s->index, s->type);
  (void)g;
  return o;
}

/* Copies the element that o names with an index that is not a constant
 * to temporaries, and gives them. Other operands are given as they are. */
static opnd rv(gen *g, opnd o) {
  if (o.dyn >= 0) {
    int n = glsl_regs(&o.type), t = temp(g, n), r;
    opnd d = mk_opnd(RF_TEMP, o.dyn, ty(B_FLOAT, 1, 1));
    emit1(g, OP_ARL, dst(RF_ADDR, 0, 1), sc(&d, 0));
    for (r = 0; r < n; r++) {
      src_op s = sreg(&o, r);
      s.rel = 1;
      s.index = (int16_t)o.base;
      s.size = (int16_t)o.size;
      s.offset = (int16_t)(o.index - o.base + r);
      emit1(g, OP_MOV, dst(RF_TEMP, t + r, 0xF), s);
    }
    o.file = RF_TEMP;
    o.index = t;
    o.dyn = -1;
  }
  if (o.cdyn >= 0) {
    /* A component of a vector: the dot product of the vector and a mask
     * of the component. */
    opnd idx = mk_opnd(RF_TEMP, o.cdyn, ty(B_FLOAT, 1, 1)), vec = o, r, m;
    vec.type = ty(o.type.base, o.vn, 1);
    vec.cdyn = -1;
    m = new_temp(g, ty(B_FLOAT, 4, 1));
    r = new_temp(g, o.type);
    emit2(g, OP_SEQ, dst(RF_TEMP, m.index, mask_n(o.vn)), sc(&idx, 0), skv(g, 0.0f, 1.0f, 2.0f, 3.0f));
    if (is_int_base(o.type.base)) {
      /* An int: the OR of the components AND the mask of all bits. */
      src_op x = sv(&m, 4);
      int_mask(g, m.index, mask_n(o.vn));
      emit_iop(g, IOP_AND, dst(RF_TEMP, m.index, mask_n(o.vn)), sv(&m, o.vn), sv(&vec, o.vn));
      x.swz[0] = x.swz[1] = x.swz[2] = x.swz[3] = 0;
      emit1(g, OP_MOV, dst(RF_TEMP, r.index, 1), x);
      for (; o.vn > 1; o.vn--) {
        x.swz[0] = x.swz[1] = x.swz[2] = x.swz[3] = (uint8_t)(o.vn - 1);
        emit_iop(g, IOP_OR, dst(RF_TEMP, r.index, 1), sc(&r, 0), x);
      }
    } else {
      src_op a = sv(&m, 4), b = sv(&vec, o.vn);
      if (o.vn < 4) a.swz[3] = SWZ_ZERO;
      if (o.vn < 3) a.swz[2] = SWZ_ZERO;
      emit2(g, OP_DP4, dst(RF_TEMP, r.index, 1), a, b);
    }
    o = r;
  }
  return o;
}

/* Gives the value of expression n, with no index that is not a
 * constant. */
static opnd value(gen *g, glsl_node *n) { return rv(g, expr(g, n)); }

/* Stores value v (with no index that is not a constant) in place p. */
static void store(gen *g, opnd p, opnd v) {
  int r, n;
  if (p.cdyn >= 0) {
    /* A component of a vector: mix the value into the vector with a
     * mask of the component, then store the vector. */
    opnd idx = mk_opnd(RF_TEMP, p.cdyn, ty(B_FLOAT, 1, 1)), vec = p, cur, m, nv;
    vec.type = ty(p.type.base, p.vn, 1);
    vec.cdyn = -1;
    cur = rv(g, vec);
    m = new_temp(g, ty(B_FLOAT, 4, 1));
    nv = new_temp(g, vec.type);
    emit2(g, OP_SEQ, dst(RF_TEMP, m.index, 0xF), sc(&idx, 0), skv(g, 0.0f, 1.0f, 2.0f, 3.0f));
    if (is_int_base(p.type.base)) {
      /* An int: (v AND mask) OR (cur AND NOT mask), with a mask of all
       * bits. */
      opnd keep = new_temp(g, vec.type);
      int_mask(g, m.index, 0xF);
      emit_iop(g, IOP_NOT, dst(RF_TEMP, keep.index, 0xF), sv(&m, 4), sk(0));
      emit_iop(g, IOP_AND, dst(RF_TEMP, keep.index, mask_n(p.vn)), sv(&keep, p.vn), sv(&cur, p.vn));
      emit_iop(g, IOP_AND, dst(RF_TEMP, nv.index, mask_n(p.vn)), sv(&m, p.vn), sc(&v, 0));
      emit_iop(g, IOP_OR, dst(RF_TEMP, nv.index, mask_n(p.vn)), sv(&nv, p.vn), sv(&keep, p.vn));
    } else {
      emit(g, OP_LRP, dst(RF_TEMP, nv.index, mask_n(p.vn)), sv(&m, 4), sc(&v, 0), sv(&cur, p.vn));
    }
    store(g, vec, nv);
    return;
  }
  if (p.dyn >= 0) {
    opnd d = mk_opnd(RF_TEMP, p.dyn, ty(B_FLOAT, 1, 1));
    emit1(g, OP_ARL, dst(RF_ADDR, 0, 1), sc(&d, 0));
  }
  if (p.type.cols == 1 && p.type.base != B_STRUCT && !p.type.array) {
    /* A scalar or a vector, with the components of p. */
    int mask = 0, i, rows = p.type.rows;
    src_op s = sv(&v, 4);
    dst_op d;
    for (i = 0; i < rows; i++) {
      mask |= 1 << p.swz[i];
      s.swz[p.swz[i]] = v.swz[v.type.rows > 1 ? i : 0];
    }
    d = dst(p.file, p.index, mask);
    if (p.dyn >= 0) {
      d.rel = 1;
      d.size = (int16_t)(p.base + p.size - p.index);
    }
    emit1(g, OP_MOV, d, s);
    return;
  }
  n = glsl_regs(&p.type);
  for (r = 0; r < n; r++) {
    dst_op d = dst(p.file, p.index + r, p.type.cols > 1 && !p.type.array ? mask_n(p.type.rows) : 0xF);
    if (p.dyn >= 0) {
      d.index = (int16_t)p.index;
      d.rel = 1;
      d.size = (int16_t)(p.base + p.size - p.index);
      /* Each register needs its own address: one more each time. */
      if (r > 0) {
        opnd dd = mk_opnd(RF_TEMP, p.dyn, ty(B_FLOAT, 1, 1));
        opnd t = new_temp(g, ty(B_FLOAT, 1, 1));
        emit2(g, OP_ADD, dst(RF_TEMP, t.index, 1), sc(&dd, 0), sks(g, (GLfloat)r));
        emit1(g, OP_ARL, dst(RF_ADDR, 0, 1), sc(&t, 0));
      }
    }
    emit1(g, OP_MOV, d, sreg(&v, r));
  }
}

/* Stores value v in place p as store does. When v is in new
 * temporaries (from mark on) that the last instruction wrote, that
 * instruction writes p in their place: this removes a copy. */
static void store_new(gen *g, opnd p, opnd v, int mark) {
  inst *x = g->ncode ? &g->code[g->ncode - 1] : NULL;
  int rows = comps(&v.type);
  if (x && g->label != g->ncode && v.file == RF_TEMP && v.index >= mark && v.dyn < 0 && v.cdyn < 0 &&
      p.dyn < 0 && p.cdyn < 0 && p.file == RF_TEMP && v.type.cols == 1 && !v.type.array &&
      v.type.base != B_STRUCT && x->d.file == RF_TEMP && !x->d.rel && x->d.index == v.index &&
      x->d.mask == mask_n(rows) && x->op != OP_JMP && x->op != OP_JZ &&
      memcmp(v.swz, "\0\1\2\3", (size_t)rows) == 0 && memcmp(p.swz, "\0\1\2\3", (size_t)rows) == 0) {
    x->d.index = (int16_t)p.index;
    return;
  }
  store(g, p, v);
}

/* Copies value v to a new temporary. */
static opnd copy(gen *g, opnd v) {
  opnd t = new_temp(g, v.type);
  store(g, t, v);
  return t;
}

/* Gives the value of the index node i (an int or a uint) as a float
 * value in a new temporary, for OP_ARL and the masks of a component. */
static opnd index_value(gen *g, glsl_node *i) {
  opnd iv = value(g, i), f = new_temp(g, ty(B_FLOAT, 1, 1));
  emit_iop(g, i->type.base == B_UINT ? IOP_U2F : IOP_I2F, dst(RF_TEMP, f.index, 1), sc(&iv, 0), sk(0));
  return f;
}

/* Gives the place of an element of a (an array, a matrix or a vector)
 * with index node i. */
static opnd index_opnd(gen *g, opnd a, glsl_node *i) {
  const glsl_type *t = &a.type;
  int stride, size;
  glsl_type et;
  if (t->array) {
    et = *t;
    et.array = 0;
    stride = glsl_elem_regs(t);
    size = t->array;
  } else if (t->cols > 1) {
    et = ty(B_FLOAT, t->rows, 1);
    stride = 1;
    size = t->cols;
  } else {
    /* A component of a vector. */
    et = ty(t->base, 1, 1);
    if (i->is_const) {
      a.swz[0] = a.swz[glsl_const_int(i, 0)];
      a.type = et;
      return a;
    } else {
      opnd c = index_value(g, i);
      a.vn = t->rows;
      a.cdyn = c.index;
      a.type = et;
      return a;
    }
  }
  if (i->is_const) {
    a.index += glsl_const_int(i, 0) * stride;
  } else if (a.file == RF_SAMPLER) {
    link_error(g->L, "an array of samplers needs a constant index");
  } else {
    opnd iv, d;
    if (a.file == RF_INPUT && a.dyn < 0) {
      /* The interpreter has no index for the inputs: copy them. */
      glsl_type whole = a.type;
      a = copy(g, a);
      a.type = whole;
    }
    iv = index_value(g, i);
    d = new_temp(g, ty(B_FLOAT, 1, 1));
    if (a.dyn >= 0) {
      opnd old = mk_opnd(RF_TEMP, a.dyn, ty(B_FLOAT, 1, 1));
      emit(g, OP_MAD, dst(RF_TEMP, d.index, 1), sc(&iv, 0), sks(g, (GLfloat)stride), sc(&old, 0));
    } else {
      emit2(g, OP_MUL, dst(RF_TEMP, d.index, 1), sc(&iv, 0), sks(g, (GLfloat)stride));
      a.base = a.index;
      a.size = stride * size;
    }
    a.dyn = d.index;
  }
  a.type = et;
  return a;
}

/* Gives the place of expression n (a variable, a member, an element or
 * a swizzle). */
static opnd place(gen *g, glsl_node *n) {
  opnd o;
  switch (n->kind) {
    case N_VAR: return var_opnd(g, n->sym);
    case N_FIELD: {
      glsl_member *m;
      o = place(g, n->a);
      m = &o.type.st->m[n->member];
      o.index += m->reg;
      o.type = m->type;
      o.swz[0] = (unsigned char)m->comp;
      o.swz[1] = (unsigned char)(m->comp + 1 < 4 ? m->comp + 1 : 3);
      o.swz[2] = (unsigned char)(m->comp + 2 < 4 ? m->comp + 2 : 3);
      o.swz[3] = 3;
      return o;
    }
    case N_SWIZZLE: {
      unsigned char s[4];
      int i;
      o = place(g, n->a);
      for (i = 0; i < n->nswz; i++) s[i] = o.swz[n->swz[i]];
      for (; i < 4; i++) s[i] = s[n->nswz - 1];
      memcpy(o.swz, s, 4);
      o.type = n->type;
      return o;
    }
    case N_INDEX: return index_opnd(g, place(g, n->a), n->b);
    default: return expr(g, n);
  }
}

/* Adds an operation for each component of a and b into a new value of
 * type t (a scalar, a vector or a matrix). A scalar operand is the same
 * for all the components. */
static opnd per_comp(gen *g, int op, opnd a, opnd b, glsl_type t) {
  opnd r = new_temp(g, t);
  int c, n = comps(&t);
  for (c = 0; c < t.cols; c++) {
    src_op sa = a.type.cols > 1 ? sreg(&a, c) : sv(&a, n);
    src_op sb = b.type.cols > 1 ? sreg(&b, c) : sv(&b, n);
    emit2(g, op, dst(RF_TEMP, r.index + c, mask_n(n)), sa, sb);
  }
  return r;
}

/* Adds the dot product of n components of a and b into component comp
 * of register d. */
static void dot(gen *g, int d, int comp, src_op a, src_op b, int n) {
  int i;
  if (n == 1) {
    emit2(g, OP_MUL, dst(RF_TEMP, d, 1 << comp), a, b);
    return;
  }
  for (i = n; i < 3; i++) a.swz[i] = SWZ_ZERO;
  emit2(g, n == 4 ? OP_DP4 : OP_DP3, dst(RF_TEMP, d, 1 << comp), a, b);
}

/* Gives matrix m times vector v. */
static opnd mat_vec(gen *g, opnd m, opnd v) {
  opnd r = new_temp(g, ty(B_FLOAT, m.type.rows, 1));
  int c, n = m.type.rows;
  for (c = 0; c < m.type.cols; c++) {
    if (c == 0)
      emit2(g, OP_MUL, dst(RF_TEMP, r.index, mask_n(n)), sreg(&m, 0), sc(&v, 0));
    else
      emit(g, OP_MAD, dst(RF_TEMP, r.index, mask_n(n)), sreg(&m, c), sc(&v, c), sv(&r, n));
  }
  return r;
}

/* Gives the product of a and b (with linear algebra for matrices). */
static opnd multiply(gen *g, opnd a, opnd b, glsl_type t) {
  if (a.type.cols > 1 && b.type.cols > 1) {
    /* Matrix times matrix: each column of b. */
    opnd r = new_temp(g, t);
    int c;
    for (c = 0; c < b.type.cols; c++) {
      opnd col = b, p;
      col.index += c;
      col.type = ty(B_FLOAT, b.type.rows, 1);
      p = mat_vec(g, a, col);
      emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, mask_n(t.rows)), sv(&p, t.rows));
    }
    return r;
  }
  if (a.type.cols > 1 && b.type.rows > 1) return mat_vec(g, a, b);
  if (b.type.cols > 1 && a.type.rows > 1) {
    /* Vector times matrix: the dot product with each column. */
    opnd r = new_temp(g, t);
    int c;
    for (c = 0; c < b.type.cols; c++) dot(g, r.index, c, sv(&a, 4), sreg(&b, c), b.type.rows);
    return r;
  }
  return per_comp(g, OP_MUL, a, b, t);
}

/* Gives a op b for the operators of int and uint values of type t (a
 * scalar or a vector). A scalar operand goes to each component. */
static opnd int_op(gen *g, int op, opnd a, opnd b, glsl_type t) {
  int n = comps(&t);
  opnd r = new_temp(g, t);
  emit_iop(g, glsl_int_iop(op, t.base), dst(RF_TEMP, r.index, mask_n(n)), sv(&a, n), sv(&b, n));
  return r;
}

/* Gives a op b for the arithmetic operators. */
static opnd arith(gen *g, int op, opnd a, opnd b, glsl_type t) {
  if (is_int_base(t.base)) return int_op(g, op, a, b, t);
  switch (op) {
    case TK_PLUS: return per_comp(g, OP_ADD, a, b, t);
    case TK_MINUS: return per_comp(g, OP_SUB, a, b, t);
    case TK_STAR: return multiply(g, a, b, t);
    default: /* TK_SLASH */ return per_comp(g, OP_DIV, a, b, t);
  }
}

/* Adds the number of components where a and b (of the same type) are
 * not equal to the x of temporary sum. */
static void add_differ(gen *g, int sum, opnd a, opnd b) {
  const glsl_type *t = &a.type;
  opnd so = mk_opnd(RF_TEMP, sum, ty(B_FLOAT, 1, 1));
  if (t->array || t->base == B_STRUCT || t->cols > 1) {
    /* Each element, member or column. */
    int n = t->array ? t->array : t->base == B_STRUCT ? t->st->n : t->cols, i;
    for (i = 0; i < n; i++) {
      opnd ea = a, eb = b;
      if (t->array) {
        ea.type.array = eb.type.array = 0;
        ea.index += i * glsl_elem_regs(t);
        eb.index += i * glsl_elem_regs(t);
      } else if (t->base == B_STRUCT) {
        ea.index += t->st->m[i].reg;
        eb.index += t->st->m[i].reg;
        ea.type = eb.type = t->st->m[i].type;
      } else {
        ea.index += i;
        eb.index += i;
        ea.type = eb.type = ty(B_FLOAT, t->rows, 1);
      }
      add_differ(g, sum, ea, eb);
    }
    return;
  }
  {
    opnd d = new_temp(g, ty(B_FLOAT, 4, 1));
    int n = comps(t);
    /* An int compares its bits. */
    if (is_int_base(t->base))
      emit_iop(g, IOP_NE, dst(RF_TEMP, d.index, mask_n(n)), sv(&a, n), sv(&b, n));
    else
      emit2(g, OP_SNE, dst(RF_TEMP, d.index, mask_n(n)), sv(&a, n), sv(&b, n));
    dot(g, d.index, 0, sv(&d, 4), sk(1), n);
    emit2(g, OP_ADD, dst(RF_TEMP, sum, 1), sc(&so, 0), sc(&d, 0));
  }
}

/* Gives the number of components where a and b are not equal, in a
 * scalar (0 when they are equal). */
static opnd differ(gen *g, opnd a, opnd b) {
  opnd sum = new_temp(g, ty(B_FLOAT, 1, 1));
  emit1(g, OP_MOV, dst(RF_TEMP, sum.index, 1), sk(0));
  add_differ(g, sum.index, a, b);
  return sum;
}

/* Gives the value of a binary node. */
static opnd binary(gen *g, glsl_node *n) {
  opnd a = value(g, n->a), b = value(g, n->b), r;
  switch (n->op) {
    case TK_PLUS: case TK_MINUS: case TK_STAR: case TK_SLASH: case TK_PERCENT: case TK_AMP: case TK_BAR:
    case TK_CARET: case TK_SHL: case TK_SHR:
      return arith(g, n->op, a, b, n->type);
    case TK_LT: case TK_GT: case TK_LE: case TK_GE: {
      static const int ops[4] = {OP_SLT, OP_SGT, OP_SLE, OP_SGE};
      static const int iops[4] = {IOP_LT, IOP_GT, IOP_LE, IOP_GE};
      int k = n->op == TK_LT ? 0 : n->op == TK_GT ? 1 : n->op == TK_LE ? 2 : 3;
      r = new_temp(g, n->type);
      if (is_int_base(a.type.base)) /* the uint comparison follows the int one */
        emit_iop(g, iops[k] + (a.type.base == B_UINT), dst(RF_TEMP, r.index, 1), sc(&a, 0), sc(&b, 0));
      else
        emit2(g, ops[k], dst(RF_TEMP, r.index, 1), sc(&a, 0), sc(&b, 0));
      return r;
    }
    case TK_EQ: case TK_NE: {
      opnd d = differ(g, a, b);
      r = new_temp(g, n->type);
      emit2(g, n->op == TK_EQ ? OP_SEQ : OP_SNE, dst(RF_TEMP, r.index, 1), sc(&d, 0), sk(0));
      return r;
    }
    default: /* TK_XOR */
      r = new_temp(g, n->type);
      emit2(g, OP_SNE, dst(RF_TEMP, r.index, 1), sc(&a, 0), sc(&b, 0));
      return r;
  }
}

/* Gives a && b or a || b: b is found only when it can change the
 * result. */
static opnd logic(gen *g, glsl_node *n) {
  opnd r = new_temp(g, n->type), a = value(g, n->a), b;
  int j;
  emit1(g, OP_MOV, dst(RF_TEMP, r.index, 1), sc(&a, 0));
  if (n->kind == N_AND) {
    j = emit_jump(g, OP_JZ, &r);
  } else {
    opnd t = new_temp(g, n->type);
    emit2(g, OP_SEQ, dst(RF_TEMP, t.index, 1), sc(&r, 0), sk(0));
    j = emit_jump(g, OP_JZ, &t);
  }
  b = value(g, n->b);
  emit1(g, OP_MOV, dst(RF_TEMP, r.index, 1), sc(&b, 0));
  patch_here(g, j);
  return r;
}

/* Converts component values of base from into base to, in place in
 * register d with mask. */
static void convert(gen *g, int from, int to, int d, int mask) {
  opnd t = mk_opnd(RF_TEMP, d, ty(B_FLOAT, 4, 1));
  dst_op dd = dst(RF_TEMP, d, mask);
  /* An int and a uint keep their bits (GLSL 1.30); a bool is a float
   * value 1 or 0. */
  if (from == to || (is_int_base(from) && is_int_base(to)) || (from == B_BOOL && to == B_FLOAT)) return;
  if (to == B_BOOL && from == B_FLOAT)
    emit2(g, OP_SNE, dd, sv(&t, 4), sk(0));
  else if (to == B_BOOL)
    emit_iop(g, IOP_I2B, dd, sv(&t, 4), sk(0));
  else if (is_int_base(to))
    emit_iop(g, to == B_UINT ? IOP_F2U : IOP_F2I, dd, sv(&t, 4), sk(0));
  else
    emit_iop(g, from == B_UINT ? IOP_U2F : IOP_I2F, dd, sv(&t, 4), sk(0));
}

/* Gives the value of a constructor. */
static opnd construct(gen *g, glsl_node *n) {
  glsl_type t = n->type;
  opnd r = new_temp(g, t), a;
  glsl_node *x;
  int nargs = 0, rows = comps(&t), total = rows * t.cols, k = 0;
  for (x = n->list; x; x = x->next) nargs++;
  if (t.array) {
    /* GLSL 1.20: an array constructor, one element for each argument. */
    int i = 0;
    for (x = n->list; x; x = x->next, i++) {
      opnd p = r;
      p.index += i * glsl_elem_regs(&t);
      p.type.array = 0;
      store(g, p, value(g, x));
    }
    return r;
  }
  if (t.base == B_STRUCT) {
    int i = 0;
    for (x = n->list; x; x = x->next, i++) {
      opnd p = r;
      p.index += t.st->m[i].reg;
      p.type = t.st->m[i].type;
      store(g, p, value(g, x));
    }
    return r;
  }
  if (nargs == 1 && glsl_components(&n->list->type) == 1) {
    a = value(g, n->list);
    if (t.cols > 1) {
      /* The diagonal of a matrix. */
      int c;
      for (c = 0; c < t.cols; c++) {
        emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, mask_n(rows)), sk(0));
        if (c < rows) emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, 1 << c), sc(&a, 0));
      }
    } else {
      emit1(g, OP_MOV, dst(RF_TEMP, r.index, mask_n(rows)), sc(&a, 0));
      convert(g, n->list->type.base, t.base, r.index, mask_n(rows));
    }
    return r;
  }
  if (nargs == 1 && n->list->type.cols > 1 && t.cols > 1) {
    /* GLSL 1.20: a matrix from a matrix. The rows and columns that the
     * argument does not have come from the identity. */
    const glsl_type *at = &n->list->type;
    int c, m = rows < at->rows ? rows : at->rows;
    a = value(g, n->list);
    for (c = 0; c < t.cols; c++) {
      if (c >= at->cols || m < rows) {
        emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, mask_n(rows)), sk(0));
        if (c < rows) emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, 1 << c), sk(1));
      }
      if (c < at->cols) emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, mask_n(m)), sreg(&a, c));
    }
    return r;
  }
  /* The components of the arguments in order: a group of components
   * that go to one register is one instruction. */
  for (x = n->list; x && k < total; x = x->next) {
    int an, ar, i;
    a = value(g, x);
    ar = comps(&a.type);
    an = glsl_components(&a.type);
    for (i = 0; i < an && k < total;) {
      int reg = k / rows, at = k % rows, mask = 0, areg = i / ar;
      src_op s = a.type.cols > 1 ? sreg(&a, areg) : sv(&a, 4);
      /* The components of this register of the argument that go to
       * this register of the result. */
      while (i < an && k < total && k / rows == reg && i / ar == areg) {
        int src = a.type.cols > 1 ? i % ar : a.swz[a.type.rows > 1 ? i : 0];
        s.swz[k % rows] = (uint8_t)src;
        mask |= 1 << (k % rows);
        i++;
        k++;
      }
      (void)at;
      emit1(g, OP_MOV, dst(RF_TEMP, r.index + reg, mask), s);
      convert(g, x->type.base, t.base, r.index + reg, mask);
    }
  }
  return r;
}

/* Gives ++ or -- of a place: the new value or the old value. */
static opnd incdec(gen *g, glsl_node *n) {
  int mark = g->top;
  opnd p = place(g, n->a), cur = rv(g, p), old = cur, nv;
  int add = n->kind == N_PREINC || n->kind == N_POSTINC;
  int post = n->kind == N_POSTINC || n->kind == N_POSTDEC;
  int c, rows = comps(&cur.type);
  if (post) old = copy(g, cur);
  nv = new_temp(g, cur.type);
  if (is_int_base(cur.type.base))
    emit_iop(g, add ? IOP_ADD : IOP_SUB, dst(RF_TEMP, nv.index, mask_n(rows)), sv(&old, rows), ski(g, 1));
  else
    for (c = 0; c < cur.type.cols; c++)
      emit2(g, add ? OP_ADD : OP_SUB, dst(RF_TEMP, nv.index + c, mask_n(rows)),
            cur.type.cols > 1 ? sreg(&old, c) : sv(&old, rows), sk(1));
  store_new(g, p, nv, mark);
  return post ? old : p;
}

/* Adds the code of expression n when its value is not used: then
 * x++ is ++x, which needs no copy. */
static void effect(gen *g, glsl_node *n) {
  if (n->kind == N_POSTINC) n->kind = N_PREINC;
  if (n->kind == N_POSTDEC) n->kind = N_PREDEC;
  if (n->kind == N_SEQ) {
    effect(g, n->a);
    effect(g, n->b);
    return;
  }
  if (n->kind == N_DECL)
    stmt(g, n);
  else
    expr(g, n);
}

/* Gives the value of an assignment. */
static opnd assign(gen *g, glsl_node *n) {
  opnd p, v;
  int mark = g->top;
  if (n->op == TK_ASSIGN) {
    v = value(g, n->b);
    p = place(g, n->a);
  } else {
    opnd b = value(g, n->b);
    p = place(g, n->a);
    v = arith(g, n->op, rv(g, p), b, n->a->type);
  }
  store_new(g, p, v, mark);
  return p;
}

/* Gives a ? b : c. */
static opnd cond_expr(gen *g, glsl_node *n) {
  opnd c = value(g, n->a), r = new_temp(g, n->type);
  int j1, j2;
  j1 = emit_jump(g, OP_JZ, &c);
  store(g, r, value(g, n->b));
  j2 = emit_jump(g, OP_JMP, NULL);
  patch_here(g, j1);
  store(g, r, value(g, n->c));
  patch_here(g, j2);
  return r;
}

/* Gives the definition of function f in the shaders of the stage. */
static glsl_symbol *definition(gen *g, glsl_symbol *f) {
  int u;
  if (f->body) return f;
  for (u = 0; u < g->nunits; u++) {
    glsl_symbol *s;
    for (s = g->units[u]->globals; s && s != g->units[u]->builtins; s = s->next)
      if (s->kind == SYM_FUNC && s->body && strcmp(s->mangled, f->mangled) == 0) return s;
  }
  return NULL;
}

/* Puts a call of a user function in line. */
static opnd call(gen *g, glsl_node *n) {
  glsl_symbol *f = definition(g, n->sym);
  opnd *args, *places, result;
  frame fr;
  glsl_node *x;
  int i, mark;
  /* The arguments are in the arena: the stack of a small computer is
   * small, and calls can be deep. */
  args = (opnd *)lalloc(g->L, 32 * sizeof *args);
  places = (opnd *)lalloc(g->L, 32 * sizeof *places);
  if (!args || !places) {
    link_error(g->L, "out of memory");
    return new_temp(g, n->type);
  }
  if (!f) {
    link_error(g->L, "function %s has no definition", n->sym->mangled);
    return new_temp(g, n->type);
  }
  if (f->gen == -1) {
    link_error(g->L, "function %s calls itself (recursion is not permitted)", f->mangled);
    return new_temp(g, n->type);
  }
  /* The arguments, in order. */
  for (i = 0, x = n->list; x && i < 32; x = x->next, i++) {
    int q = f->params[i].qual;
    if (q != Q_IN) places[i] = place(g, x);
    if (q == Q_IN)
      args[i] = value(g, x);
    else if (q == Q_INOUT)
      args[i] = rv(g, places[i]);
  }
  memset(&fr, 0, sizeof fr);
  fr.has_result = n->type.base != B_VOID;
  if (fr.has_result) fr.result = new_temp(g, n->type);
  result = fr.result;
  mark = g->top;
  /* The parameters. */
  for (i = 0; i < f->nparams; i++) {
    glsl_symbol *ps = f->params[i].sym;
    opnd pr;
    if (f->params[i].type.base == B_SAMPLER) {
      pr = args[i];
    } else {
      pr = new_temp(g, f->params[i].type);
      if (f->params[i].qual != Q_OUT) store(g, pr, args[i]);
    }
    if (ps) {
      ps->file = pr.file;
      ps->index = pr.index;
      ps->gen = g->pass;
    }
    args[i] = pr;
  }
  fr.outer = g->frame;
  g->frame = &fr;
  f->gen = -1;
  stmt(g, f->body);
  f->gen = 0;
  g->frame = fr.outer;
  patch_list(g, fr.returns, g->ncode);
  /* The out and inout parameters. */
  for (i = 0; i < f->nparams; i++)
    if (f->params[i].qual != Q_IN) store(g, places[i], args[i]);
  g->top = mark;
  return result;
}

/* Adds a texture instruction: op of sampler slot with target at coord
 * into r. extra is NULL, or the second argument of the sampler (the
 * texel offsets and the reference of a comparison): then the target has
 * SGL_SAMPLE_OFFSET or SGL_SAMPLE_REF. */
static void tex_inst(gen *g, int op, int slot, int target, opnd coord, const opnd *extra, opnd r) {
  inst x;
  memset(&x, 0, sizeof x);
  x.op = (uint8_t)op;
  x.unit = (uint8_t)slot;
  x.target = (uint8_t)target;
  x.d = dst(RF_TEMP, r.index, 0xF);
  x.s[0] = sv(&coord, 4);
  x.s[1] = extra ? sv(extra, 4) : sk(0);
  x.s[2] = sk(0);
  push(g, &x, 0);
}

/* Gives a new vec4 temporary with the first n components of v and 0 in
 * the others. With to_float, v is an int vector that changes to float. */
static opnd padded(gen *g, opnd v, int n, int to_float) {
  opnd o = new_temp(g, ty(B_FLOAT, 4, 1));
  emit1(g, OP_MOV, dst(RF_TEMP, o.index, 0xF), sk(0));
  if (to_float)
    emit_iop(g, IOP_I2F, dst(RF_TEMP, o.index, mask_n(n)), sv(&v, n), sk(0));
  else
    emit1(g, OP_MOV, dst(RF_TEMP, o.index, mask_n(n)), sv(&v, n));
  return o;
}

/* GLSL 1.30: gives textureSize of the sampler a with the level lod (an
 * int), of type t. */
static opnd texture_size(gen *g, opnd a, opnd lod, glsl_type t) {
  opnd q = new_temp(g, ty(B_FLOAT, 4, 1)), r = new_temp(g, t);
  emit_iop(g, IOP_I2F, dst(RF_TEMP, q.index, 1), sc(&lod, 0), sk(0));
  tex_inst(g, OP_TXQ, a.index, a.type.sampler, q, NULL, q);
  emit_iop(g, IOP_F2I, dst(RF_TEMP, r.index, mask_n(t.rows)), sv(&q, t.rows), sk(0));
  return r;
}

/* GLSL 1.30: gives texelFetch of sampler a at the texel p (an int vector)
 * of level lod, with the texel offset off (an int vector) or NULL. The
 * coordinates go to the centers of the texels of the level; the layer
 * of an array is not scaled. */
static opnd texel_fetch(gen *g, opnd a, opnd p, opnd lod, const opnd *off, int target) {
  int n = comps(&p.type), layer = a.type.sampler == SGL_TT_1D_ARRAY ? 1 : a.type.sampler == SGL_TT_2D_ARRAY ? 2 : -1;
  opnd size = new_temp(g, ty(B_FLOAT, 4, 1)), c = new_temp(g, ty(B_FLOAT, 4, 1)), r = new_temp(g, ty(B_FLOAT, 4, 1));
  emit_iop(g, IOP_I2F, dst(RF_TEMP, size.index, 1), sc(&lod, 0), sk(0));
  tex_inst(g, OP_TXQ, a.index, a.type.sampler, size, NULL, size);
  emit_iop(g, IOP_I2F, dst(RF_TEMP, c.index, mask_n(n)), sv(&p, n), sk(0));
  if (off) {
    /* The offset has no layer component. */
    int k = comps(&off->type);
    opnd o = new_temp(g, ty(B_FLOAT, 4, 1));
    emit_iop(g, IOP_I2F, dst(RF_TEMP, o.index, mask_n(k)), sv(off, k), sk(0));
    emit2(g, OP_ADD, dst(RF_TEMP, c.index, mask_n(k)), sv(&c, k), sv(&o, k));
  }
  if (layer >= 0) emit1(g, OP_MOV, dst(RF_TEMP, size.index, 1 << layer), sk(1));
  emit2(g, OP_ADD, dst(RF_TEMP, c.index, mask_n(n) & ~(layer >= 0 ? 1 << layer : 0)), sv(&c, n), sks(g, 0.5f));
  emit2(g, OP_DIV, dst(RF_TEMP, c.index, mask_n(n)), sv(&c, n), sv(&size, n));
  emit_iop(g, IOP_I2F, dst(RF_TEMP, c.index, 8), sc(&lod, 0), sk(0));
  tex_inst(g, OP_TXL, a.index, target, c, NULL, r);
  return r;
}

/* GLSL 1.30 textureGrad: writes into the w of temporary c the level of
 * detail of sampler a for the derivatives dx and dy of the coordinates:
 * log2 of the longest derivative in texels of the base level. A cube
 * map uses half of its size for the three coordinates, as the fragment
 * stage does. */
static void grad_lod(gen *g, opnd a, opnd dx, opnd dy, opnd c) {
  int n = comps(&dx.type);
  opnd size = new_temp(g, ty(B_FLOAT, 4, 1)), x = padded(g, dx, n, 0), y = padded(g, dy, n, 0);
  opnd m = new_temp(g, ty(B_FLOAT, 4, 1));
  emit1(g, OP_MOV, dst(RF_TEMP, size.index, 0xF), sk(0));
  tex_inst(g, OP_TXQ, a.index, a.type.sampler, size, NULL, size);
  if (a.type.sampler == SGL_TT_CUBE) emit2(g, OP_MUL, dst(RF_TEMP, size.index, 7), sc(&size, 0), sks(g, 0.5f));
  emit2(g, OP_MUL, dst(RF_TEMP, x.index, mask_n(n)), sv(&x, n), sv(&size, n));
  emit2(g, OP_MUL, dst(RF_TEMP, y.index, mask_n(n)), sv(&y, n), sv(&size, n));
  emit2(g, OP_DP3, dst(RF_TEMP, m.index, 1), sv(&x, 3), sv(&x, 3));
  emit2(g, OP_DP3, dst(RF_TEMP, m.index, 2), sv(&y, 3), sv(&y, 3));
  emit2(g, OP_MAX, dst(RF_TEMP, m.index, 1), sc(&m, 0), sc(&m, 1));
  /* log2(sqrt(m)) = log2(m) / 2. */
  emit1(g, OP_LG2, dst(RF_TEMP, m.index, 1), sc(&m, 0));
  emit2(g, OP_MUL, dst(RF_TEMP, c.index, 8), sc(&m, 0), sks(g, 0.5f));
}

/* The forms of the texture functions: projective, with a level of
 * detail, with derivatives, with a texel offset (GLSL 1.30). */
enum { TF_PROJ = 1, TF_LOD = 2, TF_GRAD = 4, TF_OFFSET = 8 };

/* Gives the TF_ form of the texture function bf. */
static int texture_form(int bf) {
  switch (bf) {
    case BF_TEXTUREPROJ: case BF_TEXTURE1DPROJ: case BF_TEXTURE2DPROJ: case BF_TEXTURE3DPROJ: case BF_SHADOW1DPROJ:
    case BF_SHADOW2DPROJ: return TF_PROJ;
    case BF_TEXTURELOD: case BF_TEXTURE1DLOD: case BF_TEXTURE2DLOD: case BF_TEXTURE3DLOD: case BF_TEXTURECUBELOD:
    case BF_SHADOW1DLOD: case BF_SHADOW2DLOD: case BF_TEXTURE1DARRAYLOD: case BF_TEXTURE2DARRAYLOD: return TF_LOD;
    case BF_TEXTUREPROJLOD: case BF_TEXTURE1DPROJLOD: case BF_TEXTURE2DPROJLOD: case BF_TEXTURE3DPROJLOD:
    case BF_SHADOW1DPROJLOD: case BF_SHADOW2DPROJLOD: return TF_PROJ | TF_LOD;
    case BF_TEXTUREOFFSET: case BF_TEXELFETCHOFFSET: return TF_OFFSET;
    case BF_TEXTUREPROJOFFSET: return TF_PROJ | TF_OFFSET;
    case BF_TEXTURELODOFFSET: return TF_LOD | TF_OFFSET;
    case BF_TEXTUREPROJLODOFFSET: return TF_PROJ | TF_LOD | TF_OFFSET;
    case BF_TEXTUREGRAD: return TF_GRAD;
    case BF_TEXTUREPROJGRAD: return TF_PROJ | TF_GRAD;
    case BF_TEXTUREGRADOFFSET: return TF_GRAD | TF_OFFSET;
    case BF_TEXTUREPROJGRADOFFSET: return TF_PROJ | TF_GRAD | TF_OFFSET;
    default: return 0;
  }
}

/* Gives the component of the coordinates that has the reference of the
 * comparison for a shadow sampler of a cube map or an array (GLSL
 * 1.30), or -1: the other shadow samplers have it in r, where the
 * sampler reads it. */
static int ref_comp(const glsl_type *t) {
  if (!t->shadow) return -1;
  switch (t->sampler) {
    case SGL_TT_CUBE: case SGL_TT_2D_ARRAY: return 3;
    case SGL_TT_1D_ARRAY: return 2;
    default: return -1;
  }
}

/* Gives the value of a texture function. The arguments are the sampler,
 * the coordinates, then the level of detail (TF_LOD) or the two
 * derivatives (TF_GRAD), then the offset (TF_OFFSET), then the bias. */
static opnd texture(gen *g, glsl_node *n, opnd *a, int nargs) {
  int bf = n->op, slot = a[0].index, target = a[0].type.sampler, form = texture_form(bf);
  int proj = form & TF_PROJ, op = OP_TEX, cn, next = 2 + (form & TF_LOD ? 1 : 0) + (form & TF_GRAD ? 2 : 0);
  int bias = nargs > next + (form & TF_OFFSET ? 1 : 0), ref = ref_comp(&a[0].type);
  opnd c, r, extra, *extrap = NULL;
  /* An isampler or a usampler gives the bits of an integer texture. */
  if (a[0].type.sint) target |= SGL_SAMPLE_RAW;
  if (bf == BF_TEXTURESIZE) return texture_size(g, a[0], a[1], n->type);
  if (bf == BF_TEXELFETCH) return texel_fetch(g, a[0], a[1], a[2], NULL, target);
  if (bf == BF_TEXELFETCHOFFSET) return texel_fetch(g, a[0], a[1], a[2], &a[3], target);
  /* The second argument of the sampler: the offset in xyz, the
   * reference of the comparison in w. */
  if (form & TF_OFFSET || ref >= 0) {
    if (form & TF_OFFSET) {
      extra = padded(g, a[next], comps(&a[next].type), 1);
      target |= SGL_SAMPLE_OFFSET;
    } else {
      extra = new_temp(g, ty(B_FLOAT, 4, 1));
    }
    if (ref >= 0) {
      emit1(g, OP_MOV, dst(RF_TEMP, extra.index, 8), sc(&a[1], ref));
      target |= SGL_SAMPLE_REF;
    }
    extrap = &extra;
  }
  c = new_temp(g, ty(B_FLOAT, 4, 1));
  r = new_temp(g, ty(B_FLOAT, 4, 1));
  /* GLSL 1.30: the result has the type of the function: a shadow
   * function gives a float (the x), an isampler an ivec4. */
  if (bf >= BF_TEXTURE) r.type = n->type;
  cn = comps(&a[1].type);
  if (!(form & (TF_PROJ | TF_LOD | TF_GRAD)) && !bias) {
    /* A plain sample reads the coordinates where they are. */
    tex_inst(g, OP_TEX, slot, target, a[1], extrap, r);
    return r;
  }
  /* The coordinates in xyz and the divisor q in w. */
  emit1(g, OP_MOV, dst(RF_TEMP, c.index, 0xF), sv(&a[1], cn));
  if (proj) {
    /* The last component is q; shadow and 3D coordinates have r in z. */
    emit1(g, OP_MOV, dst(RF_TEMP, c.index, 8), sc(&a[1], cn - 1));
    if (form & (TF_LOD | TF_GRAD) || bias) {
      /* Divide here: then w can have the level or the bias. */
      opnd q = new_temp(g, ty(B_FLOAT, 1, 1));
      emit_fn(g, FN_RCP, dst(RF_TEMP, q.index, 1), sc(&c, 3), sk(0), 0);
      emit2(g, OP_MUL, dst(RF_TEMP, c.index, 7), sv(&c, 4), sc(&q, 0));
      proj = 0;
    }
  }
  if (form & TF_LOD) {
    emit1(g, OP_MOV, dst(RF_TEMP, c.index, 8), sc(&a[2], 0));
    op = OP_TXL;
  } else if (form & TF_GRAD) {
    grad_lod(g, a[0], a[2], a[3], c);
    op = OP_TXL;
  } else if (bias) {
    emit1(g, OP_MOV, dst(RF_TEMP, c.index, 8), sc(&a[nargs - 1], 0));
    op = OP_TXB;
  } else if (proj) {
    op = OP_TXP;
  }
  tex_inst(g, op, slot, target, c, extrap, r);
  return r;
}

/* Gives the value of a call of a built-in function. */
static opnd builtin(gen *g, glsl_node *n) {
  opnd a[5], r;
  glsl_node *x;
  int nargs = 0, i, rows = comps(&n->type), bf = n->op;
  if (bf == BF_MODF) {
    /* GLSL 1.30: the whole part goes to the out argument; the result is
     * the fraction, with the sign of the value. */
    opnd v = value(g, n->list), w = new_temp(g, n->type);
    r = new_temp(g, n->type);
    emit_fn(g, FN_TRUNC, dst(RF_TEMP, w.index, mask_n(rows)), sv(&v, rows), sk(0), 0);
    emit2(g, OP_SUB, dst(RF_TEMP, r.index, mask_n(rows)), sv(&v, rows), sv(&w, rows));
    store(g, place(g, n->list->next), w);
    return r;
  }
  for (x = n->list; x && nargs < 5; x = x->next) {
    if (x->type.base == B_SAMPLER)
      a[nargs++] = place(g, x);
    else
      a[nargs++] = value(g, x);
  }
  if (bf >= BF_TEXTURE1D && bf <= BF_TEXTURESIZE) return texture(g, n, a, nargs);
  r = new_temp(g, n->type);
  {
    dst_op d = dst(RF_TEMP, r.index, mask_n(rows));
    int n0 = nargs ? comps(&a[0].type) : 1;
    switch (bf) {
      case BF_RADIANS: emit2(g, OP_MUL, d, sv(&a[0], rows), sks(g, 3.14159265358979f / 180.0f)); break;
      case BF_DEGREES: emit2(g, OP_MUL, d, sv(&a[0], rows), sks(g, 180.0f / 3.14159265358979f)); break;
      case BF_SIN: emit_fn(g, FN_SIN, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_COS: emit_fn(g, FN_COS, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_TAN: emit_fn(g, FN_TAN, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ASIN: emit_fn(g, FN_ASIN, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ACOS: emit_fn(g, FN_ACOS, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ATAN:
        if (nargs == 2)
          emit_fn(g, FN_ATAN2, d, sv(&a[0], rows), sv(&a[1], rows), 1);
        else
          emit_fn(g, FN_ATAN, d, sv(&a[0], rows), sk(0), 0);
        break;
      case BF_POW: emit_fn(g, FN_POW, d, sv(&a[0], rows), sv(&a[1], rows), 1); break;
      case BF_EXP: emit_fn(g, FN_EXP, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_LOG: emit_fn(g, FN_LOG, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_EXP2: emit_fn(g, FN_EXP2, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_LOG2: emit_fn(g, FN_LOG2, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_SQRT: emit_fn(g, FN_SQRT, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_INVERSESQRT: emit_fn(g, FN_RSQ, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ABS:
        if (is_int_base(n->type.base))
          emit_iop(g, IOP_ABS, d, sv(&a[0], rows), sk(0));
        else
          emit1(g, OP_ABS, d, sv(&a[0], rows));
        break;
      case BF_SIGN:
        if (is_int_base(n->type.base))
          emit_iop(g, IOP_SIGN, d, sv(&a[0], rows), sk(0));
        else
          emit_fn(g, FN_SIGN, d, sv(&a[0], rows), sk(0), 0);
        break;
      case BF_SINH: emit_fn(g, FN_SINH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_COSH: emit_fn(g, FN_COSH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_TANH: emit_fn(g, FN_TANH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ASINH: emit_fn(g, FN_ASINH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ACOSH: emit_fn(g, FN_ACOSH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ATANH: emit_fn(g, FN_ATANH, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_TRUNC: emit_fn(g, FN_TRUNC, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ROUND: emit_fn(g, FN_ROUND, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ROUNDEVEN: emit_fn(g, FN_ROUNDEVEN, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ISNAN: emit_fn(g, FN_ISNAN, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_ISINF: emit_fn(g, FN_ISINF, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_FLOOR: emit1(g, OP_FLR, d, sv(&a[0], rows)); break;
      case BF_CEIL: emit_fn(g, FN_CEIL, d, sv(&a[0], rows), sk(0), 0); break;
      case BF_FRACT: emit1(g, OP_FRC, d, sv(&a[0], rows)); break;
      case BF_MOD: emit_fn(g, FN_MOD, d, sv(&a[0], rows), sv(&a[1], rows), 1); break;
      case BF_MIN: case BF_MAX: case BF_CLAMP:
        if (is_int_base(n->type.base)) {
          /* The uint forms follow the int forms. */
          int u = n->type.base == B_UINT;
          if (bf == BF_MIN)
            emit_iop(g, IOP_MIN + u, d, sv(&a[0], rows), sv(&a[1], rows));
          else
            emit_iop(g, IOP_MAX + u, d, sv(&a[0], rows), sv(&a[1], rows));
          if (bf == BF_CLAMP) emit_iop(g, IOP_MIN + u, d, sv(&r, rows), sv(&a[2], rows));
        } else {
          emit2(g, bf == BF_MIN ? OP_MIN : OP_MAX, d, sv(&a[0], rows), sv(&a[1], rows));
          if (bf == BF_CLAMP) emit2(g, OP_MIN, d, sv(&r, rows), sv(&a[2], rows));
        }
        break;
      case BF_MIX:
        if (a[2].type.base == B_BOOL) {
          /* GLSL 1.30: y where the bool is true, else x. CMP takes b
           * where its first source is less than 0: the negated bool. */
          src_op sel = sv(&a[2], rows);
          sel.neg = 0xF;
          emit(g, OP_CMP, d, sel, sv(&a[1], rows), sv(&a[0], rows));
        } else {
          emit(g, OP_LRP, d, sv(&a[2], rows), sv(&a[1], rows), sv(&a[0], rows));
        }
        break;
      case BF_STEP: emit2(g, OP_SGE, d, sv(&a[1], rows), sv(&a[0], rows)); break;
      case BF_SMOOTHSTEP: {
        /* t = clamp((x - e0) / (e1 - e0), 0, 1); t * t * (3 - 2 t). */
        opnd t = new_temp(g, n->type), u = new_temp(g, n->type);
        emit2(g, OP_SUB, dst(RF_TEMP, t.index, mask_n(rows)), sv(&a[2], rows), sv(&a[0], rows));
        emit2(g, OP_SUB, dst(RF_TEMP, u.index, mask_n(rows)), sv(&a[1], rows), sv(&a[0], rows));
        {
          inst xx;
          memset(&xx, 0, sizeof xx);
          xx.op = OP_DIV;
          xx.sat = 1;
          xx.d = dst(RF_TEMP, t.index, mask_n(rows));
          xx.s[0] = sv(&t, rows);
          xx.s[1] = sv(&u, rows);
          xx.s[2] = sk(0);
          push(g, &xx, 0);
        }
        emit(g, OP_MAD, dst(RF_TEMP, u.index, mask_n(rows)), sv(&t, rows), sks(g, -2.0f), sks(g, 3.0f));
        emit2(g, OP_MUL, dst(RF_TEMP, u.index, mask_n(rows)), sv(&u, rows), sv(&t, rows));
        emit2(g, OP_MUL, d, sv(&u, rows), sv(&t, rows));
        break;
      }
      case BF_LENGTH:
        dot(g, r.index, 0, sv(&a[0], 4), sv(&a[0], 4), n0);
        emit_fn(g, FN_SQRT, d, sc(&r, 0), sk(0), 0);
        break;
      case BF_DISTANCE: {
        opnd t = new_temp(g, a[0].type);
        emit2(g, OP_SUB, dst(RF_TEMP, t.index, mask_n(n0)), sv(&a[0], n0), sv(&a[1], n0));
        dot(g, r.index, 0, sv(&t, 4), sv(&t, 4), n0);
        emit_fn(g, FN_SQRT, d, sc(&r, 0), sk(0), 0);
        break;
      }
      case BF_DOT: dot(g, r.index, 0, sv(&a[0], 4), sv(&a[1], 4), n0); break;
      case BF_CROSS: emit2(g, OP_XPD, d, sv(&a[0], 3), sv(&a[1], 3)); break;
      case BF_NORMALIZE:
        if (rows == 1) {
          emit_fn(g, FN_SIGN, d, sv(&a[0], 1), sk(0), 0);
        } else {
          opnd t = new_temp(g, ty(B_FLOAT, 1, 1));
          dot(g, t.index, 0, sv(&a[0], 4), sv(&a[0], 4), rows);
          emit1(g, OP_RSQ, dst(RF_TEMP, t.index, 1), sc(&t, 0));
          emit2(g, OP_MUL, d, sv(&a[0], rows), sc(&t, 0));
        }
        break;
      case BF_FTRANSFORM: {
        /* The modelview-projection matrix times gl_Vertex, as the fixed
         * functions do it. */
        opnd v = mk_opnd(RF_INPUT, SGL_VP_IN_POS, ty(B_FLOAT, 4, 1));
        for (i = 0; i < 4; i++) {
          sgl_param p;
          opnd row;
          memset(&p, 0, sizeof p);
          p.kind = P_STATE;
          p.state = S_MATRIX;
          p.a = M_MVP;
          p.k = MOD_NONE;
          p.row = (int16_t)i;
          row = mk_opnd(RF_PARAM, add_param(g, &p), ty(B_FLOAT, 4, 1));
          emit2(g, OP_DP4, dst(RF_TEMP, r.index, 1 << i), sv(&row, 4), sv(&v, 4));
        }
        break;
      }
      case BF_FACEFORWARD: {
        /* dot(Nref, I) < 0 ? N : -N. */
        opnd t = new_temp(g, ty(B_FLOAT, 1, 1));
        dot(g, t.index, 0, sv(&a[2], 4), sv(&a[1], 4), rows);
        emit2(g, OP_SLT, dst(RF_TEMP, t.index, 1), sc(&t, 0), sk(0));
        emit(g, OP_MAD, dst(RF_TEMP, t.index, 1), sc(&t, 0), sks(g, 2.0f), sks(g, -1.0f));
        emit2(g, OP_MUL, d, sv(&a[0], rows), sc(&t, 0));
        break;
      }
      case BF_REFLECT: {
        /* I - 2 dot(N, I) N. */
        opnd t = new_temp(g, ty(B_FLOAT, 1, 1));
        src_op nn = sv(&a[1], rows);
        dot(g, t.index, 0, sv(&a[1], 4), sv(&a[0], 4), rows);
        emit2(g, OP_ADD, dst(RF_TEMP, t.index, 1), sc(&t, 0), sc(&t, 0));
        nn.neg = 0xF;
        emit(g, OP_MAD, d, nn, sc(&t, 0), sv(&a[0], rows));
        break;
      }
      case BF_REFRACT: {
        /* k = 1 - eta^2 (1 - dot(N, I)^2); k < 0 ? 0 : eta I - (eta
         * dot(N, I) + sqrt(k)) N. */
        opnd t = new_temp(g, ty(B_FLOAT, 4, 1));
        src_op s, nn = sv(&a[1], rows);
        dot(g, t.index, 0, sv(&a[1], 4), sv(&a[0], 4), rows); /* t.x = d */
        s = sc(&t, 0);
        s.neg = 0xF;
        emit(g, OP_MAD, dst(RF_TEMP, t.index, 2), s, sc(&t, 0), sk(1));               /* t.y = 1 - d d */
        emit2(g, OP_MUL, dst(RF_TEMP, t.index, 4), sc(&a[2], 0), sc(&a[2], 0));      /* t.z = eta eta */
        s = sc(&t, 2);
        s.neg = 0xF;
        emit(g, OP_MAD, dst(RF_TEMP, t.index, 2), s, sc(&t, 1), sk(1));               /* t.y = k */
        emit2(g, OP_SGE, dst(RF_TEMP, t.index, 8), sc(&t, 1), sk(0));                /* t.w = k >= 0 */
        emit_fn(g, FN_SQRT, dst(RF_TEMP, t.index, 4), sc(&t, 1), sk(0), 0);          /* t.z = sqrt(k) */
        emit(g, OP_MAD, dst(RF_TEMP, t.index, 1), sc(&a[2], 0), sc(&t, 0), sc(&t, 2)); /* t.x = f */
        emit2(g, OP_MUL, d, sv(&a[0], rows), sc(&a[2], 0));
        nn.neg = 0xF;
        emit(g, OP_MAD, d, nn, sc(&t, 0), sv(&r, rows));
        emit2(g, OP_MUL, d, sv(&r, rows), sc(&t, 3));
        break;
      }
      case BF_MATRIXCOMPMULT: return per_comp(g, OP_MUL, a[0], a[1], n->type);
      case BF_TRANSPOSE: {
        /* Row k of column c of the result is row c of column k of the
         * argument: one component at a time. */
        int c, k;
        for (c = 0; c < n->type.cols; c++)
          for (k = 0; k < n->type.rows; k++) {
            src_op s = sreg(&a[0], k);
            s.swz[k] = (uint8_t)c;
            emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, 1 << k), s);
          }
        return r;
      }
      case BF_OUTERPRODUCT: {
        /* Column c of the result is the first vector times component c
         * of the second. */
        int c;
        for (c = 0; c < n->type.cols; c++)
          emit2(g, OP_MUL, dst(RF_TEMP, r.index + c, mask_n(n->type.rows)), sv(&a[0], n->type.rows), sc(&a[1], c));
        return r;
      }
      case BF_LESSTHAN: case BF_LESSTHANEQUAL: case BF_GREATERTHAN: case BF_GREATERTHANEQUAL: case BF_EQUAL:
      case BF_NOTEQUAL: {
        /* In the order of BF_LESSTHAN to BF_NOTEQUAL. An int compares
         * its bits; the uint comparison follows the int one. */
        static const int ops[6] = {OP_SLT, OP_SLE, OP_SGT, OP_SGE, OP_SEQ, OP_SNE};
        static const int iops[6] = {IOP_LT, IOP_LE, IOP_GT, IOP_GE, IOP_EQ, IOP_NE};
        int k = bf - BF_LESSTHAN;
        if (is_int_base(a[0].type.base))
          emit_iop(g, iops[k] + (a[0].type.base == B_UINT && k < 4), d, sv(&a[0], rows), sv(&a[1], rows));
        else
          emit2(g, ops[k], d, sv(&a[0], rows), sv(&a[1], rows));
        break;
      }
      case BF_ANY: case BF_ALL: {
        opnd t = new_temp(g, ty(B_FLOAT, 1, 1));
        dot(g, t.index, 0, sv(&a[0], 4), sk(1), n0);
        if (bf == BF_ANY)
          emit2(g, OP_SNE, d, sc(&t, 0), sk(0));
        else
          emit2(g, OP_SEQ, d, sc(&t, 0), sks(g, (GLfloat)n0));
        break;
      }
      case BF_NOT: emit2(g, OP_SEQ, d, sv(&a[0], rows), sk(0)); break;
      case BF_DFDX: case BF_DFDY: case BF_FWIDTH:
        if (!g->stage) {
          /* A vertex has no neighbors: the change is 0. */
          emit1(g, OP_MOV, d, sk(0));
        } else if (bf != BF_FWIDTH) {
          emit1(g, bf == BF_DFDX ? OP_DDX : OP_DDY, d, sv(&a[0], rows));
        } else {
          /* fwidth(p) = abs(dFdx(p)) + abs(dFdy(p)). */
          opnd t = new_temp(g, n->type);
          dst_op dt = dst(RF_TEMP, t.index, mask_n(rows));
          emit1(g, OP_DDX, d, sv(&a[0], rows));
          emit1(g, OP_DDY, dt, sv(&a[0], rows));
          emit1(g, OP_ABS, d, sv(&r, rows));
          emit1(g, OP_ABS, dt, sv(&t, rows));
          emit2(g, OP_ADD, d, sv(&r, rows), sv(&t, rows));
        }
        break;
      default: {
        /* noise1 to noise4: OP_NOISE of the n0 components of the
         * argument. */
        inst x;
        memset(&x, 0, sizeof x);
        x.op = OP_NOISE;
        x.unit = (uint8_t)n0;
        x.d = d;
        x.s[0] = sv(&a[0], n0);
        x.s[1] = x.s[2] = sk(0);
        push(g, &x, 0);
        break;
      }
    }
  }
  return r;
}

/* Gives the operand of expression n: the registers of a variable, or new
 * temporaries for a computed value. */
static opnd expr(gen *g, glsl_node *n) {
  opnd a, r;
  if (n->is_const && glsl_components(&n->type)) return const_opnd(g, n);
  switch (n->kind) {
    case N_VAR: case N_FIELD: case N_SWIZZLE: case N_INDEX: return place(g, n);
    case N_CALL: return call(g, n);
    case N_BUILTIN: return builtin(g, n);
    case N_CTOR: return construct(g, n);
    case N_UNARY: {
      int c, rows = comps(&n->type);
      a = value(g, n->a);
      r = new_temp(g, n->type);
      for (c = 0; c < n->type.cols; c++) {
        src_op s = n->type.cols > 1 ? sreg(&a, c) : sv(&a, rows);
        if (n->op == TK_MINUS && is_int_base(n->type.base)) {
          emit_iop(g, IOP_NEG, dst(RF_TEMP, r.index, mask_n(rows)), s, sk(0));
        } else if (n->op == TK_MINUS) {
          s.neg = 0xF;
          emit1(g, OP_MOV, dst(RF_TEMP, r.index + c, mask_n(rows)), s);
        } else if (n->op == TK_TILDE) {
          emit_iop(g, IOP_NOT, dst(RF_TEMP, r.index, mask_n(rows)), s, sk(0));
        } else {
          emit2(g, OP_SEQ, dst(RF_TEMP, r.index, 1), s, sk(0)); /* ! */
        }
      }
      return r;
    }
    case N_BINARY: return binary(g, n);
    case N_ASSIGN: return assign(g, n);
    case N_PREINC: case N_PREDEC: case N_POSTINC: case N_POSTDEC: return incdec(g, n);
    case N_AND: case N_OR: return logic(g, n);
    case N_COND: return cond_expr(g, n);
    case N_SEQ:
      effect(g, n->a);
      return expr(g, n->b);
    default:
      link_error(g->L, "internal error: expression %d", n->kind);
      return new_temp(g, n->type);
  }
}

/* ---- Statements ---- */

/* Adds the code of a declaration: the registers of the variable and its
 * first value. */
static void declare(gen *g, glsl_node *n) {
  glsl_symbol *s = n->sym;
  if (s->depth == 0) {
    bind_global(g, s);
  } else if (!s->has_value) {
    opnd o = new_temp(g, s->type);
    s->file = o.file;
    s->index = o.index;
    s->gen = g->pass;
  }
  if (n->a && !s->has_value) {
    int mark = g->top;
    store_new(g, var_opnd(g, s), value(g, n->a), mark);
    g->top = mark;
  }
}

static void stmt(gen *g, glsl_node *n);

/* GLSL 1.30: adds the code of switch statement n. The value is compared
 * with each case label in order; the first that is equal (or default)
 * goes to its place in the block, and the statements go on to the next
 * labels until a break. */
static void switch_stmt(gen *g, glsl_node *n) {
  opnd v = value(g, n->a);
  glsl_node *s;
  loop lp;
  int ncase = 0, k, dflt = -1, *jumps, j;
  for (s = n->b->list; s; s = s->next)
    if (s->kind == N_CASE) ncase++;
  jumps = (int *)lalloc(g->L, (size_t)(ncase ? ncase : 1) * sizeof *jumps);
  if (!jumps) return;
  /* The tests: a jump to each label whose value is equal. */
  for (s = n->b->list, k = 0; s; s = s->next) {
    opnd t;
    if (s->kind != N_CASE) continue;
    if (!s->a) {
      dflt = k++;
      continue;
    }
    t = new_temp(g, ty(B_BOOL, 1, 1));
    {
      opnd c = value(g, s->a);
      emit_iop(g, IOP_NE, dst(RF_TEMP, t.index, 1), sc(&v, 0), sc(&c, 0));
    }
    jumps[k++] = emit_jump(g, OP_JZ, &t);
  }
  /* No label is equal: default, or the end. */
  j = emit_jump(g, OP_JMP, NULL);
  memset(&lp, 0, sizeof lp);
  lp.is_switch = 1;
  lp.outer = g->loop;
  g->loop = &lp;
  for (s = n->b->list, k = 0; s; s = s->next) {
    if (s->kind == N_CASE) {
      if (k == dflt) {
        patch_here(g, j);
        j = -1;
      } else {
        patch_here(g, jumps[k]);
      }
      k++;
      continue;
    }
    stmt(g, s);
  }
  g->loop = lp.outer;
  if (j >= 0) patch_here(g, j);
  patch_list(g, lp.breaks, g->ncode);
}

/* Adds the code of statement n. */
static void stmt(gen *g, glsl_node *n) {
  int mark = g->top, j1, j2, top;
  loop lp;
  if (!n) return;
  switch (n->kind) {
    case N_DECL: declare(g, n); return; /* its registers stay to the end of the block */
    case N_EXPR: effect(g, n->a); break;
    case N_BLOCK: {
      glsl_node *s;
      for (s = n->list; s; s = s->next) stmt(g, s);
      break;
    }
    case N_IF:
      if (n->a->is_const) {
        /* A constant condition: only one branch. */
        if (n->a->value[0] != 0.0f)
          stmt(g, n->b);
        else
          stmt(g, n->c);
        break;
      }
      {
        opnd c = value(g, n->a);
        j1 = emit_jump(g, OP_JZ, &c);
      }
      g->top = mark;
      stmt(g, n->b);
      if (n->c) {
        j2 = emit_jump(g, OP_JMP, NULL);
        patch_here(g, j1);
        stmt(g, n->c);
        patch_here(g, j2);
      } else {
        patch_here(g, j1);
      }
      break;
    case N_WHILE: case N_FOR: case N_DO:
      memset(&lp, 0, sizeof lp);
      lp.outer = g->loop;
      if (n->kind == N_FOR && n->c) {
        /* The declarations of the loop stay to its end. */
        glsl_node *s;
        if (n->c->kind == N_BLOCK)
          for (s = n->c->list; s; s = s->next) stmt(g, s);
        else
          stmt(g, n->c);
      }
      top = g->ncode;
      j1 = -1;
      if (n->kind != N_DO && n->a) {
        /* The registers of the condition stay: it can declare a
         * variable. */
        opnd c = value(g, n->a);
        j1 = emit_jump(g, OP_JZ, &c);
      }
      g->loop = &lp;
      stmt(g, n->b);
      g->loop = lp.outer;
      patch_list(g, lp.conts, g->ncode);
      {
        int m2 = g->top;
        if (n->kind == N_FOR && n->d) effect(g, n->d);
        if (n->kind == N_DO) {
          opnd c = value(g, n->a);
          j1 = emit_jump(g, OP_JZ, &c);
        }
        g->top = m2;
      }
      j2 = emit_jump(g, OP_JMP, NULL);
      g->code[j2].d.index = (int16_t)top;
      if (top > g->label) g->label = top;
      if (j1 >= 0) patch_here(g, j1);
      patch_list(g, lp.breaks, g->ncode);
      break;
    case N_SWITCH: switch_stmt(g, n); break;
    case N_CASE: break; /* switch_stmt places the labels */
    case N_BREAK: add_patch(g, &g->loop->breaks, emit_jump(g, OP_JMP, NULL)); break;
    case N_CONTINUE: {
      /* A switch is not a loop for continue. */
      loop *l = g->loop;
      while (l && l->is_switch) l = l->outer;
      if (l) add_patch(g, &l->conts, emit_jump(g, OP_JMP, NULL));
      break;
    }
    case N_RETURN:
      if (n->a) {
        opnd v = value(g, n->a);
        if (g->frame->has_result) store(g, g->frame->result, v);
      }
      add_patch(g, &g->frame->returns, emit_jump(g, OP_JMP, NULL));
      break;
    case N_DISCARD: {
      src_op s = sk(1);
      s.neg = 0xF;
      emit1(g, OP_KIL, dst(RF_NONE, 0, 0), s);
      break;
    }
    default: break;
  }
  g->top = mark;
}

/* ---- One stage ---- */

/* Gives the main function of the shaders of the stage, or NULL after
 * an error. */
static glsl_symbol *find_main(gen *g) {
  glsl_symbol *m = NULL, *s;
  int u;
  for (u = 0; u < g->nunits; u++)
    for (s = g->units[u]->globals; s && s != g->units[u]->builtins; s = s->next)
      if (s->kind == SYM_FUNC && s->body && strcmp(s->name, "main") == 0) {
        if (m) link_error(g->L, "main is defined two times in the %s shaders", g->stage ? "fragment" : "vertex");
        m = s;
      }
  if (!m) link_error(g->L, "the %s shaders have no main function", g->stage ? "fragment" : "vertex");
  return m;
}

/* Makes the program of a stage from its shaders. Gives NULL after an
 * error. */
static sgl_program *gen_stage(linker *L, int stage, glsl_unit **units, int nunits) {
  static int pass_counter = 0;
  gen g;
  glsl_symbol *m;
  sgl_program *p = NULL;
  int u, i, fd = 0, fc = 0;
  output *o;
  memset(&g, 0, sizeof g);
  g.L = L;
  g.stage = stage;
  g.units = units;
  g.nunits = nunits;
  g.pass = ++pass_counter;
  if (g.pass <= 0) g.pass = pass_counter = 1;
  m = find_main(&g);
  if (!m) return NULL;
  /* The global variables that the shaders use. */
  for (u = 0; u < nunits; u++) {
    glsl_symbol *s;
    find_globals(&g, units[u]->inits);
    for (s = units[u]->globals; s && s != units[u]->builtins; s = s->next)
      if (s->kind == SYM_FUNC && s->body) find_globals(&g, s->body);
  }
  {
    gvar *v;
    for (v = g.globals; v; v = v->next) {
      if (v->builtin == BV_FRAGDATA) fd = 1;
      if (v->builtin == BV_FRAGCOLOR) fc = 1;
    }
    if (fd && fc) link_error(L, "a fragment shader cannot write both gl_FragColor and gl_FragData");
  }
  /* The first values of the globals, then main. */
  for (u = 0; u < nunits; u++) {
    glsl_node *d;
    for (d = units[u]->inits; d; d = d->next)
      if (d->a) stmt(&g, d);
  }
  {
    frame fr;
    memset(&fr, 0, sizeof fr);
    g.frame = &fr;
    m->gen = -1;
    stmt(&g, m->body);
    m->gen = 0;
    g.frame = NULL;
    patch_list(&g, fr.returns, g.ncode);
  }
  /* The outputs. */
  for (o = g.outputs; o; o = o->next) {
    opnd t = mk_opnd(RF_TEMP, o->temp, ty(B_FLOAT, 4, 1));
    for (i = 0; i < o->regs; i++) {
      src_op s = sreg(&t, i);
      if (o->from >= 0) s = sc(&t, o->from);
      emit1(&g, OP_MOV, dst(RF_OUTPUT, o->out + i, o->mask), s);
    }
  }
  if (L->errors) goto done;
  p = sgl_program_new_glsl(stage ? GL_FRAGMENT_PROGRAM_ARB : GL_VERTEX_PROGRAM_ARB);
  if (!p) {
    link_error(L, "out of memory");
    goto done;
  }
  /* The prologue, then the code: the jumps move. */
  p->ncode = g.npro + g.ncode;
  p->code = (inst *)malloc((size_t)(p->ncode ? p->ncode : 1) * sizeof(inst));
  p->nparams = g.nparams;
  p->params = g.params;
  g.params = NULL;
  p->pv = (GLfloat(*)[4])calloc((size_t)(g.nparams ? g.nparams : 1), sizeof *p->pv);
  if (!p->code || !p->pv) {
    link_error(L, "out of memory");
    sgl_program_unref(p);
    p = NULL;
    goto done;
  }
  if (g.npro) memcpy(p->code, g.pro, (size_t)g.npro * sizeof(inst));
  if (g.ncode) memcpy(p->code + g.npro, g.code, (size_t)g.ncode * sizeof(inst));
  for (i = 0; i < p->ncode; i++) {
    inst *x = &p->code[i];
    int k;
    if (x->op == OP_JMP || x->op == OP_JZ) x->d.index = (int16_t)(x->d.index + g.npro);
    if (x->op == OP_DDX || x->op == OP_DDY) p->derivs = 1;
    if (x->d.file == RF_OUTPUT) p->outputs |= 1u << x->d.index;
    for (k = 0; k < 3; k++)
      if (x->s[k].file == RF_INPUT && x->s[k].index < ATTR_BASE) p->inputs |= 1u << x->s[k].index;
  }
  /* The lanes of the neighbors run up to the last OP_DDX or OP_DDY, and
   * up to each jump after it to an instruction before it (a loop). */
  if (p->derivs) {
    int changed = 1;
    for (i = 0; i < p->ncode; i++)
      if (p->code[i].op == OP_DDX || p->code[i].op == OP_DDY) p->deriv_end = i;
    while (changed) {
      changed = 0;
      for (i = p->deriv_end + 1; i < p->ncode; i++) {
        const inst *x = &p->code[i];
        if ((x->op == OP_JMP || x->op == OP_JZ) && x->d.index <= p->deriv_end) {
          p->deriv_end = i;
          changed = 1;
        }
      }
    }
  }
  p->ntemps = g.maxtemps;
  p->samplers = g.samplers;
  for (i = 0; i < g.samplers; i++) p->sampler_unit[i] = 0;
  p->valid = 1;
done:
  free(g.code);
  free(g.pro);
  free(g.params);
  return p;
}

/* ---- The program ---- */

/* Gives the locations of the attributes, and puts them in the code of
 * vertex program p. */
static void place_attribs(linker *L, sgl_program *p, const glsl_binding *b) {
  static const int order[] = {1, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 2, 3, 4, 5};
  unsigned taken = p->inputs, conv = p->inputs;
  astore *a;
  int i;
  /* The bindings of glBindAttribLocation first. */
  for (a = L->attribs; a; a = a->next) {
    const glsl_binding *x;
    for (x = b; x; x = x->next)
      if (strcmp(x->name, a->name) == 0) break;
    if (x) {
      int n = a->type.cols;
      unsigned bits = ((1u << n) - 1u) << x->index;
      if (x->index + n > SGL_MAX_VERTEX_ATTRIBS) {
        link_error(L, "attribute '%s' does not fit at location %d", a->name, x->index);
        continue;
      }
      if (bits & conv)
        link_error(L, "attribute '%s' is bound to the location of a built-in attribute that the shader uses",
                   a->name);
      a->location = x->index;
      taken |= bits;
    }
  }
  for (a = L->attribs; a; a = a->next) {
    int n = a->type.cols;
    if (a->location >= 0) continue;
    for (i = 0; i < (int)(sizeof order / sizeof order[0]); i++) {
      int at = order[i];
      unsigned bits = ((1u << n) - 1u) << at;
      if (at + n <= SGL_MAX_VERTEX_ATTRIBS && !(taken & bits)) {
        a->location = at;
        taken |= bits;
        break;
      }
    }
    if (a->location < 0) link_error(L, "no location is free for attribute '%s'", a->name);
  }
  if (L->errors) return;
  /* GLSL 1.30: the int and uint attributes, which sgl_program_inputs
   * converts to bits. */
  for (a = L->attribs; a; a = a->next) {
    if (a->type.base == B_INT) p->int_inputs |= 1u << a->location;
    if (a->type.base == B_UINT) p->uint_inputs |= 1u << a->location;
  }
  for (i = 0; i < p->ncode; i++) {
    int k;
    for (k = 0; k < 3; k++) {
      src_op *s = &p->code[i].s[k];
      if (s->file == RF_INPUT && s->index >= ATTR_BASE) {
        int id = (s->index - ATTR_BASE) / 4, col = (s->index - ATTR_BASE) % 4;
        for (a = L->attribs; a && a->id != id; a = a->next) {
        }
        if (a) s->index = (int16_t)(a->location + col);
        p->inputs |= 1u << s->index;
      }
    }
  }
}

/* A growing list of uniforms. */
typedef struct ulist {
  glsl_uniform *u;
  int n, cap, locations;
} ulist;

/* Adds the uniforms of a value of type t at name, at registers reg (or
 * sampler slots) of each stage. */
static void flatten(linker *L, ulist *l, const char *name, const glsl_type *t, const int param[2],
                    const int sampler[2]) {
  char buf[256];
  int i, s;
  if (t->base == B_STRUCT) {
    int n = t->array ? t->array : 1, e;
    for (e = 0; e < n; e++)
      for (i = 0; i < t->st->n; i++) {
        int p2[2];
        const glsl_member *m = &t->st->m[i];
        for (s = 0; s < 2; s++) p2[s] = param[s] < 0 ? -1 : param[s] + e * t->st->regs + m->reg;
        if (t->array)
          snprintf(buf, sizeof buf, "%s[%d].%s", name, e, m->name);
        else
          snprintf(buf, sizeof buf, "%s.%s", name, m->name);
        flatten(L, l, buf, &m->type, p2, sampler);
      }
    return;
  }
  if (l->n == l->cap) {
    int nc = l->cap ? l->cap * 2 : 16;
    glsl_uniform *q = (glsl_uniform *)realloc(l->u, (size_t)nc * sizeof *q);
    if (!q) {
      link_error(L, "out of memory");
      return;
    }
    l->u = q;
    l->cap = nc;
  }
  {
    glsl_uniform *u = &l->u[l->n];
    size_t len = strlen(name);
    memset(u, 0, sizeof *u);
    u->name = (char *)malloc(len + 1);
    if (!u->name) {
      link_error(L, "out of memory");
      return;
    }
    memcpy(u->name, name, len + 1);
    u->type = *t;
    u->type.array = 0;
    u->size = t->array ? t->array : 1;
    u->location = l->locations;
    for (s = 0; s < 2; s++) {
      u->param[s] = param[s];
      u->sampler[s] = sampler[s];
    }
    l->locations += u->size;
    l->n++;
  }
}

/* GLSL 1.30: gives each "out" variable of the fragment shaders
 * fs[0..nfs-1] its draw buffers: the binding of glBindFragDataLocation,
 * else the first free draw buffers in the order of the declarations. */
static void place_fragouts(linker *L, glsl_unit **fs, int nfs, const glsl_binding *bindings) {
  unsigned used = 0;
  int pass, u;
  for (pass = 0; pass < 2; pass++)
    for (u = 0; u < nfs; u++) {
      glsl_symbol *list[64], *s;
      int n = 0, i;
      /* The globals are in the reverse order of the declarations. */
      for (s = fs[u]->globals; s && s != fs[u]->builtins; s = s->next)
        if (s->kind == SYM_VAR && s->qual == Q_FRAGOUT && n < 64) list[n++] = s;
      for (i = n - 1; i >= 0; i--) {
        const glsl_binding *b;
        fstore *f;
        int size, loc = -1, k;
        s = list[i];
        for (f = L->fragouts; f; f = f->next)
          if (strcmp(f->name, s->name) == 0) break;
        if (f) continue;
        for (b = bindings; b; b = b->next)
          if (strcmp(b->name, s->name) == 0) loc = b->index;
        /* The bound variables first, then the others. */
        if ((pass == 0) != (loc >= 0)) continue;
        size = s->type.array ? s->type.array : 1;
        if (loc < 0)
          for (loc = 0; loc + size <= SGL_MAX_DRAW_BUFFERS && (used >> loc) & ((1u << size) - 1u); loc++) {
          }
        if (loc + size > SGL_MAX_DRAW_BUFFERS) {
          link_error(L, "fragment output '%s' needs more than %d draw buffers", s->name, SGL_MAX_DRAW_BUFFERS);
          return;
        }
        for (k = 0; k < size; k++)
          if (used & (1u << (loc + k))) link_error(L, "two fragment outputs use draw buffer %d", loc + k);
        used |= ((1u << size) - 1u) << loc;
        f = (fstore *)lalloc(L, sizeof *f);
        if (!f) return;
        f->name = s->name;
        f->type = s->type;
        f->location = loc;
        f->next = L->fragouts;
        L->fragouts = f;
      }
    }
}

/* Gives the varying of the vertex shaders vs[0..nvs-1] with name, or
 * NULL. */
static const glsl_symbol *vertex_varying(glsl_unit **vs, int nvs, const char *name) {
  int u;
  for (u = 0; u < nvs; u++) {
    const glsl_symbol *s;
    for (s = vs[u]->globals; s && s != vs[u]->builtins; s = s->next)
      if (s->kind == SYM_VAR && s->qual == Q_VARYING && strcmp(s->name, name) == 0) return s;
  }
  return NULL;
}

/* Finds the output registers of the transform feedback varying name
 * ("v", "v[2]" or a built-in output such as "gl_Position") in x. A user
 * varying that the fragment shader does not read gets slots here, so
 * that the vertex stage writes it. Gives 0 with a link error. */
static int xfb_varying(linker *L, glsl_unit **vs, int nvs, const char *name, sgl_xfb_varying *x) {
  /* The built-in outputs of the vertex shader. */
  static const struct {
    const char *name;
    int reg, size, comps;
  } builtins[] = {
      {"gl_Position", SGL_VP_OUT_HPOS, 1, 4},         {"gl_PointSize", SGL_VP_OUT_PSIZ, 1, 1},
      {"gl_ClipVertex", SGL_VP_OUT_CLIPV, 1, 4},      {"gl_FrontColor", SGL_VP_OUT_COL0, 1, 4},
      {"gl_BackColor", SGL_VP_OUT_BFC0, 1, 4},        {"gl_FrontSecondaryColor", SGL_VP_OUT_COL1, 1, 4},
      {"gl_BackSecondaryColor", SGL_VP_OUT_BFC1, 1, 4}, {"gl_FogFragCoord", SGL_VP_OUT_FOGC, 1, 1},
      {"gl_TexCoord", SGL_VP_OUT_TEX0, SGL_MAX_TEXTURE_UNITS, 4},
  };
  char base[256];
  const char *br = strchr(name, '[');
  size_t len = br ? (size_t)(br - name) : strlen(name);
  int index = -1, i, size, per;
  glsl_type t;
  if (len >= sizeof base) len = sizeof base - 1;
  memcpy(base, name, len);
  base[len] = 0;
  if (br) {
    char *end;
    long k = strtol(br + 1, &end, 10);
    if (end == br + 1 || strcmp(end, "]") != 0 || k < 0) {
      link_error(L, "the transform feedback varying '%s' is not correct", name);
      return 0;
    }
    index = (int)k;
  }
  for (i = 0; i < (int)(sizeof builtins / sizeof builtins[0]); i++)
    if (strcmp(base, builtins[i].name) == 0) break;
  if (i < (int)(sizeof builtins / sizeof builtins[0])) {
    t = ty(B_FLOAT, (unsigned char)builtins[i].comps, 1);
    x->reg = builtins[i].reg;
    size = builtins[i].size;
    per = 1;
    if (size > 1) t.array = size;
  } else {
    const glsl_symbol *s = vertex_varying(vs, nvs, base);
    vstore *v;
    if (!s) {
      link_error(L, "the transform feedback varying '%s' is not in the vertex shader", name);
      return 0;
    }
    v = find_varying(L, base);
    if (!v && !(v = new_varying(L, s->name, &s->type, s->interp))) return 0;
    t = s->type;
    x->reg = SGL_VP_OUT_VAR0 + v->slot;
    size = t.array ? t.array : 1;
    t.array = 0;
    per = glsl_regs(&t);
    if (size > 1) t.array = size;
  }
  if (index >= 0 && (!t.array || index >= t.array)) {
    link_error(L, "the transform feedback varying '%s' is not an element of an array", name);
    return 0;
  }
  if (index >= 0) {
    x->reg += index * per;
    size = 1;
  }
  t.array = 0;
  x->type = glsl_type_enum(&t);
  x->size = size;
  x->nregs = size * per;
  x->comps = t.rows;
  x->name = (char *)malloc(strlen(name) + 1);
  if (!x->name) {
    link_error(L, "out of memory");
    return 0;
  }
  strcpy(x->name, name);
  return 1;
}

/* Finds the varyings of the transform feedback request r in out, and
 * checks the limits of OpenGL 3.0. */
static void link_xfb(linker *L, glsl_unit **vs, int nvs, const glsl_xfb_request *r, glsl_linked *out) {
  int i, k, total = 0;
  if (!r || !r->n) return;
  if (!nvs) {
    link_error(L, "transform feedback needs a vertex shader");
    return;
  }
  out->xfb = (sgl_xfb_varying *)calloc((size_t)r->n, sizeof *out->xfb);
  if (!out->xfb) {
    link_error(L, "out of memory");
    return;
  }
  out->xfb_separate = r->separate;
  for (i = 0; i < r->n && !L->errors; i++) {
    sgl_xfb_varying *x = &out->xfb[i];
    for (k = 0; k < i; k++)
      if (strcmp(r->names[k], r->names[i]) == 0) link_error(L, "the transform feedback varying '%s' is two times in the list", r->names[i]);
    if (L->errors || !xfb_varying(L, vs, nvs, r->names[i], x)) break;
    out->nxfb++;
    total += x->nregs * x->comps;
    if (r->separate && x->nregs * x->comps > SGL_MAX_XFB_SEPARATE_COMPONENTS)
      link_error(L, "the transform feedback varying '%s' has more than %d components", x->name,
                 SGL_MAX_XFB_SEPARATE_COMPONENTS);
  }
  if (!r->separate && total > SGL_MAX_XFB_INTERLEAVED_COMPONENTS)
    link_error(L, "the transform feedback varyings have more than %d components", SGL_MAX_XFB_INTERLEAVED_COMPONENTS);
}

/* Links a program (see glsl.h). */
int glsl_link(glsl_unit **vs, int nvs, glsl_unit **fs, int nfs, const glsl_link_opts *o, glsl_linked *out,
              sgl_strbuf *log) {
  linker L;
  int ok = 0;
  memset(out, 0, sizeof *out);
  memset(&L, 0, sizeof L);
  L.log = log;
  if (!nvs && !nfs) {
    link_error(&L, "the program has no shaders");
    return 0;
  }
  /* The fragment stage first: it gives the slots of the varyings. */
  if (nfs) place_fragouts(&L, fs, nfs, o->fragdata);
  if (nfs && !L.errors) out->prog[1] = gen_stage(&L, 1, fs, nfs);
  if (L.builtin_out && L.fragouts)
    link_error(&L, "a fragment shader cannot write gl_FragColor or gl_FragData and an 'out' variable");
  /* The varyings of transform feedback get their slots before the
   * vertex stage writes the varyings. */
  if (!L.errors) link_xfb(&L, vs, nvs, o->xfb, out);
  if (nvs && !L.errors) out->prog[0] = gen_stage(&L, 0, vs, nvs);
  if (!L.errors && nvs && nfs) {
    /* Each varying that the fragment shader reads must come from the
     * vertex shader. */
    vstore *v;
    for (v = L.varyings; v; v = v->next)
      if (!vertex_varying(vs, nvs, v->name)) link_error(&L, "varying '%s' is not in the vertex shader", v->name);
  }
  if (!L.errors && out->prog[0]) place_attribs(&L, out->prog[0], o->attribs);
  if (!L.errors && out->prog[1]) {
    /* GLSL 1.30: the interpolation of the varying slots. */
    vstore *v;
    for (v = L.varyings; v; v = v->next) {
      unsigned bits = ((1u << glsl_regs(&v->type)) - 1u) << v->slot;
      if (v->interp == INTERP_FLAT) out->prog[1]->var_flat |= bits;
      if (v->interp == INTERP_NOPERSPECTIVE) out->prog[1]->var_noperspective |= bits;
    }
  }
  if (!L.errors && L.fragouts) {
    fstore *f;
    int n = 0;
    for (f = L.fragouts; f; f = f->next) n++;
    out->fragouts = (glsl_attrib *)calloc((size_t)n, sizeof *out->fragouts);
    if (!out->fragouts) link_error(&L, "out of memory");
    for (f = L.fragouts; f && out->fragouts; f = f->next) {
      glsl_attrib *x = &out->fragouts[out->nfragouts++];
      x->name = (char *)malloc(strlen(f->name) + 1);
      if (x->name) strcpy(x->name, f->name);
      x->type = f->type;
      x->location = f->location;
    }
  }
  if (!L.errors) {
    ulist l;
    ustore *u;
    astore *a;
    int n = 0, i;
    memset(&l, 0, sizeof l);
    /* The uniforms in the order of their declarations. */
    for (u = L.uniforms; u; u = u->next) n++;
    for (i = n - 1; i >= 0; i--) {
      int k = 0;
      for (u = L.uniforms; k < i; u = u->next) k++;
      flatten(&L, &l, u->name, &u->type, u->param, u->sampler);
    }
    out->uniforms = l.u;
    out->nuniforms = l.n;
    out->nlocations = l.locations;
    out->attribs = (glsl_attrib *)calloc((size_t)(L.nattribs ? L.nattribs : 1), sizeof *out->attribs);
    if (!out->attribs) link_error(&L, "out of memory");
    for (a = L.attribs; a && out->attribs; a = a->next) {
      glsl_attrib *x = &out->attribs[out->nattribs++];
      size_t len = strlen(a->name);
      x->name = (char *)malloc(len + 1);
      if (x->name) memcpy(x->name, a->name, len + 1);
      x->type = a->type;
      x->location = a->location;
    }
  }
  ok = !L.errors;
  if (!ok) glsl_linked_free(out);
  glsl_arena_free(&L.arena);
  return ok;
}

/* Frees the result of a link. */
void glsl_linked_free(glsl_linked *l) {
  int i;
  for (i = 0; i < 2; i++)
    if (l->prog[i]) sgl_program_unref(l->prog[i]);
  for (i = 0; i < l->nuniforms; i++) free(l->uniforms[i].name);
  free(l->uniforms);
  for (i = 0; i < l->nattribs; i++) free(l->attribs[i].name);
  free(l->attribs);
  for (i = 0; i < l->nxfb; i++) free(l->xfb[i].name);
  free(l->xfb);
  for (i = 0; i < l->nfragouts; i++) free(l->fragouts[i].name);
  free(l->fragouts);
  memset(l, 0, sizeof *l);
}
