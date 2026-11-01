// gfx_smoke: one real MeshPass frame through each backend, read back to memory: SDL GPU (offscreen, no window), native GL, and
// WebGL2 under emscripten. Build with -DKEEL_BUILD_GPU=ON -DKEEL_BUILD_GFX_SMOKE=ON. See native/README.md.
//
//   gfx_smoke [--out <dir>]     writes <dir>/smoke-<backend>.png; prints the renderer, the programs that compiled and a digest
//
// Under emscripten the same runs in the page, and the result lands in <pre id="keel-result">: lines of text and the PNG as base64.
// Exit status (and "result: ok") means every program compiled, the frame drew, and the picture isn't blank.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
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
  std::vector<std::uint8_t> rgba;
  if (ok) {
    std::string error;
    std::unique_ptr<Gfx> gfx = make_gl_gfx(nullptr, &error);
    ok = gfx != nullptr;
    if (!gfx) line("make_gl_gfx: " + error);
    if (gfx) {
      ok = exercise(*gfx, "webgl2", rgba);
      const int errors = gl_take_errors(*gfx);
      line("webgl2: gl errors " + std::to_string(errors));
      ok = ok && !errors;
    }
  } else {
    line("no WebGL2 context");
  }
  line(ok ? "result: ok" : "result: FAILED");
  const std::string encoded = rgba.empty() ? "" : base64(png(rgba, W, H));
  const std::string all = log_text + "PNG " + encoded + "\n";
  EM_ASM({ const p = document.createElement("pre"); p.id = "keel-result"; p.textContent = UTF8ToString($0); document.body.appendChild(p); }, all.c_str());
  return ok ? 0 : 1;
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
