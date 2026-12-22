# OpenGL ES, OpenGL SC and EGL

softgl gives these APIs in addition to OpenGL: OpenGL ES 1.1 (also for
OpenGL ES 1.0 programs), OpenGL ES 2.0, OpenGL SC 1.0, OpenGL SC 2.0
and EGL 1.4. All of them use
the same renderer and the same library, `libsoftgl.a`. This document
tells how to make the contexts, which headers to use, and the limits.

## Contexts

| API | Function | `GL_VERSION` |
| --- | --- | --- |
| OpenGL 3.0 | `sgl_create_context(share)` | `3.0.0` |
| OpenGL ES 1.1 | `sgl_create_es_context(share, 1)` | `OpenGL ES-CM 1.1` |
| OpenGL ES 2.0 | `sgl_create_es_context(share, 2)` | `OpenGL ES 2.0 softgl` |
| OpenGL SC 1.0 | `sgl_create_sc_context(share, 1)` | `OpenGL SC 1.0` |
| OpenGL SC 2.0 | `sgl_create_sc_context(share, 2)` | `OpenGL SC 2.0 softgl` |

The API of a context sets the strings of `glGetString` and
`glGetStringi` (the version, the extensions and the shading language
version) and the default version of its shaders. All the functions of the library operate in each context.
Thus a program can use an OpenGL function in an OpenGL ES context. The
specifications do not permit this, but it does not cause errors.

An OpenGL ES 1.1 or OpenGL SC 1.0 context gives `GL_INVALID_ENUM` for
`glGetString(GL_SHADING_LANGUAGE_VERSION)`, because these APIs have no
shading language.

## Headers

| Header | Contents |
| --- | --- |
| `<GLES/gl.h>` | The OpenGL ES 1.1 common profile: its types, tokens and functions. |
| `<GLES/glext.h>` | The OpenGL ES 1.1 extensions of softgl. |
| `<GLES/glplatform.h>` | `GL_API` and `GL_APIENTRY`. |
| `<GLES2/gl2.h>` | The OpenGL ES 2.0 types, tokens and functions. |
| `<GLES2/gl2ext.h>` | The OpenGL ES 2.0 extensions of softgl. |
| `<GLES2/gl2platform.h>` | `GL_APICALL` and `GL_APIENTRY`. |
| `<GLSC/gl.h>` | The OpenGL SC 1.0 types, tokens and functions, and `GL_EXT_paletted_texture`. |
| `<GLSC2/glsc2.h>` | The OpenGL SC 2.0 types, tokens and functions. |
| `<EGL/egl.h>`, `<EGL/eglplatform.h>` | EGL 1.4. |
| `<KHR/khrplatform.h>` | The types of fixed size of the Khronos headers. |

Include only one of `<GL/gl.h>`, `<GLES/gl.h>`, `<GLES2/gl2.h>`,
`<GLSC/gl.h>` and `<GLSC2/glsc2.h>` in one file. `<GL/glext.h>` also has the OpenGL ES
functions with the `OES` suffix (for example `glOrthoxOES`), for
programs that use the OpenGL headers.

The headers were written for softgl. They are not copies of the
Khronos headers.

## OpenGL ES 1.1

### Fixed-point values

A `GLfixed` value is a 32-bit integer with 16 fraction bits. Each
fixed-point function (for example `glTranslatex`) changes its values
to floats and calls the float function. A display list records the
float function. A value that is an enum or a boolean (for example the
value of `GL_TEXTURE_MIN_FILTER`) keeps its value and does not change
scale.

`GL_FIXED` is permitted as the type of the vertex, normal, color,
texture coordinate and point size arrays.

`glGetFixedv` gives state as fixed-point values. A value that does not
fit in a `GLfixed` becomes the largest or the smallest `GLfixed`.

### The OES extensions

| Extension | Notes |
| --- | --- |
| `GL_OES_fixed_point`, `GL_OES_byte_coordinates` | The fixed-point functions. |
| `GL_OES_single_precision` | `glClearDepthf`, `glDepthRangef`, `glFrustumf`, `glOrthof`, `glClipPlanef`, `glGetClipPlanef`. |
| `GL_OES_point_size_array` | `glPointSizePointerOES`, `GL_POINT_SIZE_ARRAY_OES`. A vertex program ignores the array. |
| `GL_OES_point_sprite` | The point sprites of OpenGL 2.0. |
| `GL_OES_compressed_paletted_texture` | The 10 `GL_PALETTE*_OES` formats. Refer to "Paletted textures". |
| `GL_OES_draw_texture` | `glDrawTex*OES` and `GL_TEXTURE_CROP_RECT_OES`. Refer to "Texture rectangles". |
| `GL_OES_matrix_get` | `GL_*_MATRIX_FLOAT_AS_INT_BITS_OES`. |
| `GL_OES_query_matrix` | `glQueryMatrixxOES`. All exponents are 0. |
| `GL_OES_read_format` | `GL_RGBA` and `GL_UNSIGNED_BYTE`. |
| `GL_OES_framebuffer_object`, `GL_OES_mapbuffer`, `GL_OES_blend_*` | The `OES` names of the OpenGL functions. |

### Paletted textures

`glCompressedTexImage2D` with a `GL_PALETTE*_OES` format reads the
palette and then the indices. A level of 0 gives one level. A level of
-n gives the levels 0 to n, one after the other. A 4-bit index is in
the high 4 bits of the byte first. The data must have the correct
size, or the function gives `GL_INVALID_VALUE`. The texture keeps the
colors, not the indices, thus `glCompressedTexSubImage2D` gives
`GL_INVALID_OPERATION` for these formats.

### Texture rectangles

`glDrawTex*OES(x, y, z, width, height)` draws a rectangle of window
pixels. `z` is mapped through the depth range. Each texture unit that
is on gets the coordinates of its crop rectangle
(`GL_TEXTURE_CROP_RECT_OES`). The matrices, the lighting and the
texture coordinate generation do not apply. The color is the current
color. The fragment operations (texture environment, fog, depth test,
blending) apply as for a triangle.

## OpenGL ES 2.0

### Functions

OpenGL ES 2.0 is a part of OpenGL 2.0 with some functions that OpenGL
2.0 does not have. softgl adds these functions to all contexts
(`GL_ARB_ES2_compatibility`):

- `glGetShaderPrecisionFormat` gives a range of 2^127 and a precision
  of 23 bits for each float precision: a float has 32 bits. For each
  int precision, it gives a range of 31 and 30 (-2^31 to 2^31 - 1) and
  a precision of 0: an int has 32 bits.
- `glReleaseShaderCompiler` does nothing.
- `glShaderBinary` gives `GL_INVALID_ENUM`, because softgl has no shader
  binary formats (`GL_NUM_SHADER_BINARY_FORMATS` is 0).
- `glClearDepthf` and `glDepthRangef`.
- The framebuffer functions with no suffix, for example
  `glGenFramebuffers`. They are the functions of
  `GL_EXT_framebuffer_object`.

`GL_MAX_VERTEX_UNIFORM_VECTORS` and `GL_MAX_FRAGMENT_UNIFORM_VECTORS`
are 512, and `GL_MAX_VARYING_VECTORS` is 8. A generic attribute array
can have the type `GL_FIXED` or `GL_HALF_FLOAT_OES`.

### GLSL ES 1.00

A shader of an OpenGL ES 2.0 context is GLSL ES 1.00. `#version 100`
is permitted, and other versions are errors. In an OpenGL context,
`#version 100` makes a shader GLSL ES 1.00, and a shader with no
`#version` is GLSL 1.10.

A GLSL ES 1.00 shader has these differences:

- The precision qualifiers `lowp`, `mediump` and `highp` are permitted
  before a type, and `precision highp float;` sets a default
  precision. They change nothing.
- The macros `GL_ES`, `GL_FRAGMENT_PRECISION_HIGH` and
  `GL_OES_standard_derivatives` are 1, and `__VERSION__` is 100.
- `#extension GL_OES_standard_derivatives : require` is permitted.
  `dFdx`, `dFdy` and `fwidth` are always available.
- The constants `gl_MaxVertexUniformVectors`,
  `gl_MaxFragmentUniformVectors` and `gl_MaxVaryingVectors` give the
  limits in vectors.

softgl does not make the limits of GLSL ES into errors. For example,
the built-in uniforms of OpenGL (such as `gl_ModelViewMatrix`) and the
implicit conversions of GLSL 1.20 are available in a GLSL ES shader.

### Extensions

| Extension | Notes |
| --- | --- |
| `GL_OES_vertex_array_object` | The `OES` names of the vertex array object functions. |
| `GL_OES_vertex_half_float` | `GL_HALF_FLOAT_OES` attributes. |
| `GL_OES_standard_derivatives`, `GL_OES_fragment_precision_high` | Refer to "GLSL ES 1.00". |
| `GL_OES_mapbuffer`, `GL_OES_element_index_uint`, `GL_OES_texture_npot`, `GL_OES_depth_texture` | The OpenGL features. |
| `GL_OES_rgb8_rgba8`, `GL_OES_depth24`, `GL_OES_stencil8` | Renderbuffer formats. |
| `GL_EXT_texture_filter_anisotropic`, `GL_EXT_blend_minmax`, `GL_EXT_texture_compression_dxt1`, `GL_EXT_multi_draw_arrays` | The OpenGL features. |
| `GL_OES_get_program_binary` | Refer to "Program binaries". |
| `GL_EXT_texture_storage` | `glTexStorage2DEXT`. Refer to "OpenGL SC 2.0". |
| `GL_KHR_robustness` | The `KHR` names of the robust functions. Refer to "OpenGL SC 2.0". |

### Program binaries

`glGetProgramBinary` (also `glGetProgramBinaryOES`) gives the binary of
the last link of a program that succeeded. `glProgramBinary` makes a
program from a binary. The only format is `SGL_PROGRAM_BINARY_FORMAT`
(in `softgl.h`).

The binary keeps the text of the shaders and the attribute bindings of
the link, not the instructions. Thus `glProgramBinary` compiles and
links the text again, and a binary operates with each version of
softgl. A binary is a list of 32-bit values in the byte order of the
system:

1. The value `0x424C4753` (the bytes "SGLB" on a little-endian system)
   and the version of the format, 1.
2. The number of attribute bindings. For each binding: its index, the
   length of its name, and the name.
3. The number of shaders. For each shader: its stage (0 for a vertex
   shader, 1 for a fragment shader), 1 for GLSL ES 1.00 or 0 for GLSL,
   the length of its text, and the text.

Each name and each text has zeros after it to make its length a
multiple of 4 bytes. A tool can write a binary from shader text in this
format, as `tests/sc2.c` does. A binary that is not correct makes the
link fail (`GL_LINK_STATUS` is false), with a message in the info log.

## OpenGL ES 1.0

OpenGL ES 1.1 contains all of OpenGL ES 1.0, thus an OpenGL ES 1.0
program operates in an OpenGL ES 1.1 context. `<GLES/gl.h>` defines
`GL_VERSION_ES_CM_1_0` and `GL_VERSION_ES_CL_1_0`.

## OpenGL SC 1.0

OpenGL SC 1.0 is a part of OpenGL 1.3 with the float functions of
`GL_OES_single_precision` and with `GL_EXT_paletted_texture`. It also
has `glBegin`, display lists, `glBitmap` and `glDrawPixels`, which
OpenGL ES does not have. `<GLSC/gl.h>` declares only the functions of
OpenGL SC 1.0. The extension string is
`GL_EXT_paletted_texture GL_EXT_shared_texture_palette`.

softgl does not make the limits of OpenGL SC 1.0 into errors. For
example, `glEnable(GL_FOG)` operates in an OpenGL SC context.

## OpenGL SC 2.0

OpenGL SC 2.0 is a part of OpenGL ES 2.0 with no shader compiler. A
program comes from a binary of `glProgramBinary`: refer to "Program
binaries". `<GLSC2/glsc2.h>` declares only the functions of OpenGL SC
2.0. These functions are in all contexts:

- `glTexStorage2D` makes all the levels of a 2D texture or a cube map,
  with no texels. The format must have a size (for example
  `GL_RGBA8`). After this, `glTexImage2D`, `glCopyTexImage2D` and
  `glCompressedTexImage2D` give `GL_INVALID_OPERATION` for the texture.
  `glTexSubImage2D` changes the texels. `GL_TEXTURE_IMMUTABLE_FORMAT`
  is true, and `GL_TEXTURE_IMMUTABLE_LEVELS` is the number of levels.
- `glReadnPixels` and `glGetnUniformfv` and `glGetnUniformiv` give
  `GL_INVALID_OPERATION` when the values do not fit in `bufSize` bytes.
- `glGetGraphicsResetStatus` always gives `GL_NO_ERROR`, because a
  software context is not lost.

The `GL_R8` and `GL_RG8` formats of OpenGL SC 2.0 are the R and RG
formats of OpenGL 3.0. Refer to "R and RG textures" in
[software-opengl.md](software-opengl.md). The shader functions
of OpenGL ES 2.0 (for example `glCompileShader`) also operate in an
OpenGL SC 2.0 context.

## EGL 1.4

### The display and the configs

There is one display, `eglGetDisplay(EGL_DEFAULT_DISPLAY)`. It has
four configs:

| Config | Color | Depth and stencil | Samples |
| --- | --- | --- | --- |
| 1 | RGBA 8888 | Yes | 0 |
| 2 | RGBA 8888 | No | 0 |
| 3 | RGB 888 | Yes | 0 |
| 4 | RGBA 8888 | Yes | 4 |

All configs can make OpenGL ES 1.1, OpenGL ES 2.0 and OpenGL contexts
(`EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_BIT`) and window and pbuffer surfaces.
`eglChooseConfig` obeys the match and sort rules of EGL 1.4.

### Surfaces

A surface is memory of `0xAARRGGBB` pixels. The context draws into the
memory. softgl has no native windows, thus the native window type
(`EGLNativeWindowType`) is a pointer to `struct sgl_egl_window` (in
`softgl.h`):

    struct sgl_egl_window {
      int width, height;
      void (*present)(struct sgl_egl_window *win, const void *pixels, long rowpixels);
      void *user;
    };

The program sets the size and the present function. `eglSwapBuffers`
calls `present` with the pixels of the surface, and the program copies
them to the screen. Then, if the program changed `width` or `height`,
the surface takes the new size. The swap does not change the pixels,
thus `EGL_SWAP_BEHAVIOR` is `EGL_BUFFER_PRESERVED`. After a change of
size, the pixels are black.

`eglCreatePbufferSurface` makes a surface of `EGL_WIDTH` x
`EGL_HEIGHT` pixels, 16384 at most. softgl has no native pixmaps, thus
`eglCreatePixmapSurface` and `eglCopyBuffers` give
`EGL_BAD_NATIVE_PIXMAP`.

### Contexts

`eglBindAPI(EGL_OPENGL_ES_API)` (the default) makes OpenGL ES
contexts. `EGL_CONTEXT_CLIENT_VERSION` is 1 (the default) or 2. All
configs have `EGL_OPENGL_ES2_BIT`. `eglBindAPI(EGL_OPENGL_API)`
makes OpenGL 3.0 contexts. A context of config 4 has 4 samples for
each pixel (`sgl_set_samples`).

The read surface must be the draw surface or a surface of the same
config. The reads come from the draw surface.

`eglGetProcAddress` gives each function of the library, also the
OpenGL and OpenGL ES functions.

The current context, surfaces, API and error are kept for each thread.

## Tests

- `tests/es1.c`: the OpenGL ES 1.1 features through the OpenGL headers.
- `tests/es2.c`: OpenGL ES 2.0 and GLSL ES 1.00 through
  `<GLES2/gl2ext.h>` and `<EGL/egl.h>` only.
- `tests/egl.c`: EGL 1.4 through `<EGL/egl.h>` and `<GLES/glext.h>`
  only.
- `tests/sc1.c`: the OpenGL SC 1.0 context through `<GLSC/gl.h>` only.
- `tests/sc2.c`: the OpenGL SC 2.0 context through `<GLSC2/glsc2.h>`
  only.
