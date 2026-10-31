// The ops behind the rest of packages/core: vectors/tools/maths-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "keel/curl.hpp"
#include "keel/gif.hpp"
#include "keel/hash.hpp"
#include "keel/json.hpp"
#include "keel/noise.hpp"
#include "keel/sdf.hpp"
#include "keel/sha256.hpp"
#include "keel/targets.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

std::string sha_doubles(const std::vector<double>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))));
}
double c(double r) { return (r - 0.5) * 8; }
int whole(double r, double n) { return static_cast<int>(std::floor(r * n)); }
double wide(double r) { return std::floor((r - 0.5) * 2e6); }
double field(double r) { return (r - 0.5) * 200; }

Tokens sweep(const std::string& seed, const std::string& count, const std::function<double(Draw&)>& at) {
  Draw r = drawer(static_cast<std::uint32_t>(u(seed)));
  std::vector<double> out(u(count));
  for (double& x : out) x = at(r);
  return {sha_doubles(out)};
}

double noise(const std::string& kind, Draw& r) {
  if (kind == "hash2") { const auto v = take<3>(r); return hash2(wide(v[0]), wide(v[1]), whole(v[2], 1000)); }
  if (kind == "hash3") { const auto v = take<4>(r); return hash3(wide(v[0]), wide(v[1]), wide(v[2]), whole(v[3], 1000)); }
  if (kind == "vnoise2") { const auto v = take<3>(r); return vnoise2(field(v[0]), field(v[1]), whole(v[2], 1000)); }
  if (kind == "wrap") { const auto v = take<4>(r); return wrap_noise2(field(v[0]), field(v[1]), 1 + whole(v[2], 64), whole(v[3], 1000)); }
  if (kind == "fbm2") { const auto v = take<4>(r); return fbm2(field(v[0]), field(v[1]), whole(v[2], 1000), 1 + whole(v[3], 6)); }
  const auto v = take<7>(r);
  return loop_fbm2(field(v[0]), field(v[1]), (v[2] - 0.5) * 16, (v[3] - 0.5) * 16, v[4], whole(v[5], 1000), 1 + whole(v[6], 6));
}

const std::vector<double> kPolyX = {0.2, 1, 1.2, 0.6, 0.3}, kPolyY = {-1, -0.8, 0.4, 0.9, 0.2};
const std::vector<double> kPlanes = {1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, -0.6, -0.6, -0.5, 0.8};

double sdf(const std::string& kind, Draw& r) {
  if (kind == "sphere") { const auto v = take<4>(r); return sd_sphere(c(v[0]), c(v[1]), c(v[2]), v[3] * 2); }
  if (kind == "box") { const auto v = take<7>(r); return sd_box(c(v[0]), c(v[1]), c(v[2]), v[3] * 2, v[4] * 2, v[5] * 2, v[6] * 0.2); }
  if (kind == "torus") { const auto v = take<5>(r); return sd_torus(c(v[0]), c(v[1]), c(v[2]), v[3] * 2, v[4]); }
  if (kind == "cylinder") { const auto v = take<6>(r); return sd_cylinder(c(v[0]), c(v[1]), c(v[2]), v[3] * 2, v[4] * 2, v[5] * 0.2); }
  if (kind == "capsule") { const auto v = take<10>(r); return sd_capsule(c(v[0]), c(v[1]), c(v[2]), c(v[3]), c(v[4]), c(v[5]), c(v[6]), c(v[7]), c(v[8]), v[9]); }
  if (kind == "capsuleBall") { const auto v = take<7>(r); return sd_capsule(c(v[3]), c(v[4]), c(v[5]), c(v[0]), c(v[1]), c(v[2]), c(v[0]), c(v[1]), c(v[2]), v[6]); }
  if (kind == "hex") { const auto v = take<5>(r); return sd_hex_prism(c(v[0]), c(v[1]), c(v[2]), v[3] * 2, v[4] * 2); }
  if (kind == "smin") { const auto v = take<3>(r); return smin(c(v[0]), c(v[1]), 0.05 + v[2]); }
  if (kind == "polygon") { const auto v = take<2>(r); return sd_polygon(c(v[0]), c(v[1]), kPolyX, kPolyY); }
  if (kind == "lathe") {
    static const std::pair<double, double> points[] = {{0, -1}, {0.7, -0.9}, {0.5, 0.1}, {0.9, 0.8}, {0, 1}};
    static const Profile prof = profile(points);
    const auto v = take<4>(r);
    return sd_lathe(c(v[0]) / 2, c(v[1]) / 2, c(v[2]) / 2, prof, v[3] * 0.1);
  }
  const auto v = take<3>(r);
  return sd_planes(c(v[0]), c(v[1]), c(v[2]), kPlanes);
}

std::vector<std::array<double, 3>> colours_of(const json::Value& v) {
  std::vector<std::array<double, 3>> out;
  for (const json::Value& c : v.as_array()) out.push_back({c[0].as_number(), c[1].as_number(), c[2].as_number()});
  return out;
}
std::string rows(const std::vector<Rgb>& list) {
  std::string out;
  for (const Rgb& c : list) out += std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + ";";
  return out;
}

/** A case's frames from its seed: most of a frame held, a patch redrawn, so delta boxes and merged frames both get used. */
Tokens gif(const Tokens& in) {
  const json::Value c = json::parse(s_of(in.at(0)));
  const int w = static_cast<int>(c["width"].as_number()), h = static_cast<int>(c["height"].as_number()), colours = static_cast<int>(c["colours"].as_number());
  const auto n = static_cast<std::size_t>(w * h);
  Draw r = drawer(static_cast<std::uint32_t>(c["seed"].as_number()));
  std::vector<std::array<std::uint8_t, 3>> palette;
  for (int i = 0; i < colours; ++i) {
    const auto a = take<3>(r);
    palette.push_back({static_cast<std::uint8_t>(std::floor(a[0] * 256)), static_cast<std::uint8_t>(std::floor(a[1] * 256)), static_cast<std::uint8_t>(std::floor(a[2] * 256))});
  }
  const json::Value* once = c.find("once");
  GifWriter writer(w, h, palette, static_cast<int>(c["loop"].as_number()), once && once->as_bool());
  std::vector<std::uint8_t> pixels(n);
  for (std::uint8_t& p : pixels) p = static_cast<std::uint8_t>(std::floor(r() * colours));
  for (int frame = 0; frame < static_cast<int>(c["frames"].as_number()); ++frame) {
    if (r() > 0.3) {
      const auto a = take<4>(r);
      const int x0 = static_cast<int>(std::floor(a[0] * w)), y0 = static_cast<int>(std::floor(a[1] * h)), bw = static_cast<int>(std::floor(a[2] * 12)), bh = static_cast<int>(std::floor(a[3] * 12));
      for (int y = y0; y < h && y < y0 + bh; ++y) {
        for (int x = x0; x < w && x < x0 + bw; ++x) pixels[static_cast<std::size_t>(y * w + x)] = static_cast<std::uint8_t>(std::floor(r() * colours));
      }
    }
    writer.add(pixels, 1 + static_cast<int>(std::floor(r() * 6)));
  }
  const std::vector<std::uint8_t> file = writer.finish();
  return {u(file.size()), s(sha256_hex(file))};
}

}  // namespace

void add_maths_ops(Table& t) {
  t["maths.noise"] = [](const Tokens& in) { const std::string k = s_of(in.at(0)); return sweep(in.at(1), in.at(2), [&](Draw& r) { return noise(k, r); }); };
  t["maths.sdf"] = [](const Tokens& in) { const std::string k = s_of(in.at(0)); return sweep(in.at(1), in.at(2), [&](Draw& r) { return sdf(k, r); }); };
  t["maths.host.ellipsoid"] = [](const Tokens& in) {
    return sweep(in.at(0), in.at(1), [](Draw& r) { const auto v = take<6>(r); return sd_ellipsoid(c(v[0]), c(v[1]), c(v[2]), 0.1 + v[3] * 2, 0.1 + v[4] * 2, 0.1 + v[5] * 2); });
  };
  t["maths.host.curl"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in.at(1)); ++i) {
      const auto v = take<4>(r);
      for (const double x : curl_noise(c(v[0]), c(v[1]), c(v[2]), v[3] * 100)) out.push_back(x);
    }
    return Tokens{sha_doubles(out)};
  };
  t["maths.host.srgb"] = [](const Tokens&) {
    std::vector<double> out(256);
    for (int i = 0; i < 256; ++i) out[static_cast<std::size_t>(i)] = srgb8_to_linear(i);
    return Tokens{sha_doubles(out)};
  };
  t["gif.encode"] = gif;
  t["target.profile"] = [](const Tokens& in) {
    const TargetProfile& p = target_profile(s_of(in.at(0)));
    return Tokens{s(p.id), s(p.label), s(p.kind), u(static_cast<unsigned long long>(p.width)), u(static_cast<unsigned long long>(p.height)), u(static_cast<unsigned long long>(p.palette_limit)), u(static_cast<unsigned long long>(p.channel_bits)), u(static_cast<unsigned long long>(p.screen)), d(p.dither), s(p.hardware)};
  };
  t["target.555"] = [](const Tokens& in) {
    std::string out;
    for (const std::array<double, 3>& c : colours_of(json::parse(s_of(in.at(0))))) {
      const int w = rgb555(c);
      const Rgb back = from_rgb555(w);
      out += std::to_string(w) + ":" + std::to_string(back[0]) + "," + std::to_string(back[1]) + "," + std::to_string(back[2]) + ";";
    }
    return Tokens{s(out)};
  };
  t["target.reduce"] = [](const Tokens& in) { return Tokens{s(rows(reduce_colours(colours_of(json::parse(s_of(in.at(0)))), static_cast<int>(u(in.at(1))))))}; };
  t["target.adapt"] = [](const Tokens& in) { return Tokens{s(rows(adapt_target_palette(colours_of(json::parse(s_of(in.at(0)))), s_of(in.at(1)))))}; };
  t["maths.fnv"] = [](const Tokens& in) { const std::string x = s_of(in.at(0)); return Tokens{u(fnv1a32(x)), d(fnv1a32_signed(x))}; };
  t["maths.tag"] = [](const Tokens& in) { return Tokens{u(seed_tag_hash(s_of(in.at(0)), s_of(in.at(1))))}; };
  t["maths.mulberry"] = [](const Tokens& in) {
    Mulberry32 st(static_cast<std::uint32_t>(u(in.at(0))));
    std::vector<double> out(u(in.at(1)));
    const std::size_t half = out.size() / 2 + out.size() % 2;
    for (std::size_t i = 0; i < half; ++i) out[i] = st.next();
    const std::uint32_t kept = st.state();
    st.next();
    st.next();
    st.restore(kept);
    st.next();
    st.next();
    for (std::size_t i = out.size() / 2; i < out.size(); ++i) out[i] = st.next();
    return Tokens{u(kept), sha_doubles(out)};
  };
}

}  // namespace keel::vectors
