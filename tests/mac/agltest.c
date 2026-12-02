/* agltest.c - the test of the AGL calls of softgl (backends/mac/agl.c)
 * on a 68k Mac. It draws off screen and in a window, and prints "all
 * ok" when each check passes. tools/sim68k.py of mac-sdk runs it:
 *
 *     sim68k.py --os --files --exit-anywhere agltest-68k.bin
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <AGL/agl.h>
#include <Fonts.h>
#include <MacWindows.h>
#include <Quickdraw.h>

QDGlobals qd;

static int failures;

/* Prints a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAILED %s\n", what);
    failures++;
  }
}

/* Draws a frame: a red background with a green square in the middle. */
static void draw_scene(int w, int h) {
  glViewport(0, 0, w, h);
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glColor3f(0, 1, 0);
  glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
}

/* Off screen: the pixels are 32-bit ARGB in the memory of the program. */
static void test_offscreen(void) {
  static uint32_t pixels[32 * 32];
  GLint attr[] = {AGL_RGBA, AGL_OFFSCREEN, AGL_DEPTH_SIZE, 16, AGL_NONE};
  AGLPixelFormat fmt = aglChoosePixelFormat(NULL, 0, attr);
  AGLContext ctx;
  GLint v = 0;
  check("aglChoosePixelFormat", fmt != NULL);
  if (!fmt) return;
  check("aglDescribePixelFormat", aglDescribePixelFormat(fmt, AGL_OFFSCREEN, &v) && v == 1);
  ctx = aglCreateContext(fmt, NULL);
  aglDestroyPixelFormat(fmt);
  check("aglCreateContext", ctx != NULL);
  if (!ctx) return;
  check("aglSetOffScreen", aglSetOffScreen(ctx, 32, 32, 32 * 4, pixels));
  check("aglSetCurrentContext", aglSetCurrentContext(ctx));
  check("aglGetCurrentContext", aglGetCurrentContext() == ctx);
  draw_scene(32, 32);
  glFinish();
  check("off screen: the background is red", (pixels[0] & 0xFFFFFF) == 0xFF0000);
  check("off screen: the square is green", (pixels[16 * 32 + 16] & 0xFFFFFF) == 0x00FF00);
  check("glGetString(GL_VERSION)", glGetString(GL_VERSION) != NULL);
  check("aglSetFullScreen is not available", !aglSetFullScreen(ctx, 640, 480, 0, 0));
  check("aglGetError", aglGetError() == AGL_BAD_FULLSCREEN && aglGetError() == AGL_NO_ERROR);
  aglSetCurrentContext(NULL);
  check("no current context", aglGetCurrentContext() == NULL);
  aglDestroyContext(ctx);
}

/* A window: aglSwapBuffers copies the frame with CopyBits. */
static void test_window(void) {
  GLint attr[] = {AGL_RGBA, AGL_DOUBLEBUFFER, AGL_DEPTH_SIZE, 16, AGL_NONE};
  GLint rect[4] = {8, 8, 16, 16}, got[4] = {0, 0, 0, 0};
  AGLPixelFormat fmt = aglChoosePixelFormat(NULL, 0, attr);
  AGLContext ctx = fmt ? aglCreateContext(fmt, NULL) : NULL;
  Rect bounds = {60, 40, 60 + 48, 40 + 64};
  WindowPtr win = NewWindow(NULL, &bounds, (ConstStringPtr) "\pagltest", true, 0, (WindowPtr)-1, false, 0);
  GLubyte px[4];
  aglDestroyPixelFormat(fmt);
  check("a window context", ctx != NULL && win != NULL);
  if (!ctx || !win) return;
  check("aglSetDrawable", aglSetDrawable(ctx, (AGLDrawable)win));
  check("aglGetDrawable", aglGetDrawable(ctx) == (AGLDrawable)win);
  aglSetCurrentContext(ctx);
  draw_scene(64, 48);
  glReadPixels(32, 24, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  check("the window buffer is 64 x 48", px[0] == 0 && px[1] == 255);
  aglSwapBuffers(ctx);

  /* AGL_SWAP_RECT copies only a part. */
  check("aglSetInteger(AGL_SWAP_RECT)", aglSetInteger(ctx, AGL_SWAP_RECT, rect));
  check("aglEnable(AGL_SWAP_RECT)", aglEnable(ctx, AGL_SWAP_RECT));
  check("aglIsEnabled(AGL_SWAP_RECT)", aglIsEnabled(ctx, AGL_SWAP_RECT));
  check("aglGetInteger(AGL_SWAP_RECT)", aglGetInteger(ctx, AGL_SWAP_RECT, got) && got[2] == 16);
  aglSwapBuffers(ctx);
  aglDisable(ctx, AGL_SWAP_RECT);
  check("aglUpdateContext", aglUpdateContext(ctx));
  aglSetCurrentContext(NULL);
  aglSetDrawable(ctx, NULL);
  aglDestroyContext(ctx);
  DisposeWindow(win);
}

/* Runs the tests. */
int main(void) {
  GLint major = 0, minor = 0;
  InitGraf(&qd.thePort);
  InitFonts();
  InitWindows();
  InitCursor();
  aglGetVersion(&major, &minor);
  check("aglGetVersion", major == 2);
  test_offscreen();
  test_window();
  if (!failures) printf("all ok\n");
  return failures ? 1 : 0;
}
