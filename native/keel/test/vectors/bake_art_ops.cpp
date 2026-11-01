// The ops behind bake's instances, unit streams and art: vectors/tools/bake-art-ops.ts, op for op.
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_art.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

int drawn(Draw& r, int n) { return static_cast<int>(std::floor(r() * n)); }
template <class T>
std::string sha(const std::vector<T>& a) { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T)))); }

}  // namespace

void add_bake_art_ops(Table& t) {
  t["art.wall"] = [](const Tokens&) -> Tokens { return {sha(wall_art_pixels())}; };
  t["art.ground"] = [](const Tokens&) -> Tokens { return {sha(ground_art_pixels())}; };
  t["art.instances"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    SpriteInstances a(16);
    LayerInstances b(16);
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      std::array<double, 13> v;
      for (double& x : v) x = r() * 500 - 100;
      const bool x = a.push(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]);
      const bool y = b.push(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12]);
      out.push_back(x ? 1 : 0);
      out.push_back(y ? 1 : 0);
      out.push_back(a.count);
      out.push_back(b.count);
      if (i % 20 == 19) {
        for (const float q : a.data) out.push_back(static_cast<double>(q));
        for (const float q : b.data) out.push_back(static_cast<double>(q));
        a.clear();
        b.clear();
      }
    }
    return {sha(out)};
  };
  t["art.stream"] = [](const Tokens& in) -> Tokens {
    std::vector<double> out;
    for (const std::uint32_t unit : {0u, 1u, 7u, 65535u, 65536u, 65537u, 131073u, 1000000u}) {
      Stream st = layer_stream(s_of(in[0]), unit, s_of(in[1]));
      for (int i = 0; i < 16; i += 1) out.push_back(st.f());
    }
    return {sha(out)};
  };
  t["art.unit-frame"] = [](const Tokens& in) -> Tokens {
    Draw r = drawer(static_cast<std::uint32_t>(u(in[0])));
    std::vector<double> out;
    for (unsigned long long i = 0; i < u(in[1]); i += 1) {
      ClipInfo c;
      c.frames = 1 + drawn(r, 12);
      c.cycle = r() < 0.5 ? 0 : r() * 4;
      c.period = 0.2 + r() * 5;
      PopAnim a;
      a.speed = 0.88 + r() * 0.24;
      a.stride = 0.9 + r() * 0.2;
      a.idle = drawn(r, 5);
      a.phase = drawn(r, 64) / 64.0;
      const double dist = r() * 100, time = r() * 100;
      out.push_back(unit_frame(c, a, dist, time));
    }
    std::string styles;
    for (const std::string_view x : idle_styles) styles += (styles.empty() ? "" : ",") + std::string(x);
    return {sha(out), s(styles), sha(std::vector<double>(idle_period.begin(), idle_period.end())), u(1)};
  };
}

}  // namespace keel::vectors
