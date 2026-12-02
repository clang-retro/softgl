# GLX (X11)

softgl gives the GLX calls of GLX 1.3: OpenGL in X11 windows. A program
that links softgl does not need `libGL`, and the X server does not need
the GLX extension. softgl uses only Xlib calls.

The code is in `backends/x11/glx.c`. The header is `include/GL/glx.h`.
softgl wrote the header from the description of the GLX calls.

## Build

The build needs the Xlib headers and library of the target system.
Set `X11_CFLAGS` and `X11_LIBS` when they are not in the default paths:

```sh
make all x11 X11_CFLAGS=-I/usr/X11R6/include X11_LIBS="-L/usr/X11R6/lib -lX11"
```

The result is:

- `build/libsoftgl.a`: OpenGL 1.5 and GLU 1.3.
- `build/libsoftgl-x11.a`: the GLX calls.
- `build/examples/x11/xcube`: a cube that turns in an X11 window.
- `build/tests/x11/glxtest`: the test of the GLX calls.

Link a program with the two libraries, `libsoftgl-x11.a` first, then
Xlib:

```sh
cc app.c libsoftgl-x11.a libsoftgl.a -lX11 -lm -o app
```

When GLU has the NURBS (`NURBS=1`), link with the C++ compiler.

## Test

The test needs an X server. Set `DISPLAY`, or use Xvfb:

```sh
make x11
xvfb-run -a -s "-screen 0 640x480x24" build/tests/x11/glxtest
```

The CI runs the test in Xvfb at 24 bits and at 16 bits for each pixel.

## How it operates

1. softgl makes the configurations of a screen from its X visuals. A
   `TrueColor` or `DirectColor` visual gives RGBA configurations. A
   `PseudoColor` visual of 8 bits or less gives color index
   configurations. Each visual has a single-buffered configuration and a
   double-buffered configuration. Each configuration has a 24-bit depth
   buffer, an 8-bit stencil buffer and, for RGBA, a 16-bit accumulation
   buffer.
2. `glXChooseVisual` and `glXChooseFBConfig` find a configuration. The
   visuals of 24 bits and more come first. Without `GLX_DOUBLEBUFFER`,
   `glXChooseVisual` gives a single-buffered configuration.
3. softgl keeps the configuration that `glXChooseVisual` or
   `glXGetVisualFromFBConfig` gave for a visual. `glXGetConfig` and
   `glXCreateContext` use it. For a visual that softgl did not give,
   they use the double-buffered configuration.
4. Each drawable (a window, a GLX pixmap or a pbuffer) has a color
   buffer in memory. softgl draws into it.
5. `glXSwapBuffers` copies the color buffer to the drawable with
   `XPutImage`. For a single-buffered configuration, `glFlush` and
   `glFinish` also copy it.
6. When the format of the visual is 32 bits with 8 bits for each color
   (red mask `0xFF0000`) in the byte order of the machine, `XPutImage`
   uses the color buffer directly. For other visuals, softgl changes
   each pixel to the format of the visual.
7. When the size of a window changes, the buffers get the new size at
   the next `glXMakeCurrent` or `glXSwapBuffers`.
8. `glXUseXFont` draws each character of the X font into a 1-bit pixmap
   and reads it back with `XGetImage`. Then it makes a display list
   with `glBitmap`.

## The calls

- GLX 1.0 to 1.2: `glXChooseVisual`, `glXCreateContext`,
  `glXDestroyContext`, `glXMakeCurrent`, `glXCopyContext`,
  `glXSwapBuffers`, `glXCreateGLXPixmap`, `glXDestroyGLXPixmap`,
  `glXQueryExtension`, `glXQueryVersion`, `glXIsDirect`,
  `glXGetConfig`, `glXGetCurrentContext`, `glXGetCurrentDrawable`,
  `glXWaitGL`, `glXWaitX`, `glXUseXFont`, `glXQueryExtensionsString`,
  `glXQueryServerString`, `glXGetClientString` and
  `glXGetCurrentDisplay`.
- GLX 1.3: `glXChooseFBConfig`, `glXGetFBConfigs`,
  `glXGetFBConfigAttrib`, `glXGetVisualFromFBConfig`,
  `glXCreateWindow`, `glXDestroyWindow`, `glXCreatePixmap`,
  `glXDestroyPixmap`, `glXCreatePbuffer`, `glXDestroyPbuffer`,
  `glXQueryDrawable`, `glXCreateNewContext`, `glXMakeContextCurrent`,
  `glXGetCurrentReadDrawable`, `glXQueryContext`, `glXSelectEvent` and
  `glXGetSelectedEvent`.
- `GLX_ARB_get_proc_address`: `glXGetProcAddressARB` and
  `glXGetProcAddress`. They give the GLX calls and the functions of
  `sgl_get_proc`.

## Limits

- The current context is the same for all the threads of the program.
- `glXMakeContextCurrent` needs the same drawable to draw and to read.
- A pbuffer is never clobbered. softgl sends no GLX events.
- There are no stereo, auxiliary or multisample buffers, and no
  overlay levels.
- For a color index configuration, the index is the pixel value of the
  colormap of the window. The program sets the colors in the colormap.
- The depth, stencil and accumulation buffers belong to the context.
  Two contexts that draw in one window share only the color buffer.
- The clang-retro unix-sdk does not have Xlib yet. Use the Xlib of the
  target system.
