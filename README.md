# softgl

[![built with clang-retro](https://clang-retro.github.io/assets/brand/badges/built-with.svg)](https://clang-retro.github.io/)

softgl is a software renderer for OpenGL. It copies the design of the
"generic implementation" of `opengl32.dll` on Windows NT. It gives
OpenGL 1.5 with the Windows extensions and multitexture, and GLU 1.3
from the SGI reference code.
It operates on a 68000 without a floating-point unit. clang-retro MFC
uses it under the `wgl` functions on the systems that have no OpenGL
of their own. A driver can give it a back end that uses graphics
hardware (see [docs/backends.md](docs/backends.md)). This repository
has back ends for the Amiga, 3dfx Glide (also Voodoo to Voodoo3, PowerVR, S3 ViRGE,
Matrox, ATI Rage, Rage 128, SiS 530, Permedia 2, S3 Savage4 and NVIDIA TNT drivers for 32-bit DOS) and the Atari ST and Falcon.

To build and test: `make check`. For the design, the build, the tests
and the limits, see [docs/software-opengl.md](docs/software-opengl.md).

The renderer is under `AGPL-3.0-only` (see [LICENSE](LICENSE)). GLU
(`glu/`) is under the SGI Free Software License B 2.0; see
[glu/README.md](glu/README.md).
