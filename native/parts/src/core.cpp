// keel/core: the frame quantizer, the GIF writer and fbm2. fbm2 is the small per-frame call: the case the boundary loses.
#include <memory>

#include "keel/gif.hpp"
#include "keel/noise.hpp"
#include "keel/quantize.hpp"
#include "kp.hpp"

namespace {
std::vector<std::unique_ptr<keel::QuantizerSpec>> quantizers;
struct Held {
  const keel::QuantizerSpec* spec = nullptr;
  keel::QuantizeInput buf;
  std::span<std::uint8_t> out;
  double t = 0;
} held;

std::unique_ptr<keel::GifWriter> gif;
struct HeldGif {
  int width = 0, height = 0, loop = 0;
  bool once = false;
  std::vector<std::array<std::uint8_t, 3>> palette;
  std::vector<std::vector<std::uint8_t>> frames;
  std::vector<int> delays;
} held_gif;

std::vector<std::array<std::uint8_t, 3>> palette_of(const std::uint8_t* at, int count) {
  std::vector<std::array<std::uint8_t, 3>> list(static_cast<std::size_t>(count));
  for (int i = 0; i < count; i += 1) list[static_cast<std::size_t>(i)] = {at[i * 3], at[i * 3 + 1], at[i * 3 + 2]};
  return list;
}
double fbm_at = 0, fbm_y = 0;
int fbm_seed = 0, fbm_octaves = 3;
}  // namespace

KP_EXPORT double kp_fbm2(double x, double y, int s, int octaves) { return keel::fbm2(x, y, s, octaves); }
KP_EXPORT void kp_fbm2_prepare(double x, double y, int s, int octaves) { fbm_at = x; fbm_y = y; fbm_seed = s; fbm_octaves = octaves; }
KP_EXPORT double kp_fbm2_repeat(int n) {
  double sum = 0;
  // A new point each turn, or the compiler lifts the call out of the loop.
  for (int i = 0; i < n; i += 1) sum += keel::fbm2(fbm_at + i * 1e-9, fbm_y, fbm_seed, fbm_octaves);
  return sum;
}

/** screens: id, steps, bias per layer. ramps: base, len for key, accent, outside, accent2. halo: id, steps, bias. */
KP_EXPORT int kp_quantizer_new(int width, int height, const int* screens, int count, const int* ramps, const float* lums, int lum_count, const int* halo) {
  auto spec = std::make_unique<keel::QuantizerSpec>();
  spec->width = width; spec->height = height;
  for (int i = 0; i < count; i += 1) spec->screens.push_back({static_cast<keel::ScreenId>(screens[i * 3]), screens[i * 3 + 1], screens[i * 3 + 2]});
  spec->ramps = {{ramps[0], ramps[1]}, {ramps[2], ramps[3]}, {ramps[4], ramps[5]}, {ramps[6], ramps[7]}};
  spec->lums.assign(lums, lums + lum_count);
  spec->halo = {static_cast<keel::ScreenId>(halo[0]), halo[1], halo[2]};
  quantizers.push_back(std::move(spec));
  return static_cast<int>(quantizers.size()) - 1;
}
KP_EXPORT int kp_screen_code(const char* at, std::size_t bytes) {
  const auto id = keel::screen_named(kp::text(at, bytes));
  return id ? static_cast<int>(*id) : -1;
}
KP_EXPORT void kp_quantizer_free(int id) { quantizers[static_cast<std::size_t>(id)].reset(); }

/** Returns 0 where the TypeScript would throw: a layer with no screen. The glue then runs the TypeScript. */
KP_EXPORT int kp_quantize(int id, const float* light, const std::uint8_t* accent, const std::uint8_t* layer, const std::uint8_t* halo, const std::uint8_t* cyc, std::uint8_t* out, int has_region, int x0, int y0, int x1, int y1, double t) {
  const keel::QuantizerSpec& spec = *quantizers[static_cast<std::size_t>(id)];
  const std::size_t n = static_cast<std::size_t>(spec.width) * spec.height;
  const std::optional<keel::Region> region = has_region ? std::optional<keel::Region>({x0, y0, x1, y1}) : std::nullopt;
  const keel::Region r = region.value_or(keel::Region{0, 0, spec.width - 1, spec.height - 1});
  const std::size_t screens = spec.screens.size();
  for (int y = r[1]; y <= r[3]; y += 1)
    for (int x = r[0]; x <= r[2]; x += 1) {
      const std::size_t k = static_cast<std::size_t>(y) * spec.width + x;
      if (k >= n || (!halo[k] && layer[k] >= screens)) return 0;
    }
  held = {&spec, {{light, n}, {accent, n}, {layer, n}, {halo, n}, {cyc, n}}, {out, n}, t};
  KP_GUARD(keel::quantize(spec, held.buf, region, held.out, t);)
}
KP_EXPORT int kp_quantize_repeat(int n) {
  static volatile int sink = 0;
  for (int i = 0; i < n; i += 1) {
    keel::quantize(*held.spec, held.buf, std::nullopt, held.out, held.t);
    sink = sink + held.out[static_cast<std::size_t>(i) % held.out.size()];
  }
  return sink;
}

/** palette: three bytes per entry. */
KP_EXPORT int kp_gif_begin(int width, int height, const std::uint8_t* palette, int count, int loop, int once) {
  KP_GUARD(gif = std::make_unique<keel::GifWriter>(width, height, palette_of(palette, count), loop, once != 0);)
}
KP_EXPORT void kp_gif_add(const std::uint8_t* pixels, std::size_t bytes, int delay) { gif->add({pixels, bytes}, delay); }
KP_EXPORT int kp_gif_end() {
  KP_GUARD(kp::out(gif->finish()); gif.reset();)
}
KP_EXPORT void kp_gif_prepare(int width, int height, const std::uint8_t* palette, int count, int loop, int once) {
  held_gif = {width, height, loop, once != 0, palette_of(palette, count), {}, {}};
}
KP_EXPORT void kp_gif_prepare_frame(const std::uint8_t* pixels, std::size_t bytes, int delay) {
  held_gif.frames.emplace_back(pixels, pixels + bytes);
  held_gif.delays.push_back(delay);
}
KP_EXPORT int kp_gif_repeat(int n) {
  static volatile int sink = 0;
  for (int i = 0; i < n; i += 1) {
    keel::GifWriter writer(held_gif.width, held_gif.height, held_gif.palette, held_gif.loop, held_gif.once);
    for (std::size_t f = 0; f < held_gif.frames.size(); f += 1) writer.add(held_gif.frames[f], held_gif.delays[f]);
    sink = sink + static_cast<int>(writer.finish().size());
  }
  return sink;
}
