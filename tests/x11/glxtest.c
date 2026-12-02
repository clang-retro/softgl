/* glxtest.c - the test of the GLX calls of softgl (backends/x11/glx.c).
 * It needs an X server: run it with DISPLAY set, for example in Xvfb.
 *
 *     glxtest
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/glx.h>

static int failures;

/* Records a failure named what when cond is 0. */
static void check(const char *what, int cond) {
  if (!cond) {
    printf("FAIL %s\n", what);
    failures++;
  }
}

/* Gives the color (0xRRGGBB) of the pixel at x, y (y down) of an X
 * drawable of visual vis. */
static unsigned long pixel_of(Display *dpy, Drawable d, const XVisualInfo *vis, int x, int y) {
  XImage *img = XGetImage(dpy, d, x, y, 1, 1, AllPlanes, ZPixmap);
  unsigned long p, r, g, b;
  int rs = 0, gs = 0, bs = 0;
  if (!img) return 0xDEAD;
  p = XGetPixel(img, 0, 0);
  XDestroyImage(img);
  while (rs < 32 && !((vis->red_mask >> rs) & 1)) rs++;
  while (gs < 32 && !((vis->green_mask >> gs) & 1)) gs++;
  while (bs < 32 && !((vis->blue_mask >> bs) & 1)) bs++;
  r = (p & vis->red_mask) >> rs;
  g = (p & vis->green_mask) >> gs;
  b = (p & vis->blue_mask) >> bs;
  return (r << 16) | (g << 8) | b;
}

/* Draws a frame: a red background with a green square in the middle. */
static void draw_scene(void) {
  glViewport(0, 0, 64, 64);
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glColor3f(0, 1, 0);
  glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
}

/* A double-buffered RGBA window: glXSwapBuffers shows the frame. */
static void test_window(Display *dpy) {
  int attribs[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 1, GLX_DEPTH_SIZE, 16, None};
  int single[] = {GLX_RGBA, None};
  XVisualInfo *vis = glXChooseVisual(dpy, DefaultScreen(dpy), attribs), *vs;
  XSetWindowAttributes swa;
  Window win;
  GLXContext ctx;
  int v = 0;
  check("glXChooseVisual", vis != NULL);
  if (!vis) return;
  check("GLX_DOUBLEBUFFER", glXGetConfig(dpy, vis, GLX_DOUBLEBUFFER, &v) == 0 && v == 1);
  check("GLX_RGBA", glXGetConfig(dpy, vis, GLX_RGBA, &v) == 0 && v == 1);
  check("GLX_DEPTH_SIZE", glXGetConfig(dpy, vis, GLX_DEPTH_SIZE, &v) == 0 && v >= 16);
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vis->screen), vis->visual, AllocNone);
  swa.border_pixel = 0;
  win = XCreateWindow(dpy, RootWindow(dpy, vis->screen), 0, 0, 64, 64, 0, vis->depth, InputOutput, vis->visual,
                      CWColormap | CWBorderPixel, &swa);
  XMapWindow(dpy, win);
  XSync(dpy, False);
  ctx = glXCreateContext(dpy, vis, NULL, True);
  check("glXCreateContext", ctx != NULL);
  check("glXIsDirect", glXIsDirect(dpy, ctx));
  check("glXMakeCurrent", glXMakeCurrent(dpy, win, ctx));
  check("glXGetCurrentContext", glXGetCurrentContext() == ctx);
  check("glXGetCurrentDrawable", glXGetCurrentDrawable() == win);
  check("glXGetCurrentDisplay", glXGetCurrentDisplay() == dpy);
  check("glGetString(GL_VERSION)", glGetString(GL_VERSION) != NULL);
  draw_scene();
  glXSwapBuffers(dpy, win);
  XSync(dpy, False);
  check("the window: the background is red", pixel_of(dpy, win, vis, 2, 2) == 0xFF0000);
  check("the window: the square is green", pixel_of(dpy, win, vis, 32, 32) == 0x00FF00);

  /* A new size of the window: the next frame has the new size. */
  XResizeWindow(dpy, win, 96, 80);
  XSync(dpy, False);
  glXSwapBuffers(dpy, win);
  glViewport(0, 0, 96, 80);
  glClearColor(0, 0, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glXSwapBuffers(dpy, win);
  XSync(dpy, False);
  check("the window: a new size", pixel_of(dpy, win, vis, 90, 75) == 0x0000FF);

  /* glXUseXFont: the font "fixed" draws text. */
  {
    Font font = XLoadFont(dpy, "fixed");
    GLuint base = glGenLists(128);
    GLboolean valid = GL_FALSE;
    glXUseXFont(font, 0, 128, (int)base);
    check("glXUseXFont makes lists", glIsList(base + 'A'));
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 96, 0, 80, -1, 1);
    glColor3f(1, 1, 1);
    glRasterPos2i(10, 10);
    glListBase(base);
    glCallLists(4, GL_UNSIGNED_BYTE, "HHHH");
    glGetBooleanv(GL_CURRENT_RASTER_POSITION_VALID, &valid);
    {
      GLfloat pos[4];
      glGetFloatv(GL_CURRENT_RASTER_POSITION, pos);
      check("glXUseXFont moves the raster position", valid && pos[0] > 20.0f);
    }
    {
      GLubyte buf[96 * 20 * 4];
      int i, lit = 0;
      glReadPixels(0, 5, 96, 20, GL_RGBA, GL_UNSIGNED_BYTE, buf);
      for (i = 0; i < 96 * 20; i++) lit += buf[i * 4] > 128;
      check("glXUseXFont draws the characters", lit > 20);
    }
    glDeleteLists(base, 128);
    XUnloadFont(dpy, font);
  }

  glXMakeCurrent(dpy, None, NULL);
  check("no current context", glXGetCurrentContext() == NULL);
  glXDestroyContext(dpy, ctx);

  /* Without GLX_DOUBLEBUFFER, the visual is single buffered and
   * glFinish shows the frame. */
  vs = glXChooseVisual(dpy, DefaultScreen(dpy), single);
  check("glXChooseVisual of a single-buffered visual", vs != NULL);
  if (vs) {
    check("single buffered", glXGetConfig(dpy, vs, GLX_DOUBLEBUFFER, &v) == 0 && v == 0);
    ctx = glXCreateContext(dpy, vs, NULL, True);
    glXMakeCurrent(dpy, win, ctx);
    glViewport(0, 0, 96, 80);
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    XSync(dpy, False);
    check("single buffered: glFinish shows the frame", pixel_of(dpy, win, vs, 4, 4) == 0xFFFF00);
    glXMakeCurrent(dpy, None, NULL);
    glXDestroyContext(dpy, ctx);
    XFree(vs);
  }
  XDestroyWindow(dpy, win);
  XFree(vis);
}

/* A GLX pixmap: glFinish copies the frame to the X pixmap. */
static void test_pixmap(Display *dpy) {
  int attribs[] = {GLX_RGBA, GLX_DEPTH_SIZE, 16, None};
  XVisualInfo *vis = glXChooseVisual(dpy, DefaultScreen(dpy), attribs);
  Pixmap pm;
  GLXPixmap gp;
  GLXContext ctx;
  if (!vis) return;
  pm = XCreatePixmap(dpy, RootWindow(dpy, vis->screen), 64, 64, (unsigned)vis->depth);
  gp = glXCreateGLXPixmap(dpy, vis, pm);
  check("glXCreateGLXPixmap", gp != None);
  ctx = glXCreateContext(dpy, vis, NULL, True);
  check("glXMakeCurrent on a pixmap", glXMakeCurrent(dpy, gp, ctx));
  draw_scene();
  glFinish();
  XSync(dpy, False);
  check("the pixmap: the background is red", pixel_of(dpy, pm, vis, 2, 2) == 0xFF0000);
  check("the pixmap: the square is green", pixel_of(dpy, pm, vis, 32, 32) == 0x00FF00);
  glXMakeCurrent(dpy, None, NULL);
  glXDestroyContext(dpy, ctx);
  glXDestroyGLXPixmap(dpy, gp);
  XFreePixmap(dpy, pm);
  XFree(vis);
}

/* GLX 1.3: the frame buffer configurations and a pbuffer. */
static void test_fbconfig(Display *dpy) {
  int attribs[] = {GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT, GLX_DOUBLEBUFFER, False,
                   GLX_RED_SIZE, 8, None};
  int pb_attribs[] = {GLX_PBUFFER_WIDTH, 32, GLX_PBUFFER_HEIGHT, 16, None};
  int n = 0, v = 0;
  unsigned int w = 0, h = 0;
  GLXFBConfig *cfgs = glXChooseFBConfig(dpy, DefaultScreen(dpy), attribs, &n);
  GLXPbuffer pb;
  GLXContext ctx;
  GLubyte px[4];
  check("glXChooseFBConfig", cfgs != NULL && n > 0);
  if (!cfgs) return;
  check("GLX_DOUBLEBUFFER of the configuration", glXGetFBConfigAttrib(dpy, cfgs[0], GLX_DOUBLEBUFFER, &v) == 0 && v == 0);
  pb = glXCreatePbuffer(dpy, cfgs[0], pb_attribs);
  check("glXCreatePbuffer", pb != None);
  glXQueryDrawable(dpy, pb, GLX_WIDTH, &w);
  glXQueryDrawable(dpy, pb, GLX_HEIGHT, &h);
  check("the size of the pbuffer", w == 32 && h == 16);
  ctx = glXCreateNewContext(dpy, cfgs[0], GLX_RGBA_TYPE, NULL, True);
  check("glXCreateNewContext", ctx != NULL);
  check("glXMakeContextCurrent", glXMakeContextCurrent(dpy, pb, pb, ctx));
  check("glXQueryContext", glXQueryContext(dpy, ctx, GLX_RENDER_TYPE, &v) == 0 && v == GLX_RGBA_TYPE);
  glClearColor(0, 1, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glReadPixels(31, 15, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  check("the pbuffer", px[0] == 0 && px[1] == 255 && px[2] == 255);
  check("glXGetProcAddressARB of a GL function",
        glXGetProcAddressARB((const GLubyte *)"glActiveTextureARB") != NULL);
  check("glXGetProcAddressARB of a GLX function",
        glXGetProcAddressARB((const GLubyte *)"glXSwapBuffers") == (__GLXextFuncPtr)glXSwapBuffers);
  glXMakeContextCurrent(dpy, None, None, NULL);
  glXDestroyContext(dpy, ctx);
  glXDestroyPbuffer(dpy, pb);
  XFree(cfgs);
}

/* A 16-bit TrueColor visual, when the server has one: softgl changes
 * each pixel to the format of the visual. */
static void test_visual16(Display *dpy) {
  XVisualInfo tmpl, *vis;
  XSetWindowAttributes swa;
  Window win;
  GLXContext ctx;
  int n = 0;
  unsigned long rmax, p;
  tmpl.screen = DefaultScreen(dpy);
  tmpl.depth = 16;
  tmpl.class = TrueColor;
  vis = XGetVisualInfo(dpy, VisualScreenMask | VisualDepthMask | VisualClassMask, &tmpl, &n);
  if (!vis) {
    printf("SKIP no 16-bit visual\n");
    return;
  }
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vis->screen), vis->visual, AllocNone);
  swa.border_pixel = 0;
  win = XCreateWindow(dpy, RootWindow(dpy, vis->screen), 0, 0, 64, 64, 0, vis->depth, InputOutput, vis->visual,
                      CWColormap | CWBorderPixel, &swa);
  XMapWindow(dpy, win);
  XSync(dpy, False);
  ctx = glXCreateContext(dpy, vis, NULL, True);
  check("glXCreateContext of a 16-bit visual", ctx != NULL);
  if (ctx && glXMakeCurrent(dpy, win, ctx)) {
    draw_scene();
    glXSwapBuffers(dpy, win);
    XSync(dpy, False);
    /* The components have 5 or 6 bits: full red is the largest red. */
    for (rmax = vis->red_mask; !(rmax & 1); rmax >>= 1) continue;
    p = pixel_of(dpy, win, vis, 2, 2);
    check("16 bits: the background is red", p == rmax << 16);
    p = pixel_of(dpy, win, vis, 32, 32);
    check("16 bits: the square is green", (p >> 16) == 0 && (p & 0xFF) == 0 && (p >> 8) > 0);
    glXMakeCurrent(dpy, None, NULL);
  }
  if (ctx) glXDestroyContext(dpy, ctx);
  XDestroyWindow(dpy, win);
  XFree(vis);
}

/* Runs the tests. */
int main(void) {
  Display *dpy = XOpenDisplay(NULL);
  int major = 0, minor = 0;
  if (!dpy) {
    printf("FAIL: no X display\n");
    return 1;
  }
  check("glXQueryExtension", glXQueryExtension(dpy, NULL, NULL));
  check("glXQueryVersion", glXQueryVersion(dpy, &major, &minor) && major == 1 && minor >= 3);
  check("GLX_ARB_get_proc_address",
        strstr(glXQueryExtensionsString(dpy, DefaultScreen(dpy)), "GLX_ARB_get_proc_address") != NULL);
  test_window(dpy);
  test_pixmap(dpy);
  test_fbconfig(dpy);
  test_visual16(dpy);
  XCloseDisplay(dpy);
  if (failures) return 1;
  printf("PASS softgl glx\n");
  return 0;
}
