// The GL the backend calls, as one function table: under emscripten its GLES3 functions, natively whatever the caller's get_proc
// finds. Every entry point below is in both WebGL2 and desktop GL 4.1 core, so gfx_gl.cpp has one path.
#pragma once

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#include <webgl/webgl2.h>  // glGetBufferSubData: in WebGL2 and desktop GL, not in GLES3
#define KEEL_GLAPI
#else
#include <cstddef>
#include <cstdint>
#ifdef _WIN32
#define KEEL_GLAPI __stdcall
#else
#define KEEL_GLAPI
#endif
using GLenum = unsigned;
using GLuint = unsigned;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLbitfield = unsigned;
using GLfloat = float;
using GLchar = char;
using GLubyte = unsigned char;
using GLintptr = std::intptr_t;
using GLsizeiptr = std::intptr_t;
using GLuint64 = std::uint64_t;
using GLsync = struct GLsyncObject*;
inline constexpr GLenum GL_NONE = 0, GL_FALSE = 0, GL_TRUE = 1, GL_NO_ERROR = 0, GL_TRIANGLES = 4, GL_TRIANGLE_STRIP = 5, GL_FRONT = 0x404, GL_BACK = 0x405, GL_CCW = 0x901, GL_CULL_FACE = 0xB44,
                         GL_DEPTH_TEST = 0xB71, GL_BLEND = 0xBE2, GL_SCISSOR_TEST = 0xC11, GL_UNPACK_ALIGNMENT = 0xCF5, GL_PACK_ALIGNMENT = 0xD05, GL_TEXTURE_2D = 0xDE1, GL_TEXTURE_2D_ARRAY = 0x8C1A,
                         GL_BYTE = 0x1400, GL_UNSIGNED_BYTE = 0x1401, GL_SHORT = 0x1402, GL_UNSIGNED_SHORT = 0x1403, GL_INT = 0x1404, GL_UNSIGNED_INT = 0x1405, GL_FLOAT = 0x1406,
                         GL_HALF_FLOAT = 0x140B, GL_COLOR = 0x1800, GL_DEPTH = 0x1801, GL_DEPTH_COMPONENT = 0x1902, GL_RED = 0x1903, GL_RGBA = 0x1908, GL_RGBA_INTEGER = 0x8D99, GL_R8 = 0x8229,
                         GL_RGBA8 = 0x8058, GL_RGBA16I = 0x8D88, GL_RGBA32UI = 0x8D70, GL_RGBA16F = 0x881A, GL_RGBA32F = 0x8814, GL_DEPTH_COMPONENT32F = 0x8CAC, GL_NEAREST = 0x2600, GL_LINEAR = 0x2601,
                         GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_TEXTURE_WRAP_R = 0x8072, GL_REPEAT = 0x2901,
                         GL_CLAMP_TO_EDGE = 0x812F, GL_TEXTURE_MAX_LEVEL = 0x813D, GL_TEXTURE0 = 0x84C0, GL_ARRAY_BUFFER = 0x8892, GL_ELEMENT_ARRAY_BUFFER = 0x8893, GL_UNIFORM_BUFFER = 0x8A11,
                         GL_STATIC_DRAW = 0x88E4, GL_STREAM_DRAW = 0x88E0, GL_DYNAMIC_DRAW = 0x88E8, GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT = 0x8A34, GL_FRAGMENT_SHADER = 0x8B30, GL_VERTEX_SHADER = 0x8B31,
                         GL_COMPILE_STATUS = 0x8B81, GL_LINK_STATUS = 0x8B82, GL_INFO_LOG_LENGTH = 0x8B84, GL_RENDERER = 0x1F01, GL_VERSION = 0x1F02, GL_FRAMEBUFFER = 0x8D40,
                         GL_READ_FRAMEBUFFER = 0x8CA8, GL_DRAW_FRAMEBUFFER = 0x8CA9, GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_DEPTH_ATTACHMENT = 0x8D00, GL_FRAMEBUFFER_COMPLETE = 0x8CD5,
                         GL_COLOR_BUFFER_BIT = 0x4000, GL_ZERO = 0, GL_ONE = 1, GL_SRC_ALPHA = 0x302, GL_ONE_MINUS_SRC_ALPHA = 0x303, GL_LESS = 0x201, GL_EQUAL = 0x202, GL_LEQUAL = 0x203,
                         GL_GREATER = 0x204, GL_GEQUAL = 0x206, GL_ALWAYS = 0x207, GL_MAJOR_VERSION = 0x821B, GL_MINOR_VERSION = 0x821C, GL_PIXEL_PACK_BUFFER = 0x88EB, GL_STREAM_READ = 0x88E1,
                         GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117, GL_TIMEOUT_EXPIRED = 0x911B, GL_WAIT_FAILED = 0x911D;
inline constexpr GLuint GL_INVALID_INDEX = 0xFFFFFFFFu;
#endif

#define KEEL_GL_FUNCS(X)                                                                                                                                              \
  X(const GLubyte*, GetString, (GLenum))                                                                                                                              \
  X(GLenum, GetError, ())                                                                                                                                             \
  X(void, GetIntegerv, (GLenum, GLint*))                                                                                                                              \
  X(void, Enable, (GLenum))                                                                                                                                           \
  X(void, Disable, (GLenum))                                                                                                                                          \
  X(void, Viewport, (GLint, GLint, GLsizei, GLsizei))                                                                                                                 \
  X(void, Scissor, (GLint, GLint, GLsizei, GLsizei))                                                                                                                  \
  X(void, ClearBufferfv, (GLenum, GLint, const GLfloat*))                                                                                                             \
  X(void, ClearBufferiv, (GLenum, GLint, const GLint*))                                                                                                               \
  X(void, ClearBufferuiv, (GLenum, GLint, const GLuint*))                                                                                                             \
  X(void, DepthMask, (GLboolean))                                                                                                                                     \
  X(void, DepthFunc, (GLenum))                                                                                                                                        \
  X(void, BlendFunc, (GLenum, GLenum))                                                                                                                                \
  X(void, CullFace, (GLenum))                                                                                                                                         \
  X(void, FrontFace, (GLenum))                                                                                                                                        \
  X(void, GenBuffers, (GLsizei, GLuint*))                                                                                                                             \
  X(void, DeleteBuffers, (GLsizei, const GLuint*))                                                                                                                    \
  X(void, BindBuffer, (GLenum, GLuint))                                                                                                                               \
  X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum))                                                                                                      \
  X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*))                                                                                                 \
  X(void, BindBufferRange, (GLenum, GLuint, GLuint, GLintptr, GLsizeiptr))                                                                                            \
  X(void, GenTextures, (GLsizei, GLuint*))                                                                                                                            \
  X(void, DeleteTextures, (GLsizei, const GLuint*))                                                                                                                   \
  X(void, BindTexture, (GLenum, GLuint))                                                                                                                              \
  X(void, ActiveTexture, (GLenum))                                                                                                                                    \
  X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))                                                                   \
  X(void, TexImage3D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))                                                          \
  X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*))                                                                \
  X(void, TexSubImage3D, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*))                                                \
  X(void, TexParameteri, (GLenum, GLenum, GLint))                                                                                                                     \
  X(void, PixelStorei, (GLenum, GLint))                                                                                                                               \
  X(void, GenSamplers, (GLsizei, GLuint*))                                                                                                                            \
  X(void, DeleteSamplers, (GLsizei, const GLuint*))                                                                                                                   \
  X(void, BindSampler, (GLuint, GLuint))                                                                                                                              \
  X(void, SamplerParameteri, (GLuint, GLenum, GLint))                                                                                                                 \
  X(GLuint, CreateShader, (GLenum))                                                                                                                                   \
  X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*))                                                                                        \
  X(void, CompileShader, (GLuint))                                                                                                                                    \
  X(void, GetShaderiv, (GLuint, GLenum, GLint*))                                                                                                                      \
  X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                                                                                     \
  X(void, DeleteShader, (GLuint))                                                                                                                                     \
  X(GLuint, CreateProgram, ())                                                                                                                                        \
  X(void, AttachShader, (GLuint, GLuint))                                                                                                                             \
  X(void, LinkProgram, (GLuint))                                                                                                                                      \
  X(void, GetProgramiv, (GLuint, GLenum, GLint*))                                                                                                                     \
  X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*))                                                                                                    \
  X(void, DeleteProgram, (GLuint))                                                                                                                                    \
  X(void, UseProgram, (GLuint))                                                                                                                                       \
  X(GLint, GetUniformLocation, (GLuint, const GLchar*))                                                                                                               \
  X(void, Uniform1i, (GLint, GLint))                                                                                                                                  \
  X(GLuint, GetUniformBlockIndex, (GLuint, const GLchar*))                                                                                                            \
  X(void, UniformBlockBinding, (GLuint, GLuint, GLuint))                                                                                                              \
  X(void, GenVertexArrays, (GLsizei, GLuint*))                                                                                                                        \
  X(void, DeleteVertexArrays, (GLsizei, const GLuint*))                                                                                                               \
  X(void, BindVertexArray, (GLuint))                                                                                                                                  \
  X(void, EnableVertexAttribArray, (GLuint))                                                                                                                          \
  X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*))                                                                              \
  X(void, VertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void*))                                                                                        \
  X(void, VertexAttribDivisor, (GLuint, GLuint))                                                                                                                      \
  X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei))                                                                                                     \
  X(void, DrawElementsInstanced, (GLenum, GLsizei, GLenum, const void*, GLsizei))                                                                                     \
  X(void, GenFramebuffers, (GLsizei, GLuint*))                                                                                                                        \
  X(void, DeleteFramebuffers, (GLsizei, const GLuint*))                                                                                                               \
  X(void, BindFramebuffer, (GLenum, GLuint))                                                                                                                          \
  X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                                                                                              \
  X(void, FramebufferTextureLayer, (GLenum, GLenum, GLuint, GLint, GLint))                                                                                            \
  X(GLenum, CheckFramebufferStatus, (GLenum))                                                                                                                         \
  X(void, DrawBuffers, (GLsizei, const GLenum*))                                                                                                                      \
  X(void, ReadBuffer, (GLenum))                                                                                                                                       \
  X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))                                                              \
  X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*))                                                                                        \
  X(void, GetBufferSubData, (GLenum, GLintptr, GLsizeiptr, void*))                                                                                                    \
  X(GLsync, FenceSync, (GLenum, GLbitfield))                                                                                                                          \
  X(GLenum, ClientWaitSync, (GLsync, GLbitfield, GLuint64))                                                                                                           \
  X(void, DeleteSync, (GLsync))                                                                                                                                       \
  X(void, Finish, ())                                                                                                                                                 \
  X(void, Flush, ())

namespace keel::gpu::detail {

struct GlTable {
#define X(ret, name, args) ret(KEEL_GLAPI* name) args = nullptr;
  KEEL_GL_FUNCS(X)
#undef X
};

}  // namespace keel::gpu::detail
