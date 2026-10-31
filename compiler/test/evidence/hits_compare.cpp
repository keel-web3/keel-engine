// The same recorded-by-formula hits on real ships, against hits-expected.mjs and the real damage model.
// Each ship takes blows until it's dead or out of blows, then every gun and wing is lost in turn on a fresh hull.
#include <cstdio>
#include <string>
#include <vector>
#include "wreck.hpp"
using namespace space;
static uint64_t mixin(uint64_t h, const void* data, size_t n) {
  const unsigned char* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < n; i += 1) { h ^= p[i]; h *= 0x100000001b3ull; }
  return h;
}
static uint64_t mix_text(uint64_t h, const std::string& s) { return mixin(h, s.data(), s.size()); }
struct Dice {
  uint32_t s;
  double next() { s = s * 1664525u + 1013904223u; return double(s) / 4294967296.0; }
};
static uint64_t mix_state(uint64_t h, const damage::DamageModel& m, const damage::Damage& d) {
  for (size_t i = 0; i < m.parts.size(); i += 1) {
    double health = damage::health_of(d, int32_t(i));
    unsigned char state = damage::state_of(d, int32_t(i));
    h = mixin(h, &health, 8);
    h = mixin(h, &state, 1);
  }
  unsigned char dead = d.dead;
  return mixin(h, &dead, 1);
}
int main() {
  const ships::ShipRole roles[] = {ships::ShipRole::fighter, ships::ShipRole::gunship, ships::ShipRole::freighter};
  uint64_t all = 0xcbf29ce484222325ull;
  long hits = 0, found = 0, kept = 0, full = 0;
  for (int i = 0; i < 30; i += 1) {
    uint32_t seed = uint32_t(i + 1) * 0x9e3779b1u;
    for (auto role : roles) {
      hull::ship_recipe shape{seed, role, 1};
      hull::hull_data_recipe hull{seed, role, 1};
      auto data = hull.identity();
      auto rows = hull::ship_recipe::rows(shape.identity());
      wreck::Wrecks t;
      t.count = 1;
      t.data_damage.push_back(data.damage);
      t.data_spheres.push_back(data.spheres);
      t.struck.push_back(-1);
      t.parts.push_back(damage::intact());
      t.design.push_back(shape.identity());
      Dice dice{seed};
      double r = data.bound;
      for (int k = 0; k < 400; k += 1) {
        mol::Vec3 at{(dice.next() * 2 - 1) * r, (dice.next() * 2 - 1) * r * 0.4, (dice.next() * 2 - 1) * r};
        double energy = 50 + dice.next() * dice.next() * 40000;
        wreck::on_blow(t, 0, wreck::blow{energy, at});
        int32_t n = t.struck[0];
        std::string path = n < 0 ? "miss" : mol::path_of(rows, n);
        found += n >= 0;
        all = mix_text(all, path);
        all = mix_state(all, data.damage, t.parts[0]);
        all = mixin(all, &t.parts[0].blows, 4);
        double integrity = damage::integrity(data.damage, t.parts[0]);
        all = mixin(all, &integrity, 8);
        kept += long(t.parts[0].changed.size());
        full += long(data.damage.parts.size());
        hits += 1;
      }
      for (size_t g = 0; g < 4; g += 1) {
        t.parts[0] = damage::intact();
        wreck::on_shoot_gun(t, 0, wreck::shoot_gun{int32_t(g)});
        all = mix_state(all, data.damage, t.parts[0]);
      }
      t.parts[0] = damage::intact();
      wreck::on_cut(t, 0, wreck::cut{true});
      all = mix_state(all, data.damage, t.parts[0]);
      t.parts[0] = damage::intact();
      t.parts[0].blows = 1000;
      wreck::rot(t);
      all = mix_state(all, data.damage, t.parts[0]);
    }
  }
  printf("%016llx %ld %ld\n", (unsigned long long)all, hits, found);
  printf("sparse %ld of %ld\n", kept, full);

  // Two hulls of one key: one pointer, and wear stays on its own row.
  hull::ship_recipe one{7u, roles[1], 1}, two{7u, roles[1], 1};
  auto a = one.shared(), b = two.shared();
  uint64_t before = 0;
  for (const auto& p : *a) before ^= p.digest;
  wreck::Wrecks t;
  t.count = 2;
  auto data = hull::hull_data_recipe{7u, roles[1], 1}.identity();
  for (int k = 0; k < 2; k += 1) {
    t.data_damage.push_back(data.damage);
    t.data_spheres.push_back(data.spheres);
    t.struck.push_back(-1);
    t.parts.push_back(damage::intact());
    t.design.push_back(one.identity());
  }
  wreck::on_shoot_gun(t, 0, wreck::shoot_gun{0});
  uint64_t after = 0;
  for (const auto& p : *a) after ^= p.digest;
  printf("shared %d %zu %zu %d\n", a.get() == b.get(), t.parts[0].changed.size(), t.parts[1].changed.size(), before == after);
}
