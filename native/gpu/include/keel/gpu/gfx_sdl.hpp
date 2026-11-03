// The SDL GPU backend of keel::gpu::Gfx (Metal, Vulkan, D3D12). Links SDL; nothing else in keel_gpu_core does.
#pragma once

#include <SDL3/SDL.h>

#include <memory>

#include "keel/gpu/gfx.hpp"
#include "keel/gpu/text_shader.hpp"

namespace keel::gpu {

namespace detail {
struct ShaderReflection;
}

/** `device` must outlive the Gfx. It runs the embedded SPIR-V and MSL, compiled ahead of time; create_program refuses text, unless sdl_use_text_shaders has it. */
std::unique_ptr<Gfx> make_sdl_gfx(SDL_GPUDevice* device);
/** A texture this backend doesn't own, such as a swapchain's, as a Gfx texture. destroy() forgets it and leaves the SDL texture alone. */
Texture sdl_wrap_texture(Gfx& gfx, SDL_GPUTexture* texture, SDL_GPUTextureFormat format, int width, int height);
/**
 * Records into the caller's command buffer, until the next call with null. begin_frame and end_frame then neither acquire nor
 * submit, and read_rgba8 and begin_read refuse, because each would have to submit it.
 */
void sdl_use_command_buffer(Gfx& gfx, SDL_GPUCommandBuffer* cmd);
/** Lets create_program take these texts, on Vulkan: a pass written in GLSL ES runs here, in WebGL's layout. The table must outlive the Gfx. */
void sdl_use_text_shaders(Gfx& gfx, std::span<const TextShader> shaders);

/** One stage of a GLSL ES shader compiled ahead of time, with what bind_texture needs from it. `reflection` isn't owned.
    MSL for Metal, SPIR-V for Vulkan: a build holds the one its device takes. */
struct AheadShader {
  const char* msl = nullptr;
  const unsigned char* spv = nullptr;
  unsigned spv_size = 0;
  const detail::ShaderReflection* reflection = nullptr;
};
/** Finds a shader by its GLSL ES text, or by a keelmesh_* name. False if it wasn't compiled ahead. */
using AheadFinder = bool (*)(std::string_view text_or_name, AheadShader& out);
/**
 * Runs passes written for the GL backend on Metal or Vulkan with no GLSL at run time: backend() and bottom_up() answer as GL does,
 * and create_program and embedded_program come from `find`. The shaders flip clip y and remap clip z (native/platform/ios/tools),
 * so a texture's rows mean what they do on GL. The flip turns winding over, so counter-clockwise stays the front here.
 */
void sdl_use_ahead_shaders(Gfx& gfx, AheadFinder find);

}  // namespace keel::gpu
