// packages/physics/src/character.ts, rule for rule and in its order.
#include <algorithm>
#include <cmath>

#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/physics.hpp"
#include "keel/plain.hpp"

namespace keel {
namespace {

double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double len(const Vec3& a) { return dhypot(a[0], a[1], a[2]); }
double or_one(double x) { return x == 0 || std::isnan(x) ? 1 : x; }

constexpr std::string_view kModes[] = {"ground", "air", "wall", "grind", "skim", "sink"};
constexpr std::string_view kEvents[] = {"landed", "jumped", "wallStart", "wallRunning", "wallEnd", "wallJump", "railStart", "grinding", "railEnd", "skimStart", "skimming", "splashIn", "respawn"};

}  // namespace

std::string_view name_of(BodyMode mode) { return kModes[static_cast<int>(mode)]; }
std::string_view name_of(BodyEventType type) { return kEvents[static_cast<int>(type)]; }

struct Character::Contact {
  std::optional<Vec3> ground, side, slope;
  const Solid* side_box = nullptr;
};
struct Character::Below {
  double drop;
  Vec3 n;
  bool wedge;
};
struct Character::Beside {
  double d;
  Vec3 n;
  const Solid* b;
};

Character::Character(std::shared_ptr<const CharacterWorld> world, Vec3 spawn, Tuning tuning) : k_(tuning), walkable_(dcos((tuning.slope_max * kPi) / 180)) {
  const bool mixed = std::any_of(world->boxes.begin(), world->boxes.end(), [](const Solid& b) { return b.wedge; });
  if (mixed) {
    // The one copy stays the caller's unless a list has to be split.
    auto split = std::make_shared<CharacterWorld>();
    split->rails = world->rails;
    split->water_y = world->water_y;
    split->wedges = world->wedges;
    for (const Solid& b : world->boxes) (b.wedge ? split->wedges : split->boxes).push_back(b);
    world_ = std::move(split);
  } else {
    world_ = std::move(world);
  }
  state.pos = spawn;
  state.checkpoint = spawn;
}

void Character::emit(BodyEventType type, double speed, const Vec3& dir) { state.events.push_back({type, state.pos, speed, dir}); }

Character::Contact Character::collide() {
  BodyState& body = state;
  Contact out;
  // `ground === slope` in the TypeScript asks whether the last ground found is the slope found: the same normal object.
  int ground_at = -1, slope_at = -2, counted = 0;
  const auto set_ground = [&](const Vec3& n) {
    out.ground = n;
    ground_at = counted;
  };
  const auto set_slope = [&](const Vec3& n) {
    out.slope = n;
    slope_at = counted;
  };
  const auto push_out = [&](const Vec3& n, double push) {
    body.pos[0] += n[0] * push;
    body.pos[1] += n[1] * push;
    body.pos[2] += n[2] * push;
  };
  const auto cancel = [&](const Vec3& n, double vn) {
    body.vel[0] -= n[0] * vn;
    body.vel[1] -= n[1] * vn;
    body.vel[2] -= n[2] * vn;
  };
  const double heights[3] = {k_.radius, 0.56, 0.86};
  for (int level = 0; level < 3; ++level) {
    const double h = heights[level];
    // `h === K.radius`, not `level == 0`: a tuning can make them the same number.
    const bool feet = h == k_.radius;
    for (const Solid& b : world_->boxes) {
      ++counted;
      const auto [d, n] = box_distance({body.pos[0], body.pos[1] + h, body.pos[2]}, b);
      if (d < k_.radius) {
        push_out(n, k_.radius - d);
        const double vn = dot(body.vel, n);
        if (vn < 0) cancel(n, vn);
        if (n[1] > 0.65 && feet) {
          set_ground(n);
        } else if (std::fabs(n[1]) < 0.35) {
          out.side = n;
          out.side_box = &b;
        }
      } else if (feet && d < k_.radius + 0.06 && n[1] > 0.65 && body.vel[1] <= 0.5) {
        set_ground(n);
      }
    }
    for (const Solid& w : world_->wedges) {
      ++counted;
      const auto [d, n] = wedge_distance({body.pos[0], body.pos[1] + h, body.pos[2]}, w);
      const bool stand = feet && n[1] > walkable_;
      if (d < k_.radius) {
        const double push = k_.radius - d;
        if (stand) body.pos[1] += push / n[1];
        else push_out(n, push);
        const double vn = dot(body.vel, n);
        if (vn < 0) {
          if (stand) body.vel[1] = -(n[0] * body.vel[0] + n[2] * body.vel[2]) / n[1];
          else cancel(n, vn);
        }
        if (stand) {
          set_ground(n);
          set_slope(n);
        }
      } else if (stand && d < k_.radius + 0.06 && dot(body.vel, n) <= 0.5) {
        set_ground(n);
        set_slope(n);
      }
    }
  }
  if (slope_at != ground_at) out.slope.reset();
  return out;
}

std::optional<Character::Below> Character::ground_below() const {
  const Vec3 c{state.pos[0], state.pos[1] + k_.radius, state.pos[2]};
  std::optional<Below> best;
  const auto look = [&](const std::vector<Solid>& list, bool wedge) {
    for (const Solid& b : list) {
      const auto [d, n] = wedge ? wedge_distance(c, b) : box_distance(c, b);
      if (n[1] <= (wedge ? walkable_ : 0.65) || d < k_.radius) continue;
      const double drop = (d - k_.radius) / n[1];
      if (drop < k_.step_down && (!best || drop < best->drop)) best = Below{drop, n, wedge};
    }
  };
  look(world_->boxes, false);
  look(world_->wedges, true);
  return best;
}

bool Character::runnable(const Vec3& n, const Solid& b) const {
  if (b.c[1] + b.h[1] < state.pos[1] + 1.1) return false;
  const double c = dcos(b.yaw), s = dsin(b.yaw);
  return std::fabs(n[0] * c - n[2] * s) > 0.99 || std::fabs(n[0] * s + n[2] * c) > 0.99;
}

std::optional<Character::Beside> Character::wall_beside(const std::optional<Vec3>& face) const {
  const Vec3 c{state.pos[0], state.pos[1] + 0.56, state.pos[2]};
  std::optional<Beside> best;
  for (const Solid& b : world_->boxes) {
    const auto [d, n] = box_distance(c, b);
    if (face && dot(n, *face) < 0.99) continue;
    if (b.c[1] + b.h[1] < state.pos[1] + 1.1) continue;
    if (d < k_.radius + 0.42 && std::fabs(n[1]) < 0.3 && (!best || d < best->d)) best = Beside{d, n, &b};
  }
  return best;
}

const BodyState& Character::step(double dt, const BodyInput& input) {
  using Event = BodyEventType;
  BodyState& body = state;
  const Tuning& K = k_;
  body.events.clear();
  body.time += dt;
  const auto& move = input.move;
  const double mlen = js::min(1.0, dhypot(move[0], move[1]));
  const bool wishing = mlen > 0.05;
  const Vec3 wish = wishing ? Vec3{move[0] / dhypot(move[0], move[1]), 0, move[1] / dhypot(move[0], move[1])} : Vec3{0, 0, 0};
  if (input.jump) body.buffer = K.buffer;
  else body.buffer = js::max(0.0, body.buffer - dt);
  const Vec3 hv{body.vel[0], 0, body.vel[2]};
  const double hs = len(hv);

  if (body.mode == BodyMode::sink) {
    body.sinking += dt;
    body.vel = {body.vel[0] * 0.9, -1.2, body.vel[2] * 0.9};
    body.pos[1] += body.vel[1] * dt;
    if (body.sinking > K.respawn) {
      body.pos = body.checkpoint;
      body.vel = {0, 0, 0};
      body.mode = BodyMode::air;
      body.sinking = 0;
      emit(Event::respawn);
    }
    return body;
  }

  if (body.mode == BodyMode::grind) {
    const Rail& rail = world_->rails[static_cast<std::size_t>(body.rail)];
    const RailPoint at = *nearest_on_rail({body.pos[0], body.pos[1] - K.rail_lift, body.pos[2]}, rail);
    const Vec3 tan{at.tan[0] * body.rail_dir, at.tan[1] * body.rail_dir, at.tan[2] * body.rail_dir};
    double speed = dot(body.vel, tan) - K.gravity * tan[1] * dt * 0.8;
    speed += (K.rail_cruise - speed) * js::min(1.0, 1.5 * dt);
    speed = js::min(K.rail_max, js::max(4.0, speed));
    body.vel = {tan[0] * speed, tan[1] * speed, tan[2] * speed};
    body.pos = {at.q[0] + body.vel[0] * dt, at.q[1] + K.rail_lift + body.vel[1] * dt, at.q[2] + body.vel[2] * dt};
    emit(Event::grinding, 0, tan);
    const bool end = (body.rail_dir > 0 && at.i == static_cast<int>(rail.size()) - 2 && at.t > 0.98) || (body.rail_dir < 0 && at.i == 0 && at.t < 0.02);
    if (body.buffer > 0) {
      body.vel[1] = K.jump;
      body.mode = BodyMode::air;
      body.buffer = 0;
      body.coyote = 0;
      emit(Event::jumped);
    } else if (end) {
      body.mode = BodyMode::air;
      body.vel[1] += 2;
      emit(Event::rail_end);
    }
    body.facing = datan2(body.vel[0], body.vel[2]);
    return body;
  }

  if (body.mode == BodyMode::wall) {
    const std::optional<Beside> w = wall_beside(body.wall_face);
    body.wall_time += dt;
    if (!w || body.wall_time > K.wall_time || hs < K.wall_min * 0.6) {
      body.mode = BodyMode::air;
      emit(Event::wall_end);
    } else {
      const Vec3 n = w->n;
      const Vec3 along{hv[0] - n[0] * dot(hv, n), 0, hv[2] - n[2] * dot(hv, n)};
      const double al = or_one(len(along));
      const double sp = js::max(K.wall_min + 1, al);
      body.vel[0] = (along[0] / al) * sp - n[0] * 0.8;
      body.vel[2] = (along[2] / al) * sp - n[2] * 0.8;
      body.vel[1] -= K.gravity * K.wall_gravity * dt;
      body.wall = n;
      emit(Event::wall_running, 0, n);
      if (body.buffer > 0) {
        body.vel = {body.vel[0] * 0.9 + n[0] * K.wall_kick, K.wall_up, body.vel[2] * 0.9 + n[2] * K.wall_kick};
        body.mode = BodyMode::air;
        body.buffer = 0;
        emit(Event::wall_jump, 0, n);
      }
    }
  }

  const auto is = [&](BodyMode m) { return body.mode == m; };
  if (is(BodyMode::ground) || is(BodyMode::air) || is(BodyMode::skim)) {
    const bool on_ground = is(BodyMode::ground);
    const double accel = on_ground ? K.run_accel : is(BodyMode::skim) ? K.run_accel * 0.4 : K.air_accel;
    if (wishing) {
      const double dx = wish[0] * K.run_speed * mlen - body.vel[0], dz = wish[2] * K.run_speed * mlen - body.vel[2];
      const double dl = dhypot(dx, dz);
      const double step_a = js::min(dl, accel * dt);
      if (on_ground || dl > 0) {
        body.vel[0] += (dx / or_one(dl)) * step_a;
        body.vel[2] += (dz / or_one(dl)) * step_a;
      }
    } else if (on_ground) {
      const double f = js::max(0.0, hs - K.friction * dt) / or_one(hs);
      body.vel[0] *= f;
      body.vel[2] *= f;
    }
    if (is(BodyMode::skim)) {
      const double f = js::max(0.0, hs - K.skim_drag * dt) / or_one(hs);
      body.vel[0] *= f;
      body.vel[2] *= f;
      body.vel[1] = 0;
      body.pos[1] = world_->water_y;
      emit(Event::skimming);
      if (hs < K.skim_min * 0.9) {
        body.mode = BodyMode::sink;
        emit(Event::splash_in);
        return body;
      }
      if (body.buffer > 0) {
        body.vel[1] = K.jump * 0.9;
        body.mode = BodyMode::air;
        body.buffer = 0;
        emit(Event::jumped);
      }
    } else {
      if (on_ground && body.slope) {
        const Vec3& n = *body.slope;
        body.vel[1] = -(n[0] * body.vel[0] + n[2] * body.vel[2]) / n[1];
      } else {
        body.vel[1] = js::max(body.vel[1] - K.gravity * dt, -K.max_fall);
      }
      if (body.coyote > 0 && body.buffer > 0) {
        body.vel[1] = K.jump;
        body.mode = BodyMode::air;
        body.coyote = 0;
        body.buffer = 0;
        emit(Event::jumped);
      }
      if (is(BodyMode::air) && body.vel[1] > 0 && !input.hold) body.vel[1] -= K.gravity * 1.4 * dt;
    }
  }

  body.pos[0] += body.vel[0] * dt;
  body.pos[1] += body.vel[1] * dt;
  body.pos[2] += body.vel[2] * dt;
  Contact hit = collide();
  std::optional<Vec3> ground = hit.ground, slope = hit.slope;
  const bool jumped = std::any_of(body.events.begin(), body.events.end(), [](const BodyEvent& e) { return e.type == BodyEventType::jumped; });
  if (!ground && !world_->wedges.empty() && is(BodyMode::ground) && !jumped) {
    const std::optional<Below> below = ground_below();
    if (below && (body.slope || below->wedge)) {
      body.pos[1] -= below->drop;
      ground = below->n;
      if (below->wedge) slope = below->n;
      else slope.reset();
      body.vel[1] = slope ? -((*slope)[0] * body.vel[0] + (*slope)[2] * body.vel[2]) / (*slope)[1] : 0;
    }
  }
  body.slope = slope;
  const bool was_air = is(BodyMode::air);
  if (!is(BodyMode::wall) && !is(BodyMode::skim)) {
    if (ground) {
      if (was_air) emit(Event::landed, -body.vel[1]);
      body.mode = BodyMode::ground;
      body.coyote = K.coyote;
      body.checkpoint = {body.pos[0], body.pos[1] + 0.2, body.pos[2]};
      if (body.vel[1] < 0 && !slope) body.vel[1] = 0;
    } else {
      if (is(BodyMode::ground)) body.mode = BodyMode::air;
      body.coyote = js::max(0.0, body.coyote - dt);
    }
  }
  if (is(BodyMode::air) && hs > K.wall_min && body.vel[1] < 4) {
    std::optional<Beside> w;
    if (hit.side && hit.side_box) w = Beside{0, *hit.side, hit.side_box};
    else w = wall_beside();
    if (w && std::fabs(dot(hv, w->n)) < hs * 0.75 && runnable(w->n, *w->b)) {
      body.mode = BodyMode::wall;
      body.wall_time = 0;
      body.wall = w->n;
      body.wall_face = w->n;
      body.vel[1] = js::max(body.vel[1], 1.2);
      emit(Event::wall_start, 0, w->n);
    }
  }
  if (is(BodyMode::air) && body.vel[1] <= 0.5) {
    for (std::size_t i = 0; i < world_->rails.size(); ++i) {
      if (!is(BodyMode::air)) continue;
      const Rail& rail = world_->rails[i];
      const std::optional<RailPoint> at = nearest_on_rail({body.pos[0], body.pos[1] - 0.05, body.pos[2]}, rail);
      if (at && at->d < K.rail_snap) {
        const double dir = dot(body.vel, at->tan) >= 0 ? 1 : -1;
        if ((dir > 0 && at->i == static_cast<int>(rail.size()) - 2 && at->t > 0.98) || (dir < 0 && at->i == 0 && at->t < 0.02)) continue;
        body.mode = BodyMode::grind;
        body.rail = static_cast<int>(i);
        body.rail_dir = dir;
        const double sp = js::min(K.rail_max, js::max(std::fabs(dot(body.vel, at->tan)), hs, 6.0) + K.rail_push);
        body.vel = {at->tan[0] * body.rail_dir * sp, at->tan[1] * body.rail_dir * sp, at->tan[2] * body.rail_dir * sp};
        emit(Event::rail_start);
      }
    }
  }
  if ((is(BodyMode::air) || is(BodyMode::ground)) && body.pos[1] <= world_->water_y && body.vel[1] <= 0) {
    if (hs >= K.skim_min) {
      body.mode = BodyMode::skim;
      body.pos[1] = world_->water_y;
      body.vel[1] = 0;
      emit(Event::skim_start);
    } else {
      body.mode = BodyMode::sink;
      body.sinking = 0;
      emit(Event::splash_in);
    }
  }
  if (hs > 0.5) body.facing = datan2(body.vel[0], body.vel[2]);
  return body;
}

std::vector<std::uint8_t> save_body(const BodyState& s) {
  PlainWriter w;
  const auto optional = [&](const std::optional<Vec3>& v) {
    w.value(static_cast<std::uint8_t>(v.has_value()));
    w.value(v.value_or(Vec3{0, 0, 0}));
  };
  w.value(s.pos);
  w.value(s.vel);
  w.value(s.mode);
  w.value(s.facing);
  w.value(s.time);
  w.value(s.wall_time);
  w.value(s.rail_s);
  w.value(s.rail_dir);
  w.value(s.coyote);
  w.value(s.buffer);
  w.value(s.sinking);
  optional(s.wall);
  optional(s.wall_face);
  optional(s.slope);
  w.value(s.rail);
  w.value(s.checkpoint);
  w.array(s.events);
  return w.take();
}

BodyState load_body(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  BodyState s;
  const auto optional = [&](std::optional<Vec3>& v) {
    const auto has = r.value<std::uint8_t>();
    const auto x = r.value<Vec3>();
    if (has) v = x;
  };
  s.pos = r.value<Vec3>();
  s.vel = r.value<Vec3>();
  s.mode = r.value<BodyMode>();
  s.facing = r.value<double>();
  s.time = r.value<double>();
  s.wall_time = r.value<double>();
  s.rail_s = r.value<double>();
  s.rail_dir = r.value<double>();
  s.coyote = r.value<double>();
  s.buffer = r.value<double>();
  s.sinking = r.value<double>();
  optional(s.wall);
  optional(s.wall_face);
  optional(s.slope);
  s.rail = r.value<int>();
  s.checkpoint = r.value<Vec3>();
  s.events = r.array<BodyEvent>();
  return s;
}

}  // namespace keel
