/* eglplatform.h - the system types of EGL for softgl.
 *
 * softgl draws into memory, thus a native window is a struct
 * sgl_egl_window (softgl.h): its size, and the function that shows the
 * picture at eglSwapBuffers. The native display and pixmap types are
 * not used.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef __eglplatform_h_
#define __eglplatform_h_

#include <KHR/khrplatform.h>

#ifndef EGLAPI
#define EGLAPI KHRONOS_APICALL
#endif
#ifndef EGLAPIENTRY
#define EGLAPIENTRY KHRONOS_APIENTRY
#endif
#define EGLAPIENTRYP EGLAPIENTRY *

struct sgl_egl_window;

typedef void *EGLNativeDisplayType;
typedef void *EGLNativePixmapType;
typedef struct sgl_egl_window *EGLNativeWindowType;

/* The EGL 1.0 names. */
typedef EGLNativeDisplayType NativeDisplayType;
typedef EGLNativePixmapType NativePixmapType;
typedef EGLNativeWindowType NativeWindowType;

typedef khronos_int32_t EGLint;

#endif /* __eglplatform_h_ */
