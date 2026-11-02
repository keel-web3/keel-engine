// keel::gpu::Gfx on SDL3's GPU layer: a pass-through. A handle is a small struct around the SDL object.

#include "keel/gpu/gfx_sdl.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>

#include "keel/gpu/mesh_pass.hpp"
#include "shaders.hpp"

namespace keel::gpu {
namespace {

/**
 * WebGL's arithmetic: glslc -O fuses `a * b + c` into an explicit fma() (spirv-opt), which fixes ONE rounding where
 * WebGL's GLSL leaves the choice to the driver. The engine's hashes -- fract(sin(x) * 43758.5453) -- turn a last-bit
 * difference into a different pixel, so every fma(x, y, z) in the MSL becomes ((x) * (y) + (z)) and Metal's compiler treats
 * it as it treats ANGLE's. (native/tools/shaders.mjs compiles the keelmesh shaders without -O now: this is a guard.)
 */
std::string unfuse(const std::string& msl) {
  std::string out;
  out.reserve(msl.size() + msl.size() / 8);
  size_t i = 0;
  while (i < msl.size()) {
    const bool call = msl.compare(i, 4, "fma(") == 0 && (i == 0 || (!std::isalnum(static_cast<unsigned char>(msl[i - 1])) && msl[i - 1] != '_' && msl[i - 1] != ':'));
    if (!call) {
      out += msl[i++];
      continue;
    }
    // The three arguments: top-level commas inside the balanced parentheses.
    size_t j = i + 4, depth = 0;
    std::vector<std::string> args(1);
    for (; j < msl.size(); j++) {
      const char c = msl[j];
      if (c == '(' || c == '[' || c == '{') depth++;
      if ((c == ')' || c == ']' || c == '}') && depth-- == 0) break;
      if (c == ',' && depth == 0) args.emplace_back();
      else args.back() += c;
    }
    if (args.size() != 3 || j >= msl.size()) {
      out += msl[i++];
      continue;
    }
    out += "((" + unfuse(args[0]) + ") * (" + unfuse(args[1]) + ") + (" + unfuse(args[2]) + "))";
    i = j + 1;
  }
  return out;
}

struct SdlBuffer {
  SDL_GPUBuffer* buffer;
};
struct SdlTexture {
  SDL_GPUTexture* texture;
  Format format;
  int width, height;
  bool owned;
  int layers = 1;
};
struct SdlSampler {
  SDL_GPUSampler* sampler;
};
struct SdlProgram {
  SDL_GPUShader* vs;
  SDL_GPUShader* fs;
  const detail::ShaderReflection* vr;
  const detail::ShaderReflection* fr;
  bool gl_layout = false;  // Text laid out as WebGL's: clip y is flipped in the SPIR-V, so its winding is too.
};
struct SdlPipeline {
  SDL_GPUGraphicsPipeline* pipeline;
  const SdlProgram* program;
};

/** A begin_read: the fence comes from whichever submit carried its copy, shared by every read in that command buffer. */
struct SdlRead {
  SDL_GPUTransferBuffer* buffer;
  std::size_t bytes;
  std::shared_ptr<SDL_GPUFence> fence;  // null: the frame holding the copy isn't submitted yet
  bool failed = false;
};

template <typename T, typename H>
T* of(H h) {
  return reinterpret_cast<T*>(h);
}
void say(std::string* error, const std::string& text) {
  if (error) *error = text;
  else std::fprintf(stderr, "keel gfx (sdl): %s\n", text.c_str());
}

SDL_GPUTextureFormat sdl_format(Format f) {
  switch (f) {
    case Format::rgba8: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    case Format::bgra8: return SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    case Format::r8: return SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    case Format::rgba16i: return SDL_GPU_TEXTUREFORMAT_R16G16B16A16_INT;
    case Format::rgba32ui: return SDL_GPU_TEXTUREFORMAT_R32G32B32A32_UINT;
    case Format::rgba16f: return SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    case Format::rgba32f: return SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT;
    case Format::depth32f: return SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    default: return SDL_GPU_TEXTUREFORMAT_INVALID;
  }
}
Format format_of(SDL_GPUTextureFormat f) {
  for (Format k : {Format::rgba8, Format::bgra8, Format::r8, Format::rgba16i, Format::rgba32ui, Format::rgba16f, Format::rgba32f, Format::depth32f})
    if (sdl_format(k) == f) return k;
  return Format::none;
}
SDL_GPUVertexElementFormat sdl_vertex(VertexFormat f) {
  switch (f) {
    case VertexFormat::float1: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT;
    case VertexFormat::float2: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    case VertexFormat::float3: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    case VertexFormat::float4: return SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    case VertexFormat::int1: return SDL_GPU_VERTEXELEMENTFORMAT_INT;
    case VertexFormat::int2: return SDL_GPU_VERTEXELEMENTFORMAT_INT2;
    case VertexFormat::int3: return SDL_GPU_VERTEXELEMENTFORMAT_INT3;
    case VertexFormat::int4: return SDL_GPU_VERTEXELEMENTFORMAT_INT4;
    default: return SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
  }
}
SDL_GPUCompareOp sdl_compare(Compare c) {
  switch (c) {
    case Compare::less: return SDL_GPU_COMPAREOP_LESS;
    case Compare::less_equal: return SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    case Compare::equal: return SDL_GPU_COMPAREOP_EQUAL;
    case Compare::greater: return SDL_GPU_COMPAREOP_GREATER;
    case Compare::greater_equal: return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    default: return SDL_GPU_COMPAREOP_ALWAYS;
  }
}

class GfxSdl final : public Gfx {
 public:
  explicit GfxSdl(SDL_GPUDevice* device) : device_(device) {
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
    format_ = (formats & SDL_GPU_SHADERFORMAT_MSL) ? SDL_GPU_SHADERFORMAT_MSL : SDL_GPU_SHADERFORMAT_SPIRV;
  }
  ~GfxSdl() override {
    while (!reads_.empty()) forget(reads_.back());
  }

  Backend backend() const override { return ahead_ ? Backend::gl : Backend::sdl; }
  bool bottom_up() const override { return ahead_ != nullptr; }
  std::string renderer() const override { return std::string("SDL GPU ") + SDL_GetGPUDeviceDriver(device_); }

  Buffer create_buffer(BufferUse use, std::size_t bytes, std::string* error) override {
    SDL_GPUBufferCreateInfo bi{};
    bi.usage = use == BufferUse::vertex ? SDL_GPU_BUFFERUSAGE_VERTEX : SDL_GPU_BUFFERUSAGE_INDEX;
    bi.size = static_cast<Uint32>(bytes);
    SDL_GPUBuffer* b = SDL_CreateGPUBuffer(device_, &bi);
    if (!b) return say(error, SDL_GetError()), nullptr;
    return reinterpret_cast<Buffer>(new SdlBuffer{b});
  }
  void update_buffer(Buffer buffer, const void* data, std::size_t bytes, std::size_t offset) override {
    SDL_GPUTransferBuffer* tb = transfer(data, bytes);
    SDL_GPUCommandBuffer* cmd = commands();
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation from{tb, 0};
    SDL_GPUBufferRegion to{of<SdlBuffer>(buffer)->buffer, static_cast<Uint32>(offset), static_cast<Uint32>(bytes)};
    SDL_UploadToGPUBuffer(copy, &from, &to, false);
    SDL_EndGPUCopyPass(copy);
    done(cmd);
    SDL_ReleaseGPUTransferBuffer(device_, tb);
  }
  void destroy(Buffer buffer) override {
    if (!buffer) return;
    SDL_ReleaseGPUBuffer(device_, of<SdlBuffer>(buffer)->buffer);
    delete of<SdlBuffer>(buffer);
  }

  Texture create_texture(const TextureDesc& d, std::string* error) override {
    SDL_GPUTextureCreateInfo ti{};
    ti.type = d.array || d.layers > 1 ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D;
    ti.format = sdl_format(d.format);
    if (d.use & use_sampled) ti.usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (d.use & use_colour_target) ti.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    if (d.use & use_depth_target) ti.usage |= SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    ti.width = static_cast<Uint32>(d.width);
    ti.height = static_cast<Uint32>(d.height);
    ti.layer_count_or_depth = static_cast<Uint32>(d.layers);
    ti.num_levels = 1;
    SDL_GPUTexture* t = SDL_CreateGPUTexture(device_, &ti);
    if (!t) return say(error, SDL_GetError()), nullptr;
    return reinterpret_cast<Texture>(new SdlTexture{t, d.format, d.width, d.height, true, d.layers});
  }
  void update_texture(Texture texture, const TextureRegion& r, const void* data) override {
    const SdlTexture& t = *of<SdlTexture>(texture);
    const int w = r.width ? r.width : t.width, h = r.width ? r.height : t.height;
    SDL_GPUTransferBuffer* tb = transfer(data, static_cast<std::size_t>(w) * h * format_bytes(t.format));
    SDL_GPUCommandBuffer* cmd = commands();
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src{tb, 0, static_cast<Uint32>(w), static_cast<Uint32>(h)};
    SDL_GPUTextureRegion dst{};
    dst.texture = t.texture, dst.x = static_cast<Uint32>(r.x), dst.y = static_cast<Uint32>(r.y), dst.layer = static_cast<Uint32>(r.layer);
    dst.w = static_cast<Uint32>(w), dst.h = static_cast<Uint32>(h), dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    done(cmd);
    SDL_ReleaseGPUTransferBuffer(device_, tb);
  }
  void destroy(Texture texture) override {
    if (!texture) return;
    if (of<SdlTexture>(texture)->owned) SDL_ReleaseGPUTexture(device_, of<SdlTexture>(texture)->texture);
    delete of<SdlTexture>(texture);
  }

  Sampler create_sampler(const SamplerDesc& d, std::string* error) override {
    SDL_GPUSamplerCreateInfo si{};
    si.min_filter = si.mag_filter = d.filter == Filter::linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = d.wrap == Wrap::repeat ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    SDL_GPUSampler* s = SDL_CreateGPUSampler(device_, &si);
    if (!s) return say(error, SDL_GetError()), nullptr;
    return reinterpret_cast<Sampler>(new SdlSampler{s});
  }
  void destroy(Sampler sampler) override {
    if (!sampler) return;
    SDL_ReleaseGPUSampler(device_, of<SdlSampler>(sampler)->sampler);
    delete of<SdlSampler>(sampler);
  }

  Program create_program(std::string_view vertex_glsl, std::string_view fragment_glsl, std::string* error) override {
    if (ahead_) return ahead_program(vertex_glsl, fragment_glsl, error);
    const TextShader* vt = text_shader(vertex_glsl);
    const TextShader* ft = text_shader(fragment_glsl);
    if (!vt || !ft) {
      say(error, shaders_of_text_.empty() ? "the SDL backend can't compile GLSL ES text at run time. Use the GL backend, embedded_program, or text shaders compiled ahead"
                                          : "a GLSL ES text that wasn't compiled ahead: " + std::to_string(text_digest(!vt ? vertex_glsl : fragment_glsl)));
      return nullptr;
    }
    SDL_GPUShader* vs = text_stage(*vt, SDL_GPU_SHADERSTAGE_VERTEX, error);
    SDL_GPUShader* fs = vs ? text_stage(*ft, SDL_GPU_SHADERSTAGE_FRAGMENT, error) : nullptr;
    if (!fs) {
      if (vs) SDL_ReleaseGPUShader(device_, vs);
      return nullptr;
    }
    return reinterpret_cast<Program>(new SdlProgram{vs, fs, reflection_of(*vt), reflection_of(*ft), true});
  }
  Program embedded_program(std::string_view vertex_name, std::string_view fragment_name, std::string* error) override {
    if (ahead_) return ahead_program(vertex_name, fragment_name, error);
    SDL_GPUShader* vs = shader(vertex_name, SDL_GPU_SHADERSTAGE_VERTEX, error);
    SDL_GPUShader* fs = vs ? shader(fragment_name, SDL_GPU_SHADERSTAGE_FRAGMENT, error) : nullptr;
    if (!fs) {
      if (vs) SDL_ReleaseGPUShader(device_, vs);
      return nullptr;
    }
    return reinterpret_cast<Program>(new SdlProgram{vs, fs, detail::mesh_shader(vertex_name), detail::mesh_shader(fragment_name)});
  }
  void destroy(Program program) override {
    if (!program) return;
    SDL_ReleaseGPUShader(device_, of<SdlProgram>(program)->vs);
    SDL_ReleaseGPUShader(device_, of<SdlProgram>(program)->fs);
    delete of<SdlProgram>(program);
  }

  Pipeline create_pipeline(const PipelineDesc& d, std::string* error) override {
    const SdlProgram* program = of<SdlProgram>(d.program);
    std::vector<SDL_GPUVertexBufferDescription> buffers;
    for (std::size_t i = 0; i < d.layouts.size(); i++)
      buffers.push_back({static_cast<Uint32>(i), static_cast<Uint32>(d.layouts[i].stride), d.layouts[i].instanced ? SDL_GPU_VERTEXINPUTRATE_INSTANCE : SDL_GPU_VERTEXINPUTRATE_VERTEX, 0});
    std::vector<SDL_GPUVertexAttribute> attributes;
    for (const VertexAttribute& a : d.attributes) attributes.push_back({static_cast<Uint32>(a.location), static_cast<Uint32>(a.slot), sdl_vertex(a.format), static_cast<Uint32>(a.offset)});
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.vertex_shader = program->vs;
    pi.fragment_shader = program->fs;
    pi.vertex_input_state.vertex_buffer_descriptions = buffers.data();
    pi.vertex_input_state.num_vertex_buffers = static_cast<Uint32>(buffers.size());
    pi.vertex_input_state.vertex_attributes = attributes.data();
    pi.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
    pi.primitive_type = d.topology == Topology::triangle_strip ? SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.rasterizer_state.cull_mode = d.cull == Cull::none ? SDL_GPU_CULLMODE_NONE : (d.cull == Cull::back) != program->gl_layout ? SDL_GPU_CULLMODE_BACK : SDL_GPU_CULLMODE_FRONT;
    pi.rasterizer_state.front_face = ahead_ ? SDL_GPU_FRONTFACE_CLOCKWISE : SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pi.depth_stencil_state.enable_depth_test = d.depth_test;
    pi.depth_stencil_state.enable_depth_write = d.depth_write;
    pi.depth_stencil_state.compare_op = sdl_compare(d.depth_compare);
    std::vector<SDL_GPUColorTargetDescription> colours;
    for (Format f : d.colours) {
      SDL_GPUColorTargetBlendState b{};
      if (d.blend != Blend::none) {
        b.enable_blend = true;
        b.src_color_blendfactor = b.src_alpha_blendfactor = d.blend == Blend::alpha ? SDL_GPU_BLENDFACTOR_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE;
        b.dst_color_blendfactor = b.dst_alpha_blendfactor = d.blend == Blend::additive ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        b.color_blend_op = b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
      }
      colours.push_back({sdl_format(f), b});
    }
    pi.target_info.color_target_descriptions = colours.data();
    pi.target_info.num_color_targets = static_cast<Uint32>(colours.size());
    pi.target_info.has_depth_stencil_target = d.depth != Format::none;
    pi.target_info.depth_stencil_format = d.depth != Format::none ? sdl_format(d.depth) : SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(device_, &pi);
    if (!p) return say(error, SDL_GetError()), nullptr;
    return reinterpret_cast<Pipeline>(new SdlPipeline{p, program});
  }
  void destroy(Pipeline pipeline) override {
    if (!pipeline) return;
    SDL_ReleaseGPUGraphicsPipeline(device_, of<SdlPipeline>(pipeline)->pipeline);
    delete of<SdlPipeline>(pipeline);
  }

  void begin_frame() override {
    if (!adopted_ && !frame_) frame_ = SDL_AcquireGPUCommandBuffer(device_);
  }
  void end_frame() override {
    if (!frame_) return;
    if (std::any_of(reads_.begin(), reads_.end(), [](const SdlRead* r) { return !r->fence; })) {
      const std::shared_ptr<SDL_GPUFence> fence = shared_fence(SDL_SubmitGPUCommandBufferAndAcquireFence(frame_));
      for (SdlRead* r : reads_) {
        if (r->fence) continue;
        r->fence = fence;
        r->failed = !fence;
      }
    } else {
      SDL_SubmitGPUCommandBuffer(frame_);
    }
    frame_ = nullptr;
  }
  void finish() override { SDL_WaitForGPUIdle(device_); }

  void begin_pass(const PassDesc& pass) override {
    if (ahead_ && !current()) begin_frame();  // GL has no frame to open, so a pass written for it may not.
    SDL_GPUColorTargetInfo ct[8]{};
    const int count = std::min<int>(8, static_cast<int>(pass.colours.size()));
    for (int i = 0; i < count; i++) {
      const ColourAttachment& c = pass.colours[static_cast<std::size_t>(i)];
      ct[i].texture = of<SdlTexture>(c.texture)->texture;
      ct[i].layer_or_depth_plane = static_cast<Uint32>(c.layer);
      ct[i].clear_color = {c.clear_colour[0], c.clear_colour[1], c.clear_colour[2], c.clear_colour[3]};
      ct[i].load_op = c.clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
      ct[i].store_op = SDL_GPU_STOREOP_STORE;
    }
    SDL_GPUDepthStencilTargetInfo dt{};
    if (pass.depth) {
      dt.texture = of<SdlTexture>(pass.depth->texture)->texture;
      dt.clear_depth = pass.depth->clear_depth;
      dt.load_op = pass.depth->clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
      dt.store_op = pass.depth->store ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
      dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
      dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    }
    pass_ = SDL_BeginGPURenderPass(current(), ct, static_cast<Uint32>(count), pass.depth ? &dt : nullptr);
  }
  void end_pass() override {
    SDL_EndGPURenderPass(pass_);
    pass_ = nullptr;
    pipeline_ = nullptr;
  }

  void bind_pipeline(Pipeline pipeline) override {
    pipeline_ = of<SdlPipeline>(pipeline);
    SDL_BindGPUGraphicsPipeline(pass_, pipeline_->pipeline);
  }
  void set_uniforms(Stage stage, const void* data, std::size_t bytes) override {
    if (stage == Stage::vertex) SDL_PushGPUVertexUniformData(current(), 0, data, static_cast<Uint32>(bytes));
    else SDL_PushGPUFragmentUniformData(current(), 0, data, static_cast<Uint32>(bytes));
  }
  bool bind_texture(std::string_view name, Texture texture, Sampler sampler) override {
    bool found = false;
    const auto look = [&](const detail::ShaderReflection* r, Stage stage) {
      for (int i = 0; r && i < r->sampler_count; i++)
        if (name == r->samplers[i]) bind_texture(stage, i, texture, sampler), found = true;
    };
    look(pipeline_->program->vr, Stage::vertex);
    look(pipeline_->program->fr, Stage::fragment);
    return found;
  }
  void bind_texture(Stage stage, int slot, Texture texture, Sampler sampler) override {
    const SDL_GPUTextureSamplerBinding b{of<SdlTexture>(texture)->texture, of<SdlSampler>(sampler)->sampler};
    if (stage == Stage::vertex) SDL_BindGPUVertexSamplers(pass_, static_cast<Uint32>(slot), &b, 1);
    else SDL_BindGPUFragmentSamplers(pass_, static_cast<Uint32>(slot), &b, 1);
  }
  void bind_vertex_buffer(int slot, Buffer buffer, std::size_t offset) override {
    const SDL_GPUBufferBinding b{of<SdlBuffer>(buffer)->buffer, static_cast<Uint32>(offset)};
    SDL_BindGPUVertexBuffers(pass_, static_cast<Uint32>(slot), &b, 1);
  }
  void bind_index_buffer(Buffer buffer, IndexType type, std::size_t offset) override {
    const SDL_GPUBufferBinding b{of<SdlBuffer>(buffer)->buffer, static_cast<Uint32>(offset)};
    SDL_BindGPUIndexBuffer(pass_, &b, type == IndexType::u16 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);
  }
  void set_scissor(int x, int y, int width, int height) override {
    const SDL_Rect r{x, y, width, height};
    SDL_SetGPUScissor(pass_, &r);
  }
  void draw(int vertices, int instances, int first_vertex) override { SDL_DrawGPUPrimitives(pass_, static_cast<Uint32>(vertices), static_cast<Uint32>(instances), static_cast<Uint32>(first_vertex), 0); }
  void draw_indexed(int indices, int instances, int first_index) override {
    SDL_DrawGPUIndexedPrimitives(pass_, static_cast<Uint32>(indices), static_cast<Uint32>(instances), static_cast<Uint32>(first_index), 0, 0);
  }

  void blit(Texture src, Texture dst, bool flip_vertical, Filter filter) override {
    const SdlTexture& s = *of<SdlTexture>(src);
    const SdlTexture& d = *of<SdlTexture>(dst);
    SDL_GPUBlitInfo b{};
    b.source.texture = s.texture, b.source.w = static_cast<Uint32>(s.width), b.source.h = static_cast<Uint32>(s.height);
    b.destination.texture = d.texture, b.destination.w = static_cast<Uint32>(d.width), b.destination.h = static_cast<Uint32>(d.height);
    b.load_op = SDL_GPU_LOADOP_DONT_CARE;
    b.flip_mode = flip_vertical ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE;
    b.filter = filter == Filter::linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    SDL_GPUCommandBuffer* cmd = commands();
    SDL_BlitGPUTexture(cmd, &b);
    done(cmd);
  }
  Texture default_target() override { return nullptr; }
  void set_default_target_size(int, int) override {}

  bool read_rgba8(Texture texture, std::vector<std::uint8_t>& out, bool row0_is_bottom) override {
    const SdlTexture& t = *of<SdlTexture>(texture);
    if (adopted_ || (t.format != Format::rgba8 && t.format != Format::bgra8)) {
      say(nullptr, "read_rgba8: not with the caller's command buffer, and only rgba8 or bgra8");
      return false;
    }
    const bool in_frame = frame_ != nullptr;
    end_frame();
    const Uint32 row = static_cast<Uint32>(t.width) * 4, bytes = row * static_cast<Uint32>(t.height);
    SDL_GPUTransferBufferCreateInfo tbi{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes, 0};
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device_, &tbi);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion from{};
    from.texture = t.texture, from.w = static_cast<Uint32>(t.width), from.h = static_cast<Uint32>(t.height), from.d = 1;
    SDL_GPUTextureTransferInfo to{tb, 0, static_cast<Uint32>(t.width), static_cast<Uint32>(t.height)};
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence || !SDL_WaitForGPUFences(device_, true, &fence, 1)) {
      say(nullptr, SDL_GetError());
      SDL_ReleaseGPUTransferBuffer(device_, tb);
      return false;
    }
    SDL_ReleaseGPUFence(device_, fence);
    const auto* p = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device_, tb, false));
    out.resize(bytes);
    for (int y = 0; y < t.height; y++) std::memcpy(out.data() + static_cast<std::size_t>(row) * (row0_is_bottom ? t.height - 1 - y : y), p + static_cast<std::size_t>(row) * y, row);
    if (t.format == Format::bgra8)
      for (std::size_t i = 0; i < bytes; i += 4) std::swap(out[i], out[i + 2]);
    SDL_UnmapGPUTransferBuffer(device_, tb);
    SDL_ReleaseGPUTransferBuffer(device_, tb);
    if (in_frame) begin_frame();
    return true;
  }

  TextureRead begin_read(Texture texture, const TextureRegion& r, std::string* error) override {
    const SdlTexture& t = *of<SdlTexture>(texture);
    const int w = r.width ? r.width : t.width, h = r.width ? r.height : t.height;
    if (adopted_ || pass_) return say(error, "begin_read: not with the caller's command buffer, and not inside a pass"), nullptr;
    if (!format_bytes(t.format) || w < 1 || h < 1 || r.x < 0 || r.y < 0 || r.x + w > t.width || r.y + h > t.height || r.layer < 0 || r.layer >= t.layers)
      return say(error, "begin_read: the rectangle isn't inside the texture"), nullptr;
    const std::size_t bytes = static_cast<std::size_t>(w) * h * format_bytes(t.format);
    SDL_GPUTransferBufferCreateInfo tbi{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, static_cast<Uint32>(bytes), 0};
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device_, &tbi);
    if (!tb) return say(error, SDL_GetError()), nullptr;
    // (Into the open frame, so the copy comes after what's recorded there. end_frame fences it.)
    SDL_GPUCommandBuffer* cmd = commands();
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion from{};
    from.texture = t.texture, from.x = static_cast<Uint32>(r.x), from.y = static_cast<Uint32>(r.y), from.layer = static_cast<Uint32>(r.layer);
    from.w = static_cast<Uint32>(w), from.h = static_cast<Uint32>(h), from.d = 1;
    SDL_GPUTextureTransferInfo to{tb, 0, static_cast<Uint32>(w), static_cast<Uint32>(h)};
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    auto* read = new SdlRead{tb, bytes, nullptr};
    if (cmd != current()) {
      read->fence = shared_fence(SDL_SubmitGPUCommandBufferAndAcquireFence(cmd));
      if (!read->fence) {
        say(error, SDL_GetError());
        SDL_ReleaseGPUTransferBuffer(device_, tb);
        delete read;
        return nullptr;
      }
    }
    reads_.push_back(read);
    return reinterpret_cast<TextureRead>(read);
  }
  ReadStatus poll_read(TextureRead handle, std::vector<std::uint8_t>& out) override {
    SdlRead* r = of<SdlRead>(handle);
    if (!r->failed && (!r->fence || !SDL_QueryGPUFence(device_, r->fence.get()))) return ReadStatus::pending;
    const auto* p = r->failed ? nullptr : static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device_, r->buffer, false));
    if (p) {
      out.assign(p, p + r->bytes);
      SDL_UnmapGPUTransferBuffer(device_, r->buffer);
    }
    forget(r);
    return p ? ReadStatus::ready : ReadStatus::failed;
  }
  void cancel_read(TextureRead handle) override {
    if (handle) forget(of<SdlRead>(handle));
  }

  SDL_GPUCommandBuffer* adopted_ = nullptr;
  std::span<const TextShader> shaders_of_text_;
  AheadFinder ahead_ = nullptr;

 private:
  SDL_GPUShader* ahead_stage(std::string_view key, SDL_GPUShaderStage stage, const detail::ShaderReflection*& reflection, std::string* error) {
    AheadShader found;
    if (!ahead_(key, found)) return say(error, "a shader wasn't compiled ahead: " + std::string(key.substr(0, 80))), nullptr;
    reflection = found.reflection;
    SDL_GPUShaderCreateInfo info{};
    info.stage = stage;
    info.num_samplers = static_cast<Uint32>(found.reflection->sampler_count);
    info.num_uniform_buffers = found.reflection->field_count ? 1 : 0;
    std::string msl;
    if (format_ == SDL_GPU_SHADERFORMAT_SPIRV) {
      if (!found.spv) return say(error, "a shader was compiled ahead for Metal, and this device takes SPIR-V"), nullptr;
      info.code = found.spv;
      info.code_size = found.spv_size;
      info.entrypoint = "main";
    } else {
      if (!found.msl) return say(error, "a shader was compiled ahead as SPIR-V, and this device takes MSL"), nullptr;
      msl = unfuse(found.msl);
      info.code = reinterpret_cast<const Uint8*>(msl.c_str());
      info.code_size = msl.size();
      info.entrypoint = "main0";
    }
    info.format = format_;
    SDL_GPUShader* out = SDL_CreateGPUShader(device_, &info);
    if (!out) say(error, SDL_GetError());
    return out;
  }
  Program ahead_program(std::string_view vertex, std::string_view fragment, std::string* error) {
    const detail::ShaderReflection* vr = nullptr;
    const detail::ShaderReflection* fr = nullptr;
    SDL_GPUShader* vs = ahead_stage(vertex, SDL_GPU_SHADERSTAGE_VERTEX, vr, error);
    SDL_GPUShader* fs = vs ? ahead_stage(fragment, SDL_GPU_SHADERSTAGE_FRAGMENT, fr, error) : nullptr;
    if (!fs) {
      if (vs) SDL_ReleaseGPUShader(device_, vs);
      return nullptr;
    }
    return reinterpret_cast<Program>(new SdlProgram{vs, fs, vr, fr});
  }
  /** The open frame's or the caller's command buffer, or null. */
  SDL_GPUCommandBuffer* current() const { return adopted_ ? adopted_ : frame_; }
  /** Where a copy goes: the frame's, or one of its own, submitted at once by done(). */
  SDL_GPUCommandBuffer* commands() {
    SDL_GPUCommandBuffer* cmd = current();
    return cmd ? cmd : SDL_AcquireGPUCommandBuffer(device_);
  }
  void done(SDL_GPUCommandBuffer* cmd) {
    if (cmd != current()) SDL_SubmitGPUCommandBuffer(cmd);
  }
  std::shared_ptr<SDL_GPUFence> shared_fence(SDL_GPUFence* fence) {
    if (!fence) return nullptr;
    return {fence, [device = device_](SDL_GPUFence* f) { SDL_ReleaseGPUFence(device, f); }};
  }
  void forget(SdlRead* read) {
    reads_.erase(std::find(reads_.begin(), reads_.end(), read));
    SDL_ReleaseGPUTransferBuffer(device_, read->buffer);
    delete read;
  }
  SDL_GPUTransferBuffer* transfer(const void* data, std::size_t bytes) {
    SDL_GPUTransferBufferCreateInfo tbi{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, static_cast<Uint32>(bytes), 0};
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device_, &tbi);
    std::memcpy(SDL_MapGPUTransferBuffer(device_, tb, false), data, bytes);
    SDL_UnmapGPUTransferBuffer(device_, tb);
    return tb;
  }
  SDL_GPUShader* shader(std::string_view name, SDL_GPUShaderStage stage, std::string* error) {
    const std::string id(name);
    const detail::ShaderReflection* r = detail::mesh_shader(name);
    const EmbeddedShaderView* found = find_shader(id);
    if (!found) return say(error, "no embedded shader " + id), nullptr;
    SDL_GPUShaderCreateInfo info{};
    info.stage = stage;
    info.num_samplers = r ? static_cast<Uint32>(r->sampler_count) : 0;
    info.num_uniform_buffers = r && r->field_count ? 1 : 0;
    std::string msl;
    if (format_ == SDL_GPU_SHADERFORMAT_MSL) {
      msl = unfuse(found->msl);  // (WebGL's arithmetic: see unfuse.)
      info.code = reinterpret_cast<const Uint8*>(msl.c_str());
      info.code_size = msl.size();
      info.entrypoint = "main0";
    } else {
      info.code = found->spv;
      info.code_size = found->spv_size;
      info.entrypoint = "main";
    }
    info.format = format_;
    SDL_GPUShader* out = SDL_CreateGPUShader(device_, &info);
    if (!out) return say(error, id + ": " + SDL_GetError()), nullptr;
    return out;
  }

  const TextShader* text_shader(std::string_view text) const {
    const std::uint64_t digest = text_digest(text);
    for (const TextShader& s : shaders_of_text_)
      if (s.digest == digest) return &s;
    return nullptr;
  }
  SDL_GPUShader* text_stage(const TextShader& s, SDL_GPUShaderStage stage, std::string* error) {
    if (format_ != SDL_GPU_SHADERFORMAT_SPIRV) return say(error, "text shaders are SPIR-V, and this device doesn't take it"), nullptr;
    SDL_GPUShaderCreateInfo info{};
    info.stage = stage;
    info.num_samplers = static_cast<Uint32>(s.sampler_count);
    info.num_uniform_buffers = s.uniforms ? 1 : 0;
    info.code = s.spv;
    info.code_size = s.spv_size;
    info.entrypoint = "main";
    info.format = format_;
    SDL_GPUShader* out = SDL_CreateGPUShader(device_, &info);
    if (!out) return say(error, SDL_GetError()), nullptr;
    return out;
  }
  const detail::ShaderReflection* reflection_of(const TextShader& s) {
    reflections_.push_back({"text", 0, nullptr, 0, s.samplers, s.sampler_count});
    return &reflections_.back();
  }

  SDL_GPUDevice* device_;
  std::deque<detail::ShaderReflection> reflections_;
  SDL_GPUShaderFormat format_;
  SDL_GPUCommandBuffer* frame_ = nullptr;
  SDL_GPURenderPass* pass_ = nullptr;
  const SdlPipeline* pipeline_ = nullptr;
  std::vector<SdlRead*> reads_;
};

}  // namespace

std::unique_ptr<Gfx> make_sdl_gfx(SDL_GPUDevice* device) { return std::make_unique<GfxSdl>(device); }

Texture sdl_wrap_texture(Gfx&, SDL_GPUTexture* texture, SDL_GPUTextureFormat format, int width, int height) {
  return reinterpret_cast<Texture>(new SdlTexture{texture, format_of(format), width, height, false});
}

void sdl_use_command_buffer(Gfx& gfx, SDL_GPUCommandBuffer* cmd) { static_cast<GfxSdl&>(gfx).adopted_ = cmd; }

void sdl_use_text_shaders(Gfx& gfx, std::span<const TextShader> shaders) { static_cast<GfxSdl&>(gfx).shaders_of_text_ = shaders; }
void sdl_use_ahead_shaders(Gfx& gfx, AheadFinder find) { static_cast<GfxSdl&>(gfx).ahead_ = find; }

}  // namespace keel::gpu
