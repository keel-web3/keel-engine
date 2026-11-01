// Particles: the seeded pool a specimen's emitters and plumes run through -- KEEL's packages/particles createParticles (emit,
// step, list, save) and the closed-form motion of particles/src/pool.ts (motionAt / motionCore). The smart GPU pool, its
// budgets, recipes-as-data and sub-emitters are not ported: specimens use only this small pool.
//
// Presentation math, as in the TypeScript: Math.cos / Math.sin / Math.exp are keel::jsmath here (V8's own, to the bit), so results
// agree with the TypeScript exactly (the tests still allow a tolerance). The draws themselves are a keel::Stream: exact.
#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/rng.hpp"

namespace keel {

/** [low, high]: a value drawn evenly between them. */
using Span = std::array<double, 2>;

/** How a kind of particle is thrown, moves and fades. */
struct Recipe {
  Span life{}, speed{}, up{};
  double gravity = 0, drag = 0;
  Span size{}, light{};
  double fade = 0;
  std::string ramp;
};

/** One live particle. */
struct ParticleState {
  std::array<double, 3> p{}, v{};
  double age = 0, life = 0, size = 0, light = 0;
  std::string ramp;
};

/** What the renderer draws. */
struct ParticleView {
  std::array<double, 3> p{};
  double size = 0;
  std::string ramp;
  double light = 0;
  int part = -1;  // the emitter's id (keel/parts.hpp): 2000 + n, or -1 outside a specimen
};

struct EmitOptions {
  int count = 4;
  std::array<double, 3> vel{};
  double spread = 1;
};

/** createParticles(max, {recipes: {<one>: recipe}}): one recipe per pool, which is how specimens use it. */
class Particles {
 public:
  Particles(std::size_t max, Recipe recipe) : max_(max), recipe_(std::move(recipe)) {}
  /** Emit `count` (never past max) at a point, drawing from S: heading, speed, up, life, size, light, in that order. */
  void emit(const std::array<double, 3>& at, Stream& S, const EmitOptions& options);
  /** Age, retire, drag and integrate every particle (newest first, as the TypeScript walks them). */
  void step(double dt);
  /** Each one dimming as it goes. */
  std::vector<ParticleView> list(double size_scale = 1) const;
  const std::vector<ParticleState>& save() const { return pool_; }
  std::size_t count() const { return pool_.size(); }

 private:
  std::size_t max_;
  Recipe recipe_;
  std::vector<ParticleState> pool_;
};

/** One live particle of a ParticlePool: plain data, its recipe by name. */
struct PoolParticle {
  std::string kind;
  std::array<double, 3> p{}, v{};
  double age = 0, life = 0, size = 0, light = 0;
  std::string ramp;
};

/** The engine's recipes, in RECIPES' order: dust, spark, splash, mote. */
std::vector<std::pair<std::string, Recipe>> base_recipes();

/**
 * createParticles itself: a pool that holds many recipes by name, which is how a world uses it. The Particles class above is that pool
 * with one recipe, and the two emit the same draws.
 */
class ParticlePool {
 public:
  ParticlePool(double max, std::vector<std::pair<std::string, Recipe>> recipes, std::function<std::function<double()>()> stream = {});
  double max = 600;
  std::size_t count() const { return pool_.size(); }
  struct Emit {
    double count = 4;
    std::function<double()> s;  // default: the pool's own stream
    std::array<double, 3> vel{};
    double spread = 1;
    std::optional<std::string> ramp;
  };
  void emit(std::string_view kind, const std::array<double, 3>& at, const Emit& options);
  void step(double dt);
  std::vector<ParticleView> list(double size_scale = 1) const;
  void clear() { pool_.clear(); }
  const std::vector<PoolParticle>& save() const { return pool_; }
  /** Every kind must be a recipe this pool knows. */
  void load(std::vector<PoolParticle> list);

 private:
  const Recipe& recipe(std::string_view kind) const;
  std::vector<std::pair<std::string, Recipe>> recipes_;
  std::function<std::function<double()>()> stream_;
  std::vector<PoolParticle> pool_;
};

/** Where motion_at puts a particle: position p and velocity v (zero once frozen) -- motionAt's out[0..2] and out[3..5]. */
struct MotionSample {
  std::array<double, 3> p{}, v{};
};
/**
 * The pool's motion in closed form: from p0 with velocity v0, drag d toward the drift velocity vinf (gravity folded into vinf.y
 * when d > 0; plain gravity g when d is 0), the horizontal velocity turning at c rad/s; at segment time tau, frozen past t_stop.
 */
MotionSample motion_at(const std::array<double, 3>& p0, const std::array<double, 3>& v0, const std::array<double, 3>& vinf, double d, double c,
                       double g, double tau, double t_stop);

}  // namespace keel
