// Replays the recorded sticks through the compiled `fly` rule and the hand-written flight, side by side.
// Prints two digests of every tick of every ship, in the order flight-replay.mjs takes them. The engine names
// `fly` calls are the replay's: the recorded stick. Each hull's wear is real Damage, set to the recorded value.
// Build with -DGEN=... the folder of ship.hpp, and -I the folder of flight-world.inc.
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "ship.hpp"
#include "flight_hand.hpp"

static double D(uint64_t bits) { return std::bit_cast<double>(bits); }
#include "flight-world.inc"

namespace space::ship {}
using space::flight::Flight;
namespace stubs { space::flight::Home home; }
namespace stubs::input { space::flight::Stick stick; }
struct Digest {
  uint64_t h = 0xcbf29ce484222325ull;
  void word(uint64_t w) { for (int i = 0; i < 64; i += 8) { h ^= (w >> i) & 255; h *= 0x100000001b3ull; } }
  void real(double x) { word(std::bit_cast<uint64_t>(x)); }
  void num(int64_t x) { word(uint64_t(x)); }
};

static space::flight::Spec spec_of(const Row& r) {
  const double* s = r.spec;
  return {s[0], s[1], s[2], s[3], {s[4], s[5], s[6]}, {s[7], s[8], s[9]}, s[10], s[11], s[12]};
}

int main(int argc, char** argv) {
  int every = argc > 2 ? atoi(argv[2]) : 0;
  std::vector<double> sticks(TICKS * ROWS * COLUMNS);
  FILE* in = fopen(argv[1], "rb");
  if (!in || fread(sticks.data(), sizeof(double), sticks.size(), in) != sticks.size()) { puts("no replay file"); return 2; }
  fclose(in);

  auto& home = stubs::home;
  home.gm = GM; home.radius = RADIUS;
  space::terrain::Body land{LAND_SEED, LAND_RADIUS, LAND_DRY, space::terrain::Flat{LAND_FLAT[0], LAND_FLAT[1], LAND_FLAT[2], LAND_FLAT[3], LAND_FLAT[4], LAND_FLAT[5]}};
  home.land = land;
  home.count = int32_t(BODIES);
  for (size_t i = 0; i < BODIES; i += 1) home.bodies[i] = {{BODY[i][0], BODY[i][1], BODY[i][2]}, BODY[i][3]};

  space::ship::Ships compiled;
  compiled.count = ROWS;
  std::vector<flight_hand::Ship> hand(ROWS);
  for (size_t r = 0; r < ROWS; r += 1) {
    const Row& row = ROW[r];
    auto spec = spec_of(row);
    compiled.id.push_back({uint64_t(r)});
    compiled.team.push_back(uint8_t(row.team));
    compiled.player.push_back(row.player);
    compiled.orders.push_back({});
    compiled.design_spec.push_back(spec);
    space::damage::DamageModel model;
    model.parts.resize(2);
    model.parts[0].role = space::damage::Role::engine;
    model.parts[1].role = space::damage::Role::wing;
    compiled.data_damage.push_back(model);
    compiled.data_spheres.push_back({});
    compiled.parts.push_back({});
    compiled.flight.push_back(space::flight::placed(space::flight::position_at({row.at[0], row.at[1], row.at[2]}), {row.velocity[0], row.velocity[1], row.velocity[2]}, {row.attitude[0], row.attitude[1], row.attitude[2], row.attitude[3]}, row.threshold, row.speed, spec, home, mol::inf));
    compiled.shield.push_back(0);
    compiled.heat.push_back(0);
    compiled.design_shield_capacity.push_back(1);

    auto& s = hand[r];
    const double* q = row.spec;
    s.spec = {q[0], q[1], q[2], q[3], {{q[4], q[5], q[6]}}, {{q[7], q[8], q[9]}}, q[10], q[11], q[12]};
    s.threshold = row.threshold; s.originSpeed = row.speed;
    s.gravity = [](flight_hand::V3 at, flight_hand::V3& out) {
      double r2 = at[0] * at[0] + at[1] * at[1] + at[2] * at[2], k = -GM / (r2 * sqrt(r2));
      out[0] = at[0] * k; out[1] = at[1] * k; out[2] = at[2] * k;
    };
    s.ground = [land](flight_hand::V3 at, flight_hand::V3& up) {
      double l = sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
      up[0] = at[0] / l; up[1] = at[1] / l; up[2] = at[2] / l;
      return l - RADIUS - space::terrain::surface_at({up[0], up[1], up[2]}, land);
    };
    s.clearance = [](flight_hand::V3 at) {
      double best = mol::inf;
      for (size_t b = 0; b < BODIES; b += 1) {
        double x = BODY[b][0] - at[0], y = BODY[b][1] - at[1], z = BODY[b][2] - at[2], d = sqrt(x * x + y * y + z * z) - BODY[b][3];
        if (d < best) best = d;
      }
      return best;
    };
    s.placeAt(flight_hand::position(row.at[0], row.at[1], row.at[2]), {{row.velocity[0], row.velocity[1], row.velocity[2]}}, {row.attitude[0], row.attitude[1], row.attitude[2], row.attitude[3]});
  }

  Digest a, b;
  mol::Report report;
  size_t cruise = 0, ground = 0, locked = 0, rebase_far = 0;
  for (size_t t = 0; t < TICKS; t += 1) {
    double caps[ROWS];
    for (size_t r = 0; r < ROWS; r += 1) {
      const double* s = &sticks[(t * ROWS + r) * COLUMNS];
      space::flight::Stick stick{s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7] != 0, s[8] != 0};
      if (ROW[r].player) stubs::input::stick = stick; else compiled.orders[r] = stick;
      compiled.parts[r].changed = {{0, s[9], 0}, {1, s[10], 0}};
      caps[r] = mol::inf;
      for (size_t k = 0; k < ROWS; k += 1) {
        if (ROW[k].team == ROW[r].team) continue;
        flight_hand::V3 x = flight_hand::offset(hand[k].worldOf(), {}), y = flight_hand::offset(hand[r].worldOf(), {});
        double dx = x[0] - y[0], dy = x[1] - y[1], dz = x[2] - y[2];
        if (dx * dx + dy * dy + dz * dz < 15000.0 * 15000.0) caps[r] = 600;
      }
    }
    auto face = space::ship::snapshot(compiled);
    space::ship::fly(compiled, face);
    for (size_t r = 0; r < ROWS; r += 1) {
      Flight& f = compiled.flight[r];
      for (int i = 0; i < 3; i += 1) {
        a.num(i == 0 ? f.origin.at.sx : i == 1 ? f.origin.at.sy : f.origin.at.sz);
        const double* axis = nullptr;
        auto of = [&](const mol::Vec3& v) { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
        (void)axis;
        a.real(of(f.origin.at.l)); a.real(of(f.origin.velocity)); a.real(of(f.offset)); a.real(of(f.drift)); a.real(of(f.spin));
      }
      a.real(f.attitude.x); a.real(f.attitude.y); a.real(f.attitude.z); a.real(f.attitude.w);
      a.real(f.altitude); a.real(f.limit); a.real(f.impact); a.num(f.cruising); a.num(f.grounded);
      f.impact = 0;
      auto v = space::flight::view(f, 0.25);
      for (int i = 0; i < 3; i += 1) {
        auto of = [&](const mol::Vec3& w) { return i == 0 ? w.x : i == 1 ? w.y : w.z; };
        a.num(i == 0 ? v.at.sx : i == 1 ? v.at.sy : v.at.sz);
        a.real(of(v.at.l)); a.real(of(v.velocity));
      }
      a.real(v.attitude.x); a.real(v.attitude.y); a.real(v.attitude.z); a.real(v.attitude.w);
      cruise += f.cruising; ground += f.grounded; locked += caps[r] != mol::inf;

      auto& s = hand[r];
      const double* st = &sticks[(t * ROWS + r) * COLUMNS];
      s.cap = caps[r];
      s.thrustLeft = 0.25 + 0.75 * st[9];
      s.turnLeft = 0.4 + 0.6 * st[10];
    }
    for (size_t r = 0; r < ROWS; r += 1) {
      auto& s = hand[r];
      const double* st = &sticks[(t * ROWS + r) * COLUMNS];
      s.tick({st[0], st[1], st[2], st[3], st[4], st[5], st[6], st[7] != 0, st[8] != 0});
      for (int i = 0; i < 3; i += 1) { b.num(s.originAt.s[i]); b.real(s.originAt.l[i]); b.real(s.originVelocity[i]); b.real(s.p[i]); b.real(s.v[i]); b.real(s.spin[i]); }
      b.real(s.attitude.x); b.real(s.attitude.y); b.real(s.attitude.z); b.real(s.attitude.w);
      b.real(s.altitude); b.real(s.limit); b.real(s.takeImpact()); b.num(s.cruising); b.num(s.grounded);
      s.debt = 0.25;
      auto v = s.view();
      for (int i = 0; i < 3; i += 1) { b.num(v.at.s[i]); b.real(v.at.l[i]); b.real(v.velocity[i]); }
      b.real(v.attitude.x); b.real(v.attitude.y); b.real(v.attitude.z); b.real(v.attitude.w);
    }
    space::ship::always_Ship(compiled, report);
    if (every && (t + 1) % every == 0) printf("%zu %016llx %016llx\n", t + 1, (unsigned long long)a.h, (unsigned long long)b.h);
  }
  printf("%016llx %016llx ticks %zu cruising %zu grounded %zu locked %zu always-failed %zu\n", (unsigned long long)a.h, (unsigned long long)b.h, size_t(TICKS * ROWS), cruise, ground, locked, size_t(report.failures));
  return 0;
}
