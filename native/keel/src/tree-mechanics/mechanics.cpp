// packages/tree-mechanics/src/mechanics.ts, in its order. Float32Array fields stay float so what's read back has been rounded just
// as the TS's has; everything between is double. Each `**` is Math.pow.
#include <algorithm>
#include <cmath>
#include <limits>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"
#include "keel/plain.hpp"
#include "keel/tree_mechanics.hpp"

namespace keel {
namespace {

constexpr double kAir = 1.225, kGravity = 9.81, kTau = kPi * 2, kInf = std::numeric_limits<double>::infinity();
using D = std::vector<double>;
using F = std::vector<float>;
using I = std::vector<int>;
using B = std::vector<std::uint8_t>;

std::size_t idx(int i) { return static_cast<std::size_t>(i); }
template <class T>
double at(const std::vector<T>& a, int i) {
  return i >= 0 && idx(i) < a.size() ? static_cast<double>(a[idx(i)]) : 0;
}
int ati(const I& a, int i) { return i >= 0 && idx(i) < a.size() ? a[idx(i)] : 0; }
double clamp(double value, double lo, double hi) { return js::min(hi, js::max(lo, value)); }
std::int32_t imul(std::uint32_t a, std::uint32_t b) { return static_cast<std::int32_t>(a * b); }

double hash(std::uint32_t seed, int index) {
  auto h = static_cast<std::uint32_t>(imul(seed ^ 0x9e3779b9u, 0x85ebca6bu)) ^ static_cast<std::uint32_t>(imul(static_cast<std::uint32_t>(index + 1), 0xc2b2ae35u));
  h = static_cast<std::uint32_t>(imul(h ^ (h >> 15), 0x2c1b3c6du));
  h = static_cast<std::uint32_t>(imul(h ^ (h >> 12), 0x297a2d39u));
  return static_cast<double>(h ^ (h >> 15)) / 4294967296.0;
}

void rotation(float* m, double tx, double ty, double tz) {
  const double angle = dhypot(tx, ty, tz);
  if (angle < 1e-9) {
    const float id[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::copy(id, id + 9, m);
    return;
  }
  const double x = tx / angle, y = ty / angle, z = tz / angle;
  const double c = jsmath::cos(angle), s = jsmath::sin(angle), t = 1 - c;
  m[0] = static_cast<float>(t * x * x + c);
  m[1] = static_cast<float>(t * x * y - s * z);
  m[2] = static_cast<float>(t * x * z + s * y);
  m[3] = static_cast<float>(t * x * y + s * z);
  m[4] = static_cast<float>(t * y * y + c);
  m[5] = static_cast<float>(t * y * z - s * x);
  m[6] = static_cast<float>(t * x * z - s * y);
  m[7] = static_cast<float>(t * y * z + s * x);
  m[8] = static_cast<float>(t * z * z + c);
}

void multiply(float* out, const float* a, const float* b) {
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) {
      out[r * 3 + c] = static_cast<float>(static_cast<double>(a[r * 3]) * static_cast<double>(b[c]) + static_cast<double>(a[r * 3 + 1]) * static_cast<double>(b[3 + c]) + static_cast<double>(a[r * 3 + 2]) * static_cast<double>(b[6 + c]));
    }
  }
}

struct Piece {
  int root = 0;
  I nodes;
  F rest;
  std::array<double, 3> pivot{}, axis{};
  std::array<double, 2> drift{};
  double at = 0, landed = -1, touched = -1, flat = 0, lift = 0;
};

struct Limbs {
  int count = 0;
  I limb;
  F share, upto;
  I base, parent_limb;
  F attach;
  D stiffness, firm, inertia, damping;
  F frequency, phase;
};

}  // namespace

std::string_view name_of(BreakCause cause) {
  constexpr std::string_view names[] = {"wind", "snow", "load"};
  return names[static_cast<int>(cause)];
}

double gust_at(double elapsed, double along) {
  const double front = elapsed * 0.5 - along * 0.22;
  return jsmath::pow(js::max(0.0, jsmath::sin(front) * jsmath::sin(front * 0.43 + 1.7)), 2);
}

struct TreeMechanics::State {
  std::shared_ptr<const TreeShape> shape;
  MechanicsOptions opt;
  int n = 0;
  double slowest = 0, quickest = 0, pliancy = 0, protect = 0, cooldown = 0, lie_for = 0, rot_for = 0;
  int most = 0;
  bool has_breaks = false, live_breaks = false;
  F leaf_weight, knot;
  D bx, by, bz, ex, ey, ez, length, radius;
  B alive, cut;
  D mass, leaf_at, strength;
  F carry_at;
  std::optional<Limbs> limbs;
  double height = 1, trunk_radius = 0.1, built_foliage = -1;
  D set_x, set_z, phi_x, phi_z, vel_x, vel_z, acc_x, acc_z, static_x, static_z;
  D fx, fy, fz, mx, mz, gx, gz, gfy;
  F strain_at, profile_at;
  D buffet_along, buffet_across, gen_x, gen_z;
  F rot;
  std::array<float, 9> scratch{};
  std::vector<Piece> pieces;
  std::vector<TreeBreak> breaks;
  double last_break = -kInf;
  std::shared_ptr<const TreePose> last_frame;
  std::optional<MovedPose> out;
  bool steady = false;

  int parent_of(int k) const { return ati(shape->parent, k); }
  int order_of(int k) const { return ati(shape->order, k); }

  State(std::shared_ptr<const TreeShape> sh, MechanicsOptions o) : shape(std::move(sh)), opt(std::move(o)), n(shape->count) {
    slowest = opt.band[0];
    quickest = opt.band[1];
    pliancy = js::max(opt.pliancy, 1e-3);
    has_breaks = opt.breaks.has_value();
    const BreakOptions bo = opt.breaks.value_or(BreakOptions{});
    protect = bo.protect;
    cooldown = bo.cooldown;
    most = bo.most;
    lie_for = bo.lie_for;
    rot_for = js::max(bo.rot_for, 1e-6);
    live_breaks = bo.live;
    const auto N = idx(n);
    leaf_weight.assign(N, 0.f);
    if (shape->leaves) {
      const TreeLeaves& l = *shape->leaves;
      for (int i = 0; i < l.count; ++i) {
        const int node = ati(l.node, i);
        const double size = l.size.empty() ? 1 : at(l.size, i);
        if (node >= 0 && node < n) leaf_weight[idx(node)] = static_cast<float>(static_cast<double>(leaf_weight[idx(node)]) + size * size);
      }
    }
    knot.resize(N);
    for (int k = 0; k < n; ++k) knot[idx(k)] = static_cast<float>(0.75 + 0.5 * hash(opt.seed, k));
    for (D* v : {&bx, &by, &bz, &ex, &ey, &ez, &length, &radius, &mass, &leaf_at, &strength, &fx, &fy, &fz, &mx, &mz, &gx, &gz, &gfy}) v->assign(N, 0);
    alive.assign(N, 0);
    cut.assign(N, 0);
    carry_at.assign(N, 0.f);
    strain_at.assign(N, 0.f);
    profile_at.assign(N, 0.f);
    rot.assign(N * 9, 0.f);
  }

  void rebuild(const TreePose& f, double foliage) {
    height = 1;
    trunk_radius = js::max(at(f.radius, 0), 1e-3);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      bx[u] = at(f.base_x, k);
      by[u] = at(f.base_y, k);
      bz[u] = at(f.base_z, k);
      ex[u] = at(f.x, k);
      ey[u] = at(f.y, k);
      ez[u] = at(f.z, k);
      length[u] = dhypot(ex[u] - bx[u], ey[u] - by[u], ez[u] - bz[u]);
      radius[u] = js::max(at(f.radius, k), 0.004);
      const int parent = parent_of(k);
      if (parent >= 0 && cut[idx(parent)]) cut[u] = 1;
      alive[u] = at(f.grow, k) > 0.02 && at(f.rot, k) < 1 && at(f.fall, k) <= 0 && !cut[u] ? 1 : 0;
      if (alive[u]) height = js::max(height, ey[u]);
    }
    if (!shape->leaves) {
      std::fill(leaf_weight.begin(), leaf_weight.end(), 0.f);
      B has_child(idx(n), 0);
      for (int k = 1; k < n; ++k) {
        if (alive[idx(k)] && parent_of(k) >= 0) has_child[idx(parent_of(k))] = 1;
      }
      for (int k = 0; k < n; ++k) {
        if (alive[idx(k)] && !has_child[idx(k)]) leaf_weight[idx(k)] = static_cast<float>(opt.leaf_per_tip);
      }
    }
    const WoodSpec& wood = opt.wood;
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      const double r = radius[u];
      leaf_at[u] = alive[u] && at(f.dead, k) < 0.5 ? static_cast<double>(leaf_weight[u]) : 0;
      mass[u] = alive[u] ? wood.density * kPi * r * r * length[u] * js::min(1.0, at(f.grow, k) + 0.1) + opt.leaf_mass * leaf_at[u] * foliage : 0;
      strength[u] = wood.strength * (1 - (1 - wood.dead_strength) * clamp(at(f.dead, k), 0, 1)) * (1 - 0.8 * clamp(at(f.rot, k), 0, 1)) * static_cast<double>(knot[u]) * (kPi * r * r * r) / 4;
    }
    built_foliage = foliage;
    Limbs next = build_limbs(f, foliage);
    const auto keep = [&](const D& old) {
      D fresh(idx(next.count), 0);
      if (limbs) {
        for (int l = 0; l < next.count; ++l) {
          const int before = ati(limbs->limb, ati(next.base, l));
          if (before >= 0 && ati(limbs->base, before) == ati(next.base, l)) fresh[idx(l)] = at(old, before);
        }
      }
      return fresh;
    };
    phi_x = keep(phi_x);
    phi_z = keep(phi_z);
    vel_x = keep(vel_x);
    vel_z = keep(vel_z);
    set_x = keep(set_x);
    set_z = keep(set_z);
    for (D* v : {&acc_x, &acc_z, &static_x, &static_z, &buffet_along, &buffet_across, &gen_x, &gen_z}) v->assign(idx(next.count), 0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      profile_at[u] = static_cast<float>(clamp(jsmath::pow(js::max((by[u] + ey[u]) * 0.5, 0.3) / height, 0.25), 0.45, 1.15));
    }
    limbs = std::move(next);
    build_carry();
  }

  Limbs build_limbs(const TreePose& f, double foliage) {
    const WoodSpec& wood = opt.wood;
    const auto N = idx(n);
    I limb(N, -1);
    B continued(N, 0);
    I bases;
    for (int k = 0; k < n; ++k) {
      const int parent = parent_of(k);
      if (parent >= 0 && order_of(k) == order_of(parent) && !continued[idx(parent)] && ati(limb, parent) >= 0) {
        continued[idx(parent)] = 1;
        limb[idx(k)] = limb[idx(parent)];
      } else {
        limb[idx(k)] = static_cast<int>(bases.size());
        bases.push_back(k);
      }
    }
    const int count = static_cast<int>(bases.size());
    const auto C = idx(count);
    D area(N, 0), ax(N, 0), ay(N, 0), az(N, 0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) continue;
      const double own = 2 * radius[u] * length[u] + opt.leaf_area * leaf_at[u] * js::max(foliage, 0.3);
      area[u] = own;
      ax[u] = own * (bx[u] + ex[u]) * 0.5;
      ay[u] = own * (by[u] + ey[u]) * 0.5;
      az[u] = own * (bz[u] + ez[u]) * 0.5;
    }
    for (int k = n - 1; k > 0; --k) {
      const int parent = parent_of(k);
      if (parent < 0) continue;
      const auto u = idx(k), p = idx(parent);
      area[p] = area[p] + area[u];
      ax[p] = ax[p] + ax[u];
      ay[p] = ay[p] + ay[u];
      az[p] = az[p] + az[u];
    }
    D compliance(N, 0), total(C, 0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u] || area[u] <= 0) continue;
      const double reach = dhypot(ax[u] / area[u] - bx[u], ay[u] / area[u] - by[u], az[u] / area[u] - bz[u]);
      const double r = radius[u];
      compliance[u] = (area[u] * reach * js::max(length[u], 1e-3)) / (wood.stiffness * kPi * jsmath::pow(r, 4) / 4);
      total[idx(limb[u])] = total[idx(limb[u])] + compliance[u];
    }
    F share(N, 0.f), upto(N, 0.f);
    D k_phys(C, 0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      const auto l = idx(limb[u]);
      const double s = total[l] > 0 ? compliance[u] / total[l] : 0;
      share[u] = static_cast<float>(s);
      const int parent = parent_of(k);
      upto[u] = static_cast<float>((parent >= 0 && limb[idx(parent)] == limb[u] ? static_cast<double>(upto[idx(parent)]) : 0) + s);
      const double r = radius[u];
      if (s > 0) k_phys[l] = k_phys[l] + ((wood.stiffness * kPi * jsmath::pow(r, 4)) / 4 / js::max(length[u], 1e-3)) * s * s;
    }
    D inertia(C, 0);
    for (int p = 0; p < n; ++p) {
      const auto u = idx(p);
      if (!alive[u] || mass[u] <= 0) continue;
      const double px = (bx[u] + ex[u]) * 0.5, py = (by[u] + ey[u]) * 0.5, pz = (bz[u] + ez[u]) * 0.5;
      double vx = 0, vy = 0, vz = 0;
      int current = limb[u];
      for (int q = p; q >= 0; q = parent_of(q)) {
        const auto w = idx(q);
        if (limb[w] != current) {
          inertia[idx(current)] = inertia[idx(current)] + mass[u] * (vy * vy + 0.5 * (vx * vx + vz * vz));
          vx = 0;
          vy = 0;
          vz = 0;
          current = limb[w];
        }
        const double s = static_cast<double>(share[w]);
        vx += s * (px - bx[w]);
        vy += s * (py - by[w]);
        vz += s * (pz - bz[w]);
      }
      inertia[idx(current)] = inertia[idx(current)] + mass[u] * (vy * vy + 0.5 * (vx * vx + vz * vz));
    }
    Limbs L;
    L.count = count;
    L.base = bases;
    L.parent_limb.assign(C, -1);
    L.attach.assign(C, 0.f);
    L.stiffness.assign(C, 0);
    L.damping.assign(C, 0);
    L.frequency.assign(C, 0.f);
    L.firm.assign(C, 0);
    D leafy(C, 0), woody(C, 0), sound(C, 0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) continue;
      const auto l = idx(limb[u]);
      sound[l] = sound[l] + static_cast<double>(share[u]) * (1 - (1 - opt.limp) * clamp(at(f.dead, k), 0, 1)) * (1 - 0.6 * clamp(at(f.rot, k), 0, 1));
      leafy[l] = leafy[l] + opt.leaf_mass * leaf_at[u] * foliage;
      woody[l] = woody[l] + mass[u];
    }
    for (int l = 0; l < count; ++l) {
      const auto u = idx(l);
      const int b = bases[u], parent = parent_of(b);
      if (parent >= 0) {
        L.parent_limb[u] = limb[idx(parent)];
        L.attach[u] = upto[idx(parent)];
      }
      const double j = js::max(inertia[u], 1e-6);
      const double physical = std::sqrt(k_phys[u] / j) / kTau;
      const double freq = clamp(std::sqrt(js::max(physical, 1e-6)) * 0.55, slowest, quickest);
      L.frequency[u] = static_cast<float>(freq);
      L.stiffness[u] = (j * jsmath::pow(kTau * freq, 2) * clamp(sound[u], 0.05, 1)) / pliancy;
      L.firm[u] = clamp(sound[u], 0, 1);
      inertia[u] = j;
      const double zeta = opt.damping + 0.12 * jsmath::pow(leafy[u] / js::max(woody[u], 1e-9), 0.5);
      L.damping[u] = 2 * clamp(zeta, 0.03, 0.6) * std::sqrt(L.stiffness[u] * j);
    }
    L.phase.resize(C);
    for (int l = 0; l < count; ++l) L.phase[idx(l)] = static_cast<float>(hash(opt.seed, bases[idx(l)]) * kTau);
    L.limb = std::move(limb);
    L.share = std::move(share);
    L.upto = std::move(upto);
    L.inertia = std::move(inertia);
    return L;
  }

  void build_carry() {
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) {
        carry_at[u] = 0;
        continue;
      }
      double carry = 1e4;
      for (int q = k; q >= 0; q = parent_of(q)) {
        const double lever = dhypot(ex[u] - bx[idx(q)], ez[u] - bz[idx(q)]);
        if (lever > 1e-3) carry = js::min(carry, (strength[idx(q)] * 0.6) / (kGravity * lever));
      }
      carry_at[u] = static_cast<float>(carry);
    }
  }

  void step(const TreeForces& forces, bool no_dt = false) {
    const Limbs& L = *limbs;
    const double foliage = clamp(forces.foliage, 0, 1), snow = clamp(forces.snow, 0, 1), dir = forces.dir;
    const double dx = jsmath::cos(dir), dz = jsmath::sin(dir), t = forces.elapsed, speed = js::max(0.0, forces.wind) * opt.gale;
    for (D* v : {&fx, &fy, &fz, &mx, &mz, &gx, &gz, &gfy}) std::fill(v->begin(), v->end(), 0.0);
    if (steady) {
      std::fill(buffet_along.begin(), buffet_along.end(), 0.0);
      std::fill(buffet_across.begin(), buffet_across.end(), 0.0);
    } else if (speed > 0) {
      for (int l = 0; l < L.count; ++l) {
        const double phase = static_cast<double>(L.phase[idx(l)]);
        buffet_along[idx(l)] = 0.16 * jsmath::sin(t * 1.7 + phase) + 0.1 * jsmath::sin(t * 3.1 + phase * 1.9) + 0.07 * jsmath::sin(t * 5.3 + phase * 2.7);
        buffet_across[idx(l)] = 0.3 * (jsmath::sin(t * 1.3 + phase * 3.1) * 0.6 + jsmath::sin(t * 2.9 + phase * 0.7) * 0.4);
      }
    }
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) continue;
      const auto l = idx(L.limb[u]);
      const double mid_x = (bx[u] + ex[u]) * 0.5, mid_y = (by[u] + ey[u]) * 0.5, mid_z = (bz[u] + ez[u]) * 0.5;
      double wfx = 0, wfz = 0, lfx = 0, lfz = 0;
      if (speed > 0) {
        const double along = mid_x * dx + mid_z * dz, profile = static_cast<double>(profile_at[u]);
        const double along_ = speed * profile * (steady ? 1 : 0.55 + 0.9 * gust_at(t, along) + buffet_along[l]);
        const double across = speed * profile * buffet_across[l];
        const double vx = along_ * dx - across * dz, vz = along_ * dz + across * dx, v = dhypot(vx, vz);
        const double pressure = 0.5 * kAir * opt.drag * v, wood_area = 2 * radius[u] * length[u];
        const double leaves = opt.leaf_area * leaf_at[u] * foliage / (1 + v / 12);
        const double on_wood = steady ? 1 : opt.wood_sail, on_leaves = steady ? 1 : opt.sail;
        wfx = pressure * wood_area * vx * on_wood;
        wfz = pressure * wood_area * vz * on_wood;
        lfx = pressure * leaves * vx * on_leaves;
        lfz = pressure * leaves * vz * on_leaves;
      }
      double wood_w = 0, leaf_w = 0;
      if (snow > 0) {
        const double horizontal = dhypot(ex[u] - bx[u], ez[u] - bz[u]) / js::max(length[u], 1e-6);
        wood_w = opt.snow_density * opt.snow_depth * snow * 2 * radius[u] * length[u] * (horizontal + 0.1) * kGravity;
        leaf_w = opt.snow_density * opt.snow_depth * snow * opt.leaf_area * leaf_at[u] * foliage * 0.6 * kGravity;
      }
      fx[u] = wfx + lfx;
      fz[u] = wfz + lfz;
      fy[u] = -(wood_w + leaf_w);
      mx[u] = mid_y * wfz - mid_z * -wood_w + ey[u] * lfz - ez[u] * -leaf_w;
      mz[u] = mid_x * -wood_w - mid_y * wfx + ex[u] * -leaf_w - ey[u] * lfx;
      gfy[u] = -(wood_w + leaf_w);
      gx[u] = mid_z * wood_w + ez[u] * leaf_w;
      gz[u] = -mid_x * wood_w - ex[u] * leaf_w;
    }
    for (const TreeLoad& load : forces.loads) {
      const int k = load.node;
      if (!(k >= 0 && k < n) || !alive[idx(k)] || !(load.mass != 0)) continue;
      const auto u = idx(k);
      const double w = load.mass * kGravity;
      fy[u] = fy[u] - w;
      gfy[u] = gfy[u] - w;
      mx[u] = mx[u] + ez[u] * w;
      mz[u] = mz[u] - ex[u] * w;
      gx[u] = gx[u] + ez[u] * w;
      gz[u] = gz[u] - ex[u] * w;
    }
    for (int k = n - 1; k > 0; --k) {
      const int parent = parent_of(k);
      if (parent < 0 || !alive[idx(k)]) continue;
      const auto u = idx(k), p = idx(parent);
      fx[p] = fx[p] + fx[u];
      fy[p] = fy[p] + fy[u];
      fz[p] = fz[p] + fz[u];
      mx[p] = mx[p] + mx[u];
      mz[p] = mz[p] + mz[u];
      gx[p] = gx[p] + gx[u];
      gz[p] = gz[p] + gz[u];
      gfy[p] = gfy[p] + gfy[u];
    }
    D& qx = gen_x;
    D& qz = gen_z;
    std::fill(qx.begin(), qx.end(), 0.0);
    std::fill(qz.begin(), qz.end(), 0.0);
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) continue;
      const double tx = mx[u] - (by[u] * fz[u] - bz[u] * fy[u]), tz = mz[u] - (bx[u] * fy[u] - by[u] * fx[u]);
      const double s = static_cast<double>(L.share[u]);
      const auto l = idx(L.limb[u]);
      qx[l] = qx[l] + s * tx;
      qz[l] = qz[l] + s * tz;
    }
    const double dt = no_dt ? 0 : clamp(forces.dt, 0, 0.1);
    const int substeps = static_cast<int>(js::max(1.0, std::ceil(dt / (1.0 / 120))));
    const double h = dt / substeps, max_bend = opt.max_bend, creep = opt.creep;
    for (int li = 0; li < L.count; ++li) {
      const auto l = idx(li);
      const double K = L.stiffness[l], J = L.inertia[l], C = L.damping[l], rest_x = set_x[l], rest_z = set_z[l];
      static_x[l] = qx[l] / K + rest_x;
      static_z[l] = qz[l] / K + rest_z;
      if (h <= 0) continue;
      const int parent = L.parent_limb[l];
      const double lag = parent >= 0 ? J * static_cast<double>(L.attach[l]) : 0;
      const double px = parent >= 0 ? acc_x[idx(parent)] : 0, pz = parent >= 0 ? acc_z[idx(parent)] : 0;
      double x = phi_x[l], z = phi_z[l], vx = vel_x[l], vz = vel_z[l];
      const double ox = vx, oz = vz;
      for (int i = 0; i < substeps; ++i) {
        const double denom = 1 + (h * C) / J + (h * h * K) / J;
        vx = (vx + (h * (qx[l] - lag * px - K * (x - rest_x))) / J) / denom;
        vz = (vz + (h * (qz[l] - lag * pz - K * (z - rest_z))) / J) / denom;
        x += h * vx;
        z += h * vz;
      }
      const double bend = dhypot(x, z);
      if (bend > max_bend) {
        x *= max_bend / bend;
        z *= max_bend / bend;
        vx *= 0.5;
        vz *= 0.5;
      }
      acc_x[l] = (vx - ox) / dt;
      acc_z[l] = (vz - oz) / dt;
      phi_x[l] = x;
      phi_z[l] = z;
      vel_x[l] = vx;
      vel_z[l] = vz;
      const double taken = js::min(1.0, creep * dt), lifted = js::min(1.0, creep * 0.25 * jsmath::pow(L.firm[l], 4) * dt);
      const double bent_x = set_x[l] + (x - rest_x) * taken, bent_z = set_z[l] + (z - rest_z) * taken;
      const double worn = dhypot(bent_x, bent_z), limit = max_bend * 0.35;
      const double held = (1 - lifted) * (worn > limit ? limit / worn : 1);
      set_x[l] = bent_x * held;
      set_z[l] = bent_z * held;
    }
    if (has_breaks && live_breaks && !steady) check_breaks(forces, snow);
  }

  void check_breaks(const TreeForces& forces, double snow) {
    const int worst = weakest(nullptr);
    if (worst < 0 || static_cast<int>(breaks.size()) >= most || forces.elapsed - last_break < cooldown) return;
    snap(worst, forces, cause_of(worst, snow));
  }

  int weakest(const B* spared) {
    const Limbs& L = *limbs;
    int worst = -1;
    double worst_ratio = 1;
    for (int k = 1; k < n; ++k) {
      const auto u = idx(k);
      if (!alive[u]) {
        strain_at[u] = 0;
        continue;
      }
      const double tx = mx[u] - (by[u] * fz[u] - bz[u] * fy[u]), tz = mz[u] - (bx[u] * fy[u] - by[u] * fx[u]);
      const auto l = idx(L.limb[u]);
      const double still = dhypot(static_x[l], static_z[l]);
      const double amplify = still > 1e-9 ? clamp(dhypot(phi_x[l], phi_z[l]) / still, 1, 3) : 1;
      const double ratio = (dhypot(tx, tz) * amplify) / js::max(strength[u], 1e-9);
      strain_at[u] = static_cast<float>(ratio);
      if (ratio > worst_ratio && !(spared && (*spared)[u]) && order_of(k) > 0 && radius[u] < trunk_radius * protect) {
        worst = k;
        worst_ratio = ratio;
      }
    }
    return worst;
  }

  BreakCause cause_of(int worst, double snow) const {
    const auto u = idx(worst);
    const double tx = mx[u] - (by[u] * fz[u] - bz[u] * fy[u]), tz = mz[u] - (bx[u] * fy[u] - by[u] * fx[u]);
    const double gxx = gx[u] - (by[u] * 0 - bz[u] * gfy[u]);
    const double gzz = gz[u] - (bx[u] * gfy[u] - 0);
    const double gravity = dhypot(gxx, gzz);
    return gravity > dhypot(tx - gxx, tz - gzz) ? (snow > 0 ? BreakCause::snow : BreakCause::load) : BreakCause::wind;
  }

  void snap(int node, const TreeForces& forces, BreakCause cause) {
    MovedPose& o = *out;
    I nodes;
    B inside(idx(n), 0);
    inside[idx(node)] = 1;
    for (int k = node; k < n; ++k) {
      if (k > node) {
        const int parent = parent_of(k);
        if (parent < 0 || !inside[idx(parent)]) continue;
      }
      inside[idx(k)] = 1;
      if (at(last_frame->fall, k) > 0) continue;
      nodes.push_back(k);
    }
    F rest(nodes.size() * 6);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      const auto k = idx(nodes[i]);
      rest[i * 6] = o.x[k];
      rest[i * 6 + 1] = o.y[k];
      rest[i * 6 + 2] = o.z[k];
      rest[i * 6 + 3] = o.base_x[k];
      rest[i * 6 + 4] = o.base_y[k];
      rest[i * 6 + 5] = o.base_z[k];
    }
    for (int k = 0; k < n; ++k) {
      if (inside[idx(k)]) cut[idx(k)] = 1;
    }
    const auto u = idx(node);
    const std::array<double, 3> pivot{static_cast<double>(o.base_x[u]), static_cast<double>(o.base_y[u]), static_cast<double>(o.base_z[u])};
    double ox = static_cast<double>(o.x[u]) - pivot[0], oz = static_cast<double>(o.z[u]) - pivot[2];
    if (dhypot(ox, oz) < 1e-6) {
      ox = jsmath::cos(forces.dir);
      oz = jsmath::sin(forces.dir);
    }
    const double len = dhypot(ox, oz), dir = forces.dir, blow = js::max(0.0, forces.wind) * 0.7;
    Piece p;
    p.root = node;
    p.rest = std::move(rest);
    p.pivot = pivot;
    p.axis = {oz / len, 0, -ox / len};
    p.drift = {jsmath::cos(dir) * blow, jsmath::sin(dir) * blow};
    p.at = forces.elapsed;
    p.flat = jsmath::atan2(static_cast<double>(o.y[u]) - pivot[1], len);
    const int pieces_count = static_cast<int>(nodes.size());
    p.nodes = std::move(nodes);
    pieces.push_back(std::move(p));
    breaks.push_back({node, forces.elapsed, cause, radius[u], pivot, pieces_count});
    last_break = forces.elapsed;
    rebuild(*last_frame, built_foliage);
  }

  void pose(const TreePose& frame, double elapsed) {
    MovedPose& o = *out;
    const Limbs& L = *limbs;
    for (int k = 0; k < n; ++k) {
      const auto u = idx(k);
      if (cut[u]) continue;
      const int parent = parent_of(k);
      float* R = rot.data() + u * 9;
      if (at(frame.fall, k) > 0) {
        rotation(R, 0, 0, 0);
        o.x[u] = static_cast<float>(ex[u]);
        o.y[u] = static_cast<float>(ey[u]);
        o.z[u] = static_cast<float>(ez[u]);
        o.base_x[u] = static_cast<float>(bx[u]);
        o.base_y[u] = static_cast<float>(by[u]);
        o.base_z[u] = static_cast<float>(bz[u]);
        continue;
      }
      const auto l = idx(L.limb[u]);
      const double s = static_cast<double>(L.share[u]);
      if (s > 0) rotation(scratch.data(), s * phi_x[l], 0, s * phi_z[l]);
      else rotation(scratch.data(), 0, 0, 0);
      double base_x = bx[u], base_y = by[u], base_z = bz[u];
      if (parent >= 0) {
        const auto p = idx(parent);
        const float* P = rot.data() + p * 9;
        multiply(R, scratch.data(), P);
        const double ox = bx[u] - ex[p], oy = by[u] - ey[p], oz = bz[u] - ez[p];
        const auto e = [&](int i) { return static_cast<double>(P[i]); };
        base_x = static_cast<double>(o.x[p]) + e(0) * ox + e(1) * oy + e(2) * oz;
        base_y = static_cast<double>(o.y[p]) + e(3) * ox + e(4) * oy + e(5) * oz;
        base_z = static_cast<double>(o.z[p]) + e(6) * ox + e(7) * oy + e(8) * oz;
      } else {
        std::copy(scratch.begin(), scratch.end(), R);
      }
      const double vx = ex[u] - bx[u], vy = ey[u] - by[u], vz = ez[u] - bz[u];
      const auto e = [&](int i) { return static_cast<double>(R[i]); };
      o.base_x[u] = static_cast<float>(base_x);
      o.base_y[u] = static_cast<float>(base_y);
      o.base_z[u] = static_cast<float>(base_z);
      o.x[u] = static_cast<float>(base_x + e(0) * vx + e(1) * vy + e(2) * vz);
      o.y[u] = static_cast<float>(base_y + e(3) * vx + e(4) * vy + e(5) * vz);
      o.z[u] = static_cast<float>(base_z + e(6) * vx + e(7) * vy + e(8) * vz);
    }
    for (Piece& piece : pieces) pose_piece(piece, elapsed);
  }

  void pose_piece(Piece& piece, double elapsed) {
    MovedPose& o = *out;
    const double since = elapsed - piece.at;
    const double t = piece.landed >= 0 ? piece.landed : clamp(since, 0, 4);
    const double turn = js::min(std::fabs(piece.flat), 2.2 * t * t);
    const double angle = piece.flat < 0 ? -turn : turn;
    const double falling = js::max(0.0, t - 0.15);
    const double drop = 0.5 * kGravity * 0.85 * falling * falling;
    double drift_x = piece.drift[0] * t, drift_z = piece.drift[1] * t;
    const double reach = dhypot(piece.pivot[0] + drift_x, piece.pivot[2] + drift_z);
    if (reach > opt.ground_radius) {
      const double k = opt.ground_radius / reach;
      drift_x = (piece.pivot[0] + drift_x) * k - piece.pivot[0];
      drift_z = (piece.pivot[2] + drift_z) * k - piece.pivot[2];
    }
    rotation(scratch.data(), piece.axis[0] * angle, 0, piece.axis[2] * angle);
    const double px = piece.pivot[0], py = piece.pivot[1], pz = piece.pivot[2];
    std::array<double, 9> m;
    for (std::size_t i = 0; i < 9; ++i) m[i] = static_cast<double>(scratch[i]);
    double lowest = kInf;
    const auto place = [&](double x, double y, double z) {
      const double vx = x - px, vy = y - py, vz = z - pz;
      return std::array<double, 3>{px + m[0] * vx + m[1] * vy + m[2] * vz + drift_x, py + m[3] * vx + m[4] * vy + m[5] * vz - drop + piece.lift, pz + m[6] * vx + m[7] * vy + m[8] * vz + drift_z};
    };
    F moved(piece.rest.size());
    for (std::size_t i = 0; i < piece.nodes.size(); ++i) {
      const F& r = piece.rest;
      const auto v = [&](std::size_t a) { return static_cast<double>(r[i * 6 + a]); };
      const auto end = place(v(0), v(1), v(2)), start = place(v(3), v(4), v(5));
      for (std::size_t a = 0; a < 3; ++a) {
        moved[i * 6 + a] = static_cast<float>(end[a]);
        moved[i * 6 + 3 + a] = static_cast<float>(start[a]);
      }
      const double rad = radius[idx(piece.nodes[i])];
      lowest = js::min(lowest, js::min(end[1] - rad, start[1] - rad));
    }
    double lift = 0;
    if (piece.landed < 0 && lowest < opt.ground) {
      lift = opt.ground - lowest;
      if (piece.touched < 0) piece.touched = since;
      if (turn >= std::fabs(piece.flat)) {
        piece.landed = t;
        piece.lift += lift;
      }
    }
    const double pressed = piece.touched < 0 ? 0 : 0.85 * clamp((since - piece.touched) / 0.6, 0, 1);
    const double ground = opt.ground;
    const auto press = [&](double y, double r) { return y > ground + r ? ground + r + (y - ground - r) * (1 - pressed) : y; };
    const double rotting = piece.landed >= 0 ? clamp((since - piece.landed - lie_for) / rot_for, 0, 1) : 0;
    for (std::size_t i = 0; i < piece.nodes.size(); ++i) {
      const auto k = idx(piece.nodes[i]);
      const auto v = [&](std::size_t a) { return static_cast<double>(moved[i * 6 + a]); };
      o.x[k] = moved[i * 6];
      o.y[k] = static_cast<float>(press(v(1) + lift, radius[k]));
      o.z[k] = moved[i * 6 + 2];
      o.base_x[k] = moved[i * 6 + 3];
      o.base_y[k] = static_cast<float>(press(v(4) + lift, radius[k]));
      o.base_z[k] = moved[i * 6 + 5];
      o.fall[k] = piece.landed >= 0 ? 1.f : static_cast<float>(js::min(0.99, 0.05 + t));
      o.rot[k] = static_cast<float>(js::max(static_cast<double>(o.rot[k]), rotting));
    }
  }

  static MovedPose fresh(const TreePose& f) { return {f.x, f.y, f.z, f.base_x, f.base_y, f.base_z, f.fall, f.rot}; }

  std::array<double, 3> point(int k, bool end) const {
    const MovedPose& o = *out;
    const auto u = idx(k);
    const auto d = [](float v) { return static_cast<double>(v); };
    if (end) return {d(o.x[u]), d(o.y[u]), d(o.z[u])};
    return {d(o.base_x[u]), d(o.base_y[u]), d(o.base_z[u])};
  }

  void prepare(const std::shared_ptr<const TreePose>& frame, const TreeForces& forces) {
    const double foliage = clamp(forces.foliage, 0, 1);
    if (frame != last_frame) {
      last_frame = frame;
      out = fresh(*frame);
      rebuild(*frame, foliage);
    } else {
      out->fall = frame->fall;
      out->rot = frame->rot;
      if (std::fabs(foliage - built_foliage) > 0.08) rebuild(*frame, foliage);
    }
  }
};

TreeMechanics::TreeMechanics(std::shared_ptr<const TreeShape> shape, MechanicsOptions options) : s_(std::make_unique<State>(std::move(shape), std::move(options))) {}
TreeMechanics::~TreeMechanics() = default;
TreeMechanics::TreeMechanics(TreeMechanics&&) noexcept = default;
TreeMechanics& TreeMechanics::operator=(TreeMechanics&&) noexcept = default;

const MovedPose& TreeMechanics::update(std::shared_ptr<const TreePose> frame, const TreeForces& forces) {
  s_->prepare(frame, forces);
  s_->step(forces);
  s_->pose(*frame, forces.elapsed);
  return *s_->out;
}
const std::vector<TreeBreak>& TreeMechanics::breaks() const { return s_->breaks; }

std::vector<WoodCapsule> TreeMechanics::capsules(double min_radius) const {
  const State& s = *s_;
  std::vector<WoodCapsule> list;
  if (!s.out) return list;
  for (int k = 0; k < s.n; ++k) {
    const auto u = idx(k);
    if (!s.alive[u] || s.radius[u] < min_radius || s.length[u] < 1e-3) continue;
    list.push_back({k, s.parent_of(k), s.order_of(k), s.point(k, false), s.point(k, true), s.radius[u], static_cast<double>(s.carry_at[u])});
  }
  return list;
}

std::vector<WoodPoint> TreeMechanics::wood_path(int node) const {
  const State& s = *s_;
  if (!s.out || node < 0 || node >= s.n) return {};
  I chain;
  for (int k = node; k >= 0; k = s.parent_of(k)) chain.push_back(k);
  std::reverse(chain.begin(), chain.end());
  std::vector<WoodPoint> path{{s.point(chain[0], false), s.radius[idx(chain[0])]}};
  for (const int k : chain) path.push_back({s.point(k, true), s.radius[idx(k)]});
  return path;
}

double TreeMechanics::carry(int node) const { return at(s_->carry_at, node); }
int TreeMechanics::limb_of(int node) const { return s_->limbs ? ati(s_->limbs->base, ati(s_->limbs->limb, node)) : node; }
double TreeMechanics::frequency(int node) const { return s_->limbs ? at(s_->limbs->frequency, ati(s_->limbs->limb, node)) : 0; }
double TreeMechanics::strain(int node) const { return at(s_->strain_at, node); }

std::vector<TreeBreak> TreeMechanics::storm(std::shared_ptr<const TreePose> frame, const TreeForces& forces, const StormStrike& how) {
  State& s = *s_;
  s.prepare(frame, forces);
  const auto storm_seed = s.opt.seed ^ static_cast<std::uint32_t>(imul(static_cast<std::uint32_t>(how.seed), 0x27d4eb2du));
  std::vector<TreeBreak> struck;
  B spared(idx(s.n), 0);
  const double snow = clamp(forces.snow, 0, 1);
  s.steady = true;
  while (static_cast<int>(s.breaks.size()) < s.most) {
    s.step(forces, true);
    const Limbs& L = *s.limbs;
    for (int l = 0; l < L.count; ++l) {
      s.phi_x[idx(l)] = s.static_x[idx(l)] * how.gust;
      s.phi_z[idx(l)] = s.static_z[idx(l)] * how.gust;
    }
    const int worst = s.weakest(&spared);
    if (worst < 0) break;
    if (hash(storm_seed, worst) >= 1 - jsmath::exp(-2 * (static_cast<double>(s.strain_at[idx(worst)]) - 1))) {
      spared[idx(worst)] = 1;
      continue;
    }
    s.snap(worst, forces, s.cause_of(worst, snow));
    struck.push_back(s.breaks.back());
  }
  s.steady = false;
  for (D* v : {&s.phi_x, &s.phi_z, &s.vel_x, &s.vel_z, &s.acc_x, &s.acc_z}) std::fill(v->begin(), v->end(), 0.0);
  s.pose(*frame, forces.elapsed);
  return struck;
}

void TreeMechanics::heal() {
  State& s = *s_;
  std::fill(s.cut.begin(), s.cut.end(), std::uint8_t{0});
  s.pieces.clear();
  s.breaks.clear();
  s.last_break = -kInf;
  for (D* v : {&s.phi_x, &s.phi_z, &s.vel_x, &s.vel_z, &s.set_x, &s.set_z}) std::fill(v->begin(), v->end(), 0.0);
  if (s.last_frame) {
    s.out = State::fresh(*s.last_frame);
    s.rebuild(*s.last_frame, s.built_foliage);
  }
}

std::vector<LimbPart> TreeMechanics::limb_parts() const {
  const State& s = *s_;
  std::vector<LimbPart> out;
  if (!s.limbs) return out;
  const Limbs& L = *s.limbs;
  for (int l = 0; l < L.count; ++l) {
    const int base = L.base[idx(l)], parent = L.parent_limb[idx(l)];
    std::string path = (parent >= 0 ? out[idx(parent)].path + "." : "") + "limb[" + std::to_string(base) + "]";
    int nodes = 0;
    for (const int v : L.limb) nodes += v == l ? 1 : 0;
    out.push_back({std::move(path), base, parent >= 0 ? L.base[idx(parent)] : -1, s.order_of(base), nodes});
  }
  return out;
}

std::vector<std::uint8_t> TreeMechanics::save() const {
  const State& s = *s_;
  PlainWriter w;
  w.array(s.cut);
  for (const double v : {s.built_foliage, s.last_break}) w.value(v);
  for (const D* v : {&s.phi_x, &s.phi_z, &s.vel_x, &s.vel_z, &s.acc_x, &s.acc_z, &s.set_x, &s.set_z}) w.array(*v);
  w.array(s.strain_at);
  w.array(s.rot);
  w.value(static_cast<std::uint8_t>(s.out.has_value()));
  if (s.out) {
    for (const F* v : {&s.out->x, &s.out->y, &s.out->z, &s.out->base_x, &s.out->base_y, &s.out->base_z, &s.out->fall, &s.out->rot}) w.array(*v);
  }
  w.value(static_cast<std::uint64_t>(s.pieces.size()));
  for (const Piece& p : s.pieces) {
    w.value(p.root);
    w.array(p.nodes);
    w.array(p.rest);
    for (const double v : {p.pivot[0], p.pivot[1], p.pivot[2], p.axis[0], p.axis[1], p.axis[2], p.drift[0], p.drift[1], p.at, p.landed, p.touched, p.flat, p.lift}) w.value(v);
  }
  w.value(static_cast<std::uint64_t>(s.breaks.size()));
  for (const TreeBreak& b : s.breaks) {
    w.value(b.node);
    w.value(b.pieces);
    w.value(static_cast<std::uint8_t>(b.cause));
    for (const double v : {b.at, b.radius, b.p[0], b.p[1], b.p[2]}) w.value(v);
  }
  return w.take();
}

void TreeMechanics::load(std::shared_ptr<const TreePose> frame, std::span<const std::uint8_t> bytes) {
  State& s = *s_;
  PlainReader r(bytes);
  s.cut = r.array<std::uint8_t>();
  s.built_foliage = r.value<double>();
  s.last_break = r.value<double>();
  // The limbs and everything else derived follow from the frame, the cuts and the foliage, so rebuild makes them again.
  s.limbs.reset();
  s.last_frame = std::move(frame);
  s.rebuild(*s.last_frame, s.built_foliage);
  for (D* v : {&s.phi_x, &s.phi_z, &s.vel_x, &s.vel_z, &s.acc_x, &s.acc_z, &s.set_x, &s.set_z}) *v = r.array<double>();
  s.strain_at = r.array<float>();
  s.rot = r.array<float>();
  s.out.reset();
  if (r.value<std::uint8_t>() != 0) {
    MovedPose o;
    for (F* v : {&o.x, &o.y, &o.z, &o.base_x, &o.base_y, &o.base_z, &o.fall, &o.rot}) *v = r.array<float>();
    s.out = std::move(o);
  }
  s.pieces.clear();
  const auto pieces = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < pieces; ++i) {
    Piece p;
    p.root = r.value<int>();
    p.nodes = r.array<int>();
    p.rest = r.array<float>();
    for (double* v : {&p.pivot[0], &p.pivot[1], &p.pivot[2], &p.axis[0], &p.axis[1], &p.axis[2], &p.drift[0], &p.drift[1], &p.at, &p.landed, &p.touched, &p.flat, &p.lift}) *v = r.value<double>();
    s.pieces.push_back(std::move(p));
  }
  s.breaks.clear();
  const auto breaks = r.value<std::uint64_t>();
  for (std::uint64_t i = 0; i < breaks; ++i) {
    TreeBreak b;
    b.node = r.value<int>();
    b.pieces = r.value<int>();
    b.cause = static_cast<BreakCause>(r.value<std::uint8_t>());
    for (double* v : {&b.at, &b.radius, &b.p[0], &b.p[1], &b.p[2]}) *v = r.value<double>();
    s.breaks.push_back(b);
  }
}

}  // namespace keel
