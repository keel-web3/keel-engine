// The plant catalogue, each kind a recipe over a handful of growth habits: packages/flora/src/plants.ts. Draws go in the TS's order, so
// wherever two arguments both draw they are taken into names first.
#include <cmath>
#include <deque>
#include <map>
#include <mutex>
#include <numbers>
#include <stdexcept>

#include "keel/dmath.hpp"
#include "keel/flora.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/lit_geometry.hpp"
#include "keel/plain.hpp"

namespace keel::flora {
namespace {

constexpr double kTau = std::numbers::pi * 2;
const V3 kUp{0, 1, 0};
const char* const kBark = "#6a4a34";
const char* const kGreenStem = "#5c7d3f";
const char* const kStone = "#85817a";

double sn(double v) { return jsmath::sin(v); }
double cs(double v) { return jsmath::cos(v); }
V3 add(const V3& a, const V3& b) { return v3_add(a, b); }
V3 mul(const V3& a, double k) { return v3_mul(a, k); }
V3 unit(const V3& a) { return v3_unit(a); }

using Path = std::vector<V3>;

template <class T, class F>
T with(F f) {
  T o;
  f(o);
  return o;
}

/** An outline of the catalogue's own: kept for the life of the program, as the TS's literals are. */
const std::vector<double>* outline(std::vector<double> values) {
  static std::deque<std::vector<double>> held;
  held.push_back(std::move(values));
  return &held.back();
}

Path arc(double yaw, double reach, double height, double droop, int steps = 5, const V3& from = {0, 0, 0}) {
  Path path;
  for (int i = 0; i <= steps; i += 1) {
    const double t = static_cast<double>(i) / steps, out = reach * t;
    path.push_back(add(from, {cs(yaw) * out, height * t - droop * height * t * t, sn(yaw) * out}));
  }
  return path;
}

struct ShrubOptions {
  double height = 1, spread = 0.75, canes = 5, leaves = 130;
  std::array<double, 2> leaf{0.16, 0.09};
  const std::vector<double>* outline = &leaf_oval();
  double droop = 0.15, core = 0.7;
  std::string wood = kBark, own;
  double blooms = 0, bloomSize = 0.1;
  std::string bloomForm = "puff";
  double berries = 0;
  std::string berry = "#a52a2a";
  double lift = 0;
};

struct ShellSpot {
  V3 p, out;
};

void shrub(PlantBuilder& b, const ShrubOptions& o) {
  const double h = o.height, spread = o.spread, lift = o.lift;
  const auto r = [&] { return b.random(); };
  std::vector<Path> canes;
  const double caneCount = b.many(o.canes);
  for (int i = 0; i < caneCount; i += 1) {
    const double yaw = r() * kTau;
    const double reach = spread * (0.4 + 0.5 * r());
    const double height = h * (0.6 + 0.3 * r());
    canes.push_back(arc(yaw, reach, height, 0.15, 4));
    b.tube(canes.back(), 0.022, 0.006, 4, {.role = kRoleOwn, .tone = o.wood, .phase = i / 5.0});
  }
  const bool own = !o.own.empty();
  if (o.core > 0) {
    const double phase = r();
    b.lump({0, lift + h * 0.5, 0}, {spread * o.core, h * 0.46, spread * o.core}, 0.16, 1, {.role = own ? kRoleOwn : kRoleLeaf, .tone = own ? o.own : std::string(kBark), .shade = 0.5, .phase = phase});
  }
  const double len = o.leaf[0], wid = o.leaf[1];
  const auto shell = [&](double spot) -> ShellSpot {
    const double a = spot * kTau * 7.3 + r() * 1.2, u = 0.08 + 0.92 * r(), y = std::sqrt(u), ring = std::sqrt(1 - u * 0.96), k = 0.72 + 0.34 * r();
    const V3 out{cs(a) * ring, y, sn(a) * ring};
    return {{out[0] * spread * k, lift + h * 0.08 + out[1] * h * 0.9 * k, out[2] * spread * k}, out};
  };
  const double leaves = b.many(o.leaves);
  for (int i = 0; i < leaves; i += 1) {
    const ShellSpot spot = shell(i / leaves);
    const V3 out = spot.out;
    V3 p = spot.p;
    if (!(o.core > 0)) p = canes[i % canes.size()][1 + static_cast<int>(std::floor(r() * 4))];
    const V3 dir = unit(add(out, V3{(r() - 0.5) * 0.9, (r() - 0.3) * 0.8, (r() - 0.5) * 0.9}));
    const double length = len * (0.7 + 0.6 * r());
    const double width = wid * (0.7 + 0.6 * r());
    const double phase = std::fmod(std::floor(i / 9.0) * 0.137, 1.0);
    PartStyle style{.shade = 0.74 + 0.36 * p[1] / h, .phase = phase, .flutter = 1, .outline = o.outline, .droop = o.droop};
    if (own) {
      style.role = kRoleOwn;
      style.tone = o.own;
    }
    b.leaf(p, dir, unit(add(out, {0, 0.6, 0})), length, width, style);
  }
  const double size = o.bloomSize;
  const std::string& form = o.bloomForm;
  const double blooms = b.many(o.blooms);
  for (int i = 0; i < blooms; i += 1) {
    const auto [p, out] = shell(r());
    const double phase = r();
    if (form == "puff") {
      b.lump(add(p, mul(out, 0.03)), {size, size * 0.85, size}, 0.2, 1, {.role = kRoleBloom, .phase = phase, .flutter = 0.3});
    } else if (form == "truss") {
      for (int k = 0; k < 5; k += 1) b.lump(add(p, V3{(r() - 0.5) * size * 1.6, (r() - 0.2) * size, (r() - 0.5) * size * 1.6}), {size * 0.5, size * 0.5, size * 0.5}, 0.1, 0, {.role = kRoleBloom, .phase = phase});
    } else if (form == "spire") {
      b.lump(add(p, {0, size * 1.2, 0}), {size * 0.4, size * 1.4, size * 0.4}, 0.2, 1, {.role = kRoleBloom, .phase = phase, .flutter = 0.3});
    } else {
      for (int k = 0; k < 5; k += 1) {
        const double a = (k / 5.0) * kTau;
        b.leaf(p, unit(add(out, {cs(a), 0, sn(a)})), out, size * 1.1, size * 0.8, {.role = kRoleBloom, .phase = phase, .outline = &leaf_round(), .fold = 0.1});
      }
    }
  }
  const double berries = b.many(o.berries);
  for (int i = 0; i < berries; i += 1) {
    const V3 p = shell(r()).p;
    const double phase = r();
    b.lump(p, {0.028, 0.028, 0.028}, 0, 0, {.role = kRoleOwn, .tone = o.berry, .phase = phase});
  }
}

struct FlowerOptions {
  double stems = 1, lean = 0.1, leaves = 3;
  std::array<double, 2> leaf{0.26, 0.07};
  double basal = 0;
  std::string head = "daisy";
  double size = 0.14, petals = 10;
  std::optional<std::string> eye;
  std::string stem = kGreenStem;
  double nod = 0.04;
};

void flower(PlantBuilder& b, const FlowerOptions& o) {
  const auto r = [&] { return b.random(); };
  const double stems = o.stems, size = o.size, petals = o.petals;
  const std::string& head = o.head;
  const std::string stemTone = o.stem;
  const std::string eye = o.eye.value_or("#d9a527");
  for (int s = 0; s < stems; s += 1) {
    const double yaw = r() * kTau, phase = r(), h = stems == 1 ? 1 : 0.7 + 0.3 * r();
    const double reach = o.lean * (stems == 1 ? 0.5 : 1 + r());
    const Path path = arc(yaw, reach, h, o.nod, 5);
    b.tube(path, 0.012, 0.007, 4, {.role = kRoleOwn, .tone = stemTone, .phase = phase});
    const double leaves = b.many(o.leaves);
    for (int i = 0; i < leaves; i += 1) {
      const double t = 0.15 + 0.6 * r();
      const V3 at = path[static_cast<int>(std::floor(t * 5))];
      const double a = r() * kTau;
      b.leaf(at, {cs(a), 0.65, sn(a)}, kUp, o.leaf[0], o.leaf[1], {.phase = phase, .flutter = 0.6, .outline = &leaf_blade(), .droop = 0.3});
    }
    const V3 top = path[5], axis = unit(add(top, mul(path[4], -1)));
    const PartStyle bloom{.role = kRoleBloom, .phase = phase, .flutter = 0.35};
    const auto petal = [&](const std::vector<double>& shape, double fold) {
      PartStyle p = bloom;
      p.outline = &shape;
      p.fold = fold;
      return p;
    };
    if (head == "daisy" || head == "disc") {
      const double cup = head == "disc" ? 0.1 : 0.35;
      const double many = b.many(petals);
      for (int i = 0; i < many; i += 1) {
        const double a = (i / petals) * kTau;
        b.leaf(top, {cs(a), cup, sn(a)}, axis, size * (head == "disc" ? 0.9 : 1), size * (head == "disc" ? 0.36 : 0.42), petal(leaf_oval(), 0.15));
      }
      b.lump(add(top, mul(axis, size * 0.1)), {size * (head == "disc" ? 0.7 : 0.34), size * 0.2, size * (head == "disc" ? 0.7 : 0.34)}, 0.05, 1, {.role = kRoleOwn, .tone = eye, .phase = phase});
    } else if (head == "cup" || head == "trumpet") {
      const double rise = head == "cup" ? 1.5 : 0.8;
      const double many = b.many(petals);
      for (int i = 0; i < many; i += 1) {
        const double a = (i / petals) * kTau;
        b.leaf(top, {cs(a), rise, sn(a)}, {cs(a), -0.6, sn(a)}, size * 1.5, size * 0.95, petal(leaf_round(), -0.25));
      }
      if (head == "trumpet") b.lump(add(top, {0, size * 0.3, 0}), {size * 0.12, size * 0.5, size * 0.12}, 0, 0, {.role = kRoleOwn, .tone = eye, .phase = phase});
    } else if (head == "spike") {
      const double many = b.many(16);
      for (int i = 0; i < many; i += 1) {
        const double t = i / 15.0, a = i * 2.4, y = 1 - t * size * 3;
        const V3 c = add(top, {cs(a) * size * 0.26 * (0.6 + t), y - 1, sn(a) * size * 0.26 * (0.6 + t)});
        PartStyle p = bloom;
        p.shade = 0.85 + 0.25 * r();
        b.lump(c, {size * 0.17 * (0.6 + t), size * 0.17, size * 0.17 * (0.6 + t)}, 0, 0, p);
      }
    } else if (head == "bells") {
      const double many = b.many(6);
      for (int i = 0; i < many; i += 1) {
        const double t = i / 5.0, a = i * 2.2;
        const V3 c = add(top, {cs(a) * size * 0.8, -t * size * 3, sn(a) * size * 0.8});
        for (int k = 0; k < 4; k += 1) {
          const double q = (k / 4.0) * kTau;
          b.leaf(c, {cs(q) * 0.5, -1, sn(q) * 0.5}, {cs(q), 0, sn(q)}, size * 0.9, size * 0.6, petal(leaf_round(), -0.2));
        }
      }
    } else if (head == "ball") {
      b.lump(top, {size, size, size}, 0.08, 2, bloom);
    } else {
      const double many = b.many(9);
      for (int i = 0; i < many; i += 1) {
        const double a = i * 2.4, q = std::sqrt(i / 9.0) * size * 1.3;
        b.tube({top, add(top, {cs(a) * q, size * 0.6, sn(a) * q})}, 0.004, 0.003, 3, {.role = kRoleOwn, .tone = stemTone, .phase = phase});
        b.lump(add(top, {cs(a) * q, size * 0.65, sn(a) * q}), {size * 0.22, size * 0.14, size * 0.22}, 0, 0, bloom);
      }
    }
  }
  const double basal = b.many(o.basal);
  for (int i = 0; i < basal; i += 1) {
    const double a = r() * kTau;
    const double phase = r();
    b.leaf({0, 0.01, 0}, {cs(a), 0.55, sn(a)}, kUp, 0.34, 0.1, {.phase = phase, .flutter = 0.5, .outline = &leaf_blade(), .droop = 0.35});
  }
}

struct TuftOptions {
  double blades = 26, spread = 0.3, width = 0.035, droop = 0.35;
  std::string crown = "none";
  double crowns = 0;
  std::string crownTone = "#d8c8a0", own;
};

void tuft(PlantBuilder& b, const TuftOptions& o) {
  const auto r = [&] { return b.random(); };
  const double blades = b.many(o.blades), spread = o.spread, wide = o.width;
  static const std::vector<double> kBody{1, 1}, kTip{1, 0.5, 0};
  const bool own = !o.own.empty();
  for (int i = 0; i < blades; i += 1) {
    const double yaw = r() * kTau, h = 0.55 + 0.45 * r(), phase = r(), reach = spread * (0.4 + r());
    const V3 foot{cs(yaw) * 0.05, 0, sn(yaw) * 0.05};
    const Path path = arc(yaw, reach, h, o.droop, 4, foot);
    for (int k = 0; k < 4; k += 1) {
      const V3 a = path[k], c = path[k + 1];
      PartStyle style{.phase = phase, .flutter = 0.5, .outline = k == 3 ? &kTip : &kBody, .fold = 0.1};
      if (own) {
        style.role = kRoleOwn;
        style.tone = o.own;
      } else {
        style.shade = 0.72 + 0.1 * k;
      }
      b.leaf(a, add(c, mul(a, -1)), {-sn(yaw), 0.2, cs(yaw)}, dhypot(c[0] - a[0], c[1] - a[1], c[2] - a[2]), wide * (1 - k * 0.2), style);
    }
  }
  const std::string& crown = o.crown;
  const std::string& tone = o.crownTone;
  const double crowns = b.many(o.crowns);
  for (int i = 0; i < crowns; i += 1) {
    const double yaw = r() * kTau, phase = r();
    const Path path = arc(yaw, spread * 0.3, 1, 0.02, 4);
    b.tube(path, 0.0055, 0.0025, 3, {.role = kRoleOwn, .tone = kGreenStem, .phase = phase});
    const V3 top = path[4];
    if (crown == "cattail") {
      b.lump(add(top, {0, -0.1, 0}), {0.028, 0.1, 0.028}, 0, 1, {.role = kRoleOwn, .tone = "#5a3a22", .phase = phase});
    } else if (crown == "plume") {
      const double sprays = b.many(14);
      for (int k = 0; k < sprays; k += 1) {
        const double up = k / sprays, turn = k * 2.4, out = 0.14 + 0.16 * (1 - up);
        b.leaf(add(top, {0, -0.3 * (1 - up), 0}), {cs(turn) * out, 1, sn(turn) * out}, {sn(turn), 0, -cs(turn)}, 0.13 + 0.09 * (1 - up), 0.016, {.role = kRoleOwn, .tone = tone, .phase = phase, .flutter = 1, .outline = &leaf_blade(), .fold = 0.05});
      }
    } else {
      b.lump(add(top, {0, -0.04, 0}), {0.016, 0.06, 0.016}, 0.1, 0, {.role = kRoleOwn, .tone = tone, .phase = phase});
    }
  }
}

struct RosetteOptions {
  double leaves = 18, length = 0.9, width = 0.2, droop = 0.25, rise = 0.9;
  const std::vector<double>* outline = &leaf_blade();
  bool stalk = false, bloom = true;
  double fold = 0.35;
  std::string own;
};

void rosette(PlantBuilder& b, const RosetteOptions& o) {
  const auto r = [&] { return b.random(); };
  const double n = b.many(o.leaves);
  for (int i = 0; i < n; i += 1) {
    const double t = i / n, a = i * 2.399, rise = o.rise * (1.4 - t);
    const double length = o.length * (0.65 + 0.35 * (1 - t) + 0.1 * r());
    const double phase = r();
    PartStyle style{.shade = 0.8 + 0.3 * t, .phase = phase, .flutter = 0.3, .outline = o.outline, .fold = o.fold, .droop = o.droop};
    if (!o.own.empty()) {
      style.role = kRoleOwn;
      style.tone = o.own;
    }
    b.leaf({0, 0.02, 0}, {cs(a), rise, sn(a)}, kUp, length, o.width, style);
  }
  if (o.stalk) {
    const double phase = r();
    b.tube(arc(0, 0.03, 1.8, 0, 4), 0.03, 0.012, 5, {.role = kRoleOwn, .tone = kGreenStem, .phase = phase});
    if (o.bloom) {
      const double many = b.many(16);
      for (int i = 0; i < many; i += 1) b.lump(V3{(r() - 0.5) * 0.2, 1.3 + r() * 0.5, (r() - 0.5) * 0.2}, {0.05, 0.05, 0.05}, 0.1, 0, {.role = kRoleBloom, .phase = phase});
    }
  }
}

struct CrownOptions {
  double trunk = 0.7, girth = 0.04, fronds = 9, length = 0.6, width = 0.2;
  std::optional<double> droop;
  bool feather = false;
  std::string wood = kBark;
  double stems = 1;
  const std::vector<double>* outline = &leaf_oval();
};

void crown(PlantBuilder& b, const CrownOptions& o) {
  const auto r = [&] { return b.random(); };
  const double h = o.trunk, len = o.length;
  for (int s = 0; s < o.stems; s += 1) {
    const double yaw = r() * kTau, lean = o.stems > 1 ? 0.18 : 0.04;
    r();  // (The TS's stem phase, drawn and never read.)
    const V3 top{cs(yaw) * lean, h * (0.8 + 0.2 * r()), sn(yaw) * lean};
    const Path path{{0, 0, 0}, mul(top, 0.33), mul(top, 0.66), top};
    if (h > 0.02) b.tube(path, o.girth, o.girth * 0.6, 5, {.role = kRoleOwn, .tone = o.wood, .phase = 0});
    const double fronds = b.many(o.fronds);
    for (int i = 0; i < fronds; i += 1) {
      const double a = (i / fronds) * kTau + r() * 0.4, rise = 0.2 + r() * 0.9;
      const V3 out{cs(a), rise, sn(a)};
      const double fp = r();
      if (o.feather) {
        const Path stem = arc(a, len * 0.9, len * rise * 0.7, o.droop.value_or(1), 6, top);
        b.tube(stem, 0.006, 0.002, 3, {.role = kRoleOwn, .tone = kGreenStem, .phase = fp});
        for (int k = 1; k < 7; k += 1)
          for (const double side : {-1.0, 1.0}) {
            const V3 at = stem[std::min(6, k)];
            b.leaf(at, {-sn(a) * side, -0.15, cs(a) * side}, kUp, o.width * (1.15 - k * 0.14), 0.05, {.phase = fp, .flutter = 0.8, .outline = &leaf_blade(), .fold = 0.05});
          }
      } else {
        b.leaf(top, out, kUp, len, o.width, {.phase = fp, .flutter = 0.5, .outline = o.outline, .fold = 0.2, .droop = o.droop.value_or(0.5)});
      }
    }
  }
}

struct ColumnOptions {
  double girth = 0.09, arms = 2, ribs = 8;
  std::string tone = "#4f7a4c";
  bool bloom = false;
};

void column(PlantBuilder& b, const ColumnOptions& o) {
  const auto r = [&] { return b.random(); };
  const double g = o.girth, ribs = o.ribs;
  const std::string& tone = o.tone;
  const auto ribbed = [&](const Path& path, double r0, double r1, double phase) {
    for (int i = 0; i < ribs; i += 2) {
      const double a = (i / ribs) * kTau;
      const V3 s{cs(a) * r0 * 0.72, 0, sn(a) * r0 * 0.72};
      Path moved;
      for (const V3& p : path) moved.push_back(add(p, s));
      b.tube(moved, r0 * 0.46, r1 * 0.3, 5, {.role = kRoleOwn, .tone = tone, .shade = 0.88 + 0.2 * r(), .phase = phase});
    }
    b.tube(path, r0 * 0.85, r1 * 0.5, 7, {.role = kRoleOwn, .tone = tone, .shade = 0.72, .phase = phase});
  };
  const Path trunk{{0, 0, 0}, {0, 0.3, 0}, {0, 0.62, 0}, {0, 0.88, 0}, {0, 1, 0}};
  ribbed(trunk, g, g * 0.8, 0);
  for (int i = 0; i < o.arms; i += 1) {
    const double a = r() * kTau + i * 2.2, y = 0.36 + r() * 0.26, out = 0.2 + r() * 0.08, top = y + 0.24 + r() * 0.16;
    ribbed({{0, y, 0}, {cs(a) * out * 0.6, y + 0.01, sn(a) * out * 0.6}, {cs(a) * out, y + 0.08, sn(a) * out}, {cs(a) * out, top, sn(a) * out}}, g * 0.62, g * 0.5, 0);
  }
  if (o.bloom) b.lump({0, 1.01, 0}, {g * 0.5, g * 0.3, g * 0.5}, 0.2, 1, {.role = kRoleBloom});
}

void barrel_cactus(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  const double ribs = b.many(14);
  for (int i = 0; i < ribs; i += 1) {
    const double a = (i / 14.0) * kTau;
    b.lump({cs(a) * 0.34, 0.44, sn(a) * 0.34}, {0.13, 0.46, 0.13}, 0, 1, {.role = kRoleOwn, .tone = "#5a8150", .shade = 0.85 + 0.2 * r()});
  }
  b.lump({0, 0.44, 0}, {0.4, 0.5, 0.4}, 0, 2, {.role = kRoleOwn, .tone = "#46693f", .shade = 0.8});
  const double buds = b.many(6);
  for (int i = 0; i < buds; i += 1) {
    const double a = r() * kTau;
    b.lump({cs(a) * 0.12, 0.95, sn(a) * 0.12}, {0.05, 0.05, 0.05}, 0.1, 0, {.role = kRoleBloom});
  }
}

void pad(PlantBuilder& b, const V3& at, double yaw, double size, int depth) {
  const V3 c = add(at, {cs(yaw) * size * 0.3, size * 0.9, sn(yaw) * size * 0.3});
  b.lump(c, {size * 0.72, size, size * 0.2}, 0.05, 1, {.role = kRoleOwn, .tone = "#5e8c52", .shade = 0.85 + 0.2 * b.random()});
  if (depth <= 0) {
    b.lump(add(c, {0, size, 0}), {0.03, 0.04, 0.03}, 0, 0, {.role = kRoleBloom});
    return;
  }
  for (int i = 0; i < 2; i += 1) pad(b, add(c, {0, size * 0.75, 0}), yaw + 1 + b.random() * 2, size * 0.8, depth - 1);
}

void pads(PlantBuilder& b) {
  for (int i = 0; i < 2; i += 1) pad(b, {0, 0, 0}, i * 3 + b.random(), 0.2, 2);
}

struct RockOptions {
  std::string tone = kStone;
  double flat = 1, count = 1, rough = 0.14;
  bool moss = false;
};

void rock(PlantBuilder& b, const RockOptions& o) {
  const auto r = [&] { return b.random(); };
  const double n = o.count;
  for (int i = 0; i < n; i += 1) {
    const double s = n == 1 ? 1 : 0.35 + 0.5 * r(), a = r() * kTau, q = n == 1 ? 0 : r() * 1.2;
    const V3 size{s * (0.7 + 0.4 * r()) * (1 / o.flat), s * 0.62, s * (0.7 + 0.4 * r())};
    b.lump({cs(a) * q, s * 0.34, sn(a) * q}, size, o.rough, 2, {.role = kRoleOwn, .tone = o.tone, .shade = 0.82 + 0.25 * r(), .facets = true});
    if (o.moss) b.lump({cs(a) * q, s * 0.72, sn(a) * q}, {s * 0.55, s * 0.22, s * 0.55}, 0.25, 1, {.shade = 0.85, .phase = r()});
  }
}

struct LogOptions {
  std::string tone = "#5d4634";
  bool moss = false, stump = false;
};

void log(PlantBuilder& b, const LogOptions& o) {
  const auto r = [&] { return b.random(); };
  if (o.stump) {
    b.tube({{0, 0, 0}, {0, 0.5, 0}, {0, 1, 0}}, 0.55, 0.42, 9, {.role = kRoleOwn, .tone = o.tone});
    b.lump({0, 1, 0}, {0.42, 0.04, 0.42}, 0, 2, {.role = kRoleOwn, .tone = "#b49a70"});
  } else {
    b.tube({{-1.8, 0.28, 0}, {-0.6, 0.3, 0.05}, {0.6, 0.27, -0.04}, {1.8, 0.24, 0}}, 0.3, 0.2, 8, {.role = kRoleOwn, .tone = o.tone});
    b.tube({{0.3, 0.45, 0}, {0.5, 0.8, 0.25}}, 0.07, 0.03, 5, {.role = kRoleOwn, .tone = o.tone});
  }
  if (o.moss)
    for (int i = 0; i < 6; i += 1) {
      const V3 at = o.stump ? V3{(r() - 0.5) * 0.7, r() * 0.8, (r() - 0.5) * 0.7} : V3{(r() - 0.5) * 3, 0.5, (r() - 0.5) * 0.25};
      b.lump(at, {0.26, 0.09, 0.2}, 0.3, 1, {.shade = 0.9});
    }
}

struct ToadstoolOptions {
  double count = 3, flat = 1;
  bool spots = false;
};

void toadstool(PlantBuilder& b, const ToadstoolOptions& o) {
  const auto r = [&] { return b.random(); };
  for (int i = 0; i < o.count; i += 1) {
    const double s = 0.5 + 0.5 * r(), a = r() * kTau, q = i == 0 ? 0 : 0.2 + 0.3 * r(), x = cs(a) * q, z = sn(a) * q;
    b.tube({{x, 0, z}, {x, s * 0.5, z}, {x, s * 0.9, z}}, 0.07 * s, 0.05 * s, 5, {.role = kRoleOwn, .tone = "#e8dfc8"});
    b.lump({x, s * 0.92, z}, {0.34 * s, 0.17 * s / o.flat, 0.34 * s}, 0, 2, {.role = kRoleBloom});
    if (o.spots)
      for (int k = 0; k < 5; k += 1) {
        const double q2 = r() * kTau;
        b.lump({x + cs(q2) * 0.18 * s, s * 1.04, z + sn(q2) * 0.18 * s}, {0.04, 0.015, 0.04}, 0, 0, {.role = kRoleOwn, .tone = "#f4efe2"});
      }
  }
}

void pad_leaves(PlantBuilder& b, bool bloom) {
  const auto r = [&] { return b.random(); };
  static const std::vector<double> kPad{0.25, 0.9, 1};
  const double count = b.many(5);
  for (int i = 0; i < count; i += 1) {
    const double a = r() * kTau, q = i == 0 ? 0 : 0.25 + r() * 0.5;
    const V3 c{cs(a) * q, 0.03, sn(a) * q};
    for (int k = 0; k < 9; k += 1) {
      const double t = (k / 9.0) * kTau * 0.94;
      b.leaf(c, {cs(t), 0.02, sn(t)}, kUp, 0.3, 0.2, {.phase = r(), .flutter = 0.1, .outline = &kPad, .fold = 0});
    }
  }
  b.lump({0, 1, 0}, {0.002, 0.002, 0.002}, 0, 0, {});
  if (bloom)
    for (int k = 0; k < 8; k += 1) {
      const double t = (k / 8.0) * kTau;
      b.leaf({0, 0.06, 0}, {cs(t), 0.8, sn(t)}, kUp, 0.26, 0.11, {.role = kRoleBloom, .fold = -0.1});
    }
}

struct HangOptions {
  double strands = 6, spread = 0.25, leaves = 10;
  std::array<double, 2> leaf{0.05, 0.035};
  std::optional<std::string> tone;
  bool tips = false, beard = false;
  const std::vector<double>* outline = &leaf_oval();
};

void hanging(PlantBuilder& b, const HangOptions& o) {
  const auto r = [&] { return b.random(); };
  const double spread = o.spread, strands = b.many(o.strands);
  for (int s = 0; s < strands; s += 1) {
    const double a = r() * kTau, q = r() * spread, x = cs(a) * q, z = sn(a) * q, len = 0.5 + 0.5 * r(), phase = r();
    Path path;
    for (int i = 0; i <= 6; i += 1) {
      const double t = i / 6.0;
      path.push_back({x + sn(t * 5 + phase * 6) * 0.015, -len * t, z + cs(t * 4 + phase * 6) * 0.015});
    }
    b.tube(path, 0.006, 0.002, 3, {.role = kRoleOwn, .tone = o.tone.value_or(kGreenStem), .phase = phase});
    const double n = b.many(o.leaves);
    for (int i = 0; i < n; i += 1) {
      const double t = (i + 0.5) / n;
      const V3 at = path[static_cast<int>(std::floor(t * 6))];
      const double q2 = r() * kTau;
      if (o.beard) b.leaf(at, {cs(q2) * 0.3, -1, sn(q2) * 0.3}, {cs(q2), 0, sn(q2)}, 0.09, 0.012, {.role = kRoleOwn, .tone = o.tone.value_or("#8f9a84"), .phase = phase, .flutter = 1, .outline = &leaf_needle(), .fold = 0});
      else b.leaf(at, {cs(q2), -0.5, sn(q2)}, {cs(q2), 0.5, sn(q2)}, o.leaf[0], o.leaf[1], {.phase = phase, .flutter = 1, .outline = o.outline});
    }
    if (o.tips)
      for (int i = 0; i < 9; i += 1) b.lump(add(path[6], V3{(r() - 0.5) * 0.02 * (9 - i), 0.02 * (9 - i), (r() - 0.5) * 0.02 * (9 - i)}), {0.016, 0.014, 0.016}, 0, 0, {.role = kRoleBloom, .phase = phase});
  }
}

void proproots(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  const double roots = b.many(9);
  for (int i = 0; i < roots; i += 1) {
    const double a = (i / 9.0) * kTau + r() * 0.3, q = 0.28 + r() * 0.2;
    b.tube({{cs(a) * q, 0, sn(a) * q}, {cs(a) * q * 0.75, 0.22, sn(a) * q * 0.75}, {cs(a) * q * 0.3, 0.42, sn(a) * q * 0.3}, {0, 0.5, 0}}, 0.022, 0.018, 4, {.role = kRoleOwn, .tone = "#4e4034"});
  }
  b.tube({{0, 0.4, 0}, {0, 0.8, 0}}, 0.045, 0.03, 5, {.role = kRoleOwn, .tone = "#4e4034"});
  shrub(b, with<ShrubOptions>([](auto& o) { o.height = 0.75; o.spread = 0.6; o.canes = 1; o.leaves = 170; o.leaf = {0.09, 0.05}; o.core = 0.62; o.lift = 0.55; }));
}

void bamboo_clump(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  const double canes = b.many(9);
  for (int i = 0; i < canes; i += 1) {
    const double a = r() * kTau, q = r() * 0.14;
    const V3 base{cs(a) * q, 0, sn(a) * q};
    const double h = 0.7 + r() * 0.3, phase = r();
    const Path path = arc(a, 0.12, h, 0.02, 6, base);
    b.tube(path, 0.016, 0.009, 5, {.role = kRoleOwn, .tone = "#7a9a4c", .phase = phase});
    for (int k = 2; k <= 6; k += 1)
      for (int l = 0; l < 4; l += 1) {
        const double q2 = r() * kTau;
        b.leaf(path[k], {cs(q2), -0.1, sn(q2)}, kUp, 0.14, 0.022, {.phase = phase, .flutter = 1, .outline = &leaf_blade(), .droop = 0.3});
      }
  }
}

struct FernOptions {
  double fronds = 9, wide = 0.25;
};

void fern(PlantBuilder& b, const FernOptions& o) {
  const auto r = [&] { return b.random(); };
  const double fronds = b.many(o.fronds);
  for (int i = 0; i < fronds; i += 1) {
    const double a = (i / o.fronds) * kTau + r() * 0.3, phase = r(), reach = 0.72 + r() * 0.3;
    const Path path = arc(a, reach, 1, 0.82, 7);
    b.tube(path, 0.008, 0.002, 3, {.role = kRoleOwn, .tone = kGreenStem, .phase = phase});
    for (int k = 1; k <= 7; k += 1)
      for (const double s : {-1.0, 1.0}) b.leaf(path[k], {-sn(a) * s + cs(a) * 0.4, -0.1, cs(a) * s + sn(a) * 0.4}, kUp, o.wide * (1.25 - k * 0.15), 0.05, {.phase = phase, .flutter = 0.7, .outline = &leaf_blade(), .fold = 0.08});
  }
}

void ocotillo(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  for (int i = 0; i < 10; i += 1) {
    const double a = r() * kTau, p = r();
    const double reach = 0.3 + r() * 0.25;
    const double height = 0.8 + r() * 0.2;
    const Path path = arc(a, reach, height, 0.02, 5);
    b.tube(path, 0.012, 0.004, 3, {.role = kRoleOwn, .tone = "#6a5a48", .phase = p});
    for (int k = 1; k < 5; k += 1) b.leaf(path[k], {cs(k * 2.0), 0.5, sn(k * 2.0)}, kUp, 0.05, 0.022, {.phase = p, .flutter = 1});
  }
}

void pitcher_plant(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  for (int i = 0; i < 6; i += 1) {
    const double a = r() * kTau;
    const double height = 0.85 + r() * 0.15;
    const Path p = arc(a, 0.3, height, 0, 4);
    b.tube(p, 0.03, 0.09, 6, {.role = kRoleBloom, .phase = r()});
  }
}

void sphagnum(PlantBuilder& b) {
  const auto r = [&] { return b.random(); };
  for (int i = 0; i < 8; i += 1) {
    const V3 at{(r() - 0.5) * 1.6, 0.25, (r() - 0.5) * 1.6};
    b.lump(at, {0.5, 0.42, 0.5}, 0.16, 1, {.shade = 0.85 + 0.25 * r()});
  }
}

void termite_mound(PlantBuilder& b) {
  b.lump({0, 0.5, 0}, {0.33, 0.55, 0.33}, 0.2, 2, {.role = kRoleOwn, .tone = "#a4633c", .facets = true});
  b.lump({0.12, 0.72, 0.05}, {0.13, 0.32, 0.13}, 0.2, 1, {.role = kRoleOwn, .tone = "#a4633c"});
}

template <class F>
PlantDef bush(F f) {
  const ShrubOptions o = with<ShrubOptions>(f);
  return {.make = [o](PlantBuilder& b) { shrub(b, o); }, .group = "bush", .give = 1.3, .sway = 0.5, .round = 0.65, .shadow = true};
}
template <class F>
PlantDef bloom(F f) {
  const FlowerOptions o = with<FlowerOptions>(f);
  return {.make = [o](PlantBuilder& b) { flower(b, o); }, .group = "flower", .give = 1.8, .sway = 1};
}
template <class F>
PlantDef grass(F f) {
  const TuftOptions o = with<TuftOptions>(f);
  return {.make = [o](PlantBuilder& b) { tuft(b, o); }, .group = "grass", .give = 2, .sway = 1};
}
template <class F>
PlantDef wet(F f) {
  PlantDef def = grass(f);
  def.group = "wetland";
  return def;
}
PlantDef under(Recipe make, double sway = 0.7) { return {.make = std::move(make), .group = "understory", .give = 1.7, .sway = sway, .round = 0.35, .shadow = true}; }
PlantDef thing(Recipe make, bool shadow = true) { return {.make = std::move(make), .group = "object", .give = 0, .sway = 0, .shadow = shadow}; }
PlantDef dry(Recipe make, double sway = 0) { return {.make = std::move(make), .group = "desert", .give = 1.2, .sway = sway, .shadow = true}; }
template <class F>
PlantDef fall(F f) {
  const HangOptions o = with<HangOptions>(f);
  return {.make = [o](PlantBuilder& b) { hanging(b, o); }, .group = "hanging", .give = 1.3, .sway = 1, .hang = true};
}
template <class F>
PlantDef shroom(F f) {
  const ToadstoolOptions o = with<ToadstoolOptions>(f);
  return {.make = [o](PlantBuilder& b) { toadstool(b, o); }, .group = "fungus", .give = 0, .sway = 0};
}

struct Catalogue {
  std::map<std::string, PlantDef, std::less<>> defs;
  std::vector<std::string> kinds;
  std::uint64_t version = 0;
  std::mutex lock;
};

Catalogue& catalogue() {
  static Catalogue* all = [] {
    auto* c = new Catalogue;
    const std::vector<std::pair<std::string, PlantDef>> plants{
#include "catalogue.inc"
    };
    for (const auto& [kind, def] : plants) {
      c->defs[kind] = def;
      c->kinds.push_back(kind);
    }
    return c;
  }();
  return *all;
}

PlantBuilder made(std::string_view kind, double seed, double detail, int only, const PlantDef*& out) {
  out = &plant_def(kind);
  PlantBuilder builder(seed, detail, only);
  out->make(builder);
  return builder;
}

FinishOptions finish_of(const PlantDef& def) {
  double give = def.give.value_or(0);
  if (give == 0 || std::isnan(give)) give = 1;
  return {.give = give, .hang = def.hang.value_or(false), .round = def.round.value_or(0)};
}

}  // namespace

const std::vector<std::string>& plant_kinds() { return catalogue().kinds; }

const PlantDef& plant_def(std::string_view kind) {
  Catalogue& c = catalogue();
  const auto it = c.defs.find(kind);
  if (it == c.defs.end()) throw std::runtime_error("Unknown plant " + std::string(kind) + ".");
  return it->second;
}

const PlantDef* find_plant(std::string_view kind) {
  Catalogue& c = catalogue();
  const auto it = c.defs.find(kind);
  return it == c.defs.end() ? nullptr : &it->second;
}

void define_plant(const std::string& kind, PlantDef def) {
  Catalogue& c = catalogue();
  const std::lock_guard guard(c.lock);
  c.defs[kind] = std::move(def);
  c.version += 1;
}

PlantShape plant_shape(std::string_view kind, double seed, double detail) {
  const PlantDef* def = nullptr;
  PlantBuilder builder = made(kind, seed, detail, -1, def);
  lit::GeometryPtr geometry = builder.finish(finish_of(*def));
  return {std::move(geometry), builder.parts()};
}

std::shared_ptr<const PlantShape> shared_plant(std::string_view kind, double seed, double detail) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const PlantShape>> held;
  PlainWriter key;
  key.text(kind);
  key.value(seed);
  key.value(detail);
  key.value(catalogue().version);
  const Bytes bytes = key.take();
  const std::string text(bytes.begin(), bytes.end());
  const std::lock_guard guard(lock);
  std::shared_ptr<const PlantShape> had = held[text].lock();
  if (had != nullptr) return had;
  auto shape = std::make_shared<const PlantShape>(plant_shape(kind, seed, detail));
  held[text] = shape;
  return shape;
}

lit::GeometryPtr plant_part(std::string_view kind, double seed, double detail, int part) {
  const PlantDef* def = nullptr;
  PlantBuilder builder = made(kind, seed, detail, part, def);
  return builder.finish(finish_of(*def));
}

Bytes save_plant(const PlantShape& shape) {
  PlainWriter w;
  w.array(lit::save_geometry(*shape.geometry));
  w.value<std::uint64_t>(shape.parts.size());
  for (const PlantPart& p : shape.parts) {
    w.value<std::int32_t>(p.id);
    w.text(p.kind);
    for (const int v : {p.role, p.firstVertex, p.vertices, p.firstIndex, p.indices}) w.value<std::int32_t>(v);
  }
  return w.take();
}

PlantShape load_plant(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  PlantShape shape;
  shape.geometry = lit::load_geometry(r.array<std::uint8_t>());
  shape.geometry->computeBoundingSphere();
  const auto parts = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < parts; i += 1) {
    PlantPart p;
    p.id = r.value<std::int32_t>();
    p.kind = r.text();
    for (int* v : {&p.role, &p.firstVertex, &p.vertices, &p.firstIndex, &p.indices}) *v = r.value<std::int32_t>();
    shape.parts.push_back(std::move(p));
  }
  return shape;
}

}  // namespace keel::flora
