// The SDL GPU backend of keel::gpu::Gfx (Metal, Vulkan, D3D12). Links SDL; nothing else in keel_gpu_core does.
#pragma once

#include <SDL3/SDL.h>

#include <memory>

#include "keel/gpu/gfx.hpp"
#include "keel/gpu/text_shader.hpp"

namespace keel::gpu {

/** `device` must outlive the Gfx. It runs the embedded SPIR-V and MSL, compiled ahead of time; create_program refuses text, unless sdl_use_text_shaders has it. */
std::unique_ptr<Gfx> make_sdl_gfx(SDL_GPUDevice* device);
/** A texture this backend doesn't own, such as a swapchain's, as a Gfx texture. destroy() forgets it and leaves the SDL texture alone. */
Texture sdl_wrap_texture(Gfx& gfx, SDL_GPUTexture* texture, SDL_GPUTextureFormat format, int width, int height);
/**
 * Records into the caller's command buffer, until the next call with null. begin_frame and end_frame then neither acquire nor
 * submit, and read_rgba8 refuses, because it would have to submit it.
 */
void sdl_use_command_buffer(Gfx& gfx, SDL_GPUCommandBuffer* cmd);
/** Lets create_program take these texts, on Vulkan: a pass written in GLSL ES runs here, in WebGL's layout. The table must outlive the Gfx. */
void sdl_use_text_shaders(Gfx& gfx, std::span<const TextShader> shaders);

}  // namespace keel::gpu
