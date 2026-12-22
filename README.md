# softgl

[![built with clang-retro](https://clang-retro.github.io/assets/brand/badges/built-with.svg)](https://clang-retro.github.io/)

softgl is a software renderer for OpenGL. Its design is a copy of the
"generic implementation" of `opengl32.dll` on Windows NT. It gives
OpenGL 2.1 with GLSL 1.20, the imaging subset, the Windows extensions and the
extensions of the period (also the ARB vertex and fragment programs, the NVIDIA and ATI shader extensions, framebuffer objects and antialiasing), and GLU 1.3 from the SGI reference code. It also gives OpenGL ES 1.1 and 2.0,
OpenGL SC 1.0 and 2.0, EGL 1.4 and IRIS GL, the Silicon Graphics library that
came before OpenGL. It operates on a 68000 without a
floating-point unit. clang-retro MFC uses it on systems that do not have
their own OpenGL. A driver can give it a back end that uses graphics
hardware. This repository has back ends for the Amiga, for 3dfx Glide
and other 3D cards on 32-bit DOS, and for the Atari ST and Falcon. It
also gives the `pgl` calls of OS/2, for OpenGL in Presentation Manager
windows, the GLX calls, for OpenGL in X11 windows, and the AGL calls,
for OpenGL on 68k Macs.

## Quick start

    make check

## Documentation

Refer to [docs/index.md](docs/index.md).

## License

The renderer is under the Apache License v2.0 with LLVM Exceptions
(refer to [LICENSE](LICENSE) and [docs/license.md](docs/license.md)). GLU
(`glu/`) is under the SGI Free Software License B 2.0 (refer to
[glu/README.md](glu/README.md)).
