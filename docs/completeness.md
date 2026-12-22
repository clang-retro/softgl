# OpenGL completeness

This document compares softgl with the OpenGL specifications, with GLU,
with the window system bindings and with the extensions that programs
of the period use. Use it to find what softgl does and what it does
not do.

The status words are:

- **Done**: softgl has the feature, and a test in `tests/` examines it.
- **State only**: softgl keeps and gives the state, but the state has
  no effect on the picture. The specification permits this.
- **Partial**: softgl has a part of the feature. The notes tell which
  part is missing.
- **Missing**: softgl does not have the feature.

## OpenGL core

| Version | Feature | Status | Notes |
| --- | --- | --- | --- |
| 1.0 | Immediate mode, rectangles, display lists | Done | `tests/gl11.c` |
| 1.0 | Transformation, matrix stacks, user clip planes | Done | Six clip planes. |
| 1.0 | Lighting, materials, `glColorMaterial` | Done | Eight lights. |
| 1.0 | Texture coordinate generation | Done | Also normal map and reflection map (1.3). |
| 1.0 | Points, lines, polygons, stipples, polygon modes | Done | |
| 1.0 | Antialiasing (`GL_POINT_SMOOTH`, `GL_LINE_SMOOTH`, `GL_POLYGON_SMOOTH`) | Done | 16 samples for each pixel. RGBA and color index mode. `tests/smooth.c` |
| 1.0 | Fog, scissor, alpha, stencil and depth tests, blending, dither | Done | The buffer has 8 bits for each component. The Amiga and Atari back ends dither to the screen. |
| 1.0 | Logical operation, masks | Done | |
| 1.0 | Accumulation buffer | Done | |
| 1.0 | Pixel operations, pixel store, pixel transfer, pixel maps | Done | |
| 1.0 | Evaluators | Done | |
| 1.0 | Selection and feedback | Done | |
| 1.0 | Color index mode | Done | `sgl_create_index_context` |
| 1.0 | Texture borders (`border` = 1), `GL_CLAMP` | Done | `tests/border.c`. Refer to "Texture borders" in `software-opengl.md` for the limits. |
| 1.0 | Stereo, auxiliary buffers | Missing | `GL_STEREO` is false and `GL_AUX_BUFFERS` is 0. This is permitted. |
| 1.1 | Vertex arrays, texture objects, polygon offset | Done | |
| 1.1 | `glCopyTexImage`, `glTexSubImage`, internal formats, proxies | Done | |
| 1.2 | 3D textures, BGRA, packed pixels | Done | `tests/gl12.c` |
| 1.2 | Separate specular color, rescale normal | Done | |
| 1.2 | Edge clamp, LOD control, `glDrawRangeElements` | Done | |
| 1.2 | Imaging subset (`GL_ARB_imaging`) | Done | `tests/imaging.c`. All the stages and functions. `GL_REDUCE` makes a texture image smaller. |
| 1.3 | Multitexture, cube maps, compressed textures | Done | `tests/gl13.c`, `tests/d3d.c`. 8 texture units by default. |
| 1.3 | `GL_COMBINE`, `GL_ADD`, `GL_DOT3`, border clamp | Done | |
| 1.3 | Multisample | Done | `tests/msaa.c`. 4 samples for each pixel with `sgl_set_samples`, and in multisample renderbuffers. |
| 1.3 | Transpose matrices | Done | |
| 1.4 | Blend functions, secondary color, fog coordinate | Done | `tests/gl14.c` |
| 1.4 | Point parameters, `glWindowPos`, `glMultiDraw` | Done | |
| 1.4 | Depth textures, shadows, generated mipmaps, LOD bias | Done | |
| 1.4 | Stencil wrap, mirrored repeat | Done | |
| 1.5 | Buffer objects, occlusion queries, shadow functions | Done | `tests/gl15.c` |
| 2.0 | Separate blend equations, `glDrawBuffers`, separate stencil, point sprites, any texture size | Done | `tests/gl20.c`, `tests/fbo.c`. `GL_MAX_DRAW_BUFFERS` is 4 (in a framebuffer object). |
| 2.0 | GLSL 1.10, shader and program objects | Done | `tests/glsl.c`. Derivatives, noise and vertex textures. Refer to "GLSL" in `software-opengl.md`. |
| 2.1 | GLSL 1.20, matrices that are not square, `glUniformMatrix2x3fv` and the others | Done | `tests/glsl.c`. Arrays, implicit conversions, uniform initializers. `invariant` and `centroid` change nothing. |
| 2.1 | Pixel buffer objects | Done | `tests/pbo.c` (`GL_ARB_pixel_buffer_object`). |
| 2.1 | sRGB textures | Done | `tests/gl21.c` (`GL_EXT_texture_sRGB`). |
| 2.1 | `GL_CURRENT_RASTER_SECONDARY_COLOR` | Done | |
| 3.0 | Vertex array objects | Done | `tests/gl30.c`. Each context has its own objects. |
| 3.0 | `glMapBufferRange`, `glFlushMappedBufferRange` | Done | `tests/gl30.c`. The map is the memory of the buffer. |
| 3.0 | Half-float vertex attributes | Done | `tests/gl30.c`. All the arrays other than the index and edge flag arrays. |
| 3.0 | Conditional rendering | Done | `tests/gl30.c`. The result of a query is ready at once, thus all the modes wait. |
| 3.0 | `glColorMaski`, `glEnablei`, `glGetIntegeri_v` and the other indexed functions | Done | `tests/gl30.c`. The mask and the blending of each draw buffer. |
| 3.0 | `glClearBuffer` | Done | `tests/gl30.c`, `tests/fbowide.c`. |
| 3.0 | Float and integer render targets, `glClampColor` | Done | `tests/fbowide.c`. The vertex colors are always clamped. |
| 3.0 | `glGetStringi`, `GL_NUM_EXTENSIONS`, `GL_MAJOR_VERSION`, `GL_MINOR_VERSION` | Done | `tests/gl30.c`. The version stays 2.1 until all of OpenGL 3.0 is done. |
| 3.0 | R and RG textures, RGTC | Done | `tests/texformats.c`. Each component keeps 8 bits. An R or RG texture can be a color attachment. |
| 3.0 | Depth-stencil textures and renderbuffers, float depth | Done | `tests/texformats.c`. `GL_DEPTH_STENCIL_ATTACHMENT`, `GL_UNSIGNED_INT_24_8`. A float depth keeps 30 bits. |
| 3.0 | Float and integer textures, packed float formats, half-float pixels | Done | `tests/texformats.c`. The samplers of the programs read the values. The fixed function reads them clamped to 8 bits. |
| 3.0 | Texture arrays, `glFramebufferTextureLayer` | Done | `tests/texarray.c`. `GL_EXT_texture_array`. The samplers of the programs read the arrays. The fixed function does not. |
| 3.0 | Transform feedback, `GL_RASTERIZER_DISCARD`, the primitive queries | Done | `tests/xfb.c`. `GL_EXT_transform_feedback`. A GLSL program with a vertex shader is necessary. |
| 3.0 | GLSL 1.30 | Done | `tests/glsl130.c`. `uint`, the integer operators, `switch`, `in` and `out`, `flat` and `noperspective`, the fragment outputs, `gl_VertexID`, exact 32-bit integers, the integer attributes (`glVertexAttribI*`, `glVertexAttribIPointer`), the new built-in functions, `texture`, `texelFetch`, `textureSize`, the integer samplers, `gl_ClipDistance`, the offset forms, `textureGrad` and the shadow samplers of cube maps and arrays. The fragment shader cannot read `gl_ClipDistance`. |
| 3.0 | Read and draw framebuffers, `glBlitFramebuffer`, multisample renderbuffers | Done | `tests/fboblit.c`. 4 samples. A framebuffer with samples has one 8-bit color buffer. |

## OpenGL ES and OpenGL SC

Refer to [opengl-es.md](opengl-es.md).

| API | Feature | Status | Notes |
| --- | --- | --- | --- |
| ES 1.0 | The common profile | Done | An OpenGL ES 1.1 context runs OpenGL ES 1.0 programs. |
| ES 1.1 | Fixed-point functions, `GL_FIXED` arrays, `glGetFixedv` | Done | `tests/es1.c` |
| ES 1.1 | `glClearDepthf`, `glDepthRangef`, `glFrustumf`, `glOrthof`, `glClipPlanef` | Done | `tests/es1.c` |
| ES 1.1 | Point size array, point sprites, matrix queries, `glQueryMatrixxOES` | Done | `tests/es1.c` |
| ES 1.1 | Paletted textures (`GL_OES_compressed_paletted_texture`) | Done | `tests/es1.c`. The texture keeps the colors. |
| ES 1.1 | Texture rectangles (`GL_OES_draw_texture`) | Done | `tests/es1.c` |
| ES 1.1 | `<GLES/gl.h>`, `<GLES/glext.h>` | Done | `tests/egl.c` |
| ES 2.0 | GLSL ES 1.00, precision qualifiers, `#version 100` | Done | `tests/es2.c`. The precision qualifiers change nothing. |
| ES 2.0 | `glGetShaderPrecisionFormat`, `glReleaseShaderCompiler`, `glShaderBinary` | Done | `tests/es2.c`. No shader binary formats. |
| ES 2.0 | `GL_FIXED` and half-float attributes, the OES extensions, `<GLES2/gl2.h>` | Done | `tests/es2.c` |
| SC 1.0 | The context, `<GLSC/gl.h>` | Done | `tests/sc1.c`. The limits of OpenGL SC are not errors. |
| SC 2.0 | Program binaries, `glTexStorage2D`, the robust functions, `<GLSC2/glsc2.h>` | Done | `tests/sc2.c`. A binary keeps the text of the shaders. |
| SC 2.0 | `GL_R8` and `GL_RG8` textures | Done | `tests/sc2.c`, `tests/texformats.c` |
| EGL 1.4 | Display, configs, window and pbuffer surfaces, contexts | Done | `tests/egl.c`, `tests/es2.c`. OpenGL ES 1.1 and 2.0. No native pixmaps. |

## GLU

| Feature | Status | Notes |
| --- | --- | --- |
| GLU 1.3: matrices, projection | Done | The SGI reference code. |
| Mipmaps and image scale, also 3D (`gluBuild3DMipmaps`) | Done | |
| Quadrics | Done | |
| Tessellation | Done | |
| NURBS | Done | Needs a C++ compiler. `NURBS=0` removes it. |

## Window system bindings

| Binding | System | Status | Notes |
| --- | --- | --- | --- |
| WGL | Windows ports of clang-retro MFC | Done | `port/src/opengl_soft.cpp` of MFC uses softgl. |
| PGL | OS/2 Presentation Manager | Done | [os2.md](os2.md) |
| AGL | Classic Mac OS, PowerPC | Done | The mac-sdk links to Apple OpenGL. softgl is not used. |
| AGL | Classic Mac OS, 68k | Done | AGL 2.0 with `CopyBits`. Refer to [mac.md](mac.md). |
| GLX | X11 systems | Done | GLX 1.3 on Xlib, with `XPutImage`. Refer to [glx.md](glx.md). |
| Amiga | AmigaOS | Partial | The `sgl_amiga` calls only. There is no StormMesa or MiniGL interface. |
| Atari | TOS and MiNT | Partial | The `sgl_atari` calls only. |
| Glide and DOS | 32-bit DOS | Partial | The `sgl_glide` and `sgl_dos` calls only. |

## Extensions

These extensions are in the extension string.

| Extension | Status | Notes |
| --- | --- | --- |
| `GL_WIN_swap_hint`, `GL_EXT_bgra`, `GL_EXT_vertex_array` | Done | The extensions of the Windows NT generic implementation. |
| `GL_EXT_paletted_texture` | Done | |
| `GL_EXT_shared_texture_palette` | Done | `tests/glext.c` |
| `GL_EXT_abgr` | Done | `tests/glext.c` |
| `GL_EXT_texture`, `GL_EXT_texture_object`, `GL_EXT_copy_texture`, `GL_EXT_subtexture` | Done | The names of OpenGL 1.1 before OpenGL 1.1. |
| `GL_EXT_polygon_offset` | Done | The bias is a window z value. |
| `GL_EXT_compiled_vertex_array` | Done | The lock is a record only. softgl reads the arrays when it draws. |
| `GL_SGIS_multitexture` | Done | Also the values of the 3Dfx MiniGL (`0x835E` for unit 0). |
| `GL_ARB_multitexture`, `GL_ARB_transpose_matrix` | Done | |
| `GL_ARB_texture_env_add`, `_combine`, `_dot3`, `_crossbar` (and the EXT names) | Done | |
| `GL_SGIS_texture_edge_clamp`, `GL_SGIS_texture_border_clamp`, `GL_ARB_texture_border_clamp` | Done | |
| `GL_ARB_texture_mirrored_repeat`, `GL_IBM_texture_mirrored_repeat` | Done | |
| `GL_EXT_texture_mirror_clamp`, `GL_ATI_texture_mirror_once` | Done | `tests/d3d.c`. |
| `GL_ATI_texture_env_combine3` | Done | `tests/d3d.c`. |
| `GL_EXT_framebuffer_sRGB` | Done | `tests/d3d.c`. Blending is linear. 8-bit tables. |
| `GL_EXT_texture_sRGB` | Done | `tests/gl21.c`. Texels become linear before the filter. Also the sRGB S3TC formats. |
| `GL_SGIS_texture_lod`, `GL_EXT_texture_lod_bias`, `GL_SGIS_generate_mipmap` | Done | |
| `GL_EXT_packed_pixels`, `GL_EXT_texture3D`, `GL_EXT_draw_range_elements` | Done | |
| `GL_EXT_separate_specular_color`, `GL_EXT_rescale_normal` | Done | |
| `GL_ARB_texture_cube_map`, `GL_EXT_texture_cube_map`, `GL_NV_texgen_reflection` | Done | |
| `GL_ARB_texture_compression`, `GL_EXT_texture_compression_s3tc` | Done | |
| `GL_3DFX_texture_compression_FXT1` | Done | `tests/fxt1.c`. The four block modes. The renderer decodes the blocks. |
| `GL_ARB_multisample` | Done | 4 samples with `sgl_set_samples`. |
| `GL_EXT_blend_color`, `_minmax`, `_subtract`, `_func_separate`, `GL_NV_blend_square` | Done | |
| `GL_EXT_stencil_wrap` | Done | |
| `GL_ARB_depth_texture`, `GL_ARB_shadow`, `GL_EXT_shadow_funcs` | Done | |
| `GL_ARB_window_pos`, `GL_EXT_multi_draw_arrays` | Done | |
| `GL_ARB_point_parameters`, `GL_EXT_point_parameters` | Done | |
| `GL_EXT_secondary_color`, `GL_EXT_fog_coord` | Done | |
| `GL_ARB_vertex_buffer_object`, `GL_ARB_occlusion_query` | Done | |
| `GL_EXT_clip_volume_hint` | State only | A hint. |
| `GL_EXT_stencil_two_side`, `GL_ATI_separate_stencil` | Done | `tests/stencil.c`. Also `glStencilFuncSeparate`, `glStencilOpSeparate` and `glStencilMaskSeparate` of OpenGL 2.0. |
| `GL_EXT_texture_filter_anisotropic` | Done | `tests/aniso.c`. Up to 16 samples. Refer to "Anisotropic filter" in `software-opengl.md`. |
| `GL_ARB_texture_non_power_of_two` | Done | `tests/npot.c`. All the targets, wrap modes and mipmaps. |
| `GL_ARB_texture_rectangle`, `GL_EXT_texture_rectangle`, `GL_NV_texture_rectangle` | Done | `tests/rect.c` |
| `GL_ARB_point_sprite`, `GL_NV_point_sprite` | Done | `tests/sprite.c`. Also `GL_POINT_SPRITE_COORD_ORIGIN` of OpenGL 2.0. Refer to "Point sprites" in `software-opengl.md`. |
| `GL_ARB_imaging`, `GL_SGI_color_table`, `GL_SGI_color_matrix`, `GL_EXT_convolution`, `GL_EXT_histogram` | Done | Refer to the imaging subset above. |
| `GL_ARB_vertex_program` | Done | `tests/vprog.c`. All the instructions, the parameters, the state bindings, the generic attributes, 8 program matrices, two-sided color and the point size. Refer to "ARB programs" in `software-opengl.md`. |
| `GL_ARB_fragment_program` | Done | `tests/fprog.c`. All the instructions, `KIL`, `result.depth` and the fog options. Also for `glDrawPixels`, `glCopyPixels` and `glBitmap`. |
| `GL_EXT_framebuffer_object` | Done | `tests/fbo.c`. 4 color attachments. Textures and renderbuffers. Refer to "Framebuffer objects" in `software-opengl.md`. |
| `GL_EXT_framebuffer_blit`, `GL_EXT_framebuffer_multisample` | Done | `tests/fboblit.c`. Refer to "Read and draw framebuffers, blits and samples" in `software-opengl.md`. |
| `GL_ARB_pixel_buffer_object` | Done | `tests/pbo.c`. All the pixel commands that read or write an image. |
| `GL_NV_register_combiners`, `GL_NV_register_combiners2` | Done | `tests/combiners.c`. 8 general stages and the constants of each stage. Refer to "Vendor shader extensions" in `software-opengl.md`. |
| `GL_NV_vertex_program`, `GL_NV_vertex_program1_1` | Partial | `tests/nvvp.c`. The programs, the vertex state programs, the tracked matrices and the attribute arrays. There are no evaluator maps of the vertex attributes. |
| `GL_ATI_fragment_shader` | Done | `tests/atifs.c`. 6 registers, 8 constants, 2 passes. |
| `GL_ARB_shader_objects`, `GL_ARB_vertex_shader`, `GL_ARB_fragment_shader`, `GL_ARB_shading_language_100` | Done | `tests/glsl.c`. The ARB names of the GLSL functions. |
| `GL_ARB_vertex_array_object`, `GL_ARB_map_buffer_range`, `GL_ARB_half_float_vertex` | Done | `tests/gl30.c`. The OpenGL 3.0 functions. |
| `GL_NV_conditional_render`, `GL_EXT_draw_buffers2` | Done | `tests/gl30.c`. The NV and EXT names of the OpenGL 3.0 functions. |
