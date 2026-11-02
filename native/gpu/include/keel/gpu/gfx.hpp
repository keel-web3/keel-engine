// keel::gpu::Gfx: the thin drawing interface keel_gpu's passes sit on. It names no SDL and no GL, so a pass written on it runs on
// both backends, and a WebAssembly build pulls no SDL.
//
//   SDL GPU   gfx_sdl.hpp, make_sdl_gfx(device): Metal, Vulkan, D3D12. Embedded SPIR-V and MSL only, compiled ahead of time, so
//             create_program refuses GLSL text with a clear error.
//   GL        gfx_gl.hpp, make_gl_gfx(get_proc): WebGL2 under emscripten; the same code on desktop GL natively. GLSL ES 3.00 text
//             is compiled by the driver or the browser.
//
// A frame:
//
//   gfx.begin_frame();
//   gfx.update_texture(tex, {.layer = 3, .width = 33, .height = 33}, texels);      // outside any pass
//   gfx.begin_pass({.colours = {{.texture = colour, .clear = true}}, .depth = {{.texture = depth, .clear = true}}});
//   gfx.bind_pipeline(pipeline);
//   gfx.set_uniforms(Stage::vertex, &block, sizeof block);
//   gfx.bind_texture("uShape", tex, nearest);
//   gfx.bind_vertex_buffer(0, grid);
//   gfx.bind_index_buffer(indices);
//   gfx.draw_indexed(count);
//   gfx.end_pass();
//   gfx.end_frame();
//   gfx.read_rgba8(colour, pixels);                                               // top row first
//
// Reading back without waiting, any format, outside any pass:
//
//   TextureRead read = gfx.begin_read(tex, {.x = 10, .y = 20, .width = 4, .height = 4});
//   // ... once a frame, or as often as you like:
//   if (gfx.poll_read(read, bytes) == ReadStatus::ready) use(bytes);              // ready and failed end the read
//
// Rows. Every coordinate here (update_texture, set_scissor) counts in the texture's own rows: row 0 is the first row uploaded and
// the first in memory. What row 0 means on screen is the backend's: on GL it is the bottom row (bottom_up() is true), the same as
// WebGL; on SDL it is the top row. Winding is taken as given, so a pass that flips clip y in its shaders also flips its culling.
// Depth is 0..1 in the window on both, with LEQUAL-style tests; GL's clip z is -w..w, SDL's 0..w.
//
// Threading: one thread, the one that owns the device or context. Handles are plain pointers, valid until destroyed.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace keel::gpu {

// Opaque handles: a backend's objects behind a typed pointer. Null means none.
using Buffer = struct GfxBufferHandle*;
using Texture = struct GfxTextureHandle*;
using Sampler = struct GfxSamplerHandle*;
using Program = struct GfxProgramHandle*;
using Pipeline = struct GfxPipelineHandle*;
using TextureRead = struct GfxTextureReadHandle*;

enum class Backend : std::uint8_t { sdl, gl, pack };  // pack: one a private pack adds, keel/platform/platform.hpp
enum class Stage : std::uint8_t { vertex, fragment };

/** Texture formats. bgra8 is SDL only (a swapchain); GL refuses it. r8, rgba8 and bgra8 are normalised, rgba16f and rgba32f float. */
enum class Format : std::uint8_t { none, rgba8, bgra8, r8, rgba16i, rgba32ui, rgba16f, rgba32f, depth32f };
/** Bytes a texel. */
constexpr int format_bytes(Format f) {
  switch (f) {
    case Format::rgba8: case Format::bgra8: case Format::depth32f: return 4;
    case Format::r8: return 1;
    case Format::rgba16i: case Format::rgba16f: return 8;
    case Format::rgba32ui: case Format::rgba32f: return 16;
    default: return 0;
  }
}

enum TextureUse : unsigned { use_sampled = 1, use_colour_target = 2, use_depth_target = 4 };
struct TextureDesc {
  Format format = Format::rgba8;
  int width = 1, height = 1;
  int layers = 1;      // over 1, or array = true: a 2D array
  bool array = false;  // a 2D array even with one layer (GLSL's sampler2DArray)
  unsigned use = use_sampled;
};
/** One level, one layer: a rectangle of a texture, in its rows. width 0 means the whole texture. */
struct TextureRegion {
  int x = 0, y = 0, layer = 0, width = 0, height = 0;
};

/** Where a begin_read stands. */
enum class ReadStatus : std::uint8_t { pending, ready, failed };

enum class Filter : std::uint8_t { nearest, linear };
enum class Wrap : std::uint8_t { clamp, repeat };
struct SamplerDesc {
  Filter filter = Filter::nearest;
  Wrap wrap = Wrap::clamp;
};

enum class BufferUse : std::uint8_t { vertex, index };
enum class IndexType : std::uint8_t { u16, u32 };

enum class VertexFormat : std::uint8_t { float1, float2, float3, float4, int1, int2, int3, int4, u8norm4 };
/** One attribute: `layout(location = N)` in the vertex shader, read from a bound buffer slot at `offset`. */
struct VertexAttribute {
  int location = 0, slot = 0;
  VertexFormat format = VertexFormat::float1;
  int offset = 0;
};
/** One buffer slot: bytes a vertex (or an instance, when `instanced`). Slots are numbered by position in the list. */
struct VertexLayout {
  int stride = 0;
  bool instanced = false;
};

enum class Topology : std::uint8_t { triangles, triangle_strip };
enum class Cull : std::uint8_t { none, back, front };  // counter-clockwise is the front
/** none: replace. premultiplied: ONE, ONE_MINUS_SRC_ALPHA. alpha: SRC_ALPHA, ONE_MINUS_SRC_ALPHA. additive: ONE, ONE. */
enum class Blend : std::uint8_t { none, premultiplied, alpha, additive };
enum class Compare : std::uint8_t { less, less_equal, equal, greater, greater_equal, always };

struct PipelineDesc {
  Program program = nullptr;
  std::vector<VertexLayout> layouts;
  std::vector<VertexAttribute> attributes;
  Topology topology = Topology::triangles;
  Blend blend = Blend::none;
  Cull cull = Cull::none;
  bool depth_test = false, depth_write = false;
  Compare depth_compare = Compare::less_equal;
  /** The pass's formats. GL doesn't need them; SDL bakes them in, so a pipeline runs only in a pass of the same formats. */
  std::vector<Format> colours;
  Format depth = Format::none;
};

/** One colour target of a pass. `clear` false keeps what's there. An integer target clears to the values as integers. */
struct ColourAttachment {
  Texture texture = nullptr;
  int layer = 0;
  bool clear = false;
  std::array<float, 4> clear_colour{0, 0, 0, 0};
};
struct DepthAttachment {
  Texture texture = nullptr;
  bool clear = false;
  float clear_depth = 1;
  bool store = true;  // false: this pass is the last that reads it
};
struct PassDesc {
  std::vector<ColourAttachment> colours;
  std::optional<DepthAttachment> depth;
};

class Gfx {
 public:
  virtual ~Gfx() = default;

  virtual Backend backend() const = 0;
  /** true when a texture's row 0 is the picture's bottom row (GL), false when it is the top row (SDL). */
  virtual bool bottom_up() const = 0;
  /**
   * What is drawing. GL: GL_RENDERER, under WebGL the unmasked WEBGL_debug_renderer_info string when the browser gives it, then
   * the version. SDL: the driver name.
   */
  virtual std::string renderer() const = 0;

  // ---- resources. Create and destroy anywhere outside a pass; destroying null does nothing.

  /** Contents undefined until update_buffer. Null and a message in `error` on failure, as all create_* here. */
  virtual Buffer create_buffer(BufferUse use, std::size_t bytes, std::string* error = nullptr) = 0;
  virtual void update_buffer(Buffer buffer, const void* data, std::size_t bytes, std::size_t offset = 0) = 0;
  virtual void destroy(Buffer buffer) = 0;

  virtual Texture create_texture(const TextureDesc& desc, std::string* error = nullptr) = 0;
  /**
   * Uploads one layer's rectangle, tightly packed, row 0 first (RGBA8: 4 bytes a texel; RGBA16I: 4 shorts; see format_bytes).
   * Outside any pass. For a 2D array, `region.layer` picks the layer.
   */
  virtual void update_texture(Texture texture, const TextureRegion& region, const void* data) = 0;
  virtual void destroy(Texture texture) = 0;

  virtual Sampler create_sampler(const SamplerDesc& desc, std::string* error = nullptr) = 0;
  virtual void destroy(Sampler sampler) = 0;

  /**
   * Compiles and links GLSL ES 3.00 text: each stage begins `#version 300 es`. GL only: the SDL backend returns null with a message,
   * because its shaders are compiled ahead of time. A compile or link failure returns null, with the driver's log in `error`.
   *
   *   Uniforms: std140 blocks named KeelVertex and KeelFragment, the blocks set_uniforms writes. No loose non-sampler uniforms.
   *     layout(std140) uniform KeelVertex { mat4 uClip; vec3 uEye; } v;
   *   Give each an instance name: GLSL ES wants a block member's name unique across a program's stages.
   *   Samplers: by name (bind_texture), or by slot: their order of declaration in that stage.
   *   Attributes and colour outputs: `layout(location = N)`.
   */
  virtual Program create_program(std::string_view vertex_glsl, std::string_view fragment_glsl, std::string* error = nullptr) = 0;
  /** A keelmesh_* program by its generated names ("keelmesh_mesh_vert", "keelmesh_gbuffer_frag"): the backend's embedded form. */
  virtual Program embedded_program(std::string_view vertex_name, std::string_view fragment_name, std::string* error = nullptr) = 0;
  virtual void destroy(Program program) = 0;

  virtual Pipeline create_pipeline(const PipelineDesc& desc, std::string* error = nullptr) = 0;
  virtual void destroy(Pipeline pipeline) = 0;

  // ---- a frame

  /** Opens the frame's command stream (SDL: a command buffer, unless sdl_use_command_buffer gave one). Uploads may come before it. */
  virtual void begin_frame() = 0;
  /** Submits it. */
  virtual void end_frame() = 0;
  /** Blocks until the GPU has done everything submitted. */
  virtual void finish() = 0;

  virtual void begin_pass(const PassDesc& pass) = 0;
  virtual void end_pass() = 0;

  // ---- inside a pass. Bind the pipeline first: the rest belongs to it.

  virtual void bind_pipeline(Pipeline pipeline) = 0;
  /** The stage's std140 block, whole. Keeps a copy: `data` needn't outlive the call. */
  virtual void set_uniforms(Stage stage, const void* data, std::size_t bytes) = 0;
  /** A sampler of the bound pipeline's program by name, in whichever stages declare it. False if none does. */
  virtual bool bind_texture(std::string_view name, Texture texture, Sampler sampler) = 0;
  /** The same by slot: the sampler's place in the stage's declarations. */
  virtual void bind_texture(Stage stage, int slot, Texture texture, Sampler sampler) = 0;
  virtual void bind_vertex_buffer(int slot, Buffer buffer, std::size_t offset = 0) = 0;
  virtual void bind_index_buffer(Buffer buffer, IndexType type = IndexType::u32, std::size_t offset = 0) = 0;
  /** In the target's rows (top of this file). Lasts until the pass ends. */
  virtual void set_scissor(int x, int y, int width, int height) = 0;
  virtual void draw(int vertices, int instances = 1, int first_vertex = 0) = 0;
  virtual void draw_indexed(int indices, int instances = 1, int first_index = 0) = 0;

  // ---- outside a pass

  /** Copies the whole of src to the whole of dst, of the same size or scaled. */
  virtual void blit(Texture src, Texture dst, bool flip_vertical = false, Filter filter = Filter::nearest) = 0;
  /** GL: the context's own framebuffer, a colour-only target and a blit's destination. Null on SDL. Sized by set_default_target_size. */
  virtual Texture default_target() = 0;
  virtual void set_default_target_size(int width, int height) = 0;
  /**
   * Waits for the GPU and copies a rgba8 or bgra8 colour texture to memory, always R, G, B, A bytes and ALWAYS THE PICTURE'S TOP
   * ROW FIRST: width * 4 bytes a row. `row0_is_bottom` says how this texture was drawn: true for a picture laid out as WebGL's, so
   * the rows are flipped on the way out. A frame in progress is submitted first and a new one opened. False if it can't.
   */
  virtual bool read_rgba8(Texture texture, std::vector<std::uint8_t>& out, bool row0_is_bottom) = 0;
  /** The same, taking the backend's own layout. */
  bool read_rgba8(Texture texture, std::vector<std::uint8_t>& out) { return read_rgba8(texture, out, bottom_up()); }
  /**
   * Starts copying one layer's rectangle of a texture of any format to memory and returns at once, with no flip and no conversion.
   * Several may be in flight. It reads what the texture holds at this call, in the order of the frame's passes: what's drawn into
   * the texture later doesn't reach the read, and the texture may be destroyed straight after. Null and a message on failure: a
   * rectangle outside the texture; on SDL, under sdl_use_command_buffer, because the fence comes from submitting; on GL, bgra8 or
   * default_target(); under WebGL, depth32f, and r8 or rgba16f where the browser's read format isn't the texture's.
   */
  virtual TextureRead begin_read(Texture texture, const TextureRegion& region, std::string* error = nullptr) = 0;
  /**
   * Never waits. ready: `out` holds the rectangle tightly packed, row 0 first, as update_texture takes it. ready and failed end
   * the read, and the handle is gone; pending keeps it. On SDL a read begun inside a frame is pending until end_frame submits it.
   * Under WebGL a fence can't signal inside one browser task, so a read stays pending until the page returns to the event loop.
   */
  virtual ReadStatus poll_read(TextureRead read, std::vector<std::uint8_t>& out) = 0;
  /** Drops a read at any stage; its result is never seen. Null does nothing. Destroying the Gfx drops those left. */
  virtual void cancel_read(TextureRead read) = 0;
};

}  // namespace keel::gpu
