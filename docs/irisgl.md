# IRIS GL

softgl gives the IRIS GL calls. IRIS GL is the graphics library of
Silicon Graphics that came before OpenGL. A program that uses IRIS GL
compiles without changes and draws with softgl.

The IRIS GL calls are a layer on the OpenGL calls of softgl. Thus each
back end of softgl also operates for IRIS GL.

## Files

| File | Contents |
| --- | --- |
| `include/irisgl/gl/gl.h` | The IRIS GL calls, types and constants. |
| `include/irisgl/gl/device.h` | The device numbers of the event queue. |
| `include/irisgl/irisgl_winsys.h` | The window system interface, for ports. |
| `irisgl/*.c` | The layer (`libsoftgl-irisgl.a`). |
| `irisgl/winsys_mem.c` | Windows in memory (`libsoftgl-irisgl-mem.a`). |
| `irisgl/winsys_x11.c` | X11 windows (`libsoftgl-irisgl-x11.a`). |
| `examples/irisgl/spin.c` | A lit cube that turns in an X11 window. |
| `tests/irisgl/` | The tests. |

softgl wrote the headers from the description of the IRIS GL calls. The
names and the values of the constants are those of IRIS GL.

## Build

```sh
make irisgl-check            # the layer, the memory windows and the test
make irisgl-x11              # the X11 windows, the example and the X11 test
```

`make irisgl-x11` needs the Xlib headers and library. Set `X11_CFLAGS`
and `X11_LIBS` when they are not in the default paths, as for
[GLX](glx.md).

## Use

Add `include/irisgl` to the include path, before `include`. Link the
layer, then one window system, then the OpenGL libraries:

```sh
cc -Isoftgl/include/irisgl app.c \
   libsoftgl-irisgl.a libsoftgl-irisgl-x11.a libsoftgl-x11.a libsoftgl.a -lX11 -lm -o app
```

For a program without a display, use `libsoftgl-irisgl-mem.a` in place
of `libsoftgl-irisgl-x11.a libsoftgl-x11.a`, and do not link Xlib.

When GLU has the NURBS (`NURBS=1`), link with the C++ compiler.

On a file system that ignores case, `<gl/gl.h>` and `<GL/gl.h>` are the
same name. Thus one source file cannot include both. Put the IRIS GL
code and the OpenGL code in different files.

## Calls

| Group | Calls |
| --- | --- |
| Windows | `winopen`, `winclose`, `winset`, `winget`, `wintitle`, `prefsize`, `prefposition`, `winconstraints`, `getsize`, `getorigin`, `reshapeviewport`, `gexit` |
| Configuration | `RGBmode`, `cmode`, `doublebuffer`, `singlebuffer`, `gconfig`, `getdisplaymode`, `getgdesc`, `swapbuffers`, `gflush`, `finish` |
| Color | `color`, `colorf`, `getcolor`, `mapcolor`, `getmcolor`, `RGBcolor`, `gRGBcolor`, `cpack`, `c3s` to `c4f`, `writemask`, `RGBwritemask`, `wmpack` |
| Clear and depth | `clear`, `zbuffer`, `getzbuffer`, `zclear`, `czclear`, `lsetdepth`, `zfunction`, `zwritemask` |
| Modes | `shademodel`, `backface`, `frontface`, `blendfunction`, `afunction`, `logicop`, `linewidth`, `pntsize`, `deflinestyle`, `setlinestyle`, `lsrepeat`, `defpattern`, `setpattern`, `pntsmooth`, `linesmooth`, `polymode`, `nmode`, `dither` |
| Primitives | `bgnpoint`, `bgnline`, `bgnclosedline`, `bgnpolygon`, `bgntmesh`, `swaptmesh`, `bgnqstrip` and their `end` calls, `v2s` to `v4d`, `n3f`, `t2s` to `t4d` |
| Old drawing calls | `move`, `rmv`, `draw`, `rdr`, `pnt`, `rect`, `rectf`, `sbox`, `sboxf`, `circ`, `circf`, `arc`, `arcf`, `poly`, `polf`, `pmv`, `pdr`, `pclos`, with their `i`, `s` and `2` forms |
| Text | `cmov`, `charstr`, `strwidth`, `getheight`, `getdescender`, `getcpos` |
| Matrices | `mmode`, `getmmode`, `ortho`, `ortho2`, `window`, `perspective`, `polarview`, `lookat`, `rot`, `rotate`, `translate`, `scale`, `pushmatrix`, `popmatrix`, `loadmatrix`, `multmatrix`, `getmatrix` |
| Viewport | `viewport`, `getviewport`, `pushviewport`, `popviewport`, `scrmask`, `getscrmask` |
| Lighting | `lmdef`, `lmbind`, `lmcolor` |
| Objects | `makeobj`, `closeobj`, `callobj`, `delobj`, `genobj`, `isobj`, `getopenobj` |
| Textures | `texdef2d`, `texbind`, `tevdef`, `tevbind` |
| Pixels | `lrectread`, `lrectwrite`, `rectcopy`, `readsource`, `rectzoom` |
| Events | `qdevice`, `unqdevice`, `qread`, `qtest`, `qreset`, `qenter`, `isqueued`, `getvaluator`, `getbutton` |

`minsize`, `maxsize`, `keepaspect`, `stepunit`, `foreground`, `noport`,
`winpop`, `winpush`, `ginit` and `subpixel` have no effect.

## How it operates

### Windows

1. `winopen` opens a window of the window system with an OpenGL
   context. The new window is single buffered, in color map mode, and
   has no depth buffer.
2. `RGBmode`, `cmode`, `doublebuffer` and `singlebuffer` set the mode
   for the next `gconfig`. `gconfig` changes the buffers of the window
   and sets the default state again.
3. The default state: a viewport and a screen mask on the full window,
   `ortho2(-0.5, width - 0.5, -0.5, height - 0.5)`, single matrix mode,
   `GOURAUD` shading and color 0.

### Color map mode

The context is always RGBA. `color(i)` gives OpenGL the color of entry
`i` of the color map. The color map has 4096 entries. Entries 0 to 7
are the named colors (`BLACK` to `WHITE`), and the other entries are a
gray ramp. `mapcolor` changes the color of the next primitives. It does
not change pixels that are already in the window. `writemask` can only
write all bits or no bits.

### Matrices

An IRIS GL `Matrix` has the same memory layout as an OpenGL matrix. Thus
`loadmatrix`, `multmatrix` and `getmatrix` use the OpenGL matrix
without a change.

- In `MSINGLE` mode, the OpenGL projection matrix is the identity.
  `ortho`, `window` and `perspective` replace the top of the single
  stack.
- In `MVIEWING` and `MPROJECTION` mode, `ortho`, `window` and
  `perspective` replace the projection matrix.
- When the mode changes from `MSINGLE`, the single matrix becomes the
  projection matrix, and the viewing matrix becomes the identity.

`viewport` also sets the screen mask. The screen mask is the OpenGL
scissor rectangle. `clear` and `czclear` clear only the screen mask.

### Triangle meshes

A mesh starts as a `GL_TRIANGLE_STRIP`. At the first `swaptmesh`, the
strip stops. softgl then sends each triangle as `GL_TRIANGLES` from the
two kept vertices and their colors, normals and texture coordinates.
Every second triangle has the kept vertices in the opposite order. Thus
all the triangles of a mesh have the same winding, also in a fan that
`swaptmesh` makes.

### Lighting

- `lmdef` keeps a material, a light or a lighting model by its index.
  A property that `props` does not give keeps its value. A new
  definition has the IRIS GL default values.
- `lmbind` gives a definition to OpenGL. Lighting is on when a material
  and a lighting model are bound.
- `lmbind` of a light transforms its position with the current viewing
  matrix, as in OpenGL.
- The lighting model has the attenuation. softgl gives it to each light.
- When `lmdef` changes a bound definition, the next primitives use the
  new values.
- `LMC_NULL` operates as `LMC_COLOR`. `COLORINDEXES` has no effect.

### Objects

`makeobj` compiles the calls up to `closeobj` into the OpenGL display
list with the same number. A call that changes only the state of the
layer operates at once, and is not in the object. Examples are `lmdef`,
`mapcolor`, `deflinestyle` and `qdevice`. softgl does not give object
editing (`maketag`, `editobj`, `objinsert` and the other calls of tags).

### Text

The text font is the 6 x 13 pixel font of X11 (`misc-misc`), which is
in the public domain. It has the characters 32 to 126. Other characters
show as `?`. The character position is the OpenGL raster position.
`charstr` uses the current color, not the color at `cmov`.

### Textures

`texdef2d` makes an OpenGL texture object in the context of the current
window. The image has `nc` components for each texel:

- `nc` 1 and 2: one byte for each component. Each row has a length of a
  multiple of 4 bytes.
- `nc` 3 and 4: one `unsigned long` for each texel, `0xAABBGGRR`.

The default filters are `TX_MIPMAP_LINEAR` and `TX_BILINEAR`. A mipmap
filter makes the mipmaps with GLU. Texturing is on when a texture and a
texture environment are bound.

### Pixels

Each pixel of `lrectread` and `lrectwrite` is an `unsigned long`
`0xAABBGGRR`, as for `cpack`. The bottom row is first. softgl draws
each window in one color buffer, thus `readsource` has no effect.

### Events

The queue has 256 events. IRIS GL queues `REDRAW` and `INPUTCHANGE` for
each program. `winopen` puts an `INPUTCHANGE` and a `REDRAW` for the new
window in the queue. The value of `REDRAW`, `INPUTCHANGE` and `WINQUIT`
is the window number. When the queue is full, softgl puts `QFULL` in the
last place.

`qread` waits for an event when the window system can wait. The memory
window system cannot wait. With no event, `qread` gives 0.

## Window systems

The layer does not know a window system. A window system library gives
the table `irisgl_winsys_default` (refer to `irisgl_winsys.h`). The
linker takes the table of the library that the program links.

### X11

Each window is an X11 window with a GLX context of softgl. The X server
does not need the GLX extension. `gconfig` makes a new context that
shares the display lists and textures of the old context.

| X11 event | IRIS GL device |
| --- | --- |
| `Expose`, a change of size | `REDRAW` |
| A key | `KEYBD` (the ASCII code), and the key device with 1 or 0 |
| A mouse button | `LEFTMOUSE`, `MIDDLEMOUSE`, `RIGHTMOUSE` with 1 or 0 |
| Pointer motion | `MOUSEX`, `MOUSEY` (the screen position, y up) |
| The pointer goes in or out | `INPUTCHANGE` |
| The window manager closes the window | `WINQUIT` |

### Memory

Each window is a softgl context with a color buffer in memory. A
double-buffered window also has a front buffer. `swapbuffers` copies
the drawn buffer to the front buffer. The screen is 1280 x 1024 pixels.

Two calls are for tests:

- `irisgl_mem_frame(gid, &width, &height)` gives the shown buffer
  (`0xAARRGGBB` pixels, top row first).
- `irisgl_mem_post(gid, dev, val)` puts an event in the input, as if a
  person pressed a key or moved the mouse.

### A new window system

Give a table `irisgl_winsys_default` with these calls: `open`, `close`,
`make_current`, `reconfigure`, `swap`, `flush`, `geometry`,
`set_title` (can be NULL), `next_event` and `screen_size`.
`irisgl_winsys.h` tells what each call must do.

## Performance

The layer adds little work to OpenGL. A triangle mesh without
`swaptmesh` is a `GL_TRIANGLE_STRIP`. After `swaptmesh`, each triangle
sends its three vertices again. A test drew 8192 triangles in a
256 x 256 window on an x86-64 host:

| Primitive | Time for each frame |
| --- | --- |
| `bgnqstrip` | 1.66 ms |
| `bgntmesh` (strip) | 1.78 ms |
| `bgntmesh` after `swaptmesh` (separate triangles) | 2.16 ms |

## Limits

- No overlay, underlay or pop-up planes, and no cursors.
- No NURBS, curves or patches (`nurbssurface`, `crv`, `patch`).
- No picking or selection (`pick`, `gselect`).
- No font manager (`fmfont`). Text uses the built-in font only.
- No fog (`fogvertex`), no stencil calls and no accumulation calls.
- No `setvaluator`, `tie`, `noise` or timers.
