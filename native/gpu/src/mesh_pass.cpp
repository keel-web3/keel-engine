// drawMeshes (@keel-engine/bake draw-mesh.ts) and its bloom (bloom.ts) on keel::gpu::Gfx, step for step. Each block below
// names the TypeScript it ports; the uniforms are set by name exactly where the TypeScript sets them (Uniforms mirrors a
// WebGL program: one value a name, written into whichever stage's std140 block declares it).
//
// WebGL -> Gfx:
//   framebuffers / texture units   render passes / sampler slots in declaration order (gen-shaders.mjs)
//   texSubImage between draws      uploads before the frame's render passes (poses, the bloom table, the weather map)
//   gl.vertexAttrib1f(4, -1)       the facade channel interleaved into the mesh, -1 where a mesh has none
//   scissor (GL, bottom-left)      the same numbers on the G-buffer-side targets (laid out as WebGL's); on a target shown top row
//                                  first (SDL only) it flips
//
// On SDL the embedded shaders flip clip y and remap depth (gen-shaders.mjs) and the reflection is mesh_pass_shaders.cpp. On GL the
// shaders are WebGL's own, with no flip or remap, every target is bottom-up, and the reflection is mesh_pass_gles.cpp.

#include "keel/gpu/mesh_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>

namespace keel::gpu {
namespace {


using detail::kBloomReach;
using detail::kBloomReduce;
using detail::kBloomTile;
using detail::kMeshLights;
using detail::kMeshSlots;
using Bounds = std::array<double, 6>;

constexpr int kVertexFloats = 14;  // position 3, normal 3, attr 4, body 3, facade 1
constexpr double kInf = std::numeric_limits<double>::infinity();

/** JavaScript's Math.round (half up, toward +infinity). */
double js_round(double v) { return std::floor(v + 0.5); }

Bounds empty_bounds() { return {kInf, kInf, kInf, -kInf, -kInf, -kInf}; }

// ---------------------------------------------------------------- draw-bounds.ts

Bounds transformed_bounds(const Bounds& b, const float* m, int offset) {
  Bounds out = empty_bounds();
  const double x = (b[0] + b[3]) * .5, y = (b[1] + b[4]) * .5, z = (b[2] + b[5]) * .5;
  const double hx = (b[3] - b[0]) * .5, hy = (b[4] - b[1]) * .5, hz = (b[5] - b[2]) * .5;
  for (int a = 0; a < 3; a++) {
    const int i = offset + a;
    const double center = m[i] * x + m[i + 4] * y + m[i + 8] * z + m[i + 12];
    const double radius = std::fabs(static_cast<double>(m[i])) * hx + std::fabs(static_cast<double>(m[i + 4])) * hy + std::fabs(static_cast<double>(m[i + 8])) * hz;
    out[a] = center - radius;
    out[a + 3] = center + radius;
  }
  return out;
}

Bounds posed_bounds(const std::map<int, Bounds>& parts, std::span<const float> matrices) {
  Bounds result = empty_bounds();
  for (const auto& [id, b] : parts) {
    if (static_cast<size_t>(id) * 16 + 16 > matrices.size()) continue;  // (the TypeScript reads undefined: NaN, which min/max drop)
    const Bounds p = transformed_bounds(b, matrices.data(), id * 16);
    for (int a = 0; a < 3; a++) result[a] = std::min(result[a], p[a]), result[a + 3] = std::max(result[a + 3], p[a + 3]);
  }
  return result;
}

// ---------------------------------------------------------------- cull.ts

using Planes = std::array<float, 24>;

Planes frustum_of(const Projection& p) {
  const auto& m = p.clip;
  Planes out{};
  auto row = [&](int r) { return std::array<double, 4>{m[r], m[4 + r], m[8 + r], m[12 + r]}; };
  const auto X = row(0), Y = row(1), Z = row(2), Wr = row(3);
  auto set = [&](int i, double a, double b, double c, double d) {
    double l = std::hypot(a, b, c);
    if (!(l != 0)) l = 1;
    out[i * 4] = static_cast<float>(a / l), out[i * 4 + 1] = static_cast<float>(b / l), out[i * 4 + 2] = static_cast<float>(c / l), out[i * 4 + 3] = static_cast<float>(d / l);
  };
  set(0, Wr[0] + X[0], Wr[1] + X[1], Wr[2] + X[2], Wr[3] + X[3]);
  set(1, Wr[0] - X[0], Wr[1] - X[1], Wr[2] - X[2], Wr[3] - X[3]);
  set(2, Wr[0] + Y[0], Wr[1] + Y[1], Wr[2] + Y[2], Wr[3] + Y[3]);
  set(3, Wr[0] - Y[0], Wr[1] - Y[1], Wr[2] - Y[2], Wr[3] - Y[3]);
  set(4, Wr[0] + Z[0], Wr[1] + Z[1], Wr[2] + Z[2], Wr[3] + Z[3]);
  set(5, Wr[0] - Z[0], Wr[1] - Z[1], Wr[2] - Z[2], Wr[3] - Z[3]);
  return out;
}

bool visible(const Planes& planes, const double* lo, const double* hi, const float* m, double pad) {
  const double x = (lo[0] + hi[0]) * 0.5, y = (lo[1] + hi[1]) * 0.5, z = (lo[2] + hi[2]) * 0.5;
  const double hx = (hi[0] - lo[0]) * 0.5, hy = (hi[1] - lo[1]) * 0.5, hz = (hi[2] - lo[2]) * 0.5;
  const double cx = m[0] * x + m[4] * y + m[8] * z + m[12];
  const double cy = m[1] * x + m[5] * y + m[9] * z + m[13];
  const double cz = m[2] * x + m[6] * y + m[10] * z + m[14];
  for (int p = 0; p < 6; p++) {
    const double a = planes[p * 4], b = planes[p * 4 + 1], cc = planes[p * 4 + 2], d = planes[p * 4 + 3] + pad;
    const double radius = std::fabs(a * m[0] + b * m[1] + cc * m[2]) * hx + std::fabs(a * m[4] + b * m[5] + cc * m[6]) * hy + std::fabs(a * m[8] + b * m[9] + cc * m[10]) * hz;
    const double margin = 1e-6 * (1 + std::fabs(cx) + std::fabs(cy) + std::fabs(cz) + radius);
    if (a * cx + b * cy + cc * cz + d + radius < -margin) return false;
  }
  return true;
}

// ---------------------------------------------------------------- mesh-lod.ts

double projected_mesh_error(const Projection& view, const double* lo, const double* hi, const float* model, double error) {
  if (!(error >= 0) || !std::isfinite(error)) return kInf;
  struct R {
    double min, max, error;
  };
  auto range = [&](const Vec3d& axis) {
    double center = 0, radius = 0, scale2 = 0;
    for (int i = 0; i < 3; i++) {
      const double a = axis[0] * model[i * 4] + axis[1] * model[i * 4 + 1] + axis[2] * model[i * 4 + 2];
      center += a * (lo[i] + hi[i]) * .5;
      radius += std::fabs(a) * (hi[i] - lo[i]) * .5;
      scale2 += a * a;
      center += axis[i] * (model[12 + i] - view.origin[i]);
    }
    return R{center - radius, std::fabs(center) + radius, error * std::sqrt(scale2)};
  };
  const R x = range(view.right), y = range(view.up);
  if (!view.persp) return view.k * std::max(x.error, y.error);
  const R z = range(view.forward);
  if (z.min - z.error <= (view.clip_near ? *view.clip_near : .05)) return kInf;
  const double focal = view.height / (2 * view.tan_half_fov);
  return focal * std::max(x.error + x.max * z.error / z.min, y.error + y.max * z.error / z.min) / (z.min - z.error);
}

// ---------------------------------------------------------------- screen-bounds.ts (GL's bottom-left pixels)

std::array<int, 4> screen_bounds(const Projection& view, const double* lo, const double* hi, const float* model, double pad) {
  double left = kInf, bottom = kInf, right = -kInf, top = -kInf;
  const auto& clip = view.clip;
  for (int c = 0; c < 8; c++) {
    const double x = (c & 1 ? hi : lo)[0], y = (c & 2 ? hi : lo)[1], z = (c & 4 ? hi : lo)[2];
    const double wx = model[0] * x + model[4] * y + model[8] * z + model[12];
    const double wy = model[1] * x + model[5] * y + model[9] * z + model[13];
    const double wz = model[2] * x + model[6] * y + model[10] * z + model[14];
    const double w = clip[3] * wx + clip[7] * wy + clip[11] * wz + clip[15];
    if (!(w > 1e-6)) return {0, 0, view.width, view.height};
    const double px = ((clip[0] * wx + clip[4] * wy + clip[8] * wz + clip[12]) / w * .5 + .5) * view.width;
    const double py = ((clip[1] * wx + clip[5] * wy + clip[9] * wz + clip[13]) / w * .5 + .5) * view.height;
    left = std::min(left, px), right = std::max(right, px), bottom = std::min(bottom, py), top = std::max(top, py);
  }
  const double W = view.width, H = view.height;
  left = std::max(0.0, std::min(W, std::floor(left - pad)));
  bottom = std::max(0.0, std::min(H, std::floor(bottom - pad)));
  right = std::max(left, std::min(W, std::ceil(right + pad)));
  top = std::max(bottom, std::min(H, std::ceil(top + pad)));
  return {static_cast<int>(left), static_cast<int>(bottom), static_cast<int>(right - left), static_cast<int>(top - bottom)};
}

// ---------------------------------------------------------------- shadow-view.ts

struct ShadowBox {
  int draw;  // index into the list it came from
  const float* matrix;
  Bounds bounds;
};
struct ShadowFit {
  std::array<float, 16> matrix;
  std::vector<int> casters;  // indices into candidates
};

std::optional<ShadowFit> shadow_view(const std::vector<ShadowBox>& receivers, const std::vector<ShadowBox>& candidates, const Vec3d& sun, int size, bool cull) {
  if (receivers.empty()) return std::nullopt;
  double length = std::hypot(sun[0], sun[1], sun[2]);
  if (!(length != 0)) length = 1;
  const double f[3] = {-sun[0] / length, -sun[1] / length, -sun[2] / length};
  if (f[0] == 0 && f[1] == 0 && f[2] == 0) return std::nullopt;
  const double up[3] = {0, std::fabs(f[1]) > .95 ? 0.0 : 1.0, std::fabs(f[1]) > .95 ? 1.0 : 0.0};
  double r[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
  const double rl = std::hypot(r[0], r[1], r[2]);
  for (double& v : r) v /= rl;
  const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
  const double* axes[3] = {r, u, f};
  auto projected = [&](const ShadowBox& it) {
    std::array<double, 6> out{};
    const auto& b = it.bounds;
    const float* m = it.matrix;
    for (int a = 0; a < 3; a++) {
      const double* axis = axes[a];
      double center = 0, radius = 0;
      for (int j = 0; j < 3; j++) {
        const double v = axis[0] * m[j * 4] + axis[1] * m[j * 4 + 1] + axis[2] * m[j * 4 + 2];
        center += v * (b[j] + b[j + 3]) * .5 + axis[j] * m[12 + j];
        radius += std::fabs(v) * (b[j + 3] - b[j]) * .5;
      }
      out[a] = center - radius, out[a + 3] = center + radius;
    }
    return out;
  };
  double lo[3] = {kInf, kInf, kInf}, hi[3] = {-kInf, -kInf, -kInf};
  for (const auto& rcv : receivers) {
    const auto b = projected(rcv);
    for (int a = 0; a < 3; a++) lo[a] = std::min(lo[a], b[a]), hi[a] = std::max(hi[a], b[a + 3]);
  }
  for (int a = 0; a < 3; a++)
    if (!std::isfinite(lo[a]) || !std::isfinite(hi[a])) return std::nullopt;
  const double pad = .25, px = (hi[0] - lo[0] + 2 * pad) / std::max(1, size - 2) + pad, py = (hi[1] - lo[1] + 2 * pad) / std::max(1, size - 2) + pad;
  ShadowFit fit;
  double front = lo[2];
  for (size_t i = 0; i < candidates.size(); i++) {
    const auto b = projected(candidates[i]);
    const bool overlaps = b[3] >= lo[0] - px && b[0] <= hi[0] + px && b[4] >= lo[1] - py && b[1] <= hi[1] + py && b[2] <= hi[2] + pad;
    if (overlaps) fit.casters.push_back(static_cast<int>(i)), front = std::min(front, b[2]);
  }
  if (!cull) {
    fit.casters.clear();
    for (size_t i = 0; i < candidates.size(); i++) fit.casters.push_back(static_cast<int>(i));
  }
  const double sx = 2 / std::max(.5, hi[0] - lo[0] + 2 * px), sy = 2 / std::max(.5, hi[1] - lo[1] + 2 * py), sz = 1 / std::max(.5, hi[2] - front + 2 * pad);
  const double cx = (lo[0] + hi[0]) * .5, cy = (lo[1] + hi[1]) * .5;
  const double mm[16] = {r[0] * sx, u[0] * sy, f[0] * sz, 0, r[1] * sx, u[1] * sy, f[1] * sz, 0, r[2] * sx, u[2] * sy, f[2] * sz, 0, -cx * sx, -cy * sy, -(front - pad) * sz, 1};
  for (int i = 0; i < 16; i++) fit.matrix[static_cast<size_t>(i)] = static_cast<float>(mm[i]);
  return fit;
}

// ---------------------------------------------------------------- filters.ts filterUniforms

struct FilterUniforms {
  int kind;
  std::array<double, 4> a, b, c;
};
constexpr FilterUniforms kFilterOff{0, {0, 0.5, 1, 0}, {0, 1, -1, 0}, {0, 0, 0, 0}};

double fclamp(double v, double lo, double hi) { return std::isfinite(v) ? std::max(lo, std::min(hi, v)) : lo; }
double entry_of(const std::optional<double>& v) { return js_round(fclamp(v ? *v : -1, -1, 65535)); }

FilterUniforms filter_uniforms(const std::optional<MeshFilter>& filter) {
  if (!filter) return kFilterOff;
  if (filter->kind == MeshFilter::Kind::ghost) {
    const auto& g = filter->ghost;
    return {2,
            {fclamp(g.body.value_or(0.3), 0, 1), fclamp(g.edge.value_or(1), 0, 1), fclamp(g.drain.value_or(0.8), 0, 1), entry_of(g.entry)},
            {0, js_round(fclamp(g.ink.value_or(1), 1, 4)), entry_of(g.ink_entry), 0},
            {fclamp(g.glitch.value_or(2), 0, 16), fclamp(g.rate.value_or(0.7), 0, 8), 0, 0}};
  }
  const auto& c = filter->cel;
  const double bands = js_round(fclamp(c.bands.value_or(3), 2, 8));
  const double hardness = fclamp(c.hardness.value_or(1), 0, 1);
  return {1,
          {bands, fclamp(c.terminator.value_or(0.5), 0.05, 0.95), 1 - hardness, fclamp(c.specular.value_or(0.8), 0, 8)},
          {fclamp(c.rim.value_or(1), 0, 8), js_round(fclamp(c.ink.value_or(1), 1, 4)), entry_of(c.ink_entry), fclamp(c.rim_width.value_or(0.38), 0, 1)},
          {fclamp(c.floor.value_or(0.26), 0, 0.9), fclamp(c.fill.value_or(0), 0, 1), 0, 0}};
}

// ---------------------------------------------------------------- bloom.ts hasBloom

bool has_bloom(std::span<const float> row) {
  for (size_t i = 3; i < std::min(row.size(), static_cast<size_t>(kMeshSlots * 4)); i += 4)
    if (js_round(row[i] * 255.0) > 0) return true;
  return false;
}

// ---------------------------------------------------------------- @keel-engine/particles palette.ts particleSpriteAtlas

/** One row of 8x8 lightness masks ("dot" empty, then spark, puff, flame, drop, leaf): '.' empty, '1'..'9' x of 9. */
std::vector<std::uint8_t> particle_sprite_atlas() {
  static const char* const rows[5][8] = {
      {"...9....", "...9....", "..797...", "99999997", "..797...", "...9....", "...7....", "........"},
      {"..6778..", ".678998.", "56789987", "56788876", "45677765", "34566654", ".345554.", "..3443.."},
      {"...8....", "...9....", "..899...", "..8998..", ".789987.", ".689986.", "..6886..", "...55..."},
      {"...7....", "...8....", "..787...", "..898...", ".78998..", ".68886..", "..565...", "........"},
      {"......78", "....6897", "...6886.", "..5786..", ".5775...", ".565....", ".44.....", "3......."},
  };
  constexpr int C = detail::kSpriteCell, width = 6 * C;
  std::vector<std::uint8_t> data(static_cast<std::size_t>(width * C), 0);
  for (int c = 1; c < 6; c++)
    for (int y = 0; y < C; y++)
      for (int x = 0; x < C; x++) {
        const char ch = rows[c - 1][y][x];
        if (ch != '.') data[static_cast<std::size_t>(y * width + c * C + x)] = static_cast<std::uint8_t>(js_round((ch - '0') / 9.0 * 255));
      }
  return data;
}

}  // namespace

// ---------------------------------------------------------------- a WebGL program's uniforms, as std140 blocks

namespace detail {
struct Uniforms {
  const ShaderReflection* vs = nullptr;
  const ShaderReflection* fs = nullptr;
  std::vector<std::uint8_t> vblock, fblock;
  struct Loc {
    const UniformField* v = nullptr;
    const UniformField* f = nullptr;
  };
  Uniforms() = default;
  /** The tables are the backend's: the embedded set's on SDL, the live set's on GL. */
  Uniforms(bool live, const char* v, const char* f) : vs(live ? gles_mesh_shader(v) : mesh_shader(v)), fs(live ? gles_mesh_shader(f) : mesh_shader(f)) {
    if (vs) vblock.assign(static_cast<size_t>(vs->block_size), 0);
    if (fs) fblock.assign(static_cast<size_t>(fs->block_size), 0);
  }
  static const UniformField* find(const ShaderReflection* s, std::string_view name) {
    if (!s) return nullptr;
    for (int i = 0; i < s->field_count; i++)
      if (name == s->fields[i].name) return &s->fields[i];
    return nullptr;
  }
  Loc loc(std::string_view name) const { return {find(vs, name), find(fs, name)}; }
  int sampler(std::string_view name, bool vertex) const {
    const ShaderReflection* s = vertex ? vs : fs;
    for (int i = 0; s && i < s->sampler_count; i++)
      if (name == s->samplers[i]) return i;
    return -1;
  }
  template <typename T>
  void write(const Loc& l, int element, int component, T value) {
    auto put = [&](const UniformField* f, std::vector<std::uint8_t>& block) {
      if (!f) return;
      if (f->count ? element >= f->count : element > 0) return;
      std::memcpy(block.data() + f->offset + element * f->stride + component * 4, &value, 4);
    };
    put(l.v, vblock);
    put(l.f, fblock);
  }
  // gl.uniform*: floats go as floats (rounded from the double), ints as ints.
  void f(const Loc& l, std::initializer_list<double> v) {
    int i = 0;
    for (double x : v) write(l, 0, i++, static_cast<float>(x));
  }
  void i(const Loc& l, std::initializer_list<int> v) {
    int k = 0;
    for (int x : v) write(l, 0, k++, static_cast<std::int32_t>(x));
  }
  void mat4(const Loc& l, const float* m) {
    // (A mat4 is four vec4 columns: std140's layout is the column-major array as is.)
    for (int c = 0; c < 16; c++) write(l, 0, c, m[c]);
  }
  /** gl.uniform{1,2,3,4}fv over an array: `width` floats an element. */
  void fv(const Loc& l, int width, const float* v, int count) {
    for (int e = 0; e < count; e++)
      for (int c = 0; c < width; c++) write(l, e, c, v[e * width + c]);
  }
  void iv(const Loc& l, int width, const std::int32_t* v, int count) {
    for (int e = 0; e < count; e++)
      for (int c = 0; c < width; c++) write(l, e, c, v[e * width + c]);
  }
  void push(Gfx& gfx) const {
    if (!vblock.empty() && vs->field_count) gfx.set_uniforms(Stage::vertex, vblock.data(), vblock.size());
    if (!fblock.empty() && fs->field_count) gfx.set_uniforms(Stage::fragment, fblock.data(), fblock.size());
  }
};
}  // namespace detail

using detail::Uniforms;

// ---------------------------------------------------------------- GPU state

struct MeshPass::Gpu {
  Gfx* gfx = nullptr;
  bool live = false;  // the GL backend's live shaders and reflection

  explicit Gpu(Gfx& g)
      : gfx(&g), live(g.backend() == Backend::gl), gprog(live, "keelmesh_mesh_vert", "keelmesh_gbuffer_frag"), sprog(live, "keelmesh_mesh_vert", "keelmesh_shadow_frag"),
        cprog(live, "keelmesh_fullscreen_vert", "keelmesh_paint_frag"), bloom_direct(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_frag"),
        bloom_cached(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_cached_frag"), bloom_vertical(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_vertical_frag"),
        bloom_emission(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_emission_frag"), bloom_reduce(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_reduce_frag"),
        bloom_mask(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_mask_frag"), bloom_horizontal(live, "keelmesh_fullscreen_vert", "keelmesh_bloom_horizontal_frag"),
        vprog(live, "keelmesh_volume_vert", "keelmesh_volume_frag"), pprog(live, "keelmesh_particle_vert", "keelmesh_particle_frag") {}

  struct Mesh {
    Buffer vertices = nullptr;
    Buffer indices = nullptr;
    int count = 0;
    double lo[3]{}, hi[3]{};
    Bounds bounds{};
    std::map<int, Bounds> parts;
    bool live = false;
  };
  std::vector<Mesh> meshes;
  std::unordered_map<std::string, int> keys;
  std::vector<int> free_ids;

  // The look table (setLooks), and stand-ins for the samplers a pass declares but never reads.
  Texture palette = nullptr, looks = nullptr, paints = nullptr, places = nullptr, decals = nullptr;
  Texture dummy_float = nullptr, dummy_array = nullptr, dummy_r8 = nullptr;
  Sampler nearest = nullptr, linear = nullptr;

  // Pass 1's G-buffer (createSizeCache(2)): RGBA8, RGBA32UI, RGBA16I, RGBA8 and depth.
  struct GBuffer {
    int w = 0, h = 0;
    Texture ga = nullptr, gb = nullptr, gc = nullptr, gd = nullptr, depth = nullptr;
  };
  std::vector<GBuffer> gbuffers;  // most recent last
  // Picks. The last draw()'s G-buffer and table: index in `shown` (the id the G-buffer stores) -> the caller's draw and its seam.
  struct PickEntry {
    int draw, seam;
  };
  using PickTable = std::vector<PickEntry>;
  enum class PickSource { none, nothing_drawn, gbuffer } pick_source = PickSource::none;
  Texture pick_texture = nullptr;
  int pick_w = 0, pick_h = 0;
  PickTable pick_table;
  std::shared_ptr<const PickTable> pick_shared;  // what requests of this draw() hold, copied at the first of them
  struct Pick {
    MeshPick result;
    TextureRead read = nullptr;  // null: already answered
    std::shared_ptr<const PickTable> table;
  };
  std::deque<Pick> picks;
  std::vector<std::uint8_t> pick_bytes;
  std::uint64_t pick_tickets = 0;
  Texture smap = nullptr;
  int ssize = 0;
  std::vector<std::pair<Texture, int>> poses;  // (texture, rows) pool
  Texture wx_map = nullptr;
  const std::uint8_t* wx_key = nullptr;
  std::uint64_t wx_version = ~0ull;
  int wx_w = 0, wx_h = 0;
  // The target's depth when the caller brings none.
  Texture own_depth = nullptr;
  int own_w = 0, own_h = 0;
  Format own_format = Format::none;

  // Bloom (bloom.ts): its table, and the cached path's targets (createSizeCache(2) each).
  Texture bloom_table = nullptr;
  int bloom_rows = 0;
  struct BloomTargets {
    int w = 0, h = 0;
    Texture emission = nullptr, mask = nullptr, reduced = nullptr, best = nullptr, energy = nullptr;
    int mw = 0, mh = 0, rw = 0, rh = 0;
  };
  std::vector<BloomTargets> bloom_targets;

  // Programs: the uniforms each WebGL program carries.
  Uniforms gprog, sprog, cprog, bloom_direct, bloom_cached, bloom_vertical, bloom_emission, bloom_reduce, bloom_mask, bloom_horizontal, vprog, pprog;

  // Volumes and particles: the quad's corners, the volumes' instances, the particle renderer's own textures.
  Buffer corners = nullptr;
  Buffer volume_buffer = nullptr;
  std::size_t volume_capacity = 0;
  Texture particle_state[4] = {};
  int state_rows = 0;
  Texture particle_styles = nullptr, particle_palette = nullptr, sprites = nullptr;
  std::vector<std::uint8_t> particle_palette_bytes;
  std::map<std::string, std::array<int, 2>> particle_ramps;
  bool particle_palette_dirty = true;

  // Pipelines: fixed ones, and the target-format ones by (colour format, depth format).
  Pipeline shadow_pipe = nullptr, gbuffer_pipe = nullptr, emission_pipe = nullptr, reduce_pipe = nullptr, mask_pipe = nullptr, horizontal_pipe = nullptr;
  struct TargetPipes {
    Format colour, depth;
    Pipeline paint = nullptr, bloom = nullptr, cached = nullptr, vertical = nullptr;
    Pipeline volume = nullptr, particle = nullptr, volume_gl = nullptr, particle_gl = nullptr;
    Pipeline sprite = nullptr;
  };
  Buffer sprite_buffer = nullptr;
  std::size_t sprite_capacity = 0;
  // The picture for picture() / present(), laid out as WebGL's.
  Texture pic_colour = nullptr, pic_depth = nullptr;
  int pic_w = 0, pic_h = 0;
  std::vector<TargetPipes> target_pipes;
  bool broken = false;
  std::map<std::pair<std::string, std::string>, Program> programs;

  /** The two stages' embedded program, once. */
  Program program(const char* vsn, const char* fsn) {
    auto key = std::make_pair(std::string(vsn), std::string(fsn));
    if (auto it = programs.find(key); it != programs.end()) return it->second;
    std::string error;
    Program p = gfx->embedded_program(vsn, fsn, &error);
    if (!p) std::fprintf(stderr, "keel mesh pass: %s + %s: %s\n", vsn, fsn, error.c_str());
    programs[key] = p;
    return p;
  }

  Texture texture(Format fmt, int w, int h, unsigned use, int layers = 1, bool array = false) {
    TextureDesc d;
    d.format = fmt, d.width = std::max(1, w), d.height = std::max(1, h), d.layers = layers, d.array = array, d.use = use;
    std::string error;
    Texture t = gfx->create_texture(d, &error);
    if (!t) std::fprintf(stderr, "keel mesh pass: texture: %s\n", error.c_str());
    return t;
  }
  void release(Texture& t) {
    gfx->destroy(t);
    t = nullptr;
  }
  void release(Buffer& b) {
    gfx->destroy(b);
    b = nullptr;
  }
  Buffer vertex_buffer(std::size_t bytes, BufferUse use = BufferUse::vertex) { return gfx->create_buffer(use, bytes); }

  /** What setMesh, setLooks and a frame hand to the GPU, before any render pass. */
  struct Upload {
    Texture texture = nullptr;
    Buffer buffer = nullptr;
    const void* data = nullptr;
    std::size_t bytes = 0;
    int w = 0, h = 0;
  };
  void upload(const std::vector<Upload>& items) {
    for (const Upload& u : items) {
      if (u.texture) gfx->update_texture(u.texture, {0, 0, 0, u.w, u.h}, u.data);
      else if (u.buffer) gfx->update_buffer(u.buffer, u.data, u.bytes);
    }
  }

  // ---- pipelines

  Pipeline pipeline(const char* vsn, const char* fsn, std::initializer_list<Format> colours, std::optional<Format> depth, bool blend, bool mesh_input, int instanced = 0) {
    Program program_ = program(vsn, fsn);
    if (!program_) return nullptr;
    PipelineDesc pi;
    pi.program = program_;
    if (mesh_input) {
      pi.layouts = {{kVertexFloats * sizeof(float), false}};
      pi.attributes = {{0, 0, VertexFormat::float3, 0}, {1, 0, VertexFormat::float3, 12}, {2, 0, VertexFormat::float4, 24}, {3, 0, VertexFormat::float3, 40}, {4, 0, VertexFormat::float1, 52}};
    }
    // Instanced quads (a TRIANGLE_STRIP of four corners): the volumes (corners, then an instance a volume) and the particles.
    if (instanced) {
      pi.layouts = {{8, false}};
      pi.attributes = {{0, 0, VertexFormat::float2, 0}};
      if (instanced == 2) {
        pi.layouts.push_back({kVolumeFloats * sizeof(float), true});
        pi.attributes.insert(pi.attributes.end(), {{1, 1, VertexFormat::float4, 0}, {2, 1, VertexFormat::float4, 16}, {3, 1, VertexFormat::float2, 32}});
      }
    }
    pi.topology = instanced ? Topology::triangle_strip : Topology::triangles;
    pi.cull = Cull::none;  // gl.disable(gl.CULL_FACE)
    pi.depth_test = pi.depth_write = depth.has_value();
    pi.depth_compare = Compare::less_equal;  // gl.depthFunc(gl.LEQUAL)
    pi.blend = blend ? Blend::premultiplied : Blend::none;  // gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA)
    pi.colours.assign(colours.begin(), colours.end());
    pi.depth = depth.value_or(Format::none);
    std::string error;
    Pipeline p = gfx->create_pipeline(pi, &error);
    if (!p) std::fprintf(stderr, "keel mesh pass: pipeline %s: %s\n", fsn, error.c_str());
    return p;
  }

  bool fixed_pipelines() {
    if (shadow_pipe) return true;
    if (broken) return false;
    const auto D32 = Format::depth32f;
    shadow_pipe = pipeline("keelmesh_mesh_vert", "keelmesh_shadow_frag", {}, D32, false, true);
    gbuffer_pipe = pipeline("keelmesh_mesh_vert", "keelmesh_gbuffer_frag", {Format::rgba8, Format::rgba32ui, Format::rgba16i, Format::rgba8}, D32, false, true);
    emission_pipe = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_emission_frag", {Format::rgba8}, std::nullopt, false, false);
    reduce_pipe = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_reduce_frag", {Format::r8}, std::nullopt, false, false);
    mask_pipe = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_mask_frag", {Format::r8}, std::nullopt, false, false);
    horizontal_pipe = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_horizontal_frag", {Format::rgba8, Format::r8}, std::nullopt, false, false);
    broken = !shadow_pipe || !gbuffer_pipe || !emission_pipe || !reduce_pipe || !mask_pipe || !horizontal_pipe;
    return !broken;
  }

  /** The sprites' pipeline: (ndc x, ndc y, depth, u, v) a vertex, depth tested and written, no blending. */
  Pipeline sprite_pipeline(Format colour, Format depth) {
    Program program_ = program("keelmesh_sprite_vert", "keelmesh_sprite_frag");
    if (!program_) return nullptr;
    PipelineDesc pi;
    pi.program = program_;
    pi.layouts = {{5 * sizeof(float), false}};
    pi.attributes = {{0, 0, VertexFormat::float3, 0}, {1, 0, VertexFormat::float2, 12}};
    pi.depth_test = pi.depth_write = true;
    pi.depth_compare = Compare::less_equal;
    pi.colours = {colour};
    pi.depth = depth;
    std::string error;
    Pipeline p = gfx->create_pipeline(pi, &error);
    if (!p) std::fprintf(stderr, "keel mesh pass: sprite pipeline: %s\n", error.c_str());
    return p;
  }

  TargetPipes* target_pipelines(Format colour, Format depth) {
    for (auto& t : target_pipes)
      if (t.colour == colour && t.depth == depth) return t.paint ? &t : nullptr;
    TargetPipes t{colour, depth};
    t.paint = pipeline("keelmesh_fullscreen_vert", "keelmesh_paint_frag", {colour}, depth, false, false);
    t.bloom = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_frag", {colour}, std::nullopt, true, false);
    t.cached = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_cached_frag", {colour}, std::nullopt, true, false);
    t.vertical = pipeline("keelmesh_fullscreen_vert", "keelmesh_bloom_vertical_frag", {colour}, std::nullopt, true, false);
    t.volume = pipeline("keelmesh_volume_vert", "keelmesh_volume_frag", {colour}, depth, false, false, 2);
    t.particle = pipeline("keelmesh_particle_vert", "keelmesh_particle_frag", {colour}, depth, false, false, 1);
    // (The "_gl" variants exist for SDL's clip flip alone: the live shaders are already WebGL's.)
    t.volume_gl = live ? t.volume : pipeline("keelmesh_volume_gl_vert", "keelmesh_volume_frag", {colour}, depth, false, false, 2);
    t.particle_gl = live ? t.particle : pipeline("keelmesh_particle_gl_vert", "keelmesh_particle_frag", {colour}, depth, false, false, 1);
    t.sprite = sprite_pipeline(colour, depth);
    if (!t.volume || !t.particle || !t.volume_gl || !t.particle_gl || !t.sprite) t.paint = nullptr;
    if (!t.bloom || !t.cached || !t.vertical) t.paint = nullptr;
    target_pipes.push_back(t);
    return t.paint ? &target_pipes.back() : nullptr;
  }

  // ---- size caches

  GBuffer& gbuffer(int w, int h) {
    for (size_t i = 0; i < gbuffers.size(); i++)
      if (gbuffers[i].w == w && gbuffers[i].h == h) {
        GBuffer g = gbuffers[i];
        gbuffers.erase(gbuffers.begin() + static_cast<long>(i));
        gbuffers.push_back(g);
        return gbuffers.back();
      }
    if (gbuffers.size() >= 2) {
      GBuffer& old = gbuffers.front();
      for (Texture* t : {&old.ga, &old.gb, &old.gc, &old.gd, &old.depth}) release(*t);
      gbuffers.erase(gbuffers.begin());
    }
    const unsigned target = use_colour_target | use_sampled;
    GBuffer g{w, h};
    g.ga = texture(Format::rgba8, w, h, target);
    g.gb = texture(Format::rgba32ui, w, h, target);
    g.gc = texture(Format::rgba16i, w, h, target);
    g.gd = texture(Format::rgba8, w, h, target);
    g.depth = texture(Format::depth32f, w, h, use_depth_target);
    gbuffers.push_back(g);
    return gbuffers.back();
  }

  BloomTargets& bloom_targets_for(int w, int h) {
    for (size_t i = 0; i < bloom_targets.size(); i++)
      if (bloom_targets[i].w == w && bloom_targets[i].h == h) {
        BloomTargets b = bloom_targets[i];
        bloom_targets.erase(bloom_targets.begin() + static_cast<long>(i));
        bloom_targets.push_back(b);
        return bloom_targets.back();
      }
    if (bloom_targets.size() >= 2) {
      BloomTargets& old = bloom_targets.front();
      for (Texture* t : {&old.emission, &old.mask, &old.reduced, &old.best, &old.energy}) release(*t);
      bloom_targets.erase(bloom_targets.begin());
    }
    const unsigned target = use_colour_target | use_sampled;
    BloomTargets b{w, h};
    b.mw = (w + kBloomTile - 1) / kBloomTile, b.mh = (h + kBloomTile - 1) / kBloomTile;
    b.rw = (w + kBloomReduce - 1) / kBloomReduce, b.rh = (h + kBloomReduce - 1) / kBloomReduce;
    b.emission = texture(Format::rgba8, w, h, target);
    b.mask = texture(Format::r8, b.mw, b.mh, target);
    b.reduced = texture(Format::r8, b.rw, b.rh, target);
    b.best = texture(Format::rgba8, w, h, target);
    b.energy = texture(Format::r8, w, h, target);
    bloom_targets.push_back(b);
    return bloom_targets.back();
  }

  struct Bind {
    Texture texture;
    Sampler sampler;
  };
  Bind bind(Texture t, bool linear_filter = false) const { return {t, linear_filter ? linear : nearest}; }
};

// ---------------------------------------------------------------- setup

MeshPass::MeshPass(Gfx& gfx) : g_(new Gpu(gfx)) {
  g_->nearest = gfx.create_sampler({Filter::nearest, Wrap::clamp});
  g_->linear = gfx.create_sampler({Filter::linear, Wrap::clamp});
  g_->dummy_float = g_->texture(Format::rgba32f, 4, 1, use_sampled);
  g_->dummy_array = g_->texture(Format::rgba8, 1, 1, use_sampled, 1, true);
  g_->dummy_r8 = g_->texture(Format::rgba8, 1, 1, use_sampled);
  const float zeros[16] = {};
  const std::uint8_t zero4[4] = {};
  // The instanced quad's corners (gpu.ts, sprites.ts: [0, 0, 1, 0, 0, 1, 1, 1]) and the particle sprites (palette.ts).
  static const float quad[8] = {0, 0, 1, 0, 0, 1, 1, 1};
  g_->corners = g_->vertex_buffer(sizeof quad);
  const std::vector<std::uint8_t> atlas = particle_sprite_atlas();
  g_->sprites = g_->texture(Format::r8, 6 * detail::kSpriteCell, detail::kSpriteCell, use_sampled);
  g_->upload({{g_->dummy_float, nullptr, zeros, sizeof zeros, 4, 1}, {g_->dummy_r8, nullptr, zero4, 4, 1, 1}, {g_->dummy_array, nullptr, zero4, 4, 1, 1}, {nullptr, g_->corners, quad, sizeof quad},
              {g_->sprites, nullptr, atlas.data(), atlas.size(), 6 * detail::kSpriteCell, detail::kSpriteCell}});
}

MeshPass::~MeshPass() {
  Gpu& g = *g_;
  for (Gpu::Pick& p : g.picks) g.gfx->cancel_read(p.read);
  g.gfx->finish();
  for (auto& m : g.meshes) {
    g.gfx->destroy(m.vertices);
    g.gfx->destroy(m.indices);
  }
  for (Texture* t : {&g.palette, &g.looks, &g.paints, &g.places, &g.decals, &g.dummy_float, &g.dummy_array, &g.dummy_r8, &g.smap, &g.wx_map, &g.own_depth, &g.bloom_table})
    g.release(*t);
  for (auto& b : g.gbuffers)
    for (Texture* t : {&b.ga, &b.gb, &b.gc, &b.gd, &b.depth}) g.release(*t);
  for (auto& b : g.bloom_targets)
    for (Texture* t : {&b.emission, &b.mask, &b.reduced, &b.best, &b.energy}) g.release(*t);
  for (auto& p : g.poses) g.release(p.first);
  for (Texture* t : {&g.particle_state[0], &g.particle_state[1], &g.particle_state[2], &g.particle_state[3], &g.particle_styles, &g.particle_palette, &g.sprites, &g.pic_colour, &g.pic_depth})
    g.release(*t);
  for (Buffer b : {g.corners, g.volume_buffer, g.sprite_buffer}) g.gfx->destroy(b);
  for (Pipeline p : {g.shadow_pipe, g.gbuffer_pipe, g.emission_pipe, g.reduce_pipe, g.mask_pipe, g.horizontal_pipe}) g.gfx->destroy(p);
  for (auto& t : g.target_pipes) {
    for (Pipeline p : {t.paint, t.bloom, t.cached, t.vertical, t.volume, t.particle, t.sprite}) g.gfx->destroy(p);
    if (!g.live)
      for (Pipeline p : {t.volume_gl, t.particle_gl}) g.gfx->destroy(p);
  }
  for (auto& [key, p] : g.programs) g.gfx->destroy(p);
  g.gfx->destroy(g.nearest);
  g.gfx->destroy(g.linear);
  delete g_;
}

int MeshPass::mesh_id(std::string_view key) const {
  auto it = g_->keys.find(std::string(key));
  return it == g_->keys.end() ? -1 : it->second;
}

void MeshPass::remove_mesh(std::string_view key) {
  Gpu& g = *g_;
  auto it = g.keys.find(std::string(key));
  if (it == g.keys.end()) return;
  Gpu::Mesh& m = g.meshes[static_cast<size_t>(it->second)];
  g.gfx->destroy(m.vertices);
  g.gfx->destroy(m.indices);
  m = Gpu::Mesh{};
  g.free_ids.push_back(it->second);
  g.keys.erase(it);
  stats_.meshes = static_cast<int>(g.keys.size());
}

int MeshPass::set_mesh(std::string_view key, const LookMesh& mesh) {
  Gpu& g = *g_;
  // draw-mesh.ts setMesh: the old one goes first; an empty mesh is a removal.
  const int had = mesh_id(key);
  if (had >= 0) {
    Gpu::Mesh& m = g.meshes[static_cast<size_t>(had)];
    g.gfx->destroy(m.vertices);
    g.gfx->destroy(m.indices);
    m = Gpu::Mesh{};
  }
  const size_t n = mesh.positions.size() / 3;
  if (!n || mesh.indices.empty()) {
    if (had >= 0) g.free_ids.push_back(had), g.keys.erase(std::string(key));
    stats_.meshes = static_cast<int>(g.keys.size());
    return -1;
  }
  Gpu::Mesh m;
  std::vector<float> v(n * kVertexFloats);
  for (int a = 0; a < 3; a++) m.lo[a] = kInf, m.hi[a] = -kInf;
  for (size_t i = 0; i < n; i++) {
    float* o = &v[i * kVertexFloats];
    for (int a = 0; a < 3; a++) {
      o[a] = mesh.positions[i * 3 + a];
      o[3 + a] = i * 3 + a < mesh.normals.size() ? mesh.normals[i * 3 + a] : 0;
      o[10 + a] = i * 3 + a < mesh.bodies.size() ? mesh.bodies[i * 3 + a] : 0;
      const double q = mesh.positions[i * 3 + a];
      if (q < m.lo[a]) m.lo[a] = q;
      if (q > m.hi[a]) m.hi[a] = q;
    }
    for (int a = 0; a < 4; a++) o[6 + a] = i * 4 + a < mesh.attrs.size() ? mesh.attrs[i * 4 + a] : 0;
    o[13] = mesh.facade.empty() ? -1.0f : mesh.facade[i];
    // (draw-bounds.ts partBounds: rest bounds per part, by the attr's rounded part id.)
    const int id = static_cast<int>(js_round(o[9]));
    auto [it, fresh] = m.parts.try_emplace(id, empty_bounds());
    for (int a = 0; a < 3; a++) {
      const double p = mesh.positions[i * 3 + a];
      it->second[a] = std::min(it->second[a], p), it->second[a + 3] = std::max(it->second[a + 3], p);
    }
  }
  m.bounds = {m.lo[0], m.lo[1], m.lo[2], m.hi[0], m.hi[1], m.hi[2]};
  m.count = static_cast<int>(mesh.indices.size());
  m.vertices = g.vertex_buffer(v.size() * sizeof(float));
  m.indices = g.vertex_buffer(mesh.indices.size() * 4, BufferUse::index);
  g.upload({{nullptr, m.vertices, v.data(), v.size() * sizeof(float)}, {nullptr, m.indices, mesh.indices.data(), mesh.indices.size() * 4}});
  m.live = true;
  int id = had;
  if (id < 0) {
    if (!g.free_ids.empty()) id = g.free_ids.back(), g.free_ids.pop_back();
    else id = static_cast<int>(g.meshes.size()), g.meshes.emplace_back();
    g.keys[std::string(key)] = id;
  }
  g.meshes[static_cast<size_t>(id)] = std::move(m);
  stats_.meshes = static_cast<int>(g.keys.size());
  return id;
}

void MeshPass::set_looks(const LookSet& L) {
  // sprites.ts setLooks: the palette RGBA8; looks, paints, places RGBA32UI; decals RGBA8 (no decals: one place, one texel of nothing).
  Gpu& g = *g_;
  for (Texture* t : {&g.palette, &g.looks, &g.paints, &g.places, &g.decals}) g.release(*t);
  static const std::vector<std::uint32_t> no_places(16, 0);
  static const std::vector<std::uint8_t> no_decal(4, 0);
  const auto places_w = L.places ? L.places->width : 4, places_h = L.places ? L.places->height : 1;
  const auto& places = L.places ? L.places->data : no_places;
  const auto decals_w = L.decals ? L.decals->width : 1, decals_h = L.decals ? L.decals->height : 1;
  const auto& decals = L.decals ? L.decals->rgba : no_decal;
  g.palette = g.texture(Format::rgba8, L.palette.width, L.palette.height, use_sampled);
  g.looks = g.texture(Format::rgba32ui, L.looks.width, L.looks.height, use_sampled);
  g.paints = g.texture(Format::rgba32ui, L.paints.width, L.paints.height, use_sampled);
  g.places = g.texture(Format::rgba32ui, places_w, places_h, use_sampled);
  g.decals = g.texture(Format::rgba8, decals_w, decals_h, use_sampled);
  auto bytes = [](int w, int h, int texel) { return static_cast<std::size_t>(w * h * texel); };
  g.upload({
      {g.palette, nullptr, L.palette.rgba.data(), bytes(L.palette.width, L.palette.height, 4), L.palette.width, L.palette.height},
      {g.looks, nullptr, L.looks.data.data(), bytes(L.looks.width, L.looks.height, 16), L.looks.width, L.looks.height},
      {g.paints, nullptr, L.paints.data.data(), bytes(L.paints.width, L.paints.height, 16), L.paints.width, L.paints.height},
      {g.places, nullptr, places.data(), bytes(places_w, places_h, 16), places_w, places_h},
      {g.decals, nullptr, decals.data(), bytes(decals_w, decals_h, 4), decals_w, decals_h},
  });
}

// ---------------------------------------------------------------- drawMeshes

bool MeshPass::draw(const MeshTarget& target, const MeshView& view, std::span<const MeshDraw> input, const MeshStyle& style) {
  Gpu& g = *g_;
  g.pick_source = Gpu::PickSource::none;
  g.pick_shared = nullptr;
  const int W = target.width, H = target.height;
  if (!target.colour || W < 1 || H < 1) return false;
  if (!g.fixed_pipelines()) return false;
  Gfx& gfx = *g.gfx;
  const bool bottom_up = target.bottom_up || gfx.bottom_up();
  Gpu::TargetPipes* tp = g.target_pipelines(target.format, target.depth ? target.depth_format : Format::depth32f);
  if (!tp) return false;
  if (!g.palette || !g.looks || !g.paints) {
    std::fprintf(stderr, "keel mesh pass: set_looks first.\n");
    return false;
  }
  // One projection either way: a pixel view resolves to the orthographic one with the range it always had.
  const auto* pv = std::get_if<PixelView>(&view);
  const Projection proj = pv ? projection_of(shot_of_view(*pv), W, H, std::max(W, H) / pv->pixels_per_metre * 4) : std::get<Projection>(view);
  const bool persp = proj.persp;
  const double view_yaw = pv ? pv->yaw : std::atan2(proj.forward[0], proj.forward[2]);
  auto mesh_of = [&](int id) -> const Gpu::Mesh* {
    if (id < 0 || static_cast<size_t>(id) >= g.meshes.size() || !g.meshes[static_cast<size_t>(id)].live) return nullptr;
    return &g.meshes[static_cast<size_t>(id)];
  };
  // Animated bounds from the cached per-part boxes, once per draw.
  struct Box {
    double lo[3], hi[3];
    Bounds bounds;
  };
  std::unordered_map<const MeshDraw*, Box> posed;
  auto bounds_for = [&](const MeshDraw& d) -> Box {
    const Gpu::Mesh* m = mesh_of(d.mesh);
    if (d.parts.size() < 16) return Box{{m->lo[0], m->lo[1], m->lo[2]}, {m->hi[0], m->hi[1], m->hi[2]}, m->bounds};
    auto it = posed.find(&d);
    if (it != posed.end()) return it->second;
    const Bounds b = posed_bounds(m->parts, d.parts);
    Box box{{b[0], b[1], b[2]}, {b[3], b[4], b[5]}, b};
    posed.emplace(&d, box);
    return box;
  };
  std::vector<const MeshDraw*> submitted, shown;
  for (const MeshDraw& d : input) {
    const Gpu::Mesh* m = mesh_of(d.mesh);
    if (m && m->count > 0 && d.fade > 0 && (d.range ? (*d.range)[1] : 1) > 0) submitted.push_back(&d);
  }
  if (style.cull) {
    const Planes planes = frustum_of(proj);
    for (const MeshDraw* d : submitted) {
      const Box b = bounds_for(*d);
      const float* M = d->matrix.data();
      const double pad = d->lod ? d->lod->error * std::sqrt(static_cast<double>(M[0]) * M[0] + static_cast<double>(M[1]) * M[1] + static_cast<double>(M[2]) * M[2] +
                                                           static_cast<double>(M[4]) * M[4] + static_cast<double>(M[5]) * M[5] + static_cast<double>(M[6]) * M[6] +
                                                           static_cast<double>(M[8]) * M[8] + static_cast<double>(M[9]) * M[9] + static_cast<double>(M[10]) * M[10])
                                : 0;
      if (visible(planes, b.lo, b.hi, M, pad)) shown.push_back(d);
    }
  } else {
    shown = submitted;
  }
  stats_.drawn = static_cast<int>(shown.size());
  stats_.culled = static_cast<int>(input.size() - shown.size());
  stats_.reduced = 0;
  // (No visible geometry: no resolve and no bloom -- only an explicit clear.)
  g.pick_w = W, g.pick_h = H;
  if (shown.empty()) {
    g.pick_source = Gpu::PickSource::nothing_drawn;
    stats_.triangles = stats_.shadow_triangles = 0;
    stats_.shadow_drawn = stats_.bloom_pixels = 0;
    if (style.clear) {
      PassDesc pd;
      pd.colours = {{target.colour, 0, true, {static_cast<float>((*style.clear)[0]), static_cast<float>((*style.clear)[1]), static_cast<float>((*style.clear)[2]), static_cast<float>(style.clear_alpha)}}};
      if (target.depth) pd.depth = DepthAttachment{target.depth, true, 1, true};
      gfx.begin_pass(pd);
      gfx.end_pass();
    }
    return true;
  }
  // Level of detail: a draw's prebuilt replacement below a quarter pixel of projected error.
  std::vector<MeshDraw> lod_draws;
  std::vector<const MeshDraw*> draws = shown;
  bool any_lod = false;
  for (const MeshDraw* d : shown) any_lod = any_lod || d->lod;
  if (style.lod && any_lod) {
    lod_draws.reserve(shown.size());
    for (size_t i = 0; i < shown.size(); i++) {
      const MeshDraw* d = shown[i];
      if (!d->lod || !d->parts.empty() || d->range || !mesh_of(d->lod->mesh)) continue;
      const Gpu::Mesh* m = mesh_of(d->mesh);
      if (!m || !(projected_mesh_error(proj, m->lo, m->hi, d->matrix.data(), d->lod->error) < .25)) continue;
      stats_.reduced++;
      lod_draws.push_back(*d);
      lod_draws.back().mesh = d->lod->mesh;
      draws[i] = nullptr;  // (patched below, once lod_draws stops moving)
    }
    size_t k = 0;
    for (auto& d : draws)
      if (!d) d = &lod_draws[k++];
  }

  const double screen = style.screen.value_or(4), dither = style.dither.value_or(0.9), outline = style.outline.value_or(3);
  const double ambient = style.ambient.value_or(0.16), gap = style.gap.value_or(0.06);
  Gpu::GBuffer& M = g.gbuffer(W, H);
  const Vec3d& right = proj.right;
  const Vec3d& up = proj.up;
  const Vec3d& forward = proj.forward;
  const Vec3d& ctr = proj.origin;
  const double k = proj.k, range = proj.depth_range;
  // (The sun over the viewer's left shoulder, as a bake's -- or the style's, in the world.)
  const Vec3d s0 = style.sun ? *style.sun : default_mesh_sun(proj, view_yaw);
  double sl = std::hypot(s0[0], s0[1], s0[2]);
  if (!(sl != 0)) sl = 1;
  // The sun's pass: the meshes as the sun sees them, depth only.
  const std::optional<ShadowStyle>& sh = style.shadows;
  const double shadow_k = sh ? std::max(0.0, std::min(1.0, sh->strength.value_or(0.75))) : 0;
  const int size = static_cast<int>(std::max(256.0, std::min(4096.0, sh && sh->size ? *sh->size : 1024)));
  std::optional<ShadowFit> shadow;
  std::vector<ShadowBox> shown_boxes, submitted_boxes;
  if (shadow_k > 0) {
    for (size_t i = 0; i < shown.size(); i++) {
      const auto b = bounds_for(*shown[i]).bounds;
      if (sh->reach) {
        // (Nearest a box's sphere comes to the origin. Rotation and scale barely matter to this; the matrix's translation and the box's size do.)
        const float* m = shown[i]->matrix.data();
        double d2 = 0, r2 = 0;
        for (int a = 0; a < 3; a++) {
          const double c = m[12 + a] + m[a] * (b[0] + b[3]) * .5 + m[4 + a] * (b[1] + b[4]) * .5 + m[8 + a] * (b[2] + b[5]) * .5 - proj.origin[static_cast<size_t>(a)];
          d2 += c * c, r2 += (b[a + 3] - b[a]) * (b[a + 3] - b[a]) * .25;
        }
        if (std::sqrt(d2) - std::sqrt(r2) > *sh->reach) continue;
      }
      shown_boxes.push_back({static_cast<int>(i), shown[i]->matrix.data(), b});
    }
    for (size_t i = 0; i < submitted.size(); i++) submitted_boxes.push_back({static_cast<int>(i), submitted[i]->matrix.data(), bounds_for(*submitted[i]).bounds});
    shadow = shadow_view(shown_boxes, submitted_boxes, s0, size, !sh || sh->cull);
  }
  stats_.shadow_drawn = shadow ? static_cast<int>(shadow->casters.size()) : 0;
  stats_.shadow_triangles = 0;

  // ---- the frame's uploads, before any render pass: poses (one texture each), the bloom table, the weather map.
  std::vector<Gpu::Upload> uploads;
  std::unordered_map<const float*, Texture> pose_tex;
  size_t pose_next = 0;
  auto pose_for = [&](const MeshDraw& d) {
    auto it = pose_tex.find(d.parts.data());
    if (it != pose_tex.end()) return it->second;
    const int rows = static_cast<int>(d.parts.size() / 16);
    if (pose_next >= g.poses.size()) g.poses.emplace_back(nullptr, 0);
    auto& slot = g.poses[pose_next++];
    if (!slot.first || slot.second < rows) {
      g.release(slot.first);
      slot.second = std::max(64, rows * 2);
      slot.first = g.texture(Format::rgba32f, 4, slot.second, use_sampled);
    }
    uploads.push_back({slot.first, nullptr, d.parts.data(), static_cast<std::size_t>(rows * 64), 4, rows});
    pose_tex.emplace(d.parts.data(), slot.first);
    return slot.first;
  };
  if (shadow)
    for (int c : shadow->casters)
      if (submitted[static_cast<size_t>(c)]->parts.size() >= 16) pose_for(*submitted[static_cast<size_t>(c)]);
  for (const MeshDraw* d : draws)
    if (d->parts.size() >= 16) pose_for(*d);
  // (The bloom table: a row a draw, a texel a slot -- bloom.ts draw.)
  const double reach = style.bloom.value_or(3);
  bool blooming = false;
  for (const MeshDraw* d : draws) blooming = blooming || has_bloom(d->bloom);
  std::vector<std::uint8_t> bloom_data;
  const int nrows = static_cast<int>(draws.size());
  if (reach > 0 && blooming) {
    bloom_data.assign(static_cast<size_t>(nrows) * kMeshSlots * 4, 0);
    for (int i = 0; i < nrows; i++) {
      const auto row = draws[static_cast<size_t>(i)]->bloom;
      for (int s = 0; s < kMeshSlots && static_cast<size_t>(s * 4 + 3) < row.size(); s++)
        for (int c = 0; c < 4; c++)
          bloom_data[static_cast<size_t>((i * kMeshSlots + s) * 4 + c)] = static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, js_round(row[static_cast<size_t>(s * 4 + c)] * 255.0))));
    }
    if (!g.bloom_table || g.bloom_rows < nrows) {
      g.release(g.bloom_table);
      g.bloom_rows = std::max(nrows, 16);
      g.bloom_table = g.texture(Format::rgba8, kMeshSlots, g.bloom_rows, use_sampled);
    }
    uploads.push_back({g.bloom_table, nullptr, bloom_data.data(), static_cast<std::size_t>(bloom_data.size()), kMeshSlots, nrows});
  }
  const auto& wx = style.weather;
  if (wx && wx->map && (wx->map->data.data() != g.wx_key || wx->map->version != g.wx_version)) {
    if (!g.wx_map || g.wx_w != wx->map->width || g.wx_h != wx->map->height) {
      g.release(g.wx_map);
      g.wx_map = g.texture(Format::rgba8, wx->map->width, wx->map->height, use_sampled);
      g.wx_w = wx->map->width, g.wx_h = wx->map->height;
    }
    uploads.push_back({g.wx_map, nullptr, wx->map->data.data(), static_cast<std::size_t>(wx->map->width * wx->map->height * 4), wx->map->width, wx->map->height});
    g.wx_key = wx->map->data.data(), g.wx_version = wx->map->version;
  }
  g.upload(uploads);

  auto bind_mesh = [&](const Gpu::Mesh& m) {
    gfx.bind_vertex_buffer(0, m.vertices);
    gfx.bind_index_buffer(m.indices);
  };
  auto draw_range = [&](const MeshDraw& d, const Gpu::Mesh& m) {
    // (A range draws that stretch of the indices only: a level's prefix, or a fading delta.)
    const int off = d.range ? (*d.range)[0] : 0, cnt = d.range ? (*d.range)[1] : m.count;
    const int count = std::max(0, std::min(cnt, m.count - off));
    if (count > 0) gfx.draw_indexed(count, 1, off);
    return count;
  };

  // ---- the sun's pass
  std::array<float, 16> sun_mat{};
  if (shadow) {
    sun_mat = shadow->matrix;
    if (!g.smap || g.ssize != size) {
      g.release(g.smap);
      g.smap = g.texture(Format::depth32f, size, size, use_depth_target | use_sampled);
      g.ssize = size;
    }
    PassDesc pd;
    pd.depth = DepthAttachment{g.smap, true, 1, true};
    gfx.begin_pass(pd);
    gfx.bind_pipeline(g.shadow_pipe);
    Uniforms& S = g.sprog;
    const auto shadow_pass = S.loc("uShadowPass"), shadow_mat = S.loc("uShadowMat"), model = S.loc("uModel"), posed_loc = S.loc("uPosed");
    S.i(shadow_pass, {1});
    S.mat4(shadow_mat, sun_mat.data());
    for (int c : shadow->casters) {
      const MeshDraw& d = *submitted[static_cast<size_t>(c)];
      const Gpu::Mesh* m = mesh_of(d.mesh);
      if (!m || d.fade <= 0) continue;
      S.mat4(model, d.matrix.data());
      Gpu::Bind parts = g.bind(g.dummy_float);
      if (d.parts.size() >= 16) parts.texture = pose_tex[d.parts.data()], S.i(posed_loc, {1});
      else S.i(posed_loc, {0});
      gfx.bind_texture(Stage::vertex, 0, parts.texture, parts.sampler);
      S.push(gfx);
      bind_mesh(*m);
      stats_.shadow_triangles += draw_range(d, *m) / 3.0;
    }
    gfx.end_pass();
  }

  // ---- pass 1: the G-buffer
  {
    PassDesc pd;
    for (Texture t : {M.ga, M.gb, M.gc, M.gd}) pd.colours.push_back({t, 0, true, {0, 0, 0, 0}});
    pd.depth = DepthAttachment{M.depth, true, 1, false};
    gfx.begin_pass(pd);
    if (style.before_meshes) style.before_meshes(gfx);
    gfx.bind_pipeline(g.gbuffer_pipe);
    Uniforms& G = g.gprog;
    const struct {
      Uniforms::Loc center, right, up, forward, k, depth, tie, clip_range, size, ground, persp, proj, sun, shadow_pass, shadow_k, shadow_mat, light_count, light_pos, light_dir, light_i,
          light_tint, light_owner, model, snap, anchor, look, draw, owner, chunk, marked, snow_k, wipe, fx, slot_glow, posed;
    } u = [&] {
      auto l = [&](const char* n) { return g.gprog.loc(n); };
      return decltype(u){l("uCenter"), l("uRight"), l("uUp"), l("uForward"), l("uK"), l("uDepthRange"), l("uTie"), l("uClipRange"), l("uSize"), l("uGround"), l("uPersp"), l("uProj"),
                         l("uSun"), l("uShadowPass"), l("uShadowK"), l("uShadowMat"), l("uLightCount"), l("uLightPos"), l("uLightDir"), l("uLightI"), l("uLightTint"), l("uLightOwner"),
                         l("uModel"), l("uSnap"), l("uAnchor"), l("uLook"), l("uDraw"), l("uOwner"), l("uChunk"), l("uMarked"), l("uSnowK"), l("uWipe"), l("uFx"), l("uSlotGlow"), l("uPosed")};
    }();
    G.f(u.center, {ctr[0], ctr[1], ctr[2]});
    G.f(u.right, {right[0], right[1], right[2]});
    G.f(u.up, {up[0], up[1], up[2]});
    G.f(u.forward, {forward[0], forward[1], forward[2]});
    G.f(u.k, {k});
    G.f(u.depth, {range});
    G.f(u.tie, {style.tie.value_or(0.005)});
    // (An orthographic view sorts over its own span when it names one -- project.ts.)
    G.f(u.clip_range, {persp ? range : proj.clip_far.value_or(range)});
    G.f(u.size, {static_cast<double>(W), static_cast<double>(H)});
    // (Ground depth is the orthographic sprite convention; under perspective depth is the view's own, always.)
    G.i(u.ground, {!persp && !style.depth_view ? 1 : 0});
    G.i(u.persp, {persp ? 1 : 0});
    G.mat4(u.proj, proj.clip.data());
    G.f(u.sun, {s0[0] / sl, s0[1] / sl, s0[2] / sl});
    G.i(u.shadow_pass, {0});
    G.f(u.shadow_k, {shadow ? shadow_k : 0});
    if (shadow) G.mat4(u.shadow_mat, sun_mat.data());
    // (Without a shadow this frame uShadowK is 0 and the map is never read: any 2D texture fills the binding.)
    const Gpu::Bind shadow_bind = g.bind(g.smap ? g.smap : g.dummy_r8);
    gfx.bind_texture(Stage::fragment, 0, shadow_bind.texture, shadow_bind.sampler);
    const int nl = std::min<int>(kMeshLights, static_cast<int>(style.lights.size()));
    float light_pos[kMeshLights * 4]{}, light_dir[kMeshLights * 4]{}, light_i[kMeshLights]{}, light_tint[kMeshLights]{}, light_owner[kMeshLights]{};
    for (int i = 0; i < nl; i++) {
      const MeshLight& l = style.lights[static_cast<size_t>(i)];
      light_pos[i * 4] = static_cast<float>(l.pos[0]), light_pos[i * 4 + 1] = static_cast<float>(l.pos[1]), light_pos[i * 4 + 2] = static_cast<float>(l.pos[2]);
      light_pos[i * 4 + 3] = static_cast<float>(l.radius);
      if (l.dir) {
        light_dir[i * 4] = static_cast<float>((*l.dir)[0]), light_dir[i * 4 + 1] = static_cast<float>((*l.dir)[1]), light_dir[i * 4 + 2] = static_cast<float>((*l.dir)[2]);
        light_dir[i * 4 + 3] = static_cast<float>(l.cone.value_or(0.8));
      }
      light_i[i] = static_cast<float>(l.intensity);
      light_tint[i] = static_cast<float>(l.tint);
      light_owner[i] = static_cast<float>(l.owner);
    }
    G.i(u.light_count, {nl});
    if (nl) {
      G.fv(u.light_pos, 4, light_pos, kMeshLights);
      G.fv(u.light_dir, 4, light_dir, kMeshLights);
      G.fv(u.light_i, 1, light_i, kMeshLights);
      G.fv(u.light_tint, 1, light_tint, kMeshLights);
      G.fv(u.light_owner, 1, light_owner, kMeshLights);
    }
    double triangles = 0;
    // (Draws sharing a seam write the first one's id: one surface to the outline.)
    std::map<int, int> seams;
    for (size_t i = 0; i < draws.size(); i++)
      if (draws[i]->seam && !seams.count(draws[i]->seam)) seams[draws[i]->seam] = static_cast<int>(i);
    for (size_t i = 0; i < draws.size(); i++) {
      const MeshDraw& d = *draws[i];
      const Gpu::Mesh* m = mesh_of(d.mesh);
      if (!m || d.fade <= 0) continue;
      const float* mm = d.matrix.data();
      const Vec3d at = d.anchor ? *d.anchor : Vec3d{mm[12], mm[13], mm[14]};
      // (Where the thing sits in the picture: its dither's anchor. An orthographic draw also snaps to that whole pixel.)
      const auto a = proj.project(at);
      const double ax = a[0], ay = a[1], sx = std::floor(ax + 0.5), sy = std::floor(ay + 0.5);
      G.mat4(u.model, mm);
      G.f(u.snap, {persp ? 0 : sx - ax, persp ? 0 : -(sy - ay)});
      G.i(u.anchor, {static_cast<int>(sx), static_cast<int>(sy)});
      G.i(u.look, {d.look});
      G.i(u.draw, {d.seam ? seams[d.seam] : static_cast<int>(i)});
      G.f(u.owner, {d.owner});
      G.i(u.chunk, {static_cast<int>(std::max(1.0, std::min(31.0, js_round(d.chunk))))});
      G.i(u.marked, {d.marked ? 1 : 0});
      G.f(u.snow_k, {style.weather ? std::max(0.0, std::min(1.0, d.snow)) : 0});
      G.f(u.wipe, {d.wipe ? (*d.wipe)[0] : -1, d.wipe ? (*d.wipe)[1] : 0});
      G.f(u.fx, {d.light, d.flash, d.fade_invert ? -d.fade : d.fade, ambient});
      float glow[kMeshSlots]{};
      for (size_t j = 0; j < std::min<size_t>(kMeshSlots, d.glow.size()); j++) glow[j] = d.glow[j];
      G.fv(u.slot_glow, 1, glow, kMeshSlots);
      Gpu::Bind parts = g.bind(g.dummy_float);
      if (d.parts.size() >= 16) parts.texture = pose_tex[d.parts.data()], G.i(u.posed, {1});
      else G.i(u.posed, {0});
      gfx.bind_texture(Stage::vertex, 0, parts.texture, parts.sampler);
      G.push(gfx);
      bind_mesh(*m);
      triangles += draw_range(d, *m) / 3.0;
    }
    stats_.triangles = triangles;
    gfx.end_pass();
    g.pick_source = Gpu::PickSource::gbuffer;
    g.pick_texture = M.gb;
    g.pick_table.resize(shown.size());
    for (size_t i = 0; i < shown.size(); i++) g.pick_table[i] = {static_cast<int>(shown[i] - input.data()), shown[i]->seam};
  }

  // ---- pass 2: paint the G-buffer through the looks, into the target
  Texture depth = target.depth;
  bool clear_depth = style.clear.has_value();
  if (!depth) {
    if (!g.own_depth || g.own_w != W || g.own_h != H || g.own_format != Format::depth32f) {
      g.release(g.own_depth);
      g.own_depth = g.texture(Format::depth32f, W, H, use_depth_target);
      g.own_w = W, g.own_h = H, g.own_format = Format::depth32f;
      clear_depth = true;
    }
    depth = g.own_depth;
  }
  {
    PassDesc pd;
    pd.colours = {{target.colour, 0, style.clear.has_value(), {}}};
    if (style.clear) pd.colours[0].clear_colour = {static_cast<float>((*style.clear)[0]), static_cast<float>((*style.clear)[1]), static_cast<float>((*style.clear)[2]), static_cast<float>(style.clear_alpha)};
    pd.depth = DepthAttachment{depth, clear_depth, 1, true};
    gfx.begin_pass(pd);
    gfx.bind_pipeline(tp->paint);
    Uniforms& U = g.cprog;
    auto l = [&](const char* n) { return U.loc(n); };
    U.f(l("uCenter"), {ctr[0], ctr[1], ctr[2]});
    U.f(l("uRight"), {right[0], right[1], right[2]});
    U.f(l("uUp"), {up[0], up[1], up[2]});
    U.f(l("uForward"), {forward[0], forward[1], forward[2]});
    U.f(l("uK"), {k});
    U.f(l("uSize"), {static_cast<double>(W), static_cast<double>(H)});
    U.f(l("uDepthRange"), {range});
    U.i(l("uScreen"), {static_cast<int>(screen)});
    U.f(l("uDither"), {dither});
    U.i(l("uOutline"), {static_cast<int>(outline)});
    U.i(l("uDitherAnchor"), {style.dither_anchor_sprite ? 1 : 0});
    U.i(l("uIds"), {style.ids ? 1 : 0});
    U.i(l("uIdBase"), {static_cast<int>(style.id_base)});
    U.i(l("uHeightOn"), {0});
    U.f(l("uGap"), {gap});
    const MeshFog* fog = persp && style.fog ? &*style.fog : nullptr;
    U.f(l("uFog"), {fog ? fog->colour[0] : 0, fog ? fog->colour[1] : 0, fog ? fog->colour[2] : 0, fog ? std::max(0.0, std::min(1.0, fog->max.value_or(1))) : 0});
    U.f(l("uFogRange"), {fog ? fog->near : 0, fog ? fog->far : 1, std::max(1.0, js_round(fog && fog->steps ? *fog->steps : 4))});
    U.f(l("uFogRay"), {proj.tan_half_fov * (static_cast<double>(W) / H), proj.tan_half_fov});
    // The paint filters: the picture's, and the one marked draws wear.
    const FilterUniforms fpic = filter_uniforms(style.filter), fmark = filter_uniforms(style.mark_filter);
    U.f(l("uTime"), {style.time.value_or(0)});
    U.i(l("uFKind"), {fpic.kind});
    U.f(l("uF0"), {fpic.a[0], fpic.a[1], fpic.a[2], fpic.a[3]});
    U.f(l("uF1"), {fpic.b[0], fpic.b[1], fpic.b[2], fpic.b[3]});
    U.f(l("uF2"), {fpic.c[0], fpic.c[1], fpic.c[2], fpic.c[3]});
    U.i(l("uGKind"), {fmark.kind});
    U.f(l("uG0"), {fmark.a[0], fmark.a[1], fmark.a[2], fmark.a[3]});
    U.f(l("uG1"), {fmark.b[0], fmark.b[1], fmark.b[2], fmark.b[3]});
    U.f(l("uG2"), {fmark.c[0], fmark.c[1], fmark.c[2], fmark.c[3]});
    // Weather: off unless asked for.
    U.i(l("uWxOn"), {wx ? 1 : 0});
    if (wx) {
      U.i(l("uWxPersp"), {persp ? 1 : 0});
      U.f(l("uWxAmt"), {std::max(0.0, wx->snow.value_or(0)), std::max(0.0, std::min(1.0, wx->wet.value_or(0))), std::max(0.0, std::min(1.0, wx->rain.value_or(0))), wx->time.value_or(0)});
      U.i(l("uWxRamp"), {wx->snow_ramp ? (*wx->snow_ramp)[0] : 0, wx->snow_ramp ? (*wx->snow_ramp)[1] : 0});
      U.i(l("uWxMapOn"), {wx->map ? 1 : 0});
      if (wx->map) {
        const auto& mp = *wx->map;
        U.f(l("uWxBox"), {mp.box[0], mp.box[1], mp.box[2], mp.box[3]});
        U.f(l("uWxAlt"), {mp.altitudes[0], std::max(mp.altitudes[0] + 1, mp.altitudes[1]), std::max(mp.altitudes[1] + 2, mp.altitudes[2])});
      }
    }
    std::int32_t tint_ramps[48]{};
    for (size_t i = 0; i < std::min<size_t>(24, style.tints.size()); i++) tint_ramps[i * 2] = style.tints[i][0], tint_ramps[i * 2 + 1] = style.tints[i][1];
    U.iv(l("uTints"), 2, tint_ramps, 24);
    int chunk_max = 1;
    for (const MeshDraw* d : draws) chunk_max = std::max(chunk_max, static_cast<int>(std::min(31.0, js_round(d->chunk))));
    U.i(l("uChunkMax"), {chunk_max});
    const float axes[9] = {static_cast<float>(right[0]),   static_cast<float>(right[1]),   static_cast<float>(right[2]),   static_cast<float>(up[0]),     static_cast<float>(up[1]),
                           static_cast<float>(up[2]),      static_cast<float>(forward[0]), static_cast<float>(forward[1]), static_cast<float>(forward[2])};
    U.fv(l("uMirrorAxes"), 3, axes, 3);
    // (How far a reflection is followed: far enough to find the car beside you.)
    U.f(l("uMirrorK"), {k, style.mirror.value_or(260)});
    U.f(l("kFlip"), {bottom_up ? 0.0 : 1.0, static_cast<double>(H)});
    // Samplers, by the names the paint shader declares (WebGL's texture units).
    std::vector<Gpu::Bind> sb(static_cast<size_t>(U.fs->sampler_count), g.bind(g.dummy_r8));
    auto put = [&](const char* name, Texture t, bool lin = false) {
      const int at = U.sampler(name, false);
      if (at >= 0) sb[static_cast<size_t>(at)] = g.bind(t, lin);
    };
    put("uPages", g.dummy_array);
    put("uWallArt", g.dummy_array);
    put("uHeights", g.dummy_array);
    put("uPalette", g.palette);
    put("uLooks", g.looks);
    put("uPaints", g.paints);
    put("uPlaces", g.places);
    put("uDecals", g.decals);
    put("uGA", M.ga);
    put("uGB", M.gb);
    put("uGC", M.gc);
    put("uGD", M.gd);
    put("uWxMap", wx && wx->map && g.wx_map ? g.wx_map : g.dummy_r8, true);
    for (size_t i = 0; i < sb.size(); i++) gfx.bind_texture(Stage::fragment, static_cast<int>(i), sb[i].texture, sb[i].sampler);
    U.push(gfx);
    gfx.draw(3);
    gfx.end_pass();
  }

  // ---- pass 3: bloom (bloom.ts), bounded to the emitting meshes plus the kernel's reach
  std::optional<std::array<int, 4>> rect;
  if (reach > 0 && style.bloom_scissor) {
    int left = W, bottom = H, rgt = 0, top = 0;
    for (const MeshDraw* d : draws) {
      if (!has_bloom(d->bloom) || !mesh_of(d->mesh)) continue;
      if (d->seam) {
        left = bottom = 0, rgt = W, top = H;
        break;
      }
      const Box b = bounds_for(*d);
      const auto r = screen_bounds(proj, b.lo, b.hi, d->matrix.data(), std::min<double>(kBloomReach, js_round(reach)) + 1);
      if (!r[2] || !r[3]) continue;
      left = std::min(left, r[0]), bottom = std::min(bottom, r[1]), rgt = std::max(rgt, r[0] + r[2]), top = std::max(top, r[1] + r[3]);
    }
    rect = std::array<int, 4>{left, bottom, std::max(0, rgt - left), std::max(0, top - bottom)};
  }
  stats_.bloom_pixels = reach > 0 && blooming ? (rect ? (*rect)[2] * (*rect)[3] : W * H) : 0;
  if (!(reach > 0) || !blooming || (rect && (!(*rect)[2] || !(*rect)[3]))) return true;
  const std::array<int, 4> r = rect ? *rect : std::array<int, 4>{0, 0, W, H};
  const int x = std::max(r[0], 0), y = std::max(r[1], 0);
  const int w = std::max(0, std::min(r[0] + r[2], W) - x), h = std::max(0, std::min(r[1] + r[3], H) - y);
  if (!w || !h) return true;
  const int radius = static_cast<int>(std::max(0.0, std::min<double>(kBloomReach, js_round(reach))));
  const bool separable = style.bloom_separable && style.bloom_cache && radius > 1 && w * h >= 4096;
  const bool cache = style.bloom_cache && radius > 1 && w * h >= 4096;
  auto fullscreen = [&](Texture into, Texture also, Pipeline pipe, Uniforms& P, std::initializer_list<std::pair<const char*, Texture>> textures, std::array<int, 4> scissor) {
    PassDesc pd;
    pd.colours = {{into}};
    if (also) pd.colours.push_back({also});
    gfx.begin_pass(pd);
    gfx.bind_pipeline(pipe);
    gfx.set_scissor(scissor[0], scissor[1], scissor[2], scissor[3]);
    std::vector<Gpu::Bind> sb(static_cast<size_t>(P.fs->sampler_count), g.bind(g.dummy_r8));
    for (const auto& [name, t] : textures) {
      const int at = P.sampler(name, false);
      if (at >= 0) sb[static_cast<size_t>(at)] = g.bind(t);
    }
    for (size_t i = 0; i < sb.size(); i++) gfx.bind_texture(Stage::fragment, static_cast<int>(i), sb[i].texture, sb[i].sampler);
    P.push(gfx);
    gfx.draw(3);
    gfx.end_pass();
  };
  auto rows = [&](Uniforms& P) {
    P.i(P.loc("uRows"), {nrows});
    P.i(P.loc("uReach"), {radius});
  };
  Texture emission = nullptr, mask = nullptr, best = nullptr, energy = nullptr;
  if (cache) {
    Gpu::BloomTargets& T = g.bloom_targets_for(W, H);
    emission = T.emission, mask = T.mask, best = T.best, energy = T.energy;
    const int tx = x / kBloomTile, ty = y / kBloomTile, tr = (x + w + kBloomTile - 1) / kBloomTile, tt = (y + h + kBloomTile - 1) / kBloomTile;
    const int step = separable ? 1 : kBloomReduce;
    auto fl = [](double v) { return static_cast<int>(std::floor(v)); };
    auto ce = [](double v) { return static_cast<int>(std::ceil(v)); };
    const int sx = std::max(0, fl(static_cast<double>(tx * kBloomTile - radius) / step) * step), sy = std::max(0, fl(static_cast<double>(ty * kBloomTile - radius) / step) * step);
    const int ex = std::min(W, ce(static_cast<double>(tr * kBloomTile + radius) / step) * step), ey = std::min(H, ce(static_cast<double>(tt * kBloomTile + radius) / step) * step);
    // (These targets are laid out as WebGL's: a GL scissor is the same rectangle.)
    rows(g.bloom_emission);
    fullscreen(T.emission, nullptr, g.emission_pipe, g.bloom_emission, {{"uGA", M.ga}, {"uGB", M.gb}, {"uBloom", g.bloom_table}}, {sx, sy, ex - sx, ey - sy});
    if (separable) {
      rows(g.bloom_horizontal);
      fullscreen(T.best, T.energy, g.horizontal_pipe, g.bloom_horizontal, {{"uEmission", T.emission}}, {x, sy, w, std::min(H, y + h + radius) - sy});
    } else {
      const int rx = sx / kBloomReduce, ry = sy / kBloomReduce;
      fullscreen(T.reduced, nullptr, g.reduce_pipe, g.bloom_reduce, {{"uEmission", T.emission}}, {rx, ry, ce(static_cast<double>(ex) / kBloomReduce) - rx, ce(static_cast<double>(ey) / kBloomReduce) - ry});
      rows(g.bloom_mask);
      fullscreen(T.mask, nullptr, g.mask_pipe, g.bloom_mask, {{"uEmission", T.reduced}}, {tx, ty, tr - tx, tt - ty});
    }
  }
  Uniforms& P = separable ? g.bloom_vertical : cache ? g.bloom_cached : g.bloom_direct;
  rows(P);
  P.f(P.loc("kFlip"), {bottom_up ? 0.0 : 1.0, static_cast<double>(H)});
  // (Premultiplied: a lamp's own pixel replaces what's there, its glow is added. No depth: the G-buffer knows what is in front.
  // The target is shown top row first, so the GL scissor flips.)
  const std::array<int, 4> final_scissor = rect ? std::array<int, 4>{x, bottom_up ? y : H - (y + h), w, h} : std::array<int, 4>{0, 0, W, H};
  fullscreen(target.colour, nullptr, separable ? tp->vertical : cache ? tp->cached : tp->bloom, P,
             {{"uGA", M.ga}, {"uGB", M.gb}, {"uBloom", g.bloom_table}, {"uEmission", emission}, {"uMask", mask}, {"uHorizontal", best}, {"uEnergy", energy}}, final_scissor);
  return true;
}


// ---------------------------------------------------------------- shared by the passes after draw()

namespace {

/** drawMeshes' (and drawVolumes') projection: a pixel view as the orthographic shot with its own range, or the projection. */
Projection projection_for(const MeshView& view, int W, int H, double* view_yaw) {
  const auto* pv = std::get_if<PixelView>(&view);
  const Projection proj = pv ? projection_of(shot_of_view(*pv), W, H, std::max(W, H) / pv->pixels_per_metre * 4) : std::get<Projection>(view);
  if (view_yaw) *view_yaw = pv ? pv->yaw : std::atan2(proj.forward[0], proj.forward[2]);
  return proj;
}

}  // namespace

bool MeshPass::draw_sprites(const MeshTarget& target, std::span<const SpriteDraw> sprites, double range) {
  Gpu& g = *g_;
  if (sprites.empty()) return true;
  const int W = target.width, H = target.height;
  if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false;
  Gfx& gfx = *g.gfx;
  Gpu::TargetPipes* tp = g.target_pipelines(target.format, target.depth ? target.depth_format : Format::depth32f);
  Texture depth = target.depth ? target.depth : g.own_depth;
  if (!tp || !tp->sprite || !depth) return false;
  // Six vertices a sprite: whole-pixel corners in ndc (the picture's rows as the particles lay them), its depth, its texels.
  std::vector<float> v;
  v.reserve(sprites.size() * 30);
  for (const SpriteDraw& s : sprites) {
    const float x0 = std::floor(s.x), y0 = std::floor(s.y), x1 = x0 + s.w, y1 = y0 + s.h;
    const float z = static_cast<float>(std::clamp(0.5 + s.depth / range, 0.0, 1.0));
    auto nx = [&](float x) { return x / static_cast<float>(W) * 2.f - 1.f; };
    // (Picture rows to clip y. Only SDL's bottom-up picture has its clip y upside down: GL's clip space is the picture's.)
    auto ny = [&](float y) { return target.bottom_up && !gfx.bottom_up() ? y / static_cast<float>(H) * 2.f - 1.f : 1.f - y / static_cast<float>(H) * 2.f; };
    const float q[6][4] = {{x0, y0, 0, 0}, {x1, y0, 1, 0}, {x1, y1, 1, 1}, {x0, y0, 0, 0}, {x1, y1, 1, 1}, {x0, y1, 0, 1}};
    for (const auto& c : q) v.insert(v.end(), {nx(c[0]), ny(c[1]), z, c[2], c[3]});
  }
  const std::size_t bytes = v.size() * sizeof(float);
  if (g.sprite_capacity < bytes) {
    g.release(g.sprite_buffer);
    g.sprite_capacity = std::max<std::size_t>(bytes, 64 * 30 * sizeof(float));
    g.sprite_buffer = g.vertex_buffer(g.sprite_capacity);
  }
  gfx.update_buffer(g.sprite_buffer, v.data(), bytes);
  PassDesc pd;
  pd.colours = {{target.colour}};
  pd.depth = DepthAttachment{depth, false, 1, true};
  gfx.begin_pass(pd);
  gfx.bind_pipeline(tp->sprite);
  gfx.bind_vertex_buffer(0, g.sprite_buffer);
  for (std::size_t i = 0; i < sprites.size(); i++) {
    if (!sprites[i].texture) continue;
    gfx.bind_texture(Stage::fragment, 0, sprites[i].texture, g.nearest);
    gfx.draw(6, 1, static_cast<int>(i * 6));
  }
  gfx.end_pass();
  return true;
}

bool MeshPass::draw_volumes(const MeshTarget& target, const MeshView& view, std::span<const float> volumes, const VolumeStyle& style) {
  Gpu& g = *g_;
  const int count = static_cast<int>(volumes.size() / kVolumeFloats);
  if (count <= 0) return true;  // (sprites.ts: if (!volumes.count) return)
  const int W = target.width, H = target.height;
  if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false;
  Gfx& gfx = *g.gfx;
  const bool bottom_up = target.bottom_up || gfx.bottom_up();
  Gpu::TargetPipes* tp = g.target_pipelines(target.format, target.depth ? target.depth_format : Format::depth32f);
  if (!tp) return false;
  if (!g.palette) {
    std::fprintf(stderr, "keel mesh pass: set_looks first.\n");
    return false;
  }
  Texture depth = target.depth ? target.depth : g.own_depth;
  if (!depth) {
    std::fprintf(stderr, "keel mesh pass: draw_volumes needs the target's depth (or a draw() first)\n");
    return false;
  }
  double view_yaw = 0;
  const Projection proj = projection_for(view, W, H, &view_yaw);
  const bool persp = proj.persp;
  const Vec3d s0 = style.sun ? *style.sun : default_mesh_sun(proj, view_yaw);
  double sl = std::hypot(s0[0], s0[1], s0[2]);
  if (!(sl != 0)) sl = 1;
  // The instances, before the render pass.
  const std::size_t bytes = static_cast<std::size_t>(count) * kVolumeFloats * sizeof(float);
  if (g.volume_capacity < bytes) {
    g.release(g.volume_buffer);
    g.volume_capacity = std::max<std::size_t>(bytes, 512 * kVolumeFloats * sizeof(float));
    g.volume_buffer = g.vertex_buffer(g.volume_capacity);
  }
  gfx.update_buffer(g.volume_buffer, volumes.data(), bytes);
  PassDesc pd;
  pd.colours = {{target.colour}};
  pd.depth = DepthAttachment{depth, false, 1, true};
  gfx.begin_pass(pd);
  gfx.bind_pipeline(bottom_up ? tp->volume_gl : tp->volume);
  Uniforms& V = g.vprog;
  auto l = [&](const char* n) { return V.loc(n); };
  V.f(l("uCenter"), {proj.origin[0], proj.origin[1], proj.origin[2]});
  V.f(l("uRight"), {proj.right[0], proj.right[1], proj.right[2]});
  V.f(l("uUp"), {proj.up[0], proj.up[1], proj.up[2]});
  V.f(l("uForward"), {proj.forward[0], proj.forward[1], proj.forward[2]});
  V.f(l("uSun"), {s0[0] / sl, s0[1] / sl, s0[2] / sl});
  V.f(l("uK"), {proj.k});
  V.f(l("uDepthRange"), {proj.depth_range});
  V.f(l("uTie"), {style.tie.value_or(0.005)});
  V.f(l("uSize"), {static_cast<double>(W), static_cast<double>(H)});
  V.i(l("uGround"), {!persp && !style.depth_view ? 1 : 0});
  V.i(l("uPersp"), {persp ? 1 : 0});
  V.mat4(l("uProj"), proj.clip.data());
  V.f(l("uTanH"), {proj.tan_half_fov});
  V.f(l("uTime"), {style.time.value_or(0)});
  V.f(l("uDensity"), {style.density.value_or(0.5)});
  V.i(l("uScreen"), {static_cast<int>(style.screen.value_or(4))});
  V.i(l("uSteps"), {static_cast<int>(std::max(2.0, std::min(16.0, style.steps.value_or(8))))});
  V.i(l("uPaletteRow"), {detail::kPaletteRow});
  V.f(l("kFlip"), {bottom_up ? 0.0 : 1.0, static_cast<double>(H)});
  gfx.bind_texture(Stage::fragment, 0, g.palette, g.nearest);
  V.push(gfx);
  gfx.bind_vertex_buffer(0, g.corners);
  gfx.bind_vertex_buffer(1, g.volume_buffer);
  gfx.draw(4, count);
  gfx.end_pass();
  return true;
}

void MeshPass::set_particle_palette(std::span<const std::array<std::uint8_t, 3>> colours, std::span<const std::pair<std::string, std::array<int, 2>>> ramps) {
  // gpu.ts setPalette: 256 colours a row.
  Gpu& g = *g_;
  const int rows = std::max(1, static_cast<int>((colours.size() + 255) / 256));
  g.particle_palette_bytes.assign(static_cast<std::size_t>(256 * rows * 4), 0);
  for (std::size_t i = 0; i < colours.size(); i++) {
    for (int c = 0; c < 3; c++) g.particle_palette_bytes[i * 4 + static_cast<std::size_t>(c)] = colours[i][static_cast<std::size_t>(c)];
    g.particle_palette_bytes[i * 4 + 3] = 255;
  }
  g.particle_ramps.clear();
  for (const auto& [name, r] : ramps) g.particle_ramps[name] = r;
  g.particle_palette_dirty = true;
}

bool MeshPass::draw_particles(const MeshTarget& target, const ParticleCamera& cam, const ParticleFrame& frame) {
  Gpu& g = *g_;
  if (frame.count <= 0) return true;  // (gpu.ts: if (pool.highWater === 0) return)
  const int W = target.width, H = target.height;
  if (!target.colour || W < 1 || H < 1 || !g.fixed_pipelines()) return false;
  Gfx& gfx = *g.gfx;
  const bool bottom_up = target.bottom_up || gfx.bottom_up();
  Gpu::TargetPipes* tp = g.target_pipelines(target.format, target.depth ? target.depth_format : Format::depth32f);
  if (!tp) return false;
  Texture depth = target.depth ? target.depth : g.own_depth;
  if (!depth || g.particle_palette_bytes.empty()) {
    std::fprintf(stderr, "keel mesh pass: draw_particles needs the target's depth (or a draw() first) and set_particle_palette\n");
    return false;
  }
  // The style table, each style's ramp filled from the palette (syncStyles); the state, a texel a slot (the rows path).
  std::vector<float> styles(static_cast<std::size_t>(detail::kMaxStyles * detail::kStyleWidth * 4), 0.f);
  std::copy(frame.styles.begin(), frame.styles.begin() + static_cast<long>(std::min(styles.size(), frame.styles.size())), styles.begin());
  for (std::size_t s = 0; s < frame.ramps.size() && s < static_cast<std::size_t>(detail::kMaxStyles); s++) {
    auto it = g.particle_ramps.find(frame.ramps[s]);
    const std::size_t o = (s * detail::kStyleWidth + detail::kCurveSamples + 1) * 4;
    styles[o] = it != g.particle_ramps.end() ? static_cast<float>(it->second[0]) : 0.f;
    styles[o + 1] = static_cast<float>(std::max(1, it != g.particle_ramps.end() ? it->second[1] : 1));
  }
  const int rows = std::max(1, (frame.count + detail::kStateWidth - 1) / detail::kStateWidth);
  if (g.state_rows < rows) {
    for (auto*& t : g.particle_state) {
      g.release(t);
      t = g.texture(Format::rgba32f, detail::kStateWidth, rows, use_sampled);
    }
    g.state_rows = rows;
  }
  std::array<std::vector<float>, 4> state;
  for (int k = 0; k < 4; k++) {
    state[static_cast<std::size_t>(k)].assign(static_cast<std::size_t>(detail::kStateWidth * rows * 4), 0.f);
    for (int i = 0; i < frame.count && static_cast<std::size_t>(i * 16 + 16) <= frame.slots.size(); i++)
      for (int c = 0; c < 4; c++) state[static_cast<std::size_t>(k)][static_cast<std::size_t>(i * 4 + c)] = frame.slots[static_cast<std::size_t>(i * 16 + k * 4 + c)];
  }
  if (!g.particle_styles)
    g.particle_styles = g.texture(Format::rgba32f, detail::kStyleWidth, detail::kMaxStyles, use_sampled);
  const int prows = static_cast<int>(g.particle_palette_bytes.size() / (256 * 4));
  std::vector<Gpu::Upload> uploads;
  for (int k = 0; k < 4; k++)
    uploads.push_back({g.particle_state[k], nullptr, state[static_cast<std::size_t>(k)].data(), static_cast<std::size_t>(state[static_cast<std::size_t>(k)].size() * 4), detail::kStateWidth, rows});
  uploads.push_back({g.particle_styles, nullptr, styles.data(), static_cast<std::size_t>(styles.size() * 4), detail::kStyleWidth, detail::kMaxStyles});
  if (g.particle_palette_dirty) {
    g.release(g.particle_palette);
    g.particle_palette = g.texture(Format::rgba8, 256, prows, use_sampled);
    uploads.push_back({g.particle_palette, nullptr, g.particle_palette_bytes.data(), static_cast<std::size_t>(g.particle_palette_bytes.size()), 256, prows});
    g.particle_palette_dirty = false;
  }
  g.upload(uploads);
  PassDesc pd;
  pd.colours = {{target.colour}};
  pd.depth = DepthAttachment{depth, false, 1, true};
  gfx.begin_pass(pd);
  gfx.bind_pipeline(bottom_up ? tp->particle_gl : tp->particle);
  Uniforms& P = g.pprog;
  auto l = [&](const char* n) { return P.loc(n); };
  const Vec3d eye = cam.eye ? *cam.eye : cam.center;
  P.f(l("uCenter"), {cam.center[0], cam.center[1], cam.center[2]});
  P.f(l("uRight"), {cam.right[0], cam.right[1], cam.right[2]});
  P.f(l("uUp"), {cam.up[0], cam.up[1], cam.up[2]});
  P.f(l("uForward"), {cam.forward[0], cam.forward[1], cam.forward[2]});
  P.f(l("uK"), {cam.pixels_per_metre});
  P.f(l("uPersp"), {cam.eye ? 1.0 : 0.0});
  P.f(l("uEye"), {eye[0], eye[1], eye[2]});
  P.f(l("uTan"), {std::tan(cam.fov.value_or(1.0) / 2)});
  P.f(l("uClip"), {cam.near.value_or(0.3), cam.far.value_or(90)});
  P.f(l("uContract"), {cam.contract ? 1.0 : 0.0});
  P.f(l("uSize"), {static_cast<double>(W), static_cast<double>(H)});
  P.f(l("uDepthRange"), {std::max(W, H) / cam.pixels_per_metre * 4});
  P.f(l("uNow"), {frame.now});
  P.f(l("uFlow"), {frame.flow});
  P.f(l("kFlip"), {bottom_up ? 0.0 : 1.0, static_cast<double>(H)});
  std::vector<Gpu::Bind> vs(static_cast<std::size_t>(P.vs->sampler_count), g.bind(g.dummy_float));
  const char* state_names[4] = {"uT0", "uT1", "uT2", "uT3"};
  for (int k = 0; k < 4; k++)
    if (const int at = P.sampler(state_names[k], true); at >= 0) vs[static_cast<std::size_t>(at)] = g.bind(g.particle_state[k]);
  if (const int at = P.sampler("uStyles", true); at >= 0) vs[static_cast<std::size_t>(at)] = g.bind(g.particle_styles);
  for (std::size_t i = 0; i < vs.size(); i++) gfx.bind_texture(Stage::vertex, static_cast<int>(i), vs[i].texture, vs[i].sampler);
  std::vector<Gpu::Bind> fs(static_cast<std::size_t>(P.fs->sampler_count), g.bind(g.dummy_r8));
  if (const int at = P.sampler("uPalette", false); at >= 0) fs[static_cast<std::size_t>(at)] = g.bind(g.particle_palette);
  if (const int at = P.sampler("uSprites", false); at >= 0) fs[static_cast<std::size_t>(at)] = g.bind(g.sprites);
  for (std::size_t i = 0; i < fs.size(); i++) gfx.bind_texture(Stage::fragment, static_cast<int>(i), fs[i].texture, fs[i].sampler);
  P.push(gfx);
  gfx.bind_vertex_buffer(0, g.corners);
  gfx.draw(4, frame.count);
  gfx.end_pass();
  return true;
}

MeshTarget MeshPass::picture(int width, int height) {
  Gpu& g = *g_;
  if (!g.pic_colour || g.pic_w != width || g.pic_h != height) {
    g.release(g.pic_colour);
    g.release(g.pic_depth);
    g.pic_colour = g.texture(Format::rgba8, width, height, use_colour_target | use_sampled);
    g.pic_depth = g.texture(Format::depth32f, width, height, use_depth_target | use_sampled);
    g.pic_w = width, g.pic_h = height;
  }
  MeshTarget t;
  t.colour = g.pic_colour, t.depth = g.pic_depth, t.width = width, t.height = height, t.bottom_up = true;
  t.format = Format::rgba8, t.depth_format = Format::depth32f;
  return t;
}

void MeshPass::present(const MeshTarget& picture, Texture into) {
  // (A picture is laid out as WebGL's: SDL's targets are shown top row first, GL's are WebGL's too.)
  g_->gfx->blit(picture.colour, into, !g_->gfx->bottom_up());
}

bool MeshPass::read(const MeshTarget& target, std::vector<std::uint8_t>& out) { return g_->gfx->read_rgba8(target.colour, out, target.bottom_up || g_->gfx->bottom_up()); }

std::uint64_t MeshPass::request_pick(int x, int y) {
  Gpu& g = *g_;
  if (g.pick_source == Gpu::PickSource::none || x < 0 || y < 0 || x >= g.pick_w || y >= g.pick_h || g.picks.size() >= 16) return 0;
  Gpu::Pick p;
  if (g.pick_source == Gpu::PickSource::gbuffer) {
    // (The G-buffer is laid out as WebGL's on both backends and for any target, so row 0 is the picture's bottom row.)
    std::string error;
    p.read = g.gfx->begin_read(g.pick_texture, {x, g.pick_h - 1 - y, 0, 1, 1}, &error);
    if (!p.read) {
      std::fprintf(stderr, "keel mesh pass: request_pick: %s\n", error.c_str());
      return 0;
    }
    if (!g.pick_shared) g.pick_shared = std::make_shared<const Gpu::PickTable>(g.pick_table);
    p.table = g.pick_shared;
  }
  p.result.ticket = ++g.pick_tickets;
  p.result.x = x, p.result.y = y;
  g.picks.push_back(std::move(p));
  return g.pick_tickets;
}

bool MeshPass::poll_pick(MeshPick& result) {
  Gpu& g = *g_;
  if (g.picks.empty()) return false;
  Gpu::Pick& p = g.picks.front();
  if (p.read) {
    const ReadStatus status = g.gfx->poll_read(p.read, g.pick_bytes);
    if (status == ReadStatus::pending) return false;
    p.read = nullptr;
    p.result.failed = status == ReadStatus::failed;
    std::uint32_t texel[4] = {};  // shaders/keelmesh_gbuffer.frag gB: look + 1, draw << 16 | part, contract depth, view depth
    if (!p.result.failed) std::memcpy(texel, g.pick_bytes.data(), sizeof texel);
    if (texel[0]) {
      const std::size_t id = texel[1] >> 16u;
      const bool known = id < p.table->size() && id + 65536 >= p.table->size();
      p.result.hit = true;
      p.result.look = static_cast<int>(texel[0]) - 1;
      p.result.draw = known ? (*p.table)[id].draw : -1;
      p.result.seam = known ? (*p.table)[id].seam : 0;
      p.result.part = static_cast<int>(texel[1] & 65535u);
      std::memcpy(&p.result.view_depth, &texel[3], 4);
    }
  }
  result = p.result;
  g.picks.pop_front();
  return true;
}

}  // namespace keel::gpu
