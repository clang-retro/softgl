#!/usr/bin/env python3
"""Write the dispatch code of the software OpenGL (softgl).

    python3 tools/gen-dispatch.py

The script reads the OpenGL 1.0 and 1.1 functions from
include/GL/gl.h, and the extension functions in EXTENSIONS
below. It writes two files:

  - src/dispatch.h: the dispatch table (struct sgl_dispatch),
    with one entry for each function.
  - src/dispatch.c: the exported gl functions, the table that
    is used when no context is current, the table for execution, the
    table for display list compilation, the functions that record a
    command in a display list, and the function that plays a command
    back.

The design is that of opengl32.dll on Windows NT. Each exported gl
function calls the entry of the current dispatch table. The table
changes when a context becomes current and when glNewList starts or
glEndList stops the compilation of a display list.

The functions are of these kinds:

  - A canonical function changes the state or draws. The renderer has it
    as sgl_NAME. In a display list it is recorded: by a generated
    function save_NAME, or by a hand-written save function (HAND_SAVE).
  - A converter (a function of a family, such as glVertex3fv) changes
    its arguments to the canonical form and calls the canonical function
    through the current table. Thus it is the same in both tables. The
    script writes the converters.
  - A shared function is the same in both tables, because the
    specification does not put it in display lists (IMMEDIATE), or
    because it calls the canonical functions through the current table
    (THROUGH). The renderer has it as sgl_NAME.

Copyright (C) clang-retro contributors.
SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GL_H = os.path.join(ROOT, "include", "GL", "gl.h")
OUT_H = os.path.join(ROOT, "src", "dispatch.h")
OUT_C = os.path.join(ROOT, "src", "dispatch.c")

# The C types of the suffixes of the families.
SUFFIX_TYPE = {"b": "GLbyte", "s": "GLshort", "i": "GLint", "f": "GLfloat",
               "d": "GLdouble", "ub": "GLubyte", "us": "GLushort",
               "ui": "GLuint"}

# The extensions of the generic implementation of Windows, which
# wglGetProcAddress gives. Each is (return type, name, parameters).
EXTENSIONS = [
    ("void", "AddSwapHintRectWIN", "GLint x, GLint y, GLsizei width, GLsizei height"),
    ("void", "ColorTableEXT", "GLenum target, GLenum internalFormat, GLsizei width, GLenum format, GLenum type, const void *table"),
    ("void", "ColorSubTableEXT", "GLenum target, GLsizei start, GLsizei count, GLenum format, GLenum type, const void *data"),
    ("void", "GetColorTableEXT", "GLenum target, GLenum format, GLenum type, void *data"),
    ("void", "GetColorTableParameterivEXT", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetColorTableParameterfvEXT", "GLenum target, GLenum pname, GLfloat *params"),
    ("void", "ArrayElementEXT", "GLint i"),
    ("void", "ColorPointerEXT", "GLint size, GLenum type, GLsizei stride, GLsizei count, const void *pointer"),
    ("void", "DrawArraysEXT", "GLenum mode, GLint first, GLsizei count"),
    ("void", "EdgeFlagPointerEXT", "GLsizei stride, GLsizei count, const GLboolean *pointer"),
    ("void", "GetPointervEXT", "GLenum pname, void **params"),
    ("void", "IndexPointerEXT", "GLenum type, GLsizei stride, GLsizei count, const void *pointer"),
    ("void", "NormalPointerEXT", "GLenum type, GLsizei stride, GLsizei count, const void *pointer"),
    ("void", "TexCoordPointerEXT", "GLint size, GLenum type, GLsizei stride, GLsizei count, const void *pointer"),
    ("void", "VertexPointerEXT", "GLint size, GLenum type, GLsizei stride, GLsizei count, const void *pointer"),
]


def multitexcoord():
    """Give the glMultiTexCoord family of OpenGL 1.3, in the form of
    EXTENSIONS."""
    out = []
    types = {"s": "GLshort", "i": "GLint", "f": "GLfloat", "d": "GLdouble"}
    for n in range(1, 5):
        for t in "sifd":
            names = ["s", "t", "r", "q"][:n]
            out.append(("void", "MultiTexCoord%d%s" % (n, t),
                        "GLenum target, " + ", ".join("%s %s" % (types[t], x) for x in names)))
            out.append(("void", "MultiTexCoord%d%sv" % (n, t),
                        "GLenum target, const %s *v" % types[t]))
    return out


def secondarycolor():
    """Give the glSecondaryColor3 family of OpenGL 1.4, in the form of
    EXTENSIONS."""
    out = []
    for t in ("b", "s", "i", "f", "d", "ub", "us", "ui"):
        typ = SUFFIX_TYPE[t]
        out.append(("void", "SecondaryColor3%s" % t, "%s red, %s green, %s blue" % (typ, typ, typ)))
        out.append(("void", "SecondaryColor3%sv" % t, "const %s *v" % typ))
    return out


def windowpos():
    """Give the glWindowPos family of OpenGL 1.4, in the form of
    EXTENSIONS."""
    out = []
    types = {"s": "GLshort", "i": "GLint", "f": "GLfloat", "d": "GLdouble"}
    for n in (2, 3):
        for t in "sifd":
            names = ["x", "y", "z"][:n]
            out.append(("void", "WindowPos%d%s" % (n, t),
                        ", ".join("%s %s" % (types[t], x) for x in names)))
            out.append(("void", "WindowPos%d%sv" % (n, t), "const %s *v" % types[t]))
    return out


# The functions of OpenGL 1.2 to 1.5 that the renderer has. On Windows,
# opengl32.dll does not export them: wglGetProcAddress gives them.
EXTENSIONS += [
    ("void", "DrawRangeElements", "GLenum mode, GLuint start, GLuint end, GLsizei count, GLenum type, const void *indices"),
    ("void", "TexImage3D", "GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void *pixels"),
    ("void", "TexSubImage3D", "GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void *pixels"),
    ("void", "CopyTexSubImage3D", "GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLint x, GLint y, GLsizei width, GLsizei height"),
    ("void", "CompressedTexImage1D", "GLenum target, GLint level, GLenum internalformat, GLsizei width, GLint border, GLsizei imageSize, const void *data"),
    ("void", "CompressedTexImage2D", "GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data"),
    ("void", "CompressedTexImage3D", "GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void *data"),
    ("void", "CompressedTexSubImage1D", "GLenum target, GLint level, GLint xoffset, GLsizei width, GLenum format, GLsizei imageSize, const void *data"),
    ("void", "CompressedTexSubImage2D", "GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data"),
    ("void", "CompressedTexSubImage3D", "GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void *data"),
    ("void", "GetCompressedTexImage", "GLenum target, GLint level, void *img"),
    ("void", "SampleCoverage", "GLfloat value, GLboolean invert"),
    ("void", "ActiveTexture", "GLenum texture"),
    ("void", "ClientActiveTexture", "GLenum texture"),
] + multitexcoord() + [
    ("void", "LoadTransposeMatrixf", "const GLfloat *m"),
    ("void", "LoadTransposeMatrixd", "const GLdouble *m"),
    ("void", "MultTransposeMatrixf", "const GLfloat *m"),
    ("void", "MultTransposeMatrixd", "const GLdouble *m"),
] + [
    ("void", "BlendFuncSeparate", "GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha"),
    ("void", "BlendColor", "GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha"),
    ("void", "BlendEquation", "GLenum mode"),
    ("void", "FogCoordf", "GLfloat coord"),
    ("void", "FogCoordfv", "const GLfloat *coord"),
    ("void", "FogCoordd", "GLdouble coord"),
    ("void", "FogCoorddv", "const GLdouble *coord"),
    ("void", "FogCoordPointer", "GLenum type, GLsizei stride, const void *pointer"),
    ("void", "MultiDrawArrays", "GLenum mode, const GLint *first, const GLsizei *count, GLsizei drawcount"),
    ("void", "MultiDrawElements", "GLenum mode, const GLsizei *count, GLenum type, const void *const *indices, GLsizei drawcount"),
    ("void", "PointParameterf", "GLenum pname, GLfloat param"),
    ("void", "PointParameterfv", "GLenum pname, const GLfloat *params"),
    ("void", "PointParameteri", "GLenum pname, GLint param"),
    ("void", "PointParameteriv", "GLenum pname, const GLint *params"),
] + secondarycolor() + [
    ("void", "SecondaryColorPointer", "GLint size, GLenum type, GLsizei stride, const void *pointer"),
] + windowpos() + [
    ("void", "BindBuffer", "GLenum target, GLuint buffer"),
    ("void", "DeleteBuffers", "GLsizei n, const GLuint *buffers"),
    ("void", "GenBuffers", "GLsizei n, GLuint *buffers"),
    ("GLboolean", "IsBuffer", "GLuint buffer"),
    ("void", "BufferData", "GLenum target, GLsizeiptr size, const void *data, GLenum usage"),
    ("void", "BufferSubData", "GLenum target, GLintptr offset, GLsizeiptr size, const void *data"),
    ("void", "GetBufferSubData", "GLenum target, GLintptr offset, GLsizeiptr size, void *data"),
    ("void *", "MapBuffer", "GLenum target, GLenum access"),
    ("GLboolean", "UnmapBuffer", "GLenum target"),
    ("void", "GetBufferParameteriv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetBufferPointerv", "GLenum target, GLenum pname, void **params"),
    ("void", "GenQueries", "GLsizei n, GLuint *ids"),
    ("void", "DeleteQueries", "GLsizei n, const GLuint *ids"),
    ("GLboolean", "IsQuery", "GLuint id"),
    ("void", "BeginQuery", "GLenum target, GLuint id"),
    ("void", "EndQuery", "GLenum target"),
    ("void", "GetQueryiv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetQueryObjectiv", "GLuint id, GLenum pname, GLint *params"),
    ("void", "GetQueryObjectuiv", "GLuint id, GLenum pname, GLuint *params"),
]

# Extensions of the period that the programs look for: the arrays that
# do not change (GL_EXT_compiled_vertex_array), the first polygon offset
# (GL_EXT_polygon_offset) and the first multitexture (GL_SGIS_multitexture).
EXTENSIONS += [
    ("void", "LockArraysEXT", "GLint first, GLsizei count"),
    ("void", "UnlockArraysEXT", ""),
    ("void", "PolygonOffsetEXT", "GLfloat factor, GLfloat bias"),
    ("void", "SelectTextureSGIS", "GLenum target"),
    ("void", "SelectTextureCoordSetSGIS", "GLenum target"),
    ("void", "SelectTextureTransformSGIS", "GLenum target"),
    ("void", "MultiTexCoord2fSGIS", "GLenum target, GLfloat s, GLfloat t"),
    ("void", "MultiTexCoord2fvSGIS", "GLenum target, const GLfloat *v"),
]

# The imaging subset of OpenGL 1.2 (GL_ARB_imaging). glColorTable,
# glColorSubTable, glGetColorTable and glGetColorTableParameter are the
# functions of GL_EXT_paletted_texture under their core names (see
# ALIASES): one function serves the palettes and the imaging tables.
IMAGING = [
    ("void", "ColorTableParameterfv", "GLenum target, GLenum pname, const GLfloat *params"),
    ("void", "ColorTableParameteriv", "GLenum target, GLenum pname, const GLint *params"),
    ("void", "CopyColorTable", "GLenum target, GLenum internalformat, GLint x, GLint y, GLsizei width"),
    ("void", "CopyColorSubTable", "GLenum target, GLsizei start, GLint x, GLint y, GLsizei width"),
    ("void", "ConvolutionFilter1D", "GLenum target, GLenum internalformat, GLsizei width, GLenum format, GLenum type, const void *image"),
    ("void", "ConvolutionFilter2D", "GLenum target, GLenum internalformat, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *image"),
    ("void", "ConvolutionParameterf", "GLenum target, GLenum pname, GLfloat params"),
    ("void", "ConvolutionParameterfv", "GLenum target, GLenum pname, const GLfloat *params"),
    ("void", "ConvolutionParameteri", "GLenum target, GLenum pname, GLint params"),
    ("void", "ConvolutionParameteriv", "GLenum target, GLenum pname, const GLint *params"),
    ("void", "CopyConvolutionFilter1D", "GLenum target, GLenum internalformat, GLint x, GLint y, GLsizei width"),
    ("void", "CopyConvolutionFilter2D", "GLenum target, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height"),
    ("void", "GetConvolutionFilter", "GLenum target, GLenum format, GLenum type, void *image"),
    ("void", "GetConvolutionParameterfv", "GLenum target, GLenum pname, GLfloat *params"),
    ("void", "GetConvolutionParameteriv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetSeparableFilter", "GLenum target, GLenum format, GLenum type, void *row, void *column, void *span"),
    ("void", "SeparableFilter2D", "GLenum target, GLenum internalformat, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *row, const void *column"),
    ("void", "GetHistogram", "GLenum target, GLboolean reset, GLenum format, GLenum type, void *values"),
    ("void", "GetHistogramParameterfv", "GLenum target, GLenum pname, GLfloat *params"),
    ("void", "GetHistogramParameteriv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetMinmax", "GLenum target, GLboolean reset, GLenum format, GLenum type, void *values"),
    ("void", "GetMinmaxParameterfv", "GLenum target, GLenum pname, GLfloat *params"),
    ("void", "GetMinmaxParameteriv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "Histogram", "GLenum target, GLsizei width, GLenum internalformat, GLboolean sink"),
    ("void", "Minmax", "GLenum target, GLenum internalformat, GLboolean sink"),
    ("void", "ResetHistogram", "GLenum target"),
    ("void", "ResetMinmax", "GLenum target"),
]
EXTENSIONS += IMAGING

# Two-sided stencil: GL_EXT_stencil_two_side, GL_ATI_separate_stencil
# and the functions of OpenGL 2.0 with the same work.
EXTENSIONS += [
    ("void", "ActiveStencilFaceEXT", "GLenum face"),
    ("void", "StencilFuncSeparate", "GLenum face, GLenum func, GLint ref, GLuint mask"),
    ("void", "StencilOpSeparate", "GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass"),
    ("void", "StencilMaskSeparate", "GLenum face, GLuint mask"),
    ("void", "StencilFuncSeparateATI", "GLenum frontfunc, GLenum backfunc, GLint ref, GLuint mask"),
]



def vertexattrib():
    """Give the glVertexAttrib*ARB functions of GL_ARB_vertex_program."""
    out = []
    for n in (1, 2, 3, 4):
        for t in ("s", "f", "d"):
            names = ", ".join("GL%s %s" % ({"s": "short", "f": "float", "d": "double"}[t], c)
                              for c in "xyzw"[:n])
            out.append(("void", "VertexAttrib%d%sARB" % (n, t), "GLuint index, " + names))
            out.append(("void", "VertexAttrib%d%svARB" % (n, t),
                        "GLuint index, const %s *v" % SUFFIX_TYPE[t]))
    for t in ("b", "i", "ub", "us", "ui"):
        out.append(("void", "VertexAttrib4%svARB" % t, "GLuint index, const %s *v" % SUFFIX_TYPE[t]))
    for t in ("b", "s", "i", "ub", "us", "ui"):
        out.append(("void", "VertexAttrib4N%svARB" % t, "GLuint index, const %s *v" % SUFFIX_TYPE[t]))
    out.append(("void", "VertexAttrib4NubARB", "GLuint index, GLubyte x, GLubyte y, GLubyte z, GLubyte w"))
    return out


# GL_ARB_vertex_program and GL_ARB_fragment_program (program.c).
EXTENSIONS += vertexattrib() + [
    ("void", "VertexAttribPointerARB", "GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer"),
    ("void", "EnableVertexAttribArrayARB", "GLuint index"),
    ("void", "DisableVertexAttribArrayARB", "GLuint index"),
    ("void", "ProgramStringARB", "GLenum target, GLenum format, GLsizei len, const void *string"),
    ("void", "BindProgramARB", "GLenum target, GLuint program"),
    ("void", "DeleteProgramsARB", "GLsizei n, const GLuint *programs"),
    ("void", "GenProgramsARB", "GLsizei n, GLuint *programs"),
    ("void", "ProgramEnvParameter4dARB", "GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w"),
    ("void", "ProgramEnvParameter4dvARB", "GLenum target, GLuint index, const GLdouble *params"),
    ("void", "ProgramEnvParameter4fARB", "GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w"),
    ("void", "ProgramEnvParameter4fvARB", "GLenum target, GLuint index, const GLfloat *params"),
    ("void", "ProgramLocalParameter4dARB", "GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w"),
    ("void", "ProgramLocalParameter4dvARB", "GLenum target, GLuint index, const GLdouble *params"),
    ("void", "ProgramLocalParameter4fARB", "GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w"),
    ("void", "ProgramLocalParameter4fvARB", "GLenum target, GLuint index, const GLfloat *params"),
    ("void", "GetProgramEnvParameterdvARB", "GLenum target, GLuint index, GLdouble *params"),
    ("void", "GetProgramEnvParameterfvARB", "GLenum target, GLuint index, GLfloat *params"),
    ("void", "GetProgramLocalParameterdvARB", "GLenum target, GLuint index, GLdouble *params"),
    ("void", "GetProgramLocalParameterfvARB", "GLenum target, GLuint index, GLfloat *params"),
    ("void", "GetProgramivARB", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetProgramStringARB", "GLenum target, GLenum pname, void *string"),
    ("void", "GetVertexAttribdvARB", "GLuint index, GLenum pname, GLdouble *params"),
    ("void", "GetVertexAttribfvARB", "GLuint index, GLenum pname, GLfloat *params"),
    ("void", "GetVertexAttribivARB", "GLuint index, GLenum pname, GLint *params"),
    ("void", "GetVertexAttribPointervARB", "GLuint index, GLenum pname, void **pointer"),
    ("GLboolean", "IsProgramARB", "GLuint program"),
]

# GL_EXT_framebuffer_object (fbo.c). No function of it goes into a
# display list.
FBO = [
    ("GLboolean", "IsRenderbufferEXT", "GLuint renderbuffer"),
    ("void", "BindRenderbufferEXT", "GLenum target, GLuint renderbuffer"),
    ("void", "DeleteRenderbuffersEXT", "GLsizei n, const GLuint *renderbuffers"),
    ("void", "GenRenderbuffersEXT", "GLsizei n, GLuint *renderbuffers"),
    ("void", "RenderbufferStorageEXT", "GLenum target, GLenum internalformat, GLsizei width, GLsizei height"),
    ("void", "GetRenderbufferParameterivEXT", "GLenum target, GLenum pname, GLint *params"),
    ("GLboolean", "IsFramebufferEXT", "GLuint framebuffer"),
    ("void", "BindFramebufferEXT", "GLenum target, GLuint framebuffer"),
    ("void", "DeleteFramebuffersEXT", "GLsizei n, const GLuint *framebuffers"),
    ("void", "GenFramebuffersEXT", "GLsizei n, GLuint *framebuffers"),
    ("GLenum", "CheckFramebufferStatusEXT", "GLenum target"),
    ("void", "FramebufferTexture1DEXT", "GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level"),
    ("void", "FramebufferTexture2DEXT", "GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level"),
    ("void", "FramebufferTexture3DEXT", "GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level, GLint zoffset"),
    ("void", "FramebufferRenderbufferEXT", "GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer"),
    ("void", "GetFramebufferAttachmentParameterivEXT", "GLenum target, GLenum attachment, GLenum pname, GLint *params"),
    ("void", "GenerateMipmapEXT", "GLenum target"),
]
EXTENSIONS += FBO

# GL_NV_register_combiners and GL_NV_register_combiners2 (combiners.c).
COMBINERS = [
    ("void", "CombinerParameterfvNV", "GLenum pname, const GLfloat *params"),
    ("void", "CombinerParameterfNV", "GLenum pname, GLfloat param"),
    ("void", "CombinerParameterivNV", "GLenum pname, const GLint *params"),
    ("void", "CombinerParameteriNV", "GLenum pname, GLint param"),
    ("void", "CombinerInputNV", "GLenum stage, GLenum portion, GLenum variable, GLenum input, GLenum mapping, GLenum componentUsage"),
    ("void", "CombinerOutputNV", "GLenum stage, GLenum portion, GLenum abOutput, GLenum cdOutput, GLenum sumOutput, GLenum scale, GLenum bias, GLboolean abDotProduct, GLboolean cdDotProduct, GLboolean muxSum"),
    ("void", "FinalCombinerInputNV", "GLenum variable, GLenum input, GLenum mapping, GLenum componentUsage"),
    ("void", "GetCombinerInputParameterfvNV", "GLenum stage, GLenum portion, GLenum variable, GLenum pname, GLfloat *params"),
    ("void", "GetCombinerInputParameterivNV", "GLenum stage, GLenum portion, GLenum variable, GLenum pname, GLint *params"),
    ("void", "GetCombinerOutputParameterfvNV", "GLenum stage, GLenum portion, GLenum pname, GLfloat *params"),
    ("void", "GetCombinerOutputParameterivNV", "GLenum stage, GLenum portion, GLenum pname, GLint *params"),
    ("void", "GetFinalCombinerInputParameterfvNV", "GLenum variable, GLenum pname, GLfloat *params"),
    ("void", "GetFinalCombinerInputParameterivNV", "GLenum variable, GLenum pname, GLint *params"),
    ("void", "CombinerStageParameterfvNV", "GLenum stage, GLenum pname, const GLfloat *params"),
    ("void", "GetCombinerStageParameterfvNV", "GLenum stage, GLenum pname, GLfloat *params"),
]
EXTENSIONS += COMBINERS

# GL_NV_vertex_program (nvprog.c). The functions that are the same as
# those of GL_ARB_vertex_program are in ALIASES.
NVPROG = [
    ("GLboolean", "AreProgramsResidentNV", "GLsizei n, const GLuint *programs, GLboolean *residences"),
    ("void", "ExecuteProgramNV", "GLenum target, GLuint id, const GLfloat *params"),
    ("void", "GetProgramParameterdvNV", "GLenum target, GLuint index, GLenum pname, GLdouble *params"),
    ("void", "GetProgramParameterfvNV", "GLenum target, GLuint index, GLenum pname, GLfloat *params"),
    ("void", "GetProgramivNV", "GLuint id, GLenum pname, GLint *params"),
    ("void", "GetProgramStringNV", "GLuint id, GLenum pname, GLubyte *program"),
    ("void", "GetTrackMatrixivNV", "GLenum target, GLuint address, GLenum pname, GLint *params"),
    ("void", "LoadProgramNV", "GLenum target, GLuint id, GLsizei len, const GLubyte *program"),
    ("void", "ProgramParameter4dNV", "GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w"),
    ("void", "ProgramParameter4dvNV", "GLenum target, GLuint index, const GLdouble *v"),
    ("void", "ProgramParameter4fNV", "GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w"),
    ("void", "ProgramParameter4fvNV", "GLenum target, GLuint index, const GLfloat *v"),
    ("void", "ProgramParameters4dvNV", "GLenum target, GLuint index, GLsizei count, const GLdouble *v"),
    ("void", "ProgramParameters4fvNV", "GLenum target, GLuint index, GLsizei count, const GLfloat *v"),
    ("void", "RequestResidentProgramsNV", "GLsizei n, const GLuint *programs"),
    ("void", "TrackMatrixNV", "GLenum target, GLuint address, GLenum matrix, GLenum transform"),
    ("void", "VertexAttribPointerNV", "GLuint index, GLint fsize, GLenum type, GLsizei stride, const void *pointer"),
    ("void", "VertexAttribs1dvNV", "GLuint index, GLsizei count, const GLdouble *v"),
    ("void", "VertexAttribs1fvNV", "GLuint index, GLsizei count, const GLfloat *v"),
    ("void", "VertexAttribs1svNV", "GLuint index, GLsizei count, const GLshort *v"),
    ("void", "VertexAttribs2dvNV", "GLuint index, GLsizei count, const GLdouble *v"),
    ("void", "VertexAttribs2fvNV", "GLuint index, GLsizei count, const GLfloat *v"),
    ("void", "VertexAttribs2svNV", "GLuint index, GLsizei count, const GLshort *v"),
    ("void", "VertexAttribs3dvNV", "GLuint index, GLsizei count, const GLdouble *v"),
    ("void", "VertexAttribs3fvNV", "GLuint index, GLsizei count, const GLfloat *v"),
    ("void", "VertexAttribs3svNV", "GLuint index, GLsizei count, const GLshort *v"),
    ("void", "VertexAttribs4dvNV", "GLuint index, GLsizei count, const GLdouble *v"),
    ("void", "VertexAttribs4fvNV", "GLuint index, GLsizei count, const GLfloat *v"),
    ("void", "VertexAttribs4svNV", "GLuint index, GLsizei count, const GLshort *v"),
    ("void", "VertexAttribs4ubvNV", "GLuint index, GLsizei count, const GLubyte *v"),
]
EXTENSIONS += NVPROG

# GL_ATI_fragment_shader (atifs.c). Only glBindFragmentShaderATI and
# glSetFragmentShaderConstantATI go into a display list.
ATIFS = [
    ("GLuint", "GenFragmentShadersATI", "GLuint range"),
    ("void", "BindFragmentShaderATI", "GLuint id"),
    ("void", "DeleteFragmentShaderATI", "GLuint id"),
    ("void", "BeginFragmentShaderATI", ""),
    ("void", "EndFragmentShaderATI", ""),
    ("void", "PassTexCoordATI", "GLuint dst, GLuint coord, GLenum swizzle"),
    ("void", "SampleMapATI", "GLuint dst, GLuint interp, GLenum swizzle"),
    ("void", "ColorFragmentOp1ATI", "GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod"),
    ("void", "ColorFragmentOp2ATI", "GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod"),
    ("void", "ColorFragmentOp3ATI", "GLenum op, GLuint dst, GLuint dstMask, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod, GLuint arg3, GLuint arg3Rep, GLuint arg3Mod"),
    ("void", "AlphaFragmentOp1ATI", "GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod"),
    ("void", "AlphaFragmentOp2ATI", "GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod"),
    ("void", "AlphaFragmentOp3ATI", "GLenum op, GLuint dst, GLuint dstMod, GLuint arg1, GLuint arg1Rep, GLuint arg1Mod, GLuint arg2, GLuint arg2Rep, GLuint arg2Mod, GLuint arg3, GLuint arg3Rep, GLuint arg3Mod"),
    ("void", "SetFragmentShaderConstantATI", "GLuint dst, const GLfloat *value"),
]
EXTENSIONS += ATIFS

# The OpenGL 2.0 functions that are not of GLSL (context.c).
GL20 = [
    ("void", "BlendEquationSeparate", "GLenum modeRGB, GLenum modeAlpha"),
    ("void", "DrawBuffers", "GLsizei n, const GLenum *bufs"),
]
EXTENSIONS += GL20

# GLSL: the shader and program objects of OpenGL 2.0 (shader.c), and the
# functions of GL_ARB_shader_objects that OpenGL 2.0 does not have.
GLSL = [
    ("GLuint", "CreateShader", "GLenum type"),
    ("void", "ShaderSource", "GLuint shader, GLsizei count, const GLchar **string, const GLint *length"),
    ("void", "CompileShader", "GLuint shader"),
    ("void", "DeleteShader", "GLuint shader"),
    ("GLuint", "CreateProgram", ""),
    ("void", "AttachShader", "GLuint program, GLuint shader"),
    ("void", "DetachShader", "GLuint program, GLuint shader"),
    ("void", "LinkProgram", "GLuint program"),
    ("void", "UseProgram", "GLuint program"),
    ("void", "ValidateProgram", "GLuint program"),
    ("void", "DeleteProgram", "GLuint program"),
    ("void", "GetShaderiv", "GLuint shader, GLenum pname, GLint *params"),
    ("void", "GetProgramiv", "GLuint program, GLenum pname, GLint *params"),
    ("void", "GetShaderInfoLog", "GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog"),
    ("void", "GetProgramInfoLog", "GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog"),
    ("void", "GetShaderSource", "GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *source"),
    ("void", "GetAttachedShaders", "GLuint program, GLsizei maxCount, GLsizei *count, GLuint *shaders"),
    ("GLboolean", "IsShader", "GLuint shader"),
    ("GLboolean", "IsProgram", "GLuint program"),
    ("GLint", "GetUniformLocation", "GLuint program, const GLchar *name"),
    ("void", "GetActiveUniform", "GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name"),
    ("void", "GetUniformfv", "GLuint program, GLint location, GLfloat *params"),
    ("void", "GetUniformiv", "GLuint program, GLint location, GLint *params"),
    ("void", "Uniform1f", "GLint location, GLfloat v0"),
    ("void", "Uniform2f", "GLint location, GLfloat v0, GLfloat v1"),
    ("void", "Uniform3f", "GLint location, GLfloat v0, GLfloat v1, GLfloat v2"),
    ("void", "Uniform4f", "GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3"),
    ("void", "Uniform1i", "GLint location, GLint v0"),
    ("void", "Uniform2i", "GLint location, GLint v0, GLint v1"),
    ("void", "Uniform3i", "GLint location, GLint v0, GLint v1, GLint v2"),
    ("void", "Uniform4i", "GLint location, GLint v0, GLint v1, GLint v2, GLint v3"),
    ("void", "Uniform1fv", "GLint location, GLsizei count, const GLfloat *value"),
    ("void", "Uniform2fv", "GLint location, GLsizei count, const GLfloat *value"),
    ("void", "Uniform3fv", "GLint location, GLsizei count, const GLfloat *value"),
    ("void", "Uniform4fv", "GLint location, GLsizei count, const GLfloat *value"),
    ("void", "Uniform1iv", "GLint location, GLsizei count, const GLint *value"),
    ("void", "Uniform2iv", "GLint location, GLsizei count, const GLint *value"),
    ("void", "Uniform3iv", "GLint location, GLsizei count, const GLint *value"),
    ("void", "Uniform4iv", "GLint location, GLsizei count, const GLint *value"),
    ("void", "UniformMatrix2fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix3fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix4fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    # OpenGL 2.1: the matrices that are not square.
    ("void", "UniformMatrix2x3fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix3x2fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix2x4fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix4x2fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix3x4fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "UniformMatrix4x3fv", "GLint location, GLsizei count, GLboolean transpose, const GLfloat *value"),
    ("void", "BindAttribLocation", "GLuint program, GLuint index, const GLchar *name"),
    ("void", "GetActiveAttrib", "GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name"),
    ("GLint", "GetAttribLocation", "GLuint program, const GLchar *name"),
    ("void", "DeleteObjectARB", "GLhandleARB obj"),
    ("GLhandleARB", "GetHandleARB", "GLenum pname"),
    ("void", "GetInfoLogARB", "GLhandleARB obj, GLsizei maxLength, GLsizei *length, GLcharARB *infoLog"),
    ("void", "GetObjectParameterfvARB", "GLhandleARB obj, GLenum pname, GLfloat *params"),
    ("void", "GetObjectParameterivARB", "GLhandleARB obj, GLenum pname, GLint *params"),
    ("void", "GetAttachedObjectsARB", "GLhandleARB containerObj, GLsizei maxCount, GLsizei *count, GLhandleARB *obj"),
]
EXTENSIONS += GLSL

# OpenGL 3.0: the indexed state, conditional rendering, glClearBuffer,
# buffer map ranges and vertex array objects (context.c, gl30.c,
# pixels.c and buffer.c).
GL30 = [
    ("const GLubyte *", "GetStringi", "GLenum name, GLuint index"),
    ("void", "ColorMaski", "GLuint index, GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha"),
    ("void", "GetBooleani_v", "GLenum target, GLuint index, GLboolean *data"),
    ("void", "GetIntegeri_v", "GLenum target, GLuint index, GLint *data"),
    ("void", "Enablei", "GLenum target, GLuint index"),
    ("void", "Disablei", "GLenum target, GLuint index"),
    ("GLboolean", "IsEnabledi", "GLenum target, GLuint index"),
    ("void", "BeginConditionalRender", "GLuint id, GLenum mode"),
    ("void", "EndConditionalRender", ""),
    ("void", "ClearBufferiv", "GLenum buffer, GLint drawbuffer, const GLint *value"),
    ("void", "ClearBufferuiv", "GLenum buffer, GLint drawbuffer, const GLuint *value"),
    ("void", "ClearBufferfv", "GLenum buffer, GLint drawbuffer, const GLfloat *value"),
    ("void", "ClearBufferfi", "GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil"),
    ("void *", "MapBufferRange", "GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access"),
    ("void", "FlushMappedBufferRange", "GLenum target, GLintptr offset, GLsizeiptr length"),
    ("void", "BindVertexArray", "GLuint array"),
    ("void", "DeleteVertexArrays", "GLsizei n, const GLuint *arrays"),
    ("void", "GenVertexArrays", "GLsizei n, GLuint *arrays"),
    ("GLboolean", "IsVertexArray", "GLuint array"),
    # The integer texture parameters (texwide.c).
    ("void", "TexParameterIiv", "GLenum target, GLenum pname, const GLint *params"),
    ("void", "TexParameterIuiv", "GLenum target, GLenum pname, const GLuint *params"),
    ("void", "GetTexParameterIiv", "GLenum target, GLenum pname, GLint *params"),
    ("void", "GetTexParameterIuiv", "GLenum target, GLenum pname, GLuint *params"),
    # GL_EXT_texture_array (fbo.c).
    ("void", "FramebufferTextureLayer", "GLenum target, GLenum attachment, GLuint texture, GLint level, GLint layer"),
    # Transform feedback (xfb.c and shader.c).
    ("void", "BindBufferRange", "GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size"),
    ("void", "BindBufferBase", "GLenum target, GLuint index, GLuint buffer"),
    ("void", "BeginTransformFeedback", "GLenum primitiveMode"),
    ("void", "EndTransformFeedback", ""),
    ("void", "TransformFeedbackVaryings", "GLuint program, GLsizei count, const GLchar *const *varyings, GLenum bufferMode"),
    ("void", "GetTransformFeedbackVarying", "GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLsizei *size, GLenum *type, GLchar *name"),
    # GLSL 1.30 (shader.c).
    ("void", "BindFragDataLocation", "GLuint program, GLuint color, const GLchar *name"),
    ("GLint", "GetFragDataLocation", "GLuint program, const GLchar *name"),
    ("void", "Uniform1ui", "GLint location, GLuint v0"),
    ("void", "Uniform2ui", "GLint location, GLuint v0, GLuint v1"),
    ("void", "Uniform3ui", "GLint location, GLuint v0, GLuint v1, GLuint v2"),
    ("void", "Uniform4ui", "GLint location, GLuint v0, GLuint v1, GLuint v2, GLuint v3"),
    ("void", "Uniform1uiv", "GLint location, GLsizei count, const GLuint *value"),
    ("void", "Uniform2uiv", "GLint location, GLsizei count, const GLuint *value"),
    ("void", "Uniform3uiv", "GLint location, GLsizei count, const GLuint *value"),
    ("void", "Uniform4uiv", "GLint location, GLsizei count, const GLuint *value"),
    ("void", "GetUniformuiv", "GLuint program, GLint location, GLuint *params"),
    ("void", "VertexAttribIPointer", "GLuint index, GLint size, GLenum type, GLsizei stride, const void *pointer"),
    ("void", "ClampColor", "GLenum target, GLenum clamp"),
    ("void", "GetVertexAttribIiv", "GLuint index, GLenum pname, GLint *params"),
    ("void", "GetVertexAttribIuiv", "GLuint index, GLenum pname, GLuint *params"),
    # GL_EXT_framebuffer_blit and GL_EXT_framebuffer_multisample (fbo.c
    # and pixels.c).
    ("void", "BlitFramebuffer", "GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter"),
    ("void", "RenderbufferStorageMultisample", "GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height"),
]


def vertexattrib_i():
    """Give the glVertexAttribI* functions of OpenGL 3.0. VertexAttribI4i
    and VertexAttribI4ui are canonical; the others convert to them."""
    out = []
    for t, ctype in (("i", "GLint"), ("ui", "GLuint")):
        for n in (1, 2, 3, 4):
            names = ", ".join("%s %s" % (ctype, c) for c in "xyzw"[:n])
            out.append(("void", "VertexAttribI%d%s" % (n, t), "GLuint index, " + names))
            out.append(("void", "VertexAttribI%d%sv" % (n, t), "GLuint index, const %s *v" % ctype))
    for t in ("b", "s", "ub", "us"):
        out.append(("void", "VertexAttribI4%sv" % t, "GLuint index, const %s *v" % SUFFIX_TYPE[t]))
    return out


GL30 += vertexattrib_i()
EXTENSIONS += GL30

# OpenGL ES 1.1 (es.c): the fixed-point functions, the float functions of
# GL_OES_single_precision and the OES extensions of OpenGL ES 1.1.
ES1 = [
    ("void", "AlphaFuncx", "GLenum func, GLfixed ref"),
    ("void", "ClearColorx", "GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha"),
    ("void", "ClearDepthx", "GLfixed depth"),
    ("void", "ClipPlanex", "GLenum plane, const GLfixed *equation"),
    ("void", "Color4x", "GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha"),
    ("void", "DepthRangex", "GLfixed n, GLfixed f"),
    ("void", "Fogx", "GLenum pname, GLfixed param"),
    ("void", "Fogxv", "GLenum pname, const GLfixed *param"),
    ("void", "Frustumx", "GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f"),
    ("void", "GetClipPlanex", "GLenum plane, GLfixed *equation"),
    ("void", "GetFixedv", "GLenum pname, GLfixed *params"),
    ("void", "GetLightxv", "GLenum light, GLenum pname, GLfixed *params"),
    ("void", "GetMaterialxv", "GLenum face, GLenum pname, GLfixed *params"),
    ("void", "GetTexEnvxv", "GLenum target, GLenum pname, GLfixed *params"),
    ("void", "GetTexParameterxv", "GLenum target, GLenum pname, GLfixed *params"),
    ("void", "LightModelx", "GLenum pname, GLfixed param"),
    ("void", "LightModelxv", "GLenum pname, const GLfixed *param"),
    ("void", "Lightx", "GLenum light, GLenum pname, GLfixed param"),
    ("void", "Lightxv", "GLenum light, GLenum pname, const GLfixed *params"),
    ("void", "LineWidthx", "GLfixed width"),
    ("void", "LoadMatrixx", "const GLfixed *m"),
    ("void", "Materialx", "GLenum face, GLenum pname, GLfixed param"),
    ("void", "Materialxv", "GLenum face, GLenum pname, const GLfixed *param"),
    ("void", "MultMatrixx", "const GLfixed *m"),
    ("void", "MultiTexCoord4x", "GLenum texture, GLfixed s, GLfixed t, GLfixed r, GLfixed q"),
    ("void", "Normal3x", "GLfixed nx, GLfixed ny, GLfixed nz"),
    ("void", "Orthox", "GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f"),
    ("void", "PointParameterx", "GLenum pname, GLfixed param"),
    ("void", "PointParameterxv", "GLenum pname, const GLfixed *params"),
    ("void", "PointSizex", "GLfixed size"),
    ("void", "PolygonOffsetx", "GLfixed factor, GLfixed units"),
    ("void", "Rotatex", "GLfixed angle, GLfixed x, GLfixed y, GLfixed z"),
    ("void", "SampleCoveragex", "GLclampx value, GLboolean invert"),
    ("void", "Scalex", "GLfixed x, GLfixed y, GLfixed z"),
    ("void", "TexEnvx", "GLenum target, GLenum pname, GLfixed param"),
    ("void", "TexEnvxv", "GLenum target, GLenum pname, const GLfixed *params"),
    ("void", "TexParameterx", "GLenum target, GLenum pname, GLfixed param"),
    ("void", "TexParameterxv", "GLenum target, GLenum pname, const GLfixed *params"),
    ("void", "Translatex", "GLfixed x, GLfixed y, GLfixed z"),
    ("void", "ClearDepthf", "GLclampf depth"),
    ("void", "DepthRangef", "GLclampf n, GLclampf f"),
    ("void", "Frustumf", "GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f"),
    ("void", "Orthof", "GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f"),
    ("void", "ClipPlanef", "GLenum plane, const GLfloat *equation"),
    ("void", "GetClipPlanef", "GLenum plane, GLfloat *equation"),
    ("void", "PointSizePointerOES", "GLenum type, GLsizei stride, const void *pointer"),
    ("GLbitfield", "QueryMatrixxOES", "GLfixed *mantissa, GLint *exponent"),
    ("void", "DrawTexsOES", "GLshort x, GLshort y, GLshort z, GLshort width, GLshort height"),
    ("void", "DrawTexsvOES", "const GLshort *coords"),
    ("void", "DrawTexiOES", "GLint x, GLint y, GLint z, GLint width, GLint height"),
    ("void", "DrawTexivOES", "const GLint *coords"),
    ("void", "DrawTexxOES", "GLfixed x, GLfixed y, GLfixed z, GLfixed width, GLfixed height"),
    ("void", "DrawTexxvOES", "const GLfixed *coords"),
    ("void", "DrawTexfOES", "GLfloat x, GLfloat y, GLfloat z, GLfloat width, GLfloat height"),
    ("void", "DrawTexfvOES", "const GLfloat *coords"),
]
EXTENSIONS += ES1

# OpenGL ES 2.0 (shader.c): the functions that OpenGL 2.1 does not have.
ES2 = [
    ("void", "GetShaderPrecisionFormat", "GLenum shadertype, GLenum precisiontype, GLint *range, GLint *precision"),
    ("void", "ReleaseShaderCompiler", ""),
    ("void", "ShaderBinary", "GLsizei count, const GLuint *shaders, GLenum binaryformat, const void *binary, GLsizei length"),
]
EXTENSIONS += ES2

# OpenGL SC 2.0 (shader.c, texture.c, pixels.c): program binaries,
# immutable textures and the robust functions.
SC2 = [
    ("void", "GetProgramBinary", "GLuint program, GLsizei bufSize, GLsizei *length, GLenum *binaryFormat, void *binary"),
    ("void", "ProgramBinary", "GLuint program, GLenum binaryFormat, const void *binary, GLsizei length"),
    ("void", "TexStorage2D", "GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height"),
    ("GLenum", "GetGraphicsResetStatus", ""),
    ("void", "ReadnPixels", "GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLsizei bufSize, void *data"),
    ("void", "GetnUniformfv", "GLuint program, GLint location, GLsizei bufSize, GLfloat *params"),
    ("void", "GetnUniformiv", "GLuint program, GLint location, GLsizei bufSize, GLint *params"),
]
EXTENSIONS += SC2

# Other names of the functions: the names of the ARB and EXT extensions
# that became part of OpenGL. Each is exported and given by
# wglGetProcAddress, and calls the entry of the core name.
ALIASES = dict(
    [("DrawRangeElementsEXT", "DrawRangeElements"), ("TexImage3DEXT", "TexImage3D"),
     ("FramebufferTextureLayerEXT", "FramebufferTextureLayer"),
     ("BindBufferRangeEXT", "BindBufferRange"), ("BindBufferBaseEXT", "BindBufferBase"),
     ("BeginTransformFeedbackEXT", "BeginTransformFeedback"), ("EndTransformFeedbackEXT", "EndTransformFeedback"),
     ("TransformFeedbackVaryingsEXT", "TransformFeedbackVaryings"),
     ("GetTransformFeedbackVaryingEXT", "GetTransformFeedbackVarying"),
     ("BindFragDataLocationEXT", "BindFragDataLocation"), ("GetFragDataLocationEXT", "GetFragDataLocation"),
     ("GetUniformuivEXT", "GetUniformuiv")]
    + [("Uniform%suiEXT" % n, "Uniform%sui" % n) for n in "1234"]
    + [(n + "EXT", n) for _, n, _ in vertexattrib_i()]
    + [("ClampColorARB", "ClampColor"), ("BlitFramebufferEXT", "BlitFramebuffer"),
       ("RenderbufferStorageMultisampleEXT", "RenderbufferStorageMultisample"), ("VertexAttribIPointerEXT", "VertexAttribIPointer"), ("GetVertexAttribIivEXT", "GetVertexAttribIiv"),
       ("GetVertexAttribIuivEXT", "GetVertexAttribIuiv")]
    + [("Uniform%suivEXT" % n, "Uniform%suiv" % n) for n in "1234"]
    + [
     ("TexSubImage3DEXT", "TexSubImage3D"), ("CopyTexSubImage3DEXT", "CopyTexSubImage3D"),("ActiveTextureARB", "ActiveTexture"), ("ClientActiveTextureARB", "ClientActiveTexture")]
    + [(name + "ARB", name) for _, name, _ in multitexcoord()]
    + [(n + "ARB", n) for n in ("LoadTransposeMatrixf", "LoadTransposeMatrixd",
                                "MultTransposeMatrixf", "MultTransposeMatrixd", "SampleCoverage",
                                "CompressedTexImage1D", "CompressedTexImage2D", "CompressedTexImage3D",
                                "CompressedTexSubImage1D", "CompressedTexSubImage2D",
                                "CompressedTexSubImage3D", "GetCompressedTexImage",
                                "PointParameterf", "PointParameterfv")]
    + [(n + "EXT", n) for n in ("BlendFuncSeparate", "BlendColor", "BlendEquation", "FogCoordf",
                                "FogCoordfv", "FogCoordd", "FogCoorddv", "FogCoordPointer",
                                "MultiDrawArrays", "MultiDrawElements", "PointParameterf",
                                "PointParameterfv", "SecondaryColorPointer")]
    # GL_NV_point_sprite
    + [("PointParameteriNV", "PointParameteri"), ("PointParameterivNV", "PointParameteriv")]
    + [(name + "EXT", name) for _, name, _ in secondarycolor()]
    + [(name + "ARB", name) for _, name, _ in windowpos()]
    + [(n + "ARB", n) for n in ("BindBuffer", "DeleteBuffers", "GenBuffers", "IsBuffer", "BufferData",
                                "BufferSubData", "GetBufferSubData", "MapBuffer", "UnmapBuffer",
                                "GetBufferParameteriv", "GetBufferPointerv", "GenQueries",
                                "DeleteQueries", "IsQuery", "BeginQuery", "EndQuery", "GetQueryiv",
                                "GetQueryObjectiv", "GetQueryObjectuiv")]
    # GL_EXT_texture_object, GL_EXT_copy_texture and GL_EXT_subtexture:
    # the names of OpenGL 1.1 functions before OpenGL 1.1.
    + [(n + "EXT", n) for n in ("GenTextures", "DeleteTextures", "BindTexture", "IsTexture",
                                "AreTexturesResident", "PrioritizeTextures", "CopyTexImage1D",
                                "CopyTexImage2D", "CopyTexSubImage1D", "CopyTexSubImage2D",
                                "TexSubImage1D", "TexSubImage2D")]
    # The imaging subset: the core names of the palette functions, and
    # the names of GL_SGI_color_table, GL_EXT_convolution and
    # GL_EXT_histogram.
    + [("ColorTable", "ColorTableEXT"), ("ColorSubTable", "ColorSubTableEXT"),
       ("GetColorTable", "GetColorTableEXT"), ("GetColorTableParameteriv", "GetColorTableParameterivEXT"),
       ("GetColorTableParameterfv", "GetColorTableParameterfvEXT"),
       ("ColorTableSGI", "ColorTableEXT"), ("GetColorTableSGI", "GetColorTableEXT"),
       ("GetColorTableParameterivSGI", "GetColorTableParameterivEXT"),
       ("GetColorTableParameterfvSGI", "GetColorTableParameterfvEXT"),
       ("ColorTableParameterfvSGI", "ColorTableParameterfv"),
       ("ColorTableParameterivSGI", "ColorTableParameteriv"), ("CopyColorTableSGI", "CopyColorTable")]
    + [(n + "EXT", n) for n in ("ConvolutionFilter1D", "ConvolutionFilter2D", "ConvolutionParameterf",
                                "ConvolutionParameterfv", "ConvolutionParameteri", "ConvolutionParameteriv",
                                "CopyConvolutionFilter1D", "CopyConvolutionFilter2D", "GetConvolutionFilter",
                                "GetConvolutionParameterfv", "GetConvolutionParameteriv", "GetSeparableFilter",
                                "SeparableFilter2D", "GetHistogram", "GetHistogramParameterfv",
                                "GetHistogramParameteriv", "GetMinmax", "GetMinmaxParameterfv",
                                "GetMinmaxParameteriv", "Histogram", "Minmax", "ResetHistogram",
                                "ResetMinmax", "CopyColorSubTable")]
    + [("StencilOpSeparateATI", "StencilOpSeparate")]
    # GL_NV_vertex_program: the functions that GL_ARB_vertex_program has.
    + [("BindProgramNV", "BindProgramARB"),
       ("DeleteProgramsNV", "DeleteProgramsARB"),
       ("GenProgramsNV", "GenProgramsARB"),
       ("GetVertexAttribdvNV", "GetVertexAttribdvARB"),
       ("GetVertexAttribfvNV", "GetVertexAttribfvARB"),
       ("GetVertexAttribivNV", "GetVertexAttribivARB"),
       ("GetVertexAttribPointervNV", "GetVertexAttribPointervARB"),
       ("IsProgramNV", "IsProgramARB"),
       ("VertexAttrib1dNV", "VertexAttrib1dARB"),
       ("VertexAttrib1dvNV", "VertexAttrib1dvARB"),
       ("VertexAttrib1fNV", "VertexAttrib1fARB"),
       ("VertexAttrib1fvNV", "VertexAttrib1fvARB"),
       ("VertexAttrib1sNV", "VertexAttrib1sARB"),
       ("VertexAttrib1svNV", "VertexAttrib1svARB"),
       ("VertexAttrib2dNV", "VertexAttrib2dARB"),
       ("VertexAttrib2dvNV", "VertexAttrib2dvARB"),
       ("VertexAttrib2fNV", "VertexAttrib2fARB"),
       ("VertexAttrib2fvNV", "VertexAttrib2fvARB"),
       ("VertexAttrib2sNV", "VertexAttrib2sARB"),
       ("VertexAttrib2svNV", "VertexAttrib2svARB"),
       ("VertexAttrib3dNV", "VertexAttrib3dARB"),
       ("VertexAttrib3dvNV", "VertexAttrib3dvARB"),
       ("VertexAttrib3fNV", "VertexAttrib3fARB"),
       ("VertexAttrib3fvNV", "VertexAttrib3fvARB"),
       ("VertexAttrib3sNV", "VertexAttrib3sARB"),
       ("VertexAttrib3svNV", "VertexAttrib3svARB"),
       ("VertexAttrib4dNV", "VertexAttrib4dARB"),
       ("VertexAttrib4dvNV", "VertexAttrib4dvARB"),
       ("VertexAttrib4fNV", "VertexAttrib4fARB"),
       ("VertexAttrib4fvNV", "VertexAttrib4fvARB"),
       ("VertexAttrib4sNV", "VertexAttrib4sARB"),
       ("VertexAttrib4svNV", "VertexAttrib4svARB"),
       ("VertexAttrib4ubNV", "VertexAttrib4NubARB"),
       ("VertexAttrib4ubvNV", "VertexAttrib4NubvARB")]
    # OpenGL 2.0: GL_EXT_blend_equation_separate, GL_ARB_draw_buffers,
    # GL_ATI_draw_buffers, and the core names of the generic vertex
    # attributes of GL_ARB_vertex_program.
    + [("BlendEquationSeparateEXT", "BlendEquationSeparate"), ("DrawBuffersARB", "DrawBuffers"),
       ("DrawBuffersATI", "DrawBuffers")]
    + [(name[:-3], name) for _, name, _ in vertexattrib()]
    + [(n, n + "ARB") for n in ("VertexAttribPointer", "EnableVertexAttribArray",
                                "DisableVertexAttribArray", "GetVertexAttribdv", "GetVertexAttribfv",
                                "GetVertexAttribiv", "GetVertexAttribPointerv")]
    # GL_ARB_shader_objects, GL_ARB_vertex_shader and
    # GL_ARB_fragment_shader: the functions that OpenGL 2.0 has.
    + [("CreateShaderObjectARB", "CreateShader"), ("CreateProgramObjectARB", "CreateProgram"),
       ("AttachObjectARB", "AttachShader"), ("DetachObjectARB", "DetachShader"),
       ("UseProgramObjectARB", "UseProgram")]
    + [(n + "ARB", n) for n in ("ShaderSource", "CompileShader", "LinkProgram", "ValidateProgram",
                                "GetShaderSource", "GetUniformLocation", "GetActiveUniform",
                                "GetUniformfv", "GetUniformiv", "BindAttribLocation", "GetActiveAttrib",
                                "GetAttribLocation")]
    + [(n + "ARB", n) for _, n, _ in GLSL if n.startswith("Uniform")]
    # OpenGL 3.0: GL_NV_conditional_render and GL_EXT_draw_buffers2.
    + [("BeginConditionalRenderNV", "BeginConditionalRender"),
       ("EndConditionalRenderNV", "EndConditionalRender"),
       ("ColorMaskIndexedEXT", "ColorMaski"), ("GetBooleanIndexedvEXT", "GetBooleani_v"),
       ("GetIntegerIndexedvEXT", "GetIntegeri_v"), ("EnableIndexedEXT", "Enablei"),
       ("DisableIndexedEXT", "Disablei"), ("IsEnabledIndexedEXT", "IsEnabledi")]
    # GL_OES_fixed_point and GL_OES_single_precision: the OES names of the
    # OpenGL ES 1.1 functions, for OpenGL.
    + [(n + "OES", n) for _, n, _ in ES1 if not n.endswith("OES")]
    # The OES names of OpenGL ES 1.1 for functions of OpenGL and its
    # extensions.
    + [(n[:-3] + "OES", n) for _, n, _ in FBO if n not in ("FramebufferTexture1DEXT", "FramebufferTexture3DEXT")]
    + [("MapBufferOES", "MapBuffer"), ("UnmapBufferOES", "UnmapBuffer"),
       ("GetBufferPointervOES", "GetBufferPointerv"), ("BlendEquationOES", "BlendEquation"),
       ("BlendFuncSeparateOES", "BlendFuncSeparate"), ("BlendEquationSeparateOES", "BlendEquationSeparate")]
    # OpenGL ES 2.0 and OpenGL 3.0 (GL_ARB_framebuffer_object): the
    # names of the framebuffer functions with no suffix.
    + [(n[:-3], n) for _, n, _ in FBO]
    # GL_OES_vertex_array_object of OpenGL ES 2.0.
    + [(n + "OES", n) for n in ("BindVertexArray", "DeleteVertexArrays", "GenVertexArrays", "IsVertexArray")]
    # GL_OES_get_program_binary, GL_EXT_texture_storage and the KHR and
    # EXT names of the robust functions.
    + [("GetProgramBinaryOES", "GetProgramBinary"), ("ProgramBinaryOES", "ProgramBinary"),
       ("TexStorage2DEXT", "TexStorage2D")]
    + [(n + s, n) for n in ("GetGraphicsResetStatus", "ReadnPixels", "GetnUniformfv", "GetnUniformiv")
       for s in ("KHR", "EXT")]
    # The names of the 3Dfx MiniGL for GL_SGIS_multitexture.
    + [("MTexCoord2fSGIS", "MultiTexCoord2fSGIS"), ("MTexCoord2fvSGIS", "MultiTexCoord2fvSGIS")])

# Functions that the specification does not put in display lists: they
# run at once, also while a list is compiled.
IMMEDIATE = set("""
IsList DeleteLists GenLists NewList EndList FeedbackBuffer SelectBuffer
RenderMode ReadPixels PixelStoref PixelStorei GenTextures DeleteTextures
AreTexturesResident IsTexture IsEnabled Finish Flush GetError GetString
EdgeFlagPointer ColorPointer IndexPointer NormalPointer TexCoordPointer
VertexPointer EnableClientState DisableClientState InterleavedArrays
PushClientAttrib PopClientAttrib AddSwapHintRectWIN ClientActiveTexture
GetColorTableEXT GetColorTableParameterivEXT GetColorTableParameterfvEXT
ColorPointerEXT EdgeFlagPointerEXT GetPointervEXT IndexPointerEXT
NormalPointerEXT TexCoordPointerEXT VertexPointerEXT GetCompressedTexImage
CompressedTexImage1D CompressedTexImage3D CompressedTexSubImage1D CompressedTexSubImage3D
FogCoordPointer SecondaryColorPointer BindBuffer DeleteBuffers GenBuffers BufferData
BufferSubData MapBuffer UnmapBuffer GenQueries DeleteQueries LockArraysEXT UnlockArraysEXT
GenProgramsARB DeleteProgramsARB VertexAttribPointerARB EnableVertexAttribArrayARB
DisableVertexAttribArrayARB AreProgramsResidentNV VertexAttribPointerNV
GenFragmentShadersATI DeleteFragmentShaderATI BeginFragmentShaderATI EndFragmentShaderATI
PassTexCoordATI SampleMapATI ColorFragmentOp1ATI ColorFragmentOp2ATI ColorFragmentOp3ATI
AlphaFragmentOp1ATI AlphaFragmentOp2ATI AlphaFragmentOp3ATI
MapBufferRange FlushMappedBufferRange BindVertexArray DeleteVertexArrays GenVertexArrays
FramebufferTextureLayer BindBufferRange BindBufferBase TransformFeedbackVaryings
BindFragDataLocation VertexAttribIPointer RenderbufferStorageMultisample
PointSizePointerOES DrawTexsOES DrawTexiOES DrawTexxOES DrawTexfOES DrawTexsvOES DrawTexivOES
DrawTexxvOES DrawTexfvOES QueryMatrixxOES ReleaseShaderCompiler ShaderBinary ProgramBinary TexStorage2D ReadnPixels
""".split()) | set(n for _, n, _ in FBO) | set(
    n for _, n, _ in GLSL if not n.startswith("Uniform") and n != "UseProgram")

# Functions that call the canonical functions through the current table.
# They are hand-written and the same in both tables.
THROUGH = set("""
DrawArrays DrawElements DrawRangeElements ArrayElement ArrayElementEXT DrawArraysEXT
Map1d Map2d PixelMapuiv PixelMapusv MultiDrawArrays MultiDrawElements
PolygonOffsetEXT SelectTextureSGIS SelectTextureCoordSetSGIS SelectTextureTransformSGIS
MultiTexCoord2fSGIS MultiTexCoord2fvSGIS ColorTableParameteriv ConvolutionParameterf
ConvolutionParameteri ConvolutionParameteriv StencilFuncSeparateATI
VertexAttribs1svNV VertexAttribs1fvNV VertexAttribs1dvNV VertexAttribs2svNV VertexAttribs2fvNV
VertexAttribs2dvNV VertexAttribs3svNV VertexAttribs3fvNV VertexAttribs3dvNV VertexAttribs4svNV
VertexAttribs4fvNV VertexAttribs4dvNV VertexAttribs4ubvNV ProgramParameters4dvNV
""".split()) | set(n for _, n, _ in ES1 if not n.startswith("DrawTex"))

# Canonical functions whose save function is hand-written (save_NAME in
# list.c), because their pointers need the pixel store or a count that
# the arguments do not tell simply.
HAND_SAVE = set("""
TexImage1D TexImage2D TexImage3D TexSubImage1D TexSubImage2D TexSubImage3D DrawPixels Bitmap
CompressedTexImage2D CompressedTexSubImage2D
PolygonStipple CallLists Map1f Map2f PixelMapfv ColorTableEXT
ColorSubTableEXT ConvolutionFilter1D ConvolutionFilter2D SeparableFilter2D
ProgramStringARB
""".split())

# The number of elements of each pointer parameter of a canonical
# function that has a generated save function: (function, parameter) ->
# a C expression.
POINTER_COUNTS = {
    ("Lightfv", "params"): "sgl_pname_count(pname)",
    ("Materialfv", "params"): "sgl_pname_count(pname)",
    ("LightModelfv", "params"): "sgl_pname_count(pname)",
    ("TexParameterfv", "params"): "sgl_pname_count(pname)",
    ("TexEnvfv", "params"): "sgl_pname_count(pname)",
    ("TexGenfv", "params"): "sgl_pname_count(pname)",
    ("Fogfv", "params"): "sgl_pname_count(pname)",
    ("PointParameterfv", "params"): "sgl_pname_count(pname)",
    ("LoadMatrixf", "m"): "16",
    ("DrawBuffers", "bufs"): "n > 0 ? n : 0",
    ("MultMatrixf", "m"): "16",
    ("LoadTransposeMatrixf", "m"): "16",
    ("MultTransposeMatrixf", "m"): "16",
    ("ClipPlane", "equation"): "4",
    ("ColorTableParameterfv", "params"): "4",
    ("ConvolutionParameterfv", "params"): "sgl_convolution_pname_count(pname)",
    ("PrioritizeTextures", "textures"): "n",
    ("PrioritizeTextures", "priorities"): "n",
    ("CombinerParameterfvNV", "params"): "sgl_combiner_pname_count(pname)",
    ("CombinerStageParameterfvNV", "params"): "4",
    ("ExecuteProgramNV", "params"): "4",
    ("RequestResidentProgramsNV", "programs"): "n > 0 ? n : 0",
    ("LoadProgramNV", "program"): "len > 0 ? len : 0",
    ("ProgramParameters4fvNV", "v"): "count > 0 ? 4 * count : 0",
    ("SetFragmentShaderConstantATI", "value"): "4",
    ("ClearBufferiv", "value"): "buffer == GL_COLOR ? 4 : 1",
    ("ClearBufferuiv", "value"): "4",
    ("TexParameterIiv", "params"): "sgl_pname_count(pname)",
    ("TexParameterIuiv", "params"): "sgl_pname_count(pname)",
    ("ClearBufferfv", "value"): "buffer == GL_COLOR ? 4 : 1",
}
# glUniform*v and glUniformMatrix*fv: count elements of n values.
for _n in "1234":
    for _t in ("f", "i", "ui"):
        POINTER_COUNTS[("Uniform%s%sv" % (_n, _t), "value")] = "count > 0 ? %s * count : 0" % _n
for _n in "234":
    POINTER_COUNTS[("UniformMatrix%sfv" % _n, "value")] = "count > 0 ? %d * count : 0" % (int(_n) ** 2)
for _c in "234":
    for _r in "234":
        if _c != _r:
            POINTER_COUNTS[("UniformMatrix%sx%sfv" % (_c, _r), "value")] = "count > 0 ? %d * count : 0" % (int(_c) * int(_r))

# The integer types of the families, with the value that maps to 1.0
# when a color or a normal is normalized.
INT_MAX = {"b": "127.0f", "s": "32767.0f", "i": "2147483647.0f",
           "ub": "255.0f", "us": "65535.0f", "ui": "4294967295.0f"}


def parse_header():
    """Read the OpenGL 1.0 and 1.1 functions from gl.h.

    Gives a list of (return type, name without "gl", parameters)."""
    text = open(GL_H).read()
    start = text.index("#ifndef GL_VERSION_1_0")
    end = text.index("#endif /* GL_VERSION_1_1 */")
    funcs = []
    for m in re.finditer(r"^GLAPI (.+?) APIENTRY gl(\w+)\((.*)\);$",
                         text[start:end], re.M):
        ret, name, params = m.group(1).strip(), m.group(2), m.group(3).strip()
        funcs.append((ret, name, "" if params == "void" else params))
    return funcs + EXTENSIONS


def split_params(params):
    """Split a parameter list into (type, name, is_pointer) tuples."""
    out = []
    if not params:
        return out
    for p in params.split(","):
        p = p.strip()
        m = re.match(r"(.*?)(\w+)$", p)
        typ, name = m.group(1).strip(), m.group(2)
        out.append((typ, name, "*" in typ))
    return out


def call_args(params):
    """Give the names of the parameters, joined for a call."""
    return ", ".join(n for _, n, _ in split_params(params))


def decl_params(params):
    """Give a parameter list for a declaration (void when empty)."""
    return params if params else "void"


def scalar(typ, value, normalize):
    """Give a C expression that converts value of family type typ to
    GLfloat, normalized to [-1, 1] or [0, 1] when normalize is true."""
    if typ in ("f",):
        return value
    if typ == "d":
        return "(GLfloat)%s" % value
    if normalize:
        return "(GLfloat)%s / %s" % (value, INT_MAX[typ])
    return "(GLfloat)%s" % value


def converter(name, params):
    """Give the body of the converter function for name, or None when
    name is not a member of a family."""
    ps = split_params(params)
    m = re.match(r"^(Vertex|RasterPos)([234])(s|i|f|d)(v?)$", name)
    if m:
        n, t, v = int(m.group(2)), m.group(3), m.group(4)
        target = m.group(1) + "4f"
        if name == target:
            return None
        if v:
            vals = ["%s" % scalar(t, "v[%d]" % i, False) for i in range(n)]
        else:
            vals = [scalar(t, ps[i][1], False) for i in range(n)]
        vals += ["0.0f", "0.0f", "0.0f", "1.0f"][n:]
        return "SGL_DISPATCH->%s(%s);" % (target, ", ".join(vals))
    m = re.match(r"^TexCoord([1234])(s|i|f|d)(v?)$", name)
    if m:
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        if name == "TexCoord4f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, False) for i in range(n)]
        else:
            vals = [scalar(t, ps[i][1], False) for i in range(n)]
        vals += ["0.0f", "0.0f", "0.0f", "1.0f"][n:]
        return "SGL_DISPATCH->TexCoord4f(%s);" % ", ".join(vals)
    m = re.match(r"^MultiTexCoord([1234])(s|i|f|d)(v?)$", name)
    if m:
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        if name == "MultiTexCoord4f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, False) for i in range(n)]
        else:
            vals = [scalar(t, ps[i + 1][1], False) for i in range(n)]
        vals += ["0.0f", "0.0f", "0.0f", "1.0f"][n:]
        return "SGL_DISPATCH->MultiTexCoord4f(target, %s);" % ", ".join(vals)
    m = re.match(r"^Color([34])(b|s|i|f|d|ub|us|ui)(v?)$", name)
    if m:
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        if name == "Color4f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, True) for i in range(n)]
        else:
            vals = [scalar(t, ps[i][1], True) for i in range(n)]
        if n == 3:
            vals.append("1.0f")
        return "SGL_DISPATCH->Color4f(%s);" % ", ".join(vals)
    m = re.match(r"^SecondaryColor3(b|s|i|f|d|ub|us|ui)(v?)$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "SecondaryColor3f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, True) for i in range(3)]
        else:
            vals = [scalar(t, ps[i][1], True) for i in range(3)]
        return "SGL_DISPATCH->SecondaryColor3f(%s);" % ", ".join(vals)
    m = re.match(r"^WindowPos([23])(s|i|f|d)(v?)$", name)
    if m:
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        if name == "WindowPos3f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, False) for i in range(n)]
        else:
            vals = [scalar(t, ps[i][1], False) for i in range(n)]
        vals += ["0.0f"][: 3 - n]
        return "SGL_DISPATCH->WindowPos3f(%s);" % ", ".join(vals)
    m = re.match(r"^FogCoord(f|d)(v?)$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "FogCoordf":
            return None
        return "SGL_DISPATCH->FogCoordf(%s);" % scalar(t, "coord[0]" if v else "coord", False)
    m = re.match(r"^Normal3(b|s|i|f|d)(v?)$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "Normal3f":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, True) for i in range(3)]
        else:
            vals = [scalar(t, ps[i][1], True) for i in range(3)]
        return "SGL_DISPATCH->Normal3f(%s);" % ", ".join(vals)
    m = re.match(r"^Rect(s|i|f|d)(v?)$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "Rectf":
            return None
        if v:
            vals = [scalar(t, "v1[0]", False), scalar(t, "v1[1]", False),
                    scalar(t, "v2[0]", False), scalar(t, "v2[1]", False)]
        else:
            vals = [scalar(t, ps[i][1], False) for i in range(4)]
        return "SGL_DISPATCH->Rectf(%s);" % ", ".join(vals)
    m = re.match(r"^EvalCoord([12])(f|d)(v?)$", name)
    if m:
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        target = "EvalCoord%df" % n
        if name == target:
            return None
        if v:
            vals = [scalar(t, "u[%d]" % i, False) for i in range(n)]
        else:
            vals = [scalar(t, ps[i][1], False) for i in range(n)]
        return "SGL_DISPATCH->%s(%s);" % (target, ", ".join(vals))
    m = re.match(r"^Index(s|i|f|d|ub)(v?)$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "Indexf":
            return None
        val = scalar(t, "c[0]" if v else "c", False)
        return "SGL_DISPATCH->Indexf(%s);" % val
    m = re.match(r"^VertexAttrib([1234])(N?)(b|s|i|f|d|ub|us|ui)(v?)ARB$", name)
    if m:
        n, norm, t, v = int(m.group(1)), bool(m.group(2)), m.group(3), m.group(4)
        if name == "VertexAttrib4fARB":
            return None
        if v:
            vals = [scalar(t, "v[%d]" % i, norm) for i in range(n)]
        else:
            vals = [scalar(t, ps[i + 1][1], norm) for i in range(n)]
        vals += ["0.0f", "0.0f", "0.0f", "1.0f"][n:]
        return "SGL_DISPATCH->VertexAttrib4fARB(index, %s);" % ", ".join(vals)
    m = re.match(r"^VertexAttribI([1234])(i|ui|b|s|ub|us)(v?)$", name)
    if m:
        # OpenGL 3.0: the signed types go to VertexAttribI4i, the
        # unsigned types to VertexAttribI4ui; the missing values are
        # (0, 0, 1).
        n, t, v = int(m.group(1)), m.group(2), m.group(3)
        target = "VertexAttribI4ui" if t in ("ui", "ub", "us") else "VertexAttribI4i"
        if name == target:
            return None
        cast = "(GLuint)" if target.endswith("ui") else "(GLint)"
        vals = [cast + ("v[%d]" % i if v else ps[i + 1][1]) for i in range(n)]
        vals += ["0", "0", "0", "1"][n:]
        return "SGL_DISPATCH->%s(index, %s);" % (target, ", ".join(vals))
    m = re.match(r"^Program(Env|Local)Parameter4(d|f)(v?)ARB$", name)
    if m:
        kind, t, v = m.group(1), m.group(2), m.group(3)
        target = "Program%sParameter4fARB" % kind
        if name == target:
            return None
        if v:
            vals = ["(GLfloat)params[%d]" % i for i in range(4)]
        else:
            vals = ["(GLfloat)%s" % c for c in "xyzw"]
        return "SGL_DISPATCH->%s(target, index, %s);" % (target, ", ".join(vals))
    m = re.match(r"^ProgramParameter4(d|f)(v?)NV$", name)
    if m:
        t, v = m.group(1), m.group(2)
        if name == "ProgramParameter4fNV":
            return None
        if v:
            vals = ["(GLfloat)v[%d]" % i for i in range(4)]
        else:
            vals = ["(GLfloat)%s" % c for c in "xyzw"]
        return "SGL_DISPATCH->ProgramParameter4fNV(target, index, %s);" % ", ".join(vals)
    if name == "CombinerParameterfNV":
        return "GLfloat p[4];\n  p[0] = param;\n  p[1] = p[2] = p[3] = 0.0f;\n  SGL_DISPATCH->CombinerParameterfvNV(pname, p);"
    if name == "CombinerParameteriNV":
        return "GLfloat p[4];\n  p[0] = (GLfloat)param;\n  p[1] = p[2] = p[3] = 0.0f;\n  SGL_DISPATCH->CombinerParameterfvNV(pname, p);"
    if name == "CombinerParameterivNV":
        return ("GLfloat p[4];\n  int i, n = sgl_combiner_pname_count(pname);\n"
                "  for (i = 0; i < 4; i++)\n"
                "    p[i] = i >= n ? 0.0f : n == 4 ? (GLfloat)params[i] / 2147483647.0f : (GLfloat)params[i];\n"
                "  SGL_DISPATCH->CombinerParameterfvNV(pname, p);")
    if name == "EdgeFlagv":
        return "SGL_DISPATCH->EdgeFlag(flag[0]);"
    # The parameter families: a scalar or a vector of float, int or
    # double, to the float vector form.
    m = re.match(r"^(Light|Material|LightModel|TexParameter|TexEnv|TexGen|Fog|PointParameter)(d|f|i)(v?)$", name)
    if m:
        base, t, v = m.group(1), m.group(2), m.group(3)
        target = base + "fv"
        if name == target:
            return None
        lead = [n for _, n, _ in ps[:-1]]
        last = ps[-1][1]
        if not v:
            body = "GLfloat p[4];\n  p[0] = (GLfloat)%s;\n  p[1] = p[2] = p[3] = 0.0f;\n" % last
        else:
            norm = "sgl_pname_is_color(pname)" if t == "i" else "0"
            if t == "i":
                conv = "(norm ? (GLfloat)%s[i] / 2147483647.0f : (GLfloat)%s[i])" % (last, last)
            else:
                conv = "(GLfloat)%s[i]" % last
            body = ("GLfloat p[16];\n  int i, n = sgl_pname_count(pname);\n"
                    "  int norm = %s;\n  (void)norm;\n"
                    "  for (i = 0; i < n && i < 16; i++) p[i] = %s;\n") % (norm, conv)
        return body + "  SGL_DISPATCH->%s(%s);" % (target, ", ".join(lead + ["p"]))
    simple = {
        "PixelTransferi": "SGL_DISPATCH->PixelTransferf(pname, (GLfloat)param);",
        "PixelStoref": None,
        "LoadMatrixd": "GLfloat f[16];\n  int i;\n  for (i = 0; i < 16; i++) f[i] = (GLfloat)m[i];\n  SGL_DISPATCH->LoadMatrixf(f);",
        "MultMatrixd": "GLfloat f[16];\n  int i;\n  for (i = 0; i < 16; i++) f[i] = (GLfloat)m[i];\n  SGL_DISPATCH->MultMatrixf(f);",
        "LoadTransposeMatrixd": "GLfloat f[16];\n  int i;\n  for (i = 0; i < 16; i++) f[i] = (GLfloat)m[i];\n  SGL_DISPATCH->LoadTransposeMatrixf(f);",
        "MultTransposeMatrixd": "GLfloat f[16];\n  int i;\n  for (i = 0; i < 16; i++) f[i] = (GLfloat)m[i];\n  SGL_DISPATCH->MultTransposeMatrixf(f);",
        "Rotated": "SGL_DISPATCH->Rotatef((GLfloat)angle, (GLfloat)x, (GLfloat)y, (GLfloat)z);",
        "Translated": "SGL_DISPATCH->Translatef((GLfloat)x, (GLfloat)y, (GLfloat)z);",
        "Scaled": "SGL_DISPATCH->Scalef((GLfloat)x, (GLfloat)y, (GLfloat)z);",
        "MapGrid1d": "SGL_DISPATCH->MapGrid1f(un, (GLfloat)u1, (GLfloat)u2);",
        "MapGrid2d": "SGL_DISPATCH->MapGrid2f(un, (GLfloat)u1, (GLfloat)u2, vn, (GLfloat)v1, (GLfloat)v2);",
    }
    if name in simple:
        return simple[name]
    return None


def kinds(funcs):
    """Sort each function into canonical, converter or shared.

    Gives a dict name -> (kind, converter body or None)."""
    out = {}
    for ret, name, params in funcs:
        body = converter(name, params)
        if body is not None:
            out[name] = ("conv", body)
        elif name in IMMEDIATE or name.startswith("Get") or name.startswith("Is") \
                or name in THROUGH or name == "AreTexturesResident":
            out[name] = ("shared", None)
        else:
            out[name] = ("canon", None)
    return out


CELL = {"GLfloat": "f", "GLclampf": "f", "GLdouble": "d", "GLclampd": "d",
        "GLenum": "u", "GLbitfield": "u", "GLuint": "u", "GLboolean": "u",
        "GLubyte": "u", "GLushort": "u", "GLint": "i", "GLsizei": "i",
        "GLshort": "i", "GLbyte": "i"}


def save_function(name, params):
    """Give the C code of the generated save function of a canonical
    function, and the C code of its case in the playback switch."""
    ps = split_params(params)
    lines = []
    lines.append("/* Records gl%s in the display list that is compiled. */" % name)
    lines.append("static void APIENTRY save_%s(%s) {" % (name, decl_params(params)))
    if ps:
        lines.append("  sgl_cell *a = sgl_list_add(SGL_OP_%s, %d);" % (name, len(ps)))
    else:
        lines.append("  (void)sgl_list_add(SGL_OP_%s, 0);" % name)
    play = []
    for i, (typ, pname, ptr) in enumerate(ps):
        if ptr:
            count = POINTER_COUNTS[(name, pname)]
            base = typ.replace("const", "").replace("*", "").strip()
            lines.append("  if (a) a[%d].p = sgl_list_copy(%s, (size_t)(%s) * sizeof(%s));"
                         % (i, pname, count, base))
            play.append("(%s)a[%d].p" % (typ, i))
        else:
            c = CELL[typ]
            lines.append("  if (a) a[%d].%s = %s;" % (i, c, pname))
            play.append("(%s)a[%d].%s" % (typ, i, c))
    lines.append("  if (sgl_list_executes()) sgl_%s(%s);" % (name, call_args(params)))
    lines.append("}")
    case = "    case SGL_OP_%s:\n      sgl_%s(%s);\n      break;" % (name, name, ", ".join(play))
    return "\n".join(lines), case


def main():
    """Write dispatch.h and dispatch.c."""
    funcs = parse_header()
    kind = kinds(funcs)
    canon = [f for f in funcs if kind[f[1]][0] == "canon"]
    gen_save = [f for f in canon if f[1] not in HAND_SAVE]

    h = []
    h.append("/* dispatch.h - the dispatch table of the software OpenGL.")
    h.append(" *")
    h.append(" * Generated by tools/gen-dispatch.py. Do not edit.")
    h.append(" *")
    h.append(" * Part of clang-retro softgl, a software implementation of OpenGL.")
    h.append(" * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception")
    h.append(" */")
    h.append("#ifndef SGL_DISPATCH_H")
    h.append("#define SGL_DISPATCH_H")
    h.append("")
    h.append("/* One entry for each OpenGL function. */")
    h.append("struct sgl_dispatch {")
    for ret, name, params in funcs:
        h.append("  %s(APIENTRY *%s)(%s);" % (ret + " " if not ret.endswith("*") else ret, name, decl_params(params)))
    h.append("};")
    h.append("")
    h.append("/* The operation codes of the commands in a display list. */")
    h.append("enum sgl_op {")
    h.append("  SGL_OP_NONE,")
    h.append("  SGL_OP_HAND, /* a hand-written command: a[0] is its play function */")
    for _, name, _ in gen_save:
        h.append("  SGL_OP_%s," % name)
    h.append("  SGL_OP_COUNT")
    h.append("};")
    h.append("")
    h.append("/* The table when no context is current, for execution, and for")
    h.append(" * compilation of a display list. */")
    h.append("extern const struct sgl_dispatch sgl_nop_table;")
    h.append("extern const struct sgl_dispatch sgl_exec_table;")
    h.append("extern const struct sgl_dispatch sgl_save_table;")
    h.append("")
    h.append("/* The implementations of the canonical and shared functions. */")
    for ret, name, params in funcs:
        if kind[name][0] in ("canon", "shared"):
            h.append("%s APIENTRY sgl_%s(%s);" % (ret, name, decl_params(params)))
    h.append("")
    h.append("/* The hand-written save functions (list.c). */")
    for ret, name, params in canon:
        if name in HAND_SAVE:
            h.append("void APIENTRY save_%s(%s);" % (name, decl_params(params)))
    h.append("")
    h.append("/* Plays the generated command with code op and arguments a back. */")
    h.append("void sgl_play_generated(int op, const sgl_cell *a);")
    h.append("")
    h.append("#endif")

    c = []
    c.append("/* dispatch.c - the exported OpenGL functions and the dispatch tables")
    c.append(" * of the software OpenGL.")
    c.append(" *")
    c.append(" * Generated by tools/gen-dispatch.py. Do not edit.")
    c.append(" *")
    c.append(" * Part of clang-retro softgl, a software implementation of OpenGL.")
    c.append(" * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception")
    c.append(" */")
    c.append('#include "sgl.h"')
    c.append("")
    c.append("/* The converters: each changes its arguments to the canonical form. */")
    for ret, name, params in funcs:
        k, body = kind[name]
        if k == "conv":
            c.append("/* Converts the arguments of gl%s for the canonical function. */" % name)
            c.append("static void APIENTRY cv_%s(%s) {" % (name, decl_params(params)))
            c.append("  " + body)
            c.append("}")
    c.append("")
    c.append("/* The functions of the table when no context is current: each does")
    c.append(" * nothing and gives zero. */")
    for ret, name, params in funcs:
        c.append("/* Does nothing: no context is current (gl%s). */" % name)
        args = ", ".join(n for _, n, _ in split_params(params))
        c.append("static %s APIENTRY nop_%s(%s) {" % (ret, name, decl_params(params)))
        for _, n, _ in split_params(params):
            c.append("  (void)%s;" % n)
        if ret != "void":
            c.append("  return (%s)0;" % ret)
        c.append("}")
    c.append("")
    for ret, name, params in gen_save:
        fn, _ = save_function(name, params)
        c.append(fn)
    c.append("")
    c.append("/* The table when no context is current. */")
    c.append("const struct sgl_dispatch sgl_nop_table = {")
    for _, name, _ in funcs:
        c.append("  nop_%s," % name)
    c.append("};")
    c.append("")
    c.append("/* The table for execution. */")
    c.append("const struct sgl_dispatch sgl_exec_table = {")
    for _, name, _ in funcs:
        c.append("  %s_%s," % ("cv" if kind[name][0] == "conv" else "sgl", name))
    c.append("};")
    c.append("")
    c.append("/* The table for the compilation of a display list. */")
    c.append("const struct sgl_dispatch sgl_save_table = {")
    for _, name, _ in funcs:
        k = kind[name][0]
        c.append("  %s_%s," % ({"conv": "cv", "shared": "sgl", "canon": "save"}[k], name))
    c.append("};")
    c.append("")
    c.append("/* Plays the generated command with code op and arguments a back. */")
    c.append("void sgl_play_generated(int op, const sgl_cell *a) {")
    c.append("  switch (op) {")
    for ret, name, params in gen_save:
        _, case = save_function(name, params)
        c.append(case)
    c.append("    default:")
    c.append("      (void)a;")
    c.append("      break;")
    c.append("  }")
    c.append("}")
    c.append("")
    c.append("/* The exported functions: each calls the entry of the current table. */")
    for ret, name, params in funcs:
        r = "return " if ret != "void" else ""
        # A window layer that copies the picture on glFlush and glFinish
        # (as GDI does for a single-buffered format) defines them itself.
        # The renderer draws at once, so these have nothing to wait for.
        layer = name in ("Flush", "Finish")
        if layer:
            c.append("#ifndef SGL_LAYER_FLUSH")
        if name in [e[1] for e in EXTENSIONS]:
            # gl.h does not declare the extension functions.
            c.append("%s APIENTRY gl%s(%s);" % (ret, name, decl_params(params)))
            c.append("/* gl%s: an extension, which wglGetProcAddress gives. */" % name)
        else:
            c.append("/* gl%s: calls the current table. */" % name)
        c.append("%s APIENTRY gl%s(%s) {" % (ret, name, decl_params(params)))
        c.append("  %sSGL_DISPATCH->%s(%s);" % (r, name, call_args(params)))
        c.append("}")
        if layer:
            c.append("#endif")
    byname = dict((f[1], f) for f in funcs)
    for alias in sorted(ALIASES):
        ret, name, params = byname[ALIASES[alias]]
        r = "return " if ret != "void" else ""
        c.append("%s APIENTRY gl%s(%s);" % (ret, alias, decl_params(params)))
        c.append("/* gl%s: the name of gl%s in an extension. */" % (alias, name))
        c.append("%s APIENTRY gl%s(%s) {" % (ret, alias, decl_params(params)))
        c.append("  %sSGL_DISPATCH->%s(%s);" % (r, name, call_args(params)))
        c.append("}")
    c.append("")
    c.append("/* The extension functions by name, for wglGetProcAddress. */")
    c.append("const struct sgl_proc sgl_extension_procs[] = {")
    for _, name, _ in EXTENSIONS:
        c.append('  {"gl%s", (void (*)(void))gl%s},' % (name, name))
    for alias in sorted(ALIASES):
        c.append('  {"gl%s", (void (*)(void))gl%s},' % (alias, alias))
    c.append("  {0, 0}")
    c.append("};")

    open(OUT_H, "w").write("\n".join(h) + "\n")
    open(OUT_C, "w").write("\n".join(c) + "\n")
    print("%d functions: %d canonical (%d generated saves), %d converters" % (
        len(funcs), len(canon), len(gen_save),
        len([1 for f in funcs if kind[f[1]][0] == "conv"])))


if __name__ == "__main__":
    sys.exit(main())
