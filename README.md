# softgl

[![built with clang-retro](https://clang-retro.github.io/assets/brand/badges/built-with.svg)](https://clang-retro.github.io/)

softgl is a software renderer for OpenGL. Its design follows the
software implementation of `opengl32.dll` on Windows NT. It gives
OpenGL 3.0, OpenGL ES 1.1 and 2.0, OpenGL SC, EGL, GLU 1.3 and IRIS GL.
It operates on a 68000 without a floating-point unit. clang-retro MFC
uses it on systems that do not have their own OpenGL. Back ends for
graphics hardware are available for the Amiga, the Atari ST and
Falcon, and 3D cards on 32-bit DOS. softgl also gives the OpenGL window
calls of OS/2, X11 and 68k Macs.

## Get started

- [Software OpenGL: the design, the build and the tests](docs/software-opengl.md)

## Documentation

- [All documentation](docs/index.md)
- [OpenGL completeness](docs/completeness.md)
- [Hardware back ends](docs/backends.md)
- [Documentation site](https://clang-retro.github.io/softgl/)

## License

The renderer is under the Apache License v2.0 with LLVM Exceptions.
Refer to [LICENSE](LICENSE) and [docs/license.md](docs/license.md).
GLU (`glu/`) is under the SGI Free Software License B 2.0. Refer to
[glu/README.md](glu/README.md).
