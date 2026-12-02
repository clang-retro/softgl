/* pgl.h - OpenGL in Presentation Manager windows, for 32-bit OS/2: the
 * pgl calls of OS/2's OPENGL.DLL, as softgl gives them
 * (backends/os2/pgl.c). Include os2.h first, or this file includes it.
 *
 * Written from the description of the PGL calls. The values of the
 * PGL_ attributes are those of the GLX attributes, from which PGL came.
 * The layout of VISUALCONFIG is that of softgl: a program that uses the
 * fields must be compiled with this file.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef __pgl_h_
#define __pgl_h_

#ifndef __OS2_H
#include <os2.h>
#endif
#include <GL/gl.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A rendering context (a graphics context, GC). */
typedef LHANDLE HGC, *PHGC;

/* The attributes of pglChooseConfig. PGL_RGBA, PGL_DOUBLEBUFFER and
 * PGL_STEREO have no value. The others have a value, a minimum. The list
 * ends with PGL_None. */
#define PGL_None             0
#define PGL_USE_GL           1
#define PGL_BUFFER_SIZE      2
#define PGL_LEVEL            3
#define PGL_RGBA             4
#define PGL_DOUBLEBUFFER     5
#define PGL_STEREO           6
#define PGL_AUX_BUFFERS      7
#define PGL_RED_SIZE         8
#define PGL_GREEN_SIZE       9
#define PGL_BLUE_SIZE        10
#define PGL_ALPHA_SIZE       11
#define PGL_DEPTH_SIZE       12
#define PGL_STENCIL_SIZE     13
#define PGL_ACCUM_RED_SIZE   14
#define PGL_ACCUM_GREEN_SIZE 15
#define PGL_ACCUM_BLUE_SIZE  16
#define PGL_ACCUM_ALPHA_SIZE 17
/* Not in GLX: a single-buffered configuration only. */
#define PGL_SINGLEBUFFER     18

/* pglQueryCapability: the bits of the result. */
#define PGL_CAP_OPENGL       0x0001 /* OpenGL is available */
#define PGL_CAP_DIRECT       0x0002 /* the rendering is direct */
#define PGL_CAP_SOFTWARE     0x0004 /* the rendering is in software */

/* A configuration of the buffers (a visual). */
typedef struct _VISUALCONFIG {
    int vid;              /* the number of the configuration, from 1 */
    int rgba;             /* 1: RGBA, 0: color index */
    int redSize, greenSize, blueSize, alphaSize;
    unsigned long redMask, greenMask, blueMask;
    int accumRedSize, accumGreenSize, accumBlueSize, accumAlphaSize;
    int doubleBuffer;
    int stereo;
    int bufferSize;       /* the bits of a color index, or of a pixel */
    int depthSize;
    int stencilSize;
    int auxBuffers;
    int level;
    struct _VISUALCONFIG *pNext;
} VISUALCONFIG, *PVISUALCONFIG;

LONG           APIENTRY pglQueryCapability(HAB hab);
void           APIENTRY pglQueryVersion(HAB hab, int *major, int *minor);
PVISUALCONFIG  APIENTRY pglChooseConfig(HAB hab, int *attribList);
PVISUALCONFIG *APIENTRY pglQueryConfigs(HAB hab);
HGC            APIENTRY pglCreateContext(HAB hab, PVISUALCONFIG pVisualConfig,
                                         HGC shareList, BOOL isDirect);
BOOL           APIENTRY pglDestroyContext(HAB hab, HGC hgc);
BOOL           APIENTRY pglCopyContext(HAB hab, HGC hgcSrc, HGC hgcDst, GLuint mask);
BOOL           APIENTRY pglMakeCurrent(HAB hab, HGC hgc, HWND hwnd);
LONG           APIENTRY pglIsIndirect(HAB hab, HGC hgc);
HGC            APIENTRY pglGetCurrentContext(HAB hab);
HWND           APIENTRY pglGetCurrentWindow(HAB hab);
void           APIENTRY pglWaitGL(HAB hab);
void           APIENTRY pglWaitPM(HAB hab);
void           APIENTRY pglSwapBuffers(HAB hab, HWND hwnd);
HPS            APIENTRY pglGrabFrontBitmap(HAB hab, HPS *phps, HBITMAP *phbitmap);
LONG           APIENTRY pglReleaseFrontBitmap(HAB hab);
BOOL           APIENTRY pglUseFont(HAB hab, HPS hps, FATTRS *fontAttribs, LONG logicalId,
                                   int first, int count, int listBase);
LONG           APIENTRY pglSelectColorIndexPalette(HAB hab, HPAL hpal, HGC hgc);

#ifdef __cplusplus
}
#endif

#endif /* __pgl_h_ */
