/* glx.h - OpenGL in X11 windows: the GLX 1.3 calls, as softgl gives
 * them (backends/x11/glx.c). Include it after X11/Xlib.h, or this file
 * includes it.
 *
 * Written from the description of the GLX calls. softgl draws in
 * memory and copies each frame to the drawable with XPutImage. The X
 * server does not need the GLX extension.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef __glx_h__
#define __glx_h__

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <GL/gl.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GLX_VERSION_1_0 1
#define GLX_VERSION_1_1 1
#define GLX_VERSION_1_2 1
#define GLX_VERSION_1_3 1
#define GLX_ARB_get_proc_address 1

/* A rendering context, and the drawables. A GLX drawable is an X
 * window, a GLX pixmap or a pbuffer. */
typedef struct __GLXcontextRec *GLXContext;
typedef struct __GLXFBConfigRec *GLXFBConfig;
typedef XID GLXDrawable;
typedef XID GLXPixmap;
typedef XID GLXWindow;
typedef XID GLXPbuffer;
typedef XID GLXContextID;

/* The attributes of glXChooseVisual and glXGetConfig. GLX_USE_GL,
 * GLX_RGBA, GLX_DOUBLEBUFFER and GLX_STEREO have no value in a list of
 * glXChooseVisual. The others have a value, a minimum. The list ends
 * with None. */
#define GLX_USE_GL 1
#define GLX_BUFFER_SIZE 2
#define GLX_LEVEL 3
#define GLX_RGBA 4
#define GLX_DOUBLEBUFFER 5
#define GLX_STEREO 6
#define GLX_AUX_BUFFERS 7
#define GLX_RED_SIZE 8
#define GLX_GREEN_SIZE 9
#define GLX_BLUE_SIZE 10
#define GLX_ALPHA_SIZE 11
#define GLX_DEPTH_SIZE 12
#define GLX_STENCIL_SIZE 13
#define GLX_ACCUM_RED_SIZE 14
#define GLX_ACCUM_GREEN_SIZE 15
#define GLX_ACCUM_BLUE_SIZE 16
#define GLX_ACCUM_ALPHA_SIZE 17

/* The errors of glXGetConfig. */
#define GLX_BAD_SCREEN 1
#define GLX_BAD_ATTRIBUTE 2
#define GLX_NO_EXTENSION 3
#define GLX_BAD_VISUAL 4
#define GLX_BAD_CONTEXT 5
#define GLX_BAD_VALUE 6
#define GLX_BAD_ENUM 7

/* The names of glXQueryServerString and glXGetClientString. */
#define GLX_VENDOR 1
#define GLX_VERSION 2
#define GLX_EXTENSIONS 3

/* GLX 1.3: the attributes of the frame buffer configurations. */
#define GLX_CONFIG_CAVEAT 0x20
#define GLX_X_VISUAL_TYPE 0x22
#define GLX_TRANSPARENT_TYPE 0x23
#define GLX_TRANSPARENT_INDEX_VALUE 0x24
#define GLX_TRANSPARENT_RED_VALUE 0x25
#define GLX_TRANSPARENT_GREEN_VALUE 0x26
#define GLX_TRANSPARENT_BLUE_VALUE 0x27
#define GLX_TRANSPARENT_ALPHA_VALUE 0x28
#define GLX_DONT_CARE 0xFFFFFFFF
#define GLX_NONE 0x8000
#define GLX_SLOW_CONFIG 0x8001
#define GLX_TRUE_COLOR 0x8002
#define GLX_DIRECT_COLOR 0x8003
#define GLX_PSEUDO_COLOR 0x8004
#define GLX_STATIC_COLOR 0x8005
#define GLX_GRAY_SCALE 0x8006
#define GLX_STATIC_GRAY 0x8007
#define GLX_TRANSPARENT_RGB 0x8008
#define GLX_TRANSPARENT_INDEX 0x8009
#define GLX_VISUAL_ID 0x800B
#define GLX_SCREEN 0x800C
#define GLX_NON_CONFORMANT_CONFIG 0x800D
#define GLX_DRAWABLE_TYPE 0x8010
#define GLX_RENDER_TYPE 0x8011
#define GLX_X_RENDERABLE 0x8012
#define GLX_FBCONFIG_ID 0x8013
#define GLX_RGBA_TYPE 0x8014
#define GLX_COLOR_INDEX_TYPE 0x8015
#define GLX_MAX_PBUFFER_WIDTH 0x8016
#define GLX_MAX_PBUFFER_HEIGHT 0x8017
#define GLX_MAX_PBUFFER_PIXELS 0x8018
#define GLX_PRESERVED_CONTENTS 0x801B
#define GLX_LARGEST_PBUFFER 0x801C
#define GLX_WIDTH 0x801D
#define GLX_HEIGHT 0x801E
#define GLX_EVENT_MASK 0x801F
#define GLX_DAMAGED 0x8020
#define GLX_SAVED 0x8021
#define GLX_WINDOW 0x8022
#define GLX_PBUFFER 0x8023
#define GLX_PBUFFER_HEIGHT 0x8040
#define GLX_PBUFFER_WIDTH 0x8041

/* The bits of GLX_DRAWABLE_TYPE, GLX_RENDER_TYPE and GLX_EVENT_MASK. */
#define GLX_WINDOW_BIT 0x00000001
#define GLX_PIXMAP_BIT 0x00000002
#define GLX_PBUFFER_BIT 0x00000004
#define GLX_RGBA_BIT 0x00000001
#define GLX_COLOR_INDEX_BIT 0x00000002
#define GLX_PBUFFER_CLOBBER_MASK 0x08000000

/* The bits of the buffers in a GLXPbufferClobberEvent. */
#define GLX_FRONT_LEFT_BUFFER_BIT 0x00000001
#define GLX_FRONT_RIGHT_BUFFER_BIT 0x00000002
#define GLX_BACK_LEFT_BUFFER_BIT 0x00000004
#define GLX_BACK_RIGHT_BUFFER_BIT 0x00000008
#define GLX_AUX_BUFFERS_BIT 0x00000010
#define GLX_DEPTH_BUFFER_BIT 0x00000020
#define GLX_STENCIL_BUFFER_BIT 0x00000040
#define GLX_ACCUM_BUFFER_BIT 0x00000080

/* GLX_ARB_multisample. softgl has no multisample buffer. */
#define GLX_SAMPLE_BUFFERS 100000
#define GLX_SAMPLES 100001

/* GLX 1.0 to 1.2. */
XVisualInfo *glXChooseVisual(Display *dpy, int screen, int *attribList);
GLXContext glXCreateContext(Display *dpy, XVisualInfo *vis, GLXContext shareList, Bool direct);
void glXDestroyContext(Display *dpy, GLXContext ctx);
Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx);
void glXCopyContext(Display *dpy, GLXContext src, GLXContext dst, unsigned long mask);
void glXSwapBuffers(Display *dpy, GLXDrawable drawable);
GLXPixmap glXCreateGLXPixmap(Display *dpy, XVisualInfo *vis, Pixmap pixmap);
void glXDestroyGLXPixmap(Display *dpy, GLXPixmap pixmap);
Bool glXQueryExtension(Display *dpy, int *errorBase, int *eventBase);
Bool glXQueryVersion(Display *dpy, int *major, int *minor);
Bool glXIsDirect(Display *dpy, GLXContext ctx);
int glXGetConfig(Display *dpy, XVisualInfo *vis, int attrib, int *value);
GLXContext glXGetCurrentContext(void);
GLXDrawable glXGetCurrentDrawable(void);
void glXWaitGL(void);
void glXWaitX(void);
void glXUseXFont(Font font, int first, int count, int listBase);
const char *glXQueryExtensionsString(Display *dpy, int screen);
const char *glXQueryServerString(Display *dpy, int screen, int name);
const char *glXGetClientString(Display *dpy, int name);
Display *glXGetCurrentDisplay(void);

/* GLX 1.3. */
GLXFBConfig *glXChooseFBConfig(Display *dpy, int screen, const int *attribList, int *nitems);
GLXFBConfig *glXGetFBConfigs(Display *dpy, int screen, int *nelements);
int glXGetFBConfigAttrib(Display *dpy, GLXFBConfig config, int attribute, int *value);
XVisualInfo *glXGetVisualFromFBConfig(Display *dpy, GLXFBConfig config);
GLXWindow glXCreateWindow(Display *dpy, GLXFBConfig config, Window win, const int *attribList);
void glXDestroyWindow(Display *dpy, GLXWindow win);
GLXPixmap glXCreatePixmap(Display *dpy, GLXFBConfig config, Pixmap pixmap, const int *attribList);
void glXDestroyPixmap(Display *dpy, GLXPixmap pixmap);
GLXPbuffer glXCreatePbuffer(Display *dpy, GLXFBConfig config, const int *attribList);
void glXDestroyPbuffer(Display *dpy, GLXPbuffer pbuf);
void glXQueryDrawable(Display *dpy, GLXDrawable draw, int attribute, unsigned int *value);
GLXContext glXCreateNewContext(Display *dpy, GLXFBConfig config, int renderType, GLXContext shareList,
                               Bool direct);
Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read, GLXContext ctx);
GLXDrawable glXGetCurrentReadDrawable(void);
int glXQueryContext(Display *dpy, GLXContext ctx, int attribute, int *value);
void glXSelectEvent(Display *dpy, GLXDrawable draw, unsigned long eventMask);
void glXGetSelectedEvent(Display *dpy, GLXDrawable draw, unsigned long *eventMask);

/* GLX_ARB_get_proc_address and GLX 1.4. */
typedef void (*__GLXextFuncPtr)(void);
__GLXextFuncPtr glXGetProcAddressARB(const GLubyte *procName);
__GLXextFuncPtr glXGetProcAddress(const GLubyte *procName);

#ifdef __cplusplus
}
#endif

#endif
