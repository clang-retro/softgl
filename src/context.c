/* context.c - the contexts of the software OpenGL, the enables, the
 * simple state, the queries and the attribute stacks.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include <math.h>
#include <stdlib.h>

#include "sgl.h"

SGL_THREAD sgl_context *sgl_ctx = NULL;
SGL_THREAD const struct sgl_dispatch *sgl_cur = &sgl_nop_table;

/* The strings of glGetString. The version starts with the major and
 * minor numbers ("2.0"); programs compare them. */
static const char kVendor[] = "clang-retro";
static const char kRenderer[] = "clang-retro Generic";
static const char kVersion[] = "2.1.0";
static const char kShadingLanguageVersion[] = "1.30";
static const char kExtensions[] =
    "GL_WIN_swap_hint GL_EXT_bgra GL_EXT_paletted_texture GL_EXT_vertex_array "
    "GL_ARB_multitexture GL_ARB_transpose_matrix GL_ARB_texture_env_add GL_EXT_texture_env_add "
    "GL_SGIS_texture_edge_clamp GL_EXT_texture_edge_clamp GL_ARB_texture_border_clamp "
    "GL_ARB_texture_mirrored_repeat GL_SGIS_texture_lod GL_EXT_packed_pixels "
    "GL_EXT_separate_specular_color GL_EXT_rescale_normal GL_EXT_draw_range_elements GL_EXT_texture3D GL_ARB_texture_cube_map GL_EXT_texture_cube_map "
    "GL_ARB_texture_env_combine GL_EXT_texture_env_combine GL_ARB_texture_env_dot3 GL_EXT_texture_env_dot3 "
    "GL_ARB_texture_env_crossbar GL_ARB_texture_compression GL_EXT_texture_compression_s3tc GL_ARB_multisample "
    "GL_EXT_blend_color GL_EXT_blend_minmax GL_EXT_blend_subtract GL_EXT_blend_func_separate "
    "GL_EXT_blend_equation_separate GL_ARB_draw_buffers GL_ATI_draw_buffers "
    "GL_NV_blend_square GL_EXT_stencil_wrap GL_EXT_texture_lod_bias GL_SGIS_generate_mipmap "
    "GL_EXT_texture_filter_anisotropic GL_ARB_texture_non_power_of_two GL_ARB_texture_rectangle "
    "GL_EXT_texture_rectangle GL_NV_texture_rectangle GL_ARB_point_sprite GL_NV_point_sprite GL_3DFX_texture_compression_FXT1 "
    "GL_ARB_depth_texture GL_ARB_shadow GL_ARB_window_pos GL_EXT_multi_draw_arrays "
    "GL_ARB_point_parameters GL_EXT_point_parameters GL_EXT_secondary_color GL_EXT_fog_coord "
    "GL_ARB_vertex_buffer_object GL_ARB_occlusion_query GL_EXT_shadow_funcs "
    "GL_EXT_abgr GL_EXT_texture GL_EXT_texture_object GL_EXT_copy_texture GL_EXT_subtexture "
    "GL_EXT_polygon_offset GL_EXT_compiled_vertex_array GL_EXT_shared_texture_palette "
    "GL_SGIS_multitexture GL_SGIS_texture_border_clamp GL_IBM_texture_mirrored_repeat "
    "GL_NV_texgen_reflection GL_EXT_clip_volume_hint GL_ARB_imaging GL_SGI_color_table "
    "GL_SGI_color_matrix GL_EXT_convolution GL_EXT_histogram GL_EXT_stencil_two_side "
    "GL_ATI_separate_stencil GL_ARB_vertex_program GL_ARB_fragment_program GL_EXT_framebuffer_object GL_EXT_framebuffer_blit "
    "GL_EXT_framebuffer_multisample GL_ARB_pixel_buffer_object "
    "GL_NV_register_combiners GL_NV_register_combiners2 GL_NV_vertex_program GL_NV_vertex_program1_1 "
    "GL_ATI_fragment_shader GL_ARB_shader_objects GL_ARB_vertex_shader GL_ARB_fragment_shader "
    "GL_ARB_shading_language_100 GL_ATI_texture_env_combine3 GL_EXT_texture_mirror_clamp "
    "GL_ATI_texture_mirror_once GL_EXT_framebuffer_sRGB GL_EXT_texture_sRGB GL_ARB_half_float_vertex "
    "GL_ARB_map_buffer_range GL_ARB_vertex_array_object GL_NV_conditional_render GL_EXT_draw_buffers2 "
    "GL_ARB_ES2_compatibility GL_ARB_texture_rg GL_ARB_texture_compression_rgtc GL_EXT_texture_compression_rgtc "
    "GL_EXT_packed_depth_stencil GL_ARB_depth_buffer_float GL_ARB_texture_float GL_ARB_half_float_pixel "
    "GL_EXT_packed_float GL_EXT_texture_shared_exponent GL_EXT_texture_array "
    "GL_EXT_transform_feedback";

/* The extensions of an OpenGL ES 1.1 context. */
static const char kExtensionsES1[] =
    "GL_OES_byte_coordinates GL_OES_fixed_point GL_OES_single_precision GL_OES_read_format "
    "GL_OES_compressed_paletted_texture GL_OES_point_size_array GL_OES_point_sprite GL_OES_matrix_get "
    "GL_OES_draw_texture GL_OES_query_matrix GL_OES_texture_env_crossbar GL_OES_texture_mirrored_repeat "
    "GL_OES_blend_subtract GL_OES_blend_func_separate GL_OES_blend_equation_separate GL_OES_stencil_wrap "
    "GL_OES_element_index_uint GL_OES_mapbuffer GL_OES_rgb8_rgba8 GL_OES_depth24 GL_OES_stencil8 "
    "GL_OES_framebuffer_object GL_OES_texture_npot GL_EXT_texture_filter_anisotropic GL_EXT_blend_minmax "
    "GL_EXT_texture_lod_bias GL_EXT_texture_compression_dxt1 GL_EXT_multi_draw_arrays GL_OES_packed_depth_stencil";

/* The extensions of an OpenGL ES 2.0 context. */
static const char kExtensionsES2[] =
    "GL_OES_element_index_uint GL_OES_mapbuffer GL_OES_texture_npot GL_OES_rgb8_rgba8 GL_OES_depth24 "
    "GL_OES_stencil8 GL_OES_depth_texture GL_OES_standard_derivatives GL_OES_fragment_precision_high "
    "GL_OES_vertex_array_object GL_OES_vertex_half_float GL_EXT_texture_filter_anisotropic "
    "GL_EXT_blend_minmax GL_EXT_texture_compression_dxt1 GL_EXT_multi_draw_arrays GL_OES_get_program_binary "
    "GL_EXT_texture_storage GL_KHR_robustness GL_OES_packed_depth_stencil GL_EXT_texture_rg";

/* The strings of each API (sgl_profile): the version, the extensions,
 * and the shading language version (NULL when the API has none). */
static const struct {
  const char *version, *extensions, *glsl;
} kProfiles[] = {
    {kVersion, kExtensions, kShadingLanguageVersion},
    {"OpenGL ES-CM 1.1", kExtensionsES1, NULL},
    {"OpenGL SC 1.0", "GL_EXT_paletted_texture GL_EXT_shared_texture_palette", NULL},
    {"OpenGL ES 2.0 softgl", kExtensionsES2, "OpenGL ES GLSL ES 1.00"},
    {"OpenGL SC 2.0 softgl", "GL_OES_get_program_binary GL_EXT_texture_storage GL_KHR_robustness",
     "OpenGL SC GLSL ES 1.00"},
};

/* Gives the extension string of context c. */
static const char *extensions_of(const sgl_context *c) { return kProfiles[c->profile].extensions; }


/* Records error e, if no error is recorded yet. */
void sgl_error(GLenum e) {
  if (sgl_ctx && sgl_ctx->error == GL_NO_ERROR) sgl_ctx->error = e;
}

/* Gives the number of values of the parameter pname of glLightfv,
 * glMaterialfv, glLightModelfv, glTexParameterfv, glTexEnvfv, glTexGenfv
 * and glFogfv. */
int sgl_pname_count(GLenum pname) {
  switch (pname) {
    case GL_AMBIENT:
    case GL_DIFFUSE:
    case GL_SPECULAR:
    case GL_EMISSION:
    case GL_POSITION:
    case GL_AMBIENT_AND_DIFFUSE:
    case GL_LIGHT_MODEL_AMBIENT:
    case GL_TEXTURE_BORDER_COLOR:
    case GL_TEXTURE_ENV_COLOR:
    case GL_OBJECT_PLANE:
    case GL_EYE_PLANE:
    case GL_FOG_COLOR:
    case GL_TEXTURE_CROP_RECT_OES:
      return 4;
    case GL_SPOT_DIRECTION:
    case GL_COLOR_INDEXES:
    case GL_POINT_DISTANCE_ATTENUATION:
      return 3;
    default:
      return 1;
  }
}

/* Gives 1 when the parameter pname is a color, which an integer form
 * gives in the range of the integers. */
int sgl_pname_is_color(GLenum pname) {
  switch (pname) {
    case GL_AMBIENT:
    case GL_DIFFUSE:
    case GL_SPECULAR:
    case GL_EMISSION:
    case GL_AMBIENT_AND_DIFFUSE:
    case GL_LIGHT_MODEL_AMBIENT:
    case GL_TEXTURE_BORDER_COLOR:
    case GL_TEXTURE_ENV_COLOR:
    case GL_FOG_COLOR:
      return 1;
    default:
      return 0;
  }
}

/* Gives the index in sgl_cap of a capability of glEnable, or -1. The
 * texture capabilities are those of the active texture unit. */
int sgl_cap_index(GLenum cap) {
  if (cap >= GL_LIGHT0 && cap < GL_LIGHT0 + SGL_MAX_LIGHTS) return SGL_LIGHT0 + (int)(cap - GL_LIGHT0);
  if (cap >= GL_CLIP_PLANE0 && cap < GL_CLIP_PLANE0 + SGL_MAX_CLIP_PLANES)
    return SGL_CLIP_PLANE0 + (int)(cap - GL_CLIP_PLANE0);
  switch (cap) {
    case GL_ALPHA_TEST: return SGL_ALPHA_TEST;
    case GL_AUTO_NORMAL: return SGL_AUTO_NORMAL;
    case GL_BLEND: return SGL_BLEND;
    case GL_COLOR_MATERIAL: return SGL_COLOR_MATERIAL;
    case GL_CULL_FACE: return SGL_CULL_FACE;
    case GL_DEPTH_TEST: return SGL_DEPTH_TEST;
    case GL_DITHER: return SGL_DITHER;
    case GL_FOG: return SGL_FOG;
    case GL_LIGHTING: return SGL_LIGHTING;
    case GL_LINE_SMOOTH: return SGL_LINE_SMOOTH;
    case GL_LINE_STIPPLE: return SGL_LINE_STIPPLE;
    case GL_COLOR_LOGIC_OP: return SGL_COLOR_LOGIC_OP;
    case GL_INDEX_LOGIC_OP: return SGL_INDEX_LOGIC_OP;
    case GL_NORMALIZE: return SGL_NORMALIZE;
    case GL_RESCALE_NORMAL: return SGL_RESCALE_NORMAL;
    case GL_MULTISAMPLE: return SGL_MULTISAMPLE;
    case GL_SAMPLE_ALPHA_TO_COVERAGE: return SGL_SAMPLE_ALPHA_TO_COVERAGE;
    case GL_SAMPLE_ALPHA_TO_ONE: return SGL_SAMPLE_ALPHA_TO_ONE;
    case GL_SAMPLE_COVERAGE: return SGL_SAMPLE_COVERAGE;
    case GL_COLOR_SUM: return SGL_COLOR_SUM;
    case GL_SHARED_TEXTURE_PALETTE_EXT: return SGL_SHARED_TEXTURE_PALETTE;
    case GL_STENCIL_TEST_TWO_SIDE_EXT: return SGL_STENCIL_TEST_TWO_SIDE;
    case GL_POINT_SPRITE_ARB: return SGL_POINT_SPRITE;
    case GL_VERTEX_PROGRAM_ARB: return SGL_VERTEX_PROGRAM;
    case GL_FRAGMENT_PROGRAM_ARB: return SGL_FRAGMENT_PROGRAM;
    case GL_VERTEX_PROGRAM_POINT_SIZE_ARB: return SGL_VERTEX_PROGRAM_POINT_SIZE;
    case GL_VERTEX_PROGRAM_TWO_SIDE_ARB: return SGL_VERTEX_PROGRAM_TWO_SIDE;
    case GL_REGISTER_COMBINERS_NV: return SGL_REGISTER_COMBINERS;
    case GL_PER_STAGE_CONSTANTS_NV: return SGL_PER_STAGE_CONSTANTS;
    case GL_FRAGMENT_SHADER_ATI: return SGL_FRAGMENT_SHADER_ATI;
    case GL_FRAMEBUFFER_SRGB_EXT: return SGL_FRAMEBUFFER_SRGB;
    case GL_RASTERIZER_DISCARD: return SGL_RASTERIZER_DISCARD;
    case GL_COLOR_TABLE: return SGL_COLOR_TABLE;
    case GL_POST_CONVOLUTION_COLOR_TABLE: return SGL_POST_CONVOLUTION_COLOR_TABLE;
    case GL_POST_COLOR_MATRIX_COLOR_TABLE: return SGL_POST_COLOR_MATRIX_COLOR_TABLE;
    case GL_CONVOLUTION_1D: return SGL_CONVOLUTION_1D;
    case GL_CONVOLUTION_2D: return SGL_CONVOLUTION_2D;
    case GL_SEPARABLE_2D: return SGL_SEPARABLE_2D;
    case GL_HISTOGRAM: return SGL_HISTOGRAM;
    case GL_MINMAX: return SGL_MINMAX;
    case GL_POINT_SMOOTH: return SGL_POINT_SMOOTH;
    case GL_POLYGON_SMOOTH: return SGL_POLYGON_SMOOTH;
    case GL_POLYGON_STIPPLE: return SGL_POLYGON_STIPPLE;
    case GL_SCISSOR_TEST: return SGL_SCISSOR_TEST;
    case GL_STENCIL_TEST: return SGL_STENCIL_TEST;
    case GL_TEXTURE_1D: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_TEXTURE_1D);
    case GL_TEXTURE_2D: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_TEXTURE_2D);
    case GL_TEXTURE_3D: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_TEXTURE_3D);
    case GL_TEXTURE_CUBE_MAP: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_TEXTURE_CUBE_MAP);
    case GL_TEXTURE_RECTANGLE_ARB: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_TEXTURE_RECTANGLE);
    case GL_TEXTURE_GEN_S: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_GEN_S);
    case GL_TEXTURE_GEN_T: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_GEN_T);
    case GL_TEXTURE_GEN_R: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_GEN_R);
    case GL_TEXTURE_GEN_Q: return SGL_UCAP(sgl_ctx->a.active_texture, SGL_U_GEN_Q);
    case GL_POLYGON_OFFSET_FILL: return SGL_POLYGON_OFFSET_FILL;
    case GL_POLYGON_OFFSET_LINE: return SGL_POLYGON_OFFSET_LINE;
    case GL_POLYGON_OFFSET_POINT: return SGL_POLYGON_OFFSET_POINT;
    case GL_MAP1_VERTEX_3: return SGL_MAP1_VERTEX_3;
    case GL_MAP1_VERTEX_4: return SGL_MAP1_VERTEX_4;
    case GL_MAP1_NORMAL: return SGL_MAP1_NORMAL;
    case GL_MAP1_COLOR_4: return SGL_MAP1_COLOR_4;
    case GL_MAP1_TEXTURE_COORD_1: return SGL_MAP1_TEXTURE_COORD_1;
    case GL_MAP1_TEXTURE_COORD_2: return SGL_MAP1_TEXTURE_COORD_2;
    case GL_MAP1_TEXTURE_COORD_3: return SGL_MAP1_TEXTURE_COORD_3;
    case GL_MAP1_TEXTURE_COORD_4: return SGL_MAP1_TEXTURE_COORD_4;
    case GL_MAP1_INDEX: return SGL_MAP1_INDEX;
    case GL_MAP2_VERTEX_3: return SGL_MAP2_VERTEX_3;
    case GL_MAP2_VERTEX_4: return SGL_MAP2_VERTEX_4;
    case GL_MAP2_NORMAL: return SGL_MAP2_NORMAL;
    case GL_MAP2_COLOR_4: return SGL_MAP2_COLOR_4;
    case GL_MAP2_TEXTURE_COORD_1: return SGL_MAP2_TEXTURE_COORD_1;
    case GL_MAP2_TEXTURE_COORD_2: return SGL_MAP2_TEXTURE_COORD_2;
    case GL_MAP2_TEXTURE_COORD_3: return SGL_MAP2_TEXTURE_COORD_3;
    case GL_MAP2_TEXTURE_COORD_4: return SGL_MAP2_TEXTURE_COORD_4;
    case GL_MAP2_INDEX: return SGL_MAP2_INDEX;
    default: return -1;
  }
}

/* Sets the attribute state of a new context to the values of the
 * specification. */
static void init_attrib(sgl_attrib *a) {
  int i;
  memset(a, 0, sizeof *a);
  a->enabled[SGL_DITHER] = 1;
  sgl_rc_init(&a->rc);
  a->color[0] = a->color[1] = a->color[2] = a->color[3] = 1.0f;
  a->normal[2] = 1.0f;
  a->index = 1.0f;
  a->raster_pos[3] = 1.0f;
  for (i = 0; i < SGL_MAX_VERTEX_ATTRIBS; i++) a->vattrib[i][3] = 1.0f;
  a->raster_color[0] = a->raster_color[1] = a->raster_color[2] = a->raster_color[3] = 1.0f;
  a->raster_sec[3] = 1.0f;
  for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) {
    sgl_unit_attrib *u = &a->unit[i];
    int k;
    a->tex[i][3] = 1.0f;
    a->raster_tex[i][3] = 1.0f;
    u->env_mode = GL_MODULATE;
    u->combine_rgb = u->combine_alpha = GL_MODULATE;
    u->src_rgb[0] = u->src_alpha[0] = GL_TEXTURE;
    u->src_rgb[1] = u->src_alpha[1] = GL_PREVIOUS;
    u->src_rgb[2] = u->src_alpha[2] = GL_CONSTANT;
    u->op_rgb[0] = u->op_rgb[1] = GL_SRC_COLOR;
    u->op_rgb[2] = GL_SRC_ALPHA;
    u->op_alpha[0] = u->op_alpha[1] = u->op_alpha[2] = GL_SRC_ALPHA;
    u->rgb_scale = u->alpha_scale = 1.0f;
    for (k = 0; k < 4; k++) u->gen_mode[k] = GL_EYE_LINEAR;
    u->gen_object[0][0] = u->gen_eye[0][0] = 1.0f;
    u->gen_object[1][1] = u->gen_eye[1][1] = 1.0f;
  }
  a->raster_valid = GL_TRUE;
  a->edge = GL_TRUE;
  a->color2[3] = 1.0f;
  a->point_size = 1.0f;
  a->point_max = SGL_MAX_POINT_SIZE;
  a->point_fade = 1.0f;
  a->sprite_r_mode = GL_ZERO;
  a->sprite_origin = GL_UPPER_LEFT;
  a->point_atten[0] = 1.0f;
  a->line_width = 1.0f;
  a->line_repeat = 1;
  a->line_pattern = 0xFFFF;
  a->cull_face = GL_BACK;
  a->front_face = GL_CCW;
  a->polygon_mode[0] = a->polygon_mode[1] = GL_FILL;
  for (i = 0; i < 32; i++) a->stipple[i] = 0xFFFFFFFFu;
  a->zoom_x = a->zoom_y = 1.0f;
  a->red_scale = a->green_scale = a->blue_scale = a->alpha_scale = a->depth_scale = 1.0f;
  a->read_buffer = GL_BACK;
  for (i = 0; i < SGL_MAX_LIGHTS; i++) {
    sgl_light *l = &a->light[i];
    l->ambient[3] = 1.0f;
    if (i == 0) {
      l->diffuse[0] = l->diffuse[1] = l->diffuse[2] = l->diffuse[3] = 1.0f;
      l->specular[0] = l->specular[1] = l->specular[2] = l->specular[3] = 1.0f;
    } else {
      l->diffuse[3] = l->specular[3] = 1.0f;
    }
    l->position[2] = 1.0f;
    l->spot_dir[2] = -1.0f;
    l->spot_cutoff = 180.0f;
    l->attenuation[0] = 1.0f;
    sgl_light_changed(l);
  }
  for (i = 0; i < 2; i++) {
    sgl_material *m = &a->material[i];
    m->ambient[0] = m->ambient[1] = m->ambient[2] = 0.2f;
    m->ambient[3] = 1.0f;
    m->diffuse[0] = m->diffuse[1] = m->diffuse[2] = 0.8f;
    m->diffuse[3] = 1.0f;
    m->specular[3] = 1.0f;
    m->emission[3] = 1.0f;
    m->indexes[1] = m->indexes[2] = 1.0f;
    {
      int k;
      for (k = 0; k < SGL_SHINE_CACHE; k++) m->shine_of[k] = -1.0f;
    }
    sgl_material_changed(m);
  }
  a->model_ambient[0] = a->model_ambient[1] = a->model_ambient[2] = 0.2f;
  a->model_ambient[3] = 1.0f;
  a->shade_model = GL_SMOOTH;
  a->color_material_face = GL_FRONT_AND_BACK;
  a->color_material_mode = GL_AMBIENT_AND_DIFFUSE;
  a->color_control = GL_SINGLE_COLOR;
  a->fog_mode = GL_EXP;
  a->fog_density = 1.0f;
  a->fog_end = 1.0f;
  a->fog_source = GL_FRAGMENT_DEPTH;
  a->depth_func = GL_LESS;
  a->depth_mask = GL_TRUE;
  a->clear_depth = 1.0;
  a->alpha_func = GL_ALWAYS;
  a->blend_src = GL_ONE;
  a->blend_dst = GL_ZERO;
  a->blend_src_alpha = GL_ONE;
  a->blend_dst_alpha = GL_ZERO;
  a->blend_eq = GL_FUNC_ADD;
  a->blend_eq_alpha = GL_FUNC_ADD;
  a->logic_op = GL_COPY;
  a->draw_buffers[0] = GL_BACK;
  a->color_mask[0] = a->color_mask[1] = a->color_mask[2] = a->color_mask[3] = GL_TRUE;
  memset(a->color_mask_i, GL_TRUE, sizeof a->color_mask_i);
  a->index_mask = 0xFFFFFFFFu;
  a->stencil_func = GL_ALWAYS;
  a->stencil_fail = a->stencil_zfail = a->stencil_zpass = GL_KEEP;
  a->stencil_mask = a->stencil_writemask = 0xFFFFFFFFu;
  for (i = 0; i < 2; i++) {
    a->stencil_back[i].func = GL_ALWAYS;
    a->stencil_back[i].fail = a->stencil_back[i].zfail = a->stencil_back[i].zpass = GL_KEEP;
    a->stencil_back[i].ref = 0;
    a->stencil_back[i].mask = a->stencil_back[i].writemask = 0xFFFFFFFFu;
  }
  a->stencil_face = GL_FRONT;
  a->depth_far = 1.0;
  a->matrix_mode = GL_MODELVIEW;
  a->hint_perspective = a->hint_point = a->hint_line = a->hint_polygon = a->hint_fog = GL_DONT_CARE;
  a->hint_compression = GL_DONT_CARE;
  a->hint_mipmap = GL_DONT_CARE;
  a->hint_derivative = GL_DONT_CARE;
  a->hint_clip_volume = GL_DONT_CARE;
  for (i = 0; i < 4; i++) a->post_conv_scale[i] = a->post_cm_scale[i] = 1.0f;
  a->enabled[SGL_MULTISAMPLE] = 1;
  a->sample_coverage = 1.0f;
  a->grid1_n = a->grid2_un = a->grid2_vn = 1;
  a->grid1_u2 = a->grid2_u2 = a->grid2_v2 = 1.0f;
}

/* Sets the client state of a new context to the values of the
 * specification. */
void sgl_init_client(sgl_client *c) {
  int u;
  memset(c, 0, sizeof *c);
  c->vertex.size = c->color.size = 4;
  c->vertex.type = c->normal.type = c->color.type = GL_FLOAT;
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    c->tex[u].size = 4;
    c->tex[u].type = GL_FLOAT;
  }
  c->normal.size = 3;
  c->color2.size = 3;
  c->color2.type = c->fog.type = c->psize.type = GL_FLOAT;
  c->fog.size = c->psize.size = 1;
  c->index.type = GL_FLOAT;
  c->index.size = 1;
  c->pack.alignment = c->unpack.alignment = 4;
}

/* Makes a new set of shared objects. */
static sgl_shared *new_shared(void) {
  sgl_shared *s = (sgl_shared *)calloc(1, sizeof *s);
  if (!s) return NULL;
  s->refs = 1;
  s->next_list = 1;
  s->next_texture = 1;
  s->next_buffer = 1;
  return s;
}

/* Lets go of a set of shared objects, and frees it after its last user. */
static void release_shared(sgl_shared *s) {
  if (!s || --s->refs > 0) return;
  sgl_list_free_all(s);
  sgl_texture_free_all(s);
  sgl_buffer_free_all(s);
  sgl_program_free_shared(s);
  sgl_atifs_free_shared(s);
  sgl_glsl_free_shared(s);
  sgl_renderbuffer_free_all(s);
  free(s);
}

/* Makes a rendering context (see softgl.h). */
sgl_context *sgl_create_context(sgl_context *share) {
  sgl_context *c = (sgl_context *)calloc(1, sizeof *c);
  int u, ok;
  if (!c) return NULL;
  if (share) {
    c->shared = share->shared;
    c->shared->refs++;
  } else {
    c->shared = new_shared();
    if (!c->shared) {
      free(c);
      return NULL;
    }
  }
  c->table = &sgl_exec_table;
  c->error = GL_NO_ERROR;
  init_attrib(&c->a);
  c->clamp_vertex = GL_TRUE;
  c->clamp_fragment = GL_FIXED_ONLY;
  c->clamp_read = GL_FIXED_ONLY;
  c->shared_palette_format = GL_RGBA;
  c->shared_palette_serial = sgl_new_serial();
  sgl_init_client(&c->c);
  sgl_stack_init(&c->modelview, SGL_MODELVIEW_DEPTH);
  sgl_stack_init(&c->projection, SGL_PROJECTION_DEPTH);
  sgl_stack_init(&c->color_matrix, SGL_COLOR_MATRIX_DEPTH);
  c->color_matrix_identity = 1;
  ok = c->modelview.base && c->projection.base && c->color_matrix.base;
  for (u = 0; u < SGL_MAX_PROGRAM_MATRICES; u++) {
    sgl_stack_init(&c->program_matrix[u], SGL_PROGRAM_MATRIX_DEPTH);
    if (!c->program_matrix[u].base) ok = 0;
  }
  for (u = 0; u < SGL_MAX_TEXTURE_UNITS; u++) {
    sgl_stack_init(&c->texture[u], SGL_TEXTURE_DEPTH);
    if (!c->texture[u].base) ok = 0;
    c->texture_identity[u] = 1;
  }
  if (!ok) {
    sgl_destroy_context(c);
    return NULL;
  }
  c->stack = &c->modelview;
  c->mvp_dirty = c->inv_dirty = 1;
  c->prim = SGL_NO_PRIM;
  c->render_mode = GL_RENDER;
  sgl_vertex_init(c);
  sgl_texture_init(c);
  sgl_eval_init(c);
  return c;
}

/* Makes a context of the API profile with the shared objects of share. */
static sgl_context *create_profile(sgl_context *share, int profile) {
  sgl_context *c = sgl_create_context(share);
  if (c) c->profile = profile;
  return c;
}

/* Makes an OpenGL ES rendering context (see softgl.h). */
sgl_context *sgl_create_es_context(sgl_context *share, int version) {
  if (version == 1) return create_profile(share, SGL_PROFILE_ES1);
  if (version == 2) return create_profile(share, SGL_PROFILE_ES2);
  return NULL;
}

/* Makes an OpenGL SC rendering context (see softgl.h). */
sgl_context *sgl_create_sc_context(sgl_context *share, int version) {
  if (version == 1) return create_profile(share, SGL_PROFILE_SC1);
  if (version == 2) return create_profile(share, SGL_PROFILE_SC2);
  return NULL;
}

/* Makes a rendering context in color index mode (see softgl.h). */
sgl_context *sgl_create_index_context(sgl_context *share, int index_bits) {
  sgl_context *c;
  if (index_bits < 1 || index_bits > 16) return NULL;
  c = sgl_create_context(share);
  if (!c) return NULL;
  c->index_mode = 1;
  c->index_bits = index_bits;
  c->index_max = (1u << index_bits) - 1u;
  c->a.index_mask = c->index_max;
  return c;
}

/* Destroys a rendering context (see softgl.h). */
void sgl_destroy_context(sgl_context *c) {
  int i;
  if (!c) return;
  if (sgl_ctx == c) sgl_make_current(NULL);
  sgl_fb_free_all(c);
  sgl_texture_release(c);
  sgl_client_refs(&c->c, -1);
  sgl_pixel_refs(&c->c, -1);
  for (i = 0; i < c->client_depth; i++) {
    sgl_client_refs(&c->client_stack[i], -1);
    sgl_pixel_refs(&c->client_stack[i], -1);
  }
  sgl_query_free_all(c);
  sgl_xfb_free(c);
  sgl_vao_free_all(c);
  free(c->ext_copy);
  free((void *)c->ext_names);
  sgl_rc_free(c);
  sgl_atifs_free(c);
  sgl_program_free(c);
  sgl_glsl_free(c);
  release_shared(c->shared);
  sgl_stack_free(&c->modelview);
  sgl_stack_free(&c->projection);
  sgl_stack_free(&c->color_matrix);
  sgl_imaging_free(c);
  for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) sgl_stack_free(&c->texture[i]);
  for (i = 0; i < SGL_MAX_PROGRAM_MATRICES; i++) sgl_stack_free(&c->program_matrix[i]);
  sgl_eval_free(c);
  for (i = 0; i < 10; i++) free(c->pixel_map[i]);
  free(c->verts);
  free(c->clipverts);
  c->color = NULL; /* sgl_set_backend makes no new buffers */
  sgl_set_backend(c, NULL, NULL);
  free(c->accum);
  free(c);
}

/* Makes ctx current (see softgl.h). */
int sgl_make_current(sgl_context *c) {
  sgl_ctx = c;
  sgl_cur = c ? c->table : &sgl_nop_table;
  return 1;
}

/* Gives the current context (see softgl.h). */
sgl_context *sgl_get_current(void) { return sgl_ctx; }

/* Points a context at a color buffer and sizes its other buffers
 * (see softgl.h). */
static int set_buffer(sgl_context *c, int w, int h, void *pixels, long rowpixels) {
  size_t n;
  /* The rasterizer multiplies rows and columns in 16 bits. */
  if (!c || w < 0 || h < 0 || w > SGL_MAX_SIZE || h > SGL_MAX_SIZE || rowpixels < w ||
      rowpixels > SGL_MAX_SIZE)
    return 0;
  n = (size_t)w * (size_t)h;
  if (n != c->depth_size || !c->depth || c->ms_planes != (c->ms_samples ? c->ms_samples : 1)) {
    /* Multisample: a depth buffer (and later a stencil buffer) of a
     * plane for each sample, and the colors of the samples. */
    int planes = c->ms_samples ? c->ms_samples : 1;
    size_t all = (n ? n : 1) * (size_t)planes;
    sgl_depth_t *d;
    uint32_t *mc = NULL;
    sgl_be_wait(c);
    d = (sgl_depth_t *)sgl_be_alloc(c, all * sizeof *d, 0);
    if (!d) return 0;
    if (planes > 1 && !(mc = (uint32_t *)malloc(all * sizeof *mc))) {
      sgl_be_free(c, d);
      return 0;
    }
    /* A new size also stops the use of the memory of the caller. */
    sgl_free_window_depth(c);
    c->depth = d;
    c->stencil = NULL; /* made on first use */
    c->ms_color = mc;
    c->ms_planes = planes;
    free(c->accum);
    c->accum = NULL;
    c->depth_size = n;
    memset(d, 0xFF, all * sizeof *d);
    if (mc) {
      /* The samples start with the pixels of the color buffer. */
      int y, s;
      for (s = 0; s < planes; s++)
        for (y = 0; y < h; y++) {
          uint32_t *dst = mc + (size_t)s * n + (size_t)y * (size_t)w;
          if (pixels)
            memcpy(dst, (const uint32_t *)pixels + (size_t)y * (size_t)rowpixels, (size_t)w * sizeof *dst);
          else
            memset(dst, 0, (size_t)w * sizeof *dst);
        }
    }
  }
  c->color = (uint32_t *)pixels;
  c->width = w;
  c->height = h;
  c->rowpixels = rowpixels;
  /* The first context of a window gets a viewport and a scissor box
   * that cover the window. */
  if (c->a.viewport[2] == 0 && c->a.viewport[3] == 0) {
    c->a.viewport[2] = c->a.scissor[2] = w;
    c->a.viewport[3] = c->a.scissor[3] = h;
  }
  return 1;
}

/* Points a context at a color buffer and sizes its other buffers
 * (see softgl.h). The change is to the window buffers, also while a
 * framebuffer object is bound. */
int sgl_set_buffer(sgl_context *c, int w, int h, void *pixels, long rowpixels) {
  sgl_framebuffer *f;
  int ok;
  if (!c) return 0;
  f = sgl_fb_suspend(c);
  ok = set_buffer(c, w, h, pixels, rowpixels);
  /* The extra color buffers have the old size. */
  memset(c->mrt_color, 0, sizeof c->mrt_color);
  c->mrt = 0;
  sgl_fb_resume(c, f);
  return ok;
}

/* Points the window color buffers 1 to n of a context at memory of the
 * caller (see softgl.h). */
int sgl_set_color_buffers(sgl_context *c, int n, void *const *pixels, const long *rowpixels) {
  sgl_framebuffer *f;
  int i;
  int ok = 1;
  if (!c || n < 0 || n >= SGL_MAX_DRAW_BUFFERS || (n && (!pixels || !rowpixels)) || c->index_mode)
    return 0;
  f = sgl_fb_suspend(c);
  for (i = 0; i < n; i++)
    if (!pixels[i] || rowpixels[i] < c->width) ok = 0;
  if (ok && c->color) {
    sgl_be_wait(c);
    memset(c->mrt_color, 0, sizeof c->mrt_color);
    for (i = 0; i < n; i++) {
      c->mrt_color[i + 1] = (uint32_t *)pixels[i];
      c->mrt_rowpixels[i + 1] = rowpixels[i];
    }
    c->mrt = n ? n + 1 : 0;
  } else {
    ok = 0;
  }
  sgl_fb_resume(c, f);
  return ok;
}

/* Gives a context sample buffers for multisample antialiasing (see
 * softgl.h). */
int sgl_set_samples(sgl_context *c, int samples) {
  sgl_framebuffer *f;
  int ok = 1, old;
  if (!c || (samples != 0 && samples != SGL_MS_SAMPLES) || c->index_mode) return samples == 0;
  if (samples == c->ms_samples) return 1;
  f = sgl_fb_suspend(c);
  old = c->ms_samples;
  c->ms_samples = samples;
  if (c->depth && !set_buffer(c, c->width, c->height, c->color, c->rowpixels)) {
    c->ms_samples = old;
    ok = 0;
  }
  sgl_fb_resume(c, f);
  return ok;
}

/* Gives the bits of each element of a depth buffer (see softgl.h). */
int sgl_depth_bits(void) { return SGL_DEPTH_BITS; }

/* Points the window stencil buffer of c at stencil, memory of the
 * caller, or at a buffer of softgl for NULL. */
static void set_stencil(sgl_context *c, void *stencil) {
  if (stencil && stencil == (void *)c->stencil) {
    c->ext_stencil = 1;
    return;
  }
  if (!stencil && !c->ext_stencil) return;
  if (!c->ext_stencil) sgl_be_free(c, c->stencil);
  /* NULL: softgl makes a buffer on first use (sgl_need_stencil). */
  c->stencil = (uint8_t *)stencil;
  c->ext_stencil = stencil != NULL;
}

/* Points the window buffers of c at depth and stencil memory of the
 * caller. NULL gives back a buffer of softgl (see softgl.h). */
static int set_depth_buffer(sgl_context *c, void *depth, void *stencil) {
  /* A context with sample buffers keeps a plane for each sample. */
  if (!c->depth_size || c->ms_planes > 1) return 0;
  sgl_be_wait(c);
  if (depth) {
    if (!c->ext_depth && depth != (void *)c->depth) sgl_be_free(c, c->depth);
    c->depth = (sgl_depth_t *)depth;
    c->ext_depth = 1;
  } else if (c->ext_depth) {
    /* A buffer of softgl again, cleared to the far value. */
    sgl_depth_t *d = (sgl_depth_t *)sgl_be_alloc(c, c->depth_size * sizeof *d, 0);
    if (!d) return 0;
    memset(d, 0xFF, c->depth_size * sizeof *d);
    c->depth = d;
    c->ext_depth = 0;
  }
  set_stencil(c, stencil);
  return 1;
}

/* Points the window buffers of a context at depth and stencil memory
 * of the caller (see softgl.h). */
int sgl_set_depth_buffer(sgl_context *c, void *depth, void *stencil) {
  sgl_framebuffer *f;
  int ok;
  if (!c) return 0;
  f = sgl_fb_suspend(c);
  ok = set_depth_buffer(c, depth, stencil);
  sgl_fb_resume(c, f);
  return ok;
}

/* Copies the groups of state in mask (see softgl.h). */
int sgl_copy_context(sgl_context *from, sgl_context *to, unsigned long mask) {
  sgl_context *keep = sgl_ctx;
  if (!from || !to) return 0;
  /* The copy is a push in one context and a pop in the other. */
  sgl_make_current(from);
  sgl_PushAttrib((GLbitfield)mask);
  if (from->attrib_depth == 0) {
    sgl_make_current(keep);
    return 0;
  }
  sgl_make_current(to);
  if (to->attrib_depth < SGL_ATTRIB_DEPTH) {
    to->attrib_stack[to->attrib_depth++] = from->attrib_stack[--from->attrib_depth];
    sgl_PopAttrib();
  } else {
    from->attrib_depth--;
  }
  sgl_make_current(keep);
  return 1;
}

/* Shares the lists and textures of from with ctx (see softgl.h). */
int sgl_share_lists(sgl_context *from, sgl_context *c) {
  if (!from || !c) return 0;
  if (from->shared == c->shared) return 1;
  release_shared(c->shared);
  c->shared = from->shared;
  c->shared->refs++;
  return 1;
}

/* Gives an extension function by name (see softgl.h). */
void *sgl_get_proc(const char *name) {
  const struct sgl_proc *p;
  if (!name) return NULL;
  for (p = sgl_extension_procs; p->name; p++)
    if (strcmp(p->name, name) == 0) return (void *)p->fn;
  return NULL;
}

/* Gives the current context, and records GL_INVALID_OPERATION when the
 * call is between glBegin and glEnd. Gives NULL then. */
static sgl_context *outside(void) {
  sgl_context *c = sgl_ctx;
  if (c->prim != SGL_NO_PRIM) {
    sgl_error(GL_INVALID_OPERATION);
    return NULL;
  }
  return c;
}

/* Turns a capability on or off. */
static void set_cap(GLenum cap, int on) {
  sgl_context *c = outside();
  int i;
  if (!c) return;
  i = sgl_cap_index(cap);
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.enabled[i] = (uint8_t)(on ? 1 : 0);
  /* OpenGL 3.0: glEnable(GL_BLEND) is for all the draw buffers. */
  if (i == SGL_BLEND) memset(c->a.blend_i, on ? 1 : 0, sizeof c->a.blend_i);
}

/* glEnable: turns a capability on. */
void APIENTRY sgl_Enable(GLenum cap) { set_cap(cap, 1); }

/* glDisable: turns a capability off. */
void APIENTRY sgl_Disable(GLenum cap) { set_cap(cap, 0); }

/* Gives the array of the client state for a cap of glEnableClientState. */
static sgl_array *client_array(GLenum cap) {
  sgl_context *c = sgl_ctx;
  switch (cap) {
    case GL_VERTEX_ARRAY: return &c->c.vertex;
    case GL_NORMAL_ARRAY: return &c->c.normal;
    case GL_COLOR_ARRAY: return &c->c.color;
    case GL_INDEX_ARRAY: return &c->c.index;
    case GL_TEXTURE_COORD_ARRAY: return &c->c.tex[c->c.client_active];
    case GL_EDGE_FLAG_ARRAY: return &c->c.edge;
    case GL_SECONDARY_COLOR_ARRAY: return &c->c.color2;
    case GL_FOG_COORDINATE_ARRAY: return &c->c.fog;
    case GL_POINT_SIZE_ARRAY_OES: return &c->c.psize;
    default:
      /* GL_NV_vertex_program: the arrays of the vertex attributes. */
      if (cap >= GL_VERTEX_ATTRIB_ARRAY0_NV && cap < GL_VERTEX_ATTRIB_ARRAY0_NV + SGL_MAX_VERTEX_ATTRIBS)
        return &c->c.attrib[cap - GL_VERTEX_ATTRIB_ARRAY0_NV];
      return NULL;
  }
}

/* glIsEnabled: tells if a capability or an array is on. */
GLboolean APIENTRY sgl_IsEnabled(GLenum cap) {
  sgl_array *arr = client_array(cap);
  int i;
  if (arr) return arr->enabled;
  i = sgl_cap_index(cap);
  if (i < 0) {
    sgl_error(GL_INVALID_ENUM);
    return GL_FALSE;
  }
  return sgl_ctx->a.enabled[i] ? GL_TRUE : GL_FALSE;
}

/* glEnableClientState: turns an array on. */
void APIENTRY sgl_EnableClientState(GLenum cap) {
  sgl_array *arr = client_array(cap);
  if (!arr) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  arr->enabled = GL_TRUE;
}

/* glDisableClientState: turns an array off. */
void APIENTRY sgl_DisableClientState(GLenum cap) {
  sgl_array *arr = client_array(cap);
  if (!arr) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  arr->enabled = GL_FALSE;
}

/* glGetError: gives the recorded error and clears it. */
GLenum APIENTRY sgl_GetError(void) {
  GLenum e = sgl_ctx->error;
  sgl_ctx->error = GL_NO_ERROR;
  return e;
}

/* glGetString: gives the vendor, renderer, version or extensions. */
const GLubyte *APIENTRY sgl_GetString(GLenum name) {
  switch (name) {
    case GL_VENDOR: return (const GLubyte *)kVendor;
    case GL_RENDERER:
      if (sgl_ctx->be && sgl_ctx->be->renderer) return (const GLubyte *)sgl_ctx->be->renderer;
      return (const GLubyte *)kRenderer;
    case GL_VERSION: return (const GLubyte *)kProfiles[sgl_ctx->profile].version;
    case GL_EXTENSIONS: return (const GLubyte *)extensions_of(sgl_ctx);
    case GL_SHADING_LANGUAGE_VERSION:
      /* OpenGL ES 1.1 and OpenGL SC 1.0 have no shading language. */
      if (!kProfiles[sgl_ctx->profile].glsl) break;
      return (const GLubyte *)kProfiles[sgl_ctx->profile].glsl;
    case GL_PROGRAM_ERROR_STRING_ARB: return (const GLubyte *)sgl_program_error_string(sgl_ctx);
    default: break;
  }
  sgl_error(GL_INVALID_ENUM);
  return NULL;
}

/* glSampleCoverage: sets the coverage of the samples. There is no
 * multisample buffer, so the value has no effect. */
void APIENTRY sgl_SampleCoverage(GLclampf value, GLboolean invert) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.sample_coverage = sgl_clamp01(value);
  c->a.sample_invert = invert ? GL_TRUE : GL_FALSE;
}

/* glHint: sets a hint. The perspective hint GL_FASTEST turns the
 * perspective correction of textures off. */
void APIENTRY sgl_Hint(GLenum target, GLenum mode) {
  sgl_context *c = outside();
  if (!c) return;
  if (mode != GL_FASTEST && mode != GL_NICEST && mode != GL_DONT_CARE) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (target) {
    case GL_PERSPECTIVE_CORRECTION_HINT: c->a.hint_perspective = mode; break;
    case GL_POINT_SMOOTH_HINT: c->a.hint_point = mode; break;
    case GL_LINE_SMOOTH_HINT: c->a.hint_line = mode; break;
    case GL_POLYGON_SMOOTH_HINT: c->a.hint_polygon = mode; break;
    case GL_FOG_HINT: c->a.hint_fog = mode; break;
    case GL_TEXTURE_COMPRESSION_HINT: c->a.hint_compression = mode; break;
    case GL_GENERATE_MIPMAP_HINT: c->a.hint_mipmap = mode; break;
    case GL_CLIP_VOLUME_CLIPPING_HINT_EXT: c->a.hint_clip_volume = mode; break;
    case GL_FRAGMENT_SHADER_DERIVATIVE_HINT: c->a.hint_derivative = mode; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glCullFace: sets the faces that culling removes. */
void APIENTRY sgl_CullFace(GLenum mode) {
  sgl_context *c = outside();
  if (!c) return;
  if (mode != GL_FRONT && mode != GL_BACK && mode != GL_FRONT_AND_BACK) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.cull_face = mode;
}

/* glFrontFace: sets the winding of the front faces. */
void APIENTRY sgl_FrontFace(GLenum mode) {
  sgl_context *c = outside();
  if (!c) return;
  if (mode != GL_CW && mode != GL_CCW) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.front_face = mode;
}

/* glLineWidth: sets the width of the lines. */
void APIENTRY sgl_LineWidth(GLfloat width) {
  sgl_context *c = outside();
  if (!c) return;
  if (width <= 0.0f) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  c->a.line_width = width;
}

/* glPointSize: sets the size of the points. */
void APIENTRY sgl_PointSize(GLfloat size) {
  sgl_context *c = outside();
  if (!c) return;
  if (size <= 0.0f) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  c->a.point_size = size;
}

/* glLineStipple: sets the stipple pattern of the lines. */
void APIENTRY sgl_LineStipple(GLint factor, GLushort pattern) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.line_repeat = factor < 1 ? 1 : (factor > 256 ? 256 : factor);
  c->a.line_pattern = pattern;
}

/* glPolygonMode: sets how the polygons of the faces are drawn. */
void APIENTRY sgl_PolygonMode(GLenum face, GLenum mode) {
  sgl_context *c = outside();
  if (!c) return;
  if (mode != GL_POINT && mode != GL_LINE && mode != GL_FILL) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (face == GL_FRONT || face == GL_FRONT_AND_BACK) c->a.polygon_mode[0] = mode;
  if (face == GL_BACK || face == GL_FRONT_AND_BACK) c->a.polygon_mode[1] = mode;
  if (face != GL_FRONT && face != GL_BACK && face != GL_FRONT_AND_BACK) sgl_error(GL_INVALID_ENUM);
}

/* glPolygonOffset: sets the depth offset of the polygons. */
void APIENTRY sgl_PolygonOffset(GLfloat factor, GLfloat units) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.offset_factor = factor;
  c->a.offset_units = units;
}

/* glShadeModel: sets flat or smooth shading. */
void APIENTRY sgl_ShadeModel(GLenum mode) {
  sgl_context *c = outside();
  if (!c) return;
  if (mode != GL_FLAT && mode != GL_SMOOTH) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.shade_model = mode;
}

/* glScissor: sets the scissor box. */
void APIENTRY sgl_Scissor(GLint x, GLint y, GLsizei w, GLsizei h) {
  sgl_context *c = outside();
  if (!c) return;
  if (w < 0 || h < 0) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  c->a.scissor[0] = x;
  c->a.scissor[1] = y;
  c->a.scissor[2] = w;
  c->a.scissor[3] = h;
}

/* glClearColor: sets the color that glClear gives. OpenGL 3.0: the
 * color is not clamped, because a float color buffer keeps values
 * outside [0, 1]. An 8-bit buffer clamps it. */
void APIENTRY sgl_ClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.clear_color[0] = r;
  c->a.clear_color[1] = g;
  c->a.clear_color[2] = b;
  c->a.clear_color[3] = a;
}

/* glClampColor (OpenGL 3.0): sets the clamp of the vertex colors, of
 * the fragment colors or of the colors of glReadPixels to GL_TRUE,
 * GL_FALSE or GL_FIXED_ONLY (clamp for 8-bit buffers only). */
void APIENTRY sgl_ClampColor(GLenum target, GLenum clamp) {
  sgl_context *c = outside();
  if (!c) return;
  if (clamp != GL_TRUE && clamp != GL_FALSE && clamp != GL_FIXED_ONLY) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  switch (target) {
    case GL_CLAMP_VERTEX_COLOR: c->clamp_vertex = clamp; break;
    case GL_CLAMP_FRAGMENT_COLOR: c->clamp_fragment = clamp; break;
    case GL_CLAMP_READ_COLOR: c->clamp_read = clamp; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* glClearDepth: sets the depth that glClear gives. */
void APIENTRY sgl_ClearDepth(GLclampd depth) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.clear_depth = depth < 0.0 ? 0.0 : (depth > 1.0 ? 1.0 : depth);
}

/* glClearStencil: sets the stencil value that glClear gives. */
void APIENTRY sgl_ClearStencil(GLint s) {
  sgl_context *c = outside();
  if (c) c->a.stencil_clear = s;
}

/* glClearIndex: sets the clear value of the color buffer in color
 * index mode. */
void APIENTRY sgl_ClearIndex(GLfloat i) {
  sgl_context *c = outside();
  if (c) c->a.clear_index = i;
}

/* glClearAccum: sets the color that glClear gives to the accumulation
 * buffer. */
void APIENTRY sgl_ClearAccum(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.clear_accum[0] = r;
  c->a.clear_accum[1] = g;
  c->a.clear_accum[2] = b;
  c->a.clear_accum[3] = a;
}

/* glColorMask: sets which color components are written. */
void APIENTRY sgl_ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.color_mask[0] = r;
  c->a.color_mask[1] = g;
  c->a.color_mask[2] = b;
  c->a.color_mask[3] = a;
  /* OpenGL 3.0: glColorMask is for all the draw buffers. */
  {
    int k;
    for (k = 0; k < SGL_MAX_DRAW_BUFFERS; k++) memcpy(c->a.color_mask_i[k], c->a.color_mask, 4);
  }
}

/* glDepthMask: sets if the depth buffer is written. */
void APIENTRY sgl_DepthMask(GLboolean flag) {
  sgl_context *c = outside();
  if (c) c->a.depth_mask = flag;
}

/* glStencilMask: sets which stencil bits are written. */
void APIENTRY sgl_StencilMask(GLuint mask) {
  sgl_context *c = outside();
  if (!c) return;
  if (c->a.stencil_face == GL_BACK) {
    c->a.stencil_back[1].writemask = mask;
    return;
  }
  c->a.stencil_writemask = c->a.stencil_back[0].writemask = mask;
}

/* glIndexMask: sets the bits of the color indices that can change in
 * color index mode. */
void APIENTRY sgl_IndexMask(GLuint mask) {
  sgl_context *c = outside();
  if (c) c->a.index_mask = mask;
}

/* glIndexf: sets the current color index. */
void APIENTRY sgl_Indexf(GLfloat c) { sgl_ctx->a.index = c; }

/* Tells if f is a blend factor. GL_SRC_ALPHA_SATURATE is a source
 * factor only (src is 1). OpenGL 1.4 lets the source factor be
 * GL_SRC_COLOR and the destination factor be GL_DST_COLOR. */
static int valid_factor(GLenum f, int src) {
  switch (f) {
    case GL_ZERO: case GL_ONE: case GL_SRC_COLOR: case GL_ONE_MINUS_SRC_COLOR:
    case GL_DST_COLOR: case GL_ONE_MINUS_DST_COLOR: case GL_SRC_ALPHA:
    case GL_ONE_MINUS_SRC_ALPHA: case GL_DST_ALPHA: case GL_ONE_MINUS_DST_ALPHA:
    case GL_CONSTANT_COLOR: case GL_ONE_MINUS_CONSTANT_COLOR: case GL_CONSTANT_ALPHA:
    case GL_ONE_MINUS_CONSTANT_ALPHA:
      return 1;
    case GL_SRC_ALPHA_SATURATE: return src;
    default: return 0;
  }
}

/* glBlendFuncSeparate (OpenGL 1.4): sets the blend factors of RGB and
 * of alpha. */
void APIENTRY sgl_BlendFuncSeparate(GLenum srgb, GLenum drgb, GLenum salpha, GLenum dalpha) {
  sgl_context *c = outside();
  if (!c) return;
  if (!valid_factor(srgb, 1) || !valid_factor(drgb, 0) || !valid_factor(salpha, 1) ||
      !valid_factor(dalpha, 0)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.blend_src = srgb;
  c->a.blend_dst = drgb;
  c->a.blend_src_alpha = salpha;
  c->a.blend_dst_alpha = dalpha;
}

/* glBlendFunc: sets the blend factors of RGB and alpha. */
void APIENTRY sgl_BlendFunc(GLenum sfactor, GLenum dfactor) {
  sgl_BlendFuncSeparate(sfactor, dfactor, sfactor, dfactor);
}

/* glBlendColor (OpenGL 1.4): sets the constant color of the blend
 * factors GL_CONSTANT_COLOR and GL_CONSTANT_ALPHA. */
void APIENTRY sgl_BlendColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) {
  sgl_context *c = outside();
  if (!c) return;
  c->a.blend_color[0] = sgl_clamp01(r);
  c->a.blend_color[1] = sgl_clamp01(g);
  c->a.blend_color[2] = sgl_clamp01(b);
  c->a.blend_color[3] = sgl_clamp01(a);
}

/* glBlendEquation (OpenGL 1.4): sets how blending combines the source
 * and the destination. */
void APIENTRY sgl_BlendEquation(GLenum mode) { sgl_BlendEquationSeparate(mode, mode); }

/* Tells if mode is a blend equation. */
static int blend_eq_ok(GLenum mode) {
  return mode == GL_FUNC_ADD || mode == GL_FUNC_SUBTRACT || mode == GL_FUNC_REVERSE_SUBTRACT ||
         mode == GL_MIN || mode == GL_MAX;
}

/* glBlendEquationSeparate (OpenGL 2.0): sets the blend equations of the
 * color and of alpha. */
void APIENTRY sgl_BlendEquationSeparate(GLenum rgb, GLenum alpha) {
  sgl_context *c = outside();
  if (!c) return;
  if (!blend_eq_ok(rgb) || !blend_eq_ok(alpha)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.blend_eq = rgb;
  c->a.blend_eq_alpha = alpha;
}

/* glPointParameterfv (OpenGL 1.4): sets a parameter of the points: the
 * limits of the size, the fade threshold or the distance attenuation. */
void APIENTRY sgl_PointParameterfv(GLenum pname, const GLfloat *params) {
  sgl_context *c = outside();
  if (!c) return;
  switch (pname) {
    case GL_POINT_SIZE_MIN:
    case GL_POINT_SIZE_MAX:
    case GL_POINT_FADE_THRESHOLD_SIZE:
      if (params[0] < 0.0f) {
        sgl_error(GL_INVALID_VALUE);
        return;
      }
      if (pname == GL_POINT_SIZE_MIN)
        c->a.point_min = params[0];
      else if (pname == GL_POINT_SIZE_MAX)
        c->a.point_max = params[0];
      else
        c->a.point_fade = params[0];
      break;
    case GL_POINT_DISTANCE_ATTENUATION:
      c->a.point_atten[0] = params[0];
      c->a.point_atten[1] = params[1];
      c->a.point_atten[2] = params[2];
      break;
    case GL_POINT_SPRITE_R_MODE_NV:
    case GL_POINT_SPRITE_COORD_ORIGIN: {
      GLenum v = sgl_enum(params[0]);
      if (pname == GL_POINT_SPRITE_R_MODE_NV && v != GL_ZERO && v != GL_S && v != GL_R) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (pname == GL_POINT_SPRITE_COORD_ORIGIN && v != GL_LOWER_LEFT && v != GL_UPPER_LEFT) {
        sgl_error(GL_INVALID_ENUM);
        return;
      }
      if (pname == GL_POINT_SPRITE_R_MODE_NV)
        c->a.sprite_r_mode = v;
      else
        c->a.sprite_origin = v;
      break;
    }
    default:
      sgl_error(GL_INVALID_ENUM);
      break;
  }
}

/* glLogicOp: sets the logical operation of the color buffer. */
void APIENTRY sgl_LogicOp(GLenum opcode) {
  sgl_context *c = outside();
  if (!c) return;
  if (opcode < GL_CLEAR || opcode > GL_SET) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.logic_op = opcode;
}

/* Tells if func is a comparison function. */
static int valid_func(GLenum func) {
  return func >= GL_NEVER && func <= GL_ALWAYS;
}

/* Sets the stencil function of the front faces (front), of the back
 * faces of OpenGL 2.0 (back), or of the back faces of
 * GL_EXT_stencil_two_side (ext). */
static void set_stencil_func(sgl_context *c, int front, int back, int ext, GLenum func, GLint ref,
                             GLuint mask) {
  if (!valid_func(func)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (front) {
    c->a.stencil_func = func;
    c->a.stencil_ref = ref;
    c->a.stencil_mask = mask;
  }
  if (back) {
    c->a.stencil_back[0].func = func;
    c->a.stencil_back[0].ref = ref;
    c->a.stencil_back[0].mask = mask;
  }
  if (ext) {
    c->a.stencil_back[1].func = func;
    c->a.stencil_back[1].ref = ref;
    c->a.stencil_back[1].mask = mask;
  }
}

/* glStencilFunc: sets the stencil test of the two faces, or of the
 * back faces of GL_EXT_stencil_two_side when glActiveStencilFaceEXT
 * selects them. */
void APIENTRY sgl_StencilFunc(GLenum func, GLint ref, GLuint mask) {
  sgl_context *c = outside();
  int ext;
  if (!c) return;
  ext = c->a.stencil_face == GL_BACK;
  set_stencil_func(c, !ext, !ext, ext, func, ref, mask);
}

/* Gives the faces of a face enum in *front and *back. Gives 0 (with
 * GL_INVALID_ENUM) for an invalid face. */
static int faces_of(GLenum face, int *front, int *back) {
  *front = face == GL_FRONT || face == GL_FRONT_AND_BACK;
  *back = face == GL_BACK || face == GL_FRONT_AND_BACK;
  if (!*front && !*back) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  return 1;
}

/* glStencilFuncSeparate (OpenGL 2.0): sets the stencil test of the
 * front faces, the back faces or both. */
void APIENTRY sgl_StencilFuncSeparate(GLenum face, GLenum func, GLint ref, GLuint mask) {
  sgl_context *c = outside();
  int front, back;
  if (!c || !faces_of(face, &front, &back)) return;
  set_stencil_func(c, front, back, 0, func, ref, mask);
}

/* glStencilFuncSeparateATI: sets the stencil functions of the front and
 * the back faces, with one reference value and mask. */
void APIENTRY sgl_StencilFuncSeparateATI(GLenum frontfunc, GLenum backfunc, GLint ref, GLuint mask) {
  SGL_DISPATCH->StencilFuncSeparate(GL_FRONT, frontfunc, ref, mask);
  SGL_DISPATCH->StencilFuncSeparate(GL_BACK, backfunc, ref, mask);
}

/* glActiveStencilFaceEXT: selects the face that glStencilFunc,
 * glStencilOp and glStencilMask change. */
void APIENTRY sgl_ActiveStencilFaceEXT(GLenum face) {
  sgl_context *c = outside();
  if (!c) return;
  if (face != GL_FRONT && face != GL_BACK) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.stencil_face = face;
}

/* Tells if op is a stencil operation. */
static int valid_stencil_op(GLenum op) {
  switch (op) {
    case GL_KEEP: case GL_ZERO: case GL_REPLACE: case GL_INCR: case GL_DECR: case GL_INVERT:
    case GL_INCR_WRAP: case GL_DECR_WRAP:
      return 1;
    default:
      return 0;
  }
}

/* glStencilOp: sets the stencil operations. */
void APIENTRY sgl_StencilOp(GLenum fail, GLenum zfail, GLenum zpass) {
  sgl_context *c = outside();
  if (!c) return;
  if (!valid_stencil_op(fail) || !valid_stencil_op(zfail) || !valid_stencil_op(zpass)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (c->a.stencil_face == GL_BACK) {
    c->a.stencil_back[1].fail = fail;
    c->a.stencil_back[1].zfail = zfail;
    c->a.stencil_back[1].zpass = zpass;
    return;
  }
  c->a.stencil_fail = c->a.stencil_back[0].fail = fail;
  c->a.stencil_zfail = c->a.stencil_back[0].zfail = zfail;
  c->a.stencil_zpass = c->a.stencil_back[0].zpass = zpass;
}

/* glStencilOpSeparate (OpenGL 2.0, and glStencilOpSeparateATI): sets the
 * stencil operations of the front faces, the back faces or both. */
void APIENTRY sgl_StencilOpSeparate(GLenum face, GLenum fail, GLenum zfail, GLenum zpass) {
  sgl_context *c = outside();
  int front, back;
  if (!c || !faces_of(face, &front, &back)) return;
  if (!valid_stencil_op(fail) || !valid_stencil_op(zfail) || !valid_stencil_op(zpass)) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (front) {
    c->a.stencil_fail = fail;
    c->a.stencil_zfail = zfail;
    c->a.stencil_zpass = zpass;
  }
  if (back) {
    c->a.stencil_back[0].fail = fail;
    c->a.stencil_back[0].zfail = zfail;
    c->a.stencil_back[0].zpass = zpass;
  }
}

/* glStencilMaskSeparate (OpenGL 2.0): sets the stencil write mask of the
 * front faces, the back faces or both. */
void APIENTRY sgl_StencilMaskSeparate(GLenum face, GLuint mask) {
  sgl_context *c = outside();
  int front, back;
  if (!c || !faces_of(face, &front, &back)) return;
  if (front) c->a.stencil_writemask = mask;
  if (back) c->a.stencil_back[0].writemask = mask;
}

/* glDepthFunc: sets the depth test. */
void APIENTRY sgl_DepthFunc(GLenum func) {
  sgl_context *c = outside();
  if (!c) return;
  if (func < GL_NEVER || func > GL_ALWAYS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.depth_func = func;
}

/* glAlphaFunc: sets the alpha test. */
void APIENTRY sgl_AlphaFunc(GLenum func, GLclampf ref) {
  sgl_context *c = outside();
  if (!c) return;
  if (func < GL_NEVER || func > GL_ALWAYS) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  c->a.alpha_func = func;
  c->a.alpha_ref = sgl_clamp01(ref);
}

/* Tells if mode is a buffer for glDrawBuffer and glReadBuffer: an
 * attachment while a framebuffer object is bound, and a buffer of the
 * window else. Sets the error when it is not. */
static int buffer_ok(sgl_context *c, GLenum mode) {
  if (c->fbo) return sgl_fb_buffer(c, mode);
  if (mode >= GL_COLOR_ATTACHMENT0_EXT && mode <= GL_COLOR_ATTACHMENT15_EXT) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  return 1;
}

/* glDrawBuffer: sets the buffer to draw in. There is one color buffer
 * in the window: the layer copies it to the window. Draw buffers 1 and
 * more become GL_NONE. */
void APIENTRY sgl_DrawBuffer(GLenum mode) {
  sgl_context *c = outside();
  if (c && buffer_ok(c, mode)) {
    memset(c->a.draw_buffers, 0, sizeof c->a.draw_buffers);
    c->a.draw_buffers[0] = mode;
  }
}

/* glDrawBuffers (OpenGL 2.0): sets the buffers that the fragment
 * colors go to. Fragment color i goes to bufs[i]. A framebuffer object
 * can use each of its color attachments. The window has one color
 * buffer: only bufs[0] can be a buffer, and it cannot name two buffers
 * (GL_FRONT, GL_BACK, GL_LEFT, GL_RIGHT or GL_FRONT_AND_BACK). */
void APIENTRY sgl_DrawBuffers(GLsizei n, const GLenum *bufs) {
  sgl_context *c = outside();
  int i, j;
  if (!c) return;
  if (n < 0 || n > SGL_MAX_DRAW_BUFFERS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  for (i = 0; i < n; i++) {
    GLenum b = bufs[i];
    if (b == GL_NONE) continue;
    if (b == GL_FRONT || b == GL_BACK || b == GL_LEFT || b == GL_RIGHT || b == GL_FRONT_AND_BACK ||
        (!c->fbo && i > 0)) {
      sgl_error(GL_INVALID_OPERATION);
      return;
    }
    /* A buffer can be in the list one time only. */
    for (j = 0; j < i; j++)
      if (bufs[j] == b) {
        sgl_error(GL_INVALID_OPERATION);
        return;
      }
    if (!buffer_ok(c, b)) return;
  }
  memset(c->a.draw_buffers, 0, sizeof c->a.draw_buffers);
  for (i = 0; i < n; i++) c->a.draw_buffers[i] = bufs[i];
  if (c->fbo) c->fb_dirty = 1;
}

/* glReadBuffer: sets the buffer to read from. */
void APIENTRY sgl_ReadBuffer(GLenum mode) {
  sgl_context *c = outside();
  sgl_fb_swap s;
  if (!c) return;
  /* OpenGL 3.0: the read buffer of the read framebuffer. */
  sgl_fb_read_begin(c, &s);
  if (buffer_ok(c, mode)) c->a.read_buffer = mode;
  sgl_fb_read_end(c, &s);
}

/* glFlush: the renderer draws at once; only a back end can have work
 * to start. The wgl layer copies the picture of a single-buffered
 * window. */
void APIENTRY sgl_Flush(void) {
  sgl_context *c = sgl_ctx;
  const sgl_backend *be = c->fbo ? c->win.be : c->be;
  if (be && be->flush) be->flush(c->fbo ? c->win.be_user : c->be_user, 0);
}

/* glFinish: as glFlush, and waits until the work of the back end is
 * done. */
void APIENTRY sgl_Finish(void) {
  sgl_context *c = sgl_ctx;
  const sgl_backend *be = c->fbo ? c->win.be : c->be;
  if (be && be->flush) be->flush(c->fbo ? c->win.be_user : c->be_user, 1);
  sgl_be_wait(c);
}

/* glAddSwapHintRectWIN: the layer copies the whole buffer; the hint is
 * not used. */
void APIENTRY sgl_AddSwapHintRectWIN(GLint x, GLint y, GLsizei w, GLsizei h) {
  (void)x, (void)y, (void)w, (void)h;
}

/* Makes the accumulation buffer on first use. Gives 0 when there is not
 * sufficient memory. */
static int need_accum(sgl_context *c) {
  if (c->accum) return 1;
  /* A framebuffer object has no accumulation buffer. */
  if (c->fbo) {
    sgl_error(GL_INVALID_OPERATION);
    return 0;
  }
  c->accum = (GLfloat *)calloc(c->depth_size ? c->depth_size * 4 : 4, sizeof(GLfloat));
  return c->accum != NULL;
}

/* glAccum: an operation of the accumulation buffer. */
void APIENTRY sgl_Accum(GLenum op, GLfloat value) {
  sgl_context *c = outside();
  int x, y;
  if (!c || !sgl_fb_ready(c) || !c->color || !need_accum(c)) return;
  sgl_be_wait(c);
  for (y = 0; y < c->height; y++) {
    uint32_t *row = c->color + (long)(c->height - 1 - y) * c->rowpixels;
    GLfloat *acc = c->accum + (size_t)y * c->width * 4;
    for (x = 0; x < c->width; x++, acc += 4) {
      uint32_t p = row[x];
      GLfloat rgba[4];
      int i;
      rgba[0] = ((p >> 16) & 0xFF) / 255.0f;
      rgba[1] = ((p >> 8) & 0xFF) / 255.0f;
      rgba[2] = (p & 0xFF) / 255.0f;
      rgba[3] = (p >> 24) / 255.0f;
      switch (op) {
        case GL_ACCUM:
          for (i = 0; i < 4; i++) acc[i] += rgba[i] * value;
          break;
        case GL_LOAD:
          for (i = 0; i < 4; i++) acc[i] = rgba[i] * value;
          break;
        case GL_ADD:
          for (i = 0; i < 4; i++) acc[i] += value;
          break;
        case GL_MULT:
          for (i = 0; i < 4; i++) acc[i] *= value;
          break;
        case GL_RETURN: {
          unsigned v[4];
          for (i = 0; i < 4; i++) v[i] = (unsigned)(sgl_clamp01(acc[i] * value) * 255.0f + 0.5f);
          row[x] = (v[3] << 24) | (v[0] << 16) | (v[1] << 8) | v[2];
          break;
        }
        default:
          sgl_error(GL_INVALID_ENUM);
          return;
      }
    }
  }
  /* Multisample: the samples get the new pixels. */
  if (op == GL_RETURN) sgl_ms_load(c, 0, 0, c->width, c->height);
}

/* The groups of glPushAttrib that each capability belongs to, other
 * than GL_ENABLE_BIT. */
static GLbitfield cap_group(int cap) {
  if (cap >= SGL_LIGHT0 && cap < SGL_LIGHT0 + SGL_MAX_LIGHTS) return GL_LIGHTING_BIT;
  if (cap >= SGL_UNIT_CAPS) return GL_TEXTURE_BIT;
  if (cap >= SGL_CLIP_PLANE0) return GL_TRANSFORM_BIT;
  if (cap >= SGL_MAP1_VERTEX_3 && cap <= SGL_MAP2_INDEX) return GL_EVAL_BIT;
  switch (cap) {
    case SGL_VERTEX_PROGRAM: case SGL_FRAGMENT_PROGRAM: case SGL_VERTEX_PROGRAM_POINT_SIZE:
    case SGL_VERTEX_PROGRAM_TWO_SIDE: case SGL_FRAGMENT_SHADER_ATI: case SGL_RASTERIZER_DISCARD:
      return 0;
    case SGL_ALPHA_TEST: case SGL_BLEND: case SGL_DITHER: case SGL_COLOR_LOGIC_OP:
    case SGL_INDEX_LOGIC_OP:
      return GL_COLOR_BUFFER_BIT;
    case SGL_AUTO_NORMAL: return GL_EVAL_BIT;
    case SGL_COLOR_MATERIAL: case SGL_LIGHTING: return GL_LIGHTING_BIT;
    case SGL_CULL_FACE: case SGL_POLYGON_SMOOTH: case SGL_POLYGON_STIPPLE:
    case SGL_POLYGON_OFFSET_FILL: case SGL_POLYGON_OFFSET_LINE: case SGL_POLYGON_OFFSET_POINT:
      return GL_POLYGON_BIT;
    case SGL_DEPTH_TEST: return GL_DEPTH_BUFFER_BIT;
    case SGL_FOG: case SGL_COLOR_SUM: return GL_FOG_BIT;
    case SGL_SHARED_TEXTURE_PALETTE: return GL_TEXTURE_BIT;
    case SGL_COLOR_TABLE: case SGL_POST_CONVOLUTION_COLOR_TABLE:
    case SGL_POST_COLOR_MATRIX_COLOR_TABLE: case SGL_CONVOLUTION_1D: case SGL_CONVOLUTION_2D:
    case SGL_SEPARABLE_2D: case SGL_HISTOGRAM: case SGL_MINMAX:
      return GL_PIXEL_MODE_BIT;
    case SGL_LINE_SMOOTH: case SGL_LINE_STIPPLE: return GL_LINE_BIT;
    case SGL_NORMALIZE: case SGL_RESCALE_NORMAL: return GL_TRANSFORM_BIT;
    case SGL_POINT_SMOOTH: case SGL_POINT_SPRITE: return GL_POINT_BIT;
    case SGL_SCISSOR_TEST: return GL_SCISSOR_BIT;
    case SGL_STENCIL_TEST: case SGL_STENCIL_TEST_TWO_SIDE: return GL_STENCIL_BUFFER_BIT;
    case SGL_MULTISAMPLE: case SGL_SAMPLE_ALPHA_TO_COVERAGE: case SGL_SAMPLE_ALPHA_TO_ONE:
    case SGL_SAMPLE_COVERAGE:
      return GL_MULTISAMPLE_BIT;
    default: return GL_TEXTURE_BIT;
  }
}

/* glPushAttrib: saves the groups of state in mask. */
void APIENTRY sgl_PushAttrib(GLbitfield mask) {
  sgl_context *c = outside();
  sgl_attrib *s;
  int i;
  if (!c) return;
  if (c->attrib_depth >= SGL_ATTRIB_DEPTH) {
    sgl_error(GL_STACK_OVERFLOW);
    return;
  }
  s = &c->attrib_stack[c->attrib_depth++];
  *s = c->a;
  s->mask = mask;
  for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) {
    s->unit[i].bound_1d = c->tex_1d[i]->name;
    s->unit[i].bound_2d = c->tex_2d[i]->name;
    s->unit[i].bound_3d = c->tex_3d[i]->name;
    s->unit[i].bound_cube = c->tex_cube[i]->name;
    s->unit[i].bound_rect = c->tex_rect[i]->name;
  }
}

/* Copies a member of the saved state back when the group is in mask. */
#define RESTORE(bit, field) \
  do {                       \
    if (m & (bit)) a->field = s->field; \
  } while (0)
#define RESTORE_ARRAY(bit, field) \
  do {                             \
    if (m & (bit)) memcpy(a->field, s->field, sizeof a->field); \
  } while (0)

/* glPopAttrib: restores the groups that the last glPushAttrib saved. */
void APIENTRY sgl_PopAttrib(void) {
  sgl_context *c = outside();
  sgl_attrib *s, *a;
  GLbitfield m;
  int i;
  if (!c) return;
  if (c->attrib_depth == 0) {
    sgl_error(GL_STACK_UNDERFLOW);
    return;
  }
  s = &c->attrib_stack[--c->attrib_depth];
  a = &c->a;
  m = s->mask;
  for (i = 0; i < SGL_CAP_COUNT; i++)
    if ((m & GL_ENABLE_BIT) || (m & cap_group(i))) a->enabled[i] = s->enabled[i];
  RESTORE_ARRAY(GL_CURRENT_BIT, color);
  RESTORE_ARRAY(GL_CURRENT_BIT, normal);
  RESTORE_ARRAY(GL_CURRENT_BIT, color2);
  RESTORE(GL_CURRENT_BIT, fog_coord);
  RESTORE_ARRAY(GL_CURRENT_BIT, tex);
  RESTORE_ARRAY(GL_CURRENT_BIT, vattrib);
  RESTORE(GL_CURRENT_BIT, index);
  RESTORE_ARRAY(GL_CURRENT_BIT, raster_pos);
  RESTORE_ARRAY(GL_CURRENT_BIT, raster_color);
  RESTORE_ARRAY(GL_CURRENT_BIT, raster_sec);
  RESTORE_ARRAY(GL_CURRENT_BIT, raster_tex);
  RESTORE(GL_CURRENT_BIT, raster_distance);
  RESTORE(GL_CURRENT_BIT, raster_index);
  RESTORE(GL_CURRENT_BIT, raster_valid);
  RESTORE(GL_CURRENT_BIT, edge);
  RESTORE(GL_POINT_BIT, point_size);
  RESTORE(GL_POINT_BIT, point_min);
  RESTORE(GL_POINT_BIT, point_max);
  RESTORE(GL_POINT_BIT, point_fade);
  RESTORE_ARRAY(GL_POINT_BIT, point_atten);
  RESTORE_ARRAY(GL_POINT_BIT, coord_replace);
  RESTORE(GL_POINT_BIT, sprite_r_mode);
  RESTORE(GL_POINT_BIT, sprite_origin);
  RESTORE(GL_LINE_BIT, line_width);
  RESTORE(GL_LINE_BIT, line_repeat);
  RESTORE(GL_LINE_BIT, line_pattern);
  RESTORE(GL_POLYGON_BIT, cull_face);
  RESTORE(GL_POLYGON_BIT, front_face);
  RESTORE_ARRAY(GL_POLYGON_BIT, polygon_mode);
  RESTORE(GL_POLYGON_BIT, offset_factor);
  RESTORE(GL_POLYGON_BIT, offset_units);
  RESTORE_ARRAY(GL_POLYGON_STIPPLE_BIT, stipple);
  RESTORE(GL_PIXEL_MODE_BIT, zoom_x);
  RESTORE(GL_PIXEL_MODE_BIT, zoom_y);
  RESTORE(GL_PIXEL_MODE_BIT, red_scale);
  RESTORE(GL_PIXEL_MODE_BIT, red_bias);
  RESTORE(GL_PIXEL_MODE_BIT, green_scale);
  RESTORE(GL_PIXEL_MODE_BIT, green_bias);
  RESTORE(GL_PIXEL_MODE_BIT, blue_scale);
  RESTORE(GL_PIXEL_MODE_BIT, blue_bias);
  RESTORE(GL_PIXEL_MODE_BIT, alpha_scale);
  RESTORE(GL_PIXEL_MODE_BIT, alpha_bias);
  RESTORE(GL_PIXEL_MODE_BIT, depth_scale);
  RESTORE(GL_PIXEL_MODE_BIT, depth_bias);
  RESTORE(GL_PIXEL_MODE_BIT, read_buffer);
  RESTORE(GL_PIXEL_MODE_BIT, index_shift);
  RESTORE(GL_PIXEL_MODE_BIT, index_offset);
  RESTORE(GL_PIXEL_MODE_BIT, map_color);
  RESTORE(GL_PIXEL_MODE_BIT, map_stencil);
  RESTORE_ARRAY(GL_LIGHTING_BIT, light);
  RESTORE_ARRAY(GL_LIGHTING_BIT, material);
  RESTORE_ARRAY(GL_LIGHTING_BIT, model_ambient);
  RESTORE(GL_LIGHTING_BIT, local_viewer);
  RESTORE(GL_LIGHTING_BIT, two_side);
  RESTORE(GL_LIGHTING_BIT, color_control);
  RESTORE(GL_LIGHTING_BIT, shade_model);
  RESTORE(GL_LIGHTING_BIT, color_material_face);
  RESTORE(GL_LIGHTING_BIT, color_material_mode);
  RESTORE(GL_FOG_BIT, fog_mode);
  RESTORE_ARRAY(GL_FOG_BIT, fog_color);
  RESTORE(GL_FOG_BIT, fog_density);
  RESTORE(GL_FOG_BIT, fog_start);
  RESTORE(GL_FOG_BIT, fog_end);
  RESTORE(GL_FOG_BIT, fog_index);
  RESTORE(GL_FOG_BIT, fog_source);
  RESTORE(GL_DEPTH_BUFFER_BIT, depth_func);
  RESTORE(GL_DEPTH_BUFFER_BIT, depth_mask);
  RESTORE(GL_DEPTH_BUFFER_BIT, clear_depth);
  RESTORE(GL_COLOR_BUFFER_BIT, alpha_func);
  RESTORE(GL_COLOR_BUFFER_BIT, alpha_ref);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_src);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_dst);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_src_alpha);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_dst_alpha);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_eq);
  RESTORE(GL_COLOR_BUFFER_BIT, blend_eq_alpha);
  RESTORE_ARRAY(GL_COLOR_BUFFER_BIT, blend_color);
  RESTORE(GL_COLOR_BUFFER_BIT, logic_op);
  RESTORE_ARRAY(GL_COLOR_BUFFER_BIT, draw_buffers);
  RESTORE_ARRAY(GL_COLOR_BUFFER_BIT, clear_color);
  RESTORE_ARRAY(GL_COLOR_BUFFER_BIT, color_mask);
  RESTORE_ARRAY(GL_COLOR_BUFFER_BIT, color_mask_i);
  if (m & (GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT)) memcpy(a->blend_i, s->blend_i, sizeof a->blend_i);
  RESTORE(GL_COLOR_BUFFER_BIT, clear_index);
  RESTORE(GL_COLOR_BUFFER_BIT, index_mask);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_func);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_fail);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_zfail);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_zpass);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_ref);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_clear);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_mask);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_writemask);
  RESTORE_ARRAY(GL_STENCIL_BUFFER_BIT, stencil_back);
  RESTORE(GL_STENCIL_BUFFER_BIT, stencil_face);
  RESTORE_ARRAY(GL_VIEWPORT_BIT, viewport);
  RESTORE(GL_VIEWPORT_BIT, depth_near);
  RESTORE(GL_VIEWPORT_BIT, depth_far);
  RESTORE(GL_TRANSFORM_BIT, matrix_mode);
  RESTORE_ARRAY(GL_TRANSFORM_BIT, clip_plane);
  RESTORE_ARRAY(GL_TEXTURE_BIT, unit);
  RESTORE(GL_TEXTURE_BIT, active_texture);
  RESTORE(GL_TEXTURE_BIT, rc);
  RESTORE(GL_HINT_BIT, hint_perspective);
  RESTORE(GL_HINT_BIT, hint_point);
  RESTORE(GL_HINT_BIT, hint_line);
  RESTORE(GL_HINT_BIT, hint_polygon);
  RESTORE(GL_HINT_BIT, hint_fog);
  RESTORE(GL_HINT_BIT, hint_compression);
  RESTORE(GL_HINT_BIT, hint_mipmap);
  RESTORE(GL_HINT_BIT, hint_derivative);
  RESTORE(GL_HINT_BIT, hint_clip_volume);
  RESTORE_ARRAY(GL_PIXEL_MODE_BIT, post_conv_scale);
  RESTORE_ARRAY(GL_PIXEL_MODE_BIT, post_conv_bias);
  RESTORE_ARRAY(GL_PIXEL_MODE_BIT, post_cm_scale);
  RESTORE_ARRAY(GL_PIXEL_MODE_BIT, post_cm_bias);
  RESTORE(GL_MULTISAMPLE_BIT, sample_coverage);
  RESTORE(GL_MULTISAMPLE_BIT, sample_invert);
  RESTORE_ARRAY(GL_SCISSOR_BIT, scissor);
  RESTORE(GL_EVAL_BIT, grid1_n);
  RESTORE(GL_EVAL_BIT, grid2_un);
  RESTORE(GL_EVAL_BIT, grid2_vn);
  RESTORE(GL_EVAL_BIT, grid1_u1);
  RESTORE(GL_EVAL_BIT, grid1_u2);
  RESTORE(GL_EVAL_BIT, grid2_u1);
  RESTORE(GL_EVAL_BIT, grid2_u2);
  RESTORE(GL_EVAL_BIT, grid2_v1);
  RESTORE(GL_EVAL_BIT, grid2_v2);
  RESTORE(GL_LIST_BIT, list_base);
  RESTORE_ARRAY(GL_ACCUM_BUFFER_BIT, clear_accum);
  if (m & GL_TEXTURE_BIT) {
    int active = a->active_texture;
    for (i = 0; i < SGL_MAX_TEXTURE_UNITS; i++) {
      a->active_texture = i;
      sgl_BindTexture(GL_TEXTURE_1D, s->unit[i].bound_1d);
      sgl_BindTexture(GL_TEXTURE_2D, s->unit[i].bound_2d);
      sgl_BindTexture(GL_TEXTURE_3D, s->unit[i].bound_3d);
      sgl_BindTexture(GL_TEXTURE_CUBE_MAP, s->unit[i].bound_cube);
      sgl_BindTexture(GL_TEXTURE_RECTANGLE_ARB, s->unit[i].bound_rect);
    }
    a->active_texture = active;
  }
  if (m & (GL_TRANSFORM_BIT | GL_TEXTURE_BIT)) c->stack = sgl_mode_stack(c, a->matrix_mode);
}

/* glPushClientAttrib: saves the arrays and the pixel store. */
void APIENTRY sgl_PushClientAttrib(GLbitfield mask) {
  sgl_context *c = sgl_ctx;
  if (c->client_depth >= SGL_ATTRIB_DEPTH) {
    sgl_error(GL_STACK_OVERFLOW);
    return;
  }
  c->client_stack[c->client_depth] = c->c;
  c->client_stack[c->client_depth++].mask = mask;
  /* The copy holds references to the buffers of the arrays and of the
   * pixel commands. */
  sgl_client_refs(&c->c, 1);
  sgl_pixel_refs(&c->c, 1);
}

/* glPopClientAttrib: restores what the last glPushClientAttrib saved. */
void APIENTRY sgl_PopClientAttrib(void) {
  sgl_context *c = sgl_ctx;
  sgl_client *s;
  if (c->client_depth == 0) {
    sgl_error(GL_STACK_UNDERFLOW);
    return;
  }
  s = &c->client_stack[--c->client_depth];
  if (s->mask & GL_CLIENT_PIXEL_STORE_BIT) {
    c->c.pack = s->pack;
    c->c.unpack = s->unpack;
    /* The saved pixel buffers take the place of the current ones, with
     * their references. */
    sgl_pixel_refs(&c->c, -1);
    c->c.pack_buffer = s->pack_buffer;
    c->c.unpack_buffer = s->unpack_buffer;
  } else {
    sgl_pixel_refs(s, -1);
  }
  if (s->mask & GL_CLIENT_VERTEX_ARRAY_BIT) {
    /* The saved state takes the place of the current one, with the
     * references to the buffers. */
    sgl_client_refs(&c->c, -1);
    c->c.array_buffer = s->array_buffer;
    c->c.element_buffer = s->element_buffer;
    c->c.vertex = s->vertex;
    c->c.normal = s->normal;
    c->c.color = s->color;
    c->c.index = s->index;
    memcpy(c->c.tex, s->tex, sizeof c->c.tex);
    c->c.client_active = s->client_active;
    c->c.edge = s->edge;
    c->c.color2 = s->color2;
    c->c.fog = s->fog;
  } else {
    sgl_client_refs(s, -1);
  }
}

/* glGetPointerv: gives the pointer of an array. */
void APIENTRY sgl_GetPointerv(GLenum pname, void **params) {
  sgl_context *c = sgl_ctx;
  switch (pname) {
    case GL_VERTEX_ARRAY_POINTER: *params = (void *)c->c.vertex.pointer; break;
    case GL_NORMAL_ARRAY_POINTER: *params = (void *)c->c.normal.pointer; break;
    case GL_COLOR_ARRAY_POINTER: *params = (void *)c->c.color.pointer; break;
    case GL_INDEX_ARRAY_POINTER: *params = (void *)c->c.index.pointer; break;
    case GL_TEXTURE_COORD_ARRAY_POINTER: *params = (void *)c->c.tex[c->c.client_active].pointer; break;
    case GL_EDGE_FLAG_ARRAY_POINTER: *params = (void *)c->c.edge.pointer; break;
    case GL_SECONDARY_COLOR_ARRAY_POINTER: *params = (void *)c->c.color2.pointer; break;
    case GL_FOG_COORDINATE_ARRAY_POINTER: *params = (void *)c->c.fog.pointer; break;
    case GL_POINT_SIZE_ARRAY_POINTER_OES: *params = (void *)c->c.psize.pointer; break;
    case GL_SELECTION_BUFFER_POINTER: *params = (void *)c->select_buffer; break;
    case GL_FEEDBACK_BUFFER_POINTER: *params = (void *)c->feedback_buffer; break;
    default: sgl_error(GL_INVALID_ENUM); break;
  }
}

/* Makes the table of the extension names of glGetStringi for context
 * c. Gives 0 when there is no memory. */
static int ext_table(sgl_context *c) {
  const char *ext = extensions_of(c);
  char *p;
  int n = 0;
  if (c->ext_names) return 1;
  c->ext_copy = (char *)malloc(strlen(ext) + 1);
  if (!c->ext_copy) return 0;
  memcpy(c->ext_copy, ext, strlen(ext) + 1);
  for (p = c->ext_copy; *p; p++)
    if (*p != ' ' && (p == c->ext_copy || p[-1] == ' ')) n++;
  c->ext_names = (const char **)malloc((size_t)(n ? n : 1) * sizeof(char *));
  if (!c->ext_names) {
    free(c->ext_copy);
    c->ext_copy = NULL;
    return 0;
  }
  /* Each space becomes the end of a name. */
  n = 0;
  for (p = c->ext_copy; *p; p++) {
    if (*p == ' ') {
      *p = '\0';
    } else if (p == c->ext_copy || p[-1] == '\0') {
      c->ext_names[n++] = p;
    }
  }
  c->ext_count = n;
  return 1;
}

/* glGetStringi (OpenGL 3.0): gives extension name index. */
const GLubyte *APIENTRY sgl_GetStringi(GLenum name, GLuint index) {
  sgl_context *c = outside();
  if (!c) return NULL;
  if (name != GL_EXTENSIONS) {
    sgl_error(GL_INVALID_ENUM);
    return NULL;
  }
  if (!ext_table(c)) {
    sgl_error(GL_OUT_OF_MEMORY);
    return NULL;
  }
  if (index >= (GLuint)c->ext_count) {
    sgl_error(GL_INVALID_VALUE);
    return NULL;
  }
  return (const GLubyte *)c->ext_names[index];
}

/* glGetPointervEXT: as glGetPointerv. */
void APIENTRY sgl_GetPointervEXT(GLenum pname, void **params) { sgl_GetPointerv(pname, params); }

/* The kinds of values of the state queries. */
enum { Q_INT, Q_FLOAT, Q_BOOL, Q_COLOR, Q_ENUM };

/* Fills v with the values of the state pname and gives their number and
 * kind (a Q_ value) in *kind, or gives 0 for an unknown pname. */
static int query(sgl_context *c, GLenum pname, GLdouble *v, int *kind) {
  const sgl_attrib *a = &c->a;
  const sgl_array *ta = &c->c.tex[c->c.client_active];
  int i, n = 1, u = a->active_texture;
  *kind = Q_INT;
  /* The values of GL_EXT_framebuffer_object, and the buffer sizes of a
   * bound framebuffer. */
  n = sgl_fb_get(c, pname, v);
  if (n) return n;
  n = 1;
  switch (pname) {
    case GL_CURRENT_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->color[i];
      *kind = Q_COLOR;
      return 4;
    case GL_CURRENT_NORMAL:
      for (i = 0; i < 3; i++) v[i] = a->normal[i];
      *kind = Q_FLOAT;
      return 3;
    case GL_CURRENT_TEXTURE_COORDS:
      for (i = 0; i < 4; i++) v[i] = a->tex[u][i];
      *kind = Q_FLOAT;
      return 4;
    case GL_CURRENT_RASTER_POSITION:
      for (i = 0; i < 4; i++) v[i] = a->raster_pos[i];
      *kind = Q_FLOAT;
      return 4;
    case GL_CURRENT_RASTER_TEXTURE_COORDS:
      for (i = 0; i < 4; i++) v[i] = a->raster_tex[u][i];
      *kind = Q_FLOAT;
      return 4;
    case GL_CURRENT_RASTER_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->raster_color[i];
      *kind = Q_COLOR;
      return 4;
    case GL_CURRENT_RASTER_SECONDARY_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->raster_sec[i];
      *kind = Q_COLOR;
      return 4;
    case GL_CURRENT_RASTER_POSITION_VALID: v[0] = a->raster_valid; *kind = Q_BOOL; return 1;
    case GL_CURRENT_RASTER_DISTANCE: v[0] = a->raster_distance; *kind = Q_FLOAT; return 1;
    case GL_COLOR_CLEAR_VALUE:
      for (i = 0; i < 4; i++) v[i] = a->clear_color[i];
      *kind = Q_COLOR;
      return 4;
    case GL_DEPTH_CLEAR_VALUE: v[0] = a->clear_depth; *kind = Q_COLOR; return 1;
    case GL_VIEWPORT:
      for (i = 0; i < 4; i++) v[i] = a->viewport[i];
      return 4;
    case GL_SCISSOR_BOX:
      for (i = 0; i < 4; i++) v[i] = a->scissor[i];
      return 4;
    case GL_DEPTH_RANGE: v[0] = a->depth_near; v[1] = a->depth_far; *kind = Q_COLOR; return 2;
    case GL_MODELVIEW_MATRIX:
    case GL_PROJECTION_MATRIX:
    case GL_TEXTURE_MATRIX: {
      const sgl_stack *s = pname == GL_MODELVIEW_MATRIX ? &c->modelview
                           : pname == GL_PROJECTION_MATRIX ? &c->projection : &c->texture[u];
      for (i = 0; i < 16; i++) v[i] = s->top->m[i];
      *kind = Q_FLOAT;
      return 16;
    }
    case GL_MODELVIEW_MATRIX_FLOAT_AS_INT_BITS_OES:
    case GL_PROJECTION_MATRIX_FLOAT_AS_INT_BITS_OES:
    case GL_TEXTURE_MATRIX_FLOAT_AS_INT_BITS_OES: {
      /* GL_OES_matrix_get: the bits of each float as an integer. */
      const sgl_stack *s = pname == GL_MODELVIEW_MATRIX_FLOAT_AS_INT_BITS_OES    ? &c->modelview
                           : pname == GL_PROJECTION_MATRIX_FLOAT_AS_INT_BITS_OES ? &c->projection
                                                                                 : &c->texture[u];
      for (i = 0; i < 16; i++) {
        int32_t bits;
        memcpy(&bits, &s->top->m[i], 4);
        v[i] = bits;
      }
      return 16;
    }
    case GL_IMPLEMENTATION_COLOR_READ_TYPE_OES: v[0] = GL_UNSIGNED_BYTE; *kind = Q_ENUM; return 1;
    case GL_IMPLEMENTATION_COLOR_READ_FORMAT_OES: v[0] = GL_RGBA; *kind = Q_ENUM; return 1;
    case GL_POINT_SIZE_ARRAY_TYPE_OES: v[0] = c->c.psize.type; *kind = Q_ENUM; return 1;
    case GL_POINT_SIZE_ARRAY_STRIDE_OES: v[0] = c->c.psize.stride; return 1;
    case GL_POINT_SIZE_ARRAY_BUFFER_BINDING_OES: v[0] = c->c.psize.buf ? c->c.psize.buf->name : 0; return 1;
    case GL_TRANSPOSE_MODELVIEW_MATRIX:
    case GL_TRANSPOSE_PROJECTION_MATRIX:
    case GL_TRANSPOSE_TEXTURE_MATRIX: {
      const sgl_stack *s = pname == GL_TRANSPOSE_MODELVIEW_MATRIX ? &c->modelview
                           : pname == GL_TRANSPOSE_PROJECTION_MATRIX ? &c->projection : &c->texture[u];
      for (i = 0; i < 16; i++) v[i] = s->top->m[(i % 4) * 4 + i / 4];
      *kind = Q_FLOAT;
      return 16;
    }
    case GL_ACTIVE_TEXTURE: v[0] = GL_TEXTURE0 + u; *kind = Q_ENUM; return 1;
    case GL_CLIENT_ACTIVE_TEXTURE: v[0] = GL_TEXTURE0 + c->c.client_active; *kind = Q_ENUM; return 1;
    case GL_MAX_TEXTURE_UNITS: v[0] = SGL_MAX_TEXTURE_UNITS; return 1;
    case GL_MODELVIEW_STACK_DEPTH: v[0] = c->modelview.depth + 1; return 1;
    case GL_PROJECTION_STACK_DEPTH: v[0] = c->projection.depth + 1; return 1;
    case GL_TEXTURE_STACK_DEPTH: v[0] = c->texture[u].depth + 1; return 1;
    case GL_ATTRIB_STACK_DEPTH: v[0] = c->attrib_depth; return 1;
    case GL_CLIENT_ATTRIB_STACK_DEPTH: v[0] = c->client_depth; return 1;
    case GL_NAME_STACK_DEPTH: v[0] = c->name_depth; return 1;
    case GL_MAX_MODELVIEW_STACK_DEPTH: v[0] = SGL_MODELVIEW_DEPTH; return 1;
    case GL_MAX_PROJECTION_STACK_DEPTH: v[0] = SGL_PROJECTION_DEPTH; return 1;
    case GL_MAX_TEXTURE_STACK_DEPTH: v[0] = SGL_TEXTURE_DEPTH; return 1;
    case GL_MAX_ATTRIB_STACK_DEPTH: v[0] = SGL_ATTRIB_DEPTH; return 1;
    case GL_MAX_CLIENT_ATTRIB_STACK_DEPTH: v[0] = SGL_ATTRIB_DEPTH; return 1;
    case GL_MAX_NAME_STACK_DEPTH: v[0] = SGL_NAME_DEPTH; return 1;
    case GL_MAX_LIST_NESTING: v[0] = SGL_LIST_DEPTH; return 1;
    case GL_MAX_LIGHTS: v[0] = SGL_MAX_LIGHTS; return 1;
    case GL_MAX_CLIP_PLANES: v[0] = SGL_MAX_CLIP_PLANES; return 1;
    case GL_MAX_TEXTURE_SIZE: v[0] = SGL_MAX_TEXTURE_SIZE; return 1;
    case GL_MAX_3D_TEXTURE_SIZE: v[0] = SGL_MAX_3D_TEXTURE_SIZE; return 1;
    case GL_MAX_CUBE_MAP_TEXTURE_SIZE: v[0] = SGL_MAX_CUBE_MAP_SIZE; return 1;
    case GL_FRAMEBUFFER_SRGB_CAPABLE_EXT: v[0] = 1; return 1;
    case GL_MAX_RECTANGLE_TEXTURE_SIZE_ARB: v[0] = SGL_MAX_TEXTURE_SIZE; return 1;
    case GL_MAX_EVAL_ORDER: v[0] = SGL_MAX_EVAL_ORDER; return 1;
    case GL_MAX_PIXEL_MAP_TABLE: v[0] = 256; return 1;
    case GL_MAX_VIEWPORT_DIMS: v[0] = v[1] = 4096; return 2;
    case GL_SUBPIXEL_BITS: v[0] = 4; return 1;
    case GL_RED_BITS: case GL_GREEN_BITS: case GL_BLUE_BITS: case GL_ALPHA_BITS: v[0] = 8; return 1;
    case GL_DEPTH_BITS: v[0] = SGL_DEPTH_BITS; return 1;
    case GL_STENCIL_BITS: v[0] = 8; return 1;
    case GL_ACCUM_RED_BITS: case GL_ACCUM_GREEN_BITS: case GL_ACCUM_BLUE_BITS:
    case GL_ACCUM_ALPHA_BITS: v[0] = 16; return 1;
    case GL_INDEX_BITS: v[0] = c->index_mode ? c->index_bits : 0; return 1;
    case GL_RGBA_MODE: v[0] = !c->index_mode; *kind = Q_BOOL; return 1;
    case GL_INDEX_MODE: v[0] = c->index_mode; *kind = Q_BOOL; return 1;
    case GL_INDEX_CLEAR_VALUE: v[0] = a->clear_index; *kind = Q_FLOAT; return 1;
    case GL_INDEX_WRITEMASK: v[0] = a->index_mask; return 1;
    case GL_CURRENT_RASTER_INDEX: v[0] = a->raster_index; *kind = Q_FLOAT; return 1;
    case GL_FOG_INDEX: v[0] = a->fog_index; *kind = Q_FLOAT; return 1;
    case GL_INDEX_SHIFT: v[0] = a->index_shift; return 1;
    case GL_INDEX_OFFSET: v[0] = a->index_offset; return 1;
    case GL_MAP_COLOR: v[0] = a->map_color; *kind = Q_BOOL; return 1;
    case GL_MAP_STENCIL: v[0] = a->map_stencil; *kind = Q_BOOL; return 1;
    case GL_SELECTION_BUFFER_SIZE: v[0] = c->select_size; return 1;
    case GL_FEEDBACK_BUFFER_SIZE: v[0] = c->feedback_size; return 1;
    case GL_FEEDBACK_BUFFER_TYPE: v[0] = c->feedback_type; *kind = Q_ENUM; return 1;
    case GL_DOUBLEBUFFER: v[0] = 1; *kind = Q_BOOL; return 1;
    case GL_STEREO: v[0] = 0; *kind = Q_BOOL; return 1;
    case GL_POINT_SIZE: v[0] = a->point_size; *kind = Q_FLOAT; return 1;
    case GL_POINT_SIZE_RANGE: v[0] = 1; v[1] = SGL_MAX_POINT_SIZE; *kind = Q_FLOAT; return 2;
    case GL_POINT_SIZE_GRANULARITY: v[0] = 1; *kind = Q_FLOAT; return 1;
    case GL_LINE_WIDTH: v[0] = a->line_width; *kind = Q_FLOAT; return 1;
    case GL_LINE_WIDTH_RANGE: v[0] = 1; v[1] = 64; *kind = Q_FLOAT; return 2;
    case GL_LINE_WIDTH_GRANULARITY: v[0] = 1; *kind = Q_FLOAT; return 1;
    case GL_LINE_STIPPLE_PATTERN: v[0] = a->line_pattern; return 1;
    case GL_LINE_STIPPLE_REPEAT: v[0] = a->line_repeat; return 1;
    case GL_CULL_FACE_MODE: v[0] = a->cull_face; *kind = Q_ENUM; return 1;
    case GL_FRONT_FACE: v[0] = a->front_face; *kind = Q_ENUM; return 1;
    case GL_POLYGON_MODE: v[0] = a->polygon_mode[0]; v[1] = a->polygon_mode[1]; *kind = Q_ENUM; return 2;
    case GL_POLYGON_OFFSET_FACTOR: v[0] = a->offset_factor; *kind = Q_FLOAT; return 1;
    case GL_POLYGON_OFFSET_UNITS: v[0] = a->offset_units; *kind = Q_FLOAT; return 1;
    case GL_SHADE_MODEL: v[0] = a->shade_model; *kind = Q_ENUM; return 1;
    case GL_MATRIX_MODE: v[0] = a->matrix_mode; *kind = Q_ENUM; return 1;
    case GL_DEPTH_FUNC: v[0] = a->depth_func; *kind = Q_ENUM; return 1;
    case GL_DEPTH_WRITEMASK: v[0] = a->depth_mask; *kind = Q_BOOL; return 1;
    case GL_ALPHA_TEST_FUNC: v[0] = a->alpha_func; *kind = Q_ENUM; return 1;
    case GL_ALPHA_TEST_REF: v[0] = a->alpha_ref; *kind = Q_COLOR; return 1;
    case GL_BLEND_SRC: v[0] = a->blend_src; *kind = Q_ENUM; return 1;
    case GL_BLEND_DST: v[0] = a->blend_dst; *kind = Q_ENUM; return 1;
    case GL_BLEND_SRC_RGB: v[0] = a->blend_src; *kind = Q_ENUM; return 1;
    case GL_BLEND_DST_RGB: v[0] = a->blend_dst; *kind = Q_ENUM; return 1;
    case GL_BLEND_SRC_ALPHA: v[0] = a->blend_src_alpha; *kind = Q_ENUM; return 1;
    case GL_BLEND_DST_ALPHA: v[0] = a->blend_dst_alpha; *kind = Q_ENUM; return 1;
    case GL_BLEND_EQUATION: v[0] = a->blend_eq; *kind = Q_ENUM; return 1;
    case GL_BLEND_EQUATION_ALPHA: v[0] = a->blend_eq_alpha; *kind = Q_ENUM; return 1;
    case GL_MAX_DRAW_BUFFERS: v[0] = SGL_MAX_DRAW_BUFFERS; *kind = Q_INT; return 1;
    case GL_DRAW_BUFFER0: case GL_DRAW_BUFFER1: case GL_DRAW_BUFFER2: case GL_DRAW_BUFFER3: case GL_DRAW_BUFFER4:
    case GL_DRAW_BUFFER5: case GL_DRAW_BUFFER6: case GL_DRAW_BUFFER7: case GL_DRAW_BUFFER8:
    case GL_DRAW_BUFFER9: case GL_DRAW_BUFFER10: case GL_DRAW_BUFFER11: case GL_DRAW_BUFFER12:
    case GL_DRAW_BUFFER13: case GL_DRAW_BUFFER14: case GL_DRAW_BUFFER15:
      v[0] = pname - GL_DRAW_BUFFER0 < SGL_MAX_DRAW_BUFFERS ? a->draw_buffers[pname - GL_DRAW_BUFFER0] : GL_NONE;
      *kind = Q_ENUM;
      return 1;
    case GL_BLEND_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->blend_color[i];
      *kind = Q_COLOR;
      return 4;
    case GL_CURRENT_SECONDARY_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->color2[i];
      *kind = Q_COLOR;
      return 4;
    case GL_CURRENT_FOG_COORDINATE: v[0] = a->fog_coord; *kind = Q_FLOAT; return 1;
    case GL_FOG_COORDINATE_SOURCE: v[0] = a->fog_source; *kind = Q_ENUM; return 1;
    case GL_POINT_SIZE_MIN: v[0] = a->point_min; *kind = Q_FLOAT; return 1;
    case GL_POINT_SIZE_MAX: v[0] = a->point_max; *kind = Q_FLOAT; return 1;
    case GL_POINT_FADE_THRESHOLD_SIZE: v[0] = a->point_fade; *kind = Q_FLOAT; return 1;
    case GL_POINT_SPRITE_R_MODE_NV: v[0] = a->sprite_r_mode; *kind = Q_ENUM; return 1;
    case GL_POINT_SPRITE_COORD_ORIGIN: v[0] = a->sprite_origin; *kind = Q_ENUM; return 1;
    case GL_POINT_DISTANCE_ATTENUATION:
      for (i = 0; i < 3; i++) v[i] = a->point_atten[i];
      *kind = Q_FLOAT;
      return 3;
    case GL_MAX_TEXTURE_LOD_BIAS: v[0] = SGL_MAX_LOD_BIAS; *kind = Q_FLOAT; return 1;
    case GL_CLAMP_VERTEX_COLOR: v[0] = (GLfloat)c->clamp_vertex; *kind = Q_ENUM; return 1;
    case GL_CLAMP_FRAGMENT_COLOR: v[0] = (GLfloat)c->clamp_fragment; *kind = Q_ENUM; return 1;
    case GL_CLAMP_READ_COLOR: v[0] = (GLfloat)c->clamp_read; *kind = Q_ENUM; return 1;
    case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: v[0] = SGL_MAX_ANISOTROPY; *kind = Q_FLOAT; return 1;
    case GL_GENERATE_MIPMAP_HINT: v[0] = a->hint_mipmap; *kind = Q_ENUM; return 1;
    case GL_CURRENT_PROGRAM: case GL_MAX_VERTEX_UNIFORM_COMPONENTS: case GL_MAX_FRAGMENT_UNIFORM_COMPONENTS:
    case GL_MAX_VARYING_FLOATS: case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS:
    case GL_FRAGMENT_SHADER_DERIVATIVE_HINT: case GL_MAX_VERTEX_UNIFORM_VECTORS:
    case GL_MAX_FRAGMENT_UNIFORM_VECTORS: case GL_MAX_VARYING_VECTORS: case GL_SHADER_COMPILER:
    case GL_NUM_SHADER_BINARY_FORMATS: case GL_NUM_PROGRAM_BINARY_FORMATS: case GL_PROGRAM_BINARY_FORMATS:
    case GL_MIN_PROGRAM_TEXEL_OFFSET: case GL_MAX_PROGRAM_TEXEL_OFFSET: {
      GLfloat f[1];
      sgl_glsl_get(c, pname, f);
      v[0] = f[0];
      if (pname == GL_FRAGMENT_SHADER_DERIVATIVE_HINT) *kind = Q_ENUM;
      if (pname == GL_SHADER_COMPILER) *kind = Q_BOOL;
      if (pname == GL_PROGRAM_BINARY_FORMATS) *kind = Q_ENUM;
      return 1;
    }
    case GL_CLIP_VOLUME_CLIPPING_HINT_EXT: v[0] = a->hint_clip_volume; *kind = Q_ENUM; return 1;
    case GL_ARRAY_ELEMENT_LOCK_FIRST_EXT: v[0] = c->lock_first; return 1;
    case GL_ARRAY_ELEMENT_LOCK_COUNT_EXT: v[0] = c->lock_count; return 1;
    case GL_POLYGON_OFFSET_BIAS_EXT: v[0] = a->offset_units / sgl_depth_units(); *kind = Q_FLOAT; return 1;
    case GL_SELECTED_TEXTURE_SGIS: v[0] = GL_TEXTURE0_SGIS + u; *kind = Q_ENUM; return 1;
    case GL_MAX_TEXTURES_SGIS: v[0] = SGL_MAX_TEXTURE_UNITS; return 1;
    case GL_COLOR_MATRIX:
      for (i = 0; i < 16; i++) v[i] = c->color_matrix.top->m[i];
      *kind = Q_FLOAT;
      return 16;
    case GL_TRANSPOSE_COLOR_MATRIX:
      for (i = 0; i < 16; i++) v[i] = c->color_matrix.top->m[(i % 4) * 4 + i / 4];
      *kind = Q_FLOAT;
      return 16;
    case GL_COLOR_MATRIX_STACK_DEPTH: v[0] = c->color_matrix.depth + 1; return 1;
    case GL_MAX_COLOR_MATRIX_STACK_DEPTH: v[0] = SGL_COLOR_MATRIX_DEPTH; return 1;
    case GL_POST_CONVOLUTION_RED_SCALE: case GL_POST_CONVOLUTION_GREEN_SCALE:
    case GL_POST_CONVOLUTION_BLUE_SCALE: case GL_POST_CONVOLUTION_ALPHA_SCALE:
      v[0] = a->post_conv_scale[pname - GL_POST_CONVOLUTION_RED_SCALE];
      *kind = Q_FLOAT;
      return 1;
    case GL_POST_CONVOLUTION_RED_BIAS: case GL_POST_CONVOLUTION_GREEN_BIAS:
    case GL_POST_CONVOLUTION_BLUE_BIAS: case GL_POST_CONVOLUTION_ALPHA_BIAS:
      v[0] = a->post_conv_bias[pname - GL_POST_CONVOLUTION_RED_BIAS];
      *kind = Q_FLOAT;
      return 1;
    case GL_POST_COLOR_MATRIX_RED_SCALE: case GL_POST_COLOR_MATRIX_GREEN_SCALE:
    case GL_POST_COLOR_MATRIX_BLUE_SCALE: case GL_POST_COLOR_MATRIX_ALPHA_SCALE:
      v[0] = a->post_cm_scale[pname - GL_POST_COLOR_MATRIX_RED_SCALE];
      *kind = Q_FLOAT;
      return 1;
    case GL_POST_COLOR_MATRIX_RED_BIAS: case GL_POST_COLOR_MATRIX_GREEN_BIAS:
    case GL_POST_COLOR_MATRIX_BLUE_BIAS: case GL_POST_COLOR_MATRIX_ALPHA_BIAS:
      v[0] = a->post_cm_bias[pname - GL_POST_COLOR_MATRIX_RED_BIAS];
      *kind = Q_FLOAT;
      return 1;
    case GL_SECONDARY_COLOR_ARRAY_SIZE: v[0] = c->c.color2.size; return 1;
    case GL_SECONDARY_COLOR_ARRAY_TYPE: v[0] = c->c.color2.type; *kind = Q_ENUM; return 1;
    case GL_SECONDARY_COLOR_ARRAY_STRIDE: v[0] = c->c.color2.stride; return 1;
    case GL_ARRAY_BUFFER_BINDING: v[0] = c->c.array_buffer ? c->c.array_buffer->name : 0; return 1;
    case GL_PIXEL_PACK_BUFFER_BINDING_ARB: v[0] = c->c.pack_buffer ? c->c.pack_buffer->name : 0; return 1;
    case GL_PIXEL_UNPACK_BUFFER_BINDING_ARB: v[0] = c->c.unpack_buffer ? c->c.unpack_buffer->name : 0; return 1;
    case GL_ELEMENT_ARRAY_BUFFER_BINDING:
      v[0] = c->c.element_buffer ? c->c.element_buffer->name : 0;
      return 1;
    case GL_VERTEX_ARRAY_BUFFER_BINDING: case GL_NORMAL_ARRAY_BUFFER_BINDING:
    case GL_COLOR_ARRAY_BUFFER_BINDING: case GL_INDEX_ARRAY_BUFFER_BINDING:
    case GL_TEXTURE_COORD_ARRAY_BUFFER_BINDING: case GL_EDGE_FLAG_ARRAY_BUFFER_BINDING:
    case GL_SECONDARY_COLOR_ARRAY_BUFFER_BINDING: case GL_FOG_COORD_ARRAY_BUFFER_BINDING: {
      const sgl_array *arr = pname == GL_VERTEX_ARRAY_BUFFER_BINDING ? &c->c.vertex
                             : pname == GL_NORMAL_ARRAY_BUFFER_BINDING ? &c->c.normal
                             : pname == GL_COLOR_ARRAY_BUFFER_BINDING ? &c->c.color
                             : pname == GL_INDEX_ARRAY_BUFFER_BINDING ? &c->c.index
                             : pname == GL_EDGE_FLAG_ARRAY_BUFFER_BINDING ? &c->c.edge
                             : pname == GL_SECONDARY_COLOR_ARRAY_BUFFER_BINDING ? &c->c.color2
                             : pname == GL_FOG_COORD_ARRAY_BUFFER_BINDING ? &c->c.fog
                                                                          : ta;
      v[0] = arr->buf ? arr->buf->name : 0;
      return 1;
    }
    case GL_FOG_COORDINATE_ARRAY_TYPE: v[0] = c->c.fog.type; *kind = Q_ENUM; return 1;
    case GL_FOG_COORDINATE_ARRAY_STRIDE: v[0] = c->c.fog.stride; return 1;
    case GL_LOGIC_OP_MODE: v[0] = a->logic_op; *kind = Q_ENUM; return 1;
    case GL_DRAW_BUFFER: v[0] = a->draw_buffers[0]; *kind = Q_ENUM; return 1;
    case GL_READ_BUFFER: v[0] = sgl_fb_read_buffer(c); *kind = Q_ENUM; return 1;
    case GL_COLOR_WRITEMASK:
      for (i = 0; i < 4; i++) v[i] = a->color_mask[i];
      *kind = Q_BOOL;
      return 4;
    case GL_NUM_EXTENSIONS: v[0] = ext_table(c) ? c->ext_count : 0; return 1;
    case GL_MAJOR_VERSION: v[0] = kVersion[0] - '0'; return 1;
    case GL_MINOR_VERSION: v[0] = kVersion[2] - '0'; return 1;
    case GL_CONTEXT_FLAGS: v[0] = 0; return 1;
    case GL_VERTEX_ARRAY_BINDING: v[0] = c->vao ? c->vao->name : 0; return 1;
    case GL_STENCIL_FUNC: case GL_STENCIL_REF: case GL_STENCIL_VALUE_MASK:
    case GL_STENCIL_WRITEMASK: case GL_STENCIL_FAIL: case GL_STENCIL_PASS_DEPTH_FAIL:
    case GL_STENCIL_PASS_DEPTH_PASS:
    case GL_STENCIL_BACK_FUNC: case GL_STENCIL_BACK_REF: case GL_STENCIL_BACK_VALUE_MASK:
    case GL_STENCIL_BACK_WRITEMASK: case GL_STENCIL_BACK_FAIL: case GL_STENCIL_BACK_PASS_DEPTH_FAIL:
    case GL_STENCIL_BACK_PASS_DEPTH_PASS: {
      /* The front state, the back state of GL_EXT_stencil_two_side when
       * glActiveStencilFaceEXT selects it, or the back state of OpenGL
       * 2.0 for the GL_STENCIL_BACK names. */
      sgl_stencil_face f;
      int back2 = pname == GL_STENCIL_BACK_FUNC || pname == GL_STENCIL_BACK_REF ||
                  pname == GL_STENCIL_BACK_VALUE_MASK || pname == GL_STENCIL_BACK_WRITEMASK ||
                  pname == GL_STENCIL_BACK_FAIL || pname == GL_STENCIL_BACK_PASS_DEPTH_FAIL ||
                  pname == GL_STENCIL_BACK_PASS_DEPTH_PASS;
      if (back2) {
        f = a->stencil_back[0];
      } else if (a->stencil_face == GL_BACK) {
        f = a->stencil_back[1];
      } else {
        f.func = a->stencil_func;
        f.ref = a->stencil_ref;
        f.mask = a->stencil_mask;
        f.writemask = a->stencil_writemask;
        f.fail = a->stencil_fail;
        f.zfail = a->stencil_zfail;
        f.zpass = a->stencil_zpass;
      }
      switch (pname) {
        case GL_STENCIL_FUNC: case GL_STENCIL_BACK_FUNC: v[0] = f.func; *kind = Q_ENUM; break;
        case GL_STENCIL_REF: case GL_STENCIL_BACK_REF: v[0] = f.ref; break;
        case GL_STENCIL_VALUE_MASK: case GL_STENCIL_BACK_VALUE_MASK: v[0] = f.mask; break;
        case GL_STENCIL_WRITEMASK: case GL_STENCIL_BACK_WRITEMASK: v[0] = f.writemask; break;
        case GL_STENCIL_FAIL: case GL_STENCIL_BACK_FAIL: v[0] = f.fail; *kind = Q_ENUM; break;
        case GL_STENCIL_PASS_DEPTH_FAIL: case GL_STENCIL_BACK_PASS_DEPTH_FAIL: v[0] = f.zfail; *kind = Q_ENUM; break;
        default: v[0] = f.zpass; *kind = Q_ENUM; break;
      }
      return 1;
    }
    case GL_ACTIVE_STENCIL_FACE_EXT: v[0] = a->stencil_face; *kind = Q_ENUM; return 1;
    case GL_STENCIL_CLEAR_VALUE: v[0] = a->stencil_clear; return 1;
    case GL_LIGHT_MODEL_AMBIENT:
      for (i = 0; i < 4; i++) v[i] = a->model_ambient[i];
      *kind = Q_COLOR;
      return 4;
    case GL_LIGHT_MODEL_LOCAL_VIEWER: v[0] = a->local_viewer; *kind = Q_BOOL; return 1;
    case GL_LIGHT_MODEL_TWO_SIDE: v[0] = a->two_side; *kind = Q_BOOL; return 1;
    case GL_LIGHT_MODEL_COLOR_CONTROL: v[0] = a->color_control; *kind = Q_ENUM; return 1;
    case GL_MAX_ELEMENTS_VERTICES: case GL_MAX_ELEMENTS_INDICES: v[0] = 65536; return 1;
    case GL_ALIASED_POINT_SIZE_RANGE:
    case GL_ALIASED_LINE_WIDTH_RANGE:
      v[0] = 1;
      v[1] = 64;
      *kind = Q_FLOAT;
      return 2;
    case GL_COLOR_MATERIAL_FACE: v[0] = a->color_material_face; *kind = Q_ENUM; return 1;
    case GL_COLOR_MATERIAL_PARAMETER: v[0] = a->color_material_mode; *kind = Q_ENUM; return 1;
    case GL_FOG_MODE: v[0] = a->fog_mode; *kind = Q_ENUM; return 1;
    case GL_FOG_DENSITY: v[0] = a->fog_density; *kind = Q_FLOAT; return 1;
    case GL_FOG_START: v[0] = a->fog_start; *kind = Q_FLOAT; return 1;
    case GL_FOG_END: v[0] = a->fog_end; *kind = Q_FLOAT; return 1;
    case GL_FOG_COLOR:
      for (i = 0; i < 4; i++) v[i] = a->fog_color[i];
      *kind = Q_COLOR;
      return 4;
    case GL_TEXTURE_BINDING_1D: v[0] = c->tex_1d[u]->name; return 1;
    case GL_TEXTURE_BINDING_2D: v[0] = c->tex_2d[u]->name; return 1;
    case GL_TEXTURE_BINDING_3D: v[0] = c->tex_3d[u]->name; return 1;
    case GL_TEXTURE_BINDING_1D_ARRAY: v[0] = c->tex_1d_array[u]->name; return 1;
    case GL_TEXTURE_BINDING_2D_ARRAY: v[0] = c->tex_2d_array[u]->name; return 1;
    case GL_MAX_ARRAY_TEXTURE_LAYERS: v[0] = SGL_MAX_ARRAY_TEXTURE_LAYERS; return 1;
    /* Transform feedback (OpenGL 3.0). */
    case GL_TRANSFORM_FEEDBACK_BUFFER_BINDING: v[0] = c->xfb.generic ? c->xfb.generic->name : 0; return 1;
    case GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS: v[0] = SGL_MAX_XFB_BUFFERS; return 1;
    case GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS: v[0] = SGL_MAX_XFB_SEPARATE_COMPONENTS; return 1;
    case GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS: v[0] = SGL_MAX_XFB_INTERLEAVED_COMPONENTS; return 1;
    case GL_TEXTURE_BINDING_CUBE_MAP: v[0] = c->tex_cube[u]->name; return 1;
    case GL_TEXTURE_BINDING_RECTANGLE_ARB: v[0] = c->tex_rect[u]->name; return 1;
    case GL_PERSPECTIVE_CORRECTION_HINT: v[0] = a->hint_perspective; *kind = Q_ENUM; return 1;
    case GL_POINT_SMOOTH_HINT: v[0] = a->hint_point; *kind = Q_ENUM; return 1;
    case GL_LINE_SMOOTH_HINT: v[0] = a->hint_line; *kind = Q_ENUM; return 1;
    case GL_POLYGON_SMOOTH_HINT: v[0] = a->hint_polygon; *kind = Q_ENUM; return 1;
    case GL_FOG_HINT: v[0] = a->hint_fog; *kind = Q_ENUM; return 1;
    case GL_TEXTURE_COMPRESSION_HINT: v[0] = a->hint_compression; *kind = Q_ENUM; return 1;
    case GL_SAMPLE_BUFFERS: v[0] = sgl_fb_samples(c) ? 1 : 0; return 1;
    case GL_SAMPLES: v[0] = sgl_fb_samples(c); return 1;
    case GL_SAMPLE_COVERAGE_VALUE: v[0] = a->sample_coverage; *kind = Q_FLOAT; return 1;
    case GL_SAMPLE_COVERAGE_INVERT: v[0] = a->sample_invert; *kind = Q_BOOL; return 1;
    case GL_NUM_COMPRESSED_TEXTURE_FORMATS: v[0] = 6; return 1;
    case GL_COMPRESSED_TEXTURE_FORMATS:
      v[0] = GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
      v[1] = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
      v[2] = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
      v[3] = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
      v[4] = GL_COMPRESSED_RGB_FXT1_3DFX;
      v[5] = GL_COMPRESSED_RGBA_FXT1_3DFX;
      *kind = Q_ENUM;
      return 6;
    case GL_LIST_BASE: v[0] = a->list_base; return 1;
    case GL_LIST_INDEX: v[0] = c->compiling ? c->compiling->name : 0; return 1;
    case GL_LIST_MODE: v[0] = c->compiling ? c->list_mode : 0; *kind = Q_ENUM; return 1;
    case GL_RENDER_MODE: v[0] = c->render_mode; *kind = Q_ENUM; return 1;
    case GL_MAP1_GRID_DOMAIN: v[0] = a->grid1_u1; v[1] = a->grid1_u2; *kind = Q_FLOAT; return 2;
    case GL_MAP1_GRID_SEGMENTS: v[0] = a->grid1_n; return 1;
    case GL_MAP2_GRID_DOMAIN:
      v[0] = a->grid2_u1; v[1] = a->grid2_u2; v[2] = a->grid2_v1; v[3] = a->grid2_v2;
      *kind = Q_FLOAT;
      return 4;
    case GL_MAP2_GRID_SEGMENTS: v[0] = a->grid2_un; v[1] = a->grid2_vn; return 2;
    case GL_ZOOM_X: v[0] = a->zoom_x; *kind = Q_FLOAT; return 1;
    case GL_ZOOM_Y: v[0] = a->zoom_y; *kind = Q_FLOAT; return 1;
    case GL_UNPACK_ALIGNMENT: v[0] = c->c.unpack.alignment; return 1;
    case GL_UNPACK_ROW_LENGTH: v[0] = c->c.unpack.row_length; return 1;
    case GL_UNPACK_SKIP_ROWS: v[0] = c->c.unpack.skip_rows; return 1;
    case GL_UNPACK_SKIP_PIXELS: v[0] = c->c.unpack.skip_pixels; return 1;
    case GL_UNPACK_IMAGE_HEIGHT: v[0] = c->c.unpack.image_height; return 1;
    case GL_UNPACK_SKIP_IMAGES: v[0] = c->c.unpack.skip_images; return 1;
    case GL_UNPACK_SWAP_BYTES: v[0] = c->c.unpack.swap_bytes; *kind = Q_BOOL; return 1;
    case GL_UNPACK_LSB_FIRST: v[0] = c->c.unpack.lsb_first; *kind = Q_BOOL; return 1;
    case GL_PACK_ALIGNMENT: v[0] = c->c.pack.alignment; return 1;
    case GL_PACK_ROW_LENGTH: v[0] = c->c.pack.row_length; return 1;
    case GL_PACK_SKIP_ROWS: v[0] = c->c.pack.skip_rows; return 1;
    case GL_PACK_SKIP_PIXELS: v[0] = c->c.pack.skip_pixels; return 1;
    case GL_PACK_IMAGE_HEIGHT: v[0] = c->c.pack.image_height; return 1;
    case GL_PACK_SKIP_IMAGES: v[0] = c->c.pack.skip_images; return 1;
    case GL_PACK_SWAP_BYTES: v[0] = c->c.pack.swap_bytes; *kind = Q_BOOL; return 1;
    case GL_PACK_LSB_FIRST: v[0] = c->c.pack.lsb_first; *kind = Q_BOOL; return 1;
    case GL_TEXTURE_ENV_MODE: v[0] = a->unit[u].env_mode; *kind = Q_ENUM; return 1;
    case GL_VERTEX_ARRAY_SIZE: v[0] = c->c.vertex.size; return 1;
    case GL_VERTEX_ARRAY_TYPE: v[0] = c->c.vertex.type; *kind = Q_ENUM; return 1;
    case GL_VERTEX_ARRAY_STRIDE: v[0] = c->c.vertex.stride; return 1;
    case GL_NORMAL_ARRAY_TYPE: v[0] = c->c.normal.type; *kind = Q_ENUM; return 1;
    case GL_NORMAL_ARRAY_STRIDE: v[0] = c->c.normal.stride; return 1;
    case GL_COLOR_ARRAY_SIZE: v[0] = c->c.color.size; return 1;
    case GL_COLOR_ARRAY_TYPE: v[0] = c->c.color.type; *kind = Q_ENUM; return 1;
    case GL_COLOR_ARRAY_STRIDE: v[0] = c->c.color.stride; return 1;
    case GL_TEXTURE_COORD_ARRAY_SIZE: v[0] = ta->size; return 1;
    case GL_TEXTURE_COORD_ARRAY_TYPE: v[0] = ta->type; *kind = Q_ENUM; return 1;
    case GL_TEXTURE_COORD_ARRAY_STRIDE: v[0] = ta->stride; return 1;
    case GL_EDGE_FLAG: v[0] = a->edge; *kind = Q_BOOL; return 1;
    case GL_CURRENT_INDEX: v[0] = a->index; *kind = Q_FLOAT; return 1;
    case GL_AUX_BUFFERS: v[0] = 0; return 1;
    case GL_CURRENT_MATRIX_ARB:
    case GL_TRANSPOSE_CURRENT_MATRIX_ARB:
      for (i = 0; i < 16; i++)
        v[i] = pname == GL_CURRENT_MATRIX_ARB ? c->stack->top->m[i] : c->stack->top->m[(i % 4) * 4 + i / 4];
      *kind = Q_FLOAT;
      return 16;
    case GL_CURRENT_MATRIX_STACK_DEPTH_ARB: v[0] = c->stack->depth + 1; return 1;
    case GL_PROGRAM_ERROR_POSITION_ARB: case GL_MAX_VERTEX_ATTRIBS_ARB: case GL_MAX_PROGRAM_MATRICES_ARB:
    case GL_MAX_PROGRAM_MATRIX_STACK_DEPTH_ARB: case GL_MAX_TEXTURE_COORDS_ARB:
    case GL_MAX_TEXTURE_IMAGE_UNITS_ARB: case GL_VERTEX_PROGRAM_BINDING_NV: {
      GLfloat f[4];
      n = sgl_program_get(c, pname, f);
      for (i = 0; i < n; i++) v[i] = f[i];
      return n;
    }
    default: {
      int cap = sgl_cap_index(pname);
      sgl_array *arr = client_array(pname);
      if (arr) {
        v[0] = arr->enabled;
        *kind = Q_BOOL;
        return 1;
      }
      if (cap >= 0) {
        v[0] = a->enabled[cap];
        *kind = Q_BOOL;
        return 1;
      }
      {
        GLfloat f[4];
        int k = SGL_GET_INT;
        n = sgl_rc_get(c, pname, f, &k);
        if (!n) n = sgl_atifs_get(c, pname, f, &k);
        if (!n) n = sgl_nv_get(c, pname, f, &k);
        for (i = 0; i < n; i++) v[i] = f[i];
        *kind = k == SGL_GET_FLOAT ? Q_FLOAT : k == SGL_GET_BOOL ? Q_BOOL : k == SGL_GET_ENUM ? Q_ENUM : Q_INT;
      }
      break;
    }
  }
  return n;
}

/* glGetDoublev: gives state as doubles. */
void APIENTRY sgl_GetDoublev(GLenum pname, GLdouble *params) {
  GLdouble v[16];
  int kind, i, n = query(sgl_ctx, pname, v, &kind);
  if (n == 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < n; i++) params[i] = v[i];
}

/* glGetFloatv: gives state as floats. */
void APIENTRY sgl_GetFloatv(GLenum pname, GLfloat *params) {
  GLdouble v[16];
  int kind, i, n = query(sgl_ctx, pname, v, &kind);
  if (n == 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < n; i++) params[i] = (GLfloat)v[i];
}

/* glGetIntegerv: gives state as integers. Colors map to the range of
 * the integers. */
void APIENTRY sgl_GetIntegerv(GLenum pname, GLint *params) {
  GLdouble v[16];
  int kind, i, n = query(sgl_ctx, pname, v, &kind);
  if (n == 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < n; i++) {
    if (kind == Q_COLOR)
      params[i] = (GLint)(v[i] * 2147483647.0);
    else
      params[i] = (GLint)floor(v[i] + 0.5);
  }
}

/* glGetBooleanv: gives state as booleans. */
void APIENTRY sgl_GetBooleanv(GLenum pname, GLboolean *params) {
  GLdouble v[16];
  int kind, i, n = query(sgl_ctx, pname, v, &kind);
  if (n == 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < n; i++) params[i] = v[i] != 0.0 ? GL_TRUE : GL_FALSE;
}

/* glGetFixedv (OpenGL ES 1.1): gives state as fixed-point values. An
 * enum or a boolean does not change scale. */
void APIENTRY sgl_GetFixedv(GLenum pname, GLfixed *params) {
  GLdouble v[16];
  int kind, i, n = query(sgl_ctx, pname, v, &kind);
  if (n == 0) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  for (i = 0; i < n; i++)
    params[i] = kind == Q_ENUM || kind == Q_BOOL ? (GLfixed)v[i] : sgl_to_fixed(v[i]);
}

/* Gives the color mask of draw buffer i. */
static GLboolean *mask_of(sgl_attrib *a, GLuint i) { return i ? a->color_mask_i[i] : a->color_mask; }

/* Gives the blend switch of draw buffer i. */
static uint8_t *blend_of(sgl_attrib *a, GLuint i) { return i ? &a->blend_i[i] : &a->enabled[SGL_BLEND]; }

/* Fills v with the values of the indexed state target at index and gives
 * their number (OpenGL 3.0 and GL_EXT_draw_buffers2), or gives 0 with
 * the error. */
static int query_indexed(GLenum target, GLuint index, GLint *v) {
  sgl_context *c = outside();
  int i;
  if (!c) return 0;
  if (target == GL_TRANSFORM_FEEDBACK_BUFFER_BINDING || target == GL_TRANSFORM_FEEDBACK_BUFFER_START ||
      target == GL_TRANSFORM_FEEDBACK_BUFFER_SIZE) {
    const sgl_xfb_binding *b;
    if (index >= SGL_MAX_XFB_BUFFERS) {
      sgl_error(GL_INVALID_VALUE);
      return 0;
    }
    b = &c->xfb.bind[index];
    v[0] = target == GL_TRANSFORM_FEEDBACK_BUFFER_BINDING ? (b->buf ? (GLint)b->buf->name : 0)
           : target == GL_TRANSFORM_FEEDBACK_BUFFER_START ? (GLint)b->offset
                                                          : (GLint)b->size;
    return 1;
  }
  if (target != GL_COLOR_WRITEMASK && target != GL_BLEND) {
    sgl_error(GL_INVALID_ENUM);
    return 0;
  }
  if (index >= SGL_MAX_DRAW_BUFFERS) {
    sgl_error(GL_INVALID_VALUE);
    return 0;
  }
  if (target == GL_BLEND) {
    v[0] = *blend_of(&c->a, index) != 0;
    return 1;
  }
  for (i = 0; i < 4; i++) v[i] = mask_of(&c->a, index)[i] != 0;
  return 4;
}

/* glGetIntegeri_v (OpenGL 3.0): gives indexed state as integers. */
void APIENTRY sgl_GetIntegeri_v(GLenum target, GLuint index, GLint *data) {
  GLint v[4];
  int i, n = query_indexed(target, index, v);
  for (i = 0; i < n; i++) data[i] = v[i];
}

/* glGetBooleani_v (OpenGL 3.0): gives indexed state as booleans. */
void APIENTRY sgl_GetBooleani_v(GLenum target, GLuint index, GLboolean *data) {
  GLint v[4];
  int i, n = query_indexed(target, index, v);
  for (i = 0; i < n; i++) data[i] = v[i] ? GL_TRUE : GL_FALSE;
}

/* glColorMaski (OpenGL 3.0): sets which color components are written
 * to draw buffer index. */
void APIENTRY sgl_ColorMaski(GLuint index, GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
  sgl_context *c = outside();
  GLboolean *m;
  if (!c) return;
  if (index >= SGL_MAX_DRAW_BUFFERS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  m = mask_of(&c->a, index);
  m[0] = r;
  m[1] = g;
  m[2] = b;
  m[3] = a;
}

/* Turns the indexed capability cap of draw buffer index on or off. Only
 * GL_BLEND has an index. */
static void set_cap_i(GLenum cap, GLuint index, int on) {
  sgl_context *c = outside();
  if (!c) return;
  if (cap != GL_BLEND) {
    sgl_error(GL_INVALID_ENUM);
    return;
  }
  if (index >= SGL_MAX_DRAW_BUFFERS) {
    sgl_error(GL_INVALID_VALUE);
    return;
  }
  *blend_of(&c->a, index) = (uint8_t)(on ? 1 : 0);
}

/* glEnablei (OpenGL 3.0): turns blending of draw buffer index on. */
void APIENTRY sgl_Enablei(GLenum cap, GLuint index) { set_cap_i(cap, index, 1); }

/* glDisablei (OpenGL 3.0): turns blending of draw buffer index off. */
void APIENTRY sgl_Disablei(GLenum cap, GLuint index) { set_cap_i(cap, index, 0); }

/* glIsEnabledi (OpenGL 3.0): tells if blending of draw buffer index is
 * on. */
GLboolean APIENTRY sgl_IsEnabledi(GLenum cap, GLuint index) {
  GLint v[4];
  return query_indexed(cap == GL_BLEND ? GL_BLEND : 0, index, v) && v[0] ? GL_TRUE : GL_FALSE;
}
