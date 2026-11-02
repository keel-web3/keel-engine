// The SDL GPU backend of keel::gpu::Gfx (Metal, Vulkan, D3D12). Links SDL; nothing else in keel_gpu_core does.
#pragma once

#include <SDL3/SDL.h>

#include <memory>

#include "keel/gpu/gfx.hpp"

namespace keel::gpu {

/** `device` must outlive the Gfx. It runs the embedded SPIR-V and MSL, compiled ahead of time; create_program refuses text. */
std::unique_ptr<Gfx> make_sdl_gfx(SDL_GPUDevice* device);
/** A texture this backend doesn't own, such as a swapchain's, as a Gfx texture. destroy() forgets it and leaves the SDL texture alone. */
Texture sdl_wrap_texture(Gfx& gfx, SDL_GPUTexture* texture, SDL_GPUTextureFormat format, int width, int height);
/**
 * Records into the caller's command buffer, until the next call with null. begin_frame and end_frame then neither acquire nor
 * submit, and read_rgba8 and begin_read refuse, because each would have to submit it.
 */
void sdl_use_command_buffer(Gfx& gfx, SDL_GPUCommandBuffer* cmd);

}  // namespace keel::gpu
