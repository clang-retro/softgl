# OpenGL ES, OpenGL SC and EGL

softgl gives three APIs in addition to OpenGL: OpenGL ES 1.1 (also for
OpenGL ES 1.0 programs), OpenGL SC 1.0 and EGL 1.4. All of them use
the same renderer and the same library, `libsoftgl.a`. This document
tells how to make the contexts, which headers to use, and the limits.

## Contexts

| API | Function | `GL_VERSION` |
| --- | --- | --- |
| OpenGL 2.1 | `sgl_create_context(share)` | `2.1.0` |
| OpenGL ES 1.1 | `sgl_create_es_context(share, 1)` | `OpenGL ES-CM 1.1` |
| OpenGL SC 1.0 | `sgl_create_sc_context(share, 1)` | `OpenGL SC 1.0` |

The API of a context sets only the strings of `glGetString` and
`glGetStringi`: the version, the extensions and the shading language
version. All the functions of the library operate in each context.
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
| `<GLSC/gl.h>` | The OpenGL SC 1.0 types, tokens and functions, and `GL_EXT_paletted_texture`. |
| `<EGL/egl.h>`, `<EGL/eglplatform.h>` | EGL 1.4. |
| `<KHR/khrplatform.h>` | The types of fixed size of the Khronos headers. |

Do not include `<GLES/gl.h>` or `<GLSC/gl.h>` together with
`<GL/gl.h>` in one file. `<GL/glext.h>` also has the OpenGL ES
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

All configs can make OpenGL ES and OpenGL contexts
(`EGL_OPENGL_ES_BIT | EGL_OPENGL_BIT`) and window and pbuffer surfaces.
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
contexts. `EGL_CONTEXT_CLIENT_VERSION` must be 1. `eglBindAPI(EGL_OPENGL_API)`
makes OpenGL 2.1 contexts. A context of config 4 has 4 samples for
each pixel (`sgl_set_samples`).

The read surface must be the draw surface or a surface of the same
config. The reads come from the draw surface.

`eglGetProcAddress` gives each function of the library, also the
OpenGL and OpenGL ES functions.

The current context, surfaces, API and error are kept for each thread.

## Tests

- `tests/es1.c`: the OpenGL ES 1.1 features through the OpenGL headers.
- `tests/egl.c`: EGL 1.4 through `<EGL/egl.h>` and `<GLES/glext.h>`
  only.
- `tests/sc1.c`: the OpenGL SC 1.0 context through `<GLSC/gl.h>` only.
