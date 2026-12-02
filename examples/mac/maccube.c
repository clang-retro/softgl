/* maccube.c - a turning cube in a Mac OS window, with the AGL calls of
 * softgl, for 68k Macs. Click the mouse or press a key to stop.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <AGL/agl.h>
#include <Events.h>
#include <Fonts.h>
#include <MacWindows.h>
#include <Quickdraw.h>

QDGlobals qd;

/* Draws the cube, turned by angle degrees, in a viewport of w x h. */
static void draw(float angle, int w, int h) {
  static const float v[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
  static const int f[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 4, 7, 3}, {1, 2, 6, 5}};
  static const float col[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}};
  int i, k;
  glViewport(0, 0, w, h);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glFrustum(-0.6, 0.6, -0.45, 0.45, 1.0, 20.0);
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

/* Opens the window and turns the cube until a click or a key. */
int main(void) {
  GLint attr[] = {AGL_RGBA, AGL_DOUBLEBUFFER, AGL_DEPTH_SIZE, 16, AGL_NONE};
  Rect bounds = {60, 20, 60 + 120, 20 + 160};
  WindowPtr win;
  AGLPixelFormat fmt;
  AGLContext ctx;
  EventRecord ev;
  float angle = 0;
  InitGraf(&qd.thePort);
  InitFonts();
  InitWindows();
  InitCursor();
  FlushEvents(everyEvent, 0);
  win = NewWindow(NULL, &bounds, (ConstStringPtr) "\pmaccube", true, 0, (WindowPtr)-1, false, 0);
  fmt = aglChoosePixelFormat(NULL, 0, attr);
  ctx = fmt ? aglCreateContext(fmt, NULL) : NULL;
  aglDestroyPixelFormat(fmt);
  if (!win || !ctx) return 1;
  aglSetDrawable(ctx, (AGLDrawable)win);
  aglSetCurrentContext(ctx);
  glEnable(GL_DEPTH_TEST);
  for (;;) {
    draw(angle, 160, 120);
    aglSwapBuffers(ctx);
    angle += 5.0f;
    if (GetNextEvent(mDownMask | keyDownMask, &ev)) break;
  }
  aglSetCurrentContext(NULL);
  aglSetDrawable(ctx, NULL);
  aglDestroyContext(ctx);
  DisposeWindow(win);
  return 0;
}
