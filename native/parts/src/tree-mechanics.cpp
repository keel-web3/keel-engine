// keel/tree-mechanics: one tree's wood in the part, a step at a time. The state lives here, so every method of the object crosses.
#include "keel/tree_mechanics.hpp"
#include "kp.hpp"

namespace {
using keel::TreeBreak;

struct Held {
  keel::TreeMechanics m;
  int n;
  std::shared_ptr<keel::TreePose> pose;
  keel::TreeForces forces;
  const void* in[11];
  const void* moved[8];
  Held(std::shared_ptr<const keel::TreeShape> shape, keel::MechanicsOptions o) : m(std::move(shape), std::move(o)), n(0) {}
};
Held* last = nullptr;

void put_breaks(const std::vector<TreeBreak>& list) {
  std::vector<double> o;
  o.reserve(list.size() * 8);
  for (const TreeBreak& b : list) o.insert(o.end(), {static_cast<double>(b.node), b.at, static_cast<double>(b.cause), b.radius, b.p[0], b.p[1], b.p[2], static_cast<double>(b.pieces)});
  kp::out(o);
}
void set_forces(Held& h, double elapsed, double dt, double wind, double dir, double snow, double foliage, int loads, const double* load) {
  keel::TreeForces& f = h.forces;
  f.elapsed = elapsed; f.dt = dt; f.wind = wind; f.dir = dir; f.snow = snow; f.foliage = foliage;
  f.loads.resize(static_cast<std::size_t>(loads));
  for (int i = 0; i < loads; i += 1) f.loads[static_cast<std::size_t>(i)] = {static_cast<int>(load[i * 2]), load[i * 2 + 1]};
}
const void** table(Held& h, const keel::MovedPose& o) {
  const void* t[8] = {o.x.data(), o.y.data(), o.z.data(), o.base_x.data(), o.base_y.data(), o.base_z.data(), o.fall.data(), o.rot.data()};
  std::copy(t, t + 8, h.moved);
  return h.moved;
}
}  // namespace

/** o: density, stiffness, strength, deadStrength, gale, drag, leafArea, leafMass, leafPerTip, band low, band high, damping, maxBend, pliancy, sail, woodSail, limp, creep, snowDepth, snowDensity, ground, groundRadius, breaks on, protect, cooldown, most, lieFor, rotFor, live, seed. */
KP_EXPORT int kp_tm_new(int count, const int* parent, const int* order, int leaves, const int* leaf_node, const double* leaf_size, const double* o) {
  KP_GUARD(
      auto shape = std::make_shared<keel::TreeShape>();
      shape->count = count;
      shape->parent.assign(parent, parent + count);
      shape->order.assign(order, order + count);
      if (leaves >= 0) {
        keel::TreeLeaves l;
        l.count = leaves;
        l.node.assign(leaf_node, leaf_node + leaves);
        if (leaf_size) l.size.assign(leaf_size, leaf_size + leaves);
        shape->leaves = std::move(l);
      }
      keel::MechanicsOptions m;
      m.wood = {o[0], o[1], o[2], o[3]};
      m.gale = o[4]; m.drag = o[5]; m.leaf_area = o[6]; m.leaf_mass = o[7]; m.leaf_per_tip = o[8];
      m.band = {o[9], o[10]};
      m.damping = o[11]; m.max_bend = o[12]; m.pliancy = o[13]; m.sail = o[14]; m.wood_sail = o[15]; m.limp = o[16]; m.creep = o[17];
      m.snow_depth = o[18]; m.snow_density = o[19]; m.ground = o[20]; m.ground_radius = o[21];
      if (o[22] != 0) m.breaks = keel::BreakOptions{o[23], o[24], static_cast<int>(o[25]), o[26], o[27], o[28] != 0};
      else m.breaks.reset();
      m.seed = static_cast<std::uint32_t>(o[29]);
      last = new Held(shape, std::move(m));
      last->n = count;)
}
KP_EXPORT Held* kp_tm_last() { return last; }
KP_EXPORT void kp_tm_free(Held* h) { delete h; }

/** A new frame: the glue writes its eleven arrays in place, here, at these addresses. */
KP_EXPORT const void* const* kp_tm_frame(Held* h) {
  auto p = std::make_shared<keel::TreePose>();
  std::vector<float>* all[11] = {&p->grow, &p->radius, &p->dead, &p->fall, &p->rot, &p->x, &p->y, &p->z, &p->base_x, &p->base_y, &p->base_z};
  for (int i = 0; i < 11; i += 1) { all[i]->assign(static_cast<std::size_t>(h->n), 0.f); h->in[i] = all[i]->data(); }
  h->pose = std::move(p);
  return h->in;
}
KP_EXPORT int kp_tm_update(Held* h, double elapsed, double dt, double wind, double dir, double snow, double foliage, int loads, const double* load) {
  KP_GUARD(set_forces(*h, elapsed, dt, wind, dir, snow, foliage, loads, load); table(*h, h->m.update(h->pose, h->forces));)
}
KP_EXPORT const void* const* kp_tm_moved(Held* h) { return h->moved; }
/** The same step n times with nothing crossing. The clock moves, so no step is the same as the last. */
KP_EXPORT double kp_tm_repeat(Held* h, int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    h->forces.elapsed += h->forces.dt;
    sum += h->m.update(h->pose, h->forces).x.back();
  }
  return sum;
}
KP_EXPORT int kp_tm_storm(Held* h, double elapsed, double dt, double wind, double dir, double snow, double foliage, int loads, const double* load, double gust, int seed) {
  KP_GUARD(set_forces(*h, elapsed, dt, wind, dir, snow, foliage, loads, load); keel::StormStrike how; how.gust = gust; how.seed = seed; put_breaks(h->m.storm(h->pose, h->forces, how)); )
}
KP_EXPORT int kp_tm_break_count(Held* h) { return static_cast<int>(h->m.breaks().size()); }
KP_EXPORT void kp_tm_breaks(Held* h) { put_breaks(h->m.breaks()); }
KP_EXPORT void kp_tm_heal(Held* h) { h->m.heal(); }
KP_EXPORT double kp_tm_carry(Held* h, int node) { return h->m.carry(node); }
KP_EXPORT int kp_tm_limb_of(Held* h, int node) { return h->m.limb_of(node); }
KP_EXPORT double kp_tm_frequency(Held* h, int node) { return h->m.frequency(node); }
KP_EXPORT double kp_tm_strain(Held* h, int node) { return h->m.strain(node); }
KP_EXPORT void kp_tm_capsules(Held* h, double min_radius) {
  std::vector<double> o;
  for (const keel::WoodCapsule& c : h->m.capsules(min_radius)) o.insert(o.end(), {static_cast<double>(c.node), static_cast<double>(c.parent), static_cast<double>(c.order), c.a[0], c.a[1], c.a[2], c.b[0], c.b[1], c.b[2], c.r, c.carry});
  kp::out(o);
}
KP_EXPORT void kp_tm_wood_path(Held* h, int node) {
  std::vector<double> o;
  for (const keel::WoodPoint& p : h->m.wood_path(node)) o.insert(o.end(), {p.p[0], p.p[1], p.p[2], p.r});
  kp::out(o);
}
KP_EXPORT double kp_gust_at(double elapsed, double along) { return keel::gust_at(elapsed, along); }
namespace { double gust_e = 0, gust_a = 0; }
KP_EXPORT void kp_gust_prepare(double elapsed, double along) { gust_e = elapsed; gust_a = along; }
KP_EXPORT double kp_gust_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::gust_at(gust_e + i * 1e-9, gust_a);
  return sum;
}
