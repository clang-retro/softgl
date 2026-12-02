# Classic Mac OS (68k)

softgl gives the AGL calls on 68k Macs: OpenGL in Mac OS windows. Apple
OpenGL is for PowerPC only, so a 68k program had no OpenGL before.
softgl operates on a 68000 without a floating-point unit.

The code is in `backends/mac/agl.c`. The header is `AGL/agl.h` of
mac-sdk. A program includes `AGL/agl.h` and `GL/gl.h` of mac-sdk, as for
Apple OpenGL on PowerPC.

## Build

Use the 68k Mac compiler of clang-retro and the classic Mac OS sysroot
of mac-sdk (`get-toolchain.sh -s macos-classic`). Set `MAC_SDK` to the
sysroot and `MAC_CLANG` to clang:

```sh
S=~/retro/macos-classic
make all mac NURBS=0 AR=llvm-ar \
  CC="clang --target=m68k-apple-macos -mcmodel=large -isystem $S/lib/include" \
  MAC_SDK=$S MAC_CLANG=clang
```

The result is:

- `build/libsoftgl.a`: OpenGL 1.5 and GLU 1.3 (without the NURBS).
- `build/libsoftgl-mac.a`: the AGL calls.
- `build/examples/mac/maccube.bin`: a cube that turns in a window.
- `build/tests/mac/agltest.bin`: the test of the AGL calls.

The applications are MacBinary II files. Compile a program with
`-mcmodel=large`, because softgl is larger than the 16-bit references
of the 68k. Link it with `tools/macapp.py` of the sysroot, with the two
libraries after the program, `libsoftgl-mac.a` first:

```sh
CLANG=clang python3 $S/tools/macapp.py --cpu 68k --large -o App.bin \
  app.o libsoftgl-mac.a libsoftgl.a
```

Compile the program with `-Iinclude` of softgl before the include
directory of the sysroot, or with the `GL/gl.h` of mac-sdk. The two
headers declare the same functions.

## Test

The CI runs the test in `tools/sim68k.py` of the sysroot, as a 68000
and as a 68020. The test draws off screen and in a window. The
simulator checks each `CopyBits` call.

```sh
python3 $S/tools/sim68k.py --cpu 68020 --os --files --exit-anywhere build/tests/mac/agltest.bin
```

The simulator needs the `unicorn` Python package.

## How it operates

1. `aglChoosePixelFormat` gives an RGBA pixel format, with one or two
   buffers. Each format has a 32-bit depth buffer, an 8-bit stencil
   buffer and a 16-bit accumulation buffer. softgl has no color index
   formats on the Mac.
2. `aglSetDrawable` gives the context a color buffer of the size of the
   port. With `AGL_BUFFER_RECT`, the buffer has the size of the
   rectangle.
3. `aglSwapBuffers` copies the color buffer to the port with
   `CopyBits`. For a single-buffered format, `glFlush` and `glFinish`
   also copy it. With `AGL_SWAP_RECT`, only the rectangle is copied.
4. With 32-Bit QuickDraw (`Gestalt(gestaltQuickdrawVersion)` is
   `gestalt32BitQD` or more), the color buffer is a 32-bit direct
   PixMap. A pixel of softgl (`0xAARRGGBB`, big endian) is a pixel of
   QuickDraw.
5. Without 32-Bit QuickDraw (for example a Mac Plus, SE or Classic),
   softgl changes each row to black and white with a 4 x 4 ordered
   dither. Then it copies the row as a 1-bit BitMap.
6. `aglSetOffScreen` draws into the memory of the program: 32-bit ARGB
   pixels, the top row first. This is the format of softgl.
7. After the window changes size, call `aglUpdateContext`.
8. `aglUseFont` draws each character with QuickDraw into a 1-bit BitMap
   of a port of its own. Then it makes a display list with `glBitmap`.

## Limits

- There is no full screen (`aglSetFullScreen` gives
  `AGL_BAD_FULLSCREEN`) and no hardware renderer
  (`AGL_ACCELERATED` gives no pixel format).
- There is one renderer (`AGL_RENDERER_GENERIC_ID`) and one virtual
  screen. `aglDevicesOfPixelFormat` gives no devices.
- There are no stereo, auxiliary or multisample buffers, and no
  overlay levels.
- AGL has no `aglGetProcAddress`. The functions of the extensions are
  in `libsoftgl.a` by their names.
- The current context is the same for all the threads of the program.
