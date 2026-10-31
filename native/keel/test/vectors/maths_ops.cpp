// The ops behind the rest of packages/core: vectors/tools/maths-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "keel/curl.hpp"
#include "keel/hash.hpp"
#include "keel/noise.hpp"
#include "keel/sdf.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using Draw = std::function<double()>;

Draw drawer(std::uint32_t seed) {
  return [x = seed]() mutable {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x / 4294967296.0;
  };
}
std::string sha_doubles(const std::vector<double>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))));
}
// Calls take their arguments in order: C++ doesn't promise that inside one argument list, so each is drawn into a name first.
template <std::size_t N>
std::array<double, N> take(Draw& r) {
  std::array<double, N> v{};
  for (double& x : v) x = r();
  return v;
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
