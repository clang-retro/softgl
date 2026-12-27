# Software OpenGL (the generic implementation)

Some systems have no OpenGL of their own. On these systems, the `wgl`
functions of clang-retro MFC use softgl, a software renderer. MFC has
softgl as a submodule in `port/softgl`. Windows has a
renderer of the same type: the "generic implementation" of
`opengl32.dll`, which GDI uses when there is no graphics driver for
OpenGL. softgl copies the design of that
implementation, so that OpenGL programs for Windows NT and Windows 95
operate without changes.

## Where the renderer is used

| System | OpenGL under the `wgl` functions |
| --- | --- |
| Linux | The generic implementation (`port/softgl`). |
| Classic Mac OS, 68k | The generic implementation (`port/softgl`). |
| Classic Mac OS, PowerPC | Apple OpenGL through AGL (`port/src/opengl_agl.cpp`). |
| Mac OS X and macOS | The OpenGL framework through CGL (`port/src/opengl.cpp`). |

The Apple renderers have the function of the installable client driver
(ICD) of Windows. The generic implementation is used on all other
portable targets.

To remove the generic implementation, compile with
`-DWINPORT_NO_SOFTGL`. Then `ChoosePixelFormat` fails with
`ERROR_NOT_SUPPORTED`, as before.

## What the renderer does

The renderer gives all of OpenGL 3.0, with the imaging subset of
OpenGL 1.2 and GLSL 1.30. It exports the OpenGL 1.1 functions, as
`opengl32.dll` of Windows NT 4.0 exports them:

- `glGetString(GL_VERSION)` gives `3.0.0`. `GL_MAJOR_VERSION` is 3 and
  `GL_MINOR_VERSION` is 0. `GL_CONTEXT_FLAGS` is 0: the context has
  all the functions of OpenGL 3.0 and of the versions before it.
  `glGetString(GL_SHADING_LANGUAGE_VERSION)` gives `1.30` (refer to
  "GLSL 1.30").
  `glGetString(GL_RENDERER)` gives `clang-retro Generic`.
- These extensions are available. `wglGetProcAddress` gives their
  functions:
  - `GL_WIN_swap_hint` (`glAddSwapHintRectWIN`)
  - `GL_EXT_bgra`
  - `GL_EXT_paletted_texture` (`glColorTableEXT` and the related
    functions)
  - `GL_EXT_vertex_array` (`glVertexPointerEXT` and the related
    functions)
  - `GL_ARB_multitexture` (`glActiveTextureARB`,
    `glClientActiveTextureARB` and `glMultiTexCoord*ARB`)
  - `GL_ARB_transpose_matrix` (`glLoadTransposeMatrix*ARB` and
    `glMultTransposeMatrix*ARB`)
  - `GL_ARB_texture_env_add` and `GL_EXT_texture_env_add`
  - `GL_SGIS_texture_edge_clamp` and `GL_EXT_texture_edge_clamp`
  - `GL_ARB_texture_border_clamp` and `GL_ARB_texture_mirrored_repeat`
  - `GL_SGIS_texture_lod` (the LOD limits and the base and maximum
    levels)
  - `GL_EXT_packed_pixels` (the packed types such as
    `GL_UNSIGNED_SHORT_5_6_5` and `GL_UNSIGNED_INT_8_8_8_8_REV`)
  - `GL_EXT_separate_specular_color`
  - `GL_EXT_rescale_normal`
  - `GL_EXT_draw_range_elements` (`glDrawRangeElementsEXT`)
  - `GL_EXT_texture3D` (`glTexImage3DEXT` and `glTexSubImage3DEXT`)
  - `GL_ARB_texture_cube_map` and `GL_EXT_texture_cube_map`
  - `GL_ARB_texture_env_combine`, `GL_ARB_texture_env_dot3` and
    `GL_ARB_texture_env_crossbar` (also the `EXT` names of the first
    two)
  - `GL_ARB_texture_compression`, `GL_EXT_texture_compression_s3tc`
    and `GL_3DFX_texture_compression_FXT1`
    (`glCompressedTexImage2DARB` and the related functions)
  - `GL_ARB_multisample` (`glSampleCoverageARB`)
  - `GL_EXT_blend_color`, `GL_EXT_blend_minmax`,
    `GL_EXT_blend_subtract`, `GL_EXT_blend_func_separate` and
    `GL_NV_blend_square` (`glBlendColorEXT`, `glBlendEquationEXT` and
    `glBlendFuncSeparateEXT`)
  - `GL_EXT_blend_equation_separate` (`glBlendEquationSeparateEXT`)
  - `GL_ARB_draw_buffers` and `GL_ATI_draw_buffers`
    (`glDrawBuffersARB`). There are 4 color outputs into a
    framebuffer object, and 1 into the window.
  - `GL_EXT_stencil_wrap` and `GL_EXT_texture_lod_bias`
  - `GL_SGIS_generate_mipmap`
  - `GL_ARB_depth_texture` and `GL_ARB_shadow`
  - `GL_ARB_window_pos` (`glWindowPos*ARB`)
  - `GL_EXT_multi_draw_arrays` (`glMultiDrawArraysEXT` and
    `glMultiDrawElementsEXT`)
  - `GL_ARB_point_parameters` and `GL_EXT_point_parameters`
    (`glPointParameterfARB` and the related functions)
  - `GL_EXT_secondary_color` (`glSecondaryColor3*EXT` and
    `glSecondaryColorPointerEXT`)
  - `GL_EXT_fog_coord` (`glFogCoord*EXT` and `glFogCoordPointerEXT`)
  - `GL_ARB_vertex_buffer_object` (`glGenBuffersARB` and the related
    functions)
  - `GL_ARB_occlusion_query` (`glGenQueriesARB` and the related
    functions)
  - `GL_EXT_shadow_funcs`
  - `GL_EXT_abgr` (the `GL_ABGR_EXT` pixel format)
  - `GL_EXT_texture`, `GL_EXT_texture_object`, `GL_EXT_copy_texture`
    and `GL_EXT_subtexture` (`glBindTextureEXT`,
    `glCopyTexSubImage2DEXT`, `glTexSubImage2DEXT` and the related
    functions)
  - `GL_EXT_polygon_offset` (`glPolygonOffsetEXT`)
  - `GL_EXT_compiled_vertex_array` (`glLockArraysEXT` and
    `glUnlockArraysEXT`)
  - `GL_EXT_shared_texture_palette`
  - `GL_SGIS_multitexture` (`glSelectTextureSGIS` and
    `glMTexCoord2fSGIS`)
  - `GL_ARB_imaging`, `GL_SGI_color_table`, `GL_SGI_color_matrix`,
    `GL_EXT_convolution` and `GL_EXT_histogram` (see below)
  - `GL_EXT_stencil_two_side` and `GL_ATI_separate_stencil`
    (`glActiveStencilFaceEXT`, `glStencilOpSeparateATI` and
    `glStencilFuncSeparateATI`), and the functions of OpenGL 2.0 that
    do the same work (`glStencilFuncSeparate`, `glStencilOpSeparate`
    and `glStencilMaskSeparate`). A back face uses the back state of
    `GL_EXT_stencil_two_side` while `GL_STENCIL_TEST_TWO_SIDE_EXT` is
    on, else the back state of OpenGL 2.0. `glStencilFunc`,
    `glStencilOp` and `glStencilMask` set the front and the back state,
    or only the back state of `GL_EXT_stencil_two_side` when
    `glActiveStencilFaceEXT(GL_BACK)` selects it.
  - `GL_ARB_point_sprite` and `GL_NV_point_sprite`
    (`glPointParameteriNV` and `glPointParameterivNV`, see below)
  - `GL_ARB_vertex_program` and `GL_ARB_fragment_program`
    (`glProgramStringARB`, `glVertexAttrib*ARB` and the related
    functions, see "ARB programs" below)
  - `GL_EXT_framebuffer_object`, `GL_EXT_framebuffer_blit`,
    `GL_EXT_framebuffer_multisample` and `GL_ARB_pixel_buffer_object`
    (see "Framebuffer objects" and "Pixel buffer objects" below)
  - `GL_NV_register_combiners`, `GL_NV_register_combiners2`,
    `GL_NV_vertex_program`, `GL_NV_vertex_program1_1` and
    `GL_ATI_fragment_shader` (see "Vendor shader extensions" below)
  - `GL_EXT_texture_filter_anisotropic`
  - `GL_ARB_texture_non_power_of_two`: the width, the height and the
    depth of a texture image can be any size from 1 to the maximum.
    All the wrap modes and the mipmaps operate with these sizes.
    `GL_REPEAT` and `GL_MIRRORED_REPEAT` are slower with these sizes.
    The hardware back ends do not use these textures.
  - `GL_ARB_texture_rectangle`, `GL_EXT_texture_rectangle` and
    `GL_NV_texture_rectangle`: the target `GL_TEXTURE_RECTANGLE_ARB`.
    The texture coordinates are in texels. A rectangle texture has one
    level and no border. The wrap modes are `GL_CLAMP`,
    `GL_CLAMP_TO_EDGE` and `GL_CLAMP_TO_BORDER`. A unit uses its cube
    map, then its 3D texture, then its rectangle texture, then its 2D
    texture, then its 1D texture. The hardware back ends do not use
    these textures.
  - `GL_SGIS_texture_border_clamp`, `GL_IBM_texture_mirrored_repeat`,
    `GL_NV_texgen_reflection` and `GL_EXT_clip_volume_hint`
- `wglGetProcAddress` also gives the functions of these extensions by
  their OpenGL 1.2 to 1.5 names, without the `ARB` or `EXT`
  suffix (for example `glActiveTexture`, `glDrawRangeElements`,
  `glTexImage3D`, `glCompressedTexImage2D`, `glBlendFuncSeparate` and
  `glWindowPos2i`, `glBindBuffer` and `glBeginQuery`). The OpenGL 2.0
  names are also there: `glBlendEquationSeparate`, `glDrawBuffers`, the
  separate stencil functions, `glPointParameteri` and the generic
  vertex attribute functions (`glVertexAttrib4f`,
  `glVertexAttribPointer`, `glEnableVertexAttribArray` and the related
  functions).
- Vertices: immediate mode, vertex arrays, buffer objects (OpenGL
  1.5), display lists, evaluators (`glMap1`, `glMap2`, `glEvalMesh`)
  and rectangles.
- Transformation: the modelview and projection matrix stacks, one
  texture matrix stack for each texture unit, the viewport, the depth
  range and six user clip planes.
- Lighting: eight lights, two-sided lighting, local viewer, spot
  lights, attenuation and `glColorMaterial`.
- Texture coordinate generation: object linear, eye linear, sphere
  map, normal map and reflection map, for each texture unit.
- Rasterization: points, lines (width and stipple), polygons (fill,
  line and point modes, polygon stipple, culling, polygon offset), flat
  and smooth shading.
- Textures: 1D, 2D, 3D and cube maps, depth textures, mipmaps (also
  generated: `GL_GENERATE_MIPMAP`), nearest and linear filters, the
  wrap modes (repeat, clamp, clamp to edge, clamp to border and
  mirrored repeat), the LOD limits and the LOD bias (of the texture
  and of the unit), the base and maximum levels, texture
  objects, the texture environments (`GL_MODULATE`, `GL_DECAL`,
  `GL_BLEND`, `GL_REPLACE`, `GL_ADD` and `GL_COMBINE`) and perspective
  correction.
- `GL_COMBINE`: the functions `GL_REPLACE`, `GL_MODULATE`, `GL_ADD`,
  `GL_ADD_SIGNED`, `GL_INTERPOLATE`, `GL_SUBTRACT`, `GL_DOT3_RGB` and
  `GL_DOT3_RGBA`, the scales, and the sources of OpenGL 1.4
  (`GL_TEXTUREn` gives the texel of an other unit).
- Compressed textures: the four S3TC formats (DXT1, DXT3 and DXT5)
  and the two FXT1 formats of 3dfx (`GL_COMPRESSED_RGB_FXT1_3DFX` and
  `GL_COMPRESSED_RGBA_FXT1_3DFX`). The renderer decodes the blocks
  when it gets the image. It keeps the blocks for
  `glGetCompressedTexImage`. The generic formats (for example
  `GL_COMPRESSED_RGB`) are kept without compression. The pixel
  transfer does not apply to a compressed image.
- An S3TC block is 4 x 4 texels. An FXT1 block is 128 bits for 8 x 4
  texels. It has four modes: `CC_HI` (7 colors and transparent black),
  `CC_CHROMA` (4 colors), `CC_MIXED` (2 colors for each 4 x 4 half)
  and `CC_ALPHA` (3 colors with alpha). Refer to `fxt1_texel` in
  `src/texture.c`. With `glCompressedTexSubImage2D`, x and the width
  must be on the edges of the blocks: multiples of 8 for FXT1.
- Multisample (OpenGL 1.3): `GL_MULTISAMPLE`, `glSampleCoverage`,
  alpha to coverage and alpha to one. A context gets 4 samples for
  each pixel with `sgl_set_samples`. Refer to "Multisample" below.
  Without samples, `GL_SAMPLE_BUFFERS` is 0 and the state has no
  effect.
- Separate specular color (`GL_LIGHT_MODEL_COLOR_CONTROL`): the
  renderer adds the specular color after the texture.
- Secondary color (OpenGL 1.4): without lighting, `GL_COLOR_SUM` adds
  the current secondary color (`glSecondaryColor3f` or the secondary
  color array) after the texture.
- Fog coordinate (OpenGL 1.4): with `GL_FOG_COORDINATE_SOURCE` set to
  `GL_FOG_COORDINATE`, the fog uses the current fog coordinate
  (`glFogCoordf` or the fog coordinate array) in place of the eye
  distance.
- Points: the size, and the point parameters of OpenGL 1.4 (the
  distance attenuation and the minimum and maximum size). The fade
  threshold applies to multisample rasterization only, thus it has no
  effect.
- `glWindowPos` (OpenGL 1.4) sets the raster position in window
  coordinates. `glMultiDrawArrays` and `glMultiDrawElements` draw
  some ranges of the arrays in one call.
- Normals: `GL_NORMALIZE` and `GL_RESCALE_NORMAL`.
- Multitexture: 8 texture units (see below). Each unit has its own
  enables, binding, environment, coordinate generation, texture
  matrix, current coordinates and coordinate array.
- Per-fragment operations: fog, scissor, alpha test, stencil (with
  `GL_INCR_WRAP` and `GL_DECR_WRAP`), depth test, blending, the
  logical operation (`glLogicOp`) and color mask.
- Blending of OpenGL 1.4: separate factors for RGB and for alpha
  (`glBlendFuncSeparate`), the constant color (`glBlendColor`), the
  equations `GL_FUNC_ADD`, `GL_FUNC_SUBTRACT`,
  `GL_FUNC_REVERSE_SUBTRACT`, `GL_MIN` and `GL_MAX`
  (`glBlendEquation`), `GL_SRC_COLOR` as a source factor and
  `GL_DST_COLOR` as a destination factor.
- Pixels: the packed pixel types of OpenGL 1.2, with `GL_BGR` and
  `GL_BGRA`. `glDrawPixels`, `glReadPixels`, `glCopyPixels`, `glBitmap`,
  the pixel store and zoom. Color, color index, stencil and depth
  images. The pixel transfer: scale and bias, index shift and offset,
  and the pixel maps (`GL_MAP_COLOR`, `GL_MAP_STENCIL`, and the
  `I_TO_R`, `I_TO_G`, `I_TO_B` and `I_TO_A` maps for color index
  images in RGBA mode).
- The accumulation buffer, `glPushAttrib` and `glPushClientAttrib`.
- Selection (`GL_SELECT`): the name stack and the hit records.
- Feedback (`GL_FEEDBACK`): the five vertex types, `glPassThrough`,
  and the tokens of points, lines, polygons, bitmaps and pixel
  rectangles.
- Color index mode (see below).

### The imaging subset

The imaging subset of OpenGL 1.2 (`GL_ARB_imaging`) adds stages to the
pixel transfer: three color tables, the 1D, 2D and separable
convolution filters, the color matrix (`glMatrixMode(GL_COLOR)`), the
histogram and the minmax. Refer to `src/imaging.c`.

- The stages operate on floats. `glDrawPixels`, `glCopyPixels`,
  `glReadPixels`, the texture image functions and `glCopyTexImage` use
  them. `glReadPixels` and `glCopyTexImage` also use the scale, the
  bias and the color maps of the pixel transfer. The pixel transfer
  applies one time to a copy. It does not apply to a compressed image.
- A filter is not larger than 7 x 7. A table and a histogram have not
  more than 256 entries.
- The 1D filter applies to the 1D texture images only. The 2D filters
  apply to the 2D texture images, to the cube map faces and to
  `glCopyTexSubImage3D`. They do not apply to `glTexImage3D` and
  `glTexSubImage3D`.
- With `GL_REDUCE`, a texture image becomes smaller: a filter of
  fw x fh makes an image of w x h into a texture of
  (w - fw + 1) x (h - fh + 1). The size rules of the texture apply to
  the smaller size. `glTexSubImage` and `glCopyTexSubImage` change a
  rectangle of the smaller size.
- `glColorTable` also sets the palette of a texture
  (`GL_EXT_paletted_texture`) when the target is a texture target.
- The state is made at the first use: a program that does not use the
  imaging subset does not use its memory (approximately 20 KB).

### Texture borders

A 1D or 2D texture image can have a border of one texel (`border` = 1).
softgl keeps the border texels of an RGBA image. Refer to
`src/texture.c` and `src/raster.c`.

- With `GL_CLAMP` and the linear filter, the edge pixels mix the edge
  texels with the border texels. The coordinate is clamped to [0, 1].
- With `GL_CLAMP` and the nearest filter, softgl uses the edge texel.
- A level with no border texels uses the border color
  (`GL_TEXTURE_BORDER_COLOR`) for `GL_CLAMP`.
- `glTexSubImage1D` and `glTexSubImage2D` can change the border
  texels: the offsets start at -1.
- These levels use the border color for `GL_CLAMP`: a 3D texture, a
  color index texture and a depth texture. A cube map uses
  `GL_CLAMP_TO_EDGE`.
- The Glide and Warp3D back ends do not use the border texels. They
  use the edge texels.

### Anisotropic filter

`GL_EXT_texture_filter_anisotropic` adds the texture parameter
`GL_TEXTURE_MAX_ANISOTROPY_EXT`. The default value is 1: then softgl
does not use the anisotropic filter. The maximum value
(`GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT`) is 16. Refer to `src/raster.c`.

- softgl calculates the footprint of a pixel in the texture one time
  for each triangle.
- When the footprint is long, the level of the mipmap is for the short
  axis. The filter takes n samples along the long axis and gives the
  mean. n is the ratio of the two axes, and it is not more than the
  value of the texture.
- The filter applies to 1D and 2D textures in triangles. It does not
  apply to 3D textures, cube maps, depth textures, points and lines.
- The hardware back ends do not use the filter.

### Point sprites

`GL_ARB_point_sprite` and `GL_NV_point_sprite` change a point into a
square with texture coordinates that go across it. Refer to
`sgl_raster_point` in `src/raster.c`.

- `glEnable(GL_POINT_SPRITE_ARB)` sets the sprite mode.
- `glTexEnvi(GL_POINT_SPRITE_ARB, GL_COORD_REPLACE_ARB, GL_TRUE)` sets
  the replacement for the active texture unit. Only the units with
  this value get the sprite coordinates.
- For each pixel, s goes from 0 at the left edge to 1 at the right
  edge. t goes from 0 at the top edge to 1 at the bottom edge. The
  formula uses the size of the point before softgl rounds it.
- `glPointParameteri(GL_POINT_SPRITE_COORD_ORIGIN, GL_LOWER_LEFT)`
  (OpenGL 2.0) makes t go from 0 at the bottom edge to 1 at the top
  edge. The default value is `GL_UPPER_LEFT`.
- q is 1. r is 0, or as `GL_POINT_SPRITE_R_MODE_NV` gives: `GL_ZERO`
  (the default), `GL_S` (r is s) or `GL_R` (r does not change).
- `GL_POINT_BIT` saves the enable, the replacement of each unit, the
  origin and the r mode.
- A sprite uses level 0 of the texture.
- When a unit replaces its coordinates, the hardware back ends do not
  draw the point. softgl draws it.

### ARB programs

`GL_ARB_vertex_program` and `GL_ARB_fragment_program` replace parts of
the fixed-function pipeline with programs in an assembly language.
Refer to `src/program.c` (the objects, the parser and the
interpreter), `program_vertex` in `src/vertex.c` and the fragment
program part of `src/raster.c`.

How the programs operate:

- `glProgramStringARB` reads the text of the program into a list of
  instructions. If the text has an error, the call gives
  `GL_INVALID_OPERATION`. `GL_PROGRAM_ERROR_POSITION_ARB` gives the
  byte of the error and `glGetString(GL_PROGRAM_ERROR_STRING_ARB)`
  gives the line and the cause. The program object keeps its last
  valid program.
- `glBegin` reads the values of all the parameters of the programs
  one time: the constants, `program.env`, `program.local` and the
  OpenGL state (`state.*`). If a program target is on and its program
  is not valid, `glBegin` and `glRasterPos` give
  `GL_INVALID_OPERATION`.
- An interpreter runs the instructions in floating point.

The vertex program:

- The program runs for each vertex. It replaces the transformation,
  the lighting, the texture coordinate generation and the texture
  matrices.
- Generic attribute 0 is the position. Attributes 2, 3, 4, 5 and 8 to
  15 are the normal, the colors, the fog coordinate and the texture
  coordinates. The other attributes have their own values. There are
  16 attributes.
- `glMatrixMode(GL_MATRIX0_ARB)` to `GL_MATRIX7_ARB` select the
  program matrices. Each matrix has a stack of 4.
- The clip planes of the user operate only with
  `OPTION ARB_position_invariant`. A GLSL vertex shader that writes
  `gl_ClipVertex` or `gl_ClipDistance` also turns them on.
- `GL_VERTEX_PROGRAM_TWO_SIDE_ARB` selects the back colors for the
  back faces. `GL_VERTEX_PROGRAM_POINT_SIZE_ARB` sets the size of a
  point from `result.pointsize`. Without it, the size is the size of
  `glPointSize`, without the attenuation.
- The fixed fog uses `result.fogcoord` as the distance.

The fragment program:

- The program runs for each fragment of a triangle, a line or a point.
  It replaces the texture environment, the color sum and the fog.
- The program also runs for each fragment of `glDrawPixels`,
  `glCopyPixels` and `glBitmap`. `fragment.color` is the color of the
  pixel (or the raster color for a bitmap and a depth image). The
  texture coordinates are those of the raster position, and the fog
  coordinate is the distance of the raster position. The secondary
  color is 0. If the program is not valid, these calls give
  `GL_INVALID_OPERATION`. A vertex program does not operate on a pixel
  rectangle.
- The rasterizer of the fragment programs interpolates all the inputs
  in floating point, with perspective correction. It is slower than
  the fixed-function rasterizer.
- `TEX`, `TXB` and `TXP` sample the texture of the unit and the target
  that the instruction names. The texture does not have to be on. A
  unit without a complete texture gives (0, 0, 0, 1). An alpha texture
  gives (0, 0, 0, A).
- The level of detail comes from the change of the texture coordinates
  of the same unit across the primitive. `TXB` adds its bias to the
  level.
- `KIL` removes the fragment. `result.depth` replaces the depth of the
  fragment.
- `OPTION ARB_fog_linear`, `ARB_fog_exp` and `ARB_fog_exp2` apply the
  fog after the program. Without an option, there is no fog.
- The alpha test, the stencil and depth tests, blending, the logical
  operation and the masks occur after the program.
- The hardware back ends do not draw a primitive while a fragment
  program is on. softgl draws it.
- Color index mode has no programs.

### Vendor shader extensions

softgl has the shader extensions of the GeForce and the Radeon 8500.
It changes each of them into the text of an ARB program, and the
parser and the interpreter of the ARB programs (see "ARB programs"
above) do the work. Refer to `src/combiners.c`, `src/nvprog.c` and
`src/atifs.c`.

An ARB fragment program has priority. If no ARB fragment program is
on, an ATI fragment shader that is on and valid is used. If there is
no ATI fragment shader, the register combiners are used when they are
on. Color index mode has none of them.

The register combiners (`GL_NV_register_combiners` and
`GL_NV_register_combiners2`):

- There are 8 general combiner stages and the final combiner. All the
  registers, mappings, component usages, dot products, the mux, the
  scale and the bias operate as the specifications tell.
- Before a primitive, softgl writes a fragment program for the state
  of the combiners. It writes a new program only when that state, the
  enabled texture targets or the fog mode change. The constant colors
  go to the local parameters of the program, thus a change of a
  constant color does not make a new program.
- `GL_TEXTUREi_ARB` is the texture of unit i, sampled with the enabled
  target of the unit. A unit with no enabled texture gives 0.
- The alpha of `GL_FOG` is the fog factor when the fog is on, else 1.
  The final combiner applies the fog. The fixed fog does not.
- `GL_PER_STAGE_CONSTANTS_NV` gives each general stage its own two
  constant colors (`glCombinerStageParameterfvNV`). The final combiner
  always uses the global constant colors.
- The state is in the group `GL_TEXTURE_BIT` of `glPushAttrib`.
- The combiners also operate on `glDrawPixels`, `glCopyPixels` and
  `glBitmap`.

The vertex programs of NVIDIA (`GL_NV_vertex_program` and
`GL_NV_vertex_program1_1`):

- `glLoadProgramNV` reads a program of `!!VP1.0`, `!!VP1.1` or
  `!!VSP1.0` and changes it into an ARB vertex program. A program that
  is not valid gives `GL_INVALID_OPERATION`, and
  `GL_PROGRAM_ERROR_POSITION_NV` gives the byte of the error.
- The program parameters `c[0]` to `c[95]` are the environment
  parameters of `GL_ARB_vertex_program`. The program objects and
  `glBindProgramNV` are those of the ARB programs.
- `glTrackMatrixNV` makes four parameters track the modelview, the
  projection, the texture, the color, the modelview-projection or a
  program matrix (`GL_MATRIX0_NV` to `GL_MATRIX7_NV`, which are the
  matrices `GL_MATRIX0_ARB` to `GL_MATRIX7_ARB`), with the identity,
  the inverse, the transpose or the inverse transpose. softgl writes
  the tracked parameters before each primitive and before each query.
- `glExecuteProgramNV` runs a vertex state program with `v[0]` set to
  its parameters. A parameter that the program writes with an absolute
  address keeps its new value for the instructions after the write.
- The attribute arrays of `glVertexAttribPointerNV` are those of the
  ARB programs. `glEnableClientState(GL_VERTEX_ATTRIB_ARRAYi_NV)`
  enables them. An unsigned byte array is normalized.
- `RCC` of `!!VP1.1` is the same as `RCP`.

The fragment shaders of ATI (`GL_ATI_fragment_shader`):

- There are 6 registers, 8 constants and 2 passes of 8 instruction
  pairs. `glSampleMapATI` and `glPassTexCoordATI` can write a register
  only when a texture unit has the same number (all 6 registers with
  the default 8 units). The color instruction and the alpha instruction of a
  pair read the registers before the pair writes them.
- softgl writes a fragment program for the shader at the first
  primitive after `glEndFragmentShaderATI`, and again when the enabled
  texture targets or the fog mode change.
- The fixed fog is applied after the shader. The shader replaces the
  texture environment and the color sum.
- A shader with an error in its definition is not valid, and the
  fixed functions draw while it is bound.
- The shaders are shared objects. Only `glBindFragmentShaderATI` and
  `glSetFragmentShaderConstantATI` go into a display list.

### GLSL

softgl has GLSL 1.30 (refer to "GLSL 1.30") and the shader and
program objects of OpenGL 2.0 to 3.0.
It also has the same functions with the names of
`GL_ARB_shader_objects`, `GL_ARB_vertex_shader`,
`GL_ARB_fragment_shader` and `GL_ARB_shading_language_100`. It also
compiles GLSL ES 1.00 (`#version 100`). Refer to
[opengl-es.md](opengl-es.md). The files are:

- `src/shader.c`: the shader and program objects, the uniforms and the
  attributes.
- `src/glslpp.c`: the lexer and the preprocessor.
- `src/glslparse.c`: the parser. It finds the types and the errors of
  the language, and computes the constant expressions.
- `src/glslgen.c`: the linker. It changes the shaders of a program
  into the instructions of the interpreter of the ARB programs
  (`src/progir.h`).

How the compiler operates:

- `glCompileShader` makes the syntax tree of the shader. The built-in
  variables, constants and functions come from a short text in GLSL
  that the parser reads before each shader. The info log gives each
  error as `ERROR: 0:line: message`.
- `glLinkProgram` puts all the functions in line, because GLSL has no
  recursion. A function that calls itself is a link error. The
  shaders of one stage share their global variables and functions.
- `if`, the loops, `break`, `continue`, `return`, `&&`, `||` and `?:`
  become jumps. A loop can run at most 65536 jumps for each vertex or
  fragment. Then the shader stops.
- Each variable has temporary registers: one for a scalar or a vector,
  one for each column of a matrix. An array or a structure has the
  registers of its elements or members. An index that is not a
  constant uses the address register. This is also true for a
  component of a vector.
- A uniform is a parameter of the program. `glUniform` writes its
  value, and `glBegin` reads the values. A uniform that the shaders do
  not use is not active and has no location.
- The built-in uniforms (`gl_ModelViewMatrix`, `gl_LightSource` and
  the others) are parameters of the OpenGL state, as in the ARB
  programs.
- The outputs (`gl_Position`, the varyings, `gl_FragColor`) are
  temporary registers. The end of the program copies them to the
  output registers.

The pipeline:

- With a current program, its vertex shader replaces the fixed vertex
  functions and the ARB vertex program. Its fragment shader replaces
  the texture environment, the color sum, the fog and the ARB fragment
  program. A program with no shader of one stage uses the fixed
  functions (or the ARB program) for that stage.
- The vertex shader gives up to 8 varying registers (32 floats). Each
  varying, and each column of a matrix varying, uses one register.
  The rasterizer interpolates the varyings with perspective
  correction.
- An attribute that `glBindAttribLocation` does not bind gets a free
  location: 1, 6, 7, then 8 and more. Location 0 is the position:
  `glVertexAttrib*(0, ...)` gives a vertex. A user attribute that is
  bound to the location of a built-in attribute that the shader uses
  (such as 2 with `gl_Normal`) is a link error.
- `gl_FrontFacing` is true for front faces, lines and points.
  `gl_PointCoord` comes from the point sprite. `gl_FragCoord` is the
  window position of the center of the pixel.
- A sampler is a uniform with the number of a texture unit. The
  texture does not have to be on. A unit without a complete texture
  gives (0, 0, 0, 1). The shadow samplers use the compare mode of the
  depth texture.
- The level of detail of a texture comes from the change of the
  texture coordinates of the same unit across the primitive, as in the
  ARB programs. The bias of `texture2D(s, c, bias)` adds to it.
- A vertex shader can read a texture (`GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS`
  is the number of texture units). A vertex has no neighbors, thus
  `texture2D` reads the base level, and `texture2DLod` reads the level
  that it gets. A fragment shader can also use `texture2DLod` and the
  other `Lod` functions, as in `GL_ARB_shader_texture_lod`. The vertex and fragment shaders use the same units.
- `dFdx` and `dFdy` give the change of a value to the pixel at the
  right and to the pixel above. `fwidth(p)` is
  `abs(dFdx(p)) + abs(dFdy(p))`. When a fragment shader uses them, the
  renderer runs it for three pixels in lock step: the fragment, the
  pixel at its right and the pixel above it, with the inputs of each
  pixel on the plane of the triangle. The fragment selects the
  branches for the three. The two other pixels run only up to the last
  derivative. A point or a line uses the inputs of the fragment, with
  the window position of each pixel: only `gl_FragCoord` changes.
  In a vertex shader, the derivatives are 0.
- `noise1` to `noise4` give gradient noise: 0 at each integer point,
  -1 to 1, smooth, and the same value for each run. Each output
  component has a different hash.
- `glUseProgram` and `glUniform*` go into display lists. The other
  functions of the objects run at once.

GLSL 1.20:

- `#version 110` and `#version 120` are accepted. `__VERSION__` gives
  the version, 110 when there is no `#version`. softgl accepts the
  GLSL 1.20 features in a shader of each version.
- The matrices that are not square: `mat2x3`, `mat2x4`, `mat3x2`,
  `mat3x4`, `mat4x2`, `mat4x3`, and `matCxR` for the square ones.
  `matCxR` has C columns of R rows. The products, the constructors
  (also a matrix from a matrix: the identity fills the rest),
  `matrixCompMult`, `transpose` and `outerProduct` accept all the
  sizes. `glUniformMatrix2x3fv` to `glUniformMatrix4x3fv` set these
  uniforms, and `glGetActiveUniform` gives `GL_FLOAT_MAT2x3` to
  `GL_FLOAT_MAT4x3`.
- Arrays: constructors (`float[3](a, b, c)` and `float[](a, b, c)`),
  the size of a declaration from its initializer (`float a[] = ...`),
  `a.length()`, assignment, `==` and `!=`, and constant arrays.
- Implicit conversions from `int`, `ivec2`, `ivec3` and `ivec4` to
  the float types of the same size: in an operation, an assignment,
  an initializer, a `return`, `?:` and the `in` arguments of a
  function. A function with the exact types comes first.
- A uniform can have a constant initializer. The uniform has this
  value after `glLinkProgram`, until `glUniform*` changes it. An array,
  a structure or a sampler cannot have an initializer.
- `invariant` and `centroid` before `varying`, and
  `invariant name;` for a varying or a built-in output. They change
  nothing: softgl always gives the same result for the same
  computation, and it samples each varying at the center of the pixel.

GLSL 1.30:

- `#version 130` is accepted. The words of GLSL 1.30 (`uint`, `in`,
  `out`, `flat`, `switch` and the others) are names in a shader of
  version 1.10 or 1.20.
- `uint`, `uvec2`, `uvec3` and `uvec4`, and the `u` suffix of a
  literal. The constructors convert between `int`, `uint`, `float` and
  `bool`.
- An `int` and a `uint` have 32 bits, and all their values are exact.
  The operations wrap modulo 2^32. A register of the interpreter holds
  the bits of an integer, and the interpreter copies registers bit by
  bit. Thus an integer keeps its value also when its bits are the bits
  of a float NaN, on all processors. A `bool` is a float value (1 or
  0).
- An `int` or a `uint` vertex input gets the 32 bits of an attribute
  from `glVertexAttribI*` or from an array of `glVertexAttribIPointer`.
  It gets the value of an attribute from `glVertexAttrib*` cut toward 0.
  `glGetVertexAttribIiv` and `glGetVertexAttribIuiv` give the bits back.
  The attributes that are also fixed attributes (0, 2 to 5, and 8 and
  more) hold float values, so their integers are exact only to 2^24.
  `glLinkProgram` puts integer inputs at the other attributes first.
- The integer operators: `%`, `&`, `|`, `^`, `~`, `<<` and `>>`, and
  their compound assignments. The two operands of `&`, `|`, `^` and
  `%` have the same signedness. `>>` of an `int` keeps the sign.
- `switch`, `case` and `default`, with fall through to the next label.
  The expression is an `int` or a `uint`. Two labels cannot have the
  same value. `break` stops the `switch`; `continue` goes to the loop
  that contains the `switch`.
- `in` and `out` in place of `attribute` and `varying`. A vertex
  shader can have integer inputs and outputs. An integer output must
  be `flat`.
- `flat`, `smooth` and `noperspective`. A `flat` varying gets the
  value of the provoking vertex: the last vertex of a primitive.
  A `noperspective` varying is linear in window coordinates.
- The outputs of a fragment shader: `out vec4 name;`.
  `glBindFragDataLocation` gives an output a draw buffer before
  `glLinkProgram`. Each output that has no location gets the first
  draw buffer that is free, in the order of the declarations.
  `glGetFragDataLocation` gives the draw buffer of an output, or -1.
  A program cannot write `gl_FragColor` or `gl_FragData` and an `out`
  variable.
- `gl_VertexID` gives the index of the vertex in the arrays of
  `glDrawArrays` and `glDrawElements`, and 0 for a vertex from
  `glVertex`.
- `gl_ClipDistance[i]` of the vertex shader is the distance of the
  vertex from clip plane i. `glEnable(GL_CLIP_DISTANCEi)` turns the
  plane on. The primitive keeps the parts where the distance is 0 or
  more. `gl_MaxClipDistances` and `GL_MAX_CLIP_DISTANCES` are 6. The
  fragment shader cannot read `gl_ClipDistance`, and transform
  feedback cannot record it.
- `glUniform1ui` to `glUniform4ui`, their `v` forms, and
  `glGetUniformuiv`. `glGetActiveUniform` gives `GL_UNSIGNED_INT` to
  `GL_UNSIGNED_INT_VEC4`. `glUniform*i` on a `uint` uniform gives
  `GL_INVALID_OPERATION`.
- A `precision` statement and the precision qualifiers change
  nothing.
- The new built-in functions: `sinh`, `cosh`, `tanh`, `asinh`, `acosh`,
  `atanh`, `trunc`, `round`, `roundEven`, `modf`, `isnan` and `isinf`.
  `abs`, `sign`, `min`, `max` and `clamp` also take `int`, and `min`,
  `max` and `clamp` also take `uint`. `mix` also takes a `bvec`
  selector. `lessThan`, `equal` and the other vector comparisons also
  take `ivec` and `uvec`.

- The texture functions of GLSL 1.30 for `sampler1D`, `sampler2D`,
  `sampler3D`, `samplerCube`, `sampler1DArray` and `sampler2DArray`
  and their `isampler` and `usampler` forms: `texture`, `textureProj`,
  `textureLod`, `textureProjLod`, `texelFetch` and `textureSize`. Also
  `texture`, `textureProj`, `textureLod` and `textureProjLod` for
  `sampler1DShadow` and `sampler2DShadow`, which give a `float`.
- An `isampler` or a `usampler` gives the 32 bits of each texel of an
  integer texture, so all values are exact.
- `texelFetch` reads the texel at its integer coordinates, with no
  filter. A coordinate outside the level gives the texel of the wrap
  mode.
- The offset forms: `textureOffset`, `textureProjOffset`,
  `textureLodOffset`, `textureProjLodOffset`, `texelFetchOffset`,
  `textureGradOffset` and `textureProjGradOffset`. The offset moves the
  coordinates by a number of texels of the level that the sampler
  reads. The layer of an array has no offset. The offset can be any
  integer expression; the limits are -8 and 7.
- `textureGrad` and `textureProjGrad` (also for `samplerCube`) take the
  derivatives of the coordinates. The level of detail is the base 2
  logarithm of the longest derivative, in texels of the base level.
- `textureLod`, `textureProjLod` and a bias use the size of the level
  that they read.
- `samplerCubeShadow`, `sampler1DArrayShadow` and
  `sampler2DArrayShadow` compare with the last coordinate. A depth
  texture can be a cube map, a 1D or 2D array or a rectangle. Only the
  shaders can read a depth cube map or a depth array.

`glGetString(GL_SHADING_LANGUAGE_VERSION)` gives `1.30`. The fragment
shader cannot read `gl_ClipDistance`. `GL_EXT_gpu_shader4` (the names
of these functions in a GLSL 1.20 shader) is not available.

Limits:

- A shader with derivatives takes approximately 4 times the time of
  the same shader without them, because it runs for three pixels.
  For example, a 256 x 256 frame of `texture2D * gl_Color` takes 6 ms,
  and with `fwidth` added it takes 27 ms.
- A structure cannot have a sampler.
- A function cannot give an array. An array has no size from its
  largest index: a declaration needs a size or an initializer.
- An array of samplers needs a constant index.
- A conversion of a float to an `int` or a `uint` cuts toward 0. A
  value that is not in the range of the type changes to the nearest
  value of the range (for example, `int(3e9)` gives 2147483647).
- An integer division by 0 gives the largest value of the sign of the
  dividend, and `%` by 0 gives 0. A shift count is modulo 32.
- Each shader can use 128 temporary registers and 512 uniform
  registers (2048 uniform components).
- An array uniform has the name of the array, without `[0]`.
  `glGetUniformLocation` accepts the name and `name[i]`.
- Each instruction of the interpreter takes approximately 10 to 15
  nanoseconds on a modern computer. A long shader is slow.

### Antialiasing

`GL_POINT_SMOOTH`, `GL_LINE_SMOOTH` and `GL_POLYGON_SMOOTH` give
antialiased primitives. softgl finds the coverage of each pixel: the
number of its 16 samples (a grid of 4 x 4) that are in the primitive.

- A smooth point is a disc. Its diameter is the point size, not
  rounded. With point sprites on, the point is a square, as
  `GL_ARB_point_sprite` tells.
- A smooth line is a rectangle on the segment. Its width is the line
  width, not rounded. The rectangle does not go past the ends. The line
  stipple counts the pixels along the line.
- A smooth polygon is its triangles. Each pixel that a triangle covers
  in part gets a fragment.

In RGBA mode, the coverage multiplies the alpha of the fragment before
the alpha test. Use blending to see the result: for points and lines,
`glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)`. For polygons, clear
the alpha to 0, use `glBlendFunc(GL_SRC_ALPHA_SATURATE, GL_ONE)` and
draw the polygons from front to back. Then the coverage of the two
triangles at a shared edge adds up.

In color index mode, the coverage replaces the 4 low bits of the index
(15 is full coverage). Use a color ramp of 16 entries for each color.

Fragment programs get the same coverage. A back end does not draw
smooth primitives: softgl draws them.

### Multisample

`sgl_set_samples(ctx, 4)` gives the window of a context 4 samples for
each pixel. Then `GL_SAMPLE_BUFFERS` is 1 and `GL_SAMPLES` is 4.
`sgl_set_samples(ctx, 0)` removes the samples. Each sample has its own
color, depth and stencil value. After each fragment, the pixel of the
color buffer gets the average of its 4 samples. The application reads
and shows the color buffer as usual.

The samples are on a rotated grid. The offsets from the center of the
pixel, in 1/8 pixel, are (-1, -3), (3, -1), (-3, 1) and (1, 3). Thus a
horizontal or a vertical edge crosses 4 different positions.

With `GL_MULTISAMPLE` on (the initial value):

- A triangle covers a sample when the sample is in it. A sample on an
  edge is in the triangle only for a top or a left edge. Thus two
  triangles with an edge in common do not both cover a sample.
- A line is a rectangle of the line width on the segment, and a point
  is a disc of the point size, as for smooth lines and points.
- `GL_POINT_SMOOTH`, `GL_LINE_SMOOTH` and `GL_POLYGON_SMOOTH` have no
  effect.
- The depth and stencil tests occur for each covered sample, with the
  z of the triangle at that sample. The texture and the fragment
  program run once for each pixel.
- `glSampleCoverage(value, invert)` with `GL_SAMPLE_COVERAGE` on keeps
  value x 4 samples (rounded), or the other samples with invert.
- `GL_SAMPLE_ALPHA_TO_COVERAGE` keeps alpha x 4 samples (rounded).
  `GL_SAMPLE_ALPHA_TO_ONE` then sets alpha to 1. The alpha test uses
  the alpha before this change.

With `GL_MULTISAMPLE` off, the primitives are as without samples, and
each fragment goes to all the samples of its pixel.

Obey these rules:

- Only RGBA contexts have samples. `sgl_set_samples` gives 0 for a
  context in color index mode.
- A framebuffer object has its own samples: refer to "Read and draw
  framebuffers, blits and samples". While a framebuffer object is
  bound, `GL_SAMPLE_BUFFERS` and `GL_SAMPLES` are those of its images.
- A context with samples cannot use `sgl_set_depth_buffer`.
- `glClear`, pixel rectangles and `glAccum(GL_RETURN)` change all the
  samples. If the application writes into the color buffer itself,
  the samples do not change. Call `sgl_set_samples(ctx, 0)` and then
  `sgl_set_samples(ctx, 4)` to load the samples from the color buffer.
- The back ends do not draw with samples: softgl draws all the
  primitives.
- The samples use 4 times the memory of the depth and stencil buffers,
  and 4 times that of the color buffer.

Speed: a scene of small textured and lit triangles in a 256 x 256
window takes about 2.3 times the instructions of the same scene
without samples. A context without samples has no measurable change.

### Dithering

The color buffer has 8 bits for each component. Thus dithering has no
effect in the buffer. A screen with fewer levels gets the dither when
softgl shows the frame. With `GL_DITHER` on (the initial value), the
Amiga and Atari back ends use an ordered dither (a 4 x 4 Bayer matrix)
from the 32-bit pixels to the pens or to RGB 565. In color index mode,
there is no dither. See `sgl_c2p_pens_dither` in
`include/softgl_c2p.h`.

### Shared palette and SGIS multitexture

With `GL_SHARED_TEXTURE_PALETTE_EXT` on, all the paletted textures use
the palette of `glColorTableEXT(GL_SHARED_TEXTURE_PALETTE_EXT, ...)`.
The renderer makes the texels of a texture again from its indices when
the palette that it shows changes. It does this in `glBegin`, once for
each change, not for each pixel.

`GL_SGIS_multitexture` is the multitexture of the 3Dfx MiniGL. The
programs for the MiniGL (for example GLQuake and Quake II) give
`0x835E` for unit 0 and `0x835F` for unit 1. The specification gives
`0x83C7` for unit 0. The renderer accepts the two values.
`glSelectTextureSGIS` selects the texture unit, the coordinate set and
the texture matrix.

### Texture units

The number of texture units is `SGL_MAX_TEXTURE_UNITS` (default 8, as
the 8 texture stages of Direct3D 8 and 9, maximum 32). Each unit adds
16 bytes to each vertex. A build for a small machine can set 1:

```sh
make CFLAGS="-O2 -DSGL_MAX_TEXTURE_UNITS=1"
```

The units apply in order: unit 0 uses the primary color, and each
next unit uses the result of the unit before it. The rasterizer does
the work only for the units that have a texture on. Thus a program
that uses one unit is almost as fast with 8 units in the build as
with 2. A test with 20,000 small lit triangles in each frame gave 3%
more instructions with 8 units.

The Glide and Warp3D back ends use the hardware only when units 2 to 7
are off.

### 3D textures

A 3D texture is a stack of 2D images. The size of each side must not
be more than `SGL_MAX_3D_TEXTURE_SIZE`: 256 by default, and 64 on the
68k, MS-DOS and 16-bit x86 builds. The limit uses no memory: only a
texture that a program makes uses memory. A 256 x 256 x 256 texture
uses 64 MB, and a 64 x 64 x 64 texture uses 1 MB. Set a different
value for a machine:

```sh
make CFLAGS="-O2 -DSGL_MAX_3D_TEXTURE_SIZE=16"
```

The nearest filter reads one image. The linear filter reads the two
nearest images and mixes them. Thus a 3D texture with the linear
filter takes approximately two times the time of a 2D texture. The
renderer does the work of the r coordinate only for the primitives
that have a 3D texture on.

### Texture arrays

A 1D array texture (`GL_TEXTURE_1D_ARRAY`) is a stack of 1D images, and
a 2D array texture (`GL_TEXTURE_2D_ARRAY`) is a stack of 2D images.
Each image is a layer. softgl keeps a 1D array as a 2D image with one
row for each layer, and a 2D array as a 3D image. `glTexImage2D` makes
a 1D array, and `glTexImage3D` makes a 2D array. An array has no
border. Each level keeps all the layers: only the width (and the
height of a 2D array) becomes smaller.

- The number of layers must not be more than
  `SGL_MAX_ARRAY_TEXTURE_LAYERS`: 256.
- In GLSL, `sampler1DArray` and `sampler2DArray` read the arrays with
  `texture1DArray`, `texture2DArray` and their `Lod` forms. A shader of
  version 1.10 or 1.20 must enable `GL_EXT_texture_array`.
- The last coordinate selects the layer. softgl rounds it to the
  nearest layer, and clamps it to the first and the last layer. The
  layer coordinate does not change the level of detail.
- The filters operate in one layer. The linear filter does not mix two
  layers.
- `glFramebufferTextureLayer` attaches one layer of an array texture,
  or one image of a 3D texture, to a framebuffer.
- The fixed function has no array target. `glEnable` of an array
  target gives `GL_INVALID_ENUM`.

### Cube maps

A face of a cube map is square, and not larger than
`SGL_MAX_CUBE_MAP_SIZE`: 1024 by default (6 faces use 24 MB), and 256
on the small builds that are named above. For each pixel, the renderer
finds the face from the largest component of (s, t, r) and divides the
other two by it. This is one integer division for each pixel: on the
68000, a cube map is slower than a 2D texture.

### GL_COMBINE

The renderer reads the texels of all the units before it applies the
environments, so that a unit can use the texel of an other unit. This
occurs only when a unit uses `GL_COMBINE`; the other environments keep
their fast path.

`GL_CLAMP` operates as `GL_CLAMP_TO_EDGE`: the renderer does not keep
the border texels. Use `GL_CLAMP_TO_BORDER` to get the border color.

`GL_ATI_texture_env_combine3` adds three functions. Direct3D uses the
first one for `D3DTOP_MULTIPLYADD`:

| Function | Value |
| --- | --- |
| `GL_MODULATE_ADD_ATI` | Arg0 x Arg2 + Arg1 |
| `GL_MODULATE_SIGNED_ADD_ATI` | Arg0 x Arg2 + Arg1 - 0.5 |
| `GL_MODULATE_SUBTRACT_ATI` | Arg0 x Arg2 - Arg1 |

### Mirror clamp

`GL_EXT_texture_mirror_clamp` and `GL_ATI_texture_mirror_once` add
three wrap modes. Each mode mirrors the coordinate one time (it uses
the absolute value of s) and then clamps it:

- `GL_MIRROR_CLAMP_EXT` clamps as `GL_CLAMP`.
- `GL_MIRROR_CLAMP_TO_EDGE_EXT` clamps as `GL_CLAMP_TO_EDGE`.
  Direct3D `D3DTADDRESS_MIRRORONCE` is this mode.
- `GL_MIRROR_CLAMP_TO_BORDER_EXT` clamps as `GL_CLAMP_TO_BORDER`.

A rectangle texture cannot use these modes. A cube map uses
`GL_MIRROR_CLAMP_TO_EDGE_EXT` for `GL_MIRROR_CLAMP_EXT`.

### sRGB framebuffer

`glEnable(GL_FRAMEBUFFER_SRGB_EXT)` (`GL_EXT_framebuffer_sRGB`) tells
the renderer that the pixels are sRGB, as Direct3D 9
`D3DRS_SRGBWRITEENABLE` does. Then:

- The renderer changes the color of each fragment from linear to sRGB
  before it writes it.
- Blending changes the pixel from sRGB to linear, blends, and changes
  the result back to sRGB.
- Alpha does not change.

The renderer uses two tables of 256 values. Thus dark colors have less
precision than the 8-bit sRGB pixel. `glClear` does not change the
clear color. `GL_FRAMEBUFFER_SRGB_CAPABLE_EXT` is always 1, also for a
framebuffer object. The Glide and Warp3D back ends use the software
renderer while sRGB is on.

### sRGB textures

`GL_EXT_texture_sRGB` (OpenGL 2.1) adds the internal formats
`GL_SRGB_EXT`, `GL_SRGB8_EXT`, `GL_SRGB_ALPHA_EXT`,
`GL_SRGB8_ALPHA8_EXT`, `GL_SLUMINANCE_EXT`, `GL_SLUMINANCE8_EXT`,
`GL_SLUMINANCE_ALPHA_EXT`, `GL_SLUMINANCE8_ALPHA8_EXT`, the generic
compressed sRGB formats and the four sRGB S3TC formats. Direct3D 9
`D3DSAMP_SRGBTEXTURE` maps to these formats.

- The texture keeps the sRGB texels. `glGetTexImage` and
  `glGetCompressedTexImage` give them back with no change.
- The renderer changes each texel from sRGB to linear before the
  filter. Thus the linear filter and the mipmap filter mix linear
  values. Alpha does not change.
- The border color is linear.
- The generic compressed sRGB formats keep the texels with no
  compression, as the other generic compressed formats do.
- `GL_GENERATE_MIPMAP` and `gluBuild2DMipmaps` average the sRGB values
  as they are. The mipmaps are thus a little dark.
- The Glide and Warp3D back ends do not use an sRGB texture: the
  software renderer draws the primitive.

The renderer uses the table of the sRGB framebuffer. Thus dark texels
have less precision after the change than the 8-bit sRGB texel.

### Depth textures and shadows

A texture with a depth format (`GL_DEPTH_COMPONENT`,
`GL_DEPTH_COMPONENT16`, `GL_DEPTH_COMPONENT24` or
`GL_DEPTH_COMPONENT32`) is 1D or 2D. Each texel keeps the depth in 30
bits. `glCopyTexImage2D` and `glCopyTexSubImage2D` copy the depth
buffer into a depth texture. `GL_TEXTURE_DEPTH_SIZE` gives 24.

With `GL_TEXTURE_COMPARE_MODE` set to `GL_COMPARE_R_TO_TEXTURE`, the
renderer compares the r coordinate with the depth of the texel by
`GL_TEXTURE_COMPARE_FUNC`. The result is 0 or 1. `GL_DEPTH_TEXTURE_MODE`
makes the result (or the depth, without the comparison) a luminance,
an intensity or an alpha. The linear filter mixes the results of the
four nearest texels: the edge of a shadow is soft.

The comparison needs the r coordinate for each pixel. Thus a shadow
texture takes approximately the time of a 3D texture with the nearest
filter.

### R and RG textures and RGTC

OpenGL 3.0 adds textures with one or two components
(`GL_ARB_texture_rg`): `GL_RED`, `GL_R8`, `GL_R16`, `GL_RG`, `GL_RG8`,
`GL_RG16`, `GL_COMPRESSED_RED` and `GL_COMPRESSED_RG`. The pixel format
`GL_RG` gives the red and the green of each pixel.

- A texel of an R texture has green 0, blue 0 and alpha 1. A texel of
  an RG texture has blue 0 and alpha 1. The texture environment uses
  these textures as RGB textures.
- Each component keeps 8 bits. `GL_TEXTURE_RED_SIZE` and
  `GL_TEXTURE_GREEN_SIZE` give 8, and the components that the format
  does not have give 0.
- An R or RG texture can be a color attachment of a framebuffer
  object. Drawing and `glClear` change only the components of the
  format. The other components keep their values (0, and alpha 1).

The four RGTC formats (`GL_ARB_texture_compression_rgtc`) are
`GL_COMPRESSED_RED_RGTC1`, `GL_COMPRESSED_SIGNED_RED_RGTC1`,
`GL_COMPRESSED_RG_RGTC2` and `GL_COMPRESSED_SIGNED_RG_RGTC2`. A block is
4 x 4 texels: 8 bytes for red, and 16 bytes for red and green. softgl
decodes the blocks into an R or RG texture, as it does for S3TC, and
keeps the blocks for `glGetCompressedTexImage`. A texel has no sign:
a negative value of a signed format becomes 0.

### Depth-stencil textures and float depth

OpenGL 3.0 adds the depth-stencil formats `GL_DEPTH_STENCIL`,
`GL_DEPTH24_STENCIL8` and `GL_DEPTH32F_STENCIL8`
(`GL_EXT_packed_depth_stencil`, `GL_ARB_depth_buffer_float`), and the
float depth format `GL_DEPTH_COMPONENT32F`.

- A depth-stencil texture is a depth texture with an 8-bit stencil
  value for each texel. It is 1D or 2D, as the other depth textures.
  The renderer samples its depth.
- The pixel format `GL_DEPTH_STENCIL` has the types
  `GL_UNSIGNED_INT_24_8` (24 bits of depth above 8 bits of stencil) and
  `GL_FLOAT_32_UNSIGNED_INT_24_8_REV` (a float depth, then a word with
  the stencil in the low 8 bits). `glTexImage2D`, `glTexSubImage2D`,
  `glGetTexImage`, `glDrawPixels` and `glReadPixels` use it.
  `glCopyPixels` takes the type `GL_DEPTH_STENCIL`.
- `GL_DEPTH_STENCIL` pixels need a depth-stencil texture. A
  depth-stencil texture also takes `GL_DEPTH_COMPONENT` pixels: then
  the stencil values become 0. `glCopyTexImage2D` uses this, thus it
  does not copy the stencil buffer.
- The float depth formats keep the depth in 30 bits, as the other
  depth formats. `GL_TEXTURE_DEPTH_SIZE` gives 32 for them, and
  `GL_TEXTURE_STENCIL_SIZE` gives 8 for a depth-stencil texture.
- A smaller level from `glGenerateMipmap` or `GL_GENERATE_MIPMAP` has
  the depths and no stencil values.

### Float and integer textures

OpenGL 3.0 adds textures that keep floats or integers:

| Formats | Values |
| --- | --- |
| `GL_RGBA32F`, `GL_RGB32F`, `GL_RG32F`, `GL_R32F` | 32-bit floats |
| `GL_RGBA16F`, `GL_RGB16F`, `GL_RG16F`, `GL_R16F` | 16-bit floats |
| `GL_R11F_G11F_B10F` | Floats with no sign: 11, 11 and 10 bits |
| `GL_RGB9_E5` | Three 9-bit values with one 5-bit exponent |
| `GL_RGBA8I` to `GL_R32I`, `GL_RGBA8UI` to `GL_R32UI` | Signed or unsigned integers of 8, 16 or 32 bits |

A level of these formats keeps two images:

- The values, with the precision of the format. `glGetTexImage` gives
  them back. The samplers of GLSL and of the ARB programs read them,
  and the linear filter mixes the floats. An integer texture always
  uses the nearest texel.
- The usual 8-bit texels: each float clamped to 0 to 1, and each
  integer clamped to 0 to 255. The fixed function and the back ends use
  them. Thus these formats do not make the other textures slower.

The pixels:

- An integer texture takes the integer pixel formats only
  (`GL_RED_INTEGER`, `GL_RG_INTEGER`, `GL_RGB_INTEGER`,
  `GL_RGBA_INTEGER`, `GL_BGR_INTEGER` and `GL_BGRA_INTEGER`), and the
  integer pixel formats go only into an integer texture. Else the error
  is `GL_INVALID_OPERATION`. A value that is too large for the format is
  clamped.
- The type `GL_HALF_FLOAT` operates with all the pixel commands. The
  types `GL_UNSIGNED_INT_10F_11F_11F_REV` and
  `GL_UNSIGNED_INT_5_9_9_9_REV` operate with the format `GL_RGB` in
  `glTexImage*`, `glTexSubImage*` and `glGetTexImage`.
- A float or integer texture takes its pixels with no pixel transfer
  and has no border.
- A float or integer texture or renderbuffer can be a color
  attachment. Refer to "Float and integer render targets".
- `glReadPixels` reads an integer format only from an integer color
  buffer, and `glDrawPixels` gives `GL_INVALID_OPERATION` for an integer
  format.

`glTexParameterIiv` and `glTexParameterIuiv` set the border color as
integers, with no change to 0 to 1. `glGetTexParameterIiv` and
`glGetTexParameterIuiv` give them back. `GL_TEXTURE_RED_TYPE` and the
other type queries give `GL_FLOAT`, `GL_INT`, `GL_UNSIGNED_INT`,
`GL_UNSIGNED_NORMALIZED` or `GL_NONE`. The size queries give the bits
of the format, and `GL_TEXTURE_SHARED_SIZE` gives 5 for `GL_RGB9_E5`.

A float or integer texture can be a color attachment, with the full
values of a fragment shader. Refer to "Float and integer render
targets". `glGenerateMipmap` averages the floats, and takes the first
texel of each box for an integer texture.

### Transform feedback

Transform feedback writes the varyings of the vertex shader into
buffer objects. `glTransformFeedbackVaryings` sets the varyings before
the link. Use the name of a varying, an element of an array varying
(`v[2]`), or one of these outputs: `gl_Position`, `gl_PointSize`,
`gl_ClipVertex`, `gl_FrontColor`, `gl_BackColor`,
`gl_FrontSecondaryColor`, `gl_BackSecondaryColor`, `gl_FogFragCoord`
and `gl_TexCoord`.

- `GL_INTERLEAVED_ATTRIBS` writes all the varyings of a vertex one
  after the other into buffer 0. The limit is 64 components.
- `GL_SEPARATE_ATTRIBS` writes each varying into a different buffer.
  The limits are 4 buffers and 4 components in each varying.
- `glBindBufferBase` and `glBindBufferRange` bind the buffers. The
  offset and the size of a range must be multiples of 4.
- softgl writes the vertices before clipping, with the values that the
  shader wrote. The colors are not clamped.
- Strips, fans, loops, quads and polygons become independent points,
  lines or triangles. A polygon becomes the triangles of a fan.
- When a primitive does not fit in each buffer, softgl does not write
  it. `GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN` counts the primitives
  that it wrote, and `GL_PRIMITIVES_GENERATED` counts all the
  primitives.
- `GL_RASTERIZER_DISCARD` stops the drawing of the primitives after
  transform feedback. It does not change `glClear`, `glDrawPixels` or
  `glBitmap`.
- Transform feedback needs a GLSL program with a vertex shader. The
  fixed function and the ARB vertex programs cannot use it.

### Buffer objects

A buffer object (OpenGL 1.5) is a block of memory from `malloc`. While
a buffer is bound to `GL_ARRAY_BUFFER`, the pointer of `glVertexPointer`
and the other array functions is an offset in that buffer. While a
buffer is bound to `GL_ELEMENT_ARRAY_BUFFER`, the indices of
`glDrawElements` and `glDrawRangeElements` are an offset in it.
`glMapBuffer` gives the address of the memory: there is no copy. The
renderer reads the buffer when it draws, thus a buffer is not faster
than an array in the memory of the program.

The buffers are shared with the display lists and the textures
(`wglShareLists`). The name table and each binding hold a reference to
a buffer. `glDeleteBuffers` removes the name and the bindings of the
current context; a binding that remains (in an other context, or in
the state that `glPushClientAttrib` saved) keeps the buffer until it
is changed.

A display list keeps the vertices that an array command gives, not
the buffer.

`glMapBufferRange` (OpenGL 3.0) gives the address of a part of the
buffer. The map is the memory of the buffer, thus the
`GL_MAP_INVALIDATE_*`, `GL_MAP_FLUSH_EXPLICIT_BIT` and
`GL_MAP_UNSYNCHRONIZED_BIT` bits change nothing, and
`glFlushMappedBufferRange` only does its checks. `glMapBuffer` maps all
of the buffer.

### Vertex array objects

A vertex array object (OpenGL 3.0) keeps the arrays, their enables and
the `GL_ELEMENT_ARRAY_BUFFER` binding. The `GL_ARRAY_BUFFER` binding,
the client active texture and the pixel store are not in the object.
The bound object is the client state of the context, thus the
renderer reads the arrays at the same speed. `glBindVertexArray` moves
the arrays of the old object out of the client state and the arrays of
the new object in. The references to the buffers move with the
arrays, thus an object keeps its buffers after `glDeleteBuffers`.

Each context has its own objects; `wglShareLists` does not share
them. Only a name of `glGenVertexArrays` has an object, and object 0
is the object of the context. `glPopClientAttrib` puts the saved
arrays into the object that is bound at that time.

Arrays of 16-bit floats (`GL_HALF_FLOAT`) are permitted for all the
arrays other than the index and edge flag arrays.

### Draw buffer masks and glClearBuffer

Each draw buffer after 0 has its own color mask (`glColorMaski`) and
its own blend switch (`glEnablei(GL_BLEND, i)`). The blend function
and the blend equation are the same for all the draw buffers.
`glColorMask`, `glEnable(GL_BLEND)` and `glDisable(GL_BLEND)` change
all the draw buffers. `glPushAttrib(GL_COLOR_BUFFER_BIT)` saves the
masks and the switches of all the draw buffers.

`glClearBuffer` clears one draw buffer, the depth buffer, the stencil
buffer, or the depth and stencil buffers. It obeys the scissor box and
the masks, as `glClear` does. `glClearBufferiv` and `glClearBufferuiv`
write the exact integers into an integer color buffer. Into an 8-bit
color buffer, they convert the integer color to a float: 1 is the
largest value.

`glGetStringi(GL_EXTENSIONS, i)` gives the names of the extension
string, one at a time. `GL_NUM_EXTENSIONS` is their number.

### Float and integer render targets

A color attachment can have a float format (`GL_RGBA32F`, `GL_RGBA16F`,
`GL_R11F_G11F_B10F` and the R and RG forms) or an integer format
(`GL_RGBA32I`, `GL_RGBA8UI` and the other `I` and `UI` formats). Both
textures and renderbuffers operate. `GL_RGB9_E5` is not a renderbuffer
format.

- A fragment shader writes the full value into such a buffer. A float
  buffer keeps values less than 0 and more than 1. An integer buffer
  keeps all the bits of the format.
- Blending operates in float on a float buffer. An integer buffer has
  no blending.
- The color mask and the scissor box apply.
- The fixed function, `glDrawPixels`, `glBitmap` and `glCopyPixels`
  write 8-bit values. softgl changes these values into the format of
  the buffer before a sampler or `glReadPixels` reads them.
- `glReadPixels` with the type `GL_FLOAT`, `GL_HALF_FLOAT` or a packed
  float type gives the full float values.
- Each pixel also has an 8-bit copy. The window and the 8-bit paths use
  this copy.

`glClampColor` sets `GL_CLAMP_FRAGMENT_COLOR` and `GL_CLAMP_READ_COLOR`.
The value `GL_FIXED_ONLY` (the default) clamps only for 8-bit buffers.
`glClearColor` keeps values outside 0 to 1. `GL_CLAMP_VERTEX_COLOR` can
be set and read, but softgl always clamps the vertex colors.

### Framebuffer objects

`GL_EXT_framebuffer_object` lets a program draw into a texture or into
a renderbuffer, not into the window. While a framebuffer is bound, all
the commands that draw or read pixels use its images: `glBegin`,
`glClear`, `glDrawPixels`, `glCopyPixels`, `glBitmap`, `glReadPixels`,
`glCopyTexImage*`, `glCopyTexSubImage*` and the copy commands of the
imaging subset.

A framebuffer has three attachment points:

| Attachment | Images that softgl can draw into |
| --- | --- |
| `GL_COLOR_ATTACHMENT0_EXT` to `GL_COLOR_ATTACHMENT3_EXT` | An RGB or RGBA texture level (1D, 2D, rectangle, a cube map face, or an image of a 3D texture), or an RGB or RGBA renderbuffer. |
| `GL_DEPTH_ATTACHMENT_EXT` | A depth texture level (1D, 2D, rectangle, a cube map face or an array layer), or a depth or depth-stencil renderbuffer. |
| `GL_STENCIL_ATTACHMENT_EXT` | A stencil renderbuffer (`GL_STENCIL_INDEX1_EXT` to `GL_STENCIL_INDEX16_EXT`; it keeps 8 bits), a depth-stencil renderbuffer, or a depth-stencil texture level. |

The color attachments also take R and RG textures. OpenGL 3.0 adds the
attachment point `GL_DEPTH_STENCIL_ATTACHMENT`: it attaches one
depth-stencil image as the depth and the stencil attachment. A query
of it gives the depth attachment. The renderbuffer formats
`GL_DEPTH_STENCIL`, `GL_DEPTH24_STENCIL8` and `GL_DEPTH32F_STENCIL8` have
a depth buffer and a stencil buffer. `<GL/glext.h>` also has the names
of OpenGL 3.0 without `_EXT`, for example `GL_FRAMEBUFFER` and
`GL_COLOR_ATTACHMENT0`.

There are 4 color attachments (`GL_MAX_COLOR_ATTACHMENTS_EXT` and
`GL_MAX_DRAW_BUFFERS` are 4; a build can set `SGL_MAX_DRAW_BUFFERS`
from 1 to 16). A renderbuffer can be up to 4096 x 4096 pixels.

Multiple draw buffers (`glDrawBuffers`):

- Each draw buffer is a color attachment or `GL_NONE`. An attachment
  can be in the list one time only. The window has one color buffer:
  only draw buffer 0 can name it.
- `gl_FragColor`, `result.color` and the fixed function write the same
  color to each draw buffer. `gl_FragData[i]` writes draw buffer i.
- The depth test, the stencil test and the alpha test occur one time
  for the fragment. The alpha test uses the alpha of draw buffer 0.
  Blending, the logical operation and the color mask occur for each
  draw buffer, with its own pixel.
- `glClear` clears each draw buffer.
- `glReadBuffer` selects the attachment that `glReadPixels`,
  `glCopyPixels`, `glCopyTexImage*` and the imaging copies read.
  `glAccum` reads and writes draw buffer 0.
- Each draw buffer after 0 adds the time of blending and of the write
  to each fragment.

### Read and draw framebuffers, blits and samples

OpenGL 3.0 has two framebuffer bindings:

- `GL_DRAW_FRAMEBUFFER` is the framebuffer that the drawing commands,
  `glClear` and `glClearBuffer` write.
- `GL_READ_FRAMEBUFFER` is the framebuffer that `glReadPixels`,
  `glCopyPixels`, `glCopyTexImage*`, `glCopyTexSubImage*` and the
  imaging copies read. `glReadBuffer` sets its read buffer.
- `glBindFramebuffer(GL_FRAMEBUFFER, ...)` sets the two bindings.
  `glFramebufferTexture*`, `glFramebufferRenderbuffer`,
  `glCheckFramebufferStatus` and
  `glGetFramebufferAttachmentParameteriv` accept the three targets.
  `GL_FRAMEBUFFER` is the draw framebuffer.

`glBlitFramebuffer` copies a rectangle of the read framebuffer to a
rectangle of the draw framebuffer:

- The two rectangles can have different sizes. A rectangle with x1
  less than x0 (or y1 less than y0) turns the image over.
- `GL_NEAREST` copies the nearest pixel. `GL_LINEAR` mixes the 4
  nearest pixels, for the color only.
- The color goes to all the draw buffers. A float buffer keeps the
  floats. An integer buffer accepts only integers, with `GL_NEAREST`.
- Only the scissor test applies. The masks, blending and the other
  tests do not apply.
- A display list keeps `glBlitFramebuffer`.

`glRenderbufferStorageMultisample` makes a renderbuffer with samples.
`GL_MAX_SAMPLES` is 4, and a renderbuffer with 1 to 4 samples gets 4.
The renderer draws into them as into the samples of the window (refer
to "Multisample"). Obey these rules:

- All the images of the framebuffer must have the same samples. If
  not, the status is `GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE`. A texture
  has no samples.
- A framebuffer with samples can have only one color buffer (draw
  buffer 0), and it cannot have a float or integer format. If not,
  the status is `GL_FRAMEBUFFER_UNSUPPORTED`.
- `glReadPixels` and the copy commands give `GL_INVALID_OPERATION` for
  a read framebuffer with samples. Use `glBlitFramebuffer` into a
  framebuffer with no samples: it gives the average of the samples.
  The two rectangles must then be the same.
- `glBlitFramebuffer` into a framebuffer with samples (also a window
  with samples) gives `GL_INVALID_OPERATION`.

How softgl draws into the images:

- The renderer writes the texels of a color texture directly. A row
  of a texture is from the bottom up and a row of the window is from
  the top down. Thus the renderer steps through the rows of a texture
  with a negative step. There is no copy.
- A depth texture keeps 30-bit depths and the depth buffer keeps 16 or
  32 bits. Thus the framebuffer has its own depth buffer for a depth
  texture. softgl copies the texture into it when the framebuffer
  becomes current, and copies it back into the texture when the
  framebuffer stops being current, when an attachment changes and
  before `glGenerateMipmapEXT`. The stencil values of a depth-stencil
  texture go the same way through a stencil buffer of the framebuffer.
- A renderbuffer has the layout of the buffers of the window.
- Without a color image, the draw buffer and the read buffer must be
  `GL_NONE` (else the status is `GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER_EXT`
  or `GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER_EXT`).
- Without a depth image, the depth test is off. Without a stencil
  image, the stencil test is off.
- A framebuffer has no accumulation buffer: `glAccum` gives
  `GL_INVALID_OPERATION`.

When the bound framebuffer is not complete, the commands that draw or
read pixels give `GL_INVALID_FRAMEBUFFER_OPERATION_EXT` and do nothing.
`glGetIntegerv` gives the bits of the bound framebuffer for
`GL_RED_BITS` to `GL_ALPHA_BITS`, `GL_DEPTH_BITS`, `GL_STENCIL_BITS`
and the accumulation bits.

The renderbuffers are shared between contexts, as the textures are.
The framebuffers are objects of one context. A renderbuffer stays
while it is attached, also after `glDeleteRenderbuffersEXT`.
`glDeleteTextures` detaches a texture from all the framebuffers of the
current context. The functions of the extension do not go into a
display list: they run at once.

The window layer can call `sgl_set_buffer`, `sgl_set_backend` and
`sgl_present` while a framebuffer is bound. These functions change and
show the buffers of the window, and the framebuffer stays bound. While
a framebuffer is bound, the back end gets no work: the renderer draws
into the images in software. Color index mode has no framebuffers:
`glBindFramebufferEXT` gives `GL_INVALID_OPERATION` for a name that is
not 0.

### Pixel buffer objects

`GL_ARB_pixel_buffer_object` adds two buffer targets:

- While a buffer is bound to `GL_PIXEL_UNPACK_BUFFER_ARB`, the image
  pointer of a command that reads an image is an offset in that
  buffer. These commands are `glDrawPixels`, `glBitmap`,
  `glPolygonStipple`, `glPixelMap*`, `glTexImage*`, `glTexSubImage*`,
  `glCompressedTexImage*`, `glCompressedTexSubImage*`, `glColorTable`,
  `glColorSubTable`, `glConvolutionFilter*` and `glSeparableFilter2D`.
- While a buffer is bound to `GL_PIXEL_PACK_BUFFER_ARB`, the image
  pointer of a command that writes an image is an offset in that
  buffer. These commands are `glReadPixels`, `glGetTexImage`,
  `glGetCompressedTexImage`, `glGetPolygonStipple`, `glGetPixelMap*`,
  `glGetColorTable`, `glGetConvolutionFilter`, `glGetSeparableFilter`,
  `glGetHistogram` and `glGetMinmax`.

The command gives `GL_INVALID_OPERATION` and does nothing when the
buffer is mapped, or when the image goes past the end of the buffer.
softgl calculates the size of the image with all its rows, and the
last row includes its alignment bytes.

A display list keeps a copy of the image of a command when the list is
compiled, also when the image is in a buffer. The pixel buffer
bindings are client state: `glPushClientAttrib` with
`GL_CLIENT_PIXEL_STORE_BIT` saves them. A buffer does not make the
commands faster: the renderer reads it from the same memory.

### Occlusion queries

An occlusion query (OpenGL 1.5) counts the samples that pass the
depth test between `glBeginQuery` and `glEndQuery`. Each pixel is one
sample. The renderer draws before each call returns, thus the result
is available at once. The query objects are not shared between
contexts. The count costs one test for each pixel that passes.

The stencil and depth tests come after the alpha test, as the
specification tells. Without the alpha test, they come before the
texture: a pixel that fails them gets no texture, which is faster.

Conditional rendering (OpenGL 3.0, `glBeginConditionalRender`) uses
the result of a query. When the query counted no samples, the
primitives, `glClear`, `glClearBuffer`, `glDrawPixels`,
`glCopyPixels` and `glBitmap` do nothing. The result is ready at
once, thus the four modes are the same. A primitive that is discarded
is still transformed, because the result is examined at `glEnd`.

### Generated mipmaps

With `GL_GENERATE_MIPMAP` on, a change of the base level (by
`glTexImage`, `glTexSubImage` or `glCopyTexImage`) makes all the
levels after it again. Each texel is the mean of the 2, 4 or 8 texels
of the level before it. This occurs when the image changes, not when
the renderer draws.

### Color index mode

`sgl_create_index_context` makes a context in color index mode, for a
pixel format of type `PFD_TYPE_COLORINDEX`. Each pixel of the color
buffer holds an index in its low bits. The window layer changes the
indices to colors through its palette when it copies the buffer.

In color index mode, these operations use indices: clear
(`glClearIndex`), flat and smooth shading, lighting with the color
indices of the material (`GL_COLOR_INDEXES`), fog (`GL_FOG_INDEX`),
the logical operation (`GL_INDEX_LOGIC_OP`), the index mask
(`glIndexMask`), feedback, and `glDrawPixels`, `glReadPixels` and
`glCopyPixels` with indices. Blending, the alpha test and textures are
not used in color index mode, as the specification tells.

GLU 1.3 is also available: the SGI reference GLU (matrices, mipmaps,
image scale, quadrics, tessellation and NURBS). Its license is the SGI Free
Software License B 2.0. Refer to [glu/README.md](../glu/README.md).

## How the renderer is built

The renderer is in C (C99). The folders are:

- `src`: the renderer.
- `glu`: GLU (`libtess` and `libutil`).
- `include/GL`: `gl.h`, `glext.h` and `glu.h`.
- `include/softgl.h`: the interface to the window layer.

The NURBS of GLU (`glu/libnurbs`) are in C++. The makefile compiles
them with `-fno-exceptions -fno-rtti`, so that they need only
`operator new` and `operator delete` from the C++ runtime. To build
without a C++ compiler, set `NURBS=0`. Then the `gluNurbs` functions
are not available.

To build `build/libsoftgl.a` (the renderer and GLU) and run the tests:

```sh
make check
```

For a cross compiler, set `CC`, `CXX`, `CFLAGS` and `AR`. For
example, with the clang-retro toolchain for AmigaOS:

```sh
make CC="clang --config=amiga.cfg" CXX="clang++ --config=amiga.cfg" AR=llvm-ar
```

In clang-retro MFC, the MFC makefile compiles the same files from
`port/softgl` and puts the objects in `libwinport.a`. A program links
only with `libwinport.a`. It does not need other libraries for OpenGL.
Add `-Iport/softgl/include` after `-Iport/include`, so that
`<GL/gl.h>` finds the headers.

`libglaux.a` gives the `aux` functions of the Windows SDK
(`GL/glaux.h`) on these systems too.

### The dispatch table

Each `gl` function calls the entry of the current dispatch table, as
`opengl32.dll` does. There are three tables:

- The table of no context. Its functions do nothing.
- The table that executes.
- The table that compiles a display list.

`glNewList` and `glEndList` change the table.
`tools/gen-dispatch.py` makes `src/dispatch.c` and
`src/dispatch.h` from `include/GL/gl.h`. Do not edit the generated
files. Change the script and run it again:

```sh
make dispatch
```

The portable layer of MFC defines `glFlush` and `glFinish` itself: for
a single-buffered pixel format, they copy the picture to the window.
Thus the MFC makefile compiles the renderer with `-DSGL_LAYER_FLUSH`, which
removes these two functions from `dispatch.c`.

### The interface to the window layer

`include/softgl.h` gives the functions that
`port/src/opengl_soft.cpp` of MFC uses:

| Function | Purpose |
| --- | --- |
| `sgl_create_context` | Makes a rendering context. It can share display lists and textures with another context. |
| `sgl_create_index_context` | Makes a rendering context in color index mode, with indices of 1 to 16 bits. |
| `sgl_destroy_context` | Destroys a context. |
| `sgl_make_current` | Makes a context the current context of the thread. |
| `sgl_set_buffer` | Gives the color buffer to the context. The context makes its depth, stencil and accumulation buffers in the same size. |
| `sgl_set_depth_buffer` | Gives depth and stencil memory of the caller to the context (see below). |
| `sgl_set_color_buffers` | Gives the window more color buffers of the caller, for multiple render targets (see below). |
| `sgl_depth_bits` | Gives the bits of each depth buffer element: 16 or 32. |
| `sgl_set_samples` | Gives the window 4 samples for each pixel, or removes them (see "Multisample"). |
| `sgl_copy_context` | Copies attribute groups (`wglCopyContext`). |
| `sgl_share_lists` | Shares display lists (`wglShareLists`). |
| `sgl_get_proc` | Gives an extension function by its name (`wglGetProcAddress`). |

The color buffer has one 32-bit value for each pixel, `0xAARRGGBB` in
the byte order of the machine. The top row is first. The width and the
height must not be more than 32767 pixels.

`sgl_set_color_buffers(ctx, n, pixels, rowpixels)` gives the window the
color buffers 1 to n, for the multiple render targets of Direct3D 9:

- Buffer k gets `gl_FragData[k]` of a fragment shader. Without a
  shader, it gets the color of buffer 0. Each buffer has its own blend.
- `glClear` clears them with buffer 0.
- Each buffer has the format, the width and the height of the buffer
  of `sgl_set_buffer`. `rowpixels[i]` is the number of pixels from one
  row to the next.
- n is 0 (no extra buffers) to `GL_MAX_DRAW_BUFFERS` - 1.
- Call it after `sgl_set_buffer`. A call to `sgl_set_buffer` removes the
  extra buffers.
- The extra buffers stay with the window while a framebuffer object is
  bound.

`sgl_set_depth_buffer(ctx, depth, stencil)` lets a layer keep more than
one depth buffer, for example one for each Direct3D depth stencil
surface. Each surface keeps its contents when the layer changes the
render target. Obey these rules:

- Call it after `sgl_set_buffer`. The memory has the size of that
  buffer.
- `depth` holds width x height elements of `sgl_depth_bits()` bits
  (`uint16_t` or `uint32_t`). The top row is first, and there is no
  gap between rows. 0 is the near value. The far value is `0xFFFF`
  for 16 bits, and `0x7FFFFFFF` or more for 32 bits.
- `stencil` holds width x height bytes, in the same order.
- The memory must stay valid while the context uses it. softgl does
  not free it.
- `NULL` gives a buffer back to softgl. A new depth buffer is cleared
  to the far value, and a new stencil buffer is cleared to 0.
- `sgl_set_buffer` with a different size, and `sgl_set_backend`, give
  both buffers back to softgl.

To use the renderer on a different system, write a file that has the
same function as `opengl_soft.cpp`: give a buffer to the context, and
copy the buffer to the screen after `SwapBuffers` or `glFlush`.

A driver can also give a context a back end (`sgl_set_backend`). A
back end uses hardware for some of the work: clears, flat spans,
primitives and the display of the frame. See
[backends.md](backends.md).

## Speed on the 68000

The 68000 has no floating-point unit and no 32-bit multiply
instruction. The renderer is designed for these limits:

- Geometry (transformation, lighting and clipping) is in `float`. This
  work is done once for each vertex.
- The rasterizer converts each attribute plane of a triangle to fixed
  point. Each span starts and steps with integer operations.
- Color, blend and texture operations multiply 16-bit values only
  (`SGL_MUL16`). The compiler makes one `muls` or `mulu` instruction
  for each multiply.
- The depth buffer has 16 bits for each pixel on the 68k and on 16-bit
  x86. It has 32 bits on other systems. Set `SGL_DEPTH_BITS` to change
  it.
- Perspective correction divides once for each 16 pixels.
  `glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_FASTEST)` removes the
  division.
- A triangle of one color with no per-pixel test or operation (no
  depth test, blending, texture, fog, stencil, stipple, color mask or
  logical operation) is a fill of each row with one 32-bit value. A
  back end can give these rows to a blitter (`fill_span`).
- The table of the specular power keeps the four last shininess
  values. A program that changes between some materials does not
  calculate the table again.

Most of the remaining time is in the floating-point functions of the
runtime library (`__mulsf3`, `__addsf3`). A faster runtime library
makes the renderer faster without changes to the renderer.

## Tests

`make check` builds and runs each test in `tests/`. Each test draws
scenes into a 64 x 64 buffer in memory and examines the pixels or the
values that OpenGL gives back:

- `tests/render.c`: flat and smooth shading, depth, a lit sphere in a
  display list, a texture with perspective, vertex arrays, an
  evaluator mesh, blending and the scissor. The output is
  `PASS softgl render`.
- `tests/d3d.c`: the features that a Direct3D layer uses: 8 texture
  units (the fixed function and a fragment program), depth and
  stencil memory of the caller (`sgl_set_depth_buffer`),
  `GL_ATI_texture_env_combine3`, the mirror clamp modes, the sRGB
  framebuffer and the limits of cube maps and 3D textures. The output is
  `PASS softgl d3d`.
- `tests/gl21.c`: the OpenGL 2.1 features that are not GLSL: the sRGB
  texture formats, the linear filter of sRGB texels and the sRGB S3TC
  formats. The output is `PASS softgl gl21`.
- `tests/gl30.c`: the OpenGL 3.0 features: vertex array objects, buffer
  map ranges, half-float arrays, conditional rendering, the mask and
  blending of each draw buffer, `glClearBuffer` and `glGetStringi`.
  The output is `PASS softgl gl30`.
- `tests/texformats.c`: the texture formats of OpenGL 3.0: R and RG
  textures, an R texture as a color attachment, the four RGTC formats,
  depth-stencil textures and renderbuffers with the stencil test,
  `GL_DEPTH_STENCIL` pixels, `GL_DEPTH_COMPONENT32F`, the float, half
  float and packed float formats with a GLSL sampler and the linear
  filter, drawing into a float texture, and the integer formats. The
  output is `PASS softgl texformats`.
- `tests/fboblit.c`: the read and draw framebuffers,
  `glBlitFramebuffer` with a change of size, the scissor test,
  `GL_LINEAR`, the depth, the stencil and floats, the multisample
  renderbuffers with their resolve, and the errors. The output is
  `PASS softgl fboblit`.
- `tests/fbowide.c`: the float and integer render targets: values
  outside 0 to 1, float blending, `glClampColor`, `glClearBufferiv`,
  the color mask, the fixed function, and float and integer
  renderbuffers with more than one draw buffer. The output is
  `PASS softgl fbowide`.
- `tests/xfb.c`: transform feedback: interleaved and separate
  buffers, the order of the vertices of a strip and a loop, a buffer
  range, a full buffer, the primitive queries, `GL_RASTERIZER_DISCARD`
  and the errors. The output is `PASS softgl xfb`.
- `tests/texarray.c`: the 1D and 2D array textures: the layer
  coordinate and its limits, `glTexSubImage3D` of a layer, the mipmaps
  and a layer as a color attachment. The output is
  `PASS softgl texarray`.
- `tests/es1.c`: the OpenGL ES 1.1 features: the strings, the
  fixed-point functions, `glGetFixedv`, the matrix queries, the point
  size array, paletted textures and texture rectangles. The output is
  `PASS softgl es1`.
- `tests/es2.c`: OpenGL ES 2.0: the strings and limits, GLSL ES 1.00,
  `GL_FIXED` and half-float attributes, a framebuffer object and a
  vertex array object. The output is `PASS softgl es2`.
- `tests/sc2.c`: an OpenGL SC 2.0 context: a program from a binary,
  `glTexStorage2D` and the robust functions. The output is
  `PASS softgl sc2`.
- `tests/egl.c`: EGL 1.4: the configs, a pbuffer, a window with a
  present function, the errors, an OpenGL context and
  `eglGetProcAddress`. The output is `PASS softgl egl`.
- `tests/sc1.c`: an OpenGL SC 1.0 context: the strings, a display
  list, `glBitmap` and a paletted texture. The output is
  `PASS softgl sc1`.
- `tests/msaa.c`: multisample: the queries, the samples at the edges
  of triangles, lines and points, the depth test of each sample,
  `GL_SAMPLE_COVERAGE`, alpha to coverage, a fragment program, a
  pixel rectangle, `glClear` and `glAccum`. The output is
  `PASS softgl msaa`.
- `tests/gl11.c`: points, selection, feedback, the logical operation,
  the polygon stipple, color index images through the pixel maps,
  stencil and depth images, GLU NURBS (drawn and tessellated), and
  color index mode. The output is `PASS softgl gl11`.
- `tests/gl12.c`: the packed pixel types (draw and read), separate
  specular color, the wrap modes, the LOD limits and the base level,
  `glDrawRangeElements`, `GL_RESCALE_NORMAL` and the 3D textures. The
  output is `PASS softgl gl12`.
- `tests/gl13.c`: two texture units (immediate mode, vertex arrays and
  a display list), a texture matrix for one unit, `glPushAttrib` of
  the units, `GL_ADD`, `GL_CLAMP_TO_EDGE`, the transpose matrices, the
  names that `wglGetProcAddress` gives, cube maps (the faces, a texel
  in a face, `GL_NORMAL_MAP` and `GL_REFLECTION_MAP`), `GL_COMBINE`
  (the functions, the scale, `GL_DOT3_RGB` and a source of an other
  unit), the S3TC formats and the multisample state. The output is
  `PASS softgl gl13`.
- `tests/gl14.c`: the blend factors, the constant color and the
  equations, the stencil wrap, the LOD bias, the generated mipmaps,
  `glWindowPos`, `glMultiDrawArrays`, the point parameters, the
  secondary color (immediate mode, array and display list), the fog
  coordinate, the depth textures (from pixels and from the depth
  buffer) and the shadow comparison. The output is
  `PASS softgl gl14`.
- `tests/gl15.c`: the buffer objects (arrays and elements, the map,
  the sub data, the deletion, display lists, `glPushClientAttrib` and
  a shared context), the occlusion queries (also with the depth test,
  the alpha test and in a display list) and the eight shadow
  functions. The output is `PASS softgl gl15`.
- `tests/gl20.c`: the OpenGL 2.0 functions that are not of GLSL: the
  separate blend equations (also with `glPushAttrib`), `glDrawBuffers`
  (also its errors and a display list) and the core names of the
  generic vertex attributes. The output is `PASS softgl gl20`.
- `tests/glsl130.c`: GLSL 1.30: `uint` and the integer operators,
  exact 32-bit integers, the integer attributes, the texture functions
  and the integer samplers, the new built-in functions,
  `gl_ClipDistance`, `switch`, `flat` and `noperspective` varyings, the outputs of a
  fragment shader into two draw buffers, `gl_VertexID`, the `uint`
  uniforms, and the compile and link errors. The output is
  `PASS softgl glsl130`.
- `tests/glsl.c`: GLSL: the strings and the limits, the compile and
  link errors, the objects and their deletion, the uniforms (also
  arrays, structures and matrices), the varyings, the control flow,
  `discard`, the samplers, the attributes, the built-in state,
  `gl_FragCoord` and `gl_FrontFacing`, a display list, the ARB names,
  and the language (matrices, an index that is not a constant, the
  operators and the built-in functions), the derivatives (triangles
  and lines), the noise functions and a texture in a vertex shader.
  The output is `PASS softgl glsl`.
- `tests/vprog.c`: the vertex programs: the parser and its errors,
  each instruction, the parameters and the state bindings, the
  program matrices, the generic attributes and their arrays, two-sided
  color, the point size, the fog coordinate, the position-invariant
  option and display lists. The output is `PASS softgl vprog`.
- `tests/fprog.c`: the fragment programs: the instructions of the
  fragment programs, the texture samples, `KIL`, `result.depth`, the
  alpha test, the fog options, a vertex program with a fragment
  program, points, lines and the pixel rectangles. It also makes sure that a textured quad
  in perspective is the same as with the fixed function. The output
  is `PASS softgl fprog`.
- `tests/fbo.c`: the framebuffer objects: the names, the bindings and
  the errors, the drawing into a texture (also a cube map face and an
  image of a 3D texture), the color, depth and stencil renderbuffers,
  a depth texture as a shadow map, the status of a framebuffer,
  `glGenerateMipmapEXT`, a deleted attachment, multiple draw buffers
  (the clear, the fixed function, blending, `gl_FragData`,
  `glReadBuffer`, `glPushAttrib` and the status) and the return to the
  window. The output is `PASS softgl fbo`.
- `tests/pbo.c`: the pixel buffer objects: the images from the unpack
  buffer and into the pack buffer, the errors, display lists and the
  client attribute stack. The output is `PASS softgl pbo`.
- `tests/combiners.c`: the register combiners: the first state, the
  texture registers, the input mappings, a dot product, the scale and
  the bias, the mux, the final combiner, the color sum, the fog, the
  constants of each stage, the pixel rectangles, the errors,
  `glPushAttrib` and display lists. The output is
  `PASS softgl combiners`.
- `tests/nvvp.c`: the vertex programs of NVIDIA: the loads and their
  errors, the tracked matrices, the program parameters, `!!VP1.1`, a
  relative address, the vertex state programs, the attribute arrays
  and display lists. The output is `PASS softgl nvvp`.
- `tests/atifs.c`: the ATI fragment shaders: the objects, the texture
  samples, the constants, the argument and destination modifiers, all
  the instructions, the pairs, two passes, the fog, the errors and
  display lists. The output is `PASS softgl atifs`.
- `tests/backend.c`: the back-end interface. A back end in the test
  records each call. The test makes sure that the picture is the same
  with and without the back end, that the entries get the correct
  values, that softgl waits for the work of the back end before it
  uses the buffers, and that the texture serials change. The output is
  `PASS softgl backend`.
- `tests/c2p.c`: the chunky-to-planar code of the Amiga and Atari back
  ends: the pens, the palette, the bit planes (compared with a
  conversion of one bit at a time), the interleaved planes, RGB 565
  and the ordered dither. The output is `PASS softgl c2p`.
- `tests/smooth.c`: antialiasing: the smooth points, lines and
  polygons (the coverage of edge pixels and the area), the point
  sprites, the line stipple, the alpha test, a fragment program and
  color index mode. The output is `PASS softgl smooth`.
- `tests/glide.c`: the Glide back end with a fake Glide table. The
  output is `PASS softgl glide`.

CI also compiles the renderer, GLU and the NURBS for AmigaOS and for
Atari TOS (68000) with the clang-retro toolchain. For AmigaOS, it also
builds the Amiga back end and links `examples/amiga/cube.c`. For Atari
TOS, it builds the Atari back end and its example. For Windows 95, it
builds the Glide back end. Two more CI jobs run programs in emulators:

- `tools/test-glide-wine.sh` runs `glidecube.exe` with a fake
  `glide2x.dll` in Wine (refer to [glide.md](glide.md#tests)).
- `tools/test-atari-hatari.sh` runs `tests/atari/present.c` in Hatari
  on an ST, an STE and a Falcon (refer to [atari.md](atari.md#tests)).

In clang-retro MFC:

- MFC's `tests/gltest.cpp` uses the `wgl` functions. With the generic
  implementation, it also draws a triangle and examines its pixels.
  `make check` runs it on Linux. `make check TARGET=m68k-apple-macos`
  runs it in the 68000 and 68020 simulators of mac-sdk.
- MFC's `tools/build-sdk-samples.py` builds the OpenGL screen savers of the
  Win32 SDK for Linux and for the 68k Mac. See
  `docs/sdk-samples.md` in MFC.

## Limits

- Dithering has no effect in the buffer, which has 8 bits for each
  component. Only the Amiga and Atari back ends dither, when they show
  the frame.
- Antialiasing uses 16 samples in a regular grid for each pixel. Thus
  the coverage of an edge has steps of 1/16, and an edge at 45 degrees
  has a small error.
- Multisample has 4 samples only. A framebuffer object with samples
  has one 8-bit color buffer only.
- There is no compressed format for 1D and 3D textures.
- The fixed function draws 8-bit values into a float or integer
  buffer. Only a fragment shader or fragment program writes the full
  values.
- A 3D texture cannot have a depth format.
- Pixel rectangles (`glDrawPixels`, `glBitmap`) are not textured by
  the fixed function. A fragment program can sample a texture for them.
- `GL_NV_vertex_program` has no evaluator maps of the vertex
  attributes (`GL_MAP1_VERTEX_ATTRIBi_4_NV` and
  `GL_MAP2_VERTEX_ATTRIBi_4_NV`).
- An ATI fragment shader uses the texture compare mode of a depth
  texture. The specification tells that the compare mode is off while
  a shader is on.
- A vertex state program can write at most 19 different parameters
  with absolute addresses. A relative read gets the value that the
  parameter had before the program.
- The pixel format tells 32 depth bits. On the 68k, the depth buffer
  has 16 bits (`glGetIntegerv(GL_DEPTH_BITS)` gives 16).

## Other systems

The renderer has no dependency on the window layer. It compiles for
the systems that have 32-bit pointers, such as AmigaOS, Atari TOS,
32-bit DOS, OS/2 and OS-9 on the Philips CD-i (`m68k-cdi`). On the CD-i,
build it with `-Os`: the code must fit in the memory of the player. The
CD-i SDK uses it for the OpenGL screen savers of a Win32 SDK (see
`docs/sdk-samples.md` in cdi-sdk). It does not compile for 16-bit x86 targets
(16-bit DOS and 16-bit Windows): a context is more than 64 KB. A front
end for each system must copy the color buffer to the screen, as
`opengl_soft.cpp` does through GDI.
