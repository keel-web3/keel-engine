// The GL backend of keel::gpu::Gfx: WebGL2 under emscripten, and the same code on desktop GL natively. It makes no context: the
// caller's must be current, one thread, and stay current for the life of the Gfx.
//
//   Browser   emscripten_webgl_create_context with majorVersion 2 and antialias false, make it current, make_gl_gfx(nullptr).
//             Link with -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2.
//   Desktop   GL 4.1 core or later (a CGL context, SDL_GL_GetProcAddress, wglGetProcAddress...), make_gl_gfx(get_proc).
#pragma once

#include <memory>
#include <string>

#include "keel/gpu/gfx.hpp"

namespace keel::gpu {

/** Looks up a GL entry point by name ("glBindTexture"). Null if there is none. */
using GlGetProc = void* (*)(const char* name);

/** Null with a message in `error` if an entry point is missing or the context is too old. Under emscripten get_proc is unused. */
std::unique_ptr<Gfx> make_gl_gfx(GlGetProc get_proc, std::string* error = nullptr);
/** The driver's text of a live shader, as compiled (`#version` adapted to the context). Empty if `name` isn't one. For tools. */
std::string gl_shader_text(const Gfx& gfx, std::string_view name);
/** glGetError until clear: how many errors were waiting, the first few logged to stderr. */
int gl_take_errors(Gfx& gfx);

}  // namespace keel::gpu
