// packages/worldgen/src/runner.ts.
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "keel/js_math.hpp"
#include "keel/worldgen_crawl.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;

namespace {

constexpr std::array<Cellat, 4> STEP{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
int left_of(int h) { return (h + 1) & 3; }
int right_of(int h) { return (h + 3) & 3; }
using CellList = std::vector<Cellat>;

struct Maker {
  const RunnerParams& params;
  int len_lo, len_hi, width, w, d;
  Rng R;
  std::vector<std::uint8_t> cells, claim;
  std::vector<Room> rooms;
  std::vector<RunnerLeg> legs;
  int reach, margin;
  int OUT;

  bool inside(int i, int j, int m = 2) const { return i >= m && j >= m && i < w - m && j < d - m; }
  template <class Fn>
  bool box(Cellat from, int h, int len, int pad, const Fn& fn) const {
    const auto [sx, sz] = STEP[at(h)];
    const auto [px, pz] = STEP[at((h + 1) & 3)];
    for (int t = 0; t <= len; ++t)
      for (int s = -pad; s < width + pad; ++s)
        if (!fn(from[0] + sx * t + px * s, from[1] + sz * t + pz * s)) return false;
    return true;
  }
  bool free(Cellat from, int h, int len) const {
    const int skip = margin + 1;
    const auto [sx, sz] = STEP[at(h)];
    return box({from[0] + sx * skip, from[1] + sz * skip}, h, std::max(0, len - skip), margin - width, [this](int i, int j) { return inside(i, j) && !claim[at(j * w + i)]; });
  }
  void carve(Cellat from, int h, int len) {
    box(from, h, len, 0, [this](int i, int j) {
      if (inside(i, j, 1)) cells[at(j * w + i)] = kCorridor;
      return true;
    });
  }
  void stake(Cellat from, int h, int len) {
    box(from, h, len, margin - width, [this](int i, int j) {
      if (inside(i, j, 0)) claim[at(j * w + i)] = 1;
      return true;
    });
  }
  Cellat corner_of(Cellat from, int hd, int len, int nh) const {
    const auto [sx, sz] = STEP[at(hd)];
    const Cellat to{from[0] + sx * len, from[1] + sz * len};
    if (nh == ((hd + 1) & 3)) return to;
    const auto [px, pz] = STEP[at((hd + 1) & 3)];
    return {to[0] - sx * (width - 1) + px * (width - 1), to[1] - sz * (width - 1) + pz * (width - 1)};
  }
  CellList cells_of(Cellat from, int hd, int len) const {
    CellList out;
    box(from, hd, len, 0, [&out](int i, int j) {
      out.push_back({i, j});
      return true;
    });
    return out;
  }
  struct Way {
    std::vector<RunnerLeg> legs;
    Cellat on;
    CellList cells;
    std::array<CellList, 2> ends;
  };
  Way way(Cellat from, int hd, int len, int b, int first, int second) const {
    const int L = left_of(hd), Rt = right_of(hd);
    const Cellat a0 = corner_of(from, hd, len, first);
    const Cellat b0 = corner_of(a0, first, OUT, hd);
    const Cellat c0 = corner_of(b0, hd, b, second);
    const Cellat on = corner_of(c0, second, OUT, hd);
    const auto mk = [](Cellat f, int h2, int l, const char* turn) {
      const auto [sx, sz] = STEP[at(h2)];
      RunnerLeg leg;
      leg.from = f;
      leg.to = {f[0] + sx * l, f[1] + sz * l};
      leg.heading = h2;
      leg.length = l;
      leg.turn = turn;
      return leg;
    };
    const char* const back = hd == left_of(first) ? "left" : "right";
    Way out;
    out.legs = {mk(a0, first, OUT, first == L ? "right" : "left"), mk(b0, hd, b, second == Rt ? "right" : "left"), mk(c0, second, OUT, back)};
    CellList ca = cells_of(a0, first, OUT), cb = cells_of(b0, hd, b), cc = cells_of(c0, second, OUT);
    out.on = on;
    out.cells = ca;
    out.cells.insert(out.cells.end(), cb.begin(), cb.end());
    out.cells.insert(out.cells.end(), cc.begin(), cc.end());
    out.ends = {std::move(ca), std::move(cc)};
    return out;
  }
  struct Made {
    std::array<std::vector<RunnerLeg>, 2> split;
    Cellat on;
  };
  std::optional<Made> split(Cellat from, int hd, int len, int b) {
    const int L = left_of(hd), Rt = right_of(hd);
    const Way lw = way(from, hd, len, b, L, Rt), rw = way(from, hd, len, b, Rt, L);
    if (lw.on != rw.on) return std::nullopt;
    const auto room_of = [this](const CellList& a, const CellList& c) {
      std::array<int, 4> r{w, d, -1, -1};
      for (const CellList* list : {&a, &c})
        for (const auto& [i, j] : *list) {
          r[0] = std::min(r[0], i);
          r[1] = std::min(r[1], j);
          r[2] = std::max(r[2], i);
          r[3] = std::max(r[3], j);
        }
      return r;
    };
    const std::array<int, 4> r1 = room_of(lw.ends[0], rw.ends[0]), r2 = room_of(lw.ends[1], rw.ends[1]);
    CellList all = lw.cells;
    all.insert(all.end(), rw.cells.begin(), rw.cells.end());
    int i0 = std::min(r1[0], r2[0]), j0 = std::min(r1[1], r2[1]), i1 = std::max(r1[2], r2[2]), j1 = std::max(r1[3], r2[3]);
    for (const auto& [i, j] : all) {
      i0 = std::min(i0, i);
      j0 = std::min(j0, j);
      i1 = std::max(i1, i);
      j1 = std::max(j1, j);
    }
    const int pad = margin - width;
    std::set<int> own;
    box(from, hd, len, pad, [&](int i, int j) {
      own.insert(j * w + i);
      return true;
    });
    for (int j = j0 - pad; j <= j1 + pad; ++j)
      for (int i = i0 - pad; i <= i1 + pad; ++i) {
        if (!inside(i, j)) return std::nullopt;
        if (claim[at(j * w + i)] && !own.count(j * w + i)) return std::nullopt;
      }
    if (!free(lw.on, hd, len_lo)) return std::nullopt;
    for (const auto& [i, j] : all) cells[at(j * w + i)] = kCorridor;
    for (const std::array<int, 4>* r : {&r1, &r2}) {
      const auto [a0, b0, a1, b1] = *r;
      for (int j = b0; j <= b1; ++j)
        for (int i = a0; i <= a1; ++i) cells[at(j * w + i)] = kFloor;
      rooms.push_back({static_cast<int>(rooms.size()), a0, b0, a1 - a0 + 1, b1 - b0 + 1, "room", std::nullopt});
    }
    for (int j = j0 - pad; j <= j1 + pad; ++j)
      for (int i = i0 - pad; i <= i1 + pad; ++i) claim[at(j * w + i)] = 1;
    return Made{{lw.legs, rw.legs}, lw.on};
  }
};

}  // namespace

RunnerParams runner_params_of(const Value& v) {
  const auto integer = [](const Value* from, std::string_view key) -> std::optional<int> {
    const auto x = detail::opt_number(from, key);
    return x ? std::optional<int>(static_cast<int>(*x)) : std::nullopt;
  };
  const auto pair = [](const Value* from, std::string_view key) -> std::optional<std::array<int, 2>> {
    const Value* x = from ? from->find(key) : nullptr;
    if (!x || x->is_null()) return std::nullopt;
    return std::array<int, 2>{static_cast<int>((*x)[std::size_t{0}].as_number()), static_cast<int>((*x)[std::size_t{1}].as_number())};
  };
  RunnerParams p;
  p.legs = integer(&v, "legs");
  p.width = integer(&v, "width");
  p.hall_reach = integer(&v, "hallReach");
  p.length = pair(&v, "length");
  p.size = pair(&v, "size");
  p.halls = detail::opt_number(&v, "halls");
  p.forks = detail::opt_number(&v, "forks");
  p.loops = detail::opt_number(&v, "loops");
  if (const Value* loop = v.find("loop"); loop && !loop->is_null()) {
    p.loop_out = integer(loop, "out");
    p.loop_length = pair(loop, "length");
  }
  return p;
}

Runner generate_runner(const std::string& seed, const RunnerParams& params) {
  const int legs_wanted = params.legs.value_or(12);
  const auto [len_lo, len_hi] = params.length.value_or(std::array<int, 2>{7, 14});
  const int width = std::max(1, params.width.value_or(2));
  const int side = 120 + 12 * std::max(0, params.hall_reach.value_or(2) - 2);
  const auto [w, d] = params.size.value_or(std::array<int, 2>{side, side});
  const int reach = std::max(1, params.hall_reach.value_or(2));
  Maker M{params, len_lo, len_hi, width, w, d, Rng(seed_of(seed, "runner")), std::vector<std::uint8_t>(at(w * d)), std::vector<std::uint8_t>(at(w * d)), {}, {}, reach, width + reach + 1, std::max(width + 3, params.loop_out.value_or(5))};
  Rng& R = M.R;
  Cellat here{4, d / 2 - (width >> 1)};
  int h = 0;
  std::string last_turn;
  const Cellat start{here[0] + 1, here[1]};
  for (int n = 0; n < legs_wanted; ++n) {
    int len = static_cast<int>(R.int_(len_lo, len_hi));
    while (len >= len_lo && !M.free(here, h, len)) len -= 1;
    if (len < len_lo) break;
    M.carve(here, h, len);
    const auto [sx, sz] = STEP[at(h)];
    const Cellat to{here[0] + sx * len, here[1] + sz * len};
    int hall = -1;
    std::array<int, 2> hall_span{0, 0};
    if (R.chance(params.halls.value_or(0.3)) && len >= 8) {
      const auto [px, pz] = STEP[at((h + 1) & 3)];
      const int mid = len / 2;
      const int half = std::min(std::max(3, reach + 1), len / 2 - 1);
      const int grow = reach;
      int i0 = w, j0 = d, i1 = 0, j1 = 0;
      for (int t = mid - half; t <= mid + half; ++t)
        for (int s = -grow; s < width + grow; ++s) {
          const int i = here[0] + sx * t + px * s;
          const int j = here[1] + sz * t + pz * s;
          if (!M.inside(i, j, 1)) continue;
          M.cells[at(j * w + i)] = kFloor;
          i0 = std::min(i0, i);
          j0 = std::min(j0, j);
          i1 = std::max(i1, i);
          j1 = std::max(j1, j);
        }
      if (i1 >= i0) {
        hall = static_cast<int>(M.rooms.size());
        hall_span = {mid - half, mid + half};
        M.rooms.push_back({hall, i0, j0, i1 - i0 + 1, j1 - j0 + 1, "room", std::nullopt});
      }
    }
    M.stake(here, h, len);
    const int left = (h + 1) & 3, right = (h + 3) & 3;
    const auto corner_for = [&, sx = sx, sz = sz](int nh) -> Cellat {
      if (nh == left) return to;
      const auto [px, pz] = STEP[at(left)];
      return {to[0] - sx * (width - 1) + px * (width - 1), to[1] - sz * (width - 1) + pz * (width - 1)};
    };
    const auto reach_of = [&](int nh) {
      int l = len_lo;
      if (!M.free(corner_for(nh), nh, l)) return 0;
      while (l < len_hi * 3 && M.free(corner_for(nh), nh, l + 2)) l += 2;
      return l;
    };
    const auto make_leg = [&](const std::string& turn, bool fork) {
      RunnerLeg leg;
      leg.from = here;
      leg.to = to;
      leg.heading = h;
      leg.length = len;
      leg.turn = turn;
      leg.fork = fork;
      leg.hall = hall;
      leg.hall_span = hall_span;
      leg.hall_reach = hall >= 0 ? reach : 0;
      return leg;
    };
    if (n < legs_wanted - 2 && R.chance(params.loops.value_or(0))) {
      const int block = params.loop_length ? static_cast<int>(R.int_((*params.loop_length)[0], (*params.loop_length)[1])) : static_cast<int>(R.int_(12, 18));
      if (std::optional<Maker::Made> made = M.split(here, h, len, block)) {
        RunnerLeg leg = make_leg("split", false);
        leg.split = made->split;
        M.legs.push_back(std::move(leg));
        here = made->on;
        last_turn.clear();
        continue;
      }
    }
    const int room_l = reach_of(left), room_r = reach_of(right);
    const bool can_l = room_l > 0, can_r = room_r > 0;
    const bool last = n == legs_wanted - 1 || (!can_l && !can_r);
    const double lean = last_turn == "left" ? 0.25 : last_turn == "right" ? 0.75 : 0.5;
    const bool pick_l = room_l > room_r * 1.5 ? true : room_r > room_l * 1.5 ? false : R.chance(lean);
    const std::string turn = last ? "end" : can_l && can_r ? (pick_l ? "left" : "right") : can_l ? "left" : "right";
    if (turn != "end") last_turn = turn;
    const bool fork = turn != "end" && (turn == "left" ? can_r : can_l) && R.chance(params.forks.value_or(0.35));
    if (fork) {
      const int other = turn == "left" ? right : left;
      const int stub = std::min(4, len_lo - 2);
      M.carve(corner_for(other), other, stub);
      M.stake(corner_for(other), other, stub);
    }
    M.legs.push_back(make_leg(turn, fork));
    if (turn == "end") break;
    h = turn == "left" ? left : right;
    here = corner_for(h);
  }
  if (M.legs.empty()) throw std::range_error("A runner with no legs.");
  const Cellat exit = M.legs.back().to;
  M.cells[at(start[1] * w + start[0])] = kFloor;
  M.cells[at(exit[1] * w + exit[0])] = kFloor;
  Runner out;
  Dungeon& D = out.dungeon;
  D.w = w;
  D.d = d;
  D.start = start;
  D.exit = exit;
  D.algorithm = "bsp";
  D.seed = seed;
  int forks = 0, splits = 0;
  for (const RunnerLeg& l : M.legs) {
    if (l.fork) forks += 1;
    if (l.split) splits += 1;
  }
  D.stats.set("legs", static_cast<int>(M.legs.size()));
  D.stats.set("forks", forks);
  D.stats.set("halls", static_cast<int>(M.rooms.size()));
  D.stats.set("splits", splits);
  D.cells = std::move(M.cells);
  D.rooms = std::move(M.rooms);
  out.legs = std::move(M.legs);
  out.width = width;
  return out;
}

Value to_json(const RunnerLeg& l) {
  const auto cell = [](const Cellat& c) { return Value(json::Array{c[0], c[1]}); };
  Value v(json::Object{});
  v.set("from", cell(l.from));
  v.set("to", cell(l.to));
  v.set("heading", l.heading);
  v.set("length", l.length);
  v.set("turn", l.turn);
  if (l.split) {
    Value s(json::Object{});
    const auto list = [](const std::vector<RunnerLeg>& legs) {
      json::Array a;
      for (const RunnerLeg& x : legs) a.push_back(to_json(x));
      return Value(std::move(a));
    };
    s.set("left", list((*l.split)[0]));
    s.set("right", list((*l.split)[1]));
    v.set("split", std::move(s));
  }
  v.set("fork", l.fork);
  v.set("hall", l.hall);
  v.set("hallSpan", Value(json::Array{l.hall_span[0], l.hall_span[1]}));
  v.set("hallReach", l.hall_reach);
  return v;
}

Value to_json(const Runner& r) {
  json::Array legs;
  for (const RunnerLeg& l : r.legs) legs.push_back(to_json(l));
  Value v(json::Object{});
  v.set("dungeon", to_json(r.dungeon));
  v.set("legs", Value(std::move(legs)));
  v.set("width", r.width);
  return v;
}

RunnerLeg runner_leg_of(const Value& v) {
  const auto cell = [](const Value& c) { return Cellat{static_cast<int>(c[std::size_t{0}].as_number()), static_cast<int>(c[std::size_t{1}].as_number())}; };
  RunnerLeg l;
  l.from = cell(v["from"]);
  l.to = cell(v["to"]);
  l.heading = static_cast<int>(v["heading"].as_number());
  l.length = static_cast<int>(v["length"].as_number());
  l.turn = v["turn"].as_string();
  if (const Value* s = v.find("split")) {
    std::array<std::vector<RunnerLeg>, 2> both;
    for (const Value& x : (*s)["left"].as_array()) both[0].push_back(runner_leg_of(x));
    for (const Value& x : (*s)["right"].as_array()) both[1].push_back(runner_leg_of(x));
    l.split = std::move(both);
  }
  l.fork = v["fork"].as_bool();
  l.hall = static_cast<int>(v["hall"].as_number());
  l.hall_span = cell(v["hallSpan"]);
  l.hall_reach = static_cast<int>(v["hallReach"].as_number());
  return l;
}

Runner runner_of(const Value& v) {
  Runner r;
  r.dungeon = dungeon_of(v["dungeon"]);
  for (const Value& l : v["legs"].as_array()) r.legs.push_back(runner_leg_of(l));
  r.width = static_cast<int>(v["width"].as_number());
  return r;
}

}  // namespace keel::worldgen
