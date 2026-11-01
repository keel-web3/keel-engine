// The ops behind packages/tree-mechanics: vectors/tools/tree-ops.ts, op for op. The mechanics go through save and load after every
// script entry, into a new object, so an answer that matches shows that too.
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/tree_mechanics.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
double num(const Value& v, const char* name, double fallback) {
  const Value* x = v.find(name);
  return x ? x->as_number() : fallback;
}

struct Tree {
  std::shared_ptr<TreeShape> shape;
  std::vector<double> ex, ey, ez, bx, by, bz, rad, dead;
  std::vector<float> grown, rots;
};

Tree grow(const Value& g) {
  Draw r = drawer(static_cast<std::uint32_t>(g["seed"].as_number()));
  Tree t;
  t.shape = std::make_shared<TreeShape>();
  TreeShape& sh = *t.shape;
  const int trunk = static_cast<int>(g["trunk"].as_number()), limbs = static_cast<int>(g["limbs"].as_number()), twigs = static_cast<int>(g["twigs"].as_number());
  const auto add = [&](int p, int o, double x, double y, double z, double thick, double gone) {
    const int k = static_cast<int>(sh.parent.size());
    const auto u = static_cast<std::size_t>(p);
    const double fx = p >= 0 ? t.ex[u] : 0, fy = p >= 0 ? t.ey[u] : 0, fz = p >= 0 ? t.ez[u] : 0;
    sh.parent.push_back(p);
    sh.order.push_back(o);
    t.bx.push_back(fx);
    t.by.push_back(fy);
    t.bz.push_back(fz);
    t.ex.push_back(fx + x);
    t.ey.push_back(fy + y);
    t.ez.push_back(fz + z);
    t.rad.push_back(thick);
    t.dead.push_back(gone);
    return k;
  };
  int at_trunk = -1;
  for (int i = 0; i < trunk; ++i) {
    const double dx = (r() - 0.5) * 0.3, dz = (r() - 0.5) * 0.3, dy = 1 + r() * 0.3;
    at_trunk = add(at_trunk, 0, dx, dy, dz, 0.3 * (1 - static_cast<double>(i) / (trunk + 2)), 0);
    for (int l = 0; l < limbs && i > 0; ++l) {
      const double ax = (r() - 0.5) * 2.4, az = (r() - 0.5) * 2.4, up = r() * 0.5;
      double gone = 0;
      if (r() < 0.15) gone = r();
      int at = at_trunk;
      for (int j = 0; j < 3; ++j) {
        at = add(at, 1, ax * (1 - j * 0.2), up, az * (1 - j * 0.2), 0.05 * (1 - j * 0.25), gone);
        for (int w = 0; w < twigs; ++w) {
          const double wx = (r() - 0.5) * 0.9, wy = r() * 0.4, wz = (r() - 0.5) * 0.9, thick = 0.009 + r() * 0.006;
          add(at, 2, wx, wy, wz, thick, gone);
        }
      }
    }
  }
  const int n = static_cast<int>(sh.parent.size());
  sh.count = n;
  for (int k = 0; k < n; ++k) t.grown.push_back(static_cast<float>(0.6 + r() * 0.8));
  for (int k = 0; k < n; ++k) {
    double v = 0;
    if (r() < 0.1) v = r() * 0.6;
    t.rots.push_back(static_cast<float>(v));
  }
  const Value* leaves = g.find("leaves");
  if (leaves && leaves->as_bool()) {
    TreeLeaves l;
    l.count = n * 2;
    for (int i = 0; i < l.count; ++i) l.node.push_back(static_cast<int>(std::floor(r() * (n + 2))) - 1);
    for (int i = 0; i < l.count; ++i) l.size.push_back(static_cast<double>(static_cast<float>(0.5 + r())));
    sh.leaves = std::move(l);
  }
  return t;
}

std::shared_ptr<const TreePose> frame_of(const Tree& t, int age) {
  auto f = std::make_shared<TreePose>();
  const double y = 1 + age * 0.05;
  const auto scale = [&](const std::vector<double>& a, double by) {
    std::vector<float> out;
    for (const double v : a) out.push_back(static_cast<float>(v * by));
    return out;
  };
  const int n = t.shape->count;
  f->grow = t.grown;
  f->radius = scale(t.rad, y);
  f->dead = scale(t.dead, 1);
  f->fall.assign(static_cast<std::size_t>(n), 0.f);
  if (age > 0) {
    for (int k = 3; k < n; k += 11) f->fall[static_cast<std::size_t>(k)] = 0.4f;
  }
  f->rot = t.rots;
  f->x = scale(t.ex, y);
  f->y = scale(t.ey, y);
  f->z = scale(t.ez, y);
  f->base_x = scale(t.bx, y);
  f->base_y = scale(t.by, y);
  f->base_z = scale(t.bz, y);
  return f;
}

MechanicsOptions options_of(const Value* o) {
  MechanicsOptions m;
  if (!o) return m;
  m.gale = num(*o, "gale", m.gale);
  m.drag = num(*o, "drag", m.drag);
  m.leaf_area = num(*o, "leafArea", m.leaf_area);
  m.leaf_mass = num(*o, "leafMass", m.leaf_mass);
  m.leaf_per_tip = num(*o, "leafPerTip", m.leaf_per_tip);
  if (const Value* b = o->find("band")) m.band = {(*b)[0].as_number(), (*b)[1].as_number()};
  m.damping = num(*o, "damping", m.damping);
  m.max_bend = num(*o, "maxBend", m.max_bend);
  m.pliancy = num(*o, "pliancy", m.pliancy);
  m.sail = num(*o, "sail", m.sail);
  m.wood_sail = num(*o, "woodSail", m.wood_sail);
  m.limp = num(*o, "limp", m.limp);
  m.creep = num(*o, "creep", m.creep);
  m.snow_depth = num(*o, "snowDepth", m.snow_depth);
  m.snow_density = num(*o, "snowDensity", m.snow_density);
  m.ground = num(*o, "ground", m.ground);
  m.ground_radius = num(*o, "groundRadius", m.ground_radius);
  m.seed = static_cast<std::uint32_t>(num(*o, "seed", m.seed));
  if (const Value* w = o->find("wood")) {
    m.wood.strength = num(*w, "strength", m.wood.strength);
    m.wood.dead_strength = num(*w, "deadStrength", m.wood.dead_strength);
  }
  if (const Value* b = o->find("breaks")) {
    if (b->is_object()) {
      BreakOptions x;
      x.cooldown = num(*b, "cooldown", x.cooldown);
      x.most = static_cast<int>(num(*b, "most", x.most));
      x.lie_for = num(*b, "lieFor", x.lie_for);
      x.rot_for = num(*b, "rotFor", x.rot_for);
      if (const Value* l = b->find("live")) x.live = l->as_bool();
      m.breaks = x;
    } else {
      m.breaks.reset();
    }
  }
  return m;
}

std::string break_text(const TreeBreak& b) {
  return std::to_string(b.node) + "|" + d(b.at) + "|" + std::string(name_of(b.cause)) + "|" + d(b.radius) + "|" + d(b.p[0]) + "," + d(b.p[1]) + "," + d(b.p[2]) + "|" + std::to_string(b.pieces);
}
void push3(std::vector<double>& out, const std::array<double, 3>& v) { out.insert(out.end(), v.begin(), v.end()); }

Tokens scene_op(const Tokens& in) {
  const Value scene = json::parse(s_of(in.at(0)));
  const Tree t = grow(scene["tree"]);
  const MechanicsOptions options = options_of(scene.find("options"));
  TreeMechanics m(t.shape, options);
  const int n = t.shape->count;
  std::vector<double> seen, q;
  std::string struck;
  std::map<int, std::shared_ptr<const TreePose>> frames;
  const auto frame = [&](int age) {
    auto& f = frames[age];
    if (!f) f = frame_of(t, age);
    return f;
  };
  const auto ask = [&]() {
    for (int k = -1; k <= n; k += 7) {
      for (const double v : {m.carry(k), static_cast<double>(m.limb_of(k)), m.frequency(k), m.strain(k)}) q.push_back(v);
    }
    for (const WoodCapsule& c : m.capsules(0.012)) {
      for (const int v : {c.node, c.parent, c.order}) q.push_back(v);
      push3(q, c.a);
      push3(q, c.b);
      q.push_back(c.r);
      q.push_back(c.carry);
    }
    for (const WoodCapsule& c : m.capsules()) q.push_back(c.node);
    for (const WoodPoint& p : m.wood_path(n - 1)) {
      push3(q, p.p);
      q.push_back(p.r);
    }
    q.push_back(static_cast<double>(m.wood_path(-1).size()));
    q.push_back(static_cast<double>(m.wood_path(n).size()));
  };
  double elapsed = 0;
  int age = 0;
  ask();
  for (const Value& e : scene["script"].as_array()) {
    if (const Value* v = e.find("frame")) age = static_cast<int>(v->as_number());
    if (const Value* v = e.find("at")) elapsed = v->as_number();
    const double dt = num(e, "dt", 1.0 / 60);
    TreeForces forces;
    forces.dt = dt;
    forces.wind = num(e, "wind", 0);
    forces.dir = num(e, "dir", 0);
    forces.snow = num(e, "snow", 0);
    forces.foliage = num(e, "foliage", 1);
    if (const Value* l = e.find("loads")) {
      for (const Value& x : l->as_array()) forces.loads.push_back({static_cast<int>(x["node"].as_number()), x["mass"].as_number()});
    }
    if (e.find("heal")) {
      m.heal();
    } else if (const Value* st = e.find("storm")) {
      forces.elapsed = elapsed;
      StormStrike how;
      how.gust = num(*st, "gust", how.gust);
      how.seed = static_cast<std::int32_t>(num(*st, "seed", 0));
      for (const TreeBreak& b : m.storm(frame(age), forces, how)) struck += (struck.empty() ? "" : ";") + break_text(b);
    } else {
      const int steps = static_cast<int>(num(e, "steps", 1));
      for (int i = 0; i < steps; ++i) {
        forces.elapsed = elapsed;
        const MovedPose& o = m.update(frame(age), forces);
        for (const std::vector<float>* v : {&o.x, &o.y, &o.z, &o.base_x, &o.base_y, &o.base_z, &o.fall, &o.rot}) seen.insert(seen.end(), v->begin(), v->end());
        elapsed += dt;
      }
    }
    ask();
    TreeMechanics again(t.shape, options);
    again.load(frame(age), m.save());
    m = std::move(again);
  }
  std::string all;
  for (const TreeBreak& b : m.breaks()) all += (all.empty() ? "" : ";") + break_text(b);
  // Every limb's path starts at a root and names each limb it rides.
  for (const LimbPart& p : m.limb_parts()) {
    if (p.parent_base >= 0 && p.path.find("limb[" + std::to_string(p.parent_base) + "].limb[" + std::to_string(p.base) + "]") == std::string::npos) throw std::runtime_error("a limb's path skips its parent");
  }
  return {s(std::to_string(n)), sha(seen), sha(q), s(struck), s(all)};
}

}  // namespace

void add_tree_ops(Table& t) {
  t["tree.gust"] = [](const Tokens& in) { return Tokens{d(gust_at(d(in.at(0)), d(in.at(1))))}; };
  t["tree.scene"] = scene_op;
}

}  // namespace keel::vectors
