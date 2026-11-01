// keel/particles.hpp: particles.ts's emit / step / list and pool.ts's motionCore, in the TypeScript's operation order.
#include "keel/particles.hpp"

#include <stdexcept>

#include <cmath>

#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"

namespace keel {

void Particles::emit(const std::array<double, 3>& at, Stream& S, const EmitOptions& o) {
  auto lerp = [&S](const Span& s) { return s[0] + (s[1] - s[0]) * S.f(); };
  for (int i = 0; i < o.count && pool_.size() < max_; ++i) {
    const double a = S.f() * kPi * 2;
    const double sp = lerp(recipe_.speed) * o.spread;
    ParticleState q;
    q.p = at;
    q.v[0] = o.vel[0] + jsmath::cos(a) * sp;
    q.v[1] = o.vel[1] + lerp(recipe_.up);
    q.v[2] = o.vel[2] + jsmath::sin(a) * sp;
    q.age = 0;
    q.life = lerp(recipe_.life);
    q.size = lerp(recipe_.size);
    q.light = lerp(recipe_.light);
    q.ramp = recipe_.ramp;
    pool_.push_back(std::move(q));
  }
}

void Particles::step(double dt) {
  for (std::size_t n = pool_.size(); n-- > 0;) {
    ParticleState& q = pool_[n];
    q.age += dt;
    if (q.age >= q.life) {
      pool_.erase(pool_.begin() + static_cast<std::ptrdiff_t>(n));
      continue;
    }
    const double k = jsmath::exp(-recipe_.drag * dt);
    q.v[0] *= k;
    q.v[2] *= k;
    q.v[1] = q.v[1] * k - recipe_.gravity * dt;
    q.p[0] += q.v[0] * dt;
    q.p[1] += q.v[1] * dt;
    q.p[2] += q.v[2] * dt;
  }
}

std::vector<ParticleView> Particles::list(double size_scale) const {
  std::vector<ParticleView> out;
  out.reserve(pool_.size());
  for (const ParticleState& q : pool_) out.push_back({q.p, q.size * size_scale, q.ramp, q.light * (1 - recipe_.fade * (q.age / q.life))});
  return out;
}

MotionSample motion_at(const std::array<double, 3>& p0, const std::array<double, 3>& v0, const std::array<double, 3>& vinf, double d, double c,
                       double g, double tau, double t_stop) {
  const bool frozen = tau >= t_stop;
  const double t = frozen ? t_stop : tau;
  // Horizontal: x = p0 + u_inf t + (u0 - u_inf)(e^(lambda t) - 1) / lambda, lambda = -d + i c.
  double hx, hz, ux, uz;
  if (d == 0 && c == 0) {
    hx = p0[0] + v0[0] * t;
    hz = p0[2] + v0[2] * t;
    ux = v0[0];
    uz = v0[2];
  } else {
    const double ed = jsmath::exp(-d * t);
    const double er = ed * jsmath::cos(c * t), ei = ed * jsmath::sin(c * t);
    const double den = d * d + c * c;
    const double a = er - 1, b = ei;
    const double Ar = (-a * d + b * c) / den, Ai = (-a * c - b * d) / den;
    const double wx = v0[0] - vinf[0], wz = v0[2] - vinf[2];
    hx = p0[0] + vinf[0] * t + (wx * Ar - wz * Ai);
    hz = p0[2] + vinf[2] * t + (wx * Ai + wz * Ar);
    ux = vinf[0] + (wx * er - wz * ei);
    uz = vinf[2] + (wx * ei + wz * er);
  }
  // Vertical: toward vinf.y with drag, or plain gravity without.
  double y, vy;
  if (d > 0) {
    const double ed = jsmath::exp(-d * t);
    y = p0[1] + vinf[1] * t + ((v0[1] - vinf[1]) * (1 - ed)) / d;
    vy = vinf[1] + (v0[1] - vinf[1]) * ed;
  } else {
    y = p0[1] + v0[1] * t - 0.5 * g * t * t;
    vy = v0[1] - g * t;
  }
  MotionSample m;
  m.p = {hx, y, hz};
  if (!frozen) m.v = {ux, vy, uz};
  return m;
}

std::vector<std::pair<std::string, Recipe>> base_recipes() {
  return {{"dust", {{0.35, 0.7}, {0.4, 1.4}, {0.3, 1.2}, -0.4, 3, {0.9, 1.6}, {0.72, 0.9}, 0.5, "stone"}},
          {"spark", {{0.15, 0.4}, {1, 3.5}, {0.5, 2.5}, 14, 0.5, {0.5, 0.9}, {0.75, 1}, 0.7, "spark"}},
          {"splash", {{0.3, 0.6}, {0.5, 2}, {1.5, 3.5}, 12, 0.8, {0.6, 1.1}, {0.8, 1}, 0.4, "water"}},
          {"mote", {{2, 4}, {0.05, 0.2}, {-0.05, 0.1}, 0, 0.2, {0.5, 0.8}, {0.6, 0.95}, 0.5, "stone"}}};
}

ParticlePool::ParticlePool(double m, std::vector<std::pair<std::string, Recipe>> recipes, std::function<std::function<double()>()> stream)
    : max(m), recipes_(std::move(recipes)), stream_(std::move(stream)) {}

const Recipe& ParticlePool::recipe(std::string_view kind) const {
  for (const auto& r : recipes_)
    if (r.first == kind) return r.second;
  std::string names;
  for (const auto& r : recipes_) names += (names.empty() ? "" : ", ") + r.first;
  throw std::out_of_range("No particle recipe \"" + std::string(kind) + "\" (" + names + ").");
}

void ParticlePool::emit(std::string_view kind, const std::array<double, 3>& at, const Emit& o) {
  const Recipe& R = recipe(kind);
  std::function<double()> S = o.s ? o.s : stream_ ? stream_() : std::function<double()>{};
  if (!S) throw std::invalid_argument("emit needs a stream: pass { S } or createParticles(max, { stream }).");
  const auto lerp = [&](const Span& s) { return s[0] + (s[1] - s[0]) * S(); };
  for (double i = 0; i < o.count && static_cast<double>(pool_.size()) < max; i += 1) {
    const double a = S() * 3.141592653589793 * 2;
    const double sp = lerp(R.speed) * o.spread;
    PoolParticle q;
    q.kind = std::string(kind);
    q.p = at;
    q.v[0] = o.vel[0] + jsmath::cos(a) * sp;
    q.v[1] = o.vel[1] + lerp(R.up);
    q.v[2] = o.vel[2] + jsmath::sin(a) * sp;
    q.life = lerp(R.life);
    q.size = lerp(R.size);
    q.light = lerp(R.light);
    q.ramp = o.ramp ? *o.ramp : R.ramp;
    pool_.push_back(std::move(q));
  }
}

void ParticlePool::step(double dt) {
  for (std::size_t n = pool_.size(); n-- > 0;) {
    PoolParticle& q = pool_[n];
    const Recipe& R = recipe(q.kind);
    q.age += dt;
    if (q.age >= q.life) {
      pool_.erase(pool_.begin() + static_cast<std::ptrdiff_t>(n));
      continue;
    }
    const double k = jsmath::exp(-R.drag * dt);
    q.v[0] *= k;
    q.v[2] *= k;
    q.v[1] = q.v[1] * k - R.gravity * dt;
    q.p[0] += q.v[0] * dt;
    q.p[1] += q.v[1] * dt;
    q.p[2] += q.v[2] * dt;
  }
}

std::vector<ParticleView> ParticlePool::list(double size_scale) const {
  std::vector<ParticleView> out;
  out.reserve(pool_.size());
  for (const PoolParticle& q : pool_) out.push_back({q.p, q.size * size_scale, q.ramp, q.light * (1 - recipe(q.kind).fade * (q.age / q.life)), -1});
  return out;
}

void ParticlePool::load(std::vector<PoolParticle> list) {
  for (const PoolParticle& q : list) recipe(q.kind);
  pool_ = std::move(list);
}

}  // namespace keel
