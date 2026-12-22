/* object.c - the IRIS GL objects, as OpenGL display lists.
 *
 * makeobj compiles the calls up to closeobj into the display list of
 * the same number. The calls that change only the IRIS GL state of
 * softgl (for example lmdef and mapcolor) act at once and are not in
 * the object. Object editing (maketag, editobj, objinsert) is not
 * available.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "irisgl_int.h"

void makeobj(Object obj) {
  if (!iris_cur || obj <= 0) return;
  iris_cur->open_obj = obj;
  glNewList((GLuint)obj, GL_COMPILE);
}

void closeobj(void) {
  if (!iris_cur || !iris_cur->open_obj) return;
  glEndList();
  iris_cur->open_obj = 0;
}

void callobj(Object obj) {
  if (obj > 0) glCallList((GLuint)obj);
}

void delobj(Object obj) {
  if (obj > 0) glDeleteLists((GLuint)obj, 1);
}

Object genobj(void) { return (Object)glGenLists(1); }

Boolean isobj(Object obj) { return obj > 0 && glIsList((GLuint)obj); }

Object getopenobj(void) { return iris_cur && iris_cur->open_obj ? iris_cur->open_obj : -1; }
