/* light.c - the IRIS GL lighting: lmdef, lmbind and lmcolor.
 *
 * lmdef keeps a definition of a material, a light or a lighting model
 * by its index. lmbind gives a definition to OpenGL. Lighting is on
 * when a material and a lighting model are bound. A light position is
 * transformed by the viewing matrix at lmbind, as in OpenGL. IRIS GL
 * keeps the attenuation in the lighting model: lmbind gives it to each
 * light.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <string.h>

#include "irisgl_int.h"

typedef struct iris_material {
  int defined;
  float emission[4], ambient[4], diffuse[4], specular[4];
  float shininess;
  float cindexes[3];   /* the ambient, diffuse and specular indices (color map mode) */
} iris_material;

typedef struct iris_light {
  int defined;
  float ambient[4], lcolor[4], position[4], spotdir[3];
  float spot_exponent, spot_spread;
} iris_light;

typedef struct iris_lmodel {
  int defined;
  float ambient[4];
  float localviewer, twoside;
  float atten[3]; /* constant, linear, quadratic */
} iris_lmodel;

static iris_table materials, lights, lmodels;

/* Sets 4 components to r, g, b and a. */
static void set4(float *d, float r, float g, float b, float a) {
  d[0] = r;
  d[1] = g;
  d[2] = b;
  d[3] = a;
}

/* Sets the IRIS GL defaults of each kind of definition. */
static void default_material(iris_material *m) {
  set4(m->emission, 0.0f, 0.0f, 0.0f, 1.0f);
  set4(m->ambient, 0.2f, 0.2f, 0.2f, 1.0f);
  set4(m->diffuse, 0.8f, 0.8f, 0.8f, 1.0f);
  set4(m->specular, 0.0f, 0.0f, 0.0f, 1.0f);
  m->shininess = 0.0f;
}

static void default_light(iris_light *l) {
  set4(l->ambient, 0.0f, 0.0f, 0.0f, 1.0f);
  set4(l->lcolor, 1.0f, 1.0f, 1.0f, 1.0f);
  set4(l->position, 0.0f, 0.0f, 1.0f, 0.0f);
  l->spotdir[0] = l->spotdir[1] = 0.0f;
  l->spotdir[2] = -1.0f;
  l->spot_exponent = 0.0f;
  l->spot_spread = 180.0f;
}

static void default_lmodel(iris_lmodel *m) {
  set4(m->ambient, 0.2f, 0.2f, 0.2f, 1.0f);
  m->localviewer = 0.0f;
  m->twoside = 0.0f;
  m->atten[0] = 1.0f;
  m->atten[1] = m->atten[2] = 0.0f;
}

/* Gives the number of values after a property token, or -1 for a token
 * that the kind of definition does not have. */
static int prop_size(short deftype, int token) {
  switch (deftype) {
  case DEFMATERIAL:
    switch (token) {
    case EMISSION: case AMBIENT: case DIFFUSE: case SPECULAR: case COLORINDEXES: return 3;
    case SHININESS: case ALPHA: return 1;
    }
    break;
  case DEFLIGHT:
    switch (token) {
    case AMBIENT: case LCOLOR: case SPOTDIRECTION: return 3;
    case POSITION: return 4;
    case SPOTLIGHT: return 2;
    }
    break;
  case DEFLMODEL:
    switch (token) {
    case AMBIENT: return 3;
    case LOCALVIEWER: case ATTENUATION2: case TWOSIDE: return 1;
    case ATTENUATION: return 2;
    }
    break;
  }
  return -1;
}

/* Changes one property of a definition. v holds the values. */
static void set_prop(short deftype, void *def, int token, const float *v) {
  if (deftype == DEFMATERIAL) {
    iris_material *m = (iris_material *)def;
    switch (token) {
    case EMISSION: set4(m->emission, v[0], v[1], v[2], 1.0f); break;
    case AMBIENT: set4(m->ambient, v[0], v[1], v[2], 1.0f); break;
    case DIFFUSE: set4(m->diffuse, v[0], v[1], v[2], m->diffuse[3]); break;
    case SPECULAR: set4(m->specular, v[0], v[1], v[2], 1.0f); break;
    case SHININESS: m->shininess = v[0]; break;
    case ALPHA: m->diffuse[3] = v[0]; break;
    case COLORINDEXES: memcpy(m->cindexes, v, sizeof m->cindexes); break;
    }
  } else if (deftype == DEFLIGHT) {
    iris_light *l = (iris_light *)def;
    switch (token) {
    case AMBIENT: set4(l->ambient, v[0], v[1], v[2], 1.0f); break;
    case LCOLOR: set4(l->lcolor, v[0], v[1], v[2], 1.0f); break;
    case POSITION: set4(l->position, v[0], v[1], v[2], v[3]); break;
    case SPOTDIRECTION: memcpy(l->spotdir, v, sizeof l->spotdir); break;
    case SPOTLIGHT:
      l->spot_exponent = v[0];
      l->spot_spread = v[1];
      break;
    }
  } else {
    iris_lmodel *m = (iris_lmodel *)def;
    switch (token) {
    case AMBIENT: set4(m->ambient, v[0], v[1], v[2], 1.0f); break;
    case LOCALVIEWER: m->localviewer = v[0]; break;
    case TWOSIDE: m->twoside = v[0]; break;
    case ATTENUATION:
      m->atten[0] = v[0];
      m->atten[1] = v[1];
      break;
    case ATTENUATION2: m->atten[2] = v[0]; break;
    }
  }
}

/* Gives the definition of a kind by its index, and makes it with the
 * defaults when it is new. */
static void *definition(short deftype, short index) {
  void *def;
  switch (deftype) {
  case DEFMATERIAL:
    def = iris_table_get(&materials, index, sizeof(iris_material));
    if (def && !((iris_material *)def)->defined) default_material((iris_material *)def);
    break;
  case DEFLIGHT:
    def = iris_table_get(&lights, index, sizeof(iris_light));
    if (def && !((iris_light *)def)->defined) default_light((iris_light *)def);
    break;
  case DEFLMODEL:
    def = iris_table_get(&lmodels, index, sizeof(iris_lmodel));
    if (def && !((iris_lmodel *)def)->defined) default_lmodel((iris_lmodel *)def);
    break;
  default: return NULL;
  }
  /* defined is the first member of each kind. */
  if (def) *(int *)def = 1;
  return def;
}

/* Gives a material to OpenGL for face (GL_FRONT, GL_BACK or
 * GL_FRONT_AND_BACK). */
static void send_material(GLenum face, const iris_material *m) {
  glMaterialfv(face, GL_EMISSION, m->emission);
  glMaterialfv(face, GL_AMBIENT, m->ambient);
  glMaterialfv(face, GL_DIFFUSE, m->diffuse);
  glMaterialfv(face, GL_SPECULAR, m->specular);
  glMaterialf(face, GL_SHININESS, m->shininess > 128.0f ? 128.0f : m->shininess);
  if (iris_cur && iris_index_target(iris_cur)) glMaterialfv(face, GL_COLOR_INDEXES, m->cindexes);
}

/* Gives light i (0 to 7) to OpenGL, with the attenuation of the lighting
 * model. */
static void send_light(int i, const iris_light *l, const iris_lmodel *m) {
  GLenum n = GL_LIGHT0 + (GLenum)i;
  glLightfv(n, GL_AMBIENT, l->ambient);
  glLightfv(n, GL_DIFFUSE, l->lcolor);
  glLightfv(n, GL_SPECULAR, l->lcolor);
  glLightfv(n, GL_POSITION, l->position);
  glLightfv(n, GL_SPOT_DIRECTION, l->spotdir);
  glLightf(n, GL_SPOT_EXPONENT, l->spot_exponent);
  glLightf(n, GL_SPOT_CUTOFF, l->spot_spread >= 90.0f ? 180.0f : l->spot_spread);
  glLightf(n, GL_CONSTANT_ATTENUATION, m ? m->atten[0] : 1.0f);
  glLightf(n, GL_LINEAR_ATTENUATION, m ? m->atten[1] : 0.0f);
  glLightf(n, GL_QUADRATIC_ATTENUATION, m ? m->atten[2] : 0.0f);
  glEnable(n);
}

/* Gives the bound material, lighting model or light i (by target) of w
 * to OpenGL. */
static void apply_target(iris_window *w, short target) {
  const iris_lmodel *lm = (const iris_lmodel *)iris_table_find(&lmodels, w->lmodel);
  if (lm && !lm->defined) lm = NULL;
  if (target == MATERIAL || target == BACKMATERIAL) {
    const iris_material *front = (const iris_material *)iris_table_find(&materials, w->material);
    const iris_material *back = (const iris_material *)iris_table_find(&materials, w->backmaterial);
    if (front && front->defined) send_material(back && back->defined ? GL_FRONT : GL_FRONT_AND_BACK, front);
    if (back && back->defined) send_material(GL_BACK, back);
  } else if (target == LMODEL) {
    int i;
    if (lm) {
      glLightModelfv(GL_LIGHT_MODEL_AMBIENT, lm->ambient);
      glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, lm->localviewer != 0.0f);
      glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, lm->twoside != 0.0f);
    }
    for (i = 0; i < MAXLIGHTS; i++) {
      GLenum n = GL_LIGHT0 + (GLenum)i;
      glLightf(n, GL_CONSTANT_ATTENUATION, lm ? lm->atten[0] : 1.0f);
      glLightf(n, GL_LINEAR_ATTENUATION, lm ? lm->atten[1] : 0.0f);
      glLightf(n, GL_QUADRATIC_ATTENUATION, lm ? lm->atten[2] : 0.0f);
    }
  } else if (target >= LIGHT0 && target <= LIGHT7) {
    int i = target - LIGHT0;
    const iris_light *l = (const iris_light *)iris_table_find(&lights, w->light[i]);
    if (l && l->defined)
      send_light(i, l, lm);
    else
      glDisable(GL_LIGHT0 + (GLenum)i);
  }
  if (w->material && w->lmodel)
    glEnable(GL_LIGHTING);
  else
    glDisable(GL_LIGHTING);
}

/* Gives a changed definition to OpenGL again when w has it bound. */
static void rebind(iris_window *w, short deftype, short index) {
  int i;
  if (deftype == DEFMATERIAL && (w->material == index || w->backmaterial == index)) apply_target(w, MATERIAL);
  if (deftype == DEFLMODEL && w->lmodel == index) apply_target(w, LMODEL);
  for (i = 0; deftype == DEFLIGHT && i < MAXLIGHTS; i++)
    if (w->light[i] == index) apply_target(w, (short)(LIGHT0 + i));
}

/* Defines a material, a light or a lighting model. props is a list of
 * tokens, each followed by its values, and ends at LMNULL or after np
 * values (when np is more than 0). A property that props does not give
 * keeps its value. */
void lmdef(short deftype, short index, short np, const float props[]) {
  void *def = definition(deftype, index);
  int i = 0, limit = np > 0 ? np : 0x7FFF;
  if (!def) return;
  while (props && i < limit) {
    int token = (int)props[i], n;
    if (token == (int)LMNULL) break;
    n = prop_size(deftype, token);
    if (n < 0 || i + 1 + n > limit) break;
    set_prop(deftype, def, token, props + i + 1);
    i += 1 + n;
  }
  if (iris_cur) rebind(iris_cur, deftype, index);
}

void lmbind(short target, short index) {
  IRIS_ITEM();
  iris_window *w = iris_cur;
  if (!w) return;
  switch (target) {
  case MATERIAL: w->material = index; break;
  case BACKMATERIAL: w->backmaterial = index; break;
  case LMODEL: w->lmodel = index; break;
  default:
    if (target < LIGHT0 || target > LIGHT7) return;
    w->light[target - LIGHT0] = index;
  }
  apply_target(w, target);
}

/* Gives all bound definitions to OpenGL again. The light positions use
 * the current viewing matrix. */
void iris_apply_lighting(iris_window *w) {
  short t;
  apply_target(w, LMODEL);
  apply_target(w, MATERIAL);
  for (t = LIGHT0; t <= LIGHT7; t++) apply_target(w, t);
}

void lmcolor(long mode) {
  IRIS_ITEM();
  GLenum m;
  if (iris_cur) iris_cur->lmc = mode;
  switch (mode) {
  case LMC_EMISSION: m = GL_EMISSION; break;
  case LMC_AMBIENT: m = GL_AMBIENT; break;
  case LMC_DIFFUSE: m = GL_DIFFUSE; break;
  case LMC_SPECULAR: m = GL_SPECULAR; break;
  case LMC_AD: m = GL_AMBIENT_AND_DIFFUSE; break;
  default:
    /* LMC_COLOR and LMC_NULL: the color does not change the material. */
    glDisable(GL_COLOR_MATERIAL);
    return;
  }
  glColorMaterial(GL_FRONT_AND_BACK, m);
  glEnable(GL_COLOR_MATERIAL);
  if (iris_cur) iris_apply_color(iris_cur);
}
