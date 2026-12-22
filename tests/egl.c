/* egl.c - the tests of EGL 1.4 and the OpenGL ES 1.1 headers of softgl:
 * the display, the configs, pbuffer and window surfaces, OpenGL ES and
 * OpenGL contexts, the swap of a window, the errors and
 * eglGetProcAddress.
 *
 * This test uses only the headers <GLES/glext.h> and <EGL/egl.h>, thus
 * it also shows that those headers are complete.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <EGL/egl.h>
#include <GLES/glext.h>
#include <stdio.h>
#include <string.h>

#include "softgl.h"

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

/* What the present function of the test window saw. */
static struct {
  int calls;
  uint32_t center;
  int width;
} shown;

/* The present function of the test window: keeps the pixel at the
 * center of the picture. */
static void present(struct sgl_egl_window *win, const void *pixels, long rowpixels) {
  const uint32_t *p = (const uint32_t *)pixels;
  shown.calls++;
  shown.width = win->width;
  shown.center = p[(win->height / 2) * rowpixels + win->width / 2] & 0xFFFFFF;
}

/* Gives the RGB value of the pixel at x, y of the current surface. */
static uint32_t read_rgb(int x, int y) {
  GLubyte p[4] = {0, 0, 0, 0};
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
}

/* Tests the display and the configs. Gives the config with depth and
 * stencil buffers that can draw to windows and pbuffers. */
static EGLConfig test_configs(EGLDisplay dpy) {
  static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT,
                                EGL_SURFACE_TYPE,    EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                                EGL_DEPTH_SIZE,      16,
                                EGL_SAMPLES,         0,
                                EGL_NONE};
  static const EGLint bad[] = {EGL_RED_SIZE, 16, EGL_NONE};
  EGLint major = 0, minor = 0, n = 0, v = 0;
  EGLConfig cfg = NULL;
  const char *apis;
  check("eglInitialize", eglInitialize(dpy, &major, &minor) && major == 1 && minor == 4);
  apis = eglQueryString(dpy, EGL_CLIENT_APIS);
  check("EGL_CLIENT_APIS has OpenGL_ES", apis && strstr(apis, "OpenGL_ES") != NULL);
  check("eglGetConfigs count", eglGetConfigs(dpy, NULL, 0, &n) && n == 4);
  check("eglChooseConfig", eglChooseConfig(dpy, want, &cfg, 1, &n) && n == 1);
  check("the config has a depth buffer", eglGetConfigAttrib(dpy, cfg, EGL_DEPTH_SIZE, &v) && v >= 16);
  check("the config has red bits", eglGetConfigAttrib(dpy, cfg, EGL_RED_SIZE, &v) && v == 8);
  check("eglChooseConfig of 16 red bits", eglChooseConfig(dpy, bad, &cfg, 1, &n) && n == 0);
  eglChooseConfig(dpy, want, &cfg, 1, &n);
  return cfg;
}

/* Tests a pbuffer surface with an OpenGL ES 1.1 context, and the
 * errors of eglCreateContext and eglMakeCurrent. */
static void test_pbuffer(EGLDisplay dpy, EGLConfig cfg) {
  static const EGLint size[] = {EGL_WIDTH, 32, EGL_HEIGHT, 16, EGL_NONE};
  static const EGLint es1[] = {EGL_CONTEXT_CLIENT_VERSION, 1, EGL_NONE};
  static const EGLint es3[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, size);
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, es1);
  EGLint v = 0;
  const char *ver;
  check("eglCreatePbufferSurface", pb != EGL_NO_SURFACE);
  check("eglCreateContext", ctx != EGL_NO_CONTEXT);
  check("eglQuerySurface width", eglQuerySurface(dpy, pb, EGL_WIDTH, &v) && v == 32);
  check("eglCreateContext of version 3",
        eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, es3) == EGL_NO_CONTEXT && eglGetError() == EGL_BAD_MATCH);
  check("eglMakeCurrent of a bad surface",
        !eglMakeCurrent(dpy, (EGLSurface)&v, (EGLSurface)&v, ctx) && eglGetError() == EGL_BAD_SURFACE);
  check("eglMakeCurrent", eglMakeCurrent(dpy, pb, pb, ctx));
  check("eglGetCurrentContext", eglGetCurrentContext() == ctx);
  ver = (const char *)glGetString(GL_VERSION);
  check("an OpenGL ES 1.1 context", ver && strncmp(ver, "OpenGL ES-CM 1.1", 16) == 0);
  glClearColorx(0, 0x10000, 0, 0x10000);
  glClear(GL_COLOR_BUFFER_BIT);
  check("the pbuffer is green", read_rgb(31, 15) == 0x00FF00);
  check("eglSwapBuffers of a pbuffer", eglSwapBuffers(dpy, pb));
  check("eglDestroySurface while current", eglDestroySurface(dpy, pb));
  check("eglDestroyContext while current", eglDestroyContext(dpy, ctx));
  check("the context stays current", eglGetCurrentContext() == ctx);
  check("eglMakeCurrent of no context", eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
  check("no current context", eglGetCurrentContext() == EGL_NO_CONTEXT);
}

/* Tests a window surface: a fixed-point quad is drawn, eglSwapBuffers
 * gives the picture to the window, and the surface takes the new size
 * of the window at the next swap. */
static void test_window(EGLDisplay dpy, EGLConfig cfg) {
  static const GLfixed quad[8] = {-0x10000, -0x10000, 0x10000, -0x10000, 0x10000, 0x10000, -0x10000, 0x10000};
  struct sgl_egl_window win = {40, 30, present, NULL};
  EGLSurface s = eglCreateWindowSurface(dpy, cfg, &win, NULL);
  EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, NULL);
  EGLint v = 0;
  check("eglCreateWindowSurface", s != EGL_NO_SURFACE);
  check("eglMakeCurrent of the window", eglMakeCurrent(dpy, s, s, ctx));
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glColor4ub(255, 0, 255, 255);
  glVertexPointer(2, GL_FIXED, 0, quad);
  glEnableClientState(GL_VERTEX_ARRAY);
  glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
  glDisableClientState(GL_VERTEX_ARRAY);
  check("eglSwapBuffers of the window", eglSwapBuffers(dpy, s));
  check("the window shows the quad", shown.calls == 1 && shown.center == 0xFF00FF);
  win.width = 20;
  eglSwapBuffers(dpy, s);
  check("the surface takes the new width", eglQuerySurface(dpy, s, EGL_WIDTH, &v) && v == 20);
  check("eglGetCurrentSurface", eglGetCurrentSurface(EGL_DRAW) == s);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, s);
  eglDestroyContext(dpy, ctx);
}

/* Tests an OpenGL context (eglBindAPI) and eglGetProcAddress. */
static void test_opengl(EGLDisplay dpy, EGLConfig cfg) {
  static const EGLint size[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
  EGLSurface pb;
  EGLContext ctx;
  const char *ver;
  check("eglBindAPI of OpenGL", eglBindAPI(EGL_OPENGL_API) && eglQueryAPI() == EGL_OPENGL_API);
  pb = eglCreatePbufferSurface(dpy, cfg, size);
  ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, NULL);
  check("eglMakeCurrent of an OpenGL context", eglMakeCurrent(dpy, pb, pb, ctx));
  ver = (const char *)glGetString(GL_VERSION);
  check("an OpenGL context", ver && strncmp(ver, "OpenGL ES", 9) != 0);
  check("eglGetProcAddress of glDrawTexiOES", eglGetProcAddress("glDrawTexiOES") != NULL);
  check("eglGetProcAddress of no function", eglGetProcAddress("glNoSuchFunction") == NULL);
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(dpy, pb);
  eglDestroyContext(dpy, ctx);
  eglBindAPI(EGL_OPENGL_ES_API);
}

/* Runs the tests. */
int main(void) {
  EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  EGLConfig cfg;
  check("eglGetDisplay", dpy != EGL_NO_DISPLAY);
  check("eglGetConfigs before eglInitialize", !eglGetConfigs(dpy, NULL, 0, NULL) && eglGetError() == EGL_NOT_INITIALIZED);
  cfg = test_configs(dpy);
  test_pbuffer(dpy, cfg);
  test_window(dpy, cfg);
  test_opengl(dpy, cfg);
  check("eglTerminate", eglTerminate(dpy));
  eglReleaseThread();
  if (failures) return 1;
  printf("PASS softgl egl\n");
  return 0;
}
