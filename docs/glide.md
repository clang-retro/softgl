# The Glide back end

The Glide back end gives the triangles, lines and points of a softgl
context to a 3dfx Voodoo card through Glide 2. The cards are the
Voodoo Graphics, the Voodoo Rush, the Voodoo2, the Banshee and the
Voodoo3. On 32-bit DOS, a built-in driver gives the Glide functions on
the Voodoo Graphics, the Voodoo2, the Banshee and the Voodoo3, and
other built-in drivers give them on a PowerVR PCX2 card,
on an S3 ViRGE card, on a Matrox card, on an ATI Rage card, on an ATI
Rage 128 card, on the graphics of a SiS 530 or SiS 620 chipset, on a SiS 6326 card, on a SiS 300, 305,
540, 630 or 730 and on
a 3Dlabs Permedia 2 card, on an S3 Savage3D, Savage/MX, Savage/IX,
Savage4 or SuperSavage card, on the graphics of an Intel i810, i815, 830M, 845G, 852GM, 855GM or 865G chipset, on the
VIA UniChrome graphics of a CLE266, KM400, K8M800, PM800 or CN700 chipset, on an
NVIDIA RIVA 128, TNT or TNT2 card and on an NVIDIA GeForce 256,
GeForce2, GeForce3, GeForce4 Ti, GeForce4 MX or GeForce FX card. The drivers for the Permedia 2,
the Savage, the i810, the UniChrome and the NVIDIA cards are not tested. The
code is in
`backends/glide/`.

softgl still does the GL state, the transform, lighting, clipping and
culling. The card does the rasterization: Gouraud shading, the
textures of units 0 and 1, mipmaps, the Z buffer, the alpha test,
blending, fog, the color mask and the scissor box.

## How to get the Glide functions

The back end calls Glide through a table of functions,
`sgl_glide_api` in `include/softgl_glide.h`. Fill the table in one of
these three ways:

- **Windows 95 and 98.** `sgl_glide_load(&api)` loads `glide2x.dll`
  and gets each function. It gives 0 when the DLL is not there or when
  a function is missing. `sgl_glide_unload(&api)` frees the DLL. Link
  `libsoftgl-glide.a` (from `make glide`).
- **32-bit DOS, with the driver of softgl.** `sgl_glide_sst1(&api)`
  fills the table with a driver that writes the registers of a Voodoo
  Graphics card directly. A Glide library is not necessary. Use the
  clang-retro `i386-pc-msdos` target (`--config=dos32.cfg`) and link
  `libsoftgl-glide-dos.a` (from `make glide-dos`). Refer to
  [The Voodoo driver for DOS](#the-voodoo-driver-for-dos) and
  [How to select a driver for DOS](#how-to-select-a-driver-for-dos).
- **A 32-bit DOS extender, with the Glide library of 3dfx.** Link the
  Glide 2 library of the 3dfx SDK, include its `glide.h`, and fill the
  table with `SGL_GLIDE_FILL(&api)`. Compile `backends/glide/glide.c`
  with the program.

## How to use it

1. Make the context and give it a color buffer of the size of the
   screen (`sgl_set_buffer`). This buffer is for the primitives that
   softgl draws itself.
2. Fill an `sgl_glide`: `api`, `width`, `height`, `refresh` (0 for
   60 Hz), `hwnd` (the window on Windows, or 0) and `flags`. Set all
   the other fields to 0 first. For a window on the screen, refer to
   [A window on the screen](#a-window-on-the-screen).
3. Call `sgl_glide_attach(&g, ctx)`. It opens the screen of the card.
   When it gives 0, the context stays in software.
4. Draw, and call `sgl_present(ctx)` after each frame. It swaps the
   buffers of the card. `SGL_GLIDE_NO_VSYNC` stops the wait for the
   vertical retrace.
5. `sgl_destroy_context` (or `sgl_set_backend(ctx, NULL, NULL)`) closes
   the screen and stops Glide.

The size must be a Glide resolution, for example 640 x 480 or
800 x 600.

While the context uses the back end, `glGetString(GL_RENDERER)` gives
`clang-retro Glide`.

## A window on the screen

The color buffer of the context can be smaller than the screen. Then
the context is a window on the screen:

- `x` and `y` of `sgl_glide` give the position of the top left pixel of
  the color buffer on the screen, from the top left of the screen.
- The back end reads `x` and `y` again after each swap, in
  `sgl_present`. Thus the window can move from one frame to the next.
  When a part of the window is off the screen, the back end moves the
  window onto the screen.
- After each swap, the back end clears all of the new back buffer to
  the color `border` (`0x00RRGGBB`). Then the program draws its frame.
- The vertices, the clears, the scissor box and the copies between the
  card and softgl move by the position of the window.

The screen savers of clang-retro MFC on DOS use a window that moves
over a black screen.

### A single-buffered window

Set `SGL_GLIDE_SINGLE` in `flags` for a context with one color buffer.
Then:

- The card draws into the front buffer, which is on the screen. The
  program sees each primitive when the card draws it.
- `sgl_present` does not swap the buffers. It sends the primitives to
  the card and reads `x` and `y` again.
- The back end clears all of the screen to `border` when it opens the
  window and when the window moves. It does not clear the screen at
  each present, because the program adds to the frame that is on the
  screen.

The driver must have the function `RenderBuffer` (`grRenderBuffer` of
Glide). When the table does not have it, `sgl_glide_attach` gives 0 and
the context stays in software. The Voodoo driver for DOS has this
function. The other drivers for DOS do not have it yet.

The Pipes screen saver of clang-retro MFC uses a single-buffered
window.

`examples/glide/glidecube.c` shows all the steps: a cube with a
mipmapped texture and fog. Run it as `glidecube [frames]`. It stops at
Esc, after 30 seconds, or after the given number of frames.

## When softgl draws

The card draws a primitive only when it can do the GL state. softgl
draws the primitive in software when one of these is true:

- Color index mode, the logical operation, the stencil test, or
  `glDrawBuffer(GL_NONE)`.
- A color mask that is not the same for red, green and blue.
- The polygon or line stipple, smooth points, lines or polygons, or
  point size attenuation.
- An occlusion query.
- Fog with `GL_FOG_COORDINATE`, or fog without a perspective
  projection. The fog table of Glide uses the eye depth, which only a
  perspective projection gives in w.
- A blend equation other than `GL_FUNC_ADD`, separate blend factors for
  alpha, or a blend factor that Glide does not have (for example the
  constant color).
- A texture that is not 2D, a depth texture, a texture that is not RGB
  or RGBA, or a texture environment other than `GL_MODULATE`,
  `GL_REPLACE` and `GL_DECAL`. A paletted texture goes to the card as
  RGB or RGBA texels. When the palette changes, the back end loads the
  texture again.
- A texture larger than 256 texels on a side, or with a ratio of width
  to height larger than 8.
- A texture on unit 1 with a card that has one TMU. With two TMUs,
  unit 1 must use `GL_MODULATE`, and unit 0 `GL_MODULATE` or
  `GL_REPLACE`.
- The secondary color together with a texture. Glide has one iterated
  color.

Then the back end waits for the card and copies the frame and the Z
buffer to the buffers of softgl through `grLfbLock`. Before the next
primitive on the card, it copies the changed buffers back. These copies
are slow, so a program is fast only when most of its primitives stay
on the card.

`glClear` goes to the card for the color and depth buffers, also for a
scissor box.

## How the back end uses Glide

- The screen origin is the lower left. The locks of the frame use the
  upper left, because row 0 of softgl is the top row.
- The depth is in the Z buffer, as `z * 65535` in `ooz`.
- The back end snaps x and y to 1/16 pixel, as Glide requires.
- Textures go to the card as RGB 565 or ARGB 4444, with all the mipmaps
  to 1 x 1 when the filter is a mipmap filter. A texture does not cross
  a 2 MB boundary of texture memory. When the texture memory is full,
  the back end frees all the textures on the card and loads them again
  when they are necessary.
- Wide lines and large points are two triangles.
- The fog of GL (linear, exp and exp2) goes to the fog table of Glide.

## The Voodoo driver for DOS

`backends/glide/glide_sst1.c` has the Glide 2 functions that the back
end uses. These functions write the registers of the card. They do not
use a Glide library. `backends/dos/dos_hw.c` has the functions for the
hardware (`include/softgl_dos.h`):

- PCI configuration mechanism 1 (ports 0CF8h and 0CFCh), to find the
  card and to read its base address.
- DPMI functions 0800h and 0801h, to map the 16 MB of the card into the
  address space of the program.
- A clock in milliseconds.

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the IDs 121Ah:0001h
   (Voodoo Graphics), 121Ah:0002h (Voodoo2), 121Ah:0003h (Banshee),
   121Ah:0005h (Voodoo3) or 121Ah:0009h (VSA-100: Voodoo4 and Voodoo5),
   sets the memory space bit of its PCI command register, and maps
   BAR 0.
2. `grSstWinOpen` resets the chips, sets the frame buffer and the video
   timing, and gives the monitor to the Voodoo. The resolutions are
   512 x 384, 640 x 400, 640 x 480 and 800 x 600.
3. The draw functions calculate the start values and the gradients of
   each triangle, and write them to the floating point registers.
4. `grClipWindow` writes the clip registers. The card compares these
   registers with the rows of the Y origin. The Voodoo of DOSBox-X
   compares them for the triangles with screen rows from the top, also
   with the lower left origin. Thus `grSstWinOpen` draws a test
   triangle in a small clip window and reads it back. When the
   triangle is not in the bottom rows, the driver turns the clip rows
   over for the triangles. The fast fill of `grBufferClear` always
   uses the rows of the Y origin.
5. `grRenderBuffer` selects the buffer that the triangles and the
   fills write: the back buffer or the front buffer.
6. `grSstWinClose` gives the monitor back to the VGA card.

**The Banshee and the Voodoo3** have a VGA and one memory for the
screen, the 3D buffers and the textures. The 3D registers are the
registers of the Voodoo Graphics, at offset 200000h of BAR 0. For
these cards, the driver does other steps:

- `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
  linear frame buffer: 640 x 480, 800 x 600 or 1024 x 768. Video
  memory holds three color buffers (two when the memory is small),
  the depth buffer, and then the textures. The driver writes the
  addresses of the buffers to `colBufferAddr` and `auxBufferAddr`, and
  the last row of the screen to the Y origin of `miscInit0`.
- The driver writes the textures through the texture window at offset
  600000h of BAR 0. `texBaseAddr` is in bytes.
- `grBufferSwap` shows the new buffer through VBE function 4F07h, and
  sets `colBufferAddr` to the next back buffer.
- `grLfbLock` gives a copy of the buffer in system memory.

**The Voodoo4 and the Voodoo5** have the VSA-100 chip. The VSA-100 has
the registers of the Voodoo3, and the driver uses it as a Voodoo3. The
facts of the new registers come from the "h5" headers of the Glide 3
source of 3dfx. The driver does these steps more:

- `grSstWinOpen` writes `renderMode` (offset 1E0h of the 3D
  registers): 16-bit color, the write masks of red, green, blue and
  alpha, and the Y origin (the last row of the screen). Without the
  write masks, the chip writes no color.
- `grSstWinOpen` sets `stencilMode`, `sliCtrl` and `aaCtrl` to 0: no
  stencil test, no SLI and no anti-aliasing.
- A Voodoo5 has two or four VSA-100 chips. The driver uses only the
  first chip. The BIOS sets the chips without SLI for the VGA, and the
  first chip shows the screen.

The driver has these limits:

- One board, one TMU, 16-bit color, a 16-bit Z buffer and two color
  buffers.
- The texture formats RGB 565 and ARGB 4444.
- **The video clock is not set.** A real Voodoo Graphics card needs
  the PLL of its DAC set for each resolution. The driver does not do
  this yet. DOSBox-X does not need it. Test the driver on a real card
  before you use it.
- The Voodoo2 uses the same registers for most functions, but the
  driver is not tested on a Voodoo2.
- The Banshee and the Voodoo3 are tested in 86Box only. The driver
  uses one TMU of the Voodoo3.
- **The Voodoo4 and the Voodoo5 are not tested.** No emulator has a
  VSA-100. The test `tests/vsa100.c` examines only the registers that
  the driver writes. The driver uses one chip of a Voodoo5.

To build the library, the example and the test:

```sh
make OUT=build-dos32 CC="clang --config=dos32.cfg" \
  CXX="clang++ --config=dos32.cfg" AR=llvm-ar all glide-dos
```

![glidecube on the Voodoo card of DOSBox-X](images/glidecube-voodoo-dos.png)

![glidecube on the Voodoo3 2000 card of 86Box](images/glidecube-voodoo3-dos.png)

## The ViRGE driver for DOS

`backends/glide/glide_virge.c` has the same Glide 2 functions for the
3D engine of an S3 ViRGE card. The back end uses it as it uses a
Voodoo. The cards are the ViRGE, ViRGE/VX, ViRGE/DX, ViRGE/GX,
ViRGE/GX2 and Trio3D/2X.

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the vendor ID 5333h
   and the device ID of a ViRGE, and reads BAR 0.
2. `grSstWinOpen` sets a VBE mode of 15-bit color (5:5:5) at the
   resolution, and maps the linear frame buffer and the register
   window ("new MMIO", 16 MB after the frame buffer). When the VBE BIOS
   has no linear frame buffer (VBE 1.2), the driver sets the address
   of the frame buffer in the registers CR59 and CR5A of the card.
3. Video memory holds three color buffers (two when the memory is
   small), the 16-bit Z buffer, and then the textures.
4. The draw functions calculate the start values and the gradients of
   each triangle, and write them to the 3D registers. Lines and points
   are two triangles.
5. `grBufferClear` uses the rectangle fill of the 2D engine.
6. `grBufferSwap` shows the new buffer through VBE function 4F07h.
   With two buffers, the driver first waits for the vertical retrace.
7. `grSstWinClose` sets the text mode again.

The ViRGE draws less than a Voodoo. The driver sets the `limits` of
its table (the `SGL_GLIDE_LIMIT_` flags in `include/softgl_glide.h`).
When a draw needs a function that the card does not have, the back end
gives the draw to softgl, and softgl draws it in software:

- The only blend is (source alpha, 1 - source alpha).
- No alpha test and no color mask.
- The fog uses the vertex alpha. Thus, no fog with a blend.
- The alpha is the texture alpha or the vertex alpha. It is not the
  product of the two.
- Only square textures. The formats are RGB 565 (stored as ARGB 1555)
  and ARGB 4444.
- **A clamped texture wraps.** The card has no clamp mode.
- The driver is tested in 86Box only. Test it on a real card before you
  use it.

![glidecube on the ViRGE/DX card of 86Box](images/glidecube-virge-dos.png)

## The Matrox driver for DOS

`backends/glide/glide_mga.c` has the same Glide 2 functions for the
drawing engine of a Matrox card. The cards are the Mystique, the
Mystique 220, the Millennium II and the Productiva G100. The driver
does not support the Millennium (it has no texture engine).

The driver also accepts the G200 (device IDs 0520h and 0521h), the G400
and G450 (0525h) and the G550 (2527h). The drawing engine of these cards
has the registers of the G100, and the driver uses them as on a G100.
The driver does not use the WARP setup engine of these cards. 86Box does
not emulate these cards. **The driver is not tested on them.**

The G400, the G450 and the G550 have two texture units (map 0 and map
1). On these cards, the driver tells Glide that it has two TMUs, and
the engine draws two textures in one pass:

- Each TMU has one half of the texture memory.
- When the texture of TMU 0 is multiplied by the texture of TMU 1, the
  driver sets the dual texture mode (bit 7 of TEXCTL2). It writes the
  texture registers and the texture coordinates (TMR0 to TMR8) of map
  1 while bit 31 of TEXCTL2 selects map 1. The X.Org mga driver uses
  the same steps.
- The two texture stages (TDUALSTAGE0 and TDUALSTAGE1) make the color,
  as in the Mesa mga driver. Stage 0 gives the texture of map 0, or
  that texture times the vertex color (GL_MODULATE). Stage 1 multiplies
  the color of stage 0 by the texture of map 1. With one texture,
  stage 1 is the same as stage 0. On these cards the driver does not
  use the modulate bit of TEXCTL.
- When only TMU 1 has a texture, map 0 uses the texture and the
  coordinates of TMU 1.

The host test `tests/mga.c` examines the register writes of these
steps on a fake card.

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the vendor ID 102Bh
   and the device ID of a supported card. It maps the registers (the
   control aperture). On the Mystique, the registers are at BAR 0; on
   the other cards, they are at BAR 1.
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds three color buffers (two
   when the memory is small), the 16-bit Z buffer, and then the
   textures.
3. The engine draws trapezoids. The driver divides each triangle into
   two trapezoids (the rows above the middle vertex, and the rows from
   it). It calculates the Bresenham terms of the edges, and the start
   values and the gradients of Z, the color and the texture
   coordinates (S, T and Q). Lines and points are two triangles.
4. `grBufferClear` fills the clip window with a trapezoid of one color.
5. `grBufferSwap` shows the new buffer through VBE function 4F07h, as
   the ViRGE driver does.

The driver has these limits. The back end gives a draw that needs one
of them to softgl:

- No blend and no alpha test.
- No fog on the Mystique and the Millennium II. On the G100 and later, the fog of
  a textured triangle is calculated for each pixel. The fog of a
  triangle without a texture is calculated at the vertices.
- The alpha is the texture alpha or the vertex alpha. It is not the
  product of the two.
- **No mipmaps.** The card uses the largest level of a texture.
- The Mystique and the Millennium II use the nearest texel. The G100
  and later also have the bilinear filter (86Box shows small errors with it).
- The texture formats are RGB 565 and ARGB 4444.
- The driver is tested in 86Box only. Test it on a real card before you
  use it.

The Matrox engine of 86Box does not always continue a trapezoid from
the registers of the trapezoid before it. Thus, the driver writes all
the registers for each trapezoid.

![glidecube on the Mystique card of 86Box, without fog](images/glidecube-matrox-dos.png)

## The ATI driver for DOS

`backends/glide/glide_ati.c` has the same Glide 2 functions for the 3D
engine of an ATI mach64 card. The cards are the 3D Rage, the 3D Rage
II, II+ and IIc, the 3D Rage Pro, the Rage LT Pro, the Rage XL and XC,
and the Rage Mobility. The Rage 128 has a different engine and its own
driver (see below).

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the vendor ID 1002h
   and the device ID of a supported card. A Rage Pro is found before
   the older cards. The driver maps the register window at BAR 2:
   block 1, then block 0. When BAR 2 has no address (the 3D Rage), the
   driver uses the last 2 KB of the first 8 MB of the linear aperture
   (BAR 0), and sets bit 27 of `BUS_CNTL` to open block 1 there.
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds three color buffers (two
   when the memory is small), the 16-bit Z buffer, and then the
   textures with their mipmaps.
3. The driver draws the triangles. The two engines are different (see
   below). Lines and points are two triangles.
4. `grBufferClear` fills the clip window with the rectangle fill of the
   2D engine: the back buffer, then the Z buffer.
5. `grBufferSwap` shows the new buffer through VBE function 4F07h, as
   the other drivers do.

**The Rage Pro and later cards** have a setup engine. For each
triangle, the driver writes the three vertices: X and Y in quarter
pixels, Z (16.16), the color, the fog factor, and S, T and W as IEEE
floats. Then it writes one over the area of the triangle. This write
starts the triangle. The engine calculates the edges and the gradients
itself.

**The 3D Rage and the Rage II** draw trapezoids. The driver divides each
triangle into two trapezoids, as the Matrox driver does. It calculates
the Bresenham terms of the edges, and the start values and the
gradients of the color, the alpha and Z. These engines have no
perspective division: S and T are quadratics of the screen position.
The driver uses the quadratic that agrees with the perspective texture
at the three vertices and at the middles of the three edges. A large
triangle with a strong perspective (one W more than 1.5 times another)
is divided into four triangles, at most two times.

The cards do Gouraud shading, the texture (replace, modulate and decal),
mipmaps (the nearest level), the bilinear filter, the Z buffer, the
blend, fog, the color mask and the scissor box. The Rage Pro also does
the alpha test. The driver has these limits. The back end gives a draw
that needs one of them to softgl:

- The blend and the fog use the same unit of the card: no fog with a
  blend.
- One texture unit.
- The 3D Rage and the Rage II have no alpha test and no clamp of the
  texture. The alpha is the texture alpha or the vertex alpha. It is
  not the product of the two.
- The texture formats are RGB 565 and ARGB 4444.
- The driver is tested in 86Box only. Test it on a real card before you
  use it.

![glidecube on the 3D Rage Pro card of 86Box](images/glidecube-ati-dos.png)

![glidecube on the 3D Rage II+ card of 86Box](images/glidecube-rage2-dos.png)

## The PowerVR driver for DOS

`backends/glide/glide_pvr.c` has the same Glide 2 functions for the
PowerVR PCX2 of NEC and VideoLogic (PCI ID 1033h:0046h). The card has
no frame buffer and no VGA. It is installed with a 2D card. The PCX2
keeps all the triangles of a frame, then draws the frame in tiles of 32
pixels. It writes the pixels into the linear frame buffer of the 2D
card through bus mastering.

The driver does these steps:

1. `grGlideInit` finds the card, maps its registers (BAR 0) and its 4
   MB of texture memory (BAR 1), and sets bus mastering.
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer on the 2D card. Two color buffers must fit in
   video memory. The driver gets up to 384 KB of DOS memory for the
   ISP parameters (the planes and the tile list), and writes its
   physical pages into the page table of the card.
3. For each triangle, the driver writes a shading block (TSP) into the
   texture memory and four planes into the ISP memory: the depth plane
   and the three edges. The planes are IEEE floats.
4. `grBufferSwap` writes the tile list, starts the render and waits for
   its end. The card writes the frame into the back buffer. Then the
   driver waits for the vertical retrace and shows the new buffer
   through VBE function 4F07h.

The card has no Z buffer. It sorts the opaque triangles by their
depth plane in each tile. Without a depth test, the driver gives each
triangle a depth that is nearer than the triangle before it.

The card does the texture, the bilinear filter and the perspective
correction. Its textures are square, with a side of 32 to 256 texels.
The driver stretches a texture that is not square or that is smaller
to a square.
For Gouraud shading, the card has one color and one intensity for each
vertex. The driver gives:

- A flat triangle when the three colors are equal.
- A color times the intensity when the colors have one hue.
- Other colors without a texture: a flat triangle and one or two
  translucent passes with a ramp texture.

Fog is a translucent pass of the fog color with the fog of each vertex.
A blend is a translucent pass. Translucent triangles must come from
back to front.

The driver has these limits. The back end gives a draw that needs one
of them to softgl:

- No alpha test, no color mask and no clamp of the texture.
- The blend is the source alpha blend only. No fog with a blend.
- **No mipmaps.** The card uses the largest level of a texture.
- With a texture or a blend, the vertex colors must have one hue.
- The alpha is the texture alpha or the vertex alpha. It is not the
  product of the two.
- The card does not show the 2D card. Use a 2D card with a VBE BIOS
  that has a linear frame buffer (the S3 ViRGE BIOS of 86Box has no
  linear frame buffer).
- The driver is tested in 86Box only. Test it on a real card before you
  use it.

![glidecube on the PowerVR PCX2 card of 86Box, with a Mystique](images/glidecube-powervr-dos.png)

## The Rage 128 driver for DOS

`backends/glide/glide_r128.c` has the same Glide 2 functions for the 3D
engine of an ATI Rage 128 card. The cards are the Rage 128 GL and VR,
the Rage 128 Pro, the Rage 128 Pro Ultra, the Rage 128 4X, the Rage
Fury, the Xpert 128 and the Rage Mobility M3 and M4.

The Rage 128 draws only from the command packets of its command engine
(the CCE). The driver writes the packets with the processor (the PIO
mode of the CCE). Each pair of dwords goes to `PM4_FIFO_DATA_EVEN`
(1000h) and `PM4_FIFO_DATA_ODD` (1004h). Before each pair, the driver
makes sure that the FIFO has two free entries (`PM4_STAT`, bits 0 to
11).

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the vendor ID 1002h
   and the device ID of a Rage 128 chip. The driver maps the registers
   (BAR 2, 16 KB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds three color buffers (two
   when the memory is small), the 16-bit Z buffer, and then the
   textures with their mipmaps. The driver loads the CCE microcode
   (see below), starts the CCE in the PIO mode with 192 FIFO entries,
   and writes the 3D state that does not change.
3. For each triangle, the driver writes the changed 3D state with
   type-0 packets. Then it writes one `3D_RNDR_GEN_PRIM` packet with
   the three vertices: X, Y, Z, 1/W, the color, the fog factor, and S
   and T. The engine calculates the edges, the gradients and the
   perspective division. Lines and points are two triangles.
4. `grBufferClear` fills the clip window with a `PAINT_MULTI` packet:
   the back buffer, then the Z buffer. After a fill, the driver writes
   the 3D state again, as the r128 DRM driver of Linux does.
5. `grBufferSwap` waits until the CCE and the engine are idle, and
   shows the new buffer through VBE function 4F07h, as the other
   drivers do.

**The microcode.** The CCE runs microcode, and the BIOS does not load
it. On a real card, put the file `R128CCE.BIN` in the current
directory, or set the environment variable `SGL_R128_CCE` to the path
of the file. The file is `r128/r128_cce.bin` of linux-firmware: 256
entries of two big-endian 32-bit words (2048 bytes). softgl does not
include the file. Without the file, the driver starts the CCE without
new microcode. 86Box does not need the microcode.

The card does Gouraud shading, the texture (replace, modulate and
decal), the alpha of the texture, of the vertex or the product of the
two, mipmaps (the nearest level), the bilinear filter, the clamp of
the texture, the Z buffer, the alpha test, the blend with fog, the
color mask and the scissor box. The driver sets no limits. These
limits stay:

- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.
- The driver is tested in 86Box only (`ati_xpert128_pci`). Test it on a
  real card before you use it.

![glidecube on the Xpert 128 card of 86Box](images/glidecube-rage128-dos.png)

## The Radeon driver for DOS

`backends/glide/glide_radeon.c` has the same Glide 2 functions for the
3D engine of an ATI Radeon card of the R100 or the R200 family:

- R100: the Radeon (R100), the Radeon 7000 and VE (RV100), the Radeon
  7500 (RV200), the Mobility M6 and M7, and the IGP 320 and 340.
- R200: the Radeon 8500 and 9100 (R200), the Radeon 9000 (RV250), the
  Radeon 9200 (RV280), the Mobility M9, and the IGP 9100.

The register facts come from the open Radeon drivers: the `radeon` and
`r200` drivers of Mesa and the X.Org `ati` driver. 86Box does not
emulate the cards. **The driver is not tested on a real card.**

The driver writes the registers with the processor (MMIO). It does not
use the command processor (the CP), thus it needs no microcode file.
The X.Org driver uses the same path for its Render acceleration. Each
register write uses an entry of the FIFO of the engine (64 entries).
Before the writes, the driver reads the free entries in `RBBM_STATUS`.

The driver does these steps:

1. `grGlideInit` finds the first PCI function with the vendor ID 1002h
   and the device ID of an R100 or R200 chip. The driver maps the
   registers (BAR 2, 64 KB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds three color buffers (two
   when the memory is small), the 16-bit Z buffer, and then the
   textures with their mipmaps. The engine addresses video memory from
   the start in `MC_FB_LOCATION`. The driver adds this start to each
   offset that it gives to the engine.
3. For each triangle, the driver writes the changed 3D state
   registers. Then it writes `SE_VF_CNTL` (a list of one triangle) and
   the three vertices to `SE_PORT_DATA0`: X, Y, Z, 1/W, the color, the
   specular color with the fog factor in its alpha, and S and T. The
   engine calculates the edges, the gradients and the perspective
   division. Lines and points are two triangles.
4. `grBufferClear` fills the clip window with the rectangle fill of the
   2D engine: the back buffer, then the Z buffer. `WAIT_UNTIL` makes
   the 2D engine wait for the 3D engine, and the 3D engine wait for the
   fill.
5. `grBufferSwap` waits until the engine is idle and its caches are in
   memory. Then it shows the new buffer through VBE function 4F07h, as
   the other drivers do.

The R100 and the R200 have the same buffer, blend, Z and fog
registers. These parts are different:

- The R100 vertex format is in `SE_VTX_FMT` and `SE_COORD_FMT`. The
  R200 vertex format is in `SE_VTX_FMT_0`, `SE_VTX_FMT_1`,
  `SE_VTE_CNTL` and `SE_VAP_CNTL`.
- The texture registers and the combiner registers are at other
  addresses. The R100 combiner calculates A x B + C or a blend. The
  R200 combiner calculates A x B + C or a linear interpolation.
- The R100, the RV200 and the R200 family send the vertices around
  the TCL engine. The RV100 and the IGPs have no TCL engine and need
  `TCL_BYPASS`, as in the X.Org driver.

The card does Gouraud shading, the texture (`GL_REPLACE`,
`GL_MODULATE` and `GL_DECAL`), the alpha of the texture, of the vertex
or the product of the two, mipmaps (the nearest level), the bilinear
filter, the clamp of the texture, the Z buffer, the alpha test, the
blend with fog, the color mask and the scissor box. The driver sets no
limits. These limits stay:

- One texture unit.
- The texture formats are RGB 565 and ARGB 4444. Each row of a texture
  level is a multiple of 32 bytes, as the engine reads it.
- These parts are not certain, and need a test on a real card: the
  texture cache after a texture download (the driver writes the
  texture registers again), and the TCL setting of the R100 and the
  RV200.

## The SiS driver for DOS

`backends/glide/glide_sis.c` has the same Glide 2 functions for the 3D
engine of the SiS 6306: the graphics in the north bridge of the SiS 530
and SiS 620 chipsets (PCI ID 1039h:6306h). It also drives the SiS 6326
card (1039h:6326h), and the 3D engine of the SiS 300 family: the SiS
300 and 305 cards (1039h:0300h), and the graphics of the SiS 540
(1039h:5300h) and of the SiS 630 and 730 (1039h:6300h) chipsets.

The driver does these steps:

1. `grGlideInit` finds the graphics and maps the MMIO window (BAR 1,
   64 KB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory (the shared memory of the
   chipset) holds three color buffers (two when the memory is small),
   the Z buffer, and then the textures with their mipmaps.
3. For each triangle, the driver writes the changed 3D state
   registers, then the three vertices: X, Y, Z, the color, the fog
   factor, and U, V and 1/W as IEEE floats. A write of `TFIRE` (89FCh)
   starts the triangle. The engine calculates the edges, the gradients
   and the perspective division. Lines and points are two triangles.
4. `grBufferClear` fills the clip window with the rectangle fill of the
   2D engine: the back buffer, then the Z buffer. The driver waits for
   the end of each fill, because the 3D engine does not wait for the 2D
   engine.
5. `grBufferSwap` shows the new buffer through VBE function 4F07h, as
   the other drivers do.

The Z buffer has 15 bits in each 16-bit word. The driver converts the
Z values of `grBufferClear` and of the locks of the Z buffer.

The engine draws a pixel whose center is on an edge for the two
triangles of the edge. Thus the driver moves all the vertices by a
small offset (1/256 pixel in x, 1/512 pixel in y): the edges of a
usual model then do not go through the centers of the pixels, and a
blend does not draw a pixel two times.

The card does Gouraud shading, the texture (replace and modulate), the
alpha of the texture, of the vertex or the product of the two, mipmaps
(the nearest level), the bilinear filter, the clamp of the texture,
the Z buffer, the alpha test, the blend with fog and the scissor box.
The driver has these limits. The back end gives a draw that needs one
of them to softgl:

- No color mask.
- No `GL_DECAL` of an RGBA texture (`SGL_GLIDE_LIMIT_DECAL`).
- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.
- The driver does not dither.
- The register facts come from the SiS 6306 model of 86Box only. The
  driver is tested in 86Box only (the Gigabyte GA-5SMM board,
  `--machine 5smm --card internal`). Test it on a real computer before
  you use it.

![glidecube on the SiS 530 graphics of 86Box](images/glidecube-sis-dos.png)

### The SiS 6326

The SiS 6326 has the same 3D registers as the SiS 6306 (`sis6326_reg.h`
of the Mesa `sis` driver). But it has the first 2D engine of SiS, at
8280h to 82ACh. Thus `grBufferClear` on a 6326 uses the fill of the
X.Org `sis` driver (`SiSSetupForFillRectSolid` and
`SiSSubsequentFillRectSolid`): the ROP and the color, the pitch, the
height and the width in bytes (each minus 1), the address of the first
pixel, then a 16-bit write of the command at 82AAh. The driver waits
for the end of the fill with bit 30 of 82A8h.

**The driver is not tested on a 6326.** 86Box has no 6326. The test
`tests/sis.c` examines only the detection and the register writes of
the fills.

### The SiS 300 family

The SiS 300, 305, 540, 630 and 730 have a new 3D engine with two
texture units, and the 2D engine of the SiS 6306. The register facts
come from the Mesa `sis` driver (`sis_reg.h`, `sis_state.c`,
`sis_texstate.c`, `sis_tris.c` and `sis_clear.c`) and from the X.Org
`sis` driver (`init.c` and `sis_driver.c`).

1. `grSstWinOpen` sets the engines as the X.Org driver does. It
   unlocks the extended sequencer registers (SR05 = 86h), sets the MMIO
   window (SR20 bits 0, 5 and 7) and the 2D and 3D engines (SR1E bits
   1, 3, 4 and 6). It puts the command queue of 512 KB at the end of
   video memory (SR26 and SR27). The textures do not use that memory.
2. For each triangle, the driver waits for 64 free entries in the
   command queue (8240h). It writes the changed state registers, then
   for each vertex X, Y, Z, 1/W, the U and V of each texture unit, and
   the color. The write of the color of the third vertex starts the
   triangle. X and Y have the offset of -0.5 of the Mesa driver.
3. Glide TMU 0 and TMU 1 are the two texture units. Each TMU has its
   half of the texture memory. When the texture combine of glide.c
   uses TMU 1 alone, unit 0 gets the texture of TMU 1. The blend stage
   0 gives the texel of unit 0 (times the vertex color for
   `GL_MODULATE`); with two units, stage 1 multiplies the result by
   the texel of unit 1.
4. A new texture or new texels clear the texture cache before the next
   triangle (bit 6 of 8A00h).
5. Before the driver waits for the engines, it ends the list of
   primitives (8B50h and 8B60h), as the Mesa driver does.
6. `grBufferClear` uses the fill of the 2D engine with the color depth
   in 8204h. A write of 8240h starts the fill.

The engine has a color write mask and a Z buffer of 16 bits. The driver
has these limits:

- No fog (`SGL_GLIDE_LIMIT_NO_FOG`). The Mesa driver does not tell how
  a fog factor in a vertex works. Thus softgl draws the fog in
  software.
- No `GL_DECAL` of an RGBA texture (`SGL_GLIDE_LIMIT_DECAL`).

**The driver is not tested on a SiS 300.** 86Box has no card of the
SiS 300 family. The test `tests/sis.c` examines the register writes
only.

## The Permedia 2 driver for DOS

`backends/glide/glide_pm2.c` has the same Glide 2 functions for the 3D
engine of a 3Dlabs Permedia 2 or Permedia 2v card (PCI IDs 104Ch:3D07h,
3D3Dh:0007h and 3D3Dh:0009h). The register facts come from the TVP4020
PERMEDIA 2 Programmer's Reference Manual of Texas Instruments. 86Box
does not emulate the card. **The driver is not tested.**

The driver does these steps:

1. `grGlideInit` finds the card and maps the registers (region 0,
   128 KB). It sets the PCI disconnect: a write to a full input FIFO
   then waits, and is not lost.
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds three color buffers (two
   when the memory is small), the 16-bit Z buffer (the "localbuffer")
   and then the textures. The card gives the address of a pixel from
   the "partial products" of the row width. Thus the width of the rows
   must be a width of Appendix C of the manual (640, 800 and 1024 are).
3. For each triangle, the driver writes the changed state registers,
   then the three vertices to the vertex store of the Delta unit (the
   set-up unit in the chip): X, Y, Z, the color, the fog factor, and
   S, T and Q as IEEE floats. The DrawTriangle command starts the
   triangle. The Delta unit calculates the edges and the gradients.
   Lines and points are two triangles.
4. `grBufferClear` fills the clip window with a rectangle of one raw
   16-bit value (the `UseConstantFBWriteData` mode): the back buffer,
   then the Z buffer. This mode does not need SGRAM.
5. `grBufferSwap` waits for the Sync tag at the output FIFO, then shows
   the new buffer through VBE function 4F07h.

S and T are in texels, times Q = 1/W. The Delta unit normalizes S, T
and Q before the set-up.

The card does Gouraud shading, the texture (`GL_MODULATE`, `GL_DECAL`
and `GL_REPLACE`), the bilinear filter, the clamp of the texture, the
Z buffer, the fog, the dither, the color mask and the scissor box. The
driver has these limits. The back end gives a draw that needs one of
them to softgl:

- No alpha test (`SGL_GLIDE_LIMIT_ALPHA_TEST`).
- The only blend is (source alpha, 1 - source alpha)
  (`SGL_GLIDE_LIMIT_BLEND`).
- **No mipmaps.** The card uses the largest level of a texture.
- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.

## The Savage driver for DOS

`backends/glide/glide_savage.c` has the same Glide 2 functions for the
3D engine of two S3 Savage families:

- The Savage4 family: the Savage4 (PCI ID 5333h:8A22h, 8A23h), the
  ProSavage (8A25h, 8A26h), the Twister (8D01h, 8D02h), the ProSavage
  DDR (8D03h, 8D04h) and the SuperSavage MX and IX (8C22h to 8C2Fh).
- The Savage3D series: the Savage3D (8A20h), the Savage3D-MV (8A21h),
  the Savage/MX (8C10h, 8C11h) and the Savage/IX (8C12h, 8C13h).

The register facts come from the open source Savage drivers: the Mesa
`savage` DRI driver, the Linux `savage` DRM driver and the X.Org
`savage` driver. 86Box does not emulate the cards. **The driver is not
tested on a card.** The test `tests/savage3d.c` examines only the
commands that the driver writes for the Savage3D series.

The SuperSavage has the 3D engine of the Savage4 family, as in the Mesa
and Linux drivers. Its tiled aperture is PCI region 2, not 32 MB after
video memory, and the driver turns off block write in the global
bitmap descriptor, as the X.Org driver does. The X.Org driver does not
use a tiled screen on the SuperSavage because of a bug. This driver
keeps a linear screen, but the 3D engine still draws into tiled
buffers. **This is not tested.**

The Savage 2000 has other 3D registers, and no open source driver
uses its 3D engine. The driver does not find it.

The 3D engine of the Savage draws only into tiled buffers. A tile is
2 KB: 64 x 16 pixels of 16 bits. The driver does these steps:

1. `grGlideInit` finds the card, enables its memory space and maps the
   registers (region 0, 512 KB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds the screen (linear), a tiled
   back buffer, a tiled 16-bit Z buffer and then the textures. The
   driver sets the 2D engine and the Burst Command Interface (BCI) as
   the X.Org driver does, without the command overflow buffer.
3. For each triangle, the driver writes the changed 3D registers with
   SetRegister commands to the BCI, then a DrawPrimitive command with
   the three vertices: X, Y, Z, 1/W, the color, the fog factor (in the
   alpha of the specular color), and S and T. The card does the
   set-up. Lines and points are two triangles.
4. `grBufferClear` fills the clip window with a 2D rectangle: the back
   buffer, then the Z buffer.
5. `grBufferSwap` copies the tiled back buffer to the linear screen
   with a 2D blit. The 2D engine reads the tiles and writes the linear
   rows.

The card keeps 1 - Z in the Z buffer, and the driver uses the reverse Z
compare, as the Mesa driver does. S and T go from 0 to 1 across the
texture. The textures are also tiled: `grTexDownloadMipMap` writes the
texels in the tile order of the Mesa driver. A side of less than 8
texels is made 8 texels long: the driver repeats each texel.

A lock of the back buffer or of the Z buffer reads and writes through
the tiled aperture of the card (16 MB for each surface, after the first
32 MB of region 1). The aperture shows a tiled surface as linear rows
of 4096 bytes.

The card does Gouraud shading, the texture (`GL_MODULATE`, `GL_DECAL`
and `GL_REPLACE`), the bilinear filter, the clamp of the texture, the
Z buffer, the fog, the dither, the color mask, the blend, the alpha
test and the scissor box. The driver sets no limits, but:

- **No mipmaps.** The card uses the largest level of a texture.
- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.

### The Savage3D series

The Savage3D series has the same BCI, 2D engine and tiles as the
Savage4 family. The driver changes these items for it:

- PCI region 0 holds video memory. The registers are at 16 MB in
  region 0, and the tiled aperture is at 32 MB in region 0.
- The status register is at 48C00h.
- The BCI uses a command overflow buffer (COB) of 128 KB at the end of
  video memory, as the X.Org driver does. The hardware cursor and the
  textures are before the COB.
- A tiled surface of the aperture has the width in tiles at bit 24 and
  the offset in bytes. The aperture shows a surface as linear rows of
  8192 bytes.
- The 3D registers have other indices and other layouts. One DrawCtrl
  register holds the blend, the alpha test, the dither and the texture
  blend. Two scissor registers hold the clip window. DrawPrimitive has
  no skip flags for a second texture.

These limits apply only to the Savage3D series:

- The texture wrap mode is the same for S and T. The driver uses the
  mode of S.
- The texture unit always does the color key test, as the Mesa driver
  does. The Mesa driver must do this to get a correct alpha test and
  blend. A texel of the color 26AEh (5:6:5) is transparent.
- `GL_DECAL` and `GL_MODULATE` with an ARGB 4444 texture and the vertex
  alpha use the texture blends of the Mesa driver. These blends can
  multiply the alpha by the texture alpha.

## The i810 and i830 driver for DOS

`backends/glide/glide_i810.c` has the same Glide 2 functions for the
3D engine of the graphics of the Intel i810 and i815 chipsets: the i810
(PCI ID 8086h:7121h), the i810-DC100 (7123h), the i810E (7125h) and the
i815 (1132h). It also drives the graphics of the i830 family: the 830M
(3577h), the 845G (2562h), the 852GM and 855GM (3582h) and the 865G
(2572h). See "The i830 family" below for the differences.

The register and command facts come from the open source i810
drivers: the Mesa `i810` DRI driver, the legacy i810 code of the X.Org
`intel` driver, and the Linux `i810` DRM and `intel-agp` drivers. No
emulator has the i810 graphics. **The driver is not tested on a
computer.** The test `tests/i810.c` examines only the commands that the
driver writes.

### Memory

The i810 has no video memory. The card reads and writes system memory
through the graphics translation table (GTT). The GTT has 16384 page
entries. It maps the 64 MB graphics aperture (PCI region 0) to 4 KB
pages of system memory. The video BIOS fills the GTT for the screen.

The driver gets its memory from the XMS driver (`sgl_phys_alloc` in
`include/softgl_dos.h`, which uses `<xms.h>` of the C library). Thus:

- You must load an XMS driver (`HIMEM.SYS` or other) before the
  program starts.
- DOS/32A takes all extended memory when it starts. You must set a
  limit to keep memory for XMS. Use `SET DOS32A=/EXTMEM:8192`, or
  write the limit into the program with
  `dos32a-extmem.py program.exe 8192` (in `share/clang-retro` of the
  toolchain).
- At 640 x 480, the driver needs approximately 4 MB of XMS memory, and
  64 KB more for the GTT.
- A C library without `<xms.h>` gives no XMS memory. Then
  `grSstWinOpen` fails.

### Steps

1. `grGlideInit` finds the card, enables its memory space and bus
   mastering, and maps the registers (PCI region 1, 512 KB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5). The screen
   is in the aperture, where the BIOS put it. The driver gets one XMS
   block for the back buffer, the 16-bit Z buffer, the ring buffer
   (64 KB) and the textures (2 MB). The back buffer and the Z buffer
   have a pitch of 2048 bytes. The driver also gets a second XMS block
   for a copy of the GTT. It copies the GTT entries of the BIOS into
   the copy, gives the copy to the card (`PGETBL_CTL`), and writes the
   entries of the first block after the memory of the BIOS, on a 1 MB
   boundary.
3. The driver starts the low priority ring buffer (LP ring) in the
   first block, as the X.Org driver does. Then it writes the 3D state
   that does not change.
4. For each triangle, the driver writes the changed 3D state, then a
   `GFX_OP_PRIMITIVE` command with the three vertices: X, Y, Z, 1/W,
   the color, the fog factor (in the alpha of the specular color), and
   U and V. Lines and points are two triangles.
5. `grBufferClear` fills the clip window with a `COLOR_BLT` command:
   the back buffer, then the Z buffer.
6. `grBufferSwap` copies the back buffer to the screen with a
   `SRC_COPY_BLT` command.
7. `grSstWinClose` gives the ring and the GTT of the BIOS back to the
   card. Then it frees the XMS blocks.

The textures are linear. Each row has a pitch of a power of 2 (32
bytes or more), and the levels are one below the other, as in the Mesa
driver. `grTexDownloadMipMap` writes the texels through the aperture.
The next triangle flushes the map cache of the card.

The card does Gouraud shading, the texture (`GL_MODULATE`, `GL_DECAL`
and `GL_REPLACE`), mipmaps (the nearest level), the bilinear filter,
the clamp of the texture, the Z buffer, the fog, the dither, the color
mask, the blend, the alpha test and the scissor box. The driver sets no
limits, but:

- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.
- The width of the screen is 1024 pixels or less.
- The alpha test uses the high 6 bits of the reference value.

### Items that are not known

These items come from the source code of other drivers, and are not
examined on a computer:

- The `GFX_OP_PRIMITIVE` command. The Linux DRM driver gives it. The
  Mesa driver uses vertex buffers through DMA, which the DRM driver
  sends.
- The read of the GTT entries through the register window at 10000h.
- The GTT of the BIOS in DOS. The BIOS must enable the GTT
  (`PGETBL_CTL` bit 0). Else `grSstWinOpen` fails.
- The VBE linear frame buffer address. The driver thinks that it is in
  the aperture.
- The last row and the last column of the scissor box (inclusive or
  not).
- The encoding of the fog factor.

### The i830 family

The graphics of the 830M, 845G, 852GM, 855GM and 865G chipsets have the
same GTT, LP ring and primitive command as the i810. The facts for the
other parts come from the i830 code of the Mesa `i915` classic driver
and from the Linux `intel-gtt` driver. The differences are:

1. The BIOS keeps its GTT in stolen memory. The driver does not make a
   copy. It keeps the GTT entries after the memory of the BIOS, writes
   the pages of its XMS block there, and puts back the old entries in
   `grSstWinClose`. Thus the driver needs only one XMS block.
2. The 3D state commands are different. The driver writes the state
   that the Mesa driver writes at the start (the color and Z buffers,
   the vertex fog, the texture streams, no transforms), then for each
   triangle the changed enables, blend, alpha test, Z compare, vertex
   format, texture blend stages and map state.
3. The driver gives two TMUs, as a Voodoo2. Texture map 0 is TMU 0 and
   map 1 is TMU 1. Each TMU has one half of the texture memory. Blend
   stage 0 gives the texture of one map, or the product of the two
   maps. Blend stage 1 combines it with the vertex color
   (`GL_REPLACE`, `GL_MODULATE` or `GL_DECAL`).
4. The pitch of a texture is a power of 2, 64 bytes or more. Each
   mipmap level has an even number of rows, as in the Mesa driver.
5. The 855GM and the 865G have a max LOD with 2 fraction bits, and the
   LOD preclamp. The 830M and the 845G have an integer max LOD.
6. The destination state has a pixel bias of 0.5, as in the Mesa
   driver. Thus the driver does not move the vertices by -0.5.
7. The clear and the swap use `XY_COLOR_BLT` and `XY_SRC_COPY_BLT`.

These items are not known: the GTT of the BIOS in DOS (the driver
thinks that the entries after the VBE memory are free), the texture
blend stages without a test on a computer, and the 3D state that the
Mesa driver does not write.

## The VIA UniChrome driver for DOS

`backends/glide/glide_via.c` has the same Glide 2 functions for the
3D engine of the VIA UniChrome and UniChrome Pro graphics: the CLE266
(PCI ID 1106h:3122h), the KM400 (7205h), the K8M800 (3108h), the PM800
(3118h) and the CN700 (3344h). Select it with the name `"unichrome"`.

The register facts come from the open source VIA drivers: the Mesa
`unichrome` DRI driver, the Linux `via` DRM driver and the Linux
`viafb` driver. No emulator has the UniChrome. **The driver is not
tested on a computer.** The test `tests/via.c` examines only the
commands that the driver writes.

1. The registers are in PCI region 1 (MMIO). The driver writes the
   commands through the MMIO window, as the PCI path of the DRM driver
   does. A HEADER2 command writes its parameter type to register 43Ch,
   and its data to the transfer space at 440h.
2. `grSstWinOpen` resets the engine as `viafb` does. The virtual
   command queue is 256 KB at the end of video memory.
3. The clear uses the fill of the 2D engine, for the color buffer and
   for the Z buffer of 16 bits.
4. The 3D state is a list of registers. The driver writes only the
   groups that change: the general state, the texture general
   register, and the registers of each texture unit.
5. The driver gives two TMUs, as a Voodoo2. Each TMU has one half of the
   texture memory. Texture unit 0 gives the texture of one TMU, or the
   product of the vertex color and the texture. Unit 1 multiplies by
   the texture of TMU 1. When only TMU 1 has a texture, the driver
   puts it in unit 0.
6. A triangle is the vertex command: command B (the vertex format),
   command A (the primitive), the three vertices, then command A with
   the fire bit. Each vertex has X, Y, Z, W, the color, the fog factor
   and the S and T of each unit. The engine multiplies S and T by W.
7. The fog is the vertex fog of Glide, with the fog factor in the
   alpha of the specular color.

These items are not known: the reset of the engine in DOS after the
VBE BIOS, the texture blend registers without a test on a computer,
and the timing of the virtual queue.

## The TNT driver for DOS

`backends/glide/glide_tnt.c` has the same Glide 2 functions for the
3D engine of the NVIDIA RIVA TNT (NV4, PCI ID 10DEh:0020h) and the
TNT2 family (NV5: the TNT2, the TNT2 Ultra, the TNT2 M64, the Vanta
and the Aladdin TNT2). The register facts come from the open source
NVIDIA drivers: the XFree86 4.3 `riva` driver, the Mesa `nouveau`
classic driver and the Linux `nouveau` driver. 86Box does not emulate
the cards. **The driver is not tested.** The RIVA 128 (NV3) and the
GeForce (NV1x) have other 3D engines. They have their own drivers (see
below).

The driver does these steps:

1. `grGlideInit` finds the card, enables its memory space and maps the
   registers (region 0, 16 MB).
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds two color buffers, a 16-bit
   Z buffer and then the textures. The driver loads the fixed state of
   the XFree86 driver: the PFIFO, the PGRAPH, and the objects and the
   hash table in the instance memory. It adds a 3D surface object and
   a DMA object of video memory to the DX5 triangle object.
3. For each triangle, the driver writes the changed state methods and
   the three vertices to the FIFO of channel 0, then a DrawPrimitive
   method. A vertex has X, Y, Z, 1/W, the color, the fog factor (in the
   alpha of the specular color), and U and V. The card does the set-up.
   Lines and points are two triangles.
4. `grBufferClear` draws a quad over the clip window with the Z compare
   "always". When the color writes are off, the CPU fills the Z buffer.
5. `grBufferSwap` shows the back buffer with the VBE display start
   (page flip). Then the other buffer becomes the back buffer.

The textures are swizzled: `grTexDownloadMipMap` writes the texels in
the order of the card. An untextured triangle uses a white texel of the
driver.

The card does Gouraud shading, the texture (`GL_MODULATE`, `GL_DECAL`
and `GL_REPLACE`), the bilinear filter, the clamp of the texture, the
Z buffer, the fog, the dither, the blend, the alpha test and the
scissor box. The driver sets these limits, and softgl does these steps
in software:

- The color writes cannot be stopped (`SGL_GLIDE_LIMIT_COLOR_MASK`).
- One alpha source (`SGL_GLIDE_LIMIT_ONE_ALPHA`).
- **No mipmaps.** The card uses the largest level of a texture.
- One texture unit.
- The texture formats are RGB 565 and ARGB 4444.

## The GeForce driver for DOS

`backends/glide/glide_nv10.c` has the same Glide 2 functions for the
Celsius 3D engine of the NVIDIA GeForce 256 (NV10, PCI ID 10DEh:0100h
to 0103h), the GeForce2 MX (NV11, 0110h to 0113h) and the GeForce2 GTS
family (NV15, 0150h to 0153h), and the GeForce4 MX (NV17, 0170h to
017Ch, and NV18, 0181h to 018Dh). The register facts come from the open
source NVIDIA drivers: the XFree86 4.3 `riva` driver (the fixed state
of the NV10), the Mesa `nouveau` classic driver (`nv10_*.c`, the
Celsius methods and the register combiners) and envytools. 86Box does
not emulate the cards. **The driver is not tested.** The nForce
graphics (NV1A and NV1F) use system memory, and the driver does not
find them. The GeForce3, the GeForce4 Ti and the GeForce FX have their
own driver (see below).

The driver does these steps:

1. `grGlideInit` finds the card, enables its memory space and maps the
   registers (region 0, 16 MB). The Celsius class is 56h on the NV10
   and 96h on the NV11 and the NV15. On the NV17 and the NV18, it is
   99h: the driver also sets the methods 1ACh, D84h and the enable of
   the color mask, as the Mesa driver does. It does not use the
   hierarchical Z buffer of these chips.
2. `grSstWinOpen` sets a VBE mode of 16-bit color (5:6:5) with the
   linear frame buffer. Video memory holds two color buffers, a 16-bit
   Z buffer, the textures of TMU 0 and the textures of TMU 1. The top
   1 MB is for the instance memory. The driver loads the fixed state of
   the XFree86 driver for the NV10, then adds the Celsius object and a
   DMA object of video memory. It binds the Celsius object to
   subchannel 7 and sets it as the Mesa driver does.
3. The matrices of the Celsius object are the identity. The vertices
   are in screen coordinates: the driver sends (x w, y w, z w, w), and
   the card divides by w.
4. For each triangle, the driver writes the changed state methods,
   then the three vertices between two VERTEX_BEGIN_END methods. A
   vertex has the color, the texture coordinates of the two units, the
   fog coordinate and the position. Lines and points are two
   triangles.
5. `grBufferClear` draws a quad over the clip window with the Z compare
   "always". The color mask of the card keeps the color when the color
   writes are off.
6. `grBufferSwap` shows the back buffer with the VBE display start
   (page flip), and points the Celsius object to the other buffer.

The register combiners do the Glide combines. Combiner 0 makes the
texture of TMU 0, of TMU 1 or the product of the two textures. Combiner
1 does `GL_MODULATE`, `GL_DECAL` or `GL_REPLACE` with the vertex color.
The final combiner adds the fog. The textures are swizzled, and the
mipmap levels follow each other in video memory.

The card does Gouraud shading, two texture units, mipmaps (the nearest
level), the bilinear filter, the clamp of the texture, the Z buffer,
the fog, the dither, the color mask, the blend, the alpha test and the
scissor box. The driver sets no limits, but:

- The mipmap filter is "nearest level": there is no blend between
  levels.
- The texture formats are RGB 565 and ARGB 4444.

These parts are not certain, and need a test on a real card:

- The fixed state of the XFree86 driver with the Celsius object, in
  the PIO mode of the FIFO.
- The meaning of the coefficients of the linear fog.
- The NOP methods before a change of the render target (the Mesa
  driver uses them on the NV11).

## The GeForce3, GeForce4 Ti and GeForce FX driver for DOS

`backends/glide/glide_nv20.c` has the same Glide 2 functions for the
Kelvin 3D engine of these NVIDIA cards:

- The GeForce3 family (NV20, PCI ID 10DEh:0200h to 0203h): the
  GeForce3, the GeForce3 Ti 200, the GeForce3 Ti 500 and the Quadro
  DCC.
- The GeForce4 Ti family (NV25, 0250h, 0251h, 0253h, 0258h, 0259h and
  025Bh): the GeForce4 Ti 4200, 4400 and 4600, and the Quadro4 700, 750
  and 900 XGL.
- The GeForce4 Ti family with AGP 8X (NV28, 0280h, 0281h, 0282h, 0286h,
  0288h, 0289h and 028Ch): the GeForce4 Ti 4800, 4800 SE and 4200 8X,
  the GeForce4 Ti 4200 Go, the Quadro4 780 and 980 XGL and the Quadro4
  700 GoGL.
- The GeForce FX family (NV30, 0300h to 0302h, 0308h and 0309h; NV31,
  0311h to 031Ch; NV34, 0320h to 032Fh; NV35 and NV38, 0330h to 0334h,
  0338h and 033Fh; NV36, 0341h to 034Eh): the GeForce FX 5200 to 5950
  and the Quadro FX cards of these chips. The PCI Express cards with a
  bridge chip (00F1h and the other 00Fxh IDs) are not in the list.

 The register facts come from the open source NVIDIA
drivers: the Linux `rivafb` driver and the XFree86 `nv` driver (the
PFIFO), the Linux `nouveau` driver (the PGRAPH and its context) and the
Mesa `nouveau` classic driver (`nv20_*.c`, the Kelvin methods). 86Box
does not emulate the cards. **The driver is not tested.** The Xbox
graphics (NV2A) is not a PCI card, and the driver does not find it.

The driver is the GeForce driver with these differences:

1. The PGRAPH of the NV20 keeps the state of each channel in a context
   in instance memory. The driver makes the context of channel 0 with
   the default values of the `nouveau` driver, and writes the context
   table. It sets the PGRAPH as the `nouveau` driver does, with the
   automatic context switch. Then it marks the context as not loaded:
   the first method of channel 0 loads the context.
2. The driver adds a Kelvin object (class 97h on the NV20, 597h on the
   NV25, the NV28 and the GeForce FX) and a DMA object of video memory, binds the
   Kelvin object to subchannel 7, and sets it as the Mesa driver does.
3. The NV25 and the NV28 have another PGRAPH context and other PGRAPH
   values. They also need a hierarchical Z buffer. It is after the Z
   buffer: the width aligned to 128 pixels, times the height aligned
   to 2 rows, one byte for each.
6. The 3D engine of the GeForce FX also has the Kelvin class of the
   NV25 (597h): the `nouveau` driver lists it for the PGRAPH of the
   NV30, the NV34 and the NV35. Thus the driver uses the same methods
   on the GeForce FX, without the fragment programs of the card. Each
   GeForce FX family (NV30 and NV31, NV34, NV35 to NV38) has its own
   PGRAPH context. The driver sets the PGRAPH as `nv30_gr_init` of the
   `nouveau` driver does, with the RDI values of the NV34. On the NV30,
   the NV31 and the NV35, it also sets the memory timings as
   `nv30_fb_init` does.
4. The vertices are in screen coordinates: the projection matrix is the
   identity, and the viewport translation is 0. The driver sends (x w,
   y w, z w, w) and the texture coordinates (s, t, 0, 1).
5. The texture state of a unit has its own wrap method, and the texture
   shader of the card must enable each unit that has a texture.

The card does the same steps as the GeForce. The driver sets no limits.
The texture formats are RGB 565 and ARGB 4444, and the mipmap filter is
"nearest level".

These parts are not certain, and need a test on a real card:

- The PGRAPH context of the `nouveau` driver, and its load by the
  automatic context switch in the PIO mode of the FIFO.
- The interrupts of the PGRAPH. The driver does not handle them.
- The size and the use of the hierarchical Z buffer of the NV25, the
  NV28 and the GeForce FX.
- The Kelvin class on the GeForce FX. No open source driver draws with
  it on these cards.
- The meaning of the coefficients of the linear fog.
- The position of the pixel centers.

## The RIVA 128 driver for DOS

`backends/glide/glide_nv3.c` has the same Glide 2 functions for the
3D engine of the NVIDIA RIVA 128 and RIVA 128ZX (NV3, PCI ID
12D2h:0018h and 0019h). The register facts come from the XFree86 4.3
`riva` driver, the Linux `rivafb` driver and envytools (the NV3 3D
objects and the PGRAPH model of `hwtest`). 86Box does not emulate the
cards. **The driver is not tested.**

The driver does these steps:

1. `grGlideInit` finds the card, enables its memory space and maps the
   registers (region 0, 16 MB) and the instance memory (12 MB into
   region 1).
2. `grSstWinOpen` sets a VBE mode of 15-bit color (5:5:5), the only
   16-bit format of the 3D engine. Video memory holds two color
   buffers, a 16-bit Z buffer, a white texel and then the textures. The
   surfaces must be in the first 4 MB. The driver loads the fixed state
   of the XFree86 driver for the NV3: the PFIFO, the PGRAPH, the
   objects and the DMA object of video memory. It binds the objects to
   the subchannels, and sets the surface objects and the clip object.
3. For each triangle, the driver writes the changed state methods of
   the D3D object, then three TLVERTEX entries. A TLVERTEX has the fog
   factor and the vertex indices, the color, X, Y, Z, 1/W, U and V. The
   indices of the third vertex draw the triangle. Lines and points are
   two triangles.
4. `grBufferClear` draws a quad over the clip window with the Z compare
   "always".
5. `grBufferSwap` shows the back buffer with the VBE display start
   (page flip), and gives the other buffer to the color surface object.

A lock of a color buffer changes the pixels from RGB 555 to RGB 565,
and back in `grLfbUnlock`. An untextured triangle uses the white texel.

The card does Gouraud shading, the texture (`GL_MODULATE` and
`GL_REPLACE`), the bilinear filter, the clamp of the texture, the Z
buffer, the fog, the color mask, the blend (source alpha, 1 - source
alpha), the alpha test and the clip window. The driver sets these
limits, and softgl does these steps in software:

- Only square textures (`SGL_GLIDE_LIMIT_SQUARE`).
- Only the blend (source alpha, 1 - source alpha)
  (`SGL_GLIDE_LIMIT_BLEND`).
- One alpha source (`SGL_GLIDE_LIMIT_ONE_ALPHA`).
- No `GL_DECAL` of an RGBA texture (`SGL_GLIDE_LIMIT_DECAL`).
- **No mipmaps.** The card uses the largest level of a texture.
- One texture unit.

These parts are not certain, and need a test on a real card:

- The texel order of the textures. No document gives it. The driver
  writes the swizzled order of the later NVIDIA cards.
- The source color mode that makes the alpha 1 when there is no
  blend.
- The range of Z (the driver sends Z from 0 to 1).

## How to select a driver for DOS

A DOS program calls `sgl_glide_dos(&api, name)`. The name is
`"voodoo"`, `"powervr"`, `"virge"`, `"matrox"`, `"ati"`, `"rage128"`,
`"radeon"`, `"sis"`, `"permedia2"`, `"savage"`, `"i810"`, `"unichrome"`, `"tnt"`, `"geforce3"`,
`"geforce"`, `"riva128"` or `NULL`. The name `"geforce3"` also selects
a GeForce4 Ti card. With `NULL`, the function selects the first card
that it finds. `glidecube.exe` and
`glidetest.exe` take the name as an argument:

```sh
glidecube 0 matrox
```

## Tests

- `tests/glide.c` runs in `make check`. It gives the back end a fake
  Glide table and examines the calls: the vertices, the copies of the
  buffers, the textures, the two units, the fog table and the other
  state. The output is `PASS softgl glide`.
- `tests/nv20.c`, `tests/nv10.c` and `tests/nv3.c` run in `make check`.
  No emulator has the GeForce3, the GeForce4 Ti, the GeForce or the
  RIVA 128. Thus these tests compile the drivers on
  the host with a fake card (`tests/fake/nv.h`). The fake gives the
  DOS functions (PCI, DPMI and VBE) and records each write of the
  driver. The tests examine the objects, the methods of a triangle, the
  combiners, the texture state, the texel order, the clip, the swap and
  the LFB copies. The output is `nv20: ok`, `nv10: ok` and `nv3: ok`. The tests
  do not show that the card draws correctly.
- `tests/radeon.c` runs in `make check`. It compiles the Radeon driver
  on the host with the same fake card, for an R100 and an R200 chip.
  It examines the state of `grSstWinOpen`, the vertices of a triangle,
  the combiners, the texture registers and the layout of the levels,
  the fills, the fog and the swap. The output is `radeon: ok`.
- `tests/savage3d.c` runs in `make check`. It compiles the Savage driver
  with a fake Savage3D, Savage/MX and Savage/IX card
  (`tests/fake/nv.h`), and examines the registers and the BCI commands:
  the detection, the COB, the tiled surfaces, the 3D state of a
  triangle, the texture registers and the texture blends.
- `tests/i810.c` runs in `make check`. It compiles the i810 driver
  with a fake i810, and with a fake card of the i830 family
  (`tests/fake/nv.h`). The fake gives XMS blocks in
  system memory, and the head of its ring follows the tail. The test
  examines the detection, the GTT, the ring, the 3D state, the
  vertices of a triangle, the texture state, the blits of the clear and
  of the swap, and the failure without XMS memory. For the i830
  family, it also examines the GTT entries that come back, the two
  maps, the blend stages and the LOD fields. The output is
  `i810: ok`.
- `tests/sis.c` runs in `make check`. It compiles the SiS driver with a
  fake SiS 6306, a fake SiS 6326 and a fake SiS 300
  (`tests/fake/nv.h`). It examines the detection and the fills of the
  two 2D engines, and the engine setup, the triangles, the two texture
  units and the Z locks of the SiS 300 family. The output is
  `sis: ok`.
- `tests/via.c` runs in `make check`. It compiles the UniChrome driver
  with a fake UniChrome (`tests/fake/nv.h`). It examines the detection,
  the reset of the engine, the fills, the state and vertex commands,
  the two texture units, the cache of the state and the Z locks. The
  output is `via: ok`.
- `tests/vsa100.c` runs in `make check`. It compiles the Voodoo driver
  on the host with the same fake card and a VSA-100 ID. It examines the
  registers that `grSstWinOpen` writes. The output is `vsa100: ok`.
- `tools/test-glide-wine.sh OUT` builds `glidecube.exe` and a fake
  `glide2x.dll` (`tests/wine/fake_glide2x.c`) for Windows 95, and runs
  the example in Wine for 30 frames. It examines the number of opened
  screens, the swaps and the bad vertices. CI runs it.
- `tests/dos/glidetest.c` is a test of the DOS drivers. It
  draws a clear, a flat quad, a smooth triangle, the Z buffer (in two
  frames), a
  texture, a blend and the alpha test through the back end, and reads the pixels of
  the card back through the linear frame buffer. The output is
  `PASS softgl glide on the voodoo card` (or `powervr`, `virge`,
  `matrox`, `ati`, `rage128`, `radeon`, `sis`, `permedia2`, `savage`,
  `i810`, `unichrome`, `tnt`, `geforce3`, `geforce` or `riva128`).
  `tools/test-glide-dosbox.sh build-dos32/tests/dos/glidetest.exe` runs
  it in DOSBox-X, which emulates a Voodoo Graphics card
  (`[voodoo] voodoo_card=software`). CI runs it.
- `tools/setup-86box.sh DIR` builds the 86Box emulator from a fixed
  commit, and gets its ROM files and a FreeDOS disk image.
  `tools/test-glide-86box.py` runs a DOS program in 86Box on a Pentium
  computer with FreeDOS, and examines the output. CI runs `glidetest`
  on the ViRGE/DX, the ViRGE, the Mystique, the Millennium II, the
  G100, the 3D Rage Pro (`mach64_ragepro_pci`), the 3D Rage II+
  (`mach64_rage2p`), the Xpert 128 (`ati_xpert128_pci`), the SiS 530 graphics of the
  GA-5SMM board (`--machine 5smm --card internal`), the PowerVR PCX2 with a Mystique (`--powervr
  --card mystique`), the Voodoo Graphics, the Voodoo Banshee
  (`voodoo_banshee_pci`) and the Voodoo3 2000 (`voodoo3_2k_pci`). The G100 is an AGP card:
  use the ASUS P5A board (`--machine p5a`):

  ```sh
  sh tools/setup-86box.sh ~/86box
  python3 tools/test-glide-86box.py --card virge375_pci ~/86box \
    build-dos32/tests/dos/glidetest.exe virge
  python3 tools/test-glide-86box.py --machine p5a --card productiva_g100 \
    ~/86box build-dos32/tests/dos/glidetest.exe matrox
  python3 tools/test-glide-86box.py --voodoo ~/86box \
    build-dos32/tests/dos/glidetest.exe voodoo
  ```

## Limits

- **No hardware tests.** The tests use a fake Glide or the emulated
  cards of DOSBox-X and 86Box. A test on a real Voodoo card is necessary.
- **One context for each back end.** The color buffer must be the size
  of the screen or smaller (a window).
- **No alpha in the frame.** The Voodoo frame buffer has no alpha
  channel. Blend factors with the destination alpha go to softgl.
- **Glide 2 only.** Glide 3 has different calls.
