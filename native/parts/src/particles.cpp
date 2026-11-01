// keel/particles: createParticles' pool held in the part, and the closed form of motion. Emits take their draws as numbers, since a stream is a callback.
#include "keel/particles.hpp"
#include "kp.hpp"

namespace {
using keel::ParticlePool;
using keel::PoolParticle;
using keel::Recipe;

struct Held {
  double max = 0;
  std::vector<std::string> names;
  std::vector<std::pair<std::string, Recipe>> recipes;
  std::unique_ptr<ParticlePool> pool;
  std::uint32_t state = 12345;
  double next() { state = state * 1664525u + 1013904223u; return state / 4294967296.0; }
  int name_of(const std::string& s) const {
    for (std::size_t i = 0; i < names.size(); i += 1) if (names[i] == s) return static_cast<int>(i);
    return -1;
  }
};
Held* made = nullptr;
double motion[6];
double mp[3], mv[3], mi[3], md, mc, mg, mt, ms;
}  // namespace

KP_EXPORT double* kp_motion(double a0, double a1, double a2, double b0, double b1, double b2, double c0, double c1, double c2, double d, double c, double g, double tau, double stop) {
  const keel::MotionSample s = keel::motion_at({a0, a1, a2}, {b0, b1, b2}, {c0, c1, c2}, d, c, g, tau, stop);
  for (int i = 0; i < 3; i += 1) { motion[i] = s.p[i]; motion[3 + i] = s.v[i]; }
  return motion;
}
KP_EXPORT void kp_motion_prepare(double a0, double a1, double a2, double b0, double b1, double b2, double c0, double c1, double c2, double d, double c, double g, double tau, double stop) {
  mp[0] = a0; mp[1] = a1; mp[2] = a2; mv[0] = b0; mv[1] = b1; mv[2] = b2; mi[0] = c0; mi[1] = c1; mi[2] = c2; md = d; mc = c; mg = g; mt = tau; ms = stop;
}
KP_EXPORT double kp_motion_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += keel::motion_at({mp[0], mp[1], mp[2]}, {mv[0], mv[1], mv[2]}, {mi[0], mi[1], mi[2]}, md, mc, mg, mt + i * 1e-9, ms).p[0];
  return sum;
}

KP_EXPORT Held* kp_pool_new(double max) { auto* h = new Held; h->max = max; h->pool = std::make_unique<ParticlePool>(max, h->recipes); made = h; return h; }
KP_EXPORT Held* kp_pool_last() { return made; }
KP_EXPORT void kp_pool_free(Held* h) { delete h; }
KP_EXPORT void kp_pool_set_max(Held* h, double max) { h->max = max; h->pool->max = max; }
/** Names a kind or a ramp: the glue and the part share these numbers. */
KP_EXPORT int kp_pool_name(Held* h, const char* at, std::size_t bytes) {
  std::string s(at, bytes);
  int i = h->name_of(s);
  if (i >= 0) return i;
  h->names.push_back(std::move(s));
  return static_cast<int>(h->names.size()) - 1;
}
/** Starts a new recipe list; the next kp_pool_recipe calls fill it and kp_pool_recipes_done puts it under the live pool. */
KP_EXPORT void kp_pool_recipes_begin(Held* h) { h->recipes.clear(); }
/** n: life, speed, up, each low then high, gravity, drag, size, light, each low then high, fade. */
KP_EXPORT void kp_pool_recipe(Held* h, int kind, int ramp, const double* n) {
  Recipe r;
  r.life = {n[0], n[1]}; r.speed = {n[2], n[3]}; r.up = {n[4], n[5]}; r.gravity = n[6]; r.drag = n[7];
  r.size = {n[8], n[9]}; r.light = {n[10], n[11]}; r.fade = n[12]; r.ramp = h->names[static_cast<std::size_t>(ramp)];
  h->recipes.emplace_back(h->names[static_cast<std::size_t>(kind)], std::move(r));
}
KP_EXPORT int kp_pool_recipes_done(Held* h) {
  KP_GUARD(
      auto next = std::make_unique<ParticlePool>(h->max, h->recipes);
      next->load(h->pool->save());
      h->pool = std::move(next);)
}
KP_EXPORT double kp_pool_count(Held* h) { return static_cast<double>(h->pool->count()); }
KP_EXPORT int kp_pool_emit(Held* h, int kind, double x, double y, double z, double count, const double* draws, double vx, double vy, double vz, double spread, int ramp) {
  KP_GUARD(
      std::size_t at = 0;
      ParticlePool::Emit e;
      e.count = count;
      e.s = [&] { return draws[at++]; };
      e.vel = {vx, vy, vz};
      e.spread = spread;
      if (ramp >= 0) e.ramp = h->names[static_cast<std::size_t>(ramp)];
      h->pool->emit(h->names[static_cast<std::size_t>(kind)], {x, y, z}, e);)
}
KP_EXPORT int kp_pool_step(Held* h, double dt) { KP_GUARD(h->pool->step(dt);) }
KP_EXPORT void kp_pool_clear(Held* h) { h->pool->clear(); }
/** Six numbers each: p, size, ramp, light. */
KP_EXPORT int kp_pool_list(Held* h, double scale) {
  KP_GUARD(
      const auto list = h->pool->list(scale);
      std::vector<double> o;
      o.reserve(list.size() * 6);
      for (const auto& q : list) o.insert(o.end(), {q.p[0], q.p[1], q.p[2], q.size, static_cast<double>(h->name_of(q.ramp)), q.light});
      kp::out(o);)
}
/** Twelve numbers each: kind, p, v, age, life, size, light, ramp. */
KP_EXPORT void kp_pool_save(Held* h) {
  const auto& list = h->pool->save();
  std::vector<double> o;
  o.reserve(list.size() * 12);
  for (const PoolParticle& q : list) o.insert(o.end(), {static_cast<double>(h->name_of(q.kind)), q.p[0], q.p[1], q.p[2], q.v[0], q.v[1], q.v[2], q.age, q.life, q.size, q.light, static_cast<double>(h->name_of(q.ramp))});
  kp::out(o);
}
KP_EXPORT int kp_pool_load(Held* h, const double* a, int count) {
  KP_GUARD(
      std::vector<PoolParticle> list(static_cast<std::size_t>(count));
      for (int i = 0; i < count; i += 1) {
        const double* n = a + i * 12;
        PoolParticle& q = list[static_cast<std::size_t>(i)];
        q.kind = h->names[static_cast<std::size_t>(n[0])];
        q.p = {n[1], n[2], n[3]}; q.v = {n[4], n[5], n[6]};
        q.age = n[7]; q.life = n[8]; q.size = n[9]; q.light = n[10];
        q.ramp = h->names[static_cast<std::size_t>(n[11])];
      }
      h->pool->load(std::move(list));)
}
/** One frame n times with nothing crossing: the same two emits from the part's own stream, step, list. */
KP_EXPORT double kp_pool_repeat(Held* h, int n, int dust, int spark, int water, double dt) {
  double sum = 0;
  const std::string& first = h->names[static_cast<std::size_t>(dust)];
  const std::string& second = h->names[static_cast<std::size_t>(spark)];
  ParticlePool::Emit a, b;
  a.count = 12; a.vel = {0.5, 0, -0.25};
  b.count = 8; b.spread = 1.5; b.ramp = h->names[static_cast<std::size_t>(water)];
  a.s = b.s = [h] { return h->next(); };
  for (int i = 0; i < n; i += 1) {
    h->pool->emit(first, {0, 1, 0}, a);
    h->pool->emit(second, {2, 0, 1}, b);
    h->pool->step(dt);
    sum += static_cast<double>(h->pool->list(1).size());
  }
  return sum;
}
