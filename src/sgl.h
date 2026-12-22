/* sgl.h - the internal state of the software OpenGL (softgl).
 *
 * The renderer is the generic implementation of OpenGL 1.1, as GDI
 * Generic is on Windows. It draws into a buffer in memory that the
 * window system gives (see softgl.h). All the arithmetic of the geometry
 * is in float. The rasterizer steps in integers (16.16 fixed point).
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef SGL_H
#define SGL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "softgl.h"

#ifndef APIENTRY
#define APIENTRY
#endif

/* The names of GL_EXT_paletted_texture, when the headers do not have
 * them. */
#ifndef GL_COLOR_TABLE_FORMAT_EXT
#define GL_COLOR_TABLE_FORMAT_EXT 0x80D8
#define GL_COLOR_TABLE_WIDTH_EXT 0x80D9
#define GL_COLOR_TABLE_RED_SIZE_EXT 0x80DA
#define GL_COLOR_TABLE_GREEN_SIZE_EXT 0x80DB
#define GL_COLOR_TABLE_BLUE_SIZE_EXT 0x80DC
#define GL_COLOR_TABLE_ALPHA_SIZE_EXT 0x80DD
#define GL_COLOR_TABLE_LUMINANCE_SIZE_EXT 0x80DE
#define GL_COLOR_TABLE_INTENSITY_SIZE_EXT 0x80DF
#endif
#ifndef GL_COLOR_INDEX1_EXT
#define GL_COLOR_INDEX1_EXT 0x80E2
#define GL_COLOR_INDEX2_EXT 0x80E3
#define GL_COLOR_INDEX4_EXT 0x80E4
#define GL_COLOR_INDEX8_EXT 0x80E5
#define GL_COLOR_INDEX12_EXT 0x80E6
#define GL_COLOR_INDEX16_EXT 0x80E7
#endif

/* Asks the compiler to inline a function in each caller (a function of
 * the inner loop that has more than one caller). */
#if defined(__GNUC__) || defined(__clang__)
#define SGL_ALWAYS_INLINE inline __attribute__((always_inline))
#else
#define SGL_ALWAYS_INLINE inline
#endif

/* Asks the compiler to keep a function that is not of the usual path
 * out of its callers, so that it does not make the inner loop bigger. */
#if defined(__GNUC__) || defined(__clang__)
#define SGL_NOINLINE __attribute__((noinline))
#else
#define SGL_NOINLINE
#endif

/* A thread-local variable on systems with threads. The classic Mac OS,
 * AmigaOS, Atari TOS and OS-9 (the CD-i) have no thread-local storage: there, one
 * context is current for the whole program. */
#if defined(macintosh) || defined(__MSDOS__) || defined(__amigaos__) || defined(__TOS__) || \
    defined(__OS9__) || defined(SGL_NO_TLS)
#define SGL_THREAD
#else
#define SGL_THREAD _Thread_local
#endif

/* The size of the depth buffer elements: 16 bits on the 68k and other
 * small machines, 32 bits elsewhere. */
#ifndef SGL_DEPTH_BITS
#if defined(__m68k__) || defined(__MSDOS__) || defined(__i86__)
#define SGL_DEPTH_BITS 16
#else
#define SGL_DEPTH_BITS 32
#endif
#endif
#if SGL_DEPTH_BITS == 16
typedef uint16_t sgl_depth_t;
#define SGL_DEPTH_SHIFT 15 /* from the 31-bit z of the rasterizer */
#else
typedef uint32_t sgl_depth_t;
#define SGL_DEPTH_SHIFT 0
#endif
/* Multiplies two values that fit in 16 bits with sign. The 68000 has
 * no 32-bit multiply: this is one muls instruction there, not a call to
 * the runtime library. */
#define SGL_MUL16(a, b) ((int32_t)(int16_t)(a) * (int32_t)(int16_t)(b))

/* The value of sgl_context.prim outside glBegin and glEnd. GL_NONE is
 * not correct: it is the same value as GL_POINTS. */
#define SGL_NO_PRIM 0xFFFFu

/* The z of the rasterizer: [0, 1] is [0, SGL_Z_MAX]. */
#define SGL_Z_MAX 0x7FFFFFFF

/* The limits. */
#define SGL_MAX_SIZE 32767 /* the width and height of a buffer */
#define SGL_MAX_LIGHTS 8
#define SGL_MAX_CLIP_PLANES 6
#define SGL_MODELVIEW_DEPTH 32
#define SGL_PROJECTION_DEPTH 4
#define SGL_TEXTURE_DEPTH 4
#define SGL_ATTRIB_DEPTH 16
#define SGL_NAME_DEPTH 64
#define SGL_LIST_DEPTH 64
#define SGL_MAX_TEXTURE_LEVELS 11
#define SGL_MAX_TEXTURE_SIZE 1024
/* GL_MAX_RENDERBUFFER_SIZE_EXT: the largest side of a renderbuffer. */
#define SGL_MAX_RENDERBUFFER_SIZE 4096
/* The largest face of a cube map and the largest 3D texture. They are
 * limits only: softgl uses memory only for the textures that a program
 * makes. 6 faces of 1024 x 1024 texels are 24 MB, and 256 x 256 x 256
 * texels are 64 MB. The 68k and other small machines have 256 (1.5 MB)
 * and 64 (1 MB). */
#if defined(__m68k__) || defined(__MSDOS__) || defined(__i86__)
#define SGL_SMALL_TEXTURE_LIMITS 1
#endif
#ifndef SGL_MAX_CUBE_MAP_SIZE
#ifdef SGL_SMALL_TEXTURE_LIMITS
#define SGL_MAX_CUBE_MAP_SIZE 256
#else
#define SGL_MAX_CUBE_MAP_SIZE 1024
#endif
#endif
/* The most layers of an array texture (GL_MAX_ARRAY_TEXTURE_LAYERS). */
#ifndef SGL_MAX_ARRAY_TEXTURE_LAYERS
#define SGL_MAX_ARRAY_TEXTURE_LAYERS 256
#endif
#ifndef SGL_MAX_3D_TEXTURE_SIZE
#ifdef SGL_SMALL_TEXTURE_LIMITS
#define SGL_MAX_3D_TEXTURE_SIZE 64
#else
#define SGL_MAX_3D_TEXTURE_SIZE 256
#endif
#endif
#define SGL_MAX_EVAL_ORDER 16
#define SGL_MAX_LOD_BIAS 11.0f /* GL_MAX_TEXTURE_LOD_BIAS: the levels of a mipmap */
#define SGL_MAX_ANISOTROPY 16 /* GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: the samples of the filter */
#define SGL_MAX_POINT_SIZE 64.0f
/* The largest depth of a texel of a depth texture (30 bits). */
#define SGL_TEX_DEPTH_MAX 0x3FFFFFFFu
/* The ARB vertex and fragment programs (program.c). */
#define SGL_MAX_VERTEX_ATTRIBS 16
#define SGL_MAX_PROGRAM_ENV 96
#define SGL_MAX_PROGRAM_LOCAL 96
#define SGL_MAX_PROGRAM_TEMPS 32
#define SGL_MAX_PROGRAM_PARAMS 256
#define SGL_MAX_PROGRAM_INSTRUCTIONS 1024
#define SGL_MAX_PROGRAM_MATRICES 8
/* GLSL (glslgen.c): the temporaries of the interpreter for one run, the
 * samplers of a program and the varying vectors of a vertex. Each
 * varying costs 16 bytes in each vertex. */
#define SGL_MAX_RUN_TEMPS 128
#define SGL_MAX_SAMPLERS 16
#ifndef SGL_MAX_VARYINGS
#define SGL_MAX_VARYINGS 8
#endif
#if SGL_MAX_VARYINGS < 1 || SGL_MAX_TEXTURE_UNITS + SGL_MAX_VARYINGS > 24
#error "SGL_MAX_VARYINGS must be 1 or more, and SGL_MAX_TEXTURE_UNITS + SGL_MAX_VARYINGS 24 or less"
#endif
/* The samples of each pixel with multisample (GL_SAMPLES). */
#define SGL_MS_SAMPLES 4
/* The color outputs of a fragment (OpenGL 2.0 glDrawBuffers), and the
 * color attachments of a framebuffer object. */
#ifndef SGL_MAX_DRAW_BUFFERS
#define SGL_MAX_DRAW_BUFFERS 4
#endif
#if SGL_MAX_DRAW_BUFFERS < 1 || SGL_MAX_DRAW_BUFFERS > 16
#error "SGL_MAX_DRAW_BUFFERS must be 1 to 16"
#endif
#define SGL_PROGRAM_MATRIX_DEPTH 4
#define SGL_SHINE_TABLE 256
#define SGL_SHINE_CACHE 4
/* The texture units (GL_ARB_multitexture). Each unit costs memory in
 * each vertex and time in each textured pixel: a build for a small
 * machine can set 1. */
#ifndef SGL_MAX_TEXTURE_UNITS
#define SGL_MAX_TEXTURE_UNITS 8
#endif
#if SGL_MAX_TEXTURE_UNITS < 1 || SGL_MAX_TEXTURE_UNITS > 32
#error "SGL_MAX_TEXTURE_UNITS must be 1 to 32"
#endif

/* One argument of a command in a display list. */
typedef union sgl_cell {
  GLfloat f;
  GLint i;
  GLuint u;
  GLdouble d;
  void *p;
  void (*fn)(const union sgl_cell *);
} sgl_cell;

/* An extension function by name. */
struct sgl_proc {
  const char *name;
  void (*fn)(void);
};

#include "dispatch.h"

/* A 4 x 4 matrix, in column order as OpenGL keeps it. */
typedef struct sgl_matrix {
  GLfloat m[16];
} sgl_matrix;

/* A stack of matrices. */
typedef struct sgl_stack {
  sgl_matrix *top;
  sgl_matrix *base;
  int depth, max;
} sgl_stack;

/* A vertex after transformation and lighting. */
typedef struct sgl_vertex {
  GLfloat clip[4];     /* clip coordinates */
  GLfloat win[4];      /* window x, y and z (0 to 1), and 1 / w */
  GLfloat color[2][4]; /* front and back color, 0 to 1 */
  GLfloat tex[SGL_MAX_TEXTURE_UNITS][4]; /* texture coordinates of each unit,
                                          * after the texture matrix */
  GLfloat spec[2][3];  /* front and back secondary color (the separate
                        * specular color), 0 to 1 */
  GLfloat fog;         /* fog factor: 1 is no fog */
  GLfloat fogc;        /* a fragment program: the fog coordinate (result.fogcoord) */
  GLfloat psize;       /* a vertex program: the point size (result.pointsize) */
  GLfloat var[SGL_MAX_VARYINGS][4]; /* GLSL: the varying vectors */
  GLfloat eye[4];      /* eye coordinates (for clipping by the user planes) */
  GLfloat cdist[SGL_MAX_CLIP_PLANES]; /* GLSL 1.30: gl_ClipDistance */
  unsigned clipmask;   /* the planes that it is outside of */
  GLboolean edge;      /* the edge flag */
} sgl_vertex;

/* A light. */
typedef struct sgl_light {
  GLfloat ambient[4], diffuse[4], specular[4];
  GLfloat position[4];     /* in eye coordinates */
  GLfloat spot_dir[3];     /* in eye coordinates */
  GLfloat spot_exponent, spot_cutoff;
  GLfloat attenuation[3];  /* constant, linear, quadratic */
  /* Computed when the light is changed: */
  GLfloat cos_cutoff;
  GLfloat vp_unit[3];      /* the unit direction of a directional light */
  GLfloat half_inf[3];     /* the half vector for an infinite viewer */
} sgl_light;

/* The stencil test of one face. */
typedef struct sgl_stencil_face {
  GLenum func, fail, zfail, zpass;
  GLint ref;
  GLuint mask, writemask;
} sgl_stencil_face;

/* A material (one side). */
typedef struct sgl_material {
  GLfloat ambient[4], diffuse[4], specular[4], emission[4];
  GLfloat shininess;
  GLfloat indexes[3];      /* ambient, diffuse and specular color indices */
  /* Tables of x^shininess for x in [0, 1], for the last shininess
   * values: a program that changes between a few materials does not
   * compute a table again. */
  GLfloat shine_table[SGL_SHINE_CACHE][SGL_SHINE_TABLE + 1];
  GLfloat shine_of[SGL_SHINE_CACHE]; /* the shininess of each table */
  int shine_cur;           /* the table of the current shininess */
  int shine_next;          /* the table to replace next */
} sgl_material;

/* One level of a texture image. The texels are 0xAARRGGBB. */
typedef struct sgl_level {
  uint32_t *texels;
  uint8_t *indices;        /* for a paletted texture: the indices */
  int width, height, depth; /* depth is 1 for a 1D or 2D texture */
  int wlog, hlog, dlog;    /* log2 of the size, or -1 */
  GLenum internal;         /* the internal format that was asked for */
  GLenum base;             /* GL_RGBA, GL_RGB, GL_ALPHA, GL_LUMINANCE, ... */
  uint8_t *compressed;     /* an S3TC level: the blocks as given, for glGetCompressedTexImage */
  size_t compressed_size;
  GLint border;
  /* A 1D or 2D level with a border: all its texels with the border
   * ((width + 2) x (height + 2), or (width + 2) x 1 for 1D), or NULL. */
  uint32_t *bordered;
  /* A depth-stencil level (OpenGL 3.0): the stencil value of each texel,
   * or NULL. The depths are in texels. */
  uint8_t *stencil;
  /* A float or integer level (OpenGL 3.0, texwide.c): 4 words (R, G, B,
   * A) for each texel, floats or integers by the format, or NULL. The
   * texels are then the values clamped to 8 bits. */
  uint32_t *wide;
} sgl_level;

/* A texture format with float or integer texels (texwide.c). */
typedef struct sgl_wide_format {
  GLenum internal, base;
  GLenum type;             /* GL_FLOAT, GL_HALF_FLOAT, GL_R11F_G11F_B10F, GL_RGB9_E5, GL_INT or GL_UNSIGNED_INT */
  int bits;                /* the bits of a component, 0 for a packed float format */
} sgl_wide_format;

/* A float or integer color buffer (OpenGL 3.0): the format, and the
 * values (4 words for each pixel) in the layout of the 8-bit buffer
 * (rowpixels in pixels; see sgl_context.color). */
typedef struct sgl_wide_draw {
  const sgl_wide_format *f;
  uint32_t *wide;
  long rowpixels;
} sgl_wide_draw;

/* A texture object. */
typedef struct sgl_texture {
  GLuint name;
  int refs;
  GLenum target;
  sgl_level level[SGL_MAX_TEXTURE_LEVELS]; /* a cube map: the face +X */
  /* A cube map: the faces -X, +Y, -Y, +Z and -Z, or NULL. */
  sgl_level (*faces)[SGL_MAX_TEXTURE_LEVELS];
  GLenum min_filter, mag_filter, wrap_s, wrap_t, wrap_r;
  GLfloat border_color[4];
  GLint base_level, max_level; /* OpenGL 1.2: the levels that are used */
  GLfloat min_lod, max_lod;
  GLfloat priority;
  GLfloat lod_bias;        /* OpenGL 1.4: GL_TEXTURE_LOD_BIAS of the texture */
  GLfloat max_anisotropy;  /* GL_TEXTURE_MAX_ANISOTROPY_EXT: 1 is no anisotropic filter */
  GLint crop[4];           /* GL_OES_draw_texture: the crop rectangle (u, v, width, height) */
  GLint immutable_levels;  /* glTexStorage2D: the levels of an immutable texture, else 0 */
  GLboolean generate_mipmap; /* OpenGL 1.4: GL_GENERATE_MIPMAP */
  GLenum compare_mode, compare_func, depth_mode; /* OpenGL 1.4: depth textures */
  uint32_t palette[256];   /* GL_EXT_paletted_texture */
  int palette_size;
  GLenum palette_format;
  /* The palette that the texels of the indices show: 0 for the palette
   * of the texture, else the serial of the shared palette
   * (GL_EXT_shared_texture_palette). */
  unsigned long palette_shown;
  int complete;            /* all the mipmap levels from base_level are there */
  unsigned long id;        /* for a back end: unique to the object, 0 until it is asked */
  unsigned long serial;    /* for a back end: changes with each change of the texture */
  struct sgl_texture *next;
} sgl_texture;

/* A buffer object (OpenGL 1.5). The name table of the shared objects
 * and each binding hold a reference: the buffer is freed when the last
 * one lets go of it. */
typedef struct sgl_buffer {
  GLuint name;
  int refs;
  uint8_t *data;
  size_t size;
  GLenum usage, access;
  GLboolean mapped;
  /* OpenGL 3.0 (glMapBufferRange): the range and the GL_MAP_* bits of
   * the map. glMapBuffer maps all of the buffer. */
  size_t map_offset, map_length;
  GLbitfield map_flags;
  struct sgl_buffer *next;
} sgl_buffer;

/* An occlusion query object (OpenGL 1.5): the samples that passed the
 * depth test while it was active. Each context has its own. */
typedef struct sgl_query {
  GLuint name;
  GLenum target;           /* the target of the first glBeginQuery, or 0 */
  GLuint result;
  struct sgl_query *next;
} sgl_query;

/* The limits of transform feedback (OpenGL 3.0): the buffers of
 * GL_SEPARATE_ATTRIBS, the components of each separate varying, and
 * all the components of GL_INTERLEAVED_ATTRIBS. */
#define SGL_MAX_XFB_BUFFERS 4
#define SGL_MAX_XFB_SEPARATE_COMPONENTS 4
#define SGL_MAX_XFB_INTERLEAVED_COMPONENTS 64

/* A varying that transform feedback captures (OpenGL 3.0), from the
 * link of a GLSL program: its name, GL type and array size, and the
 * output registers of the vertex program: nregs registers from reg,
 * with comps components (from x) of each. */
typedef struct sgl_xfb_varying {
  char *name;
  GLenum type;
  int size;
  int reg, nregs, comps;
} sgl_xfb_varying;

/* A binding point of transform feedback (OpenGL 3.0): the buffer, and
 * the range of glBindBufferRange (size 0 for glBindBufferBase: all of
 * the buffer from offset). */
typedef struct sgl_xfb_binding {
  sgl_buffer *buf;
  size_t offset, size;
} sgl_xfb_binding;

/* The state of transform feedback (OpenGL 3.0, xfb.c). */
typedef struct sgl_xfb {
  sgl_buffer *generic;     /* GL_TRANSFORM_FEEDBACK_BUFFER of glBindBuffer */
  sgl_xfb_binding bind[SGL_MAX_XFB_BUFFERS];
  int active;              /* between glBeginTransformFeedback and glEnd... */
  GLenum mode;             /* GL_POINTS, GL_LINES or GL_TRIANGLES */
  /* While active: the varyings of the program, the floats of each
   * vertex, the number of buffers, and the next byte and the end of
   * each buffer. */
  const sgl_xfb_varying *vars;
  int nvars, separate, floats, nbufs;
  size_t at[SGL_MAX_XFB_BUFFERS], end[SGL_MAX_XFB_BUFFERS];
  /* The captured floats of each vertex of the primitive (cap vertices). */
  GLfloat *rec;
  int cap;
} sgl_xfb;

/* A command of a display list. */
typedef struct sgl_node {
  struct sgl_node *next;
  int op;
  int count;
  sgl_cell *args;          /* count cells */
  void *data;              /* memory that the node owns, or NULL */
} sgl_node;

/* A display list. */
typedef struct sgl_list {
  GLuint name;
  sgl_node *first, *last;
  struct sgl_list *next;
} sgl_list;

/* The objects that contexts can share (wglShareLists): display lists
 * and texture objects. */
typedef struct sgl_shared {
  int refs;
  sgl_list *lists[64];       /* a hash table by name */
  sgl_texture *textures[64]; /* a hash table by name */
  sgl_buffer *buffers[64];   /* a hash table by name (OpenGL 1.5) */
  struct sgl_program *programs[64]; /* a hash table by name (program.c) */
  struct sgl_renderbuffer *renderbuffers[64]; /* a hash table by name (fbo.c) */
  struct sgl_atifs *ati_shaders;    /* a list (atifs.c) */
  struct sgl_glsl_obj *glsl[64];    /* the GLSL shaders and programs, a hash table by name (shader.c) */
  GLuint next_list, next_texture, next_buffer, next_program, next_renderbuffer, next_glsl;
} sgl_shared;

/* GL_EXT_framebuffer_object (fbo.c). */
typedef struct sgl_renderbuffer sgl_renderbuffer;
typedef struct sgl_framebuffer sgl_framebuffer;

/* The buffers of the window, which the context keeps while a
 * framebuffer object is bound. */
typedef struct sgl_surface {
  uint32_t *color;
  long rowpixels;
  int width, height;
  sgl_depth_t *depth;
  uint8_t *stencil;
  GLfloat *accum;
  size_t depth_size;
  const struct sgl_backend *be;
  void *be_user;
  GLenum draw_buffers[SGL_MAX_DRAW_BUFFERS], read_buffer;
  /* sgl_set_color_buffers: the color buffers after buffer 0. */
  uint32_t *mrt_color[SGL_MAX_DRAW_BUFFERS];
  long mrt_rowpixels[SGL_MAX_DRAW_BUFFERS];
  int mrt;
  uint32_t *ms_color;      /* the colors of the samples of multisample */
} sgl_surface;

/* A map of an evaluator. */
typedef struct sgl_map {
  int order_u, order_v;
  GLfloat u1, u2, v1, v2;
  int k;                   /* the number of values in each point */
  GLfloat *points;         /* order_u * order_v * k values */
} sgl_map;

/* The capabilities of each texture unit, in the order of their bits. */
enum sgl_unit_cap {
  SGL_U_TEXTURE_1D, SGL_U_TEXTURE_2D, SGL_U_GEN_S, SGL_U_GEN_T, SGL_U_GEN_R, SGL_U_GEN_Q,
  SGL_U_TEXTURE_3D, SGL_U_TEXTURE_CUBE_MAP, SGL_U_TEXTURE_RECTANGLE, SGL_UNIT_CAP_COUNT
};

/* The bits of the enables, by capability. */
enum sgl_cap {
  SGL_ALPHA_TEST, SGL_AUTO_NORMAL, SGL_BLEND, SGL_COLOR_MATERIAL,
  SGL_CULL_FACE, SGL_DEPTH_TEST, SGL_DITHER, SGL_FOG, SGL_LIGHTING,
  SGL_LINE_SMOOTH, SGL_LINE_STIPPLE, SGL_COLOR_LOGIC_OP, SGL_NORMALIZE,
  SGL_POINT_SMOOTH, SGL_POLYGON_SMOOTH, SGL_POLYGON_STIPPLE,
  SGL_SCISSOR_TEST, SGL_STENCIL_TEST, SGL_POLYGON_OFFSET_FILL, SGL_POLYGON_OFFSET_LINE,
  SGL_POLYGON_OFFSET_POINT, SGL_MAP1_VERTEX_3, SGL_MAP1_VERTEX_4,
  SGL_MAP1_NORMAL, SGL_MAP1_COLOR_4, SGL_MAP1_TEXTURE_COORD_1,
  SGL_MAP1_TEXTURE_COORD_2, SGL_MAP1_TEXTURE_COORD_3,
  SGL_MAP1_TEXTURE_COORD_4, SGL_MAP1_INDEX, SGL_MAP2_VERTEX_3,
  SGL_MAP2_VERTEX_4, SGL_MAP2_NORMAL, SGL_MAP2_COLOR_4,
  SGL_MAP2_TEXTURE_COORD_1, SGL_MAP2_TEXTURE_COORD_2,
  SGL_MAP2_TEXTURE_COORD_3, SGL_MAP2_TEXTURE_COORD_4, SGL_MAP2_INDEX,
  SGL_INDEX_LOGIC_OP, SGL_RESCALE_NORMAL,
  SGL_MULTISAMPLE, SGL_SAMPLE_ALPHA_TO_COVERAGE, SGL_SAMPLE_ALPHA_TO_ONE, SGL_SAMPLE_COVERAGE,
  SGL_COLOR_SUM,
  SGL_SHARED_TEXTURE_PALETTE, /* GL_EXT_shared_texture_palette */
  SGL_STENCIL_TEST_TWO_SIDE, /* GL_EXT_stencil_two_side */
  SGL_POINT_SPRITE, /* GL_ARB_point_sprite */
  /* GL_ARB_vertex_program and GL_ARB_fragment_program. */
  SGL_VERTEX_PROGRAM, SGL_FRAGMENT_PROGRAM, SGL_VERTEX_PROGRAM_POINT_SIZE,
  SGL_VERTEX_PROGRAM_TWO_SIDE,
  /* GL_NV_register_combiners, GL_NV_register_combiners2 and
   * GL_ATI_fragment_shader. */
  SGL_REGISTER_COMBINERS, SGL_PER_STAGE_CONSTANTS, SGL_FRAGMENT_SHADER_ATI,
  SGL_FRAMEBUFFER_SRGB, /* GL_EXT_framebuffer_sRGB */
  SGL_RASTERIZER_DISCARD, /* OpenGL 3.0 */
  /* The imaging subset (GL_ARB_imaging). */
  SGL_COLOR_TABLE, SGL_POST_CONVOLUTION_COLOR_TABLE, SGL_POST_COLOR_MATRIX_COLOR_TABLE,
  SGL_CONVOLUTION_1D, SGL_CONVOLUTION_2D, SGL_SEPARABLE_2D, SGL_HISTOGRAM, SGL_MINMAX,
  SGL_LIGHT0, /* to SGL_LIGHT0 + 7 */
  SGL_CLIP_PLANE0 = SGL_LIGHT0 + SGL_MAX_LIGHTS, /* to + 5 */
  SGL_UNIT_CAPS = SGL_CLIP_PLANE0 + SGL_MAX_CLIP_PLANES, /* the caps of the texture units */
  SGL_CAP_COUNT = SGL_UNIT_CAPS + SGL_MAX_TEXTURE_UNITS * SGL_UNIT_CAP_COUNT
};

/* Gives the index in sgl_attrib.enabled of capability k of texture
 * unit u. */
#define SGL_UCAP(u, k) (SGL_UNIT_CAPS + (u) * SGL_UNIT_CAP_COUNT + (k))

/* The number of general combiner stages (GL_NV_register_combiners). */
#define SGL_MAX_COMBINERS 8

/* An input variable of a combiner: the register, the mapping and the
 * component usage. */
typedef struct sgl_rc_var {
  GLenum input, mapping, usage;
} sgl_rc_var;

/* A general combiner stage. Index p is the portion: 0 for RGB, 1 for
 * alpha. */
typedef struct sgl_rc_stage {
  sgl_rc_var var[2][4];            /* the variables A to D */
  GLenum ab[2], cd[2], sum[2];     /* the output registers */
  GLenum scale[2], bias[2];
  GLint abdot[2], cddot[2], mux[2];
  GLfloat constant[2][4];          /* GL_NV_register_combiners2 */
} sgl_rc_stage;

/* The state of the register combiners (in the group GL_TEXTURE_BIT). */
typedef struct sgl_rc {
  sgl_rc_stage stage[SGL_MAX_COMBINERS];
  sgl_rc_var final[7];             /* the variables A to G */
  GLfloat constant[2][4];
  GLint ngc, clamp;
} sgl_rc;

/* The state of one texture unit that glPushAttrib saves with
 * GL_TEXTURE_BIT. */
typedef struct sgl_unit_attrib {
  GLenum env_mode;
  GLfloat env_color[4];
  GLenum gen_mode[4];
  GLfloat gen_object[4][4], gen_eye[4][4];
  /* GL_COMBINE: the functions, the sources and the operands of the three
   * arguments, and the scales (1, 2 or 4). */
  GLenum combine_rgb, combine_alpha;
  GLenum src_rgb[3], src_alpha[3], op_rgb[3], op_alpha[3];
  GLfloat rgb_scale, alpha_scale;
  GLfloat lod_bias;        /* GL_TEXTURE_LOD_BIAS of GL_TEXTURE_FILTER_CONTROL */
  GLuint bound_1d, bound_2d, bound_3d, bound_cube, bound_rect; /* the bound names, at glPushAttrib */
} sgl_unit_attrib;

/* The evaluator maps, in the order of the SGL_MAP1_ and SGL_MAP2_ caps. */
#define SGL_MAP_TYPES 9

/* The state that glPushAttrib saves, in groups. */
typedef struct sgl_attrib {
  GLbitfield mask;         /* the groups that are saved */
  uint8_t enabled[SGL_CAP_COUNT];
  /* GL_CURRENT_BIT */
  GLfloat color[4], normal[3], index;
  GLfloat color2[4];       /* OpenGL 1.4: the secondary color */
  GLfloat fog_coord;       /* OpenGL 1.4: the fog coordinate */
  GLfloat tex[SGL_MAX_TEXTURE_UNITS][4];
  GLfloat vattrib[SGL_MAX_VERTEX_ATTRIBS][4]; /* the generic attributes of the programs */
  uint32_t vattrib_int;    /* OpenGL 3.0: the generic attributes that hold integer bits */
  GLfloat raster_pos[4], raster_color[4];
  GLfloat raster_sec[4];   /* OpenGL 2.1: GL_CURRENT_RASTER_SECONDARY_COLOR */
  GLfloat raster_tex[SGL_MAX_TEXTURE_UNITS][4];
  GLfloat raster_distance, raster_index;
  GLboolean raster_valid, edge;
  /* GL_POINT_BIT, GL_LINE_BIT */
  GLfloat point_size, line_width;
  /* OpenGL 1.4: the point parameters. */
  GLfloat point_min, point_max, point_fade, point_atten[3];
  /* GL_ARB_point_sprite: GL_COORD_REPLACE of each texture unit, the
   * GL_POINT_SPRITE_R_MODE_NV and (OpenGL 2.0) the origin of t. */
  GLboolean coord_replace[SGL_MAX_TEXTURE_UNITS];
  GLenum sprite_r_mode, sprite_origin;
  GLint line_repeat;
  GLushort line_pattern;
  /* GL_POLYGON_BIT */
  GLenum cull_face, front_face, polygon_mode[2];
  GLfloat offset_factor, offset_units;
  /* GL_POLYGON_STIPPLE_BIT */
  uint32_t stipple[32];
  /* GL_PIXEL_MODE_BIT */
  GLfloat zoom_x, zoom_y;
  GLfloat red_scale, red_bias, green_scale, green_bias;
  GLfloat blue_scale, blue_bias, alpha_scale, alpha_bias;
  GLfloat depth_scale, depth_bias;
  GLint index_shift, index_offset;
  GLboolean map_color, map_stencil;
  GLenum read_buffer;
  /* GL_LIGHTING_BIT */
  sgl_light light[SGL_MAX_LIGHTS];
  sgl_material material[2];
  GLfloat model_ambient[4];
  GLboolean local_viewer, two_side;
  GLenum color_control;    /* GL_SINGLE_COLOR or GL_SEPARATE_SPECULAR_COLOR */
  GLenum shade_model, color_material_face, color_material_mode;
  /* GL_FOG_BIT */
  GLenum fog_mode;
  GLfloat fog_color[4], fog_density, fog_start, fog_end, fog_index;
  GLenum fog_source;       /* GL_FOG_COORDINATE or GL_FRAGMENT_DEPTH */
  /* GL_DEPTH_BUFFER_BIT */
  GLenum depth_func;
  GLboolean depth_mask;
  GLclampd clear_depth;
  /* GL_COLOR_BUFFER_BIT */
  GLenum alpha_func, blend_src, blend_dst, logic_op;
  GLenum draw_buffers[SGL_MAX_DRAW_BUFFERS]; /* glDrawBuffers: 0 is that of glDrawBuffer */
  GLclampf alpha_ref;
  /* OpenGL 1.4: the alpha factors (blend_src and blend_dst are those of
   * RGB), the constant color and the equation. */
  GLenum blend_src_alpha, blend_dst_alpha, blend_eq, blend_eq_alpha;
  GLfloat blend_color[4];
  GLfloat clear_color[4], clear_index;
  GLboolean color_mask[4];
  /* OpenGL 3.0: the color mask and the blend switch of each draw buffer
   * after 0 (glColorMaski and glEnablei). Draw buffer 0 uses color_mask
   * and enabled[SGL_BLEND]; entry 0 of these arrays is not used. */
  GLboolean color_mask_i[SGL_MAX_DRAW_BUFFERS][4];
  uint8_t blend_i[SGL_MAX_DRAW_BUFFERS];
  GLuint index_mask;
  /* GL_STENCIL_BUFFER_BIT */
  GLenum stencil_func, stencil_fail, stencil_zfail, stencil_zpass;
  GLint stencil_ref, stencil_clear;
  GLuint stencil_mask, stencil_writemask;
  /* The stencil test of the back faces: [0] of glStencilFuncSeparate
   * and GL_ATI_separate_stencil, [1] of GL_EXT_stencil_two_side. The
   * face that glStencilFunc changes (glActiveStencilFaceEXT). */
  sgl_stencil_face stencil_back[2];
  GLenum stencil_face;
  /* GL_VIEWPORT_BIT */
  GLint viewport[4];
  GLclampd depth_near, depth_far;
  /* GL_TRANSFORM_BIT */
  GLenum matrix_mode;
  GLdouble clip_plane[SGL_MAX_CLIP_PLANES][4]; /* in eye coordinates */
  /* GL_TEXTURE_BIT */
  sgl_unit_attrib unit[SGL_MAX_TEXTURE_UNITS];
  int active_texture;      /* the unit of glActiveTexture, from 0 */
  /* GL_HINT_BIT */
  GLenum hint_perspective, hint_point, hint_line, hint_polygon, hint_fog;
  GLenum hint_compression; /* GL_TEXTURE_COMPRESSION_HINT */
  GLenum hint_mipmap;      /* GL_GENERATE_MIPMAP_HINT */
  GLenum hint_clip_volume; /* GL_CLIP_VOLUME_CLIPPING_HINT_EXT */
  GLenum hint_derivative;  /* GL_FRAGMENT_SHADER_DERIVATIVE_HINT */
  /* The imaging subset: the scale and bias after the convolution and
   * after the color matrix (glPixelTransfer). */
  GLfloat post_conv_scale[4], post_conv_bias[4];
  GLfloat post_cm_scale[4], post_cm_bias[4];
  /* GL_MULTISAMPLE_BIT: there is no multisample buffer, so these have
   * no effect. */
  GLfloat sample_coverage;
  GLboolean sample_invert;
  /* GL_SCISSOR_BIT */
  GLint scissor[4];
  /* GL_EVAL_BIT */
  GLint grid1_n, grid2_un, grid2_vn;
  GLfloat grid1_u1, grid1_u2, grid2_u1, grid2_u2, grid2_v1, grid2_v2;
  /* GL_LIST_BIT */
  GLuint list_base;
  /* GL_ACCUM_BUFFER_BIT */
  GLfloat clear_accum[4];
  /* GL_TEXTURE_BIT: the register combiners */
  sgl_rc rc;
} sgl_attrib;

/* A vertex array. */
typedef struct sgl_array {
  GLboolean enabled;
  GLint size;
  GLenum type;
  GLsizei stride;
  const void *pointer;     /* with a buffer: the offset in the buffer */
  sgl_buffer *buf;         /* OpenGL 1.5: the buffer of the array, or NULL */
  GLboolean normalized;    /* a generic attribute: integers map to [0, 1] or [-1, 1] */
  GLboolean integer;       /* OpenGL 3.0: a generic attribute that keeps integers (glVertexAttribIPointer) */
} sgl_array;

/* The arrays of a client state in the order of sgl_client_arrays: the
 * vertex, normal, color, index, edge, secondary color, fog and point
 * size arrays, then the texture coordinates and the generic attributes. */
#define SGL_VAO_ARRAYS (8 + SGL_MAX_TEXTURE_UNITS + SGL_MAX_VERTEX_ATTRIBS)

/* A vertex array object (OpenGL 3.0). The bound object is in the client
 * state (sgl_client); this holds the arrays and the element buffer of an
 * object that is not bound. Each context has its own objects. */
typedef struct sgl_vao {
  GLuint name;
  sgl_array arrays[SGL_VAO_ARRAYS];
  sgl_buffer *element_buffer;
  struct sgl_vao *next;
} sgl_vao;

/* The pixel store of packing or unpacking. */
typedef struct sgl_pixelstore {
  GLboolean swap_bytes, lsb_first;
  GLint row_length, skip_rows, skip_pixels, alignment;
  GLint image_height, skip_images; /* OpenGL 1.2: for the 3D images */
} sgl_pixelstore;

/* The state of the client: arrays and pixel store, which
 * glPushClientAttrib saves. */
typedef struct sgl_client {
  GLbitfield mask;
  sgl_array vertex, normal, color, index, edge;
  sgl_array color2, fog;   /* OpenGL 1.4: the secondary color and fog coordinate */
  sgl_array psize;         /* GL_OES_point_size_array: the size of each point */
  sgl_array tex[SGL_MAX_TEXTURE_UNITS];
  sgl_array attrib[SGL_MAX_VERTEX_ATTRIBS]; /* the generic attributes of the programs */
  int client_active;       /* the unit of glClientActiveTexture, from 0 */
  sgl_buffer *array_buffer, *element_buffer; /* OpenGL 1.5: the bound buffers */
  /* GL_ARB_pixel_buffer_object: the buffers of the pixel commands. */
  sgl_buffer *pack_buffer, *unpack_buffer;
  sgl_pixelstore pack, unpack;
} sgl_client;

/* A rendering context. */
/* The APIs of a context, which set its strings (sgl_context.profile). */
enum sgl_profile {
  SGL_PROFILE_GL,  /* OpenGL (sgl_create_context) */
  SGL_PROFILE_ES1, /* OpenGL ES 1.1 (sgl_create_es_context) */
  SGL_PROFILE_SC1, /* OpenGL SC 1.0 (sgl_create_sc_context) */
  SGL_PROFILE_ES2, /* OpenGL ES 2.0 (sgl_create_es_context) */
  SGL_PROFILE_SC2  /* OpenGL SC 2.0 (sgl_create_sc_context) */
};

struct sgl_context {
  /* The buffer that it draws into (sgl_set_buffer). */
  uint32_t *color;
  int index_mode;          /* color index mode: the pixels are indices */
  int index_bits;          /* the bits of an index in color index mode */
  uint32_t index_max;      /* (1 << index_bits) - 1 */
  long rowpixels;          /* pixels from one row to the next */
  int width, height;
  sgl_depth_t *depth;
  uint8_t *stencil;
  GLfloat *accum;
  size_t depth_size;

  sgl_shared *shared;
  const struct sgl_dispatch *table; /* the table for execution or saving */
  GLenum error;

  sgl_attrib a;            /* the attribute state */
  sgl_attrib attrib_stack[SGL_ATTRIB_DEPTH];
  int attrib_depth;
  sgl_client c;
  sgl_client client_stack[SGL_ATTRIB_DEPTH];
  int client_depth;

  /* The matrices. */
  sgl_stack modelview, projection;
  sgl_stack texture[SGL_MAX_TEXTURE_UNITS];
  sgl_stack *stack;        /* the stack of the matrix mode */
  sgl_matrix mvp;          /* projection * modelview */
  sgl_matrix inv_modelview;/* for the normals and the eye planes */
  int mvp_dirty, inv_dirty;
  int texture_identity[SGL_MAX_TEXTURE_UNITS]; /* the texture matrix is the identity */

  /* glBegin and glEnd. */
  GLenum prim;             /* the primitive, or SGL_NO_PRIM outside glBegin */
  sgl_vertex *verts;       /* the vertices of the primitive */
  int nverts, maxverts;
  int lit;                 /* lighting is on for this primitive */
  int need_eye;            /* the vertices need eye coordinates */
  int need_normal;         /* the vertices need eye normals (texgen) */
  int clip_user;           /* the user clip planes that are on (bits) */
  unsigned tex_units;      /* the texture units that are on (bits) */
  unsigned tex_coords;     /* the units whose coordinates the vertices have */
  int sec_on;              /* the vertices have a secondary color to add */
  int point_atten;         /* the point size changes with the distance */
  int two_sided;           /* the vertices have a back color */
  const GLfloat *flat_spec;/* the secondary color of flat shading */
  const struct sgl_vertex *prov_vertex; /* the provoking vertex of the primitive (GLSL 1.30 flat) */
  sgl_vertex *clipverts;   /* the vertices that clipping makes */
  int nclip, maxclip;

  /* The lighting, computed again when a light or material changes. */
  int light_dirty;
  int nlights;
  int light_index[SGL_MAX_LIGHTS];
  GLfloat light_amb[2][SGL_MAX_LIGHTS][3];  /* light * material, by side */
  GLfloat light_diff[2][SGL_MAX_LIGHTS][3];
  GLfloat light_spec[2][SGL_MAX_LIGHTS][3];
  GLfloat base_color[2][4];                 /* emission + model ambient */
  GLfloat light_ci[SGL_MAX_LIGHTS][2];      /* color index mode: diffuse and specular weights */

  /* Display lists. */
  sgl_list *compiling;     /* the list that glNewList started, or NULL */
  GLenum list_mode;
  int call_depth;

  /* Textures. */
  sgl_texture default_1d, default_2d, default_3d, default_cube;
  sgl_texture default_rect; /* GL_ARB_texture_rectangle */
  sgl_texture *tex_1d[SGL_MAX_TEXTURE_UNITS], *tex_2d[SGL_MAX_TEXTURE_UNITS];
  sgl_texture *tex_3d[SGL_MAX_TEXTURE_UNITS], *tex_cube[SGL_MAX_TEXTURE_UNITS];
  sgl_texture *tex_rect[SGL_MAX_TEXTURE_UNITS];
  /* GL_EXT_texture_array (OpenGL 3.0): only the programs sample them. */
  sgl_texture default_1d_array, default_2d_array;
  sgl_texture *tex_1d_array[SGL_MAX_TEXTURE_UNITS], *tex_2d_array[SGL_MAX_TEXTURE_UNITS];

  /* Evaluators. */
  sgl_map map1[SGL_MAP_TYPES], map2[SGL_MAP_TYPES];

  /* Selection and feedback (select.c). */
  GLenum render_mode;
  GLuint *select_buffer;
  GLsizei select_size;
  GLsizei select_count;    /* the values that the hits need */
  GLint hits;              /* the hit records */
  int hit;                 /* a primitive hit since the last record */
  GLfloat hit_min, hit_max;/* the window z range of the hit */
  GLuint names[SGL_NAME_DEPTH];
  int name_depth;
  GLfloat *feedback_buffer;
  GLsizei feedback_size;
  GLsizei feedback_count;  /* the values that the feedback needs */
  GLenum feedback_type;
  int line_reset;          /* the next line starts a new stipple */

  /* Pixel maps (only stored). */
  GLfloat *pixel_map[10];
  GLint pixel_map_size[10];

  /* The occlusion queries (OpenGL 1.5): a hash table by name, and the
   * active query or NULL. */
  sgl_query *queries[16];
  GLuint next_query;
  sgl_query *query;
  /* OpenGL 3.0: the query of glBeginConditionalRender, or NULL. */
  sgl_query *cond_query;
  /* OpenGL 3.0: the active queries of GL_PRIMITIVES_GENERATED and
   * GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, or NULL. */
  sgl_query *prim_query[2];
  sgl_xfb xfb;
  /* The API of the context (sgl_profile): it sets the strings of
   * glGetString. */
  int profile;
  /* GL_OES_point_size_array: the size of the vertex that the arrays give
   * next. */
  GLfloat array_psize;

  /* OpenGL 3.0: the vertex array objects, a hash table by name. vao is
   * the bound object, or NULL for object 0. vao0 holds the arrays of
   * object 0 while another object is bound. */
  sgl_vao *vaos[16];
  /* OpenGL 3.0 (glGetStringi): a copy of the extension string with a
   * NUL after each name, and the names. Made on first use. */
  char *ext_copy;
  const char **ext_names;
  int ext_count;
  sgl_vao *vao;
  sgl_vao vao0;
  GLuint next_vao;

  /* The paletted texture of GL_PROXY_TEXTURE_2D. */
  int proxy_palette_size;

  /* GL_EXT_shared_texture_palette: the palette of all the paletted
   * textures while GL_SHARED_TEXTURE_PALETTE_EXT is on. The serial
   * changes with each change of the palette. */
  uint32_t shared_palette[256];
  int shared_palette_size;
  GLenum shared_palette_format;
  unsigned long shared_palette_serial;

  /* The imaging subset (imaging.c): the tables, filters, histogram and
   * minmax, made at the first use, or NULL. The color matrix stack. */
  struct sgl_imaging *img;
  sgl_stack color_matrix;
  int color_matrix_identity;

  /* The primitive that the rasterizer draws is a back face (for the
   * stencil test of the back faces). */
  int back_facing;

  /* GL_EXT_compiled_vertex_array: the locked range, count 0 when the
   * arrays are not locked. */
  GLint lock_first;
  GLsizei lock_count;
  /* GLSL 1.30: gl_VertexID, the index of the element of the arrays. */
  GLint vertex_id;

  /* The ARB programs (program.c): their state, made at the first use,
   * the programs of the primitive (NULL when off) and the matrices
   * GL_MATRIXi_ARB. */
  struct sgl_progstate *prog;
  struct sgl_glsl_obj *glsl_program; /* the current GLSL program (glUseProgram), or NULL */
  struct sgl_program *vp, *fp;
  sgl_stack program_matrix[SGL_MAX_PROGRAM_MATRICES];

  /* The fragment programs that softgl makes for the register combiners
   * (combiners.c) and the ATI fragment shaders (atifs.c), with the
   * state that made them. The bound ATI fragment shader, the shader
   * that glBeginFragmentShaderATI started, and the global constants. */
  struct sgl_rc_cache *rc_cache;
  struct sgl_atifs *ati_bound, *ati_open;
  GLfloat ati_const[8][4];

  /* GL_NV_vertex_program (nvprog.c): the matrix and the transform that
   * each group of four program parameters tracks (GL_NONE: none), and
   * the number of groups that track a matrix. */
  GLenum nv_track[SGL_MAX_PROGRAM_ENV / 4][2];
  int nv_tracks;

  /* The back end (backend.c), or NULL, and the work that it has not
   * finished (SGL_BE_ASYNC, SGL_BE_HARDWARE). */
  const sgl_backend *be;
  void *be_user;
  unsigned be_pending;
  /* The window depth and stencil buffers are memory of the caller
   * (sgl_set_depth_buffer): softgl does not free them. */
  int ext_depth, ext_stencil;
  /* Multisample (sgl_set_samples): the samples of each pixel of the
   * window, 0 for none. The window depth and stencil buffers have
   * ms_planes planes of depth_size values (plane s is sample s), and
   * ms_color has the colors of the samples in the same layout. The
   * color buffer has the average of the samples. While a framebuffer
   * is bound, ms_color is that of its multisample renderbuffer, or NULL
   * (fbo.c), and c->win keeps the one of the window. */
  int ms_samples, ms_planes;
  uint32_t *ms_color;

  /* GL_EXT_framebuffer_object (fbo.c): the bound framebuffer (NULL for
   * the window) and renderbuffer, the framebuffers by name, the buffers
   * of the window while a framebuffer is bound, the color row of a
   * framebuffer without color, and the state of the bound framebuffer.
   * fb_dirty tells that its attachments changed. */
  sgl_framebuffer *fbo;
  /* OpenGL 3.0: the read framebuffer (GL_READ_FRAMEBUFFER), NULL for the
   * window. fbo is the draw framebuffer. A command that reads pixels
   * binds read_fbo while it reads (sgl_fb_read_begin). */
  sgl_framebuffer *read_fbo;
  sgl_renderbuffer *rbo;
  sgl_framebuffer *fbos[16];
  GLuint next_fbo;
  sgl_surface win;
  uint32_t *fb_dummy;
  int fb_dirty;
  GLenum fb_status;
  /* glDrawBuffers into a framebuffer object: the color of draw buffer k
   * (1 and more; 0 is color) with its rowpixels, or NULL. mrt is the
   * last k plus 1, or 0 when only draw buffer 0 is used. */
  uint32_t *mrt_color[SGL_MAX_DRAW_BUFFERS];
  long mrt_rowpixels[SGL_MAX_DRAW_BUFFERS];
  int mrt;
  /* The bits of the color of draw buffer k that its format does not
   * have (green, blue and alpha of an R texture): drawing and glClear
   * keep them. 0 for the window. */
  uint32_t fmt_keep[SGL_MAX_DRAW_BUFFERS];
  /* OpenGL 3.0: the float and integer color buffers. wide_draw[k] is
   * draw buffer k when it has a float or integer format (wide is NULL
   * for the others); wide_any tells if one has. */
  sgl_wide_draw wide_draw[SGL_MAX_DRAW_BUFFERS];
  int wide_any;
  /* glClampColor: GL_CLAMP_VERTEX_COLOR, GL_CLAMP_FRAGMENT_COLOR and
   * GL_CLAMP_READ_COLOR (GL_TRUE, GL_FALSE or GL_FIXED_ONLY). */
  GLenum clamp_vertex, clamp_fragment, clamp_read;
};

/* The work of a back end that is not finished. */
#define SGL_BE_ASYNC 1u    /* clear or fill_span can still run: call sync */
#define SGL_BE_HARDWARE 2u /* a primitive was drawn in hardware: call software */

/* The current context and the current table of this thread. */
extern SGL_THREAD sgl_context *sgl_ctx;
extern SGL_THREAD const struct sgl_dispatch *sgl_cur;
#define SGL_DISPATCH sgl_cur

/* context.c */
void sgl_error(GLenum e);
int sgl_pname_count(GLenum pname);
int sgl_pname_is_color(GLenum pname);
int sgl_cap_index(GLenum cap);
#define SGL_ON(c, cap) ((c)->a.enabled[cap])

/* matrix.c */
void sgl_matrix_identity(sgl_matrix *m);
void sgl_matrix_mul(sgl_matrix *out, const sgl_matrix *a, const sgl_matrix *b);
int sgl_matrix_invert(sgl_matrix *out, const sgl_matrix *m);
void sgl_matrix_apply(const sgl_matrix *m, const GLfloat in[4], GLfloat out[4]);
void sgl_stack_init(sgl_stack *s, int max);
void sgl_stack_free(sgl_stack *s);
void sgl_update_matrices(sgl_context *c);
void sgl_update_inverse(sgl_context *c);
sgl_stack *sgl_mode_stack(sgl_context *c, GLenum mode);

/* vertex.c */
void sgl_vertex_init(sgl_context *c);
void sgl_light_changed(sgl_light *l);
void sgl_material_changed(sgl_material *m);
void sgl_transform_vertex(sgl_context *c, const GLfloat obj[4], sgl_vertex *v);
void sgl_draw_polygon(sgl_context *c, sgl_vertex **v, int n, int provoking);
void sgl_draw_line(sgl_context *c, sgl_vertex *a, sgl_vertex *b, int provoking);
void sgl_draw_point(sgl_context *c, sgl_vertex *a);
void sgl_compute_window(sgl_context *c, sgl_vertex *v);
GLfloat sgl_fog_of(const sgl_context *c, GLenum mode, GLfloat z);

/* raster.c */
void sgl_raster_triangle(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b,
                         const sgl_vertex *d, int side, const GLfloat *flat, GLfloat zoffset);
void sgl_raster_line(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, int side,
                     const GLfloat *flat, GLfloat zoffset);
void sgl_raster_point(sgl_context *c, const sgl_vertex *a, int side, GLfloat zoffset);
void sgl_write_fragment(sgl_context *c, int x, int y, uint32_t z, const GLfloat rgba[4]);
void sgl_clip_rect(sgl_context *c, int *x0, int *y0, int *x1, int *y1);

/* texture.c */
void sgl_texture_init(sgl_context *c);
void sgl_texture_free_all(sgl_shared *s);
void sgl_texture_release(sgl_context *c);
sgl_texture *sgl_unit_texture(sgl_context *c, int u);
unsigned sgl_texture_units(const sgl_context *c);
const sgl_level *sgl_base_level(const sgl_texture *t);
sgl_level *sgl_face_levels(sgl_texture *t, int face);
sgl_texture *sgl_find_texture(sgl_shared *s, GLuint name);
void sgl_texture_generate_mipmap(sgl_context *c, GLenum target);

/* pixels.c */
size_t sgl_image_bytes(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type);
size_t sgl_image3d_bytes(const sgl_pixelstore *ps, int w, int h, int d, GLenum format, GLenum type);
int sgl_unpack_rgba8(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type,
                     const void *pixels, uint8_t *out);
void sgl_pack_texels(sgl_context *c, int w, int h, const uint32_t *texels, GLenum format,
                     GLenum type, void *dst);
void sgl_unpack_index(const sgl_pixelstore *ps, int w, int h, GLenum type,
                      const void *pixels, uint8_t *out);
int sgl_format_components(GLenum format);
GLenum sgl_integer_format(GLenum format);
GLenum sgl_pack_rgbai(sgl_context *c, int w, int h, const int32_t *src, GLenum format, GLenum type, void *dst);
GLenum sgl_pack_packed_float(sgl_context *c, int w, int h, const GLfloat *src, GLenum format, GLenum type,
                             void *dst);
int sgl_unpack_rgbai(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type, const void *pixels,
                     int32_t *out);
void sgl_r11g11b10_unpack(uint32_t e, GLfloat v[3]);
uint32_t sgl_r11g11b10_pack(const GLfloat v[3]);
void sgl_rgb9e5_unpack(uint32_t e, GLfloat v[3]);
uint32_t sgl_rgb9e5_pack(const GLfloat v[3]);
int sgl_unpack_depth_stencil(sgl_context *c, const sgl_pixelstore *ps, int w, int h, GLenum type,
                             const void *pixels, uint32_t *depth, uint32_t max, uint8_t *stencil);
void sgl_pack_depth_stencil(size_t n, GLenum type, const uint32_t *depth, uint32_t max, const uint8_t *stencil,
                            void *out);
int sgl_unpack_depth(sgl_context *c, const sgl_pixelstore *ps, int w, int h, GLenum type,
                     const void *pixels, uint32_t *out, uint32_t max);
int sgl_need_stencil(sgl_context *c);
void sgl_read_depth(sgl_context *c, int x, int y, int w, int h, int32_t *out);
extern const sgl_pixelstore sgl_tight_store;

/* list.c */
sgl_cell *sgl_list_add(int op, int count);
void *sgl_list_copy(const void *p, size_t bytes);
int sgl_list_executes(void);
void sgl_list_free_all(sgl_shared *s);
sgl_node *sgl_list_add_hand(void (*play)(const sgl_cell *), int count, void *data);

/* buffer.c */
void sgl_buffer_release(sgl_buffer *b);
void sgl_buffer_set(sgl_buffer **slot, sgl_buffer *b);
sgl_buffer **sgl_buffer_binding(sgl_context *c, GLenum target);
int sgl_client_arrays(sgl_client *cl, sgl_array **out);
void sgl_client_refs(sgl_client *cl, int delta);
void sgl_pixel_refs(sgl_client *cl, int delta);
int sgl_pbo_unpack(sgl_context *c, const void **p, size_t bytes);
int sgl_pbo_pack(sgl_context *c, void **p, size_t bytes);
void sgl_buffer_free_all(sgl_shared *s);
void sgl_query_free_all(sgl_context *c);

/* array.c */
GLenum sgl_array_type(GLenum type);
GLfloat sgl_half_to_float(GLushort h);
GLushort sgl_float_to_half(GLfloat v);

/* es.c */
GLfixed sgl_to_fixed(GLdouble f);
int sgl_enum_param(GLenum pname);

/* gl30.c */
void sgl_vao_free_all(sgl_context *c);
void sgl_init_client(sgl_client *c);
/* OpenGL 3.0: tells if conditional rendering discards the commands that
 * draw. The result of a query is ready at once, thus all the modes wait
 * for it. */
static inline int sgl_cond_discard(const sgl_context *c) {
  return c->cond_query && c->cond_query->result == 0;
}

/* backend.c */
void sgl_be_finish_work(sgl_context *c);
/* Finishes the work of the back end before softgl uses the buffers. */
static inline void sgl_be_wait(sgl_context *c) {
  if (c->be_pending) sgl_be_finish_work(c);
}
void *sgl_be_alloc(sgl_context *c, size_t bytes, int zero);
void sgl_be_free(sgl_context *c, void *p);
void sgl_free_window_depth(sgl_context *c);
/* Multisample (sgl_set_samples and the multisample renderbuffers):
 * sgl_ms_resolve sets the pixels of the color buffer in [x0, x1) x
 * [y0, y1) to the average of their samples, and sgl_ms_load sets the
 * samples to the pixels. They do nothing without samples. */
/* Tells if an internal format of a texture is an sRGB format
 * (GL_EXT_texture_sRGB): its color texels are sRGB values. */
int sgl_is_srgb(GLenum internal);
void sgl_ms_resolve(sgl_context *c, int x0, int y0, int x1, int y1);
void sgl_ms_load(sgl_context *c, int x0, int y0, int x1, int y1);
uint32_t *sgl_read_color(sgl_context *c, long *rowpixels);
int sgl_read_wide(sgl_context *c, sgl_wide_draw *wd);
int sgl_be_triangle(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, const sgl_vertex *d,
                    int side, const GLfloat *flat, GLfloat zoffset);
int sgl_be_line(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, int side,
                const GLfloat *flat);
int sgl_be_point(sgl_context *c, const sgl_vertex *a, int side);
void sgl_texture_touch(sgl_texture *t);
unsigned long sgl_new_serial(void);

/* fbo.c */
/* Makes sure that the buffers of the context are those of the bound
 * framebuffer. Call it before a command draws or reads pixels. Gives 0,
 * with GL_INVALID_FRAMEBUFFER_OPERATION_EXT, when the framebuffer is not
 * complete. */
int sgl_fb_ready(sgl_context *c);
/* Puts the window buffers back while a framebuffer is bound, for the
 * calls of the window layer (sgl_set_buffer, sgl_set_backend,
 * sgl_present). Call sgl_fb_resume with the result after the change. */
sgl_framebuffer *sgl_fb_suspend(sgl_context *c);
void sgl_fb_resume(sgl_context *c, sgl_framebuffer *f);
/* The draw framebuffer while sgl_fb_read_begin binds the read
 * framebuffer. */
typedef struct sgl_fb_swap {
  sgl_framebuffer *draw;
  int swapped;
} sgl_fb_swap;
/* Binds the read framebuffer for a command that reads pixels, and
 * binds the draw framebuffer again (OpenGL 3.0). */
void sgl_fb_read_begin(sgl_context *c, sgl_fb_swap *s);
void sgl_fb_read_end(sgl_context *c, const sgl_fb_swap *s);
int sgl_fb_can_read(sgl_context *c);
int sgl_fb_read_ready(sgl_context *c);
/* Gives the samples of multisample of the bound framebuffer, or of the
 * window: 0 for none. */
int sgl_fb_samples(const sgl_context *c);
/* Gives the read buffer of the read framebuffer (glGet GL_READ_BUFFER). */
GLenum sgl_fb_read_buffer(const sgl_context *c);
void sgl_fb_free_all(sgl_context *c);
void sgl_renderbuffer_free_all(sgl_shared *s);
void sgl_fb_texture_deleted(sgl_context *c, const sgl_texture *t);
int sgl_fb_buffer(sgl_context *c, GLenum mode);
int sgl_fb_get(sgl_context *c, GLenum pname, GLdouble *v);

/* ext.c */
GLfloat sgl_depth_units(void);
const uint8_t *sgl_array_base(const sgl_array *a);

/* select.c */
void sgl_select_hit(sgl_context *c, GLfloat z);
void sgl_feedback_token(sgl_context *c, GLfloat token);
void sgl_feedback_vertex(sgl_context *c, const sgl_vertex *v, const GLfloat *color);
void sgl_feedback_polygon(sgl_context *c, sgl_vertex **v, int n, int side, const GLfloat *flat,
                          GLenum mode);
void sgl_feedback_line(sgl_context *c, const sgl_vertex *a, const sgl_vertex *b, const GLfloat *flat);
void sgl_feedback_raster(sgl_context *c, GLfloat token);

/* texture.c */
void sgl_palette_sync(sgl_context *c);
uint32_t sgl_texel(GLenum base, const uint8_t *rgba);

/* texwide.c: the float and integer textures of OpenGL 3.0. */
const sgl_wide_format *sgl_wide_format_of(GLenum internal);
GLenum sgl_wide_store(sgl_level *lv, const sgl_pixelstore *ps, int x, int y, int z, int w, int h, GLenum format,
                      GLenum type, const void *pixels);
void sgl_wide_sync(const sgl_wide_format *f, uint32_t *wide, const uint32_t *texels, size_t count);
void sgl_wide_put(const sgl_wide_format *f, uint32_t *wide, uint32_t *texel, const uint32_t v[4],
                  const GLboolean mask[4], int clamp);
void sgl_wide_mipmap(const sgl_level *src, sgl_level *dst, int sx, int sy, int sz);
GLenum sgl_wide_get(sgl_context *c, const sgl_level *lv, GLenum format, GLenum type, void *pixels);
int sgl_wide_size(const sgl_wide_format *f, GLenum base, GLenum pname);
GLenum sgl_texture_type(const sgl_level *lv, GLenum pname);

/* imaging.c */
int sgl_imaging_on(const sgl_context *c);
int sgl_imaging_apply(sgl_context *c, GLfloat **px, int *w, int *h, int dims);
void sgl_imaging_keep_size(sgl_context *c, GLfloat *px, int w, int h);
int sgl_imaging_target(GLenum target);
void sgl_imaging_free(sgl_context *c);
void sgl_imaging_color_table(GLenum target, GLenum internal, GLsizei width, GLenum format,
                             GLenum type, const void *table);
void sgl_imaging_color_sub_table(GLenum target, GLsizei start, GLsizei count, GLenum format,
                                 GLenum type, const void *data);
void sgl_imaging_get_color_table(GLenum target, GLenum format, GLenum type, void *data);
void sgl_imaging_get_color_table_parameter(GLenum target, GLenum pname, GLfloat *params);
extern int sgl_pixel_dims;
/* The texture image modes of sgl_unpack_rgba8: sgl_pixel_raw stops the
 * pixel transfer (for the decoded blocks of a compressed image), and
 * sgl_pixel_reduce lets GL_REDUCE make the image smaller. */
extern int sgl_pixel_raw, sgl_pixel_reduce;
void sgl_imaging_reduced_size(const sgl_context *c, int dims, int *w, int *h);
void sgl_color_matrix_changed(sgl_context *c);
int sgl_convolution_pname_count(GLenum pname);
#define SGL_COLOR_MATRIX_DEPTH 4

/* pixels.c: the parts of the pixel transfer that imaging.c uses. */
int sgl_unpack_rgbaf(const sgl_pixelstore *ps, int w, int h, GLenum format, GLenum type,
                     const void *pixels, GLfloat *out);
void sgl_transfer_rgba(sgl_context *c, GLfloat *v, size_t n);
void sgl_rgbaf_to_bytes(const GLfloat *v, size_t n, uint8_t *out);
void sgl_pack_rgbaf(sgl_context *c, int w, int h, const GLfloat *src, GLenum format, GLenum type,
                    void *dst);

/* eval.c */
void sgl_eval_init(sgl_context *c);
void sgl_eval_free(sgl_context *c);
int sgl_map_k(GLenum target);

/* program.c: the ARB vertex and fragment programs. */
typedef struct sgl_program sgl_program;
/* The registers of the inputs and outputs of the programs. */
enum {
  SGL_VP_IN_POS = 0, SGL_VP_IN_WEIGHT = 1, SGL_VP_IN_NORMAL = 2, SGL_VP_IN_COLOR0 = 3,
  SGL_VP_IN_COLOR1 = 4, SGL_VP_IN_FOG = 5, SGL_VP_IN_TEX0 = 8,
  /* GLSL 1.30: gl_VertexID, after the generic attributes. */
  SGL_VP_IN_VERTEXID = SGL_MAX_VERTEX_ATTRIBS,
  SGL_VP_INPUTS
};
enum {
  SGL_VP_OUT_HPOS, SGL_VP_OUT_COL0, SGL_VP_OUT_COL1, SGL_VP_OUT_BFC0, SGL_VP_OUT_BFC1,
  SGL_VP_OUT_FOGC, SGL_VP_OUT_PSIZ, SGL_VP_OUT_TEX0,
  /* GLSL: the varyings and gl_ClipVertex. */
  SGL_VP_OUT_VAR0 = SGL_VP_OUT_TEX0 + SGL_MAX_TEXTURE_UNITS,
  SGL_VP_OUT_CLIPV = SGL_VP_OUT_VAR0 + SGL_MAX_VARYINGS,
  /* GLSL 1.30: gl_ClipDistance, four values in each register. */
  SGL_VP_OUT_CLIPD,
  SGL_VP_OUTPUTS = SGL_VP_OUT_CLIPD + (SGL_MAX_CLIP_PLANES + 3) / 4
};
enum {
  SGL_FP_IN_WPOS, SGL_FP_IN_COL0, SGL_FP_IN_COL1, SGL_FP_IN_FOGC, SGL_FP_IN_TEX0,
  /* GLSL: the varyings, gl_FrontFacing (x is 1 for a front face) and
   * gl_PointCoord. */
  SGL_FP_IN_VAR0 = SGL_FP_IN_TEX0 + SGL_MAX_TEXTURE_UNITS,
  SGL_FP_IN_FACE = SGL_FP_IN_VAR0 + SGL_MAX_VARYINGS,
  SGL_FP_IN_PNTC,
  SGL_FP_INPUTS
};
/* The outputs of a fragment program: the colors of the draw buffers
 * (gl_FragData; 0 is also gl_FragColor and result.color), then the
 * depth. */
enum {
  SGL_FP_OUT_COLOR, SGL_FP_OUT_DATA1,
  SGL_FP_OUT_DEPTH = SGL_FP_OUT_COLOR + SGL_MAX_DRAW_BUFFERS,
  SGL_FP_OUTPUTS
};
/* The texture targets of a texture instruction. */
enum { SGL_TT_1D, SGL_TT_2D, SGL_TT_3D, SGL_TT_CUBE, SGL_TT_RECT, SGL_TT_1D_ARRAY, SGL_TT_2D_ARRAY, SGL_TT_COUNT };
/* Samples the texture of unit with target (SGL_TT_) at arg[0] (the
 * coordinates) into out. op is 0 for TEX, 1 for TXB (arg[0][3] is the
 * bias), 2 for TXP (the coordinates are divided by arg[0][3]) and 3 for
 * TXL (arg[0][3] is the level of detail). SGL_SAMPLE_SIZE is below.
 * arg[1] is there only with SGL_SAMPLE_OFFSET or SGL_SAMPLE_REF. */
typedef void (*sgl_sampler)(void *user, int unit, int target, int op, const GLfloat (*arg)[4],
                            GLfloat out[4]);
/* The op of a sampler for the size of a texture level (OP_TXQ): the
 * level is coord[0]. */
#define SGL_SAMPLE_SIZE 5
/* A bit of the target of a sampler: arg[1] has a texel offset (integer
 * values as floats) in x, y and z (GLSL 1.30 textureOffset). The
 * instruction has arg[1] in s[1]. */
#define SGL_SAMPLE_OFFSET 0x40
/* A bit of the target of a sampler: arg[1][3] is the reference of the
 * depth comparison (GLSL 1.30 shadow samplers of cube maps and arrays,
 * where the coordinates have no place for it). */
#define SGL_SAMPLE_REF 0x20
/* The bits of the target of a sampler that are not the SGL_TT_ target. */
#define SGL_SAMPLE_FLAGS (SGL_SAMPLE_RAW | SGL_SAMPLE_OFFSET | SGL_SAMPLE_REF)
/* A bit of the target of a sampler: an integer texture gives the bits
 * of its texels (GLSL 1.30 isampler and usampler). */
#define SGL_SAMPLE_RAW 0x80
int sgl_program_begin(sgl_context *c);
int sgl_program_pixels(sgl_context *c);
int sgl_program_run(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4],
                    sgl_sampler sample, void *user);
int sgl_program_run_quad(const sgl_program *p, GLfloat (*const in[3])[4], GLfloat (*out)[4],
                         sgl_sampler sample, void *user);
int sgl_program_derivs(const sgl_program *p);
void sgl_vertex_sample(void *user, int unit, int target, int op, const GLfloat (*arg)[4], GLfloat out[4]);
void sgl_program_inputs(sgl_context *c, const GLfloat obj[4], GLfloat (*in)[4]);
int sgl_program_invariant(const sgl_program *p);
GLenum sgl_program_fog(const sgl_program *p);
int sgl_program_writes(const sgl_program *p, int r);
int sgl_program_reads(const sgl_program *p, int r);
int sgl_program_varyings(const sgl_program *p);
void sgl_program_interp(const sgl_program *p, unsigned *flat, unsigned *noperspective);
sgl_program *sgl_program_bound(const sgl_context *c, int t);
int sgl_program_get(sgl_context *c, GLenum pname, GLfloat *v);
const char *sgl_program_error_string(sgl_context *c);
void sgl_program_free(sgl_context *c);
void sgl_program_free_shared(sgl_shared *s);
int sgl_program_run_temps(const sgl_program *p, const GLfloat (*in)[4], GLfloat (*out)[4],
                          sgl_sampler sample, void *user, GLfloat (*tmp)[4]);

/* shader.c: the GLSL shader and program objects. */
void sgl_glsl_free_shared(sgl_shared *s);
void sgl_glsl_free(sgl_context *c);
sgl_program *sgl_glsl_stage(sgl_context *c, int t);
int sgl_glsl_get(sgl_context *c, GLenum pname, GLfloat *v);
int sgl_glsl_xfb(sgl_context *c, const sgl_xfb_varying **v, int *separate);

/* xfb.c: transform feedback (OpenGL 3.0). */
void sgl_xfb_record(sgl_context *c, const sgl_vertex *v, GLfloat (*out)[4]);
void sgl_xfb_primitive(sgl_context *c, sgl_vertex *const *v, int n);
int sgl_xfb_mode_ok(const sgl_context *c, GLenum mode);
void sgl_xfb_unbind(sgl_context *c, const sgl_buffer *b);
void sgl_xfb_free(sgl_context *c);

/* program.c: the programs that softgl makes from the text of an ARB
 * program, for the vendor extensions. */
/* A string that grows. fail is set when there is no memory. */
typedef struct sgl_strbuf {
  char *s;
  size_t n, cap;
  int fail;
} sgl_strbuf;
void sgl_strbuf_printf(sgl_strbuf *b, const char *fmt, ...);
sgl_program *sgl_program_make(sgl_context *c, GLenum target, const char *text);
void sgl_program_unref(sgl_program *p);
void sgl_program_set_local(sgl_program *p, int i, const GLfloat v[4]);
int sgl_program_temps(const sgl_program *p);
sgl_program *sgl_program_find(sgl_context *c, GLuint id);
GLenum sgl_program_target(const sgl_program *p);
int sgl_program_valid(const sgl_program *p);
const char *sgl_program_string(const sgl_program *p, GLsizei *len);
void sgl_program_error(sgl_context *c, GLint pos, const char *msg);
int sgl_program_load(sgl_context *c, GLuint id, GLenum target, const char *text, GLsizei len,
                     const char *arb);
GLfloat *sgl_program_env(sgl_context *c, int t, int i);
void sgl_program_load_params(sgl_context *c, sgl_program *p, int t);
/* The kinds of the values of the get functions of the vendor
 * extensions. */
enum { SGL_GET_INT, SGL_GET_FLOAT, SGL_GET_BOOL, SGL_GET_ENUM };

/* combiners.c: GL_NV_register_combiners and GL_NV_register_combiners2. */
void sgl_rc_init(sgl_rc *rc);
int sgl_combiner_pname_count(GLenum pname);
sgl_program *sgl_rc_program(sgl_context *c);
void sgl_rc_free(sgl_context *c);
int sgl_rc_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind);
int sgl_unit_tt(sgl_context *c, int u);

/* atifs.c: GL_ATI_fragment_shader. */
sgl_program *sgl_atifs_program(sgl_context *c);
void sgl_atifs_free(sgl_context *c);
void sgl_atifs_free_shared(sgl_shared *s);
int sgl_atifs_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind);

/* nvprog.c: GL_NV_vertex_program. */
void sgl_nv_track(sgl_context *c);
int sgl_nv_get(sgl_context *c, GLenum pname, GLfloat *v, int *kind);

/* extension.c: the extension procedures by name. */
extern const struct sgl_proc sgl_extension_procs[];

/* Gives the enum of a float parameter, or 0 when it is negative or too
 * large: the conversion of such a float to GLenum is undefined. */
static inline GLenum sgl_enum(GLfloat f) { return f >= 0.0f && f < 4294967040.0f ? (GLenum)f : 0; }

/* Clamps a float to [0, 1]. */
static inline GLfloat sgl_clamp01(GLfloat x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

#endif
