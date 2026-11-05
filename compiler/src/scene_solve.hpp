// The scene solver (EU): what a level's seed, kind generators, locks and spawn rules make, as the list of things a
// game spawns at tick 0. One source: the compiler runs it for `level check` and `level edit` (lock and bake), and a build
// of a level that uses any of it carries the same text, kSceneSolveCpp, beside level_start. level_ts.cpp has its TS twin,
// which the suite holds to this one digest for digest. [private]
//
// It's a template over the JSON type, LJ in the compiler and mol::Json in a build: both have kind, yes, text (a string,
// or a number as spelled), items and fields. Spots are whole cells; every number is an integer hash or a comparison, so
// C++ and TS pick the same cells.
//   seed         the level's "seed", or the editor's `seed N` over it. A generator draws from mix(seed, its id) and its
//                own seed; a spawned thing from mix(seed, "KIND KEY"). A level with no seed draws from 0 that way.
//   gens         a generator whose "gen" is one of the game's kinds (no colon: keel/flora:scatter is the catalog's) makes
//                "count" rows from "key" up, in "region", or within "radius" of "at", or anywhere, each "apart" (1) from
//                every other thing. "params" are values, or {"range": [LO, HI]}, a whole number drawn for each row.
//                "locked": [{"key", "at", "fields"}] rows keep those and draw nothing. A key a placed thing holds is that
//                thing's: a baked row.
//   things       a placed thing with "spawn" is solved per seed: {"region"}, {"anchor": {"kind", "key"}, "radius" |
//                "offset": [dx, dy]}, {"point": [x, y], "radius"} or {"player": ID, "radius"}, and "apart". One that's
//                "locked" with an "at" stays there.
//   walk         a painted layer named "walk": a spot is on a cell that isn't 0 there. No walk layer: every cell is.
// When nothing fits, the thing isn't made and `notes` says why, "KIND KEY: why": the compiler makes that MOL0809.
#pragma once
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "level_xform.hpp"

#define MOLTEN_SCENE_SOLVE(...) \
  __VA_ARGS__                   \
  inline constexpr const char* kSceneSolveCpp = #__VA_ARGS__;

namespace molten {

MOLTEN_SCENE_SOLVE(
namespace mol_scene {

inline uint32_t fmix(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85ebca6bu;
  h ^= h >> 13;
  h *= 0xc2b2ae35u;
  h ^= h >> 16;
  return h;
}
inline uint32_t mix(uint32_t a, uint32_t b) { return fmix(a ^ (b + 0x9e3779b9u + (a << 6) + (a >> 2))); }
inline uint32_t fnv(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) {
    h ^= c;
    h *= 16777619u;
  }
  return h;
}
struct Rng {
  uint32_t s = 0;
  uint32_t next() {
    s += 0x9e3779b9u;
    return fmix(s);
  }
};

struct Walk {
  int fill = -1;
  std::map<long long, std::string> chunks;
  bool on(long long x, long long y) const {
    if (fill < 0) return true;
    int v = fill;
    auto it = chunks.find((y / 32) * 65536 + x / 32);
    if (it != chunks.end()) {
      const std::string& t = it->second;
      const size_t at = size_t((y % 32) * 65 + (x % 32) * 2);
      auto h = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
      if (at + 1 < t.size()) v = h(t[at]) * 16 + h(t[at + 1]);
    }
    return v != 0;
  }
};

template <class J>
const J& get(const J& o, const std::string& name) {
  static const J none;
  for (const auto& f : o.fields) {
    if (f.first == name) return f.second;
  }
  return none;
}
template <class J>
double num(const J& v) { return std::strtod(v.text.c_str(), nullptr); }
template <class J>
J whole_j(long long n) {
  J v;
  v.kind = J::Num;
  v.text = std::to_string(n);
  return v;
}
template <class J>
J text_j(const std::string& s) {
  J v;
  v.kind = J::Str;
  v.text = s;
  return v;
}
template <class J>
void put(J& o, const std::string& name, const J& value) {
  for (auto& f : o.fields) {
    if (f.first == name) {
      f.second = value;
      return;
    }
  }
  o.fields.emplace_back(name, value);
}

struct Area {
  int shape = 0;  // 0 the map, 1 a rect, 2 a polygon, 3 a circle (cx, cy, r), 4 one spot (x, y).
  std::vector<double> n;
  std::string name;
};

struct Placer {
  long long w = 0, h = 0;
  const Walk* walk = nullptr;
  std::vector<std::pair<double, double>> taken;

  bool in_area(const Area& a, long long x, long long y) const {
    const double fx = double(x), fy = double(y);
    if (a.shape == 1) return fx >= a.n[0] && fy >= a.n[1] && fx < a.n[2] && fy < a.n[3];
    if (a.shape == 3) {
      const double dx = fx - a.n[0];
      const double dy = fy - a.n[1];
      const double xx = dx * dx;
      const double yy = dy * dy;
      const double d = xx + yy;
      const double rr = a.n[2] * a.n[2];
      return d <= rr;
    }
    if (a.shape == 4) return x == (long long)std::floor(a.n[0]) && y == (long long)std::floor(a.n[1]);
    if (a.shape == 2) {
      bool in = false;
      const size_t k = a.n.size() / 2;
      for (size_t i = 0, j = k - 1; i < k; j = i, i += 1) {
        const double xi = a.n[2 * i], yi = a.n[2 * i + 1], xj = a.n[2 * j], yj = a.n[2 * j + 1];
        if ((yi > fy) != (yj > fy)) {
          const double t = (xj - xi) * (fy - yi);
          const double cross = t / (yj - yi) + xi;
          if (fx < cross) in = !in;
        }
      }
      return in;
    }
    return true;
  }
  // 0 when (x, y) is free, else why not: 1 off walkable ground, 2 too close to another thing.
  int free_at(long long x, long long y, double apart) const {
    if (walk != nullptr && !walk->on(x, y)) return 1;
    if (apart > 0) {
      const double aa = apart * apart;
      for (const auto& [tx, ty] : taken) {
        const double dx = double(x) - tx;
        const double dy = double(y) - ty;
        const double xx = dx * dx;
        const double yy = dy * dy;
        const double d = xx + yy;
        if (d < aa) return 2;
      }
    }
    return 0;
  }
  // A free cell of the area, drawn from rng: 64 tries, then every cell in order. Empty when it found one, else why not.
  std::string place(const Area& a, double apart, const std::string& apart_text, Rng& rng, long long& ox, long long& oy) {
    double lo_x = 0, lo_y = 0, hi_x = double(w - 1), hi_y = double(h - 1);
    if (a.shape == 1) lo_x = a.n[0], lo_y = a.n[1], hi_x = a.n[2], hi_y = a.n[3];
    if (a.shape == 3) lo_x = a.n[0] - a.n[2], lo_y = a.n[1] - a.n[2], hi_x = a.n[0] + a.n[2], hi_y = a.n[1] + a.n[2];
    if (a.shape == 4) lo_x = hi_x = a.n[0], lo_y = hi_y = a.n[1];
    if (a.shape == 2) {
      lo_x = hi_x = a.n[0], lo_y = hi_y = a.n[1];
      for (size_t i = 0; i + 1 < a.n.size(); i += 2) {
        lo_x = std::min(lo_x, a.n[i]), hi_x = std::max(hi_x, a.n[i]);
        lo_y = std::min(lo_y, a.n[i + 1]), hi_y = std::max(hi_y, a.n[i + 1]);
      }
    }
    const long long lx = std::max(0LL, (long long)std::floor(lo_x)), ly = std::max(0LL, (long long)std::floor(lo_y));
    const long long hx = std::min(w - 1, (long long)std::ceil(hi_x)), hy = std::min(h - 1, (long long)std::ceil(hi_y));
    if (lx > hx || ly > hy) return a.name + " has no cell inside the level";
    const unsigned long long sx = (unsigned long long)(hx - lx + 1), sy = (unsigned long long)(hy - ly + 1);
    auto take = [&](long long x, long long y) {
      ox = x, oy = y;
      taken.emplace_back(double(x), double(y));
      return std::string();
    };
    if (a.shape != 4) {
      for (int t = 0; t < 64; t += 1) {
        const long long x = lx + (long long)(rng.next() % sx);
        const long long y = ly + (long long)(rng.next() % sy);
        if (in_area(a, x, y) && free_at(x, y, apart) == 0) return take(x, y);
      }
    }
    if (sx * sy > (1ULL << 20)) return a.name + " has too many cells to look at each, and 64 tries found none free";
    long long cells = 0, off = 0, close = 0;
    for (long long y = ly; y <= hy; y += 1) {
      for (long long x = lx; x <= hx; x += 1) {
        if (!in_area(a, x, y)) continue;
        cells += 1;
        const int why = free_at(x, y, apart);
        if (why == 0) return take(x, y);
        (why == 1 ? off : close) += 1;
      }
    }
    if (cells == 0) return a.name + " has no cell inside the level";
    std::string why = "of the " + std::to_string(cells) + (cells == 1 ? " cell of " : " cells of ") + a.name + ", ";
    if (off > 0) why += std::to_string(off) + " " + (off == 1 ? "is" : "are") + " off walkable ground";
    if (off > 0 && close > 0) why += " and ";
    if (close > 0) why += std::to_string(close) + " " + (close == 1 ? "is" : "are") + " closer than " + apart_text + " to another thing";
    return why;
  }
};

template <class J>
std::string point_text(const J& p) {
  return p.items.size() == 2 ? "[" + p.items[0].text + ", " + p.items[1].text + "]" : "[]";
}

// The things a level makes at tick 0, in order: placed ones, then each kind generator's rows by id and key, then the
// spawned ones. `seed` is the editor's, or -1 for the level's own.
template <class J>
std::vector<J> scene_things(const J& level, long long seed, const Walk& walk, std::vector<std::string>& notes) {
  const J& own = get(level, std::string("seed"));
  const bool seeded = seed >= 0 || own.kind == J::Num;
  const uint32_t base = seed >= 0 ? uint32_t(seed) : own.kind == J::Num ? uint32_t(std::strtoull(own.text.c_str(), nullptr, 10)) : 0u;
  const J& size = get(level, std::string("size"));
  Placer p;
  p.w = size.items.size() == 2 ? std::strtoll(size.items[0].text.c_str(), nullptr, 10) : 0;
  p.h = size.items.size() == 2 ? std::strtoll(size.items[1].text.c_str(), nullptr, 10) : 0;
  p.walk = &walk;
  std::vector<J> out;
  std::map<std::string, std::pair<double, double>> where;
  std::map<std::string, bool> held;
  auto name_of = [](const J& kind, const J& key) { return kind.text + " " + key.text; };
  const std::vector<J>& things = get(level, std::string("things")).items;
  const std::vector<J>& gens = get(level, std::string("gens")).items;
  auto region = [&](const std::string& name, Area& a) {
    for (const J& r : get(level, std::string("regions")).items) {
      if (get(r, std::string("name")).text != name) continue;
      const J& rect = get(r, std::string("rect"));
      a.name = "region " + name;
      if (rect.kind == J::Arr) {
        a.shape = 1;
        for (const J& n : rect.items) a.n.push_back(num(n));
      } else {
        a.shape = 2;
        for (const J& q : get(r, std::string("polygon")).items)
          for (const J& n : q.items) a.n.push_back(num(n));
      }
      return true;
    }
    return false;
  };
  auto circle = [](double x, double y, double r, const std::string& name) {
    Area a;
    a.shape = 3;
    a.n = {x, y, r};
    a.name = name;
    return a;
  };
  // Placed things first, and every locked row, so what's drawn after keeps clear of them.
  for (const J& t : things) {
    const std::string name = name_of(get(t, std::string("kind")), get(t, std::string("key")));
    held[name] = true;
    const J& at = get(t, std::string("at"));
    if (get(t, std::string("spawn")).kind == J::Obj && !(get(t, std::string("locked")).yes && at.kind == J::Arr)) continue;
    out.push_back(t);
    if (at.kind == J::Arr && at.items.size() == 2) {
      where[name] = {num(at.items[0]), num(at.items[1])};
      p.taken.emplace_back(num(at.items[0]), num(at.items[1]));
    }
  }
  for (const J& g : gens) {
    for (const J& l : get(g, std::string("locked")).items) {
      const J& at = get(l, std::string("at"));
      if (at.kind == J::Arr && at.items.size() == 2) p.taken.emplace_back(num(at.items[0]), num(at.items[1]));
    }
  }
  std::vector<const J*> order;
  for (const J& g : gens) order.push_back(&g);
  for (size_t i = 1; i < order.size(); i += 1)
    for (size_t j = i; j > 0 && get(*order[j], std::string("id")).text < get(*order[j - 1], std::string("id")).text; j -= 1) std::swap(order[j], order[j - 1]);
  for (const J* gp : order) {
    const J& g = *gp;
    const J& kind = get(g, std::string("gen"));
    if (kind.kind != J::Str || kind.text.find(':') != std::string::npos) continue;
    const std::string id = get(g, std::string("id")).text;
    const J& gs = get(g, std::string("seed"));
    const uint32_t own_seed = gs.kind == J::Num ? uint32_t(std::strtoull(gs.text.c_str(), nullptr, 10)) : 0u;
    const uint32_t from = seeded ? mix(mix(base, fnv(id)), own_seed) : mix(fnv(id), own_seed);
    const J& cj = get(g, std::string("count"));
    const J& kj = get(g, std::string("key"));
    const J& aj = get(g, std::string("apart"));
    const long long count = cj.kind == J::Num ? std::min(10000LL, std::strtoll(cj.text.c_str(), nullptr, 10)) : 0;
    const long long key0 = kj.kind == J::Num ? std::strtoll(kj.text.c_str(), nullptr, 10) : 1;
    const double apart = aj.kind == J::Num ? num(aj) : 1.0;
    const std::string apart_text = aj.kind == J::Num ? aj.text : std::string("1");
    Area area;
    area.name = "the map";
    const J& rj = get(g, std::string("region"));
    const J& at = get(g, std::string("at"));
    if (rj.kind == J::Str) {
      if (!region(rj.text, area)) {
        for (long long i = 0; i < count; i += 1) notes.push_back(kind.text + " " + std::to_string(key0 + i) + ": there's no region " + rj.text);
        continue;
      }
    } else if (at.kind == J::Arr && at.items.size() == 2) {
      const J& radius = get(g, std::string("radius"));
      area = circle(num(at.items[0]), num(at.items[1]), radius.kind == J::Num ? num(radius) : 0.0, (radius.kind == J::Num ? "radius " + radius.text : std::string("radius 0")) + " around " + point_text(at));
    }
    for (long long i = 0; i < count; i += 1) {
      const std::string key = std::to_string(key0 + i), name = kind.text + " " + key;
      if (held.count(name) != 0) continue;
      J t;
      t.kind = J::Obj;
      t.fields.emplace_back("kind", kind);
      t.fields.emplace_back("key", whole_j<J>(key0 + i));
      const J* lock = nullptr;
      for (const J& l : get(g, std::string("locked")).items) {
        if (get(l, std::string("key")).text == key) lock = &l;
      }
      if (lock != nullptr) {
        const J& la = get(*lock, std::string("at"));
        if (la.kind == J::Arr) {
          t.fields.emplace_back("at", la);
          if (la.items.size() == 2) where[name] = {num(la.items[0]), num(la.items[1])};
        }
        J fields = get(*lock, std::string("fields"));
        fields.kind = J::Obj;
        t.fields.emplace_back("fields", fields);
        out.push_back(t);
        continue;
      }
      Rng rng{mix(from, uint32_t(i))};
      long long x = 0, y = 0;
      const std::string why = p.place(area, apart, apart_text, rng, x, y);
      if (!why.empty()) {
        notes.push_back(name + ": " + why);
        continue;
      }
      J spot;
      spot.kind = J::Arr;
      spot.items = {whole_j<J>(x), whole_j<J>(y)};
      t.fields.emplace_back("at", spot);
      where[name] = {double(x), double(y)};
      J fields;
      fields.kind = J::Obj;
      for (const auto& [field, value] : get(g, std::string("params")).fields) {
        const J& range = get(value, std::string("range"));
        if (value.kind == J::Obj && range.kind == J::Arr && range.items.size() == 2) {
          const long long lo = std::strtoll(range.items[0].text.c_str(), nullptr, 10), hi = std::strtoll(range.items[1].text.c_str(), nullptr, 10);
          const unsigned long long span = hi >= lo ? (unsigned long long)(hi - lo) + 1 : 1;
          fields.fields.emplace_back(field, whole_j<J>(lo + (long long)(rng.next() % span)));
        } else {
          fields.fields.emplace_back(field, value);
        }
      }
      t.fields.emplace_back("fields", fields);
      out.push_back(t);
    }
  }
  // Spawned things, in the level's order: one whose anchor isn't placed yet waits for it.
  std::vector<const J*> waiting;
  for (const J& t : things) {
    if (get(t, std::string("spawn")).kind == J::Obj && !(get(t, std::string("locked")).yes && get(t, std::string("at")).kind == J::Arr)) waiting.push_back(&t);
  }
  for (bool moved = true; moved && !waiting.empty();) {
    moved = false;
    for (size_t w = 0; w < waiting.size();) {
      const J& t = *waiting[w];
      const std::string name = name_of(get(t, std::string("kind")), get(t, std::string("key")));
      const J& rule = get(t, std::string("spawn"));
      const J& anchor = get(rule, std::string("anchor"));
      const J& radius = get(rule, std::string("radius"));
      const J& aj = get(rule, std::string("apart"));
      const std::string rtext = radius.kind == J::Num ? radius.text : std::string("0");
      const double r = radius.kind == J::Num ? num(radius) : 0.0;
      Area area;
      area.name = "the map";
      std::string missing;
      if (anchor.kind == J::Obj) {
        const std::string of = name_of(get(anchor, std::string("kind")), get(anchor, std::string("key")));
        auto it = where.find(of);
        if (it == where.end()) {
          w += 1;
          continue;
        }
        const J& offset = get(rule, std::string("offset"));
        if (offset.kind == J::Arr && offset.items.size() == 2) {
          area.shape = 4;
          area.n = {it->second.first + num(offset.items[0]), it->second.second + num(offset.items[1])};
          area.name = "the spot " + of + " + " + point_text(offset);
        } else {
          area = circle(it->second.first, it->second.second, r, "radius " + rtext + " around " + of);
        }
      } else if (get(rule, std::string("region")).kind == J::Str) {
        if (!region(get(rule, std::string("region")).text, area)) missing = "there's no region " + get(rule, std::string("region")).text;
      } else if (get(rule, std::string("point")).kind == J::Arr && get(rule, std::string("point")).items.size() == 2) {
        const J& pt = get(rule, std::string("point"));
        area = circle(num(pt.items[0]), num(pt.items[1]), r, "radius " + rtext + " around " + point_text(pt));
      } else if (get(rule, std::string("player")).kind == J::Num) {
        const std::string id = get(rule, std::string("player")).text;
        missing = "player " + id + " has no start";
        for (const J& pl : get(level, std::string("players")).items) {
          const J& start = get(pl, std::string("start"));
          if (get(pl, std::string("id")).text == id && start.kind == J::Arr && start.items.size() == 2) {
            area = circle(num(start.items[0]), num(start.items[1]), r, "radius " + rtext + " around player " + id + "'s start");
            missing.clear();
          }
        }
      }
      waiting.erase(waiting.begin() + long(w));
      moved = true;
      if (!missing.empty()) {
        notes.push_back(name + ": " + missing);
        continue;
      }
      Rng rng{seeded ? mix(base, fnv(name)) : fnv(name)};
      long long x = 0, y = 0;
      const std::string why = p.place(area, aj.kind == J::Num ? num(aj) : 1.0, aj.kind == J::Num ? aj.text : std::string("1"), rng, x, y);
      if (!why.empty()) {
        notes.push_back(name + ": " + why);
        continue;
      }
      J c = t;
      J spot;
      spot.kind = J::Arr;
      spot.items = {whole_j<J>(x), whole_j<J>(y)};
      put(c, std::string("at"), spot);
      where[name] = {double(x), double(y)};
      out.push_back(c);
    }
  }
  for (const J* t : waiting) {
    const J& anchor = get(get(*t, std::string("spawn")), std::string("anchor"));
    notes.push_back(name_of(get(*t, std::string("kind")), get(*t, std::string("key"))) + ": its anchor " + name_of(get(anchor, std::string("kind")), get(anchor, std::string("key"))) + " is never placed");
  }
  return out;
}

}  // namespace mol_scene
)


// Signed world-space scenes are an opt-in extension; the map solver's emitted bytes stay unchanged.
#define MOLTEN_WORLD_SCENE(...) __VA_ARGS__ inline constexpr const char* kWorldSceneCpp = #__VA_ARGS__;
MOLTEN_WORLD_SCENE(
namespace mol_scene {
template <class J> bool world_row(const J& t) {
  const J& rule = get(t,std::string("spawn"));
  return get(t,std::string("at")).items.size()==3 || get(rule,std::string("point")).items.size()==3 || get(rule,std::string("offset")).items.size()==3;
}
template <class J> J real_j(double x) {
  J j; j.kind=J::Num; char text[64]; std::snprintf(text,sizeof(text),"%.17g",x); j.text=text; return j;
}
template <class J> std::vector<J> world_things(const J& level,long long seed,const Walk& walk,std::vector<std::string>& notes) {
  J map=level; std::vector<J> things,gens;
  for (auto& f:map.fields) {
    if (f.first=="things") { std::vector<J> kept; for (const J& t:f.second.items) (world_row(t)?things:kept).push_back(t); f.second.items=kept; }
    if (f.first=="gens") { std::vector<J> kept; for (const J& g:f.second.items) (get(g,std::string("at")).items.size()==3?gens:kept).push_back(g); f.second.items=kept; }
  }
  std::vector<J> out=scene_things(map,seed,walk,notes);
  using V=std::array<double,3>;
  std::map<std::string,J> where; std::map<std::string,bool> held;
  std::vector<V> taken;
  auto name=[](const J& t) { return get(t,std::string("kind")).text+" "+get(t,std::string("key")).text; };
  auto coords=[](const J& p) { return V{num(p.items[0]),num(p.items[1]),num(p.items[2])}; };
  auto remember=[&](const J& t) { const J& at=get(t,std::string("at")); where[name(t)]=at; taken.push_back(coords(at)); };
  for (const J& t:things) {
    held[name(t)]=true;
    if (get(t,std::string("spawn")).kind==J::Obj && !get(t,std::string("locked")).yes) continue;
    out.push_back(t); if (get(t,std::string("at")).items.size()==3) remember(t);
  }
  for (const J& g:gens) for (const J& l:get(g,std::string("locked")).items)
    if (get(l,std::string("at")).items.size()==3) taken.push_back(coords(get(l,std::string("at"))));
  auto place=[&](const J& center,double radius,double apart,Rng& rng,J& at) {
    if (std::string why=mol_world::spot(center);!why.empty()) return why;
    if (!std::isfinite(radius)||radius<0||radius>1e9||!std::isfinite(apart)||apart<0||apart>1e12) return std::string("world radius is 0 to 1000000000 and apart is 0 to 1000000000000");
    const V c=coords(center); const long long r=(long long)std::floor(radius); const uint64_t span=uint64_t(r)*2+1;
    for (int attempt=0;attempt<64;attempt+=1) {
      V offset{0,0,0}; if (radius>0) for (double& v:offset) v=double((long long)(rng.next()%span)-r);
      const double xx=offset[0]*offset[0], yy=offset[1]*offset[1], zz=offset[2]*offset[2];
      if ((xx+yy)+zz>radius*radius) continue;
      V p{c[0]+offset[0],c[1]+offset[1],c[2]+offset[2]}; bool free=true;
      for (double v:p) if (!std::isfinite(v)||std::abs(v)>1e12) free=false;
      for (const V& other:taken) { const double dx=p[0]-other[0],dy=p[1]-other[1],dz=p[2]-other[2]; const double x2=dx*dx,y2=dy*dy,z2=dz*dz; if ((x2+y2)+z2<apart*apart) free=false; }
      if (!free) continue;
      at=center; if (radius>0) for (size_t i=0;i<3;i+=1) at.items[i]=real_j<J>(p[i]);
      taken.push_back(p); return std::string();
    }
    return std::string("64 world-space tries found no free spot within the coordinate bounds");
  };
  const J& own=get(level,std::string("seed")); const bool seeded=seed>=0||own.kind==J::Num;
  const uint32_t base=seed>=0?uint32_t(seed):own.kind==J::Num?uint32_t(std::strtoull(own.text.c_str(),nullptr,10)):0u;
  for (size_t i=1;i<gens.size();i+=1) for (size_t j=i;j>0&&get(gens[j],std::string("id")).text<get(gens[j-1],std::string("id")).text;j-=1) std::swap(gens[j],gens[j-1]);
  for (const J& g:gens) {
    const std::string kind=get(g,std::string("gen")).text,id=get(g,std::string("id")).text;
    const uint32_t mine=uint32_t(std::strtoull(get(g,std::string("seed")).text.c_str(),nullptr,10));
    const uint32_t from=seeded?mix(mix(base,fnv(id)),mine):mix(fnv(id),mine);
    const long long count=std::min(10000LL,std::strtoll(get(g,std::string("count")).text.c_str(),nullptr,10));
    const J& key=get(g,std::string("key")); const long long key0=key.kind==J::Num?std::strtoll(key.text.c_str(),nullptr,10):1;
    for (long long i=0;i<count;i+=1) {
      J t; t.kind=J::Obj; t.fields={{"kind",text_j<J>(kind)},{"key",whole_j<J>(key0+i)}};
      if (held.count(name(t))) continue;
      const J* lock=nullptr; for (const J& l:get(g,std::string("locked")).items) if (get(l,std::string("key")).text==std::to_string(key0+i)) lock=&l;
      if (lock) { put(t,std::string("at"),get(*lock,std::string("at")));put(t,std::string("fields"),get(*lock,std::string("fields")));out.push_back(t);where[name(t)]=get(t,std::string("at"));continue; }
      Rng rng{mix(from,uint32_t(i))}; J at;
      const J& radius=get(g,std::string("radius"));const J& apart=get(g,std::string("apart"));
      const std::string why=place(get(g,std::string("at")),radius.kind==J::Num?num(radius):0,apart.kind==J::Num?num(apart):1,rng,at);
      if (!why.empty()) { notes.push_back(name(t)+": "+why);continue; }
      J fields;fields.kind=J::Obj;
      for (const auto& f:get(g,std::string("params")).fields) {
        const J& range=get(f.second,std::string("range"));
        if (f.second.kind==J::Obj&&range.items.size()==2) { const long long lo=std::strtoll(range.items[0].text.c_str(),nullptr,10),hi=std::strtoll(range.items[1].text.c_str(),nullptr,10); fields.fields.emplace_back(f.first,whole_j<J>(lo+(long long)(rng.next()%(uint64_t(hi-lo)+1)))); }
        else fields.fields.push_back(f);
      }
      put(t,std::string("at"),at);put(t,std::string("fields"),fields);out.push_back(t);where[name(t)]=at;
    }
  }
  std::vector<J> waiting;for(const J& t:things) if(get(t,std::string("spawn")).kind==J::Obj&&!get(t,std::string("locked")).yes) waiting.push_back(t);
  for (bool moved=true;moved&&!waiting.empty();) {
    moved=false;
    for(size_t i=0;i<waiting.size();) {
      J t=waiting[i];const J& rule=get(t,std::string("spawn"));J center=get(rule,std::string("point"));
      const J& anchor=get(rule,std::string("anchor"));
      if(anchor.kind==J::Obj) {
        const std::string of=name(anchor);auto it=where.find(of);if(it==where.end()) { i+=1;continue; }
        const J& offset=get(rule,std::string("offset"));center=it->second;
        if(offset.items.size()!=3) { notes.push_back(name(t)+": world anchor needs a three-component offset");waiting.erase(waiting.begin()+i);moved=true;continue; }
        for(size_t k=0;k<3;k+=1) center.items[k]=real_j<J>(num(center.items[k])+num(offset.items[k]));
      }
      Rng rng{seeded?mix(base,fnv(name(t))):fnv(name(t))}; J at;
      const J& radius=get(rule,std::string("radius"));const J& apart=get(rule,std::string("apart"));
      const std::string why=place(center,radius.kind==J::Num?num(radius):0,apart.kind==J::Num?num(apart):1,rng,at);
      if(why.empty()) {put(t,std::string("at"),at);out.push_back(t);where[name(t)]=at;} else notes.push_back(name(t)+": "+why);
      waiting.erase(waiting.begin()+i);moved=true;
    }
  }
  for(const J& t:waiting) notes.push_back(name(t)+": its world anchor is never placed");
  return out;
}
}
)


inline constexpr const char* kWorldSceneTs=R"TS(
function world_row$(t$T)$T { return world_point$(t.at)||world_point$(t.spawn?.point)||world_point$(t.spawn?.offset) }
function world_things$(level$T,seed$T,walk$T,notes$T)$T {
  const things=(level.things??[]).filter(world_row$),gens=(level.gens??[]).filter((g$T)=>world_point$(g.at))
  const out=scene_map_things$({...level,things:(level.things??[]).filter((t$T)=>!world_row$(t)),gens:(level.gens??[]).filter((g$T)=>!world_point$(g.at))},seed,walk,notes)
  const where=new Map(),held=new Set(),taken$T=[]
  const name=(t$T)=>t.kind+' '+String(t.key)
  for(const t of things) { held.add(name(t));if(t.spawn&&!t.locked) continue;out.push(t);if(world_point$(t.at)){where.set(name(t),t.at);taken.push(t.at)} }
  for(const g of gens) for(const l of g.locked??[]) if(world_point$(l.at)) taken.push(l.at)
  const place=(center$T,radius$T,apart$T,rng$T)$T=>{
    const why=world_spot$(center);if(why!=='') return [why,null]
    if(!Number.isFinite(radius)||radius<0||radius>1e9||!Number.isFinite(apart)||apart<0||apart>1e12) return ['world radius is 0 to 1000000000 and apart is 0 to 1000000000000',null]
    const r=Math.floor(radius),span=r*2+1
    for(let attempt=0;attempt<64;attempt+=1) {
      const offset=radius>0?[rng.next()%span-r,rng.next()%span-r,rng.next()%span-r]:[0,0,0]
      const [x,y,z]=offset;if((x*x+y*y)+z*z>radius*radius) continue
      const p=center.map((v$T,i$T)=>v+offset[i])
      if(p.some((v$T)=>!Number.isFinite(v)||Math.abs(v)>1e12)) continue
      if(taken.some((other$T)=>{const dx=p[0]-other[0],dy=p[1]-other[1],dz=p[2]-other[2];return (dx*dx+dy*dy)+dz*dz<apart*apart})) continue
      taken.push(p);return ['',radius>0?p:center]
    }
    return ['64 world-space tries found no free spot within the coordinate bounds',null]
  }
  const seeded=seed>=0||typeof level.seed==='number',base=seed>=0?seed>>>0:typeof level.seed==='number'?level.seed>>>0:0
  gens.sort((a$T,b$T)=>a.id<b.id?-1:a.id>b.id?1:0)
  for(const g of gens) {
    const from=seeded?scene_mix$(scene_mix$(base,scene_fnv$(g.id)),g.seed>>>0):scene_mix$(scene_fnv$(g.id),g.seed>>>0)
    for(let i=0;i<Math.min(10000,g.count??0);i+=1) {
      const t$T={kind:g.gen,key:(g.key??1)+i};if(held.has(name(t))) continue
      const lock=(g.locked??[]).find((l$T)=>l.key===t.key)
      if(lock){t.at=lock.at;t.fields=lock.fields;out.push(t);where.set(name(t),t.at);continue}
      const rng=scene_rng$(scene_mix$(from,i)),[why,at]=place(g.at,g.radius??0,g.apart??1,rng)
      if(why!==''){notes.push(name(t)+': '+why);continue}
      const fields$T={}
      for(const [field,value] of Object.entries(g.params??{}) as any) fields[field]=value!==null&&typeof value==='object'&&Array.isArray(value.range)&&value.range.length===2?value.range[0]+rng.next()%(value.range[1]-value.range[0]+1):value
      t.at=at;t.fields=fields;out.push(t);where.set(name(t),at)
    }
  }
  const waiting=things.filter((t$T)=>t.spawn&&!t.locked)
  for(let moved=true;moved&&waiting.length;) {
    moved=false
    for(let i=0;i<waiting.length;) {
      const t$T={...waiting[i]},rule=t.spawn;let center=rule.point
      if(rule.anchor) {
        const at=where.get(name(rule.anchor));if(at===undefined){i+=1;continue}
        if(!world_point$(rule.offset)){notes.push(name(t)+': world anchor needs a three-component offset');waiting.splice(i,1);moved=true;continue}
        center=at.map((v$T,k$T)=>v+rule.offset[k])
      }
      const rng=scene_rng$(seeded?scene_mix$(base,scene_fnv$(name(t))):scene_fnv$(name(t))),[why,at]=place(center,rule.radius??0,rule.apart??1,rng)
      if(why===''){t.at=at;out.push(t);where.set(name(t),at)}else notes.push(name(t)+': '+why)
      waiting.splice(i,1);moved=true
    }
  }
  for(const t of waiting) notes.push(name(t)+': its world anchor is never placed')
  return out
}
)TS";

}  // namespace molten
