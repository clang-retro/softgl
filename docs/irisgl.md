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
| `include/irisgl/fmclient.h` | The font manager calls. |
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
| Configuration | `RGBmode`, `cmode`, `doublebuffer`, `singlebuffer`, `gconfig`, `getdisplaymode`, `getgdesc`, `getplanes`, `gversion`, `swapbuffers`, `mswapbuffers`, `gflush`, `finish` |
| Bit planes | `drawmode`, `getdrawmode`, `overlay`, `underlay`, `pupcolor` |
| Color | `color`, `colorf`, `getcolor`, `mapcolor`, `mapcolors`, `getmcolor`, `getmcolors`, `RGBcolor`, `gRGBcolor`, `cpack`, `c3s` to `c4f`, `writemask`, `RGBwritemask`, `wmpack` |
| Clear and depth | `clear`, `zbuffer`, `getzbuffer`, `zclear`, `czclear`, `lsetdepth`, `zfunction`, `zwritemask` |
| Modes | `shademodel`, `backface`, `frontface`, `blendfunction`, `afunction`, `logicop`, `linewidth`, `pntsize`, `deflinestyle`, `setlinestyle`, `lsrepeat`, `defpattern`, `setpattern`, `pntsmooth`, `linesmooth`, `polymode`, `nmode`, `dither`, `polysmooth`, `clipplane` |
| Fog and depthcue | `fogvertex`, `depthcue`, `getdcm`, `lRGBrange`, `lshaderange` |
| Stencil and accumulation | `stencil`, `sclear`, `swritemask`, `stensize`, `acsize`, `acbuf` |
| Primitives | `bgnpoint`, `bgnline`, `bgnclosedline`, `bgnpolygon`, `bgntmesh`, `swaptmesh`, `bgnqstrip` and their `end` calls, `v2s` to `v4d`, `n3f`, `t2s` to `t4d` |
| Old drawing calls | `move`, `rmv`, `draw`, `rdr`, `pnt`, `rect`, `rectf`, `sbox`, `sboxf`, `circ`, `circf`, `arc`, `arcf`, `poly`, `polf`, `pmv`, `pdr`, `pclos`, with their `i`, `s` and `2` forms |
| Text | `cmov`, `charstr`, `strwidth`, `getheight`, `getdescender`, `getcpos` |
| Font manager | `fminit`, `fmfindfont`, `fmscalefont`, `fmmakefont`, `fmsetfont`, `fmfreefont`, `fmprstr`, `fmprchar`, `fmgetstrwidth`, `fmgetchrwidth`, `fmgetfontinfo`, `fmgetfontname`, `fmgetcomment`, `fmenumerate`, `fmsetpath`, `fmfontpath`, `fmcachelimit`, `fmgetcacheused` |
| Curves and patches | `defbasis`, `curvebasis`, `curveprecision`, `crv`, `crvn`, `rcrv`, `rcrvn`, `patchbasis`, `patchprecision`, `patchcurves`, `patch`, `rpatch` |
| NURBS | `bgnsurface`, `endsurface`, `bgncurve`, `endcurve`, `bgntrim`, `endtrim`, `nurbssurface`, `nurbscurve`, `pwlcurve`, `setnurbsproperty`, `getnurbsproperty` |
| Matrices | `mmode`, `getmmode`, `ortho`, `ortho2`, `window`, `perspective`, `polarview`, `lookat`, `rot`, `rotate`, `translate`, `scale`, `pushmatrix`, `popmatrix`, `loadmatrix`, `multmatrix`, `getmatrix` |
| Viewport | `viewport`, `getviewport`, `pushviewport`, `popviewport`, `scrmask`, `getscrmask` |
| Lighting | `lmdef`, `lmbind`, `lmcolor` |
| Objects | `makeobj`, `editobj`, `closeobj`, `callobj`, `delobj`, `genobj`, `isobj`, `getopenobj`, `gentag`, `maketag`, `istag`, `deltag`, `objinsert`, `objreplace`, `objdelete`, `chunksize`, `compactify` |
| Picking | `pick`, `endpick`, `picksize`, `gselect`, `endselect`, `initnames`, `pushname`, `popname`, `loadname` |
| Textures | `texdef2d`, `texbind`, `tevdef`, `tevbind` |
| Pixels | `lrectread`, `lrectwrite`, `rectread`, `rectwrite`, `rectcopy`, `readsource`, `rectzoom` |
| Events | `qdevice`, `unqdevice`, `qread`, `qtest`, `qreset`, `qenter`, `isqueued`, `getvaluator`, `getbutton`, `setvaluator`, `noise`, `tie` |
| Pop-up menus | `newpup`, `addtopup`, `defpup`, `setpup`, `dopup`, `freepup` |
| Cursors | `curstype`, `defcursor`, `curorigin`, `setcursor`, `RGBcursor`, `curson`, `cursoff`, `getcursor` |

`minsize`, `maxsize`, `keepaspect`, `stepunit`, `foreground`, `noport`,
`winpop`, `winpush`, `ginit`, `subpixel`, `scrsubdivide`, `concave`,
`glcompat`, `stereobuffer`, `monobuffer`, `multisample`, `blankscreen`,
`blanktime`, `setmonitor`, `ringbell` and `setbell` have no effect.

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

In color map mode, the program draws in a softgl color index context
in memory with 12 bit planes. Each pixel is an index. The color map has
4096 entries. Entries 0 to 7 are the named colors (`BLACK` to `WHITE`),
and the other entries are a gray ramp.

When the window shows a frame (`swapbuffers`, `gflush`, `finish`, or an
event call for a single-buffered window), softgl changes each index to
its color map color in the window. Thus `mapcolor` also changes the
color of pixels that are already drawn. `writemask` is the OpenGL index
mask. `lrectread`, `lrectwrite`, `rectread` and `rectwrite` read and
write the indices.

### Bit planes

`overlay(n)` and `underlay(n)` set the number of planes for the next
`gconfig`. Each set of planes is a color index context with its own
color map. `drawmode` selects the planes for the next calls:

| Mode | Planes |
| --- | --- |
| `NORMALDRAW` | The normal planes (RGB or color map). |
| `OVERDRAW` | The overlay planes. |
| `PUPDRAW` | The overlay planes. 2 planes when the window has no overlay. |
| `UNDERDRAW` | The underlay planes. |
| `CURSORDRAW` | The color map of the cursor. |

`mapcolor`, `getmcolor`, `color` and `clear` use the planes of
`drawmode`. When the window shows a frame, softgl composes the planes:

1. An overlay index that is not 0 shows its overlay color.
2. Else, in color map mode, a normal index 0 with an underlay index that
   is not 0 shows the underlay color.
3. Else the normal pixel shows.

The overlay does not change the RGB pixels of the normal planes.
softgl keeps them under the overlay, in both buffers.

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
- `LMC_NULL` operates as `LMC_COLOR`.
- In color map mode, `COLORINDEXES` gives the ambient, diffuse and
  specular indices of the material (`GL_COLOR_INDEXES`).

### Objects

`makeobj` compiles the calls up to `closeobj` into the OpenGL display
list of its own. A call that changes only the state of the layer
operates at once, and is not in the object. Examples are `lmdef`,
`mapcolor`, `deflinestyle` and `qdevice`.

Each IRIS GL call in an object is one item. One item is an OpenGL
display list, and a primitive from `bgn` to `end` is one item. The
object is a list of items and tags, and a main display list calls the
items in sequence. Thus `editobj` can change the object:

- `maketag` puts a tag at the current position. `STARTTAG` and `ENDTAG`
  are the start and the end of each object.
- `objinsert(t)` puts the next calls after tag `t`.
- `objreplace(t)` replaces the item after tag `t` with the next calls.
- `objdelete(t1, t2)` removes the items between the two tags.
- `closeobj` makes the main display list again.

`chunksize` and `compactify` have no effect.

### Text

The text font is the 6 x 13 pixel font of X11 (`misc-misc`), which is
in the public domain. It has the characters 32 to 126. Other characters
show as `?`. The character position is the OpenGL raster position.
`charstr` uses the current color, not the color at `cmov`.

The font manager (`<fmclient.h>`) has no font files. Each font name
gives the built-in font. `fmscalefont(f, s)` gives a font with a height
of `s` pixels. softgl makes the characters of each size from the
built-in characters with the nearest pixel, when a program first draws
them. `fmmakefont` uses the scale of the matrix only.

### Picking

`gselect` and `pick` use the OpenGL selection mode. `pick` also puts a
pick matrix of `picksize` (10 x 10 pixels by default) about the cursor
before the projection. `endselect` and `endpick` give the number of
hits. The buffer has, for each hit, the number of names, then the
names. `pushname`, `popname`, `loadname` and `initnames` are the
OpenGL name calls.

### Curves, patches and NURBS

- `crv`, `rcrv`, `crvn` and `rcrvn` draw each curve segment as a line
  strip. `curveprecision` is the number of lines in a segment.
- `patch` and `rpatch` draw the curves of a patch in the two
  directions. `patchcurves` is the number of curves, and
  `patchprecision` is the number of lines in each curve.
- The NURBS calls use the NURBS of GLU. They need `NURBS=1`. softgl
  changes the `double` values of IRIS GL to `float` for GLU. A surface
  has automatic normals.

### Fog and depthcue

- `fogvertex` is the OpenGL fog. The exponential modes have the density,
  then the color. The linear modes have the start, the end, then the
  color. The `FG_PIX` modes set `GL_NICEST`.
- `depthcue(TRUE)` changes the color of each vertex with its depth,
  from the color of `lRGBrange` or the indices of `lshaderange`. softgl
  gives the depth as the fog coordinate of the vertex, and uses
  `GL_FOG_INDEX` in color map mode.

### Stencil and accumulation

`stencil`, `sclear` and `swritemask` are the OpenGL stencil calls. Each
window has a stencil buffer of 8 bits. `acbuf` is the OpenGL
accumulation buffer. `stensize` and `acsize` have no effect.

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

In RGB mode, each pixel of `lrectread` and `lrectwrite` is an
`unsigned long` `0xAABBGGRR`, as for `cpack`. In color map mode, each
pixel is an index. `rectread` and `rectwrite` use `Colorindex`
(`unsigned short`) indices. The bottom row is first. `readsource` has
no effect.

### Events

The queue has 256 events. IRIS GL queues `REDRAW` and `INPUTCHANGE` for
each program. `winopen` puts an `INPUTCHANGE` and a `REDRAW` for the new
window in the queue. The value of `REDRAW`, `INPUTCHANGE` and `WINQUIT`
is the window number. When the queue is full, softgl puts `QFULL` in the
last place.

`qread` waits for an event when the window system can wait. The memory
window system cannot wait. With no event, `qread` gives 0.

- `setvaluator` sets the value, the minimum and the maximum of a
  valuator.
- `noise(dev, n)` queues a valuator only when it moves `n` or more
  from the last queued value.
- `tie(button, v1, v2)` queues the values of valuators `v1` and `v2`
  after each event of the button.
- `TIMER0` to `TIMER3` are timers. `noise(TIMERn, n)` gives one event
  each `n` ticks. There are 60 ticks in each second (`GD_TIMERHZ`).

### Pop-up menus

`defpup` and `addtopup` add the items of a string. Items have `|`
between them. An item can have these marks:

| Mark | Meaning |
| --- | --- |
| `%t` | The item is the title. |
| `%x<n>` | The item gives the value `n`. Else it gives its number, from 1. |
| `%F` | The menu calls a function with the value. The function is the next argument. |
| `%f` | The item calls a function with the value. The function is the next argument. |
| `%m` | The item opens a submenu. The menu is the next argument. |
| `%n` | The item does not call the function of `%F`. |
| `%l` | A line follows the item. |

`dopup` shows the menu at the cursor and reads events until a mouse
button goes up. It gives the value of the item under the cursor, or -1.
`setpup(menu, item, PUP_GREY)` makes an item gray, and a gray item
gives -1. softgl draws the menu on the window, then puts the pixels
of the window back.

### Cursors

`defcursor` keeps a cursor of the `curstype` size (16 x 16 or 32 x 32).
`setcursor` gives it to the window system. Only the first plane of
the `C16X2` and `C32X2` types is used. The X11 window system makes an
X11 cursor, and the memory window system ignores cursors.

## Window systems

The layer does not know a window system. A window system library gives
the table `irisgl_winsys_default` (refer to `irisgl_winsys.h`). The
linker takes the table of the library that the program links.

### X11

Each window is an X11 window with a GLX context of softgl. The X server
does not need the GLX extension. `gconfig` makes a new context that
shares the display lists and textures of the old context. All windows
of a program share display lists and textures.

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
- `irisgl_mem_advance(ms)` moves the clock of the timers forward.

### A new window system

Give a table `irisgl_winsys_default` with these calls: `open`, `close`,
`make_current`, `reconfigure`, `swap`, `flush`, `geometry`,
`set_title` (can be NULL), `next_event`, `screen_size`, `milliseconds`
(can be NULL: no timers) and `set_cursor` (can be NULL).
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

- The X11 and memory window systems have no hardware planes. softgl
  composes the overlay, underlay and color map planes in software,
  each time a window shows a frame.
- The font manager has no font files. All fonts are the built-in font.
- A program that waits in `qread` for a timer uses the processor until
  the timer is due.
