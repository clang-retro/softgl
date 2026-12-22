/* glslpp.c - the lexer and the preprocessor of the GLSL 1.10 compiler
 * of the software OpenGL (see glsl.h).
 *
 * The lexer changes the text into tokens, with a TK_NEWLINE token at
 * the end of each line. The preprocessor then does the directives
 * (#define, #undef, #if, #ifdef, #ifndef, #elif, #else, #endif,
 * #error, #pragma, #extension, #version and #line) and expands the
 * macros. GLSL 1.10 has no # and ## operators.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glsl.h"

/* ---- Memory ---- */

/* A block of an arena. */
typedef struct glsl_block {
  struct glsl_block *next;
  size_t used, size;
  /* The memory follows, aligned for any type. */
} glsl_block;

#define BLOCK_HEADER ((sizeof(glsl_block) + 15) & ~(size_t)15)

/* Gives n bytes of zeroed memory from arena a, or NULL (and sets
 * a->fail) when there is no memory. */
void *glsl_alloc(glsl_arena *a, size_t n) {
  glsl_block *b = a->first;
  n = (n + 15) & ~(size_t)15;
  if (!b || b->used + n > b->size) {
    size_t size = n > 16384 ? n : 16384;
    b = (glsl_block *)malloc(BLOCK_HEADER + size);
    if (!b) {
      a->fail = 1;
      return NULL;
    }
    b->next = a->first;
    b->used = 0;
    b->size = size;
    a->first = b;
  }
  {
    char *p = (char *)b + BLOCK_HEADER + b->used;
    b->used += n;
    memset(p, 0, n);
    return p;
  }
}

/* Gives a copy of the n characters of s, with a 0 at the end. */
char *glsl_strdup(glsl_arena *a, const char *s, size_t n) {
  char *d = (char *)glsl_alloc(a, n + 1);
  if (d) {
    memcpy(d, s, n);
    d[n] = 0;
  }
  return d;
}

/* Frees all the memory of arena a. */
void glsl_arena_free(glsl_arena *a) {
  glsl_block *b = a->first;
  while (b) {
    glsl_block *n = b->next;
    free(b);
    b = n;
  }
  a->first = NULL;
}

/* Writes a message of kind ("ERROR" or "WARNING") at line to the log,
 * in the form "ERROR: 0:12: text". line 0 gives no line. */
void glsl_log(sgl_strbuf *log, const char *kind, int line, const char *fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (line > 0)
    sgl_strbuf_printf(log, "%s: 0:%d: %s\n", kind, line, buf);
  else
    sgl_strbuf_printf(log, "%s: %s\n", kind, buf);
}

/* ---- The lexer ---- */

/* The punctuation, longest first, with its token. */
static const struct {
  const char *text;
  int kind;
} punct[] = {
    {"<<=", TK_SHL_ASSIGN}, {">>=", TK_SHR_ASSIGN}, {"++", TK_INC}, {"--", TK_DEC}, {"<=", TK_LE},
    {">=", TK_GE}, {"==", TK_EQ}, {"!=", TK_NE}, {"&&", TK_AND}, {"||", TK_OR}, {"^^", TK_XOR},
    {"<<", TK_SHL}, {">>", TK_SHR}, {"+=", TK_ADD_ASSIGN}, {"-=", TK_SUB_ASSIGN},
    {"*=", TK_MUL_ASSIGN}, {"/=", TK_DIV_ASSIGN}, {"%=", TK_MOD_ASSIGN}, {"&=", TK_AND_ASSIGN},
    {"^=", TK_XOR_ASSIGN}, {"|=", TK_OR_ASSIGN}, {"(", TK_LPAREN}, {")", TK_RPAREN},
    {"[", TK_LBRACKET}, {"]", TK_RBRACKET}, {"{", TK_LBRACE}, {"}", TK_RBRACE}, {".", TK_DOT},
    {",", TK_COMMA}, {":", TK_COLON}, {";", TK_SEMI}, {"?", TK_QUESTION}, {"+", TK_PLUS},
    {"-", TK_MINUS}, {"*", TK_STAR}, {"/", TK_SLASH}, {"%", TK_PERCENT}, {"!", TK_BANG},
    {"~", TK_TILDE}, {"<", TK_LT}, {">", TK_GT}, {"&", TK_AMP}, {"|", TK_BAR}, {"^", TK_CARET},
    {"=", TK_ASSIGN}, {"#", TK_HASH},
};

/* A list of tokens that grows. */
typedef struct toklist {
  glsl_token *t;
  int n, cap;
  int fail;
} toklist;

/* Adds token t to list l. */
static void push(toklist *l, const glsl_token *t) {
  if (l->fail) return;
  if (l->n == l->cap) {
    int cap = l->cap ? l->cap * 2 : 256;
    glsl_token *n = (glsl_token *)realloc(l->t, (size_t)cap * sizeof *n);
    if (!n) {
      l->fail = 1;
      return;
    }
    l->t = n;
    l->cap = cap;
  }
  l->t[l->n++] = *t;
}

/* Changes the text src into tokens in out, with TK_NEWLINE at each end
 * of a line and TK_EOF at the end. Comments become spaces. Gives 0 on
 * an error. */
static int lex(glsl_arena *a, const char *src, toklist *out, sgl_strbuf *log) {
  const char *p = src;
  int line = 1, ok = 1, space = 0;
  glsl_token t;
  while (*p) {
    memset(&t, 0, sizeof t);
    t.line = line;
    t.space = space;
    space = 1;
    if (*p == '\n') {
      t.kind = TK_NEWLINE;
      push(out, &t);
      line++;
      p++;
      continue;
    }
    if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\f' || *p == '\v') {
      p++;
      continue;
    }
    if (p[0] == '/' && p[1] == '/') {
      while (*p && *p != '\n') p++;
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      p += 2;
      while (*p && !(p[0] == '*' && p[1] == '/')) {
        if (*p == '\n') {
          /* Keep the lines for the line numbers. */
          t.kind = TK_NEWLINE;
          t.line = line;
          push(out, &t);
          line++;
        }
        p++;
      }
      if (!*p) {
        glsl_log(log, "ERROR", line, "comment does not end");
        return 0;
      }
      p += 2;
      continue;
    }
    space = 0;
    if (isalpha((unsigned char)*p) || *p == '_') {
      const char *s = p;
      while (isalnum((unsigned char)*p) || *p == '_') p++;
      t.kind = TK_IDENT;
      t.text = glsl_strdup(a, s, (size_t)(p - s));
      push(out, &t);
      continue;
    }
    if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
      const char *s = p;
      int is_float = 0;
      if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        if (!isxdigit((unsigned char)*p)) ok = 0;
        while (isxdigit((unsigned char)*p)) p++;
      } else {
        while (isdigit((unsigned char)*p)) p++;
        if (*p == '.') {
          is_float = 1;
          p++;
          while (isdigit((unsigned char)*p)) p++;
        }
        if (*p == 'e' || *p == 'E') {
          const char *e = p + 1;
          if (*e == '+' || *e == '-') e++;
          if (isdigit((unsigned char)*e)) {
            is_float = 1;
            p = e;
            while (isdigit((unsigned char)*p)) p++;
          }
        }
      }
      t.text = glsl_strdup(a, s, (size_t)(p - s));
      if (!t.text) return 0;
      /* GLSL 1.20: the suffix f of a float. GLSL 1.30: the suffix u of
       * an unsigned int. The parser checks the version. */
      if (is_float && (*p == 'f' || *p == 'F'))
        p++;
      else if (!is_float && (*p == 'u' || *p == 'U') && !isalnum((unsigned char)p[1]) && p[1] != '_') {
        t.is_uint = 1;
        p++;
      }
      if (is_float) {
        t.kind = TK_FLOATCONST;
        t.fval = strtod(t.text, NULL);
      } else {
        char *end;
        unsigned long v = strtoul(t.text, &end, 0);
        t.kind = TK_INTCONST;
        t.ival = (long)v;
        /* A 0 at the start is octal: 8 and 9 are not octal digits. */
        if (*end) ok = 0;
      }
      if (!ok) {
        glsl_log(log, "ERROR", line, "bad number '%s'", t.text);
        return 0;
      }
      if (isalpha((unsigned char)*p) || *p == '_') {
        glsl_log(log, "ERROR", line, "bad suffix of a number");
        return 0;
      }
      push(out, &t);
      continue;
    }
    {
      size_t i;
      for (i = 0; i < sizeof punct / sizeof punct[0]; i++) {
        size_t n = strlen(punct[i].text);
        if (strncmp(p, punct[i].text, n) == 0) {
          t.kind = punct[i].kind;
          p += n;
          break;
        }
      }
      if (i == sizeof punct / sizeof punct[0]) {
        t.kind = TK_OTHER;
        t.text = glsl_strdup(a, p, 1);
        p++;
      }
      push(out, &t);
    }
  }
  memset(&t, 0, sizeof t);
  t.line = line;
  t.kind = TK_NEWLINE;
  push(out, &t);
  t.kind = TK_EOF;
  push(out, &t);
  return !out->fail && !a->fail;
}

/* ---- The preprocessor ---- */

/* A macro. */
typedef struct macro {
  const char *name;
  int func;                   /* a function-like macro */
  int nparams;
  const char **params;
  glsl_token *body;
  int nbody;
  int busy;                   /* it is being expanded */
  struct macro *next;
} macro;

/* The state of the preprocessor. */
typedef struct pp {
  glsl_arena *a;
  sgl_strbuf *log;
  macro *macros;
  toklist out;
  int failed;
  int line_offset;            /* #line: the change of the line numbers */
  int seen_token;             /* a token (not #version) came before */
  int version;                /* #version: 100 (GLSL ES 1.00), 110 or 120 */
  int es_only;                /* an OpenGL ES context: only version 100 */
} pp;

/* Writes an error at line. */
static void pp_error(pp *s, int line, const char *fmt, const char *arg) {
  char buf[256];
  snprintf(buf, sizeof buf, fmt, arg ? arg : "");
  glsl_log(s->log, "ERROR", line, "%s", buf);
  s->failed = 1;
}

/* Gives the macro named name, or NULL. */
static macro *find_macro(pp *s, const char *name) {
  macro *m;
  for (m = s->macros; m; m = m->next)
    if (strcmp(m->name, name) == 0) return m;
  return NULL;
}

/* Tells if a token is an identifier named name. */
static int is_ident(const glsl_token *t, const char *name) {
  return t->kind == TK_IDENT && strcmp(t->text, name) == 0;
}

static void expand(pp *s, const glsl_token *t, int n, toklist *out, int line);

/* Expands the function-like macro m with the arguments args[i] (nargs
 * lists) into out. */
static void expand_call(pp *s, macro *m, toklist *args, int line, toklist *out) {
  toklist body;
  int i, k;
  memset(&body, 0, sizeof body);
  for (i = 0; i < m->nbody; i++) {
    const glsl_token *b = &m->body[i];
    int p = -1;
    if (b->kind == TK_IDENT)
      for (k = 0; k < m->nparams; k++)
        if (strcmp(b->text, m->params[k]) == 0) p = k;
    if (p >= 0) {
      /* The argument, with its macros expanded first. */
      toklist ex;
      memset(&ex, 0, sizeof ex);
      expand(s, args[p].t, args[p].n, &ex, line);
      for (k = 0; k < ex.n; k++) push(&body, &ex.t[k]);
      free(ex.t);
    } else {
      glsl_token c = *b;
      c.line = line;
      push(&body, &c);
    }
  }
  m->busy = 1;
  expand(s, body.t, body.n, out, line);
  m->busy = 0;
  free(body.t);
}

/* Expands the macros of the tokens t[0..n-1] into out. line is the line
 * of the tokens that come from a macro (0: their own lines). */
static void expand(pp *s, const glsl_token *t, int n, toklist *out, int line) {
  int i = 0;
  while (i < n) {
    glsl_token c = t[i];
    macro *m;
    if (line) c.line = line;
    if (c.kind == TK_NEWLINE) {
      i++;
      continue;
    }
    if (c.kind != TK_IDENT || c.noexpand) {
      push(out, &c);
      i++;
      continue;
    }
    if (strcmp(c.text, "__LINE__") == 0) {
      char buf[16];
      c.kind = TK_INTCONST;
      c.ival = c.line;
      snprintf(buf, sizeof buf, "%d", c.line);
      c.text = glsl_strdup(s->a, buf, strlen(buf));
      push(out, &c);
      i++;
      continue;
    }
    if (strcmp(c.text, "__FILE__") == 0 || strcmp(c.text, "__VERSION__") == 0) {
      int v = c.text[2] == 'F' ? 0 : s->version;
      c.kind = TK_INTCONST;
      c.ival = v;
      c.text = v == 120 ? "120" : v == 100 ? "100" : v ? "110" : "0";
      push(out, &c);
      i++;
      continue;
    }
    m = find_macro(s, c.text);
    if (!m || (m->busy)) {
      /* A macro in its own expansion stays as it is, for ever. */
      if (m) c.noexpand = 1;
      push(out, &c);
      i++;
      continue;
    }
    if (!m->func) {
      int at = c.line;
      m->busy = 1;
      expand(s, m->body, m->nbody, out, at);
      m->busy = 0;
      i++;
      continue;
    }
    {
      /* A function-like macro needs '(' next (after the ends of the
       * lines); else the name is not a call. */
      int j = i + 1, depth, nargs = 0, k;
      toklist args[32];
      while (j < n && t[j].kind == TK_NEWLINE) j++;
      if (j >= n || t[j].kind != TK_LPAREN) {
        push(out, &c);
        i++;
        continue;
      }
      memset(args, 0, sizeof args);
      j++;
      depth = 0;
      for (; j < n; j++) {
        if (t[j].kind == TK_NEWLINE) continue;
        if (depth == 0 && (t[j].kind == TK_RPAREN || t[j].kind == TK_COMMA)) {
          nargs++;
          if (t[j].kind == TK_RPAREN || nargs >= 32) break;
          continue;
        }
        if (t[j].kind == TK_LPAREN) depth++;
        if (t[j].kind == TK_RPAREN) depth--;
        if (nargs < 32) push(&args[nargs], &t[j]);
      }
      if (j >= n || t[j].kind != TK_RPAREN) {
        pp_error(s, c.line, "the call of macro '%s' does not end", m->name);
        for (k = 0; k < 32; k++) free(args[k].t);
        return;
      }
      /* "f()" has one empty argument: that is no argument for a macro
       * with no parameters. */
      if (m->nparams == 0 && nargs == 1 && args[0].n == 0) nargs = 0;
      if (nargs != m->nparams) {
        pp_error(s, c.line, "wrong number of arguments for macro '%s'", m->name);
      } else {
        expand_call(s, m, args, line ? line : c.line, out);
      }
      for (k = 0; k < 32; k++) free(args[k].t);
      i = j + 1;
    }
  }
}

/* ---- #if expressions ---- */

/* The state of the evaluation of a #if expression. */
typedef struct cond {
  pp *s;
  const glsl_token *t;
  int n, i, line;
  int bad;
} cond;

static long cond_expr(cond *c, int prec);

/* Gives the next token of a #if expression, or a TK_EOF token. */
static const glsl_token *cond_peek(cond *c) {
  static const glsl_token eof = {TK_EOF, 0, NULL, 0.0, 0, 0, 0};
  return c->i < c->n ? &c->t[c->i] : &eof;
}

/* Parses a unary term of a #if expression. */
static long cond_unary(cond *c) {
  const glsl_token *t = cond_peek(c);
  c->i++;
  switch (t->kind) {
    case TK_INTCONST: return t->ival;
    case TK_PLUS: return cond_unary(c);
    case TK_MINUS: return -cond_unary(c);
    case TK_BANG: return !cond_unary(c);
    case TK_TILDE: return ~cond_unary(c);
    case TK_LPAREN: {
      long v = cond_expr(c, 0);
      if (cond_peek(c)->kind != TK_RPAREN) c->bad = 1;
      c->i++;
      return v;
    }
    case TK_IDENT:
      if (!c->bad) pp_error(c->s, c->line, "undefined name '%s' in a #if", t->text);
      c->bad = 1;
      return 0;
    default:
      c->bad = 1;
      return 0;
  }
}

/* Gives the precedence of a binary operator of #if (higher binds
 * tighter), or 0. */
static int cond_prec(int kind) {
  switch (kind) {
    case TK_OR: return 1;
    case TK_AND: return 2;
    case TK_BAR: return 3;
    case TK_CARET: return 4;
    case TK_AMP: return 5;
    case TK_EQ: case TK_NE: return 6;
    case TK_LT: case TK_GT: case TK_LE: case TK_GE: return 7;
    case TK_SHL: case TK_SHR: return 8;
    case TK_PLUS: case TK_MINUS: return 9;
    case TK_STAR: case TK_SLASH: case TK_PERCENT: return 10;
    default: return 0;
  }
}

/* Parses a #if expression with operators of precedence above prec. */
static long cond_expr(cond *c, int prec) {
  long v = cond_unary(c);
  for (;;) {
    int op = cond_peek(c)->kind, p = cond_prec(op);
    long r;
    if (!p || p <= prec) return v;
    c->i++;
    r = cond_expr(c, p);
    switch (op) {
      case TK_OR: v = v || r; break;
      case TK_AND: v = v && r; break;
      case TK_BAR: v |= r; break;
      case TK_CARET: v ^= r; break;
      case TK_AMP: v &= r; break;
      case TK_EQ: v = v == r; break;
      case TK_NE: v = v != r; break;
      case TK_LT: v = v < r; break;
      case TK_GT: v = v > r; break;
      case TK_LE: v = v <= r; break;
      case TK_GE: v = v >= r; break;
      case TK_SHL: v = r >= 0 && r < 32 ? v << r : 0; break;
      case TK_SHR: v = r >= 0 && r < 32 ? v >> r : 0; break;
      case TK_PLUS: v += r; break;
      case TK_MINUS: v -= r; break;
      case TK_STAR: v *= r; break;
      default:
        if (r == 0) {
          if (!c->bad) pp_error(c->s, c->line, "division by zero in a #if%s", NULL);
          c->bad = 1;
          v = 0;
        } else {
          v = op == TK_SLASH ? v / r : v % r;
        }
        break;
    }
  }
}

/* Evaluates the #if expression t[0..n-1]: "defined" first, then the
 * macros, then the value. */
static long eval_cond(pp *s, const glsl_token *t, int n, int line) {
  toklist pre, ex;
  cond c;
  int i;
  long v;
  memset(&pre, 0, sizeof pre);
  memset(&ex, 0, sizeof ex);
  for (i = 0; i < n; i++) {
    if (is_ident(&t[i], "defined")) {
      int paren = 0;
      glsl_token r = t[i];
      i++;
      if (i < n && t[i].kind == TK_LPAREN) {
        paren = 1;
        i++;
      }
      if (i >= n || t[i].kind != TK_IDENT) {
        pp_error(s, line, "bad 'defined'%s", NULL);
        free(pre.t);
        return 0;
      }
      r.kind = TK_INTCONST;
      r.ival = find_macro(s, t[i].text) != NULL;
      if (paren) {
        i++;
        if (i >= n || t[i].kind != TK_RPAREN) {
          pp_error(s, line, "bad 'defined'%s", NULL);
          free(pre.t);
          return 0;
        }
      }
      push(&pre, &r);
      continue;
    }
    push(&pre, &t[i]);
  }
  expand(s, pre.t, pre.n, &ex, line);
  free(pre.t);
  memset(&c, 0, sizeof c);
  c.s = s;
  c.t = ex.t;
  c.n = ex.n;
  c.line = line;
  if (ex.n == 0) {
    pp_error(s, line, "#if with no expression%s", NULL);
    free(ex.t);
    return 0;
  }
  v = cond_expr(&c, 0);
  if (!c.bad && c.i < c.n) {
    pp_error(s, line, "bad #if expression%s", NULL);
    c.bad = 1;
  }
  free(ex.t);
  return c.bad ? 0 : v;
}

/* ---- Directives ---- */

/* Defines a macro from the tokens t[0..n-1] after "#define". */
static void define(pp *s, const glsl_token *t, int n, int line) {
  macro *m;
  int i = 1;
  if (n < 1 || t[0].kind != TK_IDENT) {
    pp_error(s, line, "#define needs a name%s", NULL);
    return;
  }
  if (strncmp(t[0].text, "GL_", 3) == 0 || strncmp(t[0].text, "__", 2) == 0 ||
      strcmp(t[0].text, "defined") == 0) {
    pp_error(s, line, "the name '%s' is reserved", t[0].text);
    return;
  }
  m = (macro *)glsl_alloc(s->a, sizeof *m);
  if (!m) return;
  m->name = t[0].text;
  /* A '(' right after the name (with no space) makes a function-like
   * macro. */
  if (n > 1 && t[1].kind == TK_LPAREN && !t[1].space) {
    const char **params = (const char **)glsl_alloc(s->a, 32 * sizeof *params);
    if (!params) return;
    m->func = 1;
    m->params = params;
    i = 2;
    if (i < n && t[i].kind == TK_RPAREN) {
      i++;
    } else {
      for (;;) {
        if (i >= n || t[i].kind != TK_IDENT || m->nparams >= 32) {
          pp_error(s, line, "bad parameters of macro '%s'", m->name);
          return;
        }
        params[m->nparams++] = t[i].text;
        i++;
        if (i < n && t[i].kind == TK_COMMA) {
          i++;
          continue;
        }
        if (i < n && t[i].kind == TK_RPAREN) {
          i++;
          break;
        }
        pp_error(s, line, "bad parameters of macro '%s'", m->name);
        return;
      }
    }
  }
  m->nbody = n - i;
  m->body = (glsl_token *)glsl_alloc(s->a, (size_t)(m->nbody ? m->nbody : 1) * sizeof *m->body);
  if (!m->body) return;
  memcpy(m->body, t + i, (size_t)m->nbody * sizeof *m->body);
  {
    macro *old = find_macro(s, m->name);
    if (old) {
      /* A new definition must be the same as the old one. */
      int same = old->func == m->func && old->nparams == m->nparams && old->nbody == m->nbody;
      for (i = 0; same && i < m->nbody; i++)
        if (old->body[i].kind != m->body[i].kind ||
            ((old->body[i].text || m->body[i].text) &&
             (!old->body[i].text || !m->body[i].text || strcmp(old->body[i].text, m->body[i].text))))
          same = 0;
      if (!same) pp_error(s, line, "macro '%s' is defined again with another value", m->name);
      return;
    }
  }
  m->next = s->macros;
  s->macros = m;
}

/* Removes the macro named name. */
static void undef(pp *s, const char *name) {
  macro **pm = &s->macros;
  while (*pm) {
    if (strcmp((*pm)->name, name) == 0) {
      *pm = (*pm)->next;
      return;
    }
    pm = &(*pm)->next;
  }
}

/* Defines the macro name as 1, for the macros that the language
 * defines. */
static void predefine(pp *s, const char *name) {
  macro *m = (macro *)glsl_alloc(s->a, sizeof *m);
  glsl_token *one = (glsl_token *)glsl_alloc(s->a, sizeof *one);
  if (!m || !one) return;
  memset(m, 0, sizeof *m);
  memset(one, 0, sizeof *one);
  one->kind = TK_INTCONST;
  one->ival = 1;
  one->text = "1";
  m->name = name;
  m->body = one;
  m->nbody = 1;
  m->next = s->macros;
  s->macros = m;
}

/* Sets the version of the shader. GLSL ES 1.00 defines GL_ES, the high
 * precision of the fragment shader and the GLSL ES extensions of
 * softgl. */
static void set_version(pp *s, int version) {
  s->version = version;
  if (version != 100) {
    predefine(s, "GL_EXT_texture_array");
    return;
  }
  predefine(s, "GL_ES");
  predefine(s, "GL_FRAGMENT_PRECISION_HIGH");
  predefine(s, "GL_OES_standard_derivatives");
}

/* Tells if softgl has the GLSL extension name. */
static int has_extension(const pp *s, const char *name) {
  if (s->version == 100) return strcmp(name, "GL_OES_standard_derivatives") == 0;
  return strcmp(name, "GL_EXT_texture_array") == 0;
}

/* The state of one #if group. */
typedef struct ifgroup {
  int active;                 /* the lines of the group are used */
  int done;                   /* a branch of the group was used */
  int parent;                 /* the lines around the group are used */
  int has_else;
} ifgroup;

/* Changes the text src into the tokens for the parser (see glsl.h). */
glsl_token *glsl_preprocess(glsl_arena *a, const char *src, sgl_strbuf *log, int *n, int *version) {
  toklist in, pending;
  pp s;
  ifgroup stack[64];
  int depth = 0, i = 0, line_start = 1;
  glsl_token *result = NULL;
  memset(&in, 0, sizeof in);
  memset(&pending, 0, sizeof pending);
  memset(&s, 0, sizeof s);
  s.a = a;
  s.log = log;
  s.es_only = *version == 100;
  set_version(&s, *version);
  if (!lex(a, src, &in, log)) {
    if (in.fail || a->fail) glsl_log(log, "ERROR", 0, "out of memory");
    free(in.t);
    return NULL;
  }
  while (i < in.n && in.t[i].kind != TK_EOF) {
    int active = depth == 0 || stack[depth - 1].active;
    int j = i;
    while (j < in.n && in.t[j].kind != TK_NEWLINE && in.t[j].kind != TK_EOF) j++;
    /* The line is in.t[i..j-1]. */
    if (line_start && i < j && in.t[i].kind == TK_HASH) {
      const glsl_token *d = &in.t[i + 1];
      int nd = j - i - 2, line = in.t[i].line;
      const char *name = j > i + 1 && d->kind == TK_IDENT ? d->text : "";
      const glsl_token *args = d + 1;
      /* The pending lines end at a directive. */
      expand(&s, pending.t, pending.n, &s.out, 0);
      pending.n = 0;
      if (j == i + 1) {
        /* The null directive. */
      } else if (strcmp(name, "if") == 0 || strcmp(name, "ifdef") == 0 || strcmp(name, "ifndef") == 0) {
        int v = 0;
        if (depth == 64) {
          pp_error(&s, line, "too many nested #if%s", NULL);
          break;
        }
        if (active) {
          if (name[2] == 0) {
            v = eval_cond(&s, args, nd, line) != 0;
          } else if (nd < 1 || args[0].kind != TK_IDENT) {
            pp_error(&s, line, "#%s needs a name", name);
          } else {
            v = find_macro(&s, args[0].text) != NULL;
            if (name[2] == 'n') v = !v;
          }
        }
        stack[depth].parent = active;
        stack[depth].active = active && v;
        stack[depth].done = stack[depth].active;
        stack[depth].has_else = 0;
        depth++;
      } else if (strcmp(name, "elif") == 0) {
        ifgroup *g = depth ? &stack[depth - 1] : NULL;
        if (!g || g->has_else) {
          pp_error(&s, line, "#elif with no #if%s", NULL);
        } else if (g->done || !g->parent) {
          g->active = 0;
        } else {
          g->active = eval_cond(&s, args, nd, line) != 0;
          g->done = g->active;
        }
      } else if (strcmp(name, "else") == 0) {
        ifgroup *g = depth ? &stack[depth - 1] : NULL;
        if (!g || g->has_else) {
          pp_error(&s, line, "#else with no #if%s", NULL);
        } else {
          g->has_else = 1;
          g->active = g->parent && !g->done;
          g->done = 1;
        }
      } else if (strcmp(name, "endif") == 0) {
        if (!depth)
          pp_error(&s, line, "#endif with no #if%s", NULL);
        else
          depth--;
      } else if (!active) {
        /* The other directives of a group that is not used do nothing. */
      } else if (strcmp(name, "define") == 0) {
        define(&s, args, nd, line);
      } else if (strcmp(name, "undef") == 0) {
        if (nd < 1 || args[0].kind != TK_IDENT)
          pp_error(&s, line, "#undef needs a name%s", NULL);
        else
          undef(&s, args[0].text);
      } else if (strcmp(name, "error") == 0) {
        pp_error(&s, line, "#error%s", NULL);
      } else if (strcmp(name, "pragma") == 0) {
        /* softgl has no pragmas: they do nothing. */
      } else if (strcmp(name, "version") == 0) {
        if (s.seen_token) {
          pp_error(&s, line, "#version must come before all other tokens%s", NULL);
        } else if (nd < 1 || args[0].kind != TK_INTCONST ||
                   (args[0].ival != 100 &&
                    (s.es_only || (args[0].ival != 110 && args[0].ival != 120 && args[0].ival != 130)))) {
          char buf[32];
          snprintf(buf, sizeof buf, "%ld", nd >= 1 && args[0].kind == TK_INTCONST ? args[0].ival : 0L);
          pp_error(&s, line,
                   s.es_only ? "GLSL ES version %s is not supported (only 100)"
                             : "GLSL version %s is not supported (only 100, 110, 120 and 130)",
                   buf);
        } else if (args[0].ival != s.version) {
          set_version(&s, (int)args[0].ival);
        }
      } else if (strcmp(name, "extension") == 0) {
        /* The GLSL extensions of softgl are GL_OES_standard_derivatives
         * of GLSL ES and GL_EXT_texture_array. For the others, "all"
         * with warn or disable is correct, "require" is an error, and the
         * others warn. */
        const char *ext = nd >= 1 && args[0].kind == TK_IDENT ? args[0].text : NULL;
        const char *beh = nd >= 3 && args[1].kind == TK_COLON && args[2].kind == TK_IDENT ? args[2].text : NULL;
        if (!ext || !beh) {
          pp_error(&s, line, "bad #extension%s", NULL);
        } else if (strcmp(ext, "all") == 0) {
          if (strcmp(beh, "warn") != 0 && strcmp(beh, "disable") != 0)
            pp_error(&s, line, "#extension all can only be warn or disable%s", NULL);
        } else if (has_extension(&s, ext)) {
          if (strcmp(beh, "require") != 0 && strcmp(beh, "enable") != 0 && strcmp(beh, "warn") != 0 &&
              strcmp(beh, "disable") != 0)
            pp_error(&s, line, "bad #extension behavior '%s'", beh);
        } else if (strcmp(beh, "require") == 0) {
          pp_error(&s, line, "extension '%s' is not supported", ext);
        } else if (strcmp(beh, "enable") == 0 || strcmp(beh, "warn") == 0) {
          glsl_log(log, "WARNING", line, "extension '%s' is not supported", ext);
        } else if (strcmp(beh, "disable") != 0) {
          pp_error(&s, line, "bad #extension behavior '%s'", beh);
        }
      } else if (strcmp(name, "line") == 0) {
        /* #line n: the next line is line n. */
        if (nd >= 1 && args[0].kind == TK_INTCONST)
          s.line_offset = (int)args[0].ival - (line + 1);
        else
          pp_error(&s, line, "bad #line%s", NULL);
      } else {
        pp_error(&s, line, "unknown directive '#%s'", name);
      }
      if (strcmp(name, "version") != 0) s.seen_token = 1;
    } else if (active) {
      int k;
      for (k = i; k < j; k++) {
        glsl_token t = in.t[k];
        t.line += s.line_offset;
        push(&pending, &t);
        s.seen_token = 1;
      }
      /* The end of the line: a function-like macro call can go on to
       * the next line. */
      {
        glsl_token nl;
        memset(&nl, 0, sizeof nl);
        nl.kind = TK_NEWLINE;
        push(&pending, &nl);
      }
    }
    i = j;
    if (i < in.n && in.t[i].kind == TK_NEWLINE) i++;
    line_start = 1;
  }
  expand(&s, pending.t, pending.n, &s.out, 0);
  if (depth) pp_error(&s, 0, "#if with no #endif%s", NULL);
  if (!s.failed) {
    glsl_token eof;
    memset(&eof, 0, sizeof eof);
    eof.kind = TK_EOF;
    eof.line = in.n ? in.t[in.n - 1].line : 1;
    push(&s.out, &eof);
    if (s.out.fail || a->fail || pending.fail) {
      glsl_log(log, "ERROR", 0, "out of memory");
    } else {
      result = (glsl_token *)glsl_alloc(a, (size_t)s.out.n * sizeof *result);
      if (result) {
        memcpy(result, s.out.t, (size_t)s.out.n * sizeof *result);
        *n = s.out.n;
      }
    }
  }
  *version = s.version;
  free(in.t);
  free(pending.t);
  free(s.out.t);
  return result;
}
