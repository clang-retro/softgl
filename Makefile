# Makefile - builds softgl and GLU as static libraries and runs the tests.
#
#   make            builds build/libsoftgl.a (the renderer and GLU)
#   make check      builds and runs the tests in tests/
#   make tests      builds the tests in tests/ and does not run them
#   make dispatch   writes src/dispatch.c and src/dispatch.h again
#   make amiga      builds build/libsoftgl-amiga.a (the Amiga back ends)
#                   and the Amiga examples, with the AmigaOS compiler
#   make atari      builds build/libsoftgl-atari.a (the Atari back end)
#                   and its example, with the Atari TOS compiler
#   make glide      builds build/libsoftgl-glide.a (the 3dfx Glide back
#                   end) and its example, with a Windows 9x compiler
#   make os2        builds build/libsoftgl-os2.a (the pgl calls of OS/2:
#                   OpenGL in Presentation Manager windows) and the
#                   PM example, with the 32-bit OS/2 compiler
#   make glide-dos  builds build/libsoftgl-glide-dos.a (the Glide back
#                   end with the built-in Voodoo driver), its example and
#                   its test, with the 32-bit DOS compiler
#   make x11        builds build/libsoftgl-x11.a (the GLX calls on Xlib),
#                   its example and its test. It needs the Xlib headers
#                   and library (X11_CFLAGS and X11_LIBS)
#   make x11-check  builds and runs the GLX test. It needs an X server
#                   (DISPLAY), for example Xvfb
#   make irisgl     builds build/libsoftgl-irisgl.a (the IRIS GL calls),
#                   build/libsoftgl-irisgl-mem.a (windows in memory) and
#                   the IRIS GL tests
#   make irisgl-check builds and runs the IRIS GL tests
#   make irisgl-x11 builds build/libsoftgl-irisgl-x11.a (IRIS GL windows
#                   in X11, on the GLX calls) and the IRIS GL example
#   make mac        builds build/libsoftgl-mac.a (the AGL calls for 68k
#                   Macs), its example and its test, with the 68k Mac
#                   compiler and the mac-sdk sysroot (MAC_SDK)
#
# Set CC, CFLAGS and AR for a cross compiler, for example:
#   make CC="clang --target=m68k-apple-macos" AR=llvm-ar
#
# Part of clang-retro softgl, a software implementation of OpenGL.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

CC ?= cc
CXX ?= c++
AR ?= ar
CFLAGS ?= -O2
OUT ?= build
PYTHON ?= python3

SRCS := $(wildcard src/*.c)
GLU_SRCS := $(filter-out %/priorityq-heap.c,$(wildcard glu/libtess/*.c glu/libutil/*.c))
# The NURBS of GLU are in C++. NURBS=0 leaves them out, for a system
# without a C++ compiler.
NURBS ?= 1
NURBS_SRCS := $(if $(filter 1,$(NURBS)),$(wildcard glu/libnurbs/*/*.cc))
OBJS := $(patsubst %.c,$(OUT)/%.o,$(SRCS) $(GLU_SRCS)) $(patsubst %.cc,$(OUT)/%.o,$(NURBS_SRCS))

SGL_CFLAGS := -std=c99 -Wall -Iinclude -Isrc
GLU_CFLAGS := -std=gnu99 -w -Iinclude -Iglu/include
CXXFLAGS ?= $(CFLAGS)
NURBS_CXXFLAGS := -w -fno-exceptions -fno-rtti -DNDEBUG -DLIBRARYBUILD -Iinclude -Iglu/include -Iglu/libnurbs/internals \
  -Iglu/libnurbs/interface -Iglu/libnurbs/nurbtess

all: $(OUT)/libsoftgl.a

# The back ends of the Amiga. Build them with the AmigaOS compiler.
AMIGA_SRCS := $(wildcard backends/amiga/*.c) backends/common/c2p.c backends/amiga/warp3d_stubs.s
AMIGA_OBJS := $(patsubst %.s,$(OUT)/%.o,$(patsubst %.c,$(OUT)/%.o,$(AMIGA_SRCS)))

amiga: $(OUT)/libsoftgl-amiga.a $(OUT)/examples/amiga/cube $(OUT)/examples/amiga/w3dcube

$(OUT)/examples/amiga/%: examples/amiga/%.c $(OUT)/libsoftgl-amiga.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $< $(OUT)/libsoftgl-amiga.a $(OUT)/libsoftgl.a -lm -o $@

# The OS/2 back end: the pgl calls. Build it with the 32-bit OS/2
# compiler (CC="clang --target=i386-pc-os2").
OS2_SRCS := backends/os2/pgl.c
OS2_OBJS := $(patsubst %.c,$(OUT)/%.o,$(OS2_SRCS))

os2: $(OUT)/libsoftgl-os2.a $(OUT)/examples/os2/pmcube.exe

$(OUT)/libsoftgl-os2.a: $(OS2_OBJS)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(OUT)/examples/os2/pmcube.exe: examples/os2/pmcube.c $(OUT)/libsoftgl-os2.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -mwindows -std=gnu99 -Wall -Iinclude $< $(OUT)/libsoftgl-os2.a $(OUT)/libsoftgl.a -lm -o $@

# The GLX calls on Xlib, for X11 systems.
X11_CFLAGS ?=
X11_LIBS ?= -lX11
X11_SRCS := backends/x11/glx.c
X11_OBJS := $(patsubst %.c,$(OUT)/%.o,$(X11_SRCS))

x11: $(OUT)/libsoftgl-x11.a $(OUT)/examples/x11/xcube $(OUT)/tests/x11/glxtest

x11-check: x11
	$(OUT)/tests/x11/glxtest

$(OUT)/libsoftgl-x11.a: $(X11_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/backends/x11/%.o: backends/x11/%.c include/GL/glx.h include/softgl.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) $(X11_CFLAGS) -c $< -o $@

$(OUT)/examples/x11/%: examples/x11/%.c $(OUT)/libsoftgl-x11.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $(X11_CFLAGS) -c $< -o $@.o
	$(if $(NURBS_SRCS),$(CXX),$(CC)) $(CFLAGS) $@.o $(OUT)/libsoftgl-x11.a $(OUT)/libsoftgl.a $(X11_LIBS) -lm -o $@

$(OUT)/tests/x11/%: tests/x11/%.c $(OUT)/libsoftgl-x11.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $(X11_CFLAGS) -c $< -o $@.o
	$(if $(NURBS_SRCS),$(CXX),$(CC)) $(CFLAGS) $@.o $(OUT)/libsoftgl-x11.a $(OUT)/libsoftgl.a $(X11_LIBS) -lm -o $@

# The IRIS GL calls (irisgl/) on the OpenGL calls of softgl. The window
# system is a separate library: irisgl/winsys_mem.c for windows in
# memory, irisgl/winsys_x11.c for X11 windows.
IRISGL_SRCS := $(filter-out irisgl/winsys_%.c,$(wildcard irisgl/*.c))
IRISGL_OBJS := $(patsubst %.c,$(OUT)/%.o,$(IRISGL_SRCS))
IRISGL_HDRS := $(wildcard irisgl/*.h include/irisgl/*.h include/irisgl/gl/*.h)
IRISGL_TESTS := $(patsubst tests/irisgl/%.c,$(OUT)/tests/irisgl/%,$(wildcard tests/irisgl/*.c))
# <gl/gl.h> of IRIS GL comes before <GL/gl.h>, for a file system that
# ignores case.
IRISGL_APP_CFLAGS := -std=gnu99 -Wall -Iinclude/irisgl -Iinclude

irisgl: $(OUT)/libsoftgl-irisgl.a $(OUT)/libsoftgl-irisgl-mem.a $(IRISGL_TESTS)

irisgl-check: irisgl
	@set -e; for t in $(IRISGL_TESTS); do $$t; done

irisgl-x11: $(OUT)/libsoftgl-irisgl.a $(OUT)/libsoftgl-irisgl-x11.a $(OUT)/libsoftgl-x11.a \
  $(OUT)/examples/irisgl/spin $(OUT)/tests/irisgl/x11/irisx11

$(OUT)/libsoftgl-irisgl.a: $(IRISGL_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/libsoftgl-irisgl-%.a: $(OUT)/irisgl/winsys_%.o
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/irisgl/winsys_x11.o: irisgl/winsys_x11.c $(IRISGL_HDRS) include/GL/glx.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) $(X11_CFLAGS) -c $< -o $@

$(OUT)/irisgl/%.o: irisgl/%.c $(IRISGL_HDRS) include/softgl.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) -c $< -o $@

$(OUT)/tests/irisgl/%: tests/irisgl/%.c tests/irisgl/iristest.h $(OUT)/libsoftgl-irisgl.a $(OUT)/libsoftgl-irisgl-mem.a \
  $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(IRISGL_APP_CFLAGS) -c $< -o $@.o
	$(if $(NURBS_SRCS),$(CXX),$(CC)) $(CFLAGS) $@.o $(OUT)/libsoftgl-irisgl.a $(OUT)/libsoftgl-irisgl-mem.a \
	  $(OUT)/libsoftgl.a -lm -o $@

# The X11 programs link the X11 window system and the GLX calls.
IRISGL_X11_LIBS := $(OUT)/libsoftgl-irisgl.a $(OUT)/libsoftgl-irisgl-x11.a $(OUT)/libsoftgl-x11.a $(OUT)/libsoftgl.a

define IRISGL_X11_LINK
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(IRISGL_APP_CFLAGS) $(X11_CFLAGS) -c $< -o $@.o
	$(if $(NURBS_SRCS),$(CXX),$(CC)) $(CFLAGS) $@.o $(IRISGL_X11_LIBS) $(X11_LIBS) -lm -o $@
endef

$(OUT)/examples/irisgl/%: examples/irisgl/%.c $(IRISGL_X11_LIBS)
	$(IRISGL_X11_LINK)

$(OUT)/tests/irisgl/x11/%: tests/irisgl/x11/%.c $(IRISGL_X11_LIBS)
	$(IRISGL_X11_LINK)

# The AGL calls for 68k Macs. Build them with
# CC="clang --target=m68k-apple-macos -mcmodel=large" and the classic
# Mac OS sysroot of mac-sdk in MAC_SDK. tools/macapp.py of the sysroot
# links the applications with the clang in MAC_CLANG.
MAC_SDK ?= macos-classic
MAC_CLANG ?= clang
MAC_CFLAGS := -isystem $(MAC_SDK)/lib/include -idirafter $(MAC_SDK)/include
MAC_SRCS := backends/mac/agl.c
MAC_OBJS := $(patsubst %.c,$(OUT)/%.o,$(MAC_SRCS))

mac: $(OUT)/libsoftgl-mac.a $(OUT)/examples/mac/maccube.bin $(OUT)/tests/mac/agltest.bin

$(OUT)/libsoftgl-mac.a: $(MAC_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/backends/mac/%.o: backends/mac/%.c include/softgl.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) $(MAC_CFLAGS) -std=gnu99 -c $< -o $@

$(OUT)/examples/mac/%.bin: examples/mac/%.c $(OUT)/libsoftgl-mac.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $(MAC_CFLAGS) -c $< -o $@.o
	CLANG=$(MAC_CLANG) $(PYTHON) $(MAC_SDK)/tools/macapp.py --cpu 68k --large --name $* -o $@ $@.o \
	  $(OUT)/libsoftgl-mac.a $(OUT)/libsoftgl.a

$(OUT)/tests/mac/%.bin: tests/mac/%.c $(OUT)/libsoftgl-mac.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $(MAC_CFLAGS) -c $< -o $@.o
	CLANG=$(MAC_CLANG) $(PYTHON) $(MAC_SDK)/tools/macapp.py --cpu 68k --large --name $* -o $@ $@.o \
	  $(OUT)/libsoftgl-mac.a $(OUT)/libsoftgl.a

# The Atari back end. Build it with the Atari TOS compiler.
ATARI_SRCS := backends/atari/atari.c backends/common/c2p.c
ATARI_OBJS := $(patsubst %.c,$(OUT)/%.o,$(ATARI_SRCS))

atari: $(OUT)/libsoftgl-atari.a $(OUT)/examples/atari/cube.tos

$(OUT)/examples/atari/%.tos: examples/atari/%.c $(OUT)/libsoftgl-atari.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $< $(OUT)/libsoftgl-atari.a $(OUT)/libsoftgl.a -lm -o $@

$(OUT)/libsoftgl-atari.a: $(ATARI_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

# The 3dfx Glide back end. Build it with a Windows 95 or 98 compiler.
GLIDE_SRCS := backends/glide/glide.c backends/glide/glide_win32.c
GLIDE_OBJS := $(patsubst %.c,$(OUT)/%.o,$(GLIDE_SRCS))

glide: $(OUT)/libsoftgl-glide.a $(OUT)/examples/glide/glidecube.exe

# The example links the Glide library of the goal: libsoftgl-glide.a for
# "glide", libsoftgl-glide-dos.a for "glide-dos".
GLIDE_LIB := $(OUT)/libsoftgl-glide$(if $(filter glide-dos,$(MAKECMDGOALS)),-dos).a

$(OUT)/examples/glide/%.exe: examples/glide/%.c $(GLIDE_LIB) $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $< $(GLIDE_LIB) $(OUT)/libsoftgl.a -lm -o $@

$(OUT)/libsoftgl-glide.a: $(GLIDE_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

# The Glide back end for 32-bit DOS, with the Voodoo driver of softgl in
# place of a Glide library. Build it with the i386-pc-msdos compiler.
GLIDE_DOS_SRCS := backends/glide/glide.c backends/glide/glide_sst1.c backends/glide/glide_virge.c backends/glide/glide_mga.c backends/glide/glide_ati.c backends/glide/glide_pvr.c backends/glide/glide_r128.c backends/glide/glide_radeon.c backends/glide/glide_sis.c backends/glide/glide_pm2.c backends/glide/glide_savage.c backends/glide/glide_i810.c backends/glide/glide_via.c backends/glide/glide_tnt.c backends/glide/glide_nv20.c backends/glide/glide_nv10.c backends/glide/glide_nv3.c backends/glide/glide_dos.c \
  backends/dos/dos_hw.c
GLIDE_DOS_OBJS := $(patsubst %.c,$(OUT)/%.o,$(GLIDE_DOS_SRCS))

glide-dos: $(OUT)/libsoftgl-glide-dos.a $(OUT)/examples/glide/glidecube.exe $(OUT)/tests/dos/glidetest.exe

$(OUT)/libsoftgl-glide-dos.a: $(GLIDE_DOS_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/tests/dos/%.exe: tests/dos/%.c $(OUT)/libsoftgl-glide-dos.a $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu99 -Wall -Iinclude $< $(OUT)/libsoftgl-glide-dos.a $(OUT)/libsoftgl.a -lm -o $@

$(OUT)/libsoftgl-amiga.a: $(AMIGA_OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/backends/%.o: backends/%.c src/sgl.h include/softgl.h include/softgl_amiga.h include/softgl_glide.h \
  include/softgl_atari.h include/softgl_c2p.h include/softgl_dos.h \
  backends/amiga/warp3d_api.h backends/glide/glide_api.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) -c $< -o $@

$(OUT)/backends/%.o: backends/%.s
	@mkdir -p $(dir $@)
	$(CC) -c $< -o $@

$(OUT)/libsoftgl.a: $(OBJS)
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/src/%.o: src/%.c src/sgl.h src/dispatch.h include/softgl.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) -c $< -o $@

$(OUT)/glu/%.o: glu/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(GLU_CFLAGS) -c $< -o $@

$(OUT)/glu/%.o: glu/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(NURBS_CXXFLAGS) -c $< -o $@

TESTS := $(patsubst tests/%.c,$(OUT)/tests/%,$(wildcard tests/*.c))

$(OUT)/tests/%: tests/%.c $(wildcard tests/*.h) $(wildcard tests/fake/*.h backends/*/*.c backends/*/*.h) $(OUT)/libsoftgl.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SGL_CFLAGS) -Itests/fake -c $< -o $@.o
	$(if $(NURBS_SRCS),$(CXX),$(CC)) $(CFLAGS) $@.o $(OUT)/libsoftgl.a -lm -o $@

tests: $(TESTS)

check: tests
	@set -e; for t in $(TESTS); do $$t; done

dispatch:
	$(PYTHON) tools/gen-dispatch.py

clean:
	rm -rf $(OUT)

.PHONY: all amiga atari glide glide-dos os2 x11 x11-check irisgl irisgl-check irisgl-x11 mac tests check dispatch clean
