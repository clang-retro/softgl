# OS/2

softgl gives the `pgl` calls of OS/2: OpenGL in Presentation Manager
(PM) windows. A program that links softgl does not need OPENGL.DLL. The
PM calls that softgl uses are in OS/2 2.0 and later.

The code is in `backends/os2/pgl.c`. The header is `include/GL/pgl.h`.
os2-sdk has a copy of the header.

## Build

Use the 32-bit OS/2 compiler of clang-retro and the `i386-os2` sysroot
of os2-sdk:

```sh
make all os2 CC="clang --target=i386-pc-os2" AR=llvm-ar NURBS=0
```

The result is:

- `build/libsoftgl.a`: OpenGL 1.5 and GLU 1.3.
- `build/libsoftgl-os2.a`: the `pgl` calls.
- `build/examples/os2/pmcube.exe`: a cube that turns in a PM window.

Link a program with the two libraries, `libsoftgl-os2.a` first:

```sh
clang --target=i386-pc-os2 -mwindows app.c libsoftgl-os2.a libsoftgl.a -o app.exe
```

Do not give `opengl.lnk` of os2-sdk to the linker. The linker uses an
import before it searches a library. Thus the program would call
OPENGL.DLL, not softgl.

## How it operates

1. `pglChooseConfig` gives a configuration. softgl has four: RGBA (8
   bits for each color, a 32-bit depth buffer, an 8-bit stencil buffer
   and a 16-bit accumulation buffer) and color index (8 bits), each with
   one or two buffers. Without `PGL_RGBA`, the configuration is color
   index, as in GLX.
2. `pglCreateContext` makes a softgl context.
3. `pglMakeCurrent` makes a color buffer in memory with the size of the
   window.
4. softgl draws into the color buffer.
5. `pglSwapBuffers` copies the color buffer to the window with
   `GpiDrawBits`, as a 24-bit bitmap. For a context with one buffer,
   `glFlush` and `glFinish` copy the buffer.

When the size of the window changes, call `pglMakeCurrent` again (for
example at `WM_SIZE`), then `glViewport`. `pglSwapBuffers` also gives
the buffers the new size, after it shows the frame.

Each thread has its own current context.

## The calls

| Call | What softgl does |
| --- | --- |
| `pglQueryCapability` | Gives `PGL_CAP_OPENGL`, `PGL_CAP_DIRECT` and `PGL_CAP_SOFTWARE`. |
| `pglQueryVersion` | Gives 1.1. |
| `pglChooseConfig`, `pglQueryConfigs` | Give the configurations above. |
| `pglCreateContext`, `pglDestroyContext` | Make and destroy a softgl context. A shared context gives its display lists and textures. |
| `pglCopyContext` | Copies groups of state (`sgl_copy_context`). |
| `pglMakeCurrent`, `pglGetCurrentContext`, `pglGetCurrentWindow` | Set and give the current context and window of the thread. |
| `pglIsIndirect` | Gives 0. |
| `pglSwapBuffers` | Shows the frame. |
| `pglWaitGL`, `pglWaitPM` | `glFinish`, and nothing. |
| `pglUseFont` | Makes a display list for each character, with `glBitmap`. It draws each character of the PM font in a memory PS. |
| `pglSelectColorIndexPalette` | Gives a color index context the colors of a PM palette. |
| `pglGrabFrontBitmap`, `pglReleaseFrontBitmap` | Copy the window into a bitmap in a memory PS, and destroy it. |

## Limits

- `VISUALCONFIG` has the layout of softgl's `pgl.h`. A program that reads
  its fields must be compiled with this header.
- The color index palette has the 16 colors of PM and a gray ramp, until
  the program calls `pglSelectColorIndexPalette`.
- softgl does not use graphics hardware on OS/2. DIVE, which writes to
  the screen directly, is not used yet.
- Stereo and overlay planes (`PGL_LEVEL` other than 0) are not
  available.
