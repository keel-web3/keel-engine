// The compiled ship generator, in the same lines ship-digest.mjs prints from the real one.
#include <cstdio>
#include <string>
#include <vector>
#include "ships.hpp"

using namespace space::ships;
static uint64_t fnv(const void* data, size_t bytes) {
  uint64_t h = 0xcbf29ce484222325ull;
  const unsigned char* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < bytes; i += 1) { h ^= p[i]; h *= 0x100000001b3ull; }
  return h;
}
static uint64_t of(const std::vector<float>& v) { return fnv(v.data(), v.size() * sizeof(float)); }
static void add3(std::vector<double>& f, mol::Vec3 v) { f.push_back(v.x); f.push_back(v.y); f.push_back(v.z); }

int main() {
  for (int i = 0; i < 200; i += 1) {
    uint32_t seed = uint32_t(i + 1) * 0x9e3779b1u;
    for (int r = 0; r < 3; r += 1) {
      ShipRole role = r == 0 ? ShipRole::fighter : r == 1 ? ShipRole::gunship : ShipRole::freighter;
      Design d = design(seed, role, 1.0);
      int n = part_count(d);
      printf("%u %s %d %016llx", seed, r == 0 ? "fighter" : r == 1 ? "gunship" : "freighter", n, (unsigned long long)of(whole_ship(d)));
      for (int p = 0; p < n; p += 1) {
        auto art = packed(mesh_of(d, p), p);
        printf(" %zu:%016llx", art.size() / 8, (unsigned long long)of(art));
      }
      auto parts = specs(d);
      std::vector<double> f;
      for (auto& p : parts) { add3(f, p.lo); add3(f, p.hi); f.push_back(p.tough); f.push_back(p.parent); f.push_back(p.hangs); f.push_back(p.vital); f.push_back(p.weight); }
      for (auto& s : all_spheres(parts)) { f.push_back(s.part); add3(f, s.at); f.push_back(s.r); }
      for (auto& h : d.hardpoints) { f.push_back(h.part); add3(f, h.at); f.push_back(h.weapon == WeaponKind::pulse ? 0 : h.weapon == WeaponKind::slug ? 1 : 2); }
      for (auto& t : d.thrusters) { f.push_back(t.part); add3(f, t.at); f.push_back(t.radius); }
      auto& c = d.spec;
      f.insert(f.end(), {c.forward, c.reverse, c.lateral, c.vertical});
      add3(f, c.rate); add3(f, c.spin);
      f.insert(f.end(), {c.ground_speed, c.top_speed, c.clearance, d.mass, d.shield.capacity, d.shield.regen, d.shield.delay});
      add3(f, d.colours.hull); add3(f, d.colours.trim); add3(f, d.colours.glow);
      f.push_back(ship_bound(parts));
      printf(" %016llx\n", (unsigned long long)fnv(f.data(), f.size() * 8));
    }
  }
}
