/* xcube.c - a turning cube in an X11 window, with the GLX calls of
 * softgl. Press Escape or q to stop.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdio.h>

#include <GL/glx.h>
#include <GL/glu.h>
#include <X11/keysym.h>

/* Draws the cube, turned by angle degrees. */
static void draw(float angle, int w, int h) {
  static const float v[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
  static const int f[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
  static const float col[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}};
  int i, k;
  glViewport(0, 0, w, h);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  gluPerspective(45.0, h ? (double)w / h : 1.0, 1.0, 20.0);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glTranslatef(0, 0, -6);
  glRotatef(angle, 1, 1, 0);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glBegin(GL_QUADS);
  for (i = 0; i < 6; i++) {
    glColor3fv(col[i]);
    for (k = 0; k < 4; k++) glVertex3fv(v[f[i][k]]);
  }
  glEnd();
}

/* Opens the window and turns the cube until a key stops it. */
int main(void) {
  int attribs[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_DEPTH_SIZE, 16, None};
  Display *dpy = XOpenDisplay(NULL);
  XVisualInfo *vis;
  XSetWindowAttributes swa;
  Window win;
  GLXContext ctx;
  Atom wm_delete;
  int w = 320, h = 240, run = 1;
  float angle = 0;
  if (!dpy) {
    fprintf(stderr, "xcube: no X display\n");
    return 1;
  }
  vis = glXChooseVisual(dpy, DefaultScreen(dpy), attribs);
  if (!vis) {
    fprintf(stderr, "xcube: no visual\n");
    return 1;
  }
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vis->screen), vis->visual, AllocNone);
  swa.border_pixel = 0;
  swa.event_mask = KeyPressMask | StructureNotifyMask;
  win = XCreateWindow(dpy, RootWindow(dpy, vis->screen), 0, 0, (unsigned)w, (unsigned)h, 0, vis->depth,
                      InputOutput, vis->visual, CWColormap | CWBorderPixel | CWEventMask, &swa);
  XStoreName(dpy, win, "xcube");
  wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(dpy, win, &wm_delete, 1);
  XMapWindow(dpy, win);
  ctx = glXCreateContext(dpy, vis, NULL, True);
  glXMakeCurrent(dpy, win, ctx);
  glEnable(GL_DEPTH_TEST);
  while (run) {
    while (XPending(dpy)) {
      XEvent ev;
      XNextEvent(dpy, &ev);
      if (ev.type == ConfigureNotify) {
        w = ev.xconfigure.width;
        h = ev.xconfigure.height;
      } else if (ev.type == KeyPress) {
        KeySym k = XLookupKeysym(&ev.xkey, 0);
        if (k == XK_Escape || k == XK_q) run = 0;
      } else if (ev.type == ClientMessage && (Atom)ev.xclient.data.l[0] == wm_delete) {
        run = 0;
      }
    }
    draw(angle, w, h);
    glXSwapBuffers(dpy, win);
    angle += 2.0f;
  }
  glXMakeCurrent(dpy, None, NULL);
  glXDestroyContext(dpy, ctx);
  XDestroyWindow(dpy, win);
  XCloseDisplay(dpy);
  return 0;
}
