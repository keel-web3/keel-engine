// packages/worldgen/src/dungeon-dress.ts.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <map>
#include <mutex>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_crawl.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using Pins = Value;
using Ids = std::vector<std::string>;

namespace {

bool walkable(int c) { return c != kWall && c != kPit && c != kWaterCell; }
double sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }

PropRule rule(double radius, const char* place, bool block, bool destructible = false, bool openable = false, const char* light = nullptr, bool back = false) {
  PropRule r;
  r.radius = radius;
  r.place = place;
  r.block = block;
  r.destructible = destructible;
  r.openable = openable;
  if (light) r.light = light;
  r.back = back;
  return r;
}

Pins obj(std::initializer_list<std::pair<const char*, Value>> list = {}) {
  Value v(json::Object{});
  for (const auto& [k, x] : list) v.set(k, x);
  return v;
}

std::string pick_of(Rng& R, std::initializer_list<const char*> list) {
  const std::vector<const char*> v(list);
  return R.pick(v);
}
int pick_n(Rng& R, std::initializer_list<int> list) {
  const std::vector<int> v(list);
  return R.pick(v);
}

struct Spot {
  int k, dir;
};
template <class Pred>
std::vector<Spot> keep(const std::vector<Spot>& list, const Pred& p) {
  std::vector<Spot> out;
  for (const Spot& s : list)
    if (p(s)) out.push_back(s);
  return out;
}

}  // namespace

const PropRules& dungeon_prop_rules() {
  static const PropRules list{
      {"torch", rule(0.2, "wall", false, false, false, "torch", true)}, {"brazier", rule(0.45, "floor", true, false, false, "brazier")}, {"candelabra", rule(0.3, "floor", false, false, false, "candle")},
      {"crystals", rule(0.5, "floor", true, false, false, "crystal")}, {"mushrooms", rule(0.3, "floor", false, false, false, "fungus")},
      {"barrel", rule(0.4, "corner", true, true)}, {"crate", rule(0.45, "corner", true, true)}, {"urn", rule(0.3, "wall", true, true)},
      {"chest", rule(0.5, "wall", true, false, true)}, {"bones", rule(0.5, "decal", false)}, {"skull-pile", rule(0.45, "corner", false)}, {"stain", rule(0.6, "decal", false)},
      {"rubble", rule(0.6, "floor", false)}, {"cobweb", rule(0.3, "corner", false, false, false, nullptr, true)}, {"chains", rule(0.2, "wall", false, false, false, nullptr, true)}, {"banner", rule(0.2, "wall", false, false, false, nullptr, true)},
      {"roots", rule(0.2, "wall", false, false, false, nullptr, true)}, {"bookshelf", rule(0.9, "wall", true, false, false, nullptr, true)}, {"table", rule(1, "centre", true, false, false, "candle")},
      {"weapon-rack", rule(0.8, "wall", true, false, false, nullptr, true)}, {"cage", rule(0.6, "floor", true)}, {"altar", rule(0.9, "centre", true, false, false, "candle")}, {"sarcophagus", rule(1.2, "centre", true)},
      {"tombstone", rule(0.4, "floor", true)}, {"throne", rule(1.1, "centre", true)}, {"statue", rule(0.5, "wall", true)}, {"stalagmite", rule(0.5, "floor", true)}, {"anvil", rule(0.45, "floor", true)},
      {"furnace", rule(0.45, "wall", true, false, false, "brazier", true)}, {"ore-cart", rule(0.6, "floor", true, true)},
      {"key", rule(0.35, "centre", false, false, false, "key")},
  };
  return list;
}

PropRule prop_rule_of(const Value& v) {
  PropRule r;
  r.radius = v["radius"].as_number();
  r.place = v["place"].as_string();
  r.block = v["block"].as_bool();
  r.destructible = v["destructible"].as_bool();
  r.openable = v["openable"].as_bool();
  r.light = detail::opt_string(v, "light");
  if (const Value* b = v.find("back"); b && !b->is_null()) r.back = b->as_bool();
  return r;
}

DressOptions dress_options_of(const Value& v) {
  DressOptions o;
  o.seed = detail::opt_string(v, "seed");
  o.tile = detail::opt_number(&v, "tile");
  o.density = detail::opt_number(&v, "density");
  if (const Value* r = v.find("rules"); r && !r->is_null()) {
    PropRules list;
    for (const auto& [name, x] : r->as_object()) list[name] = prop_rule_of(x);
    o.rules = std::move(list);
  }
  return o;
}

struct DressSteps::State {
  const Dungeon D;
  CrawlTheme theme;
  std::string seed;
  double tile;
  PropRules rules;
  double density;
  int w, d, s0, N;
  Rng Rn;
  std::vector<std::uint8_t> cells;
  bool caveish;
  int stage = 0, room_next = 0;
  bool finished = false;
  DungeonDressing result;

  std::vector<std::int16_t> room_of;
  std::vector<DressedRoom> rooms;
  std::vector<std::uint8_t> planned, lane, bridge, floor, decor, variant, blocked, used;
  std::vector<int> marks, pillars;
  int chasms = 0;
  std::vector<DressedDoor> doors;
  std::optional<Stairs> stairs_up, stairs_down;
  std::vector<DressedProp> props;
  std::vector<DressedLight> lights;
  std::vector<Rug> rugs;

  State(const Dungeon& dungeon, const CrawlTheme& t, const DressOptions& o)
      : D(dungeon), theme(t), seed(o.seed.value_or(dungeon.seed)), tile(o.tile.value_or(2)), rules(o.rules ? *o.rules : dungeon_prop_rules()), density(o.density.value_or(1)), w(dungeon.w), d(dungeon.d), s0(seed_of(seed, "dress:" + t.id)), N(w * d), Rn(s0), cells(dungeon.cells), caveish(dungeon.algorithm == "cave" || dungeon.algorithm == "drunkard") {}

  bool inside(int i, int j) const { return i >= 0 && j >= 0 && i < w && j < d; }
  int cell_at(int i, int j) const { return inside(i, j) ? cells[at(j * w + i)] : kWall; }
  bool is_wall(int i, int j) const { return cell_at(i, j) == kWall; }
  int room_at(int k) const { return k >= 0 && k < N ? room_of[at(k)] : -2; }
  std::array<double, 2> centre_of(int k) const { return {(k % w + 0.5) * tile, (k / w + 0.5) * tile}; }

  // ---------------------------------------------------------------- rooms
  void make_room(const std::vector<int>& list, std::string kind) {
    int i0 = w, j0 = d, i1 = 0, j1 = 0;
    for (const int k : list) {
      const int i = k % w, j = k / w;
      i0 = std::min(i0, i);
      j0 = std::min(j0, j);
      i1 = std::max(i1, i + 1);
      j1 = std::max(j1, j + 1);
    }
    const int id = static_cast<int>(rooms.size());
    for (const int k : list) room_of[at(k)] = static_cast<std::int16_t>(id);
    rooms.push_back({id, i0, j0, i1, j1, std::move(kind), list, {}});
  }
  std::string pick_kind() {
    if (theme.rooms.empty()) return "hall";
    return Rn.weighted(theme.rooms, [](const std::pair<std::string, double>& e) { return e.second; }).first;
  }
  std::optional<std::string> kind_in_name(const std::string& name) const {
    for (const std::string_view k : CRAWL_ROOM_KINDS)
      if (name.find(k) != std::string::npos) return std::string(k);
    return std::nullopt;
  }
  void stage_rooms() {
    room_of.assign(at(N), -1);
    const auto has = [](const std::optional<Cellat>& p, const Room& r) { return p && (*p)[0] >= r.x && (*p)[0] < r.x + r.w && (*p)[1] >= r.y && (*p)[1] < r.y + r.h; };
    if (!D.rooms.empty()) {
      for (const Room& room : D.rooms) {
        std::vector<int> list;
        for (int j = room.y; j < room.y + room.h; ++j)
          for (int i = room.x; i < room.x + room.w; ++i) {
            const int k = j * w + i;
            if (inside(i, j) && cells[at(k)] != kWall && room_of[at(k)] < 0 && cells[at(k)] != kDoor && cells[at(k)] != kLocked) list.push_back(k);
          }
        if (list.empty()) continue;
        const std::string tpl = room.template_id.value_or("");
        std::string kind;
        if (room.kind == "start" || has(D.start, room)) kind = "entry";
        else if (room.kind == "boss" || has(D.boss, room)) kind = "throne";
        else if (room.kind == "exit" || has(D.exit, room)) kind = "stairwell";
        else if (room.kind == "key" || has(D.key, room)) kind = "shrine";
        else if (room.kind == "treasure") kind = "vault";
        else if (tpl == "pool") kind = "well";
        else if (tpl == "crypt-row") kind = theme.id == "cave" ? "cavern" : theme.id == "forge" ? "forge" : "crypt";
        else if (tpl == "hall-pillars") kind = "hall";
        else if (!tpl.empty() && kind_in_name(tpl)) kind = *kind_in_name(tpl);
        else if (tpl.find("storeroom") != std::string::npos) kind = "storage";
        else if (tpl.find("colonnade") != std::string::npos) kind = "hall";
        else if (tpl.find("cistern") != std::string::npos) kind = "well";
        else kind = pick_kind();
        make_room(list, std::move(kind));
      }
    } else {
      const auto wide = [this](int k) {
        const int i = k % w, j = k / w;
        for (int dj = -1; dj <= 1; ++dj)
          for (int di = -1; di <= 1; ++di)
            if (!walkable(cell_at(i + di, j + dj))) return false;
        return true;
      };
      std::vector<int> order;
      for (int k = 0; k < N; ++k)
        if (walkable(cells[at(k)]) && wide(k)) order.push_back(k);
      std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return hash2(a, 1, s0) - hash2(b, 1, s0) < 0; });
      std::vector<int> seeds;
      for (const int k : order) {
        const int i = k % w, j = k / w;
        bool apart = true;
        for (const int q : seeds)
          if (std::max(std::abs(q % w - i), std::abs(q / w - j)) < 7) {
            apart = false;
            break;
          }
        if (apart) seeds.push_back(k);
      }
      std::vector<std::int32_t> dist(at(N), -1), owner(at(N), -1);
      std::vector<int> q;
      for (std::size_t n = 0; n < seeds.size(); ++n) {
        dist[at(seeds[n])] = 0;
        owner[at(seeds[n])] = static_cast<int>(n);
        q.push_back(seeds[n]);
      }
      for (std::size_t h = 0; h < q.size(); ++h) {
        const int k = q[h], i = k % w, j = k / w;
        if (dist[at(k)] >= 6) continue;
        for (std::size_t dir = 0; dir < 4; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
          if (!inside(a, b)) continue;
          const int n = b * w + a;
          if (dist[at(n)] < 0 && walkable(cells[at(n)])) {
            dist[at(n)] = dist[at(k)] + 1;
            owner[at(n)] = owner[at(k)];
            q.push_back(n);
          }
        }
      }
      std::vector<std::vector<int>> groups(seeds.size());
      for (int k = 0; k < N; ++k)
        if (owner[at(k)] >= 0) groups[at(owner[at(k)])].push_back(k);
      const auto in_cells = [this](const std::optional<Cellat>& p, const std::vector<int>& g) { return p && std::find(g.begin(), g.end(), (*p)[1] * w + (*p)[0]) != g.end(); };
      for (const std::vector<int>& g : groups) {
        if (g.size() < 6) continue;
        std::string kind;
        if (in_cells(D.boss, g)) kind = "throne";
        else if (in_cells(std::optional<Cellat>(D.start), g)) kind = "entry";
        else if (in_cells(std::optional<Cellat>(D.exit), g)) kind = "stairwell";
        else if (in_cells(D.key, g)) kind = "shrine";
        else if (caveish) kind = Rn.chance(0.75) ? std::string("cavern") : pick_kind();
        else kind = pick_kind();
        make_room(g, std::move(kind));
      }
    }
    for (DressedRoom& r : rooms) {
      std::vector<int> e;
      for (const int k : r.cells) {
        const int i = k % w, j = k / w;
        for (std::size_t dir = 0; dir < 4; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
          if (!inside(a, b)) continue;
          const int n = b * w + a;
          if (room_of[at(n)] != r.id && cells[at(n)] != kWall && cells[at(n)] != kPit) {
            e.push_back(k);
            break;
          }
        }
      }
      r.entries = std::move(e);
    }
  }

  // ---------------------------------------------------------------- lanes
  void stage_lanes() {
    planned.assign(at(N), 0);
    for (const DungeonProp& tp : D.props) {
      const auto r = rules.find(tp.kind);
      if (r != rules.end() && r->second.block && inside(tp.x, tp.y)) planned[at(tp.y * w + tp.x)] = 1;
    }
    lane.assign(at(N), 0);
    for (const std::optional<Cellat>& p : {std::optional<Cellat>(D.start), std::optional<Cellat>(D.exit), D.key, D.boss})
      if (p) marks.push_back((*p)[1] * w + (*p)[0]);
    for (const DressedRoom& r : rooms) {
      const std::set<int> in_room(r.cells.begin(), r.cells.end());
      std::vector<int> openings;
      std::set<int> seen_e;
      const std::set<int> is_entry(r.entries.begin(), r.entries.end());
      for (const int e : r.entries) {
        if (seen_e.count(e)) continue;
        std::vector<int> run{e};
        seen_e.insert(e);
        for (std::size_t h = 0; h < run.size(); ++h) {
          const int i = run[h] % w, j = run[h] / w;
          for (std::size_t dir = 0; dir < 4; ++dir) {
            const int n = (j + DIR_Z[dir]) * w + i + DIR_X[dir];
            if (is_entry.count(n) && !seen_e.count(n)) {
              seen_e.insert(n);
              run.push_back(n);
            }
          }
        }
        openings.push_back(run[run.size() / 2]);
      }
      std::vector<int> targets = openings;
      for (const int m : marks)
        if (in_room.count(m)) targets.push_back(m);
      for (const int t : targets) {
        const int i = t % w, j = t / w;
        lane[at(t)] = 1;
        for (std::size_t dir = 0; dir < 4; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
          if (inside(a, b) && in_room.count(b * w + a)) lane[at(b * w + a)] = 1;
        }
      }
      if (targets.empty()) continue;
      const int from = targets[0];
      std::map<int, int> prev{{from, -1}};
      std::vector<int> q{from};
      for (std::size_t h = 0; h < q.size(); ++h) {
        const int k = q[h], i = k % w, j = k / w;
        for (std::size_t dir = 0; dir < 4; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir], n = b * w + a;
          if (inside(a, b) && in_room.count(n) && !prev.count(n) && walkable(cells[at(n)]) && !planned[at(n)]) {
            prev[n] = k;
            q.push_back(n);
          }
        }
      }
      for (const int t : targets)
        for (int k = t; k >= 0 && prev.count(k); k = prev[k]) lane[at(k)] = 1;
    }
    for (int k = 0; k < N; ++k)
      if (room_of[at(k)] < 0 && cells[at(k)] != kWall) lane[at(k)] = 1;
  }

  // ---------------------------------------------------------------- chasms and bridges
  void stage_chasms() {
    bridge.assign(at(N), 0);
    for (int k = 0; k < N; ++k)
      if (cells[at(k)] == kPit && lane[at(k)]) bridge[at(k)] = 1;
    if (theme.id != "ruin" && theme.id != "cave" && theme.id != "forge") return;
    for (const DressedRoom& r : rooms) {
      if (r.i1 - r.i0 < 7 || r.j1 - r.j0 < 7 || r.kind == "entry" || r.kind == "throne" || r.kind == "stairwell" || !Rn.chance(theme.id == "forge" ? 0.3 : 0.4)) continue;
      const bool along_x = Rn.chance(0.5);
      const int mid = along_x ? (r.i0 + r.i1) / 2 : (r.j0 + r.j1) / 2;
      std::vector<int> band, cut;
      for (const int k : r.cells) {
        const int v = along_x ? k % w : k / w;
        if ((v == mid || v == mid + 1) && std::find(marks.begin(), marks.end(), k) == marks.end()) band.push_back(k);
      }
      for (const int k : band)
        if (!lane[at(k)]) cut.push_back(k);
      if (cut.empty() || static_cast<double>(cut.size()) < static_cast<double>(band.size()) * 0.5) continue;
      std::vector<std::uint8_t> save;
      for (const int k : cut) save.push_back(cells[at(k)]);
      for (const int k : cut) cells[at(k)] = kPit;
      for (const int k : band)
        if (lane[at(k)]) bridge[at(k)] = cells[at(k)] == kPit ? 1 : 0;
      const std::set<int> in_room(r.cells.begin(), r.cells.end());
      std::set<int> seen;
      std::vector<int> q;
      for (const int k : r.entries)
        if (walkable(cells[at(k)])) q.push_back(k);
      seen.insert(q.begin(), q.end());
      for (std::size_t h = 0; h < q.size(); ++h) {
        const int k = q[h], i = k % w, j = k / w;
        for (std::size_t dir = 0; dir < 4; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir], n = b * w + a;
          if (inside(a, b) && in_room.count(n) && !seen.count(n) && (walkable(cells[at(n)]) || bridge[at(n)])) {
            seen.insert(n);
            q.push_back(n);
          }
        }
      }
      bool stranded = false;
      for (const int k : r.cells)
        if ((walkable(cells[at(k)]) || bridge[at(k)]) && !seen.count(k)) {
          stranded = true;
          break;
        }
      if (stranded) {
        for (std::size_t n = 0; n < cut.size(); ++n) cells[at(cut[n])] = save[n];
        continue;
      }
      for (const int k : band)
        if (lane[at(k)]) {
          cells[at(k)] = kPit;
          bridge[at(k)] = 1;
        }
      chasms += 1;
    }
  }

  // ---------------------------------------------------------------- floor codes, decor, variants
  void stage_floor() {
    floor.assign(at(N), 0);
    decor.assign(at(N), 0);
    variant.assign(at(N), 0);
    const CrawlDecor& dec = theme.decor;
    for (int k = 0; k < N; ++k) {
      const int c = cells[at(k)], i = k % w, j = k / w;
      variant[at(k)] = static_cast<std::uint8_t>(std::floor(hash2(i, j, wrap(s0, 3)) * 256));
      const int f = c == kWall ? kFloorWall : c == kCorridor ? kFloorCorridor : c == kDoor || c == kLocked ? kFloorDoor : c == kWaterCell ? (theme.liquid == "lava" ? kFloorLava : kFloorWater) : c == kPit ? (bridge[at(k)] ? kFloorBridge : kFloorPit) : caveish ? kFloorCave : kFloorRoom;
      floor[at(k)] = static_cast<std::uint8_t>(f);
      if (f != kFloorRoom && f != kFloorCorridor && f != kFloorCave) continue;
      int near = 0;
      for (std::size_t dir = 0; dir < 4; ++dir)
        if (cell_at(i + DIR_X[dir], j + DIR_Z[dir]) == kWall) near += 1;
      int b = 0;
      if (hash2(i, j, wrap(s0, 11)) < dec.cracks) b |= kCracked;
      if (vnoise2(i * 0.22, j * 0.22, wrap(s0, 12)) + near * 0.12 > 1.02 - dec.moss * 1.2) b |= kMoss;
      if (vnoise2(i * 0.3 + 5, j * 0.3, wrap(s0, 13)) < dec.puddles * 1.3) b |= kPuddle;
      if (hash2(i, j, wrap(s0, 14)) < dec.stains) b |= kStain;
      if (vnoise2(i * 0.18, j * 0.18, wrap(s0, 15)) < dec.broken * 1.4) b |= kBroken;
      if (dec.lava_cracks > 0 && std::fabs(vnoise2(i * 0.16, j * 0.16, wrap(s0, 16)) - 0.5) < dec.lava_cracks * 0.45) b |= kLavaCrack;
      if (f == kFloorCorridor && hash2(i, j, wrap(s0, 17)) < dec.grates * 0.6) b |= kGrate;
      decor[at(k)] = static_cast<std::uint8_t>(b);
    }
  }

  // ---------------------------------------------------------------- doors
  void add_door(int k, bool locked) {
    const int i = k % w, j = k / w;
    const bool z_walls = is_wall(i, j - 1) && is_wall(i, j + 1), x_walls = is_wall(i - 1, j) && is_wall(i + 1, j);
    const int axis = x_walls ? 1 : z_walls ? 0 : walkable(cell_at(i, j - 1)) || walkable(cell_at(i, j + 1)) ? 1 : 0;
    doors.push_back({k, i, j, axis, locked, x_walls || z_walls});
    floor[at(k)] = kFloorDoor;
  }
  void stage_doors() {
    for (int k = 0; k < N; ++k)
      if (cells[at(k)] == kDoor || cells[at(k)] == kLocked) add_door(k, cells[at(k)] == kLocked);
    for (const Room& r : D.rooms)
      if (r.template_id) return;
    for (const DressedRoom& r : rooms) {
      int made = 0;
      for (const int e : r.entries) {
        const int i = e % w, j = e / w;
        for (std::size_t dir = 0; dir < 4 && made < 3; ++dir) {
          const int a = i + DIR_X[dir], b = j + DIR_Z[dir], n = b * w + a;
          if (!inside(a, b) || room_of[at(n)] >= 0 || cells[at(n)] != kCorridor || floor[at(n)] == kFloorDoor) continue;
          const int px = DIR_Z[dir], pz = DIR_X[dir];
          if (is_wall(a + px, b + pz) && is_wall(a - px, b - pz)) {
            bool near = false;
            for (const DressedDoor& o : doors)
              if (std::abs(o.i - a) + std::abs(o.j - b) < 3) {
                near = true;
                break;
              }
            if (!near) {
              add_door(n, false);
              made += 1;
            }
          }
        }
      }
    }
  }

  // ---------------------------------------------------------------- stairs
  bool walk_to(Cellat to, bool locked, int k, const std::vector<std::uint8_t>* blocked_now) const {
    const int goal = to[1] * w + to[0];
    std::vector<std::uint8_t> seen(at(N));
    std::vector<int> q{D.start[1] * w + D.start[0]};
    seen[at(q[0])] = 1;
    for (std::size_t h = 0; h < q.size(); ++h) {
      const int c = q[h], i = c % w, j = c / w;
      if (c == goal) return true;
      for (std::size_t dir = 0; dir < 4; ++dir) {
        const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
        if (!inside(a, b)) continue;
        const int n = b * w + a;
        if (!seen[at(n)] && n != k && !(blocked_now && (*blocked_now)[at(n)]) && (locked || cells[at(n)] != kLocked) && (walkable(cells[at(n)]) || bridge[at(n)])) {
          seen[at(n)] = 1;
          q.push_back(n);
        }
      }
    }
    return false;
  }
  bool keeps_way(int k, const std::vector<std::uint8_t>* blocked_now) const { return (!D.key || walk_to(*D.key, false, k, blocked_now)) && walk_to(D.exit, true, k, blocked_now); }
  bool ring_cuts(int k, const std::vector<std::uint8_t>* blocked_now) const {
    static constexpr std::array<int, 8> RING_X{0, 1, 1, 1, 0, -1, -1, -1}, RING_Z{-1, -1, 0, 1, 1, 1, 0, -1};
    const int i = k % w, j = k / w;
    std::array<bool, 8> open{};
    bool every = true;
    for (std::size_t q = 0; q < 8; ++q) {
      const int a = i + RING_X[q], b = j + RING_Z[q];
      open[q] = inside(a, b) && (walkable(cells[at(b * w + a)]) || bridge[at(b * w + a)] == 1) && !(blocked_now && (*blocked_now)[at(b * w + a)]);
      every = every && open[q];
    }
    int runs = 0;
    for (std::size_t q = 0; q < 8; ++q) {
      if (!open[q] || open[(q + 7) % 8]) continue;
      bool side = false;
      for (std::size_t r2 = q; open[r2 % 8] && r2 < q + 8; ++r2)
        if ((r2 % 8) % 2 == 0) side = true;
      if (side) runs += 1;
    }
    if (every) return false;
    if (runs > 1) return true;
    for (std::size_t q = 0; q < 8; ++q)
      if (cell_at(i + RING_X[q], j + RING_Z[q]) == kLocked) return !keeps_way(k, blocked_now);
    return false;
  }
  std::optional<Stairs> stairs_for(Cellat p, bool down) const {
    if (down) return Stairs{p[0], p[1], is_wall(p[0], p[1] + 1) && !is_wall(p[0] + 1, p[1]) ? 0 : 1};
    for (const std::size_t dir : {std::size_t{1}, std::size_t{0}, std::size_t{3}, std::size_t{2}})
      for (int s = 0; s <= 4; ++s) {
        const int i = p[0] + DIR_X[dir] * s, j = p[1] + DIR_Z[dir] * s;
        if (!walkable(cell_at(i, j))) break;
        if (is_wall(i + DIR_X[dir], j + DIR_Z[dir]) && s >= 1 && !ring_cuts(j * w + i, nullptr)) return Stairs{i, j, static_cast<int>(dir)};
      }
    return std::nullopt;
  }
  void stage_stairs() {
    stairs_up = stairs_for(D.start, false);
    stairs_down = stairs_for(D.exit, true);
    if (stairs_up) floor[at(stairs_up->j * w + stairs_up->i)] = kStairsUp;
    if (stairs_down) floor[at(stairs_down->j * w + stairs_down->i)] = kStairsDown;
    for (int k = 0; k < N; ++k) {
      if (cells[at(k)] != kWall) continue;
      const int i = k % w, j = k / w;
      if (!is_wall(i + 1, j) && !is_wall(i - 1, j) && !is_wall(i, j + 1) && !is_wall(i, j - 1)) pillars.push_back(k);
    }
    blocked.assign(at(N), 0);
    used.assign(at(N), 0);
    if (stairs_up) {
      const int k = stairs_up->j * w + stairs_up->i;
      blocked[at(k)] = 1;
      used[at(k)] = 63;
    }
    if (stairs_down) used[at(stairs_down->j * w + stairs_down->i)] = 63;
    for (const DressedDoor& dr : doors) used[at(dr.cell)] = 63;
  }

  // ---------------------------------------------------------------- props and lights
  const PropRule& rule_for(const std::string& id, const PropRule& fallback) const {
    const auto it = rules.find(id);
    return it == rules.end() ? fallback : it->second;
  }
  int add_light(const std::string& kind, double x, double y, double z, int prop, bool flame, double scale = 1) {
    const CrawlLight& L = theme.lights.find(kind)->second;
    DressedLight l;
    l.x = x;
    l.y = y;
    l.z = z;
    l.kind = kind;
    l.radius = L.radius * scale;
    l.colour = L.colour;
    l.strength = L.strength;
    l.flicker = L.flicker;
    l.speed = L.speed;
    l.seed = static_cast<double>(static_cast<std::uint32_t>(seed_of(seed, "light" + std::to_string(lights.size()))) >> 8) / 16777216;
    l.prop = prop;
    l.flame = flame;
    lights.push_back(std::move(l));
    return static_cast<int>(lights.size()) - 1;
  }
  bool cuts(int k) const { return ring_cuts(k, &blocked); }
  static Pins template_pins(const std::string& id) {
    if (id == "chest") return obj({{"size", "large"}, {"build", "iron"}, {"state", "closed"}});
    if (id == "rubble") return obj({{"form", "heap"}});
    if (id == "throne") return obj({{"build", "iron"}, {"crown", "skulls"}});
    return obj();
  }
  /** The prop's index, or -1. */
  int put(const std::string& id, double x, double z, double yaw0, int room, int wall, Pins pins = obj(), int cell = -1) {
    const double yaw = wrap_yaw(yaw0);
    static const PropRule fallback = rule(0.4, "floor", false);
    const PropRule& r = rule_for(id, fallback);
    if (r.block && cell >= 0) {
      if (lane[at(cell)] || cuts(cell)) return -1;
      blocked[at(cell)] = 1;
    }
    DressedProp p;
    p.id = id;
    p.x = x;
    p.z = z;
    p.yaw = yaw;
    p.seed = static_cast<std::uint32_t>(seed_of(seed, "prop" + std::to_string(props.size()) + ":" + id));
    p.pins = std::move(pins);
    p.block = r.block;
    p.destructible = r.destructible;
    p.openable = r.openable;
    p.room = room;
    p.wall = wall;
    props.push_back(std::move(p));
    const int index = static_cast<int>(props.size()) - 1;
    if (r.light) {
      static const std::map<std::string, Rgb3, std::less<>> LIGHT_AT{{"torch", {0, 2.26, 0.31}}, {"sconce", {0, 2.1, 0.24}}, {"brazier", {0, 1.1, 0}}, {"candle", {0, 0.4, 0}}, {"crystal", {0, 0.8, 0}}, {"fungus", {0, 0.3, 0}}, {"key", {0, 0.8, 0}}};
      const auto found = LIGHT_AT.find(*r.light);
      const Rgb3 off = found == LIGHT_AT.end() ? Rgb3{0, 1, 0} : found->second;
      const double c = dcos(yaw), s = dsin(yaw);
      const bool flame = *r.light == "torch" || *r.light == "brazier" || *r.light == "candle" || *r.light == "sconce";
      const bool raised = id == "table" || id == "altar";
      const double y = raised ? 1.1 : off[1];
      const int light = add_light(*r.light, x + off[0] * c + off[2] * s, y, z - off[0] * s + off[2] * c, index, flame && !raised, raised ? 1.2 : 1);
      props[at(index)].light = light;
    }
    return index;
  }
  static double yaw_facing(double dx, double dz) { return datan2(dx, dz); }
  std::vector<Spot> wall_spots(const DressedRoom& r, std::optional<bool> back) const {
    std::vector<Spot> out;
    for (const int k : r.cells) {
      if (!walkable(cells[at(k)]) || floor[at(k)] == kStairsDown) continue;
      const int i = k % w, j = k / w;
      for (std::size_t dir = 0; dir < 4; ++dir) {
        if (back && (dir == 0 || dir == 1) != *back) continue;
        if (is_wall(i + DIR_X[dir], j + DIR_Z[dir]) && !(used[at(k)] & (2 << dir))) out.push_back({k, static_cast<int>(dir)});
      }
    }
    return out;
  }
  std::vector<Spot> corners(const DressedRoom& r) const {
    std::vector<Spot> out;
    for (const int k : r.cells) {
      if (!walkable(cells[at(k)])) continue;
      const int i = k % w, j = k / w;
      for (std::size_t dir = 0; dir < 4; ++dir) {
        const std::size_t d2 = (dir + 1) & 3;
        if (is_wall(i + DIR_X[dir], j + DIR_Z[dir]) && is_wall(i + DIR_X[d2], j + DIR_Z[d2])) out.push_back({k, static_cast<int>(dir)});
      }
    }
    return out;
  }
  std::vector<int> middles(const DressedRoom& r) const {
    std::vector<int> out;
    for (const int k : r.cells) {
      if (!walkable(cells[at(k)])) continue;
      const int i = k % w, j = k / w;
      bool clear = true;
      for (int dj = -1; dj <= 1 && clear; ++dj)
        for (int di = -1; di <= 1; ++di)
          if (is_wall(i + di, j + dj)) {
            clear = false;
            break;
          }
      if (clear) out.push_back(k);
    }
    return out;
  }
  int on_wall(const std::string& id, Spot s, int room, Pins pins = obj()) {
    static const PropRule fallback = rule(0.4, "wall", false);
    const PropRule& r = rule_for(id, fallback);
    if (r.block && (used[at(s.k)] & 1)) return -1;
    const auto [cx, cz] = centre_of(s.k);
    const double off = tile / 2 - (r.back ? 0.02 : r.radius + 0.06);
    const double dx = DIR_X[at(s.dir)], dz = DIR_Z[at(s.dir)];
    const int p = put(id, cx + dx * off, cz + dz * off, yaw_facing(-dx, -dz), room, s.dir, std::move(pins), r.block ? s.k : -1);
    if (p >= 0) used[at(s.k)] = static_cast<std::uint8_t>(used[at(s.k)] | (2 << s.dir) | (r.block ? 1 : 0));
    return p;
  }
  int in_corner(const std::string& id, Spot s, int room, Rng& Rr, Pins pins = obj()) {
    static const PropRule fallback = rule(0.4, "corner", false);
    const PropRule& r = rule_for(id, fallback);
    if (used[at(s.k)] & 1) return -1;
    const auto [cx, cz] = centre_of(s.k);
    const int d2 = (s.dir + 1) & 3;
    const double off = tile / 2 - r.radius - 0.06;
    const double sx = static_cast<double>(DIR_X[at(s.dir)]) + DIR_X[at(d2)], sz = static_cast<double>(DIR_Z[at(s.dir)]) + DIR_Z[at(d2)];
    const double face = id == "cobweb" ? yaw_facing(-sx, -sz) : Rr.between(0, kPi * 2);
    const int p = put(id, cx + sx * off, cz + sz * off, face, room, s.dir, std::move(pins), r.block ? s.k : -1);
    if (p >= 0 && r.block) used[at(s.k)] = static_cast<std::uint8_t>(used[at(s.k)] | 1);
    return p;
  }
  int on_floor(const std::string& id, int k, int room, Rng& Rr, Pins pins = obj(), double jitter = 0.4, std::optional<double> yaw = std::nullopt) {
    static const PropRule fallback = rule(0.4, "floor", false);
    const PropRule& r = rule_for(id, fallback);
    if (r.block && (used[at(k)] & 1)) return -1;
    if (!r.block && r.place == "decal" && (used[at(k)] & 32)) return -1;
    const auto [cx, cz] = centre_of(k);
    const double x = cx + Rr.between(-jitter, jitter), z = cz + Rr.between(-jitter, jitter);
    const double facing = yaw ? *yaw : Rr.between(0, kPi * 2);
    const int p = put(id, x, z, facing, room, -1, std::move(pins), r.block ? k : -1);
    if (p >= 0) used[at(k)] = static_cast<std::uint8_t>(used[at(k)] | (r.block ? 1 : 0) | (r.place == "decal" ? 32 : 0));
    return p;
  }
  void cluster(const Ids& ids, int k0, int room, int n, Rng& Rr) {
    const int i0 = k0 % w, j0 = k0 / w;
    for (int m = 0; m < n; ++m) {
      const int i = i0 + static_cast<int>(Rr.int_(-1, 1));
      const int j = j0 + static_cast<int>(Rr.int_(-1, 1));
      const int k = j * w + i;
      if (!inside(i, j) || room_of[at(k)] != room || !walkable(cells[at(k)])) continue;
      const std::string id = Rr.pick(ids);
      on_floor(id, k, room, Rr, obj(), 0.45);
    }
  }
  void torch_room(const DressedRoom& r, Rng& Rr, double every) {
    const std::vector<Spot> spots = wall_spots(r, true);
    std::vector<Cellat> placed;
    for (const Spot& s : spots) {
      const int i = s.k % w, j = s.k / w;
      bool near = false;
      for (const auto& [a, b] : placed)
        if (std::abs(a - i) + std::abs(b - j) < every * 0.8) {
          near = true;
          break;
        }
      if (near) continue;
      const char* const form = theme.id == "cave" ? "bracket" : Rr.chance(0.15) ? "sconce" : Rr.chance(0.2) ? "cage" : "bracket";
      const int p = on_wall("torch", s, r.id, obj({{"form", form}}));
      if (p < 0) continue;
      placed.push_back({i, j});
      if (std::string_view(form) == "sconce" && props[at(p)].light >= 0) {
        DressedLight& L = lights[at(props[at(p)].light)];
        const CrawlLight& T = theme.lights.find("sconce")->second;
        L.kind = "sconce";
        L.colour = T.colour;
        L.radius = T.radius;
        L.strength = T.strength;
        L.flicker = T.flicker;
        L.speed = T.speed;
      }
    }
  }
  int count(const DressedRoom& r, double per) const { return static_cast<int>(js::max(0, js_round(static_cast<double>(r.cells.size()) * per * density))); }

  void stage_templates() {
    for (const DungeonProp& tp : D.props) {
      const int k = tp.y * w + tp.x;
      if (!inside(tp.x, tp.y) || !walkable(cells[at(k)])) continue;
      const auto [cx, cz] = centre_of(k);
      const int room = room_of[at(k)];
      const auto found = rules.find(tp.kind);
      if (found == rules.end()) continue;
      const PropRule& rl = found->second;
      double ex = cx, ez = cz - 1;
      if (room >= 0 && !rooms[at(room)].entries.empty()) {
        const auto e = centre_of(rooms[at(room)].entries[0]);
        ex = e[0];
        ez = e[1];
      }
      int wall_dir = -1;
      if (rl.place == "wall" || rl.back)
        for (const std::size_t dir : {std::size_t{1}, std::size_t{0}, std::size_t{3}, std::size_t{2}})
          if (is_wall(tp.x + DIR_X[dir], tp.y + DIR_Z[dir])) {
            wall_dir = static_cast<int>(dir);
            break;
          }
      if (wall_dir >= 0 && on_wall(tp.kind, {k, wall_dir}, room, template_pins(tp.kind)) >= 0) continue;
      const std::uint8_t lane0 = lane[at(k)];
      lane[at(k)] = 0;
      const double x = cx + (rl.block ? 0 : Rn.between(-0.3, 0.3));
      const double z = cz + (rl.block ? 0 : Rn.between(-0.3, 0.3));
      const double yaw = rl.block || tp.kind == "throne" ? yaw_facing(ex - cx, ez - cz) : Rn.between(-kPi, kPi);
      const int p = put(tp.kind, x, z, yaw, room, -1, template_pins(tp.kind), rl.block ? k : -1);
      lane[at(k)] = lane0;
      if (p >= 0 && rl.block) used[at(k)] = static_cast<std::uint8_t>(used[at(k)] | 1);
    }
  }

  void stage_room(const DressedRoom& r);
  void stage_corridors() {
    Rng Rc(seed_of(seed, "corridors"));
    std::vector<Cellat> placed;
    for (int k = 0; k < N; ++k) {
      if (room_of[at(k)] >= 0 || cells[at(k)] != kCorridor) continue;
      const int i = k % w, j = k / w;
      bool near = false;
      for (const auto& [a, b] : placed)
        if (std::abs(a - i) + std::abs(b - j) < js::min(theme.torch_every + 1, 12)) {
          near = true;
          break;
        }
      if (!near)
        for (const int dir : {1, 0})
          if (is_wall(i + DIR_X[at(dir)], j + DIR_Z[at(dir)]) && Rc.chance(0.5) && on_wall("torch", {k, dir}, -1, obj({{"form", "bracket"}})) >= 0) {
            placed.push_back({i, j});
            break;
          }
      if (Rc.chance(0.035 * density)) {
        const std::string id = pick_of(Rc, {"rubble", "rubble", "bones", "stain"});
        on_floor(id, k, -1, Rc, obj(), 0.5);
      } else if (Rc.chance(0.02 * density)) {
        for (const int dir : {0, 1}) {
          const int d2 = (dir + 1) & 3;
          if (is_wall(i + DIR_X[at(dir)], j + DIR_Z[at(dir)]) && is_wall(i + DIR_X[at(d2)], j + DIR_Z[at(d2)])) {
            in_corner("cobweb", {k, dir}, -1, Rc);
            break;
          }
        }
      }
    }
  }
  void stage_lava() {
    for (int k = 0; k < N; ++k) {
      const int i = k % w, j = k / w;
      const bool molten = floor[at(k)] == kFloorLava || (decor[at(k)] & kLavaCrack) != 0;
      if (!molten || (i + j * 3) % 3 != 0 || hash2(i, j, wrap(s0, 21)) > 0.55) continue;
      const auto [x, z] = centre_of(k);
      bool near = false;
      for (const DressedLight& L : lights)
        if (L.kind == "lava" && std::fabs(L.x - x) + std::fabs(L.z - z) < tile * 2.5) {
          near = true;
          break;
        }
      if (near) continue;
      add_light("lava", x, 0.4, z, -1, false, floor[at(k)] == kFloorLava ? 1 : 0.7);
    }
    if (D.boss) {
      const auto [x, z] = centre_of((*D.boss)[1] * w + (*D.boss)[0]);
      add_light("sigil", x, 0.3, z, -1, false);
    }
  }
  void stage_finish() {
    std::vector<std::uint8_t> reach(at(N));
    std::vector<int> q{D.start[1] * w + D.start[0]};
    reach[at(q[0])] = 1;
    for (std::size_t h = 0; h < q.size(); ++h) {
      const int k = q[h], i = k % w, j = k / w;
      for (std::size_t dir = 0; dir < 4; ++dir) {
        const int a = i + DIR_X[dir], b = j + DIR_Z[dir];
        if (!inside(a, b)) continue;
        const int n = b * w + a;
        if (!reach[at(n)] && (walkable(cells[at(n)]) || bridge[at(n)]) && !blocked[at(n)]) {
          reach[at(n)] = 1;
          q.push_back(n);
        }
      }
    }
    for (int p = static_cast<int>(props.size()) - 1; p >= 0; --p) {
      const DressedProp& pr = props[at(p)];
      if (!pr.openable) continue;
      const int i = static_cast<int>(std::floor(pr.x / tile)), j = static_cast<int>(std::floor(pr.z / tile));
      bool ok = false;
      for (std::size_t dir = 0; dir < 4; ++dir)
        if (inside(i + DIR_X[dir], j + DIR_Z[dir]) && reach[at((j + DIR_Z[dir]) * w + i + DIR_X[dir])]) ok = true;
      if (ok) continue;
      props.erase(props.begin() + p);
      for (DressedLight& L : lights)
        if (L.prop > p) L.prop -= 1;
      blocked[at(j * w + i)] = 0;
    }
    DungeonDressing& O = result;
    Value stats(json::Object{});
    int blocking = 0;
    for (const DressedProp& p : props)
      if (p.block) blocking += 1;
    stats.set("rooms", static_cast<int>(rooms.size()));
    stats.set("props", static_cast<int>(props.size()));
    stats.set("lights", static_cast<int>(lights.size()));
    stats.set("doors", static_cast<int>(doors.size()));
    stats.set("chasms", chasms);
    stats.set("rugs", static_cast<int>(rugs.size()));
    stats.set("pillars", static_cast<int>(pillars.size()));
    stats.set("blocking", blocking);
    O.stats = std::move(stats);
    O.theme = theme;
    O.w = w;
    O.d = d;
    O.tile = tile;
    O.cells = std::move(cells);
    O.floor = std::move(floor);
    O.decor = std::move(decor);
    O.variant = std::move(variant);
    O.room_of = std::move(room_of);
    O.rooms = std::move(rooms);
    O.props = std::move(props);
    O.lights = std::move(lights);
    O.doors = std::move(doors);
    O.rugs = std::move(rugs);
    O.stairs_up = stairs_up;
    O.stairs_down = stairs_down;
    O.pillars = std::move(pillars);
    O.blocked = std::move(blocked);
    O.start = D.start;
    O.exit = D.exit;
    O.key = D.key;
    O.boss = D.boss;
    finished = true;
  }
  void next() {
    if (finished) return;
    switch (stage) {
      case 0: stage_rooms(); break;
      case 1: stage_lanes(); break;
      case 2: stage_chasms(); break;
      case 3: stage_floor(); break;
      case 4: stage_doors(); break;
      case 5: stage_stairs(); break;
      case 6: stage_templates(); break;
      case 7:
        if (room_next < static_cast<int>(rooms.size())) {
          stage_room(rooms[at(room_next)]);
          room_next += 1;
          return;
        }
        break;
      case 8: stage_corridors(); break;
      case 9: stage_lava(); break;
      default: stage_finish(); break;
    }
    stage += 1;
  }
};

void DressSteps::State::stage_room(const DressedRoom& r) {
  Rng Rr(seed_of(seed, "room" + std::to_string(r.id) + ":" + r.kind));
  const auto plain_cells = [&](auto pred) {
    std::vector<int> out;
    for (const int k : r.cells)
      if (pred(k)) out.push_back(k);
    return out;
  };
  std::vector<Spot> walls = wall_spots(r, std::nullopt);
  Rr.shuffle(walls);
  std::vector<Spot> backs = wall_spots(r, true);
  Rr.shuffle(backs);
  std::vector<Spot> corner = corners(r);
  Rr.shuffle(corner);
  std::vector<int> mids = middles(r);
  Rr.shuffle(mids);
  std::vector<int> free_cells = plain_cells([&](int k) { return walkable(cells[at(k)]) && !lane[at(k)]; });
  Rr.shuffle(free_cells);
  std::vector<int> any_cells = plain_cells([&](int k) { return walkable(cells[at(k)]) && floor[at(k)] != kStairsDown; });
  Rr.shuffle(any_cells);
  using PinFn = std::function<Pins()>;
  const auto off_lane = [this](const std::vector<Spot>& list) { return keep(list, [this](const Spot& s) { return !lane[at(s.k)]; }); };
  const auto varied = [&](const std::string& id) -> Pins {
    if (id == "rubble") {
      const std::string form = pick_of(Rr, {"heap", "blocks", "column", "heap"});
      const bool moss = theme.decor.moss > 0.1 && Rr.chance(0.4);
      return obj({{"form", form}, {"moss", moss}});
    }
    if (id == "skull-pile") {
      const std::string form = pick_of(Rr, {"heap", "pyramid"});
      const int n = pick_n(Rr, {4, 7, 10});
      return obj({{"form", form}, {"count", n}});
    }
    if (id == "bones") {
      const int n = pick_n(Rr, {3, 5, 8});
      const bool skull = Rr.chance(0.6);
      return obj({{"count", n}, {"skull", skull}});
    }
    if (id == "stain") return obj({{"form", pick_of(Rr, {"pool", "splatter", "trail"})}});
    return obj();
  };
  const auto decals = [&](const Ids& ids, int n) {
    for (int m = 0; m < n; ++m) {
      if (any_cells.empty()) continue;
      const int k = any_cells.front();
      any_cells.erase(any_cells.begin());
      const std::string id = Rr.pick(ids);
      Pins pins = varied(id);
      on_floor(id, k, r.id, Rr, std::move(pins), 0.55);
    }
  };
  const auto along = [&](const std::string& id, int n, const std::vector<Spot>& list, const PinFn& pins = nullptr) {
    int m = 0;
    for (const Spot& s : list) {
      if (m >= n) break;
      if (on_wall(id, s, r.id, pins ? pins() : obj()) >= 0) m += 1;
    }
  };
  const auto in_corners = [&](const Ids& ids, int n) {
    int m = 0;
    for (const Spot& s : corner) {
      if (m >= n) break;
      const std::string id = Rr.pick(ids);
      if (in_corner(id, s, r.id, Rr) >= 0) m += 1;
    }
  };
  const auto cobwebs = [&](int n) {
    int m = 0;
    for (const Spot& s : corner) {
      if (m >= n) break;
      if ((s.dir == 0 && is_wall(s.k % w, s.k / w + 1)) || s.dir == 1 || Rr.chance(0.3))
        if (in_corner("cobweb", s, r.id, Rr) >= 0) m += 1;
    }
  };
  const double big = static_cast<double>(r.cells.size());
  const auto rounded = [](double x) { return static_cast<int>(js_round(x)); };
  const auto first_mids = [&](std::size_t n) { return std::vector<int>(mids.begin(), mids.begin() + static_cast<std::ptrdiff_t>(std::min(n, mids.size()))); };
  const auto quarter = [&]() -> double { return Rr.chance(0.5) ? 0 : kPi / 2; };
  torch_room(r, Rr, r.kind == "throne" || r.kind == "entry" ? js::max(3, theme.torch_every - 2) : theme.torch_every);
  const std::string& kind = r.kind;
  if (kind == "entry") {
    along("banner", 2, backs, [&] { return obj({{"tail", pick_of(Rr, {"notched", "pointed", "flat"})}}); });
    if (stairs_up) {
      const int k = stairs_up->j * w + stairs_up->i;
      const auto [cx, cz] = centre_of(k);
      for (const double side : {-1.0, 1.0}) {
        const double px = DIR_Z[at(stairs_up->dir)] * side * 1.6, pz = DIR_X[at(stairs_up->dir)] * side * 1.6;
        const int i = static_cast<int>(std::floor((cx + px) / tile)), j = static_cast<int>(std::floor((cz + pz) / tile));
        if (inside(i, j) && room_of[at(j * w + i)] == r.id && walkable(cell_at(i, j))) {
          const int kk = j * w + i;
          if (!lane[at(kk)]) put("brazier", cx + px, cz + pz, 0, r.id, -1, obj({{"form", "tripod"}}), kk);
        }
      }
    }
    in_corners({"barrel", "crate"}, 2);
    cobwebs(2);
    decals({"bones", "rubble"}, 2);
  } else if (kind == "stairwell") {
    in_corners({"skull-pile", "barrel", "urn"}, 3);
    cobwebs(3);
    decals({"bones", "stain", "rubble"}, 3);
    for (const int k : first_mids(2))
      if (!lane[at(k)]) on_floor("brazier", k, r.id, Rr, obj({{"form", "pillar"}}), 0.2);
  } else if (kind == "throne") {
    const Cellat b = D.boss ? *D.boss : Cellat{(r.i0 + r.i1) / 2, (r.j0 + r.j1) / 2};
    const int bk = b[1] * w + b[0];
    decor[at(bk)] = static_cast<std::uint8_t>(decor[at(bk)] | kSigil);
    const int e = r.entries.empty() ? bk : r.entries[0];
    const auto [ex, ez] = centre_of(e);
    const auto [bx, bz] = centre_of(bk);
    double tx = bx + sign(bx - ex) * (std::fabs(bx - ex) > std::fabs(bz - ez) ? tile : 0), tz = bz + sign(bz - ez) * (std::fabs(bz - ez) >= std::fabs(bx - ex) ? tile : 0);
    const int ti = static_cast<int>(std::floor(tx / tile)), tj = static_cast<int>(std::floor(tz / tile));
    if (!(inside(ti, tj) && room_of[at(tj * w + ti)] == r.id && walkable(cell_at(ti, tj)))) {
      tx = bx;
      tz = bz;
    }
    bool has_throne = false;
    for (const DressedProp& p : props)
      if (p.id == "throne" && p.room == r.id) has_throne = true;
    if (!has_throne) {
      const std::string build = pick_of(Rr, {"stone", "bone", "iron"}), crown = pick_of(Rr, {"spikes", "skulls", "arch"});
      put("throne", tx, tz, yaw_facing(ex - tx, ez - tz), r.id, -1, obj({{"build", build}, {"crown", crown}}));
    }
    const int ei = e % w, ej = e / w;
    const int si = ei + static_cast<int>(sign(ti - ei)), sj = ej + static_cast<int>(sign(tj - ej));
    rugs.push_back({std::min(si, ti), std::min(sj, tj), std::max(si, ti) + 1, std::max(sj, tj) + 1, 2});
    int n = 0;
    for (const Spot& s : corner) {
      if (n >= 4) break;
      if (!lane[at(s.k)] && in_corner("brazier", s, r.id, Rr, obj({{"form", "pillar"}})) >= 0) n += 1;
    }
    along("banner", 3, backs, [] { return obj({{"device", "skull"}, {"tail", "notched"}}); });
    along("statue", 2, off_lane(backs), [&] { return obj({{"form", pick_of(Rr, {"knight", "idol"})}}); });
    in_corners({"skull-pile"}, 2);
    decals({"bones", "stain"}, count(r, 0.08));
  } else if (kind == "shrine") {
    std::optional<int> kk;
    if (D.key) kk = (*D.key)[1] * w + (*D.key)[0];
    else if (!mids.empty()) kk = mids[0];
    if (kk) {
      const auto [x, z] = centre_of(*kk);
      const double yaw = Rr.between(0, 6.28);
      put("key", x, z, yaw, r.id, -1, obj({{"rest", "plinth"}}));
    }
    for (const int k : first_mids(3))
      if (!lane[at(k)] && !(kk && k == *kk)) on_floor("candelabra", k, r.id, Rr, obj({{"form", "stand"}, {"count", 3}}), 0.3);
    along("statue", 2, off_lane(backs), [&] { return obj({{"form", pick_of(Rr, {"knight", "obelisk"})}}); });
    along("banner", 2, backs);
    decals({"candelabra"}, 2);
    cobwebs(2);
  } else if (kind == "vault") {
    along("chest", static_cast<int>(js::max(2, js::min(4, js_round(big / 10)))), off_lane(walls), [&] {
      const std::string size = pick_of(Rr, {"small", "large"}), build = pick_of(Rr, {"wood", "iron"});
      return obj({{"size", size}, {"build", build}, {"state", "closed"}});
    });
    along("urn", 3, off_lane(walls), [&] { return obj({{"form", pick_of(Rr, {"round", "amphora", "jar"})}}); });
    in_corners({"crate", "barrel"}, 2);
    cobwebs(2);
  } else if (kind == "crypt") {
    int n = 0;
    for (const int k : mids) {
      if (n >= js::max(1, js_round(big / 16))) break;
      if (lane[at(k)]) continue;
      const std::string lid = pick_of(Rr, {"closed", "closed", "closed", "closed", "ajar"}), carving = pick_of(Rr, {"effigy", "effigy", "cross"});
      const double yaw = quarter();
      if (on_floor("sarcophagus", k, r.id, Rr, obj({{"lid", lid}, {"carving", carving}}), 0.1, yaw) >= 0) n += 1;
    }
    along("urn", count(r, 0.08), off_lane(walls));
    decals({"candelabra", "candelabra", "bones", "skull-pile"}, count(r, 0.1));
    cobwebs(3);
    if (theme.id == "ruin") decals({"tombstone"}, 2);
  } else if (kind == "library") {
    along("bookshelf", static_cast<int>(js::max(2, js_round(static_cast<double>(backs.size()) * 0.7))), off_lane(backs), [&] {
      const std::string fill = pick_of(Rr, {"full", "full", "sparse", "ruined"});
      if (theme.id == "ruin") return obj({{"fill", pick_of(Rr, {"sparse", "ruined"})}, {"shelves", 3}});
      return obj({{"fill", fill}});
    });
    int n = 0;
    for (const int k : mids) {
      if (n >= js::max(1, js_round(big / 18))) break;
      if (lane[at(k)]) continue;
      const std::string form = pick_of(Rr, {"long", "square", "round"}), clutter = pick_of(Rr, {"books", "books", "candles", "alchemy"});
      const double yaw = quarter();
      if (on_floor("table", k, r.id, Rr, obj({{"form", form}, {"clutter", clutter}}), 0.2, yaw) >= 0) n += 1;
    }
    decals({"candelabra"}, 1);
    cobwebs(3);
  } else if (kind == "armoury") {
    along("weapon-rack", static_cast<int>(js::max(2, js_round(static_cast<double>(backs.size()) * 0.45))), off_lane(backs), [&] { return obj({{"load", pick_of(Rr, {"swords", "spears", "axes", "mixed"})}}); });
    if (theme.id == "forge") along("furnace", 1, off_lane(backs));
    along("statue", 1, off_lane(backs), [] { return obj({{"form", "knight"}}); });
    in_corners({"crate", "barrel"}, 3);
    if (theme.id == "forge" && !free_cells.empty()) on_floor("anvil", free_cells[0], r.id, Rr);
    along("banner", 1, backs);
    decals({"rubble"}, 1);
  } else if (kind == "storage") {
    for (std::size_t q = 0; q < std::min<std::size_t>(4, corner.size()); ++q)
      if (!lane[at(corner[q].k)]) cluster({"barrel", "crate", "crate"}, corner[q].k, r.id, 3, Rr);
    along("urn", 2, off_lane(walls));
    cobwebs(3);
    decals({"rubble", "bones"}, 2);
  } else if (kind == "prison") {
    int n = 0;
    for (const int k : free_cells) {
      if (n >= js::max(1, js_round(big / 14))) break;
      const std::string form = pick_of(Rr, {"floor", "hanging"}), in = pick_of(Rr, {"bones", "skull", "none"});
      if (on_floor("cage", k, r.id, Rr, obj({{"form", form}, {"inside", in}}), 0.2) >= 0) n += 1;
    }
    along("chains", count(r, 0.12), backs);
    decals({"bones", "stain", "stain"}, count(r, 0.12));
    in_corners({"skull-pile"}, 1);
    for (const int k : first_mids(1))
      if (!lane[at(k)]) on_floor("table", k, r.id, Rr, obj({{"form", "long"}, {"clutter", "none"}}), 0.2);
  } else if (kind == "sewer") {
    const std::size_t n = std::min(any_cells.size(), static_cast<std::size_t>(js::max(1, js_round(big / 12))));
    for (std::size_t q = 0; q < n; ++q) decor[at(any_cells[q])] = static_cast<std::uint8_t>(decor[at(any_cells[q])] | kGrate | kPuddle);
    decals({"stain", "bones", "rubble"}, count(r, 0.1));
    in_corners({"barrel"}, 2);
    cobwebs(2);
  } else if (kind == "hall") {
    const bool ruin = theme.id == "ruin";
    along("statue", static_cast<int>(js::max(2, js_round(static_cast<double>(backs.size()) / 4))), off_lane(backs), [&] { return obj({{"form", pick_of(Rr, {"knight", "knight", "obelisk", "idol"})}, {"moss", ruin}}); });
    along("banner", 4, backs, [&] {
      const std::string tail = pick_of(Rr, {"notched", "pointed", "flat"}), device = pick_of(Rr, {"disc", "bar", "skull", "none"});
      return obj({{"tail", tail}, {"device", device}});
    });
    for (const int k : first_mids(3))
      if (!lane[at(k)]) {
        const std::string form = pick_of(Rr, {"tripod", "pillar"});
        on_floor("brazier", k, r.id, Rr, obj({{"form", form}}), 0.2);
      }
    along("urn", 2, off_lane(walls));
    in_corners({"skull-pile", "rubble", "barrel"}, 3);
    decals({"rubble", "bones", "candelabra"}, count(r, 0.07));
    cobwebs(3);
  } else if (kind == "cavern") {
    const int n = count(r, 0.07);
    for (int m = 0; m < n; ++m)
      if (at(m) < free_cells.size()) cluster({"stalagmite", "stalagmite", "rubble"}, free_cells[at(m)], r.id, 2, Rr);
    const std::size_t to = at(n) + static_cast<std::size_t>(js::max(3, js_round(big / 7)));
    for (std::size_t q = at(n); q < std::min(to, free_cells.size()); ++q) {
      const int k = free_cells[q];
      const bool c2 = theme.id == "forge" || Rr.chance(0.55);
      Pins pins = obj();
      if (c2) {
        const double height = js_round(Rr.between(0.5, 1.2) * 10) / 10;
        pins = obj({{"height", height}, {"count", pick_n(Rr, {4, 5, 7})}});
      } else {
        pins = obj({{"count", pick_n(Rr, {5, 7})}});
      }
      on_floor(c2 ? "crystals" : "mushrooms", k, r.id, Rr, std::move(pins));
    }
    if (big > 24)
      for (const int k : first_mids(6))
        if (!lane[at(k)] && on_floor("brazier", k, r.id, Rr, obj({{"form", "bowl"}}), 0.2) >= 0) {
          for (const int q : {k + 1, k - 1, k + w})
            if (room_at(q) == r.id && walkable(cells[at(q)])) {
              const std::string id = pick_of(Rr, {"crate", "barrel", "bones", "rubble"});
              on_floor(id, q, r.id, Rr);
            }
          break;
        }
    decals({"mushrooms", "bones", "rubble", "rubble"}, count(r, 0.1));
    cobwebs(2);
    in_corners({"stalagmite", "stalagmite", "rubble"}, 4);
    int m = 0;
    for (const Spot& s : walls) {
      if (m >= js::max(3, js_round(big / 8))) break;
      if (!lane[at(s.k)] && !(used[at(s.k)] & 1) && Rr.chance(0.5)) {
        const auto [cx, cz] = centre_of(s.k);
        const double off = tile / 2 - 0.45;
        const std::string id = theme.id == "forge" ? std::string("crystals") : pick_of(Rr, {"crystals", "crystals", "mushrooms"});
        const double yaw = Rr.between(-kPi, kPi);
        if (put(id, cx + DIR_X[at(s.dir)] * off, cz + DIR_Z[at(s.dir)] * off, yaw, r.id, s.dir, obj(), s.k) >= 0) {
          used[at(s.k)] = static_cast<std::uint8_t>(used[at(s.k)] | 1);
          m += 1;
        }
      }
    }
  } else if (kind == "forge") {
    for (std::size_t q = 0; q < std::min(free_cells.size(), static_cast<std::size_t>(js::max(2, js_round(big / 12)))); ++q) {
      const char* const id = Rr.chance(0.7) ? "anvil" : "brazier";
      on_floor(id, free_cells[q], r.id, Rr, obj({{"form", "bowl"}}));
    }
    int n = 0;
    for (const Spot& s : corner) {
      if (n >= 4) break;
      if (lane[at(s.k)]) continue;
      if (in_corner("brazier", s, r.id, Rr, obj({{"form", pick_of(Rr, {"bowl", "pillar"})}})) >= 0) n += 1;
    }
    along("furnace", static_cast<int>(js::max(1, js_round(static_cast<double>(backs.size()) / 8))), off_lane(backs), [] { return obj({{"bellows", true}}); });
    along("weapon-rack", 2, off_lane(backs));
    along("chains", 3, backs);
    for (std::size_t q = 0; q < std::min<std::size_t>(2, free_cells.size()); ++q) {
      const std::string load = pick_of(Rr, {"ore", "glowing"});
      const double yaw = quarter();
      on_floor("ore-cart", free_cells[q], r.id, Rr, obj({{"load", load}}), 0.2, yaw);
    }
    in_corners({"crate", "barrel"}, 3);
    decals({"stain", "rubble", "bones"}, count(r, 0.06));
    const double ci = (r.i0 + r.i1) / 2.0 - 0.5, cj = (r.j0 + r.j1) / 2.0 - 0.5;
    std::vector<int> near = mids;
    std::stable_sort(near.begin(), near.end(), [&](int a2, int b2) { return dhypot(a2 % w - ci, a2 / w - cj) - dhypot(b2 % w - ci, b2 / w - cj) < 0; });
    int m = 0;
    for (const int k : near) {
      if (m >= 4) break;
      if (lane[at(k)] || (used[at(k)] & 1) || cuts(k)) continue;
      cells[at(k)] = kWaterCell;
      floor[at(k)] = kFloorLava;
      used[at(k)] = static_cast<std::uint8_t>(used[at(k)] | 1);
      const auto [lx, lz] = centre_of(k);
      add_light("lava", lx, 0.4, lz, -1, false, 1.2);
      m += 1;
    }
    const int mid_j = (r.j0 + r.j1) / 2;
    for (const int k : r.cells)
      if (k / w == mid_j && !lane[at(k)] && !(used[at(k)] & 1) && walkable(cells[at(k)])) decor[at(k)] = static_cast<std::uint8_t>(decor[at(k)] | kLavaCrack);
  } else if (kind == "garden") {
    along("roots", count(r, 0.1), backs);
    decals({"tombstone", "rubble", "mushrooms"}, count(r, 0.07));
    along("statue", 1, off_lane(backs), [] { return obj({{"form", "knight"}, {"moss", true}, {"broken", true}}); });
    for (const int k : r.cells)
      if (hash2(k, 9, s0) < 0.5) decor[at(k)] = static_cast<std::uint8_t>(decor[at(k)] | kMoss);
  } else if (kind == "well") {
    along("urn", 3, off_lane(walls));
    decals({"candelabra", "bones"}, 3);
    cobwebs(2);
  }
  const Ids wall_kit = theme.id == "cave" ? Ids{"roots", "chains"} : theme.id == "forge" ? Ids{"chains", "chains", "banner", "weapon-rack"} : theme.id == "ruin" ? Ids{"roots", "roots", "banner", "chains"} : Ids{"banner", "chains", "urn", "urn"};
  for (const Spot& s : wall_spots(r, true))
    if (Rr.chance(0.22 * density)) {
      const std::string id = Rr.pick(wall_kit);
      on_wall(id, s, r.id);
    }
  for (std::size_t q = 0; q < std::min<std::size_t>(3, corner.size()); ++q)
    if (!lane[at(corner[q].k)] && Rr.chance(0.35 * density)) {
      const Ids list = theme.id == "cave" ? Ids{"stalagmite", "rubble"} : Ids{"barrel", "crate", "urn", "skull-pile", "rubble"};
      const std::string id = Rr.pick(list);
      in_corner(id, corner[q], r.id, Rr);
    }
  decals(theme.id == "cave" ? Ids{"bones", "rubble"} : Ids{"bones", "rubble", "stain"}, count(r, 0.03));
  if ((kind == "library" || kind == "entry" || kind == "hall") && r.i1 - r.i0 >= 6 && r.j1 - r.j0 >= 6 && Rr.chance(0.7)) rugs.push_back({r.i0 + 2, r.j0 + 2, r.i1 - 2, r.j1 - 2, kind == "library" ? 1 : 0});
  if (theme.decor.ivy > 0 && kind != "garden") along("roots", rounded(static_cast<double>(walls.size()) * theme.decor.ivy * 0.3), backs);
  if (theme.decor.shafts > 0 && Rr.chance(theme.decor.shafts) && !mids.empty()) {
    const int k = mids[mids.size() / 2];
    const auto [x, z] = centre_of(k);
    add_light("shaft", x, 6, z, -1, false);
    on_floor("rubble", k, r.id, Rr, obj({{"moss", true}, {"form", "heap"}}), 0.2);
  }
}

DressSteps::DressSteps(const Dungeon& dungeon, const CrawlTheme& theme, const DressOptions& options) : state_(std::make_unique<State>(dungeon, theme, options)) {}
DressSteps::DressSteps(DressSteps&&) noexcept = default;
DressSteps::~DressSteps() = default;
bool DressSteps::done() const { return state_->finished; }
void DressSteps::next() { state_->next(); }
int DressSteps::ran() const { return state_->stage + state_->room_next; }
DungeonDressing DressSteps::take() {
  while (!done()) next();
  return std::move(state_->result);
}

DungeonDressing dress_dungeon(const Dungeon& dungeon, const CrawlTheme& theme, const DressOptions& options) { return DressSteps(dungeon, theme, options).take(); }
DungeonDressing dress_dungeon(const Dungeon& dungeon, std::string_view theme, const DressOptions& options) { return dress_dungeon(dungeon, crawl_theme(theme), options); }

std::shared_ptr<const DungeonDressing> shared_dressing(const Dungeon& dungeon, std::string_view theme, const Value& options) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const DungeonDressing>> kept;
  const std::string key = json::canonical(to_json(dungeon)) + '|' + std::string(theme) + '|' + json::canonical(options);
  const std::lock_guard<std::mutex> guard(lock);
  std::weak_ptr<const DungeonDressing>& slot = kept[key];
  if (std::shared_ptr<const DungeonDressing> have = slot.lock()) return have;
  auto made = std::make_shared<const DungeonDressing>(dress_dungeon(dungeon, theme, dress_options_of(options)));
  slot = made;
  return made;
}

std::string room_part_name(const DressedRoom& r) { return "room:" + std::to_string(r.id) + ":" + r.kind; }

namespace {

template <class T>
Value array_of(const std::vector<T>& list) {
  json::Array a;
  a.reserve(list.size());
  for (const T& x : list) a.emplace_back(static_cast<double>(x));
  return Value(std::move(a));
}
template <class T>
std::vector<T> vector_of(const Value& v) {
  std::vector<T> out;
  out.reserve(v.as_array().size());
  for (const Value& x : v.as_array()) out.push_back(static_cast<T>(x.as_number()));
  return out;
}
Value rgb_json(const Rgb3& c) { return Value(json::Array{c[0], c[1], c[2]}); }
Rgb3 rgb_read(const Value& v) { return {v[std::size_t{0}].as_number(), v[std::size_t{1}].as_number(), v[std::size_t{2}].as_number()}; }
Value cell_json(const std::optional<Cellat>& c) { return c ? Value(json::Array{(*c)[0], (*c)[1]}) : Value(); }
Cellat cell_read(const Value& c) { return {static_cast<int>(c[std::size_t{0}].as_number()), static_cast<int>(c[std::size_t{1}].as_number())}; }
Value stairs_json(const std::optional<Stairs>& s) {
  if (!s) return Value();
  Value v(json::Object{});
  v.set("i", s->i);
  v.set("j", s->j);
  v.set("dir", s->dir);
  return v;
}
int int_of(const Value& v, std::string_view key) { return static_cast<int>(v[key].as_number()); }
Value room_json(const DressedRoom& r) {
  Value v(json::Object{});
  v.set("id", r.id);
  v.set("i0", r.i0);
  v.set("j0", r.j0);
  v.set("i1", r.i1);
  v.set("j1", r.j1);
  v.set("kind", r.kind);
  v.set("cells", array_of(r.cells));
  v.set("entries", array_of(r.entries));
  return v;
}
Value prop_json(const DressedProp& p) {
  Value v(json::Object{});
  v.set("id", p.id);
  v.set("x", p.x);
  v.set("z", p.z);
  v.set("yaw", p.yaw);
  v.set("seed", p.seed);
  v.set("pins", p.pins);
  v.set("block", p.block);
  v.set("destructible", p.destructible);
  v.set("openable", p.openable);
  v.set("room", p.room);
  v.set("wall", p.wall);
  v.set("light", p.light);
  return v;
}
Value light_json(const DressedLight& l) {
  Value v(json::Object{});
  v.set("x", l.x);
  v.set("y", l.y);
  v.set("z", l.z);
  v.set("kind", l.kind);
  v.set("radius", l.radius);
  v.set("colour", rgb_json(l.colour));
  v.set("strength", l.strength);
  v.set("flicker", l.flicker);
  v.set("speed", l.speed);
  v.set("seed", l.seed);
  v.set("prop", l.prop);
  v.set("flame", l.flame);
  return v;
}

}  // namespace

Value to_json(const DungeonDressing& S) {
  json::Array rooms, props, lights, doors, rugs;
  for (const DressedRoom& r : S.rooms) rooms.push_back(room_json(r));
  for (const DressedProp& p : S.props) props.push_back(prop_json(p));
  for (const DressedLight& l : S.lights) lights.push_back(light_json(l));
  for (const DressedDoor& d : S.doors) {
    Value v(json::Object{});
    v.set("cell", d.cell);
    v.set("i", d.i);
    v.set("j", d.j);
    v.set("axis", d.axis);
    v.set("locked", d.locked);
    v.set("jambs", d.jambs);
    doors.push_back(std::move(v));
  }
  for (const Rug& r : S.rugs) {
    Value v(json::Object{});
    v.set("i0", r.i0);
    v.set("j0", r.j0);
    v.set("i1", r.i1);
    v.set("j1", r.j1);
    v.set("style", r.style);
    rugs.push_back(std::move(v));
  }
  Value v(json::Object{});
  v.set("theme", to_json(S.theme));
  v.set("w", S.w);
  v.set("d", S.d);
  v.set("tile", S.tile);
  v.set("cells", array_of(S.cells));
  v.set("floor", array_of(S.floor));
  v.set("decor", array_of(S.decor));
  v.set("variant", array_of(S.variant));
  v.set("roomOf", array_of(S.room_of));
  v.set("rooms", Value(std::move(rooms)));
  v.set("props", Value(std::move(props)));
  v.set("lights", Value(std::move(lights)));
  v.set("doors", Value(std::move(doors)));
  v.set("rugs", Value(std::move(rugs)));
  v.set("stairsUp", stairs_json(S.stairs_up));
  v.set("stairsDown", stairs_json(S.stairs_down));
  v.set("pillars", array_of(S.pillars));
  v.set("blocked", array_of(S.blocked));
  v.set("start", cell_json(S.start));
  v.set("exit", cell_json(S.exit));
  v.set("key", cell_json(S.key));
  v.set("boss", cell_json(S.boss));
  v.set("stats", S.stats);
  return v;
}

DungeonDressing dressing_of(const Value& v) {
  DungeonDressing S;
  S.theme = crawl_theme_of(v["theme"]);
  S.w = int_of(v, "w");
  S.d = int_of(v, "d");
  S.tile = v["tile"].as_number();
  S.cells = vector_of<std::uint8_t>(v["cells"]);
  S.floor = vector_of<std::uint8_t>(v["floor"]);
  S.decor = vector_of<std::uint8_t>(v["decor"]);
  S.variant = vector_of<std::uint8_t>(v["variant"]);
  S.room_of = vector_of<std::int16_t>(v["roomOf"]);
  for (const Value& r : v["rooms"].as_array()) S.rooms.push_back({int_of(r, "id"), int_of(r, "i0"), int_of(r, "j0"), int_of(r, "i1"), int_of(r, "j1"), r["kind"].as_string(), vector_of<int>(r["cells"]), vector_of<int>(r["entries"])});
  for (const Value& x : v["props"].as_array()) {
    DressedProp p;
    p.id = x["id"].as_string();
    p.x = x["x"].as_number();
    p.z = x["z"].as_number();
    p.yaw = x["yaw"].as_number();
    p.seed = x["seed"].as_number();
    p.pins = x["pins"];
    p.block = x["block"].as_bool();
    p.destructible = x["destructible"].as_bool();
    p.openable = x["openable"].as_bool();
    p.room = int_of(x, "room");
    p.wall = int_of(x, "wall");
    p.light = int_of(x, "light");
    S.props.push_back(std::move(p));
  }
  for (const Value& x : v["lights"].as_array()) {
    DressedLight l;
    l.x = x["x"].as_number();
    l.y = x["y"].as_number();
    l.z = x["z"].as_number();
    l.kind = x["kind"].as_string();
    l.radius = x["radius"].as_number();
    l.colour = rgb_read(x["colour"]);
    l.strength = x["strength"].as_number();
    l.flicker = x["flicker"].as_number();
    l.speed = x["speed"].as_number();
    l.seed = x["seed"].as_number();
    l.prop = int_of(x, "prop");
    l.flame = x["flame"].as_bool();
    S.lights.push_back(std::move(l));
  }
  for (const Value& x : v["doors"].as_array()) S.doors.push_back({int_of(x, "cell"), int_of(x, "i"), int_of(x, "j"), int_of(x, "axis"), x["locked"].as_bool(), x["jambs"].as_bool()});
  for (const Value& x : v["rugs"].as_array()) S.rugs.push_back({int_of(x, "i0"), int_of(x, "j0"), int_of(x, "i1"), int_of(x, "j1"), int_of(x, "style")});
  const auto stairs = [](const Value& x) -> std::optional<Stairs> {
    if (x.is_null()) return std::nullopt;
    return Stairs{int_of(x, "i"), int_of(x, "j"), int_of(x, "dir")};
  };
  S.stairs_up = stairs(v["stairsUp"]);
  S.stairs_down = stairs(v["stairsDown"]);
  S.pillars = vector_of<int>(v["pillars"]);
  S.blocked = vector_of<std::uint8_t>(v["blocked"]);
  S.start = cell_read(v["start"]);
  S.exit = cell_read(v["exit"]);
  if (!v["key"].is_null()) S.key = cell_read(v["key"]);
  if (!v["boss"].is_null()) S.boss = cell_read(v["boss"]);
  S.stats = v["stats"];
  return S;
}

Value dressed_room_alone(const DungeonDressing& S, int room) {
  for (const DressedRoom& r : S.rooms) {
    if (r.id != room) continue;
    json::Array props, lights;
    for (const DressedProp& p : S.props)
      if (p.room == room) props.push_back(prop_json(p));
    for (const DressedLight& l : S.lights)
      if (l.prop >= 0 && S.props[at(l.prop)].room == room) lights.push_back(light_json(l));
    Value v(json::Object{});
    v.set("room", room_json(r));
    v.set("props", Value(std::move(props)));
    v.set("lights", Value(std::move(lights)));
    return v;
  }
  throw std::range_error("No dressed room " + std::to_string(room) + ".");
}

}  // namespace keel::worldgen
