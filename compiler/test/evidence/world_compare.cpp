// The whole of ship.mol as one tick loop, through the molten_world.hpp the compiler wrote: two teams meet, shoot and hit,
// the player docks. Everything the engine provides is the plainest thing that works, because what's on trial here
// is the queue, `every`, spawn and end. It prints one digest of every column a tick touched, then what it counted.
#include <bit>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "molten_world.hpp"
using namespace space;

namespace stubs {
flight::Home home;
long dock_asks = 0, thinks = 0;
std::optional<Place> Home_dock(const flight::Home&, const flight::Flight&) { dock_asks += 1; return Place{"Ring", "Home"}; }
bool spheres_hit(mol::Vec3 at, mol::Vec3, const mol::Row<ship::ShipsFace>& s) {
  const mol::Vec3 d = s.face->flight[s.i].at - at;
  return flight::dot(d, d) < 40.0 * 40.0;
}
namespace input { flight::Stick stick; bool dock = false, fire = false; }
namespace stick { flight::Stick idle; }
namespace pilot {
template <class T> flight::Stick stick(const flight::Flight&, const std::optional<mol::Row<ship::ShipsFace>>&, const T& near) {
  thinks += 1;
  flight::Stick s;
  s.throttle = near.empty() ? 0.25 : 0.5;
  s.assist = true;
  return s;
}
}
namespace weapons {
Weapon of(ships::WeaponKind kind) { return {kind, 0.5, 0.01, 1200, 2, 40, 1, 1}; }
std::optional<mol::Vec3> aim(const flight::Flight& f, mol::Vec3, const std::optional<mol::Row<ship::ShipsFace>>& prey, const Weapon&) {
  if (!prey.has_value()) return std::nullopt;
  const mol::Vec3 d = prey->face->flight[prey->i].at - f.at;
  return d / mol::length(d);
}
}
namespace trade {
Ledger new_ledger() { return {}; }
std::string arrive(Ledger& ledger, const Place& place, double day) { ledger.day = day; ledger.credits += 1; return "at " + place.name; }
}
namespace draw {
long calls = 0;
template <class T0> Art mesh(const T0&, mol::Vec3, const flight::Quat&, const damage::Damage&) { calls += 1; return {}; }
Art plume(const std::vector<ships::Thruster>&, double) { calls += 1; return {}; }
Art bubble(double, double) { calls += 1; return {}; }
Art glow(mol::Vec3, ships::WeaponKind) { calls += 1; return {}; }
}
namespace show {
Art readout(double) { draw::calls += 1; return {}; }
Art bar(double) { draw::calls += 1; return {}; }
Art flag(Flag) { draw::calls += 1; return {}; }
Art marker(mol::Vec3) { draw::calls += 1; return {}; }
}
}

struct Digest {
  uint64_t h = 0xcbf29ce484222325ull;
  void word(uint64_t w) { for (int i = 0; i < 64; i += 8) { h ^= (w >> i) & 255; h *= 0x100000001b3ull; } }
  void real(double x) { word(std::bit_cast<uint64_t>(x)); }
  void vec(mol::Vec3 v) { real(v.x); real(v.y); real(v.z); }
};

static int fails = 0;
static void expect(const char* what, long got, long want) {
  if (got == want) return;
  std::printf("FAIL %s: %ld, want %ld\n", what, got, want);
  fails += 1;
}

// Far out in empty space, at rest, one origin to itself.
static flight::Flight flying(double x) {
  flight::Flight f;
  f.at = {x, 0, 0};
  f.offset = f.at;
  f.place = f.at;
  f.up = {1, 0, 0};
  f.altitude = x - 1;
  f.attitude = {0, 0, 0, 1};
  f.last = f.attitude;
  f.origin.threshold = 100000;
  f.origin.speed = 100000;
  f.limit = 800;
  f.under = 800;
  return f;
}

static void add_ship(molten_world::World& w, uint64_t id, uint8_t team, bool player, double x, bool hunts = false) {
  ship::ShipNew n;
  n.id = {id};
  n.seed = uint32_t(id) * 0x9e3779b1u;
  n.role = ships::ShipRole::fighter;
  n.team = team;
  n.player = player;
  n.start = flying(x);
  ship::spawn_Ship(w.space_ship_Ships, n);
  auto& t = w.space_ship_Ships;
  if (hunts) t.target[t.count - 1] = stubs::Id{id ^ 1};  // Each ship hunts the one across from it.
}

// `deliver`, alone: key order, sent order inside a key, and a key with no row lands nowhere.
static std::string delivered() {
  std::vector<std::pair<int, int>> queue = {{7, 1}, {3, 2}, {9, 3}, {3, 4}, {5, 5}};
  std::vector<int> keys = {9, 3, 7}, landed;
  mol::deliver(queue, keys, [&](size_t row, int e) { landed.push_back(int(row) * 10 + e); });
  std::string out;
  for (int v : landed) out += std::to_string(v) + " ";
  return out;
}

int main() {
  molten_world::World w;
  molten_world::start(w);
  expect("start makes one game", long(w.space_dock_games.count), 1);
  stubs::home.gm = 1e9;
  stubs::home.radius = 1;
  stubs::input::stick.assist = true;
  for (uint64_t i = 0; i < 6; i += 1) add_ship(w, i, uint8_t(i & 1), i == 0, 500000 + double(i) * 300, true);
  auto& ships = w.space_ship_Ships;
  auto& bolts = w.space_ship_Bolts;
  stubs::input::fire = true;

  Digest d;
  long bolts_seen = 0, bolts_gone = 0, hits_late = 0;
  const int ticks = 601;
  for (int tick = 0; tick < ticks; tick += 1) {
    std::vector<double> shields = ships.shield;
    const size_t queued = w.space_ship_out.hit_.size();
    molten_world::step(w);
    for (size_t r = 0; r < bolts.count; r += 1) bolts_seen += bolts.born[r] == w.tick - 1;
    // Hits sent this tick haven't landed: a shield only ever falls on a tick that started with a hit queued.
    bool fell = false;
    for (size_t r = 0; r < ships.count; r += 1) fell = fell || ships.shield[r] < shields[r];
    if (fell && queued == 0) hits_late += 1;
    for (size_t r = 0; r < ships.count; r += 1) {
      d.vec(ships.flight[r].at);
      d.vec(ships.flight[r].velocity);
      d.real(ships.shield[r]);
      d.real(ships.heat[r]);
      expect("a flight stays finite", std::isfinite(ships.flight[r].at.x), 1);
      d.word(uint64_t(ships.shield_wait[r]));
    }
    d.word(bolts.count);
    for (size_t r = 0; r < bolts.count; r += 1) d.vec(bolts.aim[r]);
  }
  bolts_gone = bolts_seen - long(bolts.count);
  // `think every 6` on the five rows the player isn't: ticks 0, 6, ... 600.
  expect("think every 6, five rows, 101 turns", stubs::thinks, 505);
  expect("no hit landed the tick it was sent", hits_late, 0);
  expect("bolts spawned", bolts_seen > 0, 1);
  expect("bolts ended", bolts_gone > 0, 1);
  std::printf("%016llx bolts %ld ended %ld alive %zu\n", static_cast<unsigned long long>(d.h), bolts_seen, bolts_gone, bolts.count);

  // A bolt set right on ship 3: gone at once, hit lands the next tick, and a bolt that expires the same tick ends once.
  {
    molten_world::World q;
    molten_world::start(q);
    stubs::input::fire = false;
    for (uint64_t i = 2; i < 4; i += 1) add_ship(q, i, uint8_t(i & 1), false, double(i) * 30000);
    q.space_ship_ShipsFace = ship::snapshot(q.space_ship_Ships);
    stubs::Weapon gun = stubs::weapons::of(ships::WeaponKind{});
    gun.energy = 25;
    gun.life = 0;
    ship::spawn_Bolt(q.space_ship_Bolts, {1, {2}, gun, {90000, 0, 0}, {}, {1, 0, 0}, 0});
    const double full = q.space_ship_Ships.shield[1];
    molten_world::step(q);
    expect("the struck bolt ended", long(q.space_ship_Bolts.count), 0);
    expect("ended both ways, one row went", long(q.space_ship_Ships.count), 2);
    expect("the shield hasn't moved yet", q.space_ship_Ships.shield[1] == full, 1);
    molten_world::step(q);
    expect("the hit landed a tick later", q.space_ship_Ships.shield[1] < full, 1);
    expect("and on nobody else", q.space_ship_Ships.shield_wait[0], 0);
  }

  // A bolt with its whole life ahead of it still stops at what it hits.
  {
    molten_world::World q;
    molten_world::start(q);
    add_ship(q, 2, 0, false, 500000);
    add_ship(q, 3, 1, false, 590000);
    q.space_ship_ShipsFace = ship::snapshot(q.space_ship_Ships);
    stubs::Weapon gun = stubs::weapons::of(ships::WeaponKind{});
    gun.life = 1000;
    ship::spawn_Bolt(q.space_ship_Bolts, {1, {2}, gun, {590000, 0, 0}, {}, {1, 0, 0}, 0});
    molten_world::step(q);
    expect("a strike ends the bolt", long(q.space_ship_Bolts.count), 0);
  }

  // A send to a row that's gone lands nowhere: ship 3 leaves between the send and the landing.
  {
    molten_world::World q;
    molten_world::start(q);
    add_ship(q, 2, 0, false, 500000);
    add_ship(q, 3, 1, false, 90000);
    q.space_ship_out.hit_.push_back({stubs::Id{44}, ship::hit{{44}, 25, 1, 1, {}, {2}}});
    molten_world::step(q);
    expect("nobody took it", q.space_ship_Ships.shield_wait[0] + q.space_ship_Ships.shield_wait[1], 0);
  }

  // Docking: asked this tick, lands next tick, and then the world stands still until the player undocks.
  {
    molten_world::World q;
    molten_world::start(q);
    add_ship(q, 0, 0, true, 500000);
    stubs::input::dock = true;
    molten_world::step(q);
    stubs::input::dock = false;
    expect("asked once", stubs::dock_asks, 1);
    expect("not docked the tick it asked", q.space_dock_games.docked[0].has_value(), 0);
    molten_world::step(q);
    expect("docked next tick", q.space_dock_games.docked[0].has_value(), 1);
    expect("the books ran", q.space_dock_games.ledger[0].credits, 1);
    const int64_t at = q.tick;
    molten_world::step(q);
    molten_world::step(q);
    expect("docked, the sim stands still", long(q.tick), long(at));
    dock::action_undock(q.space_dock_games);
    molten_world::step(q);
    expect("undocked, it runs", long(q.tick), long(at) + 1);
  }

  molten_world::draw(w);
  // Six meshes and plumes, shields where they're up, then six player lines at most, then a glow a bolt.
  expect("draw reached the stubs", stubs::draw::calls >= 12, 1);
  std::printf("deliver %s\n", delivered().c_str());
  std::printf("%s\n", fails == 0 ? "world held" : "world failed");
  return fails == 0 ? 0 : 1;
}
