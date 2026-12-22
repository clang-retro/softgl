/* object.c - the IRIS GL objects and their editing, on OpenGL display
 * lists.
 *
 * An object is a list of items and tags. Each item is the OpenGL display
 * list of one IRIS GL call. A primitive from bgn to end is one item.
 * The object itself is one more display list (the master list), which
 * calls the lists of its items in order. closeobj makes the master list
 * again after each change. Thus callobj is one glCallList, also in
 * another object.
 *
 * The calls that change only the IRIS GL state of softgl (for example
 * lmdef and mapcolor) act at once and do not make an item.
 *
 * The objects are global. The windows share their display lists.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdlib.h>
#include <string.h>

#include "irisgl_int.h"

/* One entry of an object: an item (a display list) or a tag. */
typedef struct obj_entry {
  int is_tag;
  long id;          /* the display list of an item, or the tag */
} obj_entry;

typedef struct iris_object {
  int defined;
  GLuint master;    /* the display list that calls the items */
  obj_entry *entries;
  int count, cap;
} iris_object;

static iris_table objects;
static Object next_obj = 1;
static Tag next_tag = 1;

/* The object that is open for makeobj or editobj. */
static struct {
  iris_object *obj;
  Object id;
  int pos;          /* the entry before which new items go */
  int replace;      /* 1: new items replace the items at pos (objreplace) */
  GLuint item;      /* the display list that is compiled now, or 0 */
  int has_call;     /* 1: a call is in the item */
} edit;

/* Gives an object by its number, or NULL. */
static iris_object *find_obj(Object obj) {
  iris_object *o = (iris_object *)iris_table_find(&objects, (int)obj);
  return o && o->defined ? o : NULL;
}

/* Gives an object by its number, and makes it when it is new. */
static iris_object *get_obj(Object obj) {
  iris_object *o = (iris_object *)iris_table_get(&objects, (int)obj, sizeof(iris_object));
  if (!o) return NULL;
  if (!o->defined) {
    o->defined = 1;
    o->master = glGenLists(1);
    glNewList(o->master, GL_COMPILE);
    glEndList();
  }
  return o;
}

/* Puts an entry at index pos of o. Gives 1 on success. */
static int insert_entry(iris_object *o, int pos, int is_tag, long id) {
  if (o->count == o->cap) {
    int cap = o->cap ? o->cap * 2 : 16;
    obj_entry *e = (obj_entry *)realloc(o->entries, (size_t)cap * sizeof *e);
    if (!e) return 0;
    o->entries = e;
    o->cap = cap;
  }
  memmove(o->entries + pos + 1, o->entries + pos, (size_t)(o->count - pos) * sizeof *o->entries);
  o->entries[pos].is_tag = is_tag;
  o->entries[pos].id = id;
  o->count++;
  return 1;
}

/* Removes the entries first to last - 1 of o, and deletes their lists. */
static void remove_entries(iris_object *o, int first, int last) {
  int i;
  if (first >= last) return;
  for (i = first; i < last; i++)
    if (!o->entries[i].is_tag) glDeleteLists((GLuint)o->entries[i].id, 1);
  memmove(o->entries + first, o->entries + last, (size_t)(o->count - last) * sizeof *o->entries);
  o->count -= last - first;
}

/* Gives the index of the entry after tag t of the open object, or -1.
 * STARTTAG is before the first entry and ENDTAG after the last. */
static int after_tag(Tag t) {
  int i;
  if (t == STARTTAG) return 0;
  if (t == ENDTAG) return edit.obj->count;
  for (i = 0; i < edit.obj->count; i++)
    if (edit.obj->entries[i].is_tag && edit.obj->entries[i].id == t) return i + 1;
  return -1;
}

/* Starts the display list of the next item. */
static void start_item(void) {
  edit.item = glGenLists(1);
  edit.has_call = 0;
  glNewList(edit.item, GL_COMPILE);
}

/* Ends the display list of the item and puts it in the object. An item
 * without a call is deleted. */
static void finish_item(void) {
  if (!edit.item) return;
  glEndList();
  if (!edit.has_call) {
    glDeleteLists(edit.item, 1);
  } else {
    /* objreplace replaces an item, but not a tag. */
    if (edit.replace && edit.pos < edit.obj->count && !edit.obj->entries[edit.pos].is_tag)
      remove_entries(edit.obj, edit.pos, edit.pos + 1);
    if (insert_entry(edit.obj, edit.pos, 0, (long)edit.item))
      edit.pos++;
    else
      glDeleteLists(edit.item, 1);
  }
  edit.item = 0;
}

/* Starts a new item for the next call. Calls between bgn and end stay
 * in the item of the bgn call: a display list cannot start there. */
void iris_obj_item(void) {
  if (!edit.obj || (iris_cur && iris_cur->in_prim)) return;
  if (edit.has_call) {
    finish_item();
    start_item();
  }
  edit.has_call = 1;
}

/* Opens obj for new items at the end. */
static void open_obj(Object obj, int clear) {
  iris_object *o;
  if (edit.obj || obj <= 0 || !(o = get_obj(obj))) return;
  if (clear) remove_entries(o, 0, o->count);
  if (obj >= next_obj) next_obj = obj + 1;
  edit.obj = o;
  edit.id = obj;
  edit.pos = o->count;
  edit.replace = 0;
  start_item();
}

void makeobj(Object obj) { open_obj(obj, 1); }

void editobj(Object obj) { open_obj(obj, 0); }

void closeobj(void) {
  iris_object *o = edit.obj;
  int i;
  if (!o) return;
  finish_item();
  /* The master list calls the items in order. */
  glNewList(o->master, GL_COMPILE);
  for (i = 0; i < o->count; i++)
    if (!o->entries[i].is_tag) glCallList((GLuint)o->entries[i].id);
  glEndList();
  edit.obj = NULL;
  edit.id = 0;
}

Object getopenobj(void) { return edit.obj ? edit.id : -1; }

void callobj(Object obj) {
  iris_object *o;
  IRIS_ITEM();
  /* An object that does not exist yet gets an empty master list, so
   * that an object can call an object that it makes later. */
  if (obj > 0 && (o = get_obj(obj))) glCallList(o->master);
}

void delobj(Object obj) {
  iris_object *o = find_obj(obj);
  if (!o || o == edit.obj) return;
  remove_entries(o, 0, o->count);
  glDeleteLists(o->master, 1);
  free(o->entries);
  memset(o, 0, sizeof *o);
}

Object genobj(void) {
  while (find_obj(next_obj)) next_obj++;
  return next_obj++;
}

Boolean isobj(Object obj) { return find_obj(obj) != NULL; }

/* Tags. */

Tag gentag(void) { return next_tag++; }

void maketag(Tag t) {
  if (!edit.obj) return;
  finish_item();
  if (insert_entry(edit.obj, edit.pos, 1, t)) edit.pos++;
  if (t >= next_tag) next_tag = t + 1;
  start_item();
}

Boolean istag(Tag t) { return edit.obj && t != STARTTAG && t != ENDTAG && after_tag(t) >= 0; }

void deltag(Tag t) {
  int i;
  if (!edit.obj || t == STARTTAG || t == ENDTAG || (i = after_tag(t)) < 0) return;
  finish_item();
  remove_entries(edit.obj, i - 1, i);
  if (edit.pos >= i) edit.pos--;
  start_item();
}

/* Moves the place of new items to after tag t. */
static void move_to_tag(Tag t, int replace) {
  int i;
  if (!edit.obj) return;
  finish_item();
  if ((i = after_tag(t)) >= 0) {
    edit.pos = i;
    edit.replace = replace;
  }
  start_item();
}

void objinsert(Tag t) { move_to_tag(t, 0); }

void objreplace(Tag t) { move_to_tag(t, 1); }

/* Deletes the entries between tags t1 and t2. The tags stay. */
void objdelete(Tag t1, Tag t2) {
  int a, b;
  if (!edit.obj) return;
  finish_item();
  a = after_tag(t1);
  b = after_tag(t2);
  if (b > 0 && t2 != ENDTAG) b--;
  if (a >= 0 && b > a) {
    remove_entries(edit.obj, a, b);
    if (edit.pos > b)
      edit.pos -= b - a;
    else if (edit.pos > a)
      edit.pos = a;
  }
  start_item();
}

/* The memory of objects is not in chunks: these calls have no effect. */
void chunksize(long chunk) { (void)chunk; }
void compactify(Object obj) { (void)obj; }
