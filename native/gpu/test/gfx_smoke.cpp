// gfx_smoke: one real MeshPass frame through each backend, read back to memory: SDL GPU (offscreen, no window), native GL, and
// WebGL2 under emscripten. Build with -DKEEL_BUILD_GPU=ON -DKEEL_BUILD_GFX_SMOKE=ON. See native/README.md.
//
//   gfx_smoke [--out <dir>]     writes <dir>/smoke-<backend>.png; prints the renderer, the programs that compiled and a digest
//
// Under emscripten the same runs in the page, and the result lands in <pre id="keel-result">: lines of text and the PNG as base64.
// Exit status (and "result: ok") means every program compiled, the frame drew, the picture isn't blank, and reads and picks that
// don't wait came back right.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "keel/gpu/gfx_gl.hpp"
#include "keel/gpu/mesh_pass.hpp"
#include "keel/look_table.hpp"
#include "keel/mesh.hpp"

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>
#elif defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <dlfcn.h>
#endif
#ifdef KEEL_SMOKE_SDL
#include "keel/gpu/gfx_sdl.hpp"
#endif

namespace {

using namespace keel::gpu;
constexpr int W = 640, H = 360;

// ---------------------------------------------------------------- a PNG, stored without compression

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}
std::uint32_t crc32(const std::uint8_t* p, std::size_t n) {
  std::uint32_t c = 0xffffffffu;
  for (std::size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
  }
  return ~c;
}
void chunk(std::vector<std::uint8_t>& out, const char* type, const std::vector<std::uint8_t>& data) {
  put32(out, static_cast<std::uint32_t>(data.size()));
  const std::size_t at = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  put32(out, crc32(out.data() + at, out.size() - at));
}
std::vector<std::uint8_t> png(const std::vector<std::uint8_t>& rgba, int w, int h) {
  std::vector<std::uint8_t> raw;
  for (int y = 0; y < h; y++) {
    raw.push_back(0);
    raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(y) * w * 4, rgba.begin() + static_cast<std::ptrdiff_t>(y + 1) * w * 4);
  }
  std::vector<std::uint8_t> z = {0x78, 0x01};
  for (std::size_t at = 0; at < raw.size();) {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
    z.push_back(at + n == raw.size() ? 1 : 0);
    z.push_back(static_cast<std::uint8_t>(n)), z.push_back(static_cast<std::uint8_t>(n >> 8));
    z.push_back(static_cast<std::uint8_t>(~n)), z.push_back(static_cast<std::uint8_t>(~n >> 8));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
    at += n;
  }
  std::uint32_t a = 1, b = 0;
  for (std::uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
  put32(z, (b << 16) | a);
  std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}, head;
  put32(head, static_cast<std::uint32_t>(w)), put32(head, static_cast<std::uint32_t>(h));
  head.insert(head.end(), {8, 6, 0, 0, 0});
  chunk(out, "IHDR", head), chunk(out, "IDAT", z), chunk(out, "IEND", {});
  return out;
}

std::uint64_t digest(const std::vector<std::uint8_t>& bytes) {
  std::uint64_t h = 0xcbf29ce484222325ull;
  for (std::uint8_t b : bytes) h = (h ^ b) * 0x100000001b3ull;
  return h;
}

// ---------------------------------------------------------------- a scene: a slab, a boxy car, a post with a lamp, a capsule

LookMesh convert(const keel::LookMesh& m) {
  LookMesh out;
  out.positions = m.positions, out.normals = m.normals, out.attrs = m.attrs, out.bodies = m.bodies, out.indices = m.indices;
  if (m.facade) out.facade = *m.facade;
  return out;
}

keel::RoleLook role(double hue, double chroma, double light, keel::LookFinish finish = keel::LookFinish::matte) {
  keel::RoleLook r;
  r.hue = hue, r.chroma = chroma, r.light = light, r.finish = finish;
  return r;
}

LookSet look_set(const keel::LookTextures& t) {
  LookSet out;
  out.palette = {t.palette.width, t.palette.height, t.palette.rgba};
  out.paints = {t.paints.width, t.paints.height, t.paints.data};
  out.looks = {t.looks.width, t.looks.height, t.looks.data};
  out.places = LookSet::Words{t.places.width, t.places.height, t.places.data};
  out.decals = LookSet::Rgba8{t.decals.width, t.decals.height, t.decals.rgba};
  return out;
}

struct Result {
  std::vector<std::uint8_t> rgba;
  MeshStats stats;
  bool drew = false;
};

Result draw_frame(Gfx& gfx) {
  Result r;
  MeshPass pass(gfx);
  keel::LookTable table;
  keel::LayerPaint paint(4);
  paint[0] = keel::SlotPaint{role(95, 0.08, 0.5)};           // ground
  paint[1] = keel::SlotPaint{role(20, 0.17, 0.55)};          // body
  paint[2] = keel::SlotPaint{role(250, 0.05, 0.3, keel::LookFinish::metal)};  // trim
  paint[3] = keel::SlotPaint{role(85, 0.15, 0.85, keel::LookFinish::glow)};   // lamp
  const int look = table.add(paint);
  pass.set_looks(look_set(table.textures()));

  keel::BakeWorld ground;
  keel::BakeBox slab;
  slab.c = {0, -0.5, 0}, slab.h = {9, 0.5, 9}, slab.mat = 0;
  ground.boxes.push_back(slab);
  keel::BakeWorld thing;
  keel::BakeBox body;
  body.c = {0, 0.6, 0}, body.h = {1, 0.35, 2}, body.mat = 1;
  thing.boxes.push_back(body);
  keel::BakeBox cabin;
  cabin.c = {0, 1.15, -0.2}, cabin.h = {0.8, 0.25, 1}, cabin.mat = 2;
  thing.boxes.push_back(cabin);
  keel::BakeBox post;
  post.c = {2.6, 1.2, 1}, post.h = {0.1, 1.2, 0.1}, post.mat = 2;
  thing.boxes.push_back(post);
  thing.capsules.push_back({{0.9, 0.35, 1.4}, {-0.9, 0.35, 1.4}, 0.28, 2});
  thing.capsules.push_back({{0.9, 0.35, -1.4}, {-0.9, 0.35, -1.4}, 0.28, 2});
  thing.capsules.push_back({{2.6, 2.5, 1}, {2.6, 2.6, 1}, 0.28, 3});
  keel::LookMeshOptions options;
  options.shader_lod = false;
  const int ground_id = pass.set_mesh("ground", convert(keel::look_mesh(ground, options)));
  const int thing_id = pass.set_mesh("thing", convert(keel::look_mesh(thing, options)));

  std::array<float, 32> glow{};
  glow[3] = 1;
  std::array<float, 32 * 4> bloom{};
  bloom[3 * 4] = 1, bloom[3 * 4 + 1] = 0.9f, bloom[3 * 4 + 2] = 0.5f, bloom[3 * 4 + 3] = 1;
  std::vector<MeshDraw> draws(2);
  draws[0].mesh = ground_id, draws[0].look = look;
  draws[1].mesh = thing_id, draws[1].look = look, draws[1].glow = glow, draws[1].bloom = bloom;
  const auto place = keel::mesh_matrix({.yaw = 0.5});
  draws[1].matrix = place;

  MeshStyle style;
  style.clear = std::array<double, 3>{0.55, 0.7, 0.82};
  style.dither = 0.6;
  style.bloom = 4;
  style.lights.push_back({{2.6, 2.4, 1}, 6, 1.5});

  const Projection view = projection_of(PerspShot{{7, 4.5, -8}, {0, 0.8, 0}, 0.8}, W, H, 60);
  const MeshTarget target = pass.picture(W, H);
  gfx.begin_frame();
  r.drew = pass.draw(target, view, draws, style);
  const float volumes[kVolumeFloats] = {-3, 1.2F, 2, 1.1F, static_cast<float>(VolumeKind::smoke), 3, 0.4F, 0, 5, 1};
  r.drew = pass.draw_volumes(target, view, volumes) && r.drew;
  // Particles: eight sparks rising off the lamp, one style with a flat curve and the ramp the palette names.
  const std::array<std::uint8_t, 3> colours[4] = {{255, 120, 40}, {255, 170, 60}, {255, 220, 120}, {255, 250, 220}};
  const std::pair<std::string, std::array<int, 2>> ramps[1] = {{"spark", {0, 4}}};
  pass.set_particle_palette(colours, ramps);
  std::vector<float> styles(36 * 4, 0.f);
  for (int i = 0; i < 32; i++) styles[static_cast<std::size_t>(i * 4)] = 1, styles[static_cast<std::size_t>(i * 4 + 1)] = 0.8f, styles[static_cast<std::size_t>(i * 4 + 2)] = 1;
  styles[32 * 4] = 0.12f, styles[32 * 4 + 1] = 0.2f, styles[32 * 4 + 2] = 0.4f, styles[32 * 4 + 3] = 1;  // size and shade ranges
  std::vector<float> slots;
  for (int i = 0; i < 8; i++) {
    const float s0[16] = {2.3F + 0.9F * (i % 3 - 1.F), 3.1F + 0.2F * static_cast<float>(i), 1.3F + 0.5F * (i % 2 - 0.5F), 0, 0, 0, 0, 20, 0, 0, 0, 0, 0, static_cast<float>(i * 30), 16, 0};
    slots.insert(slots.end(), s0, s0 + 16);
  }
  const std::string ramp_names[1] = {"spark"};
  ParticleFrame frame;
  frame.styles = styles, frame.ramps = ramp_names, frame.slots = slots, frame.count = 8, frame.now = 1;
  ParticleCamera camera;
  camera.center = view.origin, camera.right = view.right, camera.up = view.up, camera.forward = view.forward, camera.pixels_per_metre = view.k;
  camera.width = W, camera.height = H, camera.eye = view.origin, camera.fov = 0.8, camera.near = 0.05, camera.far = 60, camera.contract = true;
  r.drew = pass.draw_particles(target, camera, frame) && r.drew;
  // A sprite, top left of the picture, in front of everything.
  TextureDesc sprite_desc;
  sprite_desc.width = sprite_desc.height = 4;
  Texture sprite = gfx.create_texture(sprite_desc);
  std::vector<std::uint8_t> checks;
  for (int i = 0; i < 16; i++) checks.insert(checks.end(), {static_cast<std::uint8_t>(((i ^ (i / 4)) & 1) ? 240 : 30), 60, 200, 255});
  gfx.update_texture(sprite, {}, checks.data());
  const MeshPass::SpriteDraw sprites[1] = {{sprite, 24, 24, 4, 4, -900}};
  r.drew = pass.draw_sprites(target, sprites) && r.drew;
  gfx.end_frame();
  r.drew = pass.read(target, r.rgba) && r.drew;
  r.stats = pass.stats();
  gfx.destroy(sprite);
  return r;
}

// ---------------------------------------------------------------- the programs

constexpr const char* kPairs[][2] = {{"keelmesh_mesh_vert", "keelmesh_gbuffer_frag"},
                                     {"keelmesh_mesh_vert", "keelmesh_shadow_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_paint_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_cached_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_vertical_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_emission_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_reduce_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_mask_frag"},
                                     {"keelmesh_fullscreen_vert", "keelmesh_bloom_horizontal_frag"},
                                     {"keelmesh_volume_vert", "keelmesh_volume_frag"},
                                     {"keelmesh_particle_vert", "keelmesh_particle_frag"},
                                     {"keelmesh_sprite_vert", "keelmesh_sprite_frag"}};

std::string log_text;
void line(const std::string& text) {
  log_text += text + "\n";
  std::printf("%s\n", text.c_str());
}

/** What a terrain pass leans on and MeshPass doesn't: RGBA16I and RGBA8 array layers uploaded one at a time, a text program, a block, samplers by name, an indexed draw. */
bool layers_check(Gfx& gfx) {
  static const char* vs = R"(#version 300 es
layout(location = 0) in vec2 aCorner;
void main() { gl_Position = vec4(aCorner, 0.0, 1.0); }
)";
  static const char* fs = R"(#version 300 es
precision highp float;
precision highp int;
uniform highp isampler2DArray uShape;
uniform highp sampler2DArray uLook;
layout(std140) uniform KeelFragment { int uLayer; } f;
layout(location = 0) out vec4 outColor;
void main() {
  ivec3 at = ivec3(ivec2(gl_FragCoord.xy), f.uLayer);
  ivec4 s = texelFetch(uShape, at, 0);
  vec4 l = texelFetch(uLook, at, 0);
  outColor = vec4(float(s.x) / 255.0, l.g, float(s.w + 40) / 255.0, 1.0);
}
)";
  std::string error;
  Program program = gfx.create_program(vs, fs, &error);
  if (!program) return line("layers: " + error), false;
  TextureDesc d;
  d.format = Format::rgba16i, d.width = 2, d.height = 2, d.layers = 3;
  Texture shape = gfx.create_texture(d);
  d.format = Format::rgba8;
  Texture look = gfx.create_texture(d);
  for (int layer = 0; layer < 3; layer++) {
    std::int16_t texels[16];
    std::uint8_t colours[16];
    for (int i = 0; i < 16; i++) texels[i] = static_cast<std::int16_t>(i % 4 == 3 ? -30 : layer * 40 + i / 4 * 10), colours[i] = static_cast<std::uint8_t>(layer * 50 + i);
    gfx.update_texture(shape, {0, 0, layer, 2, 2}, texels);
    gfx.update_texture(look, {0, 0, layer, 2, 2}, colours);
  }
  TextureDesc t;
  t.width = t.height = 2, t.use = use_colour_target | use_sampled;
  Texture target = gfx.create_texture(t);
  Sampler nearest = gfx.create_sampler({});
  const float corners[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
  const std::uint32_t indices[6] = {0, 1, 2, 0, 2, 3};
  Buffer vb = gfx.create_buffer(BufferUse::vertex, sizeof corners), ib = gfx.create_buffer(BufferUse::index, sizeof indices);
  gfx.update_buffer(vb, corners, sizeof corners);
  gfx.update_buffer(ib, indices, sizeof indices);
  PipelineDesc p;
  p.program = program, p.layouts = {{8, false}}, p.attributes = {{0, 0, VertexFormat::float2, 0}}, p.colours = {Format::rgba8};
  Pipeline pipeline = gfx.create_pipeline(p, &error);
  const std::int32_t block[4] = {2, 0, 0, 0};
  gfx.begin_frame();
  PassDesc pass;
  pass.colours = {{target, 0, true, {0, 0, 0, 1}}};
  gfx.begin_pass(pass);
  gfx.bind_pipeline(pipeline);
  gfx.set_uniforms(Stage::fragment, block, sizeof block);
  bool ok = gfx.bind_texture("uShape", shape, nearest) && gfx.bind_texture("uLook", look, nearest) && !gfx.bind_texture("uNothing", look, nearest);
  gfx.bind_vertex_buffer(0, vb);
  gfx.bind_index_buffer(ib);
  gfx.draw_indexed(6);
  gfx.end_pass();
  gfx.end_frame();
  std::vector<std::uint8_t> got;
  ok = gfx.read_rgba8(target, got) && ok;
  // Layer 2, top row first: texel (0, 1) then (1, 1), then (0, 0) and (1, 0). Red and green are that texel's; blue is -30 + 40.
  const std::uint8_t want[16] = {100, 109, 10, 255, 110, 113, 10, 255, 80, 101, 10, 255, 90, 105, 10, 255};
  ok = ok && got.size() == 16 && !std::memcmp(got.data(), want, 16);
  std::string seen;
  for (std::uint8_t v : got) seen += std::to_string(v) + " ";
  line(std::string("layers: ") + (ok ? "ok" : "WRONG") + ": " + seen);
  gfx.destroy(pipeline), gfx.destroy(program), gfx.destroy(shape), gfx.destroy(look), gfx.destroy(target), gfx.destroy(nearest), gfx.destroy(vb), gfx.destroy(ib);
  return ok;
}

// ---------------------------------------------------------------- reads and picks that don't wait

constexpr int kPollSeconds = 10;

/** Everything here is asked for in start(), then step() polls without waiting until it has landed: on a page, one step a browser task. */
class AsyncCheck {
 public:
  AsyncCheck(Gfx& gfx, std::string label) : gfx_(gfx), label_(std::move(label)), pass_(std::make_unique<MeshPass>(gfx)) {}

  void start() {
    start_reads();
    start_picks();
    began_ = Clock::now();
  }

  /** True when there's nothing left to wait for. */
  bool step() {
    step_reads();
    for (;;) {
      const auto before = Clock::now();
      MeshPick got;
      const bool landed = pass_->poll_pick(got);
      polls_.push_back(std::chrono::duration<double, std::micro>(Clock::now() - before).count());
      if (!landed) break;
      check_pick(got);
    }
    if (reads_.empty() && landed_ == wanted_.size()) return finish(), true;
    if (Clock::now() - began_ < std::chrono::seconds(kPollSeconds)) return false;
    fail("timed out: " + std::to_string(reads_.size()) + " reads and " + std::to_string(wanted_.size() - landed_) + " picks left");
    return finish(), true;
  }

  bool ok() const { return ok_; }

 private:
  using Clock = std::chrono::steady_clock;
  struct Read {
    std::string name;
    TextureRead read;
    std::vector<std::uint8_t> want;
  };
  struct Want {
    std::string name;
    bool hit;
    int look, draw, part, seam;
  };

  void fail(const std::string& why) {
    ok_ = false;
    line(label_ + ": WRONG: " + why);
  }

  // ---- Gfx

  template <typename T>
  void read_texture(const char* name, Format format, std::initializer_list<T> texels, int layers = 1, int layer = 0) {
    // 3 x 2 texels; the read takes the right two of row 1, so row order and the rectangle both show.
    TextureDesc d;
    d.format = format, d.width = 3, d.height = 2, d.layers = layers;
    Texture t = gfx_.create_texture(d);
    if (!t) return;
    gfx_.update_texture(t, {0, 0, layer, 3, 2}, data(texels));
    const int texel = format_bytes(format);
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data(texels));
    std::string why;
    TextureRead read = gfx_.begin_read(t, {1, 1, layer, 2, 1}, &why);
    if (read) reads_.push_back({name, read, {bytes + 4 * texel, bytes + 6 * texel}});
#ifdef __EMSCRIPTEN__
    else line(label_ + ": read " + name + ": refused here: " + why);
#else
    else fail(std::string("read ") + name + ": " + why);
#endif
    gfx_.destroy(t);  // (The read outlives it.)
  }

  void start_reads() {
    using u8 = std::uint8_t;
    read_texture<u8>("r8", Format::r8, {1, 2, 3, 4, 5, 6});
    read_texture<u8>("rgba8", Format::rgba8, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24});
    read_texture<u8>("rgba8 layer", Format::rgba8, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24}, 3, 2);
    read_texture<std::int16_t>("rgba16i", Format::rgba16i, {1, -2, 3, -4, 5, -6, 7, -8, 9, -10, 11, -12, 300, -300, 301, -301, 3000, -3000, 3001, -32768, 32767, 22, 23, 24});
    read_texture<std::uint32_t>("rgba32ui", Format::rgba32ui, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 70000, 70001, 70002, 0xfffffffeu, 0xffffffffu, 18, 19, 20, 21, 22, 23, 24});
    read_texture<float>("rgba32f", Format::rgba32f, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 1.5F, -2.5F, 0.125F, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    // Half floats, as bits: 1, 2, -1, 0.5.
    read_texture<std::uint16_t>("rgba16f", Format::rgba16f, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x3c00, 0x4000, 0xbc00, 0x3800, 0x3c00, 0x4000, 0xbc00, 0x3800, 0, 0, 0, 0});
    if (gfx_.backend() == Backend::sdl) read_texture<std::uint8_t>("bgra8", Format::bgra8, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24});
#ifndef __EMSCRIPTEN__
    // Depth can't be uploaded: a pass clears it.
    TextureDesc d;
    d.format = Format::depth32f, d.width = 2, d.height = 2, d.use = use_depth_target;
    Texture depth = gfx_.create_texture(d);
    PassDesc clear;
    clear.depth = DepthAttachment{depth, true, 0.25F, true};
    gfx_.begin_frame();
    gfx_.begin_pass(clear);
    gfx_.end_pass();
    gfx_.end_frame();
    const float quarter = 0.25F;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&quarter);
    std::string why;
    TextureRead read = gfx_.begin_read(depth, {1, 1, 0, 1, 1}, &why);
    if (read) reads_.push_back({"depth32f", read, {bytes, bytes + 4}});
    else fail("read depth32f: " + why);
    gfx_.destroy(depth);
#endif
    // Refused, not misread; and a cancelled read leaves the others alone.
    TextureDesc two;
    two.width = two.height = 2;
    Texture small = gfx_.create_texture(two);
    std::string why_not;
    if (gfx_.begin_read(small, {1, 1, 0, 2, 2}, &why_not) || gfx_.begin_read(small, {0, 0, 1, 1, 1}, &why_not)) fail("a read outside the texture was taken");
    gfx_.cancel_read(gfx_.begin_read(small, {}));
    gfx_.cancel_read(nullptr);
    gfx_.destroy(small);
  }

  void step_reads() {
    for (std::size_t i = 0; i < reads_.size();) {
      std::vector<std::uint8_t> got;
      const ReadStatus status = gfx_.poll_read(reads_[i].read, got);
      if (status == ReadStatus::pending) {
        i++;
        continue;
      }
      if (status == ReadStatus::failed || got != reads_[i].want) fail("read " + reads_[i].name + " came back wrong");
      reads_done_++;
      reads_.erase(reads_.begin() + static_cast<std::ptrdiff_t>(i));
    }
  }

  // ---- MeshPass

  struct Quad {
    float x0, y0, x1, y1;
    float part;
  };
  static LookMesh quads(std::initializer_list<Quad> list) {
    LookMesh m;
    std::uint32_t base = 0;
    for (const Quad& q : list) {
      const float corners[4][2] = {{q.x0, q.y0}, {q.x1, q.y0}, {q.x1, q.y1}, {q.x0, q.y1}};
      for (const auto& c : corners) {
        m.positions.insert(m.positions.end(), {c[0], c[1], 0});
        m.normals.insert(m.normals.end(), {0, 0, -1});
        m.attrs.insert(m.attrs.end(), {0, 0, 0, q.part});
        m.bodies.insert(m.bodies.end(), {0.5F, 0.5F, 0.5F});
      }
      m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
      base += 4;
    }
    return m;
  }

  /** Where the point lands in the picture, top row first. */
  std::array<int, 2> pixel(double x, double y) const {
    const auto p = view_.project({x, y, 0});
    return {static_cast<int>(p[0]), static_cast<int>(p[1])};
  }
  void ask(const std::string& name, std::array<int, 2> at, const Want& want) {
    const auto before = Clock::now();
    const std::uint64_t ticket = pass_->request_pick(at[0], at[1]);
    worst_request_ = std::max(worst_request_, std::chrono::duration<double, std::milli>(Clock::now() - before).count());
    if (!ticket) return fail("request_pick refused " + name);
    wanted_.push_back(want);
    wanted_.back().name = name;
  }
  void check_pick(const MeshPick& got) {
    if (landed_ >= wanted_.size()) return fail("a pick nobody asked for");
    const Want& want = wanted_[landed_++];
    char text[160];
    std::snprintf(text, sizeof text, "%s: hit %d look %d draw %d part %d seam %d depth %.3f", want.name.c_str(), got.hit, got.look, got.draw, got.part, got.seam, got.view_depth);
    const bool same = got.ticket == landed_ && !got.failed && got.hit == want.hit && got.look == want.look && got.draw == want.draw && got.part == want.part && got.seam == want.seam;
    // (Every quad lies 10 metres in front of the eye, in the plane z = 0.)
    const bool deep = !want.hit || std::abs(got.view_depth - 10) < 0.01;
    if (!same || !deep) fail(text);
  }

  void start_picks() {
    keel::LookTable table;
    keel::LayerPaint paint(1);
    paint[0] = keel::SlotPaint{role(95, 0.08, 0.5)};
    const int look_a = table.add(paint);
    paint[0] = keel::SlotPaint{role(20, 0.17, 0.55)};
    const int look_b = table.add(paint);
    pass_->set_looks(look_set(table.textures()));
    const int both = pass_->set_mesh("both", quads({{-2, 0.5F, 2, 3, 300}, {-2, -3, 2, -0.5F, 7}}));
    const int solo = pass_->set_mesh("solo", quads({{-1, -1, 1, 1, 5}}));
    const int upper = pass_->set_mesh("upper", quads({{-1, -1, 1, 1, 21}}));
    const int lower = pass_->set_mesh("lower", quads({{-1, -1, 1, 1, 22}}));

    const auto at = [](float x, float y) {
      std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      m[12] = x, m[13] = y;
      return m;
    };
    // Shown: 1, 3, 5, 6, so the G-buffer stores 0, 1, 2, 2. Draw 4 opens seam 9 and is culled, so the seam's id is draw 5's.
    std::vector<MeshDraw> draws(7);
    for (int i : {0, 2, 4}) draws[static_cast<std::size_t>(i)].mesh = solo, draws[static_cast<std::size_t>(i)].matrix = at(1000, 0);
    draws[1].mesh = both, draws[1].look = look_a;
    draws[3].mesh = solo, draws[3].look = look_b, draws[3].matrix = at(-5, 0);
    draws[4].seam = 9;
    draws[5].mesh = upper, draws[5].look = look_a, draws[5].matrix = at(5, 2), draws[5].seam = 9;
    draws[6].mesh = lower, draws[6].look = look_b, draws[6].matrix = at(5, -2), draws[6].seam = 9;
    std::vector<MeshDraw> backwards(draws.rbegin(), draws.rend());
    std::vector<MeshDraw> nothing = {draws[0]};

    MeshStyle style;
    style.clear = std::array<double, 3>{0.2, 0.3, 0.4};
    style.shadows = std::nullopt;
    style.bloom = 0;
    view_ = projection_of(PerspShot{{0, 0, -10}, {0, 0, 0}, 0.8}, W, H, 60);
    const auto small = [](int w, int h) { return projection_of(PerspShot{{0, 0, -10}, {0, 0, 0}, 0.8}, w, h, 60); };

    const std::array<int, 2> up = pixel(0, 2), down = pixel(0, -2), left = pixel(-5, 0), seam_up = pixel(5, 2), seam_down = pixel(5, -2);
    if (up[1] >= H / 2 || down[1] <= H / 2) fail("the view isn't upright, so the row order isn't under test");
    const Want part_up{"", true, look_a, 1, 300, 0}, part_down{"", true, look_a, 1, 7, 0}, alone{"", true, look_b, 3, 5, 0};
    const Want seam_first{"", true, look_a, 5, 21, 9}, seam_second{"", true, look_b, 5, 22, 9}, empty{"", false, -1, -1, -1, 0};

    // Inside a frame, and that frame then draws other sizes and another order: the G-buffer read is evicted, as is the table's meaning.
    MeshTarget target = pass_->picture(W, H);
    gfx_.begin_frame();
    bool drew = pass_->draw(target, view_, draws, style);
    if (pass_->stats().drawn != 4 || pass_->stats().culled != 3) fail("the scene didn't cull as planned");
    ask("in frame, up", up, part_up);
    ask("in frame, down", down, part_down);
    ask("in frame, solo", left, alone);
    ask("in frame, seam first", seam_up, seam_first);
    ask("in frame, seam second", seam_down, seam_second);
    ask("in frame, background", {4, 4}, empty);
    if (gfx_.backend() == Backend::sdl) {
      MeshPick early;
      if (pass_->poll_pick(early)) fail("a pick landed before its frame was submitted");
    }
    drew = pass_->draw(pass_->picture(W / 2, H / 2), small(W / 2, H / 2), backwards, style) && drew;
    drew = pass_->draw(pass_->picture(W / 3, H / 3), small(W / 3, H / 3), backwards, style) && drew;
    gfx_.end_frame();

    // After the frame, and the next frame is another size.
    target = pass_->picture(W, H);
    gfx_.begin_frame();
    drew = pass_->draw(target, view_, draws, style) && drew;
    gfx_.end_frame();
    ask("after frame, up", up, part_up);
    ask("after frame, seam second", seam_down, seam_second);
    gfx_.begin_frame();
    drew = pass_->draw(pass_->picture(W / 2, H / 2), small(W / 2, H / 2), backwards, style) && drew;
    gfx_.end_frame();

    // A target of the backend's own rows: on SDL its top row is row 0, and the G-buffer doesn't care.
    TextureDesc colour;
    colour.width = W, colour.height = H, colour.use = use_colour_target | use_sampled;
    Texture plain_colour = gfx_.create_texture(colour);
    TextureDesc depth = colour;
    depth.format = Format::depth32f, depth.use = use_depth_target;
    Texture plain_depth = gfx_.create_texture(depth);
    MeshTarget plain;
    plain.colour = plain_colour, plain.depth = plain_depth, plain.width = W, plain.height = H;
    gfx_.begin_frame();
    drew = pass_->draw(plain, view_, draws, style) && drew;
    gfx_.end_frame();
    ask("plain target, up", up, part_up);
    ask("plain target, down", down, part_down);

    // Out of the picture: refused. Nothing shown: empty, with no G-buffer to read.
    if (pass_->request_pick(W, 0) || pass_->request_pick(0, -1)) fail("a pick outside the picture was taken");
    gfx_.begin_frame();
    drew = pass_->draw(plain, view_, nothing, style) && drew;
    gfx_.end_frame();
    ask("nothing shown", up, empty);
    // The last draw before any poll has another order, so only a table kept from the request can answer.
    gfx_.begin_frame();
    drew = pass_->draw(plain, view_, backwards, style) && drew;
    gfx_.end_frame();
    if (!drew) fail("a frame didn't draw");
    gfx_.destroy(plain_colour), gfx_.destroy(plain_depth);
    keep_draws_ = std::move(draws);
    plain_style_ = style;
  }

  void finish() {
    std::sort(polls_.begin(), polls_.end());
    char text[220];
    std::snprintf(text, sizeof text, "%s: async: %d reads, %d of %d picks landed, %d polls in %.2f ms: poll median %.2f us, worst %.1f us; slowest request_pick %.3f ms", label_.c_str(), reads_done_, static_cast<int>(landed_),
                  static_cast<int>(wanted_.size()), static_cast<int>(polls_.size()), std::chrono::duration<double, std::milli>(Clock::now() - began_).count(), polls_.empty() ? 0 : polls_[polls_.size() / 2], polls_.empty() ? 0 : polls_.back(), worst_request_);
    line(text);
    // (A blocking poll would sit in the tens of milliseconds of a frame; the median sees through a busy machine's preemptions.)
    if (!polls_.empty() && polls_[polls_.size() / 2] > 1000) fail("poll_pick looks like it waits");
#ifndef __EMSCRIPTEN__
    // One pick straight after a frame with work in it: what a click costs, and whether a poll ever finds the GPU still busy.
    const int big_w = W * 3, big_h = H * 3;
    MeshStyle heavy = plain_style_;
    heavy.shadows = ShadowStyle{};
    MeshTarget big = pass_->picture(big_w, big_h);
    gfx_.begin_frame();
    if (!pass_->draw(big, projection_of(PerspShot{{0, 0, -10}, {0, 0, 0}, 0.8}, big_w, big_h, 60), keep_draws_, heavy)) fail("the big frame didn't draw");
    gfx_.end_frame();
    const auto asked = Clock::now();
    pass_->request_pick(big_w / 2, big_h / 2 - big_h / 4);
    const auto queued = Clock::now();
    MeshPick got;
    int busy = 0;
    while (!pass_->poll_pick(got) && Clock::now() - asked < std::chrono::seconds(kPollSeconds)) busy++;
    if (!got.hit || got.draw != 1 || got.part != 300) fail("the pick after the big frame came back wrong");
    std::snprintf(text, sizeof text, "%s: a pick after a %d x %d frame: request %.3f ms, landed after %d busy polls, %.3f ms", label_.c_str(), big_w, big_h, std::chrono::duration<double, std::milli>(queued - asked).count(), busy,
                  std::chrono::duration<double, std::milli>(Clock::now() - asked).count());
    line(text);
#endif
    // The queue's bound, then leave picks in flight: the pass must drop them on its way out.
    MeshTarget target = pass_->picture(W, H);
    gfx_.begin_frame();
    if (!pass_->draw(target, view_, keep_draws_, plain_style_)) fail("the last frame didn't draw");
    gfx_.end_frame();
    int taken = 0;
    while (taken < 40 && pass_->request_pick(1, 1)) taken++;
    if (taken != 16) fail("the queue took " + std::to_string(taken) + " picks");
    MeshPick none;
    pass_->poll_pick(none);
    pass_.reset();
  }

  Gfx& gfx_;
  std::string label_;
  std::unique_ptr<MeshPass> pass_;
  Projection view_;
  std::vector<MeshDraw> keep_draws_;
  MeshStyle plain_style_;
  std::vector<Read> reads_;
  std::vector<Want> wanted_;
  std::size_t landed_ = 0;
  int reads_done_ = 0;
  std::vector<double> polls_;
  double worst_request_ = 0;
  Clock::time_point began_;
  bool ok_ = true;
};

/** One backend, start to end: true when everything compiled and the picture isn't blank. */
bool exercise(Gfx& gfx, const std::string& label, std::vector<std::uint8_t>& rgba) {
  line(label + ": renderer " + gfx.renderer());
  int linked = 0;
  for (const auto& pair : kPairs) {
    std::string error;
    Program p = gfx.embedded_program(pair[0], pair[1], &error);
    if (p) linked++;
    else line("  " + std::string(pair[0]) + " + " + pair[1] + ": " + error);
    gfx.destroy(p);
  }
  line(label + ": " + std::to_string(linked) + " of " + std::to_string(std::size(kPairs)) + " programs linked");
  if (gfx.backend() == Backend::sdl) {
    std::string error;
    if (gfx.create_program("#version 300 es\n", "#version 300 es\n", &error)) line("  the SDL backend took GLSL text: wrong");
    else line("  create_program refuses text: " + error);
  } else {
    std::string error;
    Program bad = gfx.create_program("#version 300 es\nvoid main() { nonsense; }\n", "#version 300 es\nvoid main() {}\n", &error);
    line(std::string("  a bad shader: ") + (bad ? "ACCEPTED" : "reported: " + error.substr(0, 90)));
    if (bad) linked = -1;
    gfx.destroy(bad);
    if (!layers_check(gfx)) linked = -1;
  }
  Result r = draw_frame(gfx);
  std::size_t lit = 0;
  std::array<int, 4> corner{};
  std::vector<std::uint8_t> seen(1u << 15, 0);
  int colours = 0;
  for (std::size_t i = 0; i + 3 < r.rgba.size(); i += 4) {
    if (r.rgba[i] || r.rgba[i + 1] || r.rgba[i + 2]) lit++;
    const unsigned key = (r.rgba[i] >> 3u) << 10u | (r.rgba[i + 1] >> 3u) << 5u | (r.rgba[i + 2] >> 3u);
    if (!seen[key]) seen[key] = 1, colours++;
  }
  if (!r.rgba.empty())
    for (int c = 0; c < 4; c++) corner[static_cast<std::size_t>(c)] = r.rgba[static_cast<std::size_t>(c)];
  char text[256];
  std::snprintf(text, sizeof text, "%s: drew %d, %d of %d pixels lit, %d colours, top left %d %d %d %d, digest %016llx, stats drawn %d triangles %.0f shadow %.0f bloom px %d", label.c_str(), r.drew ? 1 : 0,
                static_cast<int>(lit), W * H, colours, corner[0], corner[1], corner[2], corner[3], static_cast<unsigned long long>(digest(r.rgba)), r.stats.drawn, r.stats.triangles, r.stats.shadow_triangles, r.stats.bloom_pixels);
  line(text);
  rgba = std::move(r.rgba);
  return r.drew && linked == static_cast<int>(std::size(kPairs)) && colours > 8;
}

#ifndef __EMSCRIPTEN__
bool async_check(Gfx& gfx, const std::string& label) {
  AsyncCheck check(gfx, label);
  check.start();
  while (!check.step()) std::this_thread::yield();
  return check.ok();
}
#endif

void compare(const std::string& label, const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  if (a.size() != b.size() || a.empty()) return line(label + ": nothing to compare");
  std::size_t differ = 0;
  int worst = 0;
  for (std::size_t i = 0; i < a.size(); i += 4) {
    int most = 0;
    for (int c = 0; c < 4; c++) most = std::max(most, std::abs(a[i + static_cast<std::size_t>(c)] - b[i + static_cast<std::size_t>(c)]));
    differ += most > 0;
    worst = std::max(worst, most);
  }
  line(label + ": " + std::to_string(differ) + " of " + std::to_string(W * H) + " pixels differ, worst channel by " + std::to_string(worst));
}

#ifdef __EMSCRIPTEN__
std::string base64(const std::vector<std::uint8_t>& in) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (std::size_t i = 0; i < in.size(); i += 3) {
    const std::uint32_t v = static_cast<std::uint32_t>(in[i]) << 16 | (i + 1 < in.size() ? in[i + 1] << 8 : 0) | (i + 2 < in.size() ? in[i + 2] : 0);
    out += t[v >> 18 & 63], out += t[v >> 12 & 63], out += i + 1 < in.size() ? t[v >> 6 & 63] : '=', out += i + 2 < in.size() ? t[v & 63] : '=';
  }
  return out;
}

/** The page's end: a fence signals only between browser tasks, so the check polls from one task to the next, then says how it went. */
struct Page {
  std::unique_ptr<Gfx> gfx;
  std::unique_ptr<AsyncCheck> check;
  std::vector<std::uint8_t> rgba;
  bool ok = false;
};
Page page;

void page_done() {
  line(page.ok ? "result: ok" : "result: FAILED");
  const std::string encoded = page.rgba.empty() ? "" : base64(png(page.rgba, W, H));
  const std::string all = log_text + "PNG " + encoded + "\n";
  EM_ASM({ const p = document.createElement("pre"); p.id = "keel-result"; p.textContent = UTF8ToString($0); document.body.appendChild(p); }, all.c_str());
}

void page_tick(void*) {
  if (!page.check->step()) return emscripten_async_call(page_tick, nullptr, 1);
  page.ok = page.check->ok() && page.ok;
  page.check.reset();
  const int errors = gl_take_errors(*page.gfx);
  line("webgl2: gl errors " + std::to_string(errors));
  page.ok = page.ok && !errors;
  page_done();
}
#else
bool write_png(const std::string& path, const std::vector<std::uint8_t>& rgba) {
  const std::vector<std::uint8_t> bytes = png(rgba, W, H);
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  std::fwrite(bytes.data(), 1, bytes.size(), f);
  std::fclose(f);
  return true;
}
#endif

}  // namespace

int main(int argc, char** argv) {
#ifdef __EMSCRIPTEN__
  EmscriptenWebGLContextAttributes attrs;
  emscripten_webgl_init_context_attributes(&attrs);
  attrs.majorVersion = 2, attrs.minorVersion = 0, attrs.antialias = false, attrs.alpha = false;
  EM_ASM({ const c = document.createElement("canvas"); c.id = "keel-canvas"; document.body.appendChild(c); });
  const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_create_context("#keel-canvas", &attrs);
  bool ok = context > 0 && emscripten_webgl_make_context_current(context) == EMSCRIPTEN_RESULT_SUCCESS;
  if (ok) {
    std::string error;
    page.gfx = make_gl_gfx(nullptr, &error);
    if (page.gfx) {
      page.ok = exercise(*page.gfx, "webgl2", page.rgba);
      page.check = std::make_unique<AsyncCheck>(*page.gfx, "webgl2");
      page.check->start();
      emscripten_async_call(page_tick, nullptr, 1);
      return 0;
    }
    line("make_gl_gfx: " + error);
  } else {
    line("no WebGL2 context");
  }
  page_done();
  return 1;
#else
  std::string dir = ".";
  std::string only;
  for (int i = 1; i + 1 < argc; i += 2) {
    if (!std::strcmp(argv[i], "--out")) dir = argv[i + 1];
    if (!std::strcmp(argv[i], "--backend")) only = argv[i + 1];
  }
  bool ok = true;
  std::vector<std::uint8_t> sdl_rgba, gl_rgba;
#ifdef KEEL_SMOKE_SDL
  if (only.empty() || only == "sdl") {
    if (!SDL_Init(SDL_INIT_VIDEO)) line(std::string("SDL_Init: ") + SDL_GetError());
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!device) {
      line(std::string("SDL_CreateGPUDevice: ") + SDL_GetError());
      ok = false;
    } else {
      {
        std::unique_ptr<Gfx> gfx = make_sdl_gfx(device);
        ok = exercise(*gfx, "sdl", sdl_rgba) && ok;
        ok = async_check(*gfx, "sdl") && ok;
      }
      SDL_DestroyGPUDevice(device);
      if (!sdl_rgba.empty()) write_png(dir + "/smoke-sdl.png", sdl_rgba);
    }
  }
#endif
#ifdef __APPLE__
  if (only.empty() || only == "gl") {
    const CGLPixelFormatAttribute attributes[] = {kCGLPFAOpenGLProfile, static_cast<CGLPixelFormatAttribute>(kCGLOGLPVersion_GL4_Core), kCGLPFAAccelerated, static_cast<CGLPixelFormatAttribute>(0)};
    CGLPixelFormatObj format = nullptr;
    GLint formats = 0;
    CGLContextObj context = nullptr;
    if (CGLChoosePixelFormat(attributes, &format, &formats) != kCGLNoError || !format || CGLCreateContext(format, nullptr, &context) != kCGLNoError) {
      line("no CGL 4.1 core context");
      ok = false;
    } else {
      CGLSetCurrentContext(context);
      std::string error;
      std::unique_ptr<Gfx> gfx = make_gl_gfx([](const char* name) { return dlsym(RTLD_DEFAULT, name); }, &error);
      if (!gfx) {
        line("make_gl_gfx: " + error);
        ok = false;
      } else {
        ok = exercise(*gfx, "gl", gl_rgba) && ok;
        ok = async_check(*gfx, "gl") && ok;
        const int errors = gl_take_errors(*gfx);
        line("gl: gl errors " + std::to_string(errors));
        ok = ok && !errors;
        gfx.reset();
        if (!gl_rgba.empty()) write_png(dir + "/smoke-gl.png", gl_rgba);
      }
      CGLSetCurrentContext(nullptr);
      CGLDestroyContext(context);
      CGLDestroyPixelFormat(format);
    }
  }
#endif
  if (!sdl_rgba.empty() && !gl_rgba.empty()) compare("sdl against gl", sdl_rgba, gl_rgba);
  line(ok ? "result: ok" : "result: FAILED");
  return ok ? 0 : 1;
#endif
}
