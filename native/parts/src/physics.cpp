// keel/physics: a character body and the box distance. The body's state lives in JavaScript as plain fields, so each step crosses it both ways.
#include <array>
#include <cmath>
#include <memory>
#include <vector>

#include "keel/physics.hpp"
#include "kp.hpp"

namespace {
// shared[0..30] the body's state, shared[31..35] the step: dt, move x, move z, jump, hold. shared[36] events this step.
constexpr int kState = 31;
double shared[37];
std::vector<std::unique_ptr<keel::Character>> bodies;

void put3(const keel::Vec3& v, int at) { shared[at] = v[0]; shared[at + 1] = v[1]; shared[at + 2] = v[2]; }
keel::Vec3 get3(int at) { return {shared[at], shared[at + 1], shared[at + 2]}; }
void put_maybe(const std::optional<keel::Vec3>& v, int at) { shared[at] = v ? 1 : 0; if (v) put3(*v, at + 1); }
std::optional<keel::Vec3> get_maybe(int at) { return shared[at] != 0 ? std::optional<keel::Vec3>(get3(at + 1)) : std::nullopt; }

void read_state(keel::BodyState& s) {
  s.pos = get3(0); s.vel = get3(3);
  s.mode = static_cast<keel::BodyMode>(static_cast<int>(shared[6]));
  s.facing = shared[7]; s.time = shared[8]; s.wall_time = shared[9]; s.rail_s = shared[10]; s.rail_dir = shared[11];
  s.coyote = shared[12]; s.buffer = shared[13]; s.sinking = shared[14]; s.rail = static_cast<int>(shared[15]);
  s.checkpoint = get3(16);
  s.wall = get_maybe(19); s.wall_face = get_maybe(23); s.slope = get_maybe(27);
}
void write_state(const keel::BodyState& s) {
  put3(s.pos, 0); put3(s.vel, 3);
  shared[6] = static_cast<int>(s.mode);
  shared[7] = s.facing; shared[8] = s.time; shared[9] = s.wall_time; shared[10] = s.rail_s; shared[11] = s.rail_dir;
  shared[12] = s.coyote; shared[13] = s.buffer; shared[14] = s.sinking; shared[15] = s.rail;
  put3(s.checkpoint, 16);
  put_maybe(s.wall, 19); put_maybe(s.wall_face, 23); put_maybe(s.slope, 27);
}
keel::Solid solid_at(const double* a, bool wedge) {
  keel::Solid s;
  s.c = {a[0], a[1], a[2]}; s.h = {a[3], a[4], a[5]}; s.yaw = a[6]; s.lo = a[7];
  s.wedge = wedge || a[8] != 0;
  return s;
}
keel::Tuning tuning_at(const double* t) {
  return {t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12], t[13], t[14], t[15], t[16], t[17], t[18], t[19], t[20], t[21], t[22], t[23], t[24]};
}

keel::Vec3 held_p, held_c, held_h;
double held_yaw = 0;
keel::Character* run_body = nullptr;
keel::Vec3 run_spawn{0, 0, 0};
std::vector<double> run_input;
double run_dt = 0;
}  // namespace

KP_EXPORT double* kp_body_shared() { return shared; }

/** boxes and wedges: c, h, yaw, lo, wedge per solid. rail_points: x, y, z, in rails of rail_counts[i] points. */
KP_EXPORT int kp_body_new(const double* boxes, int box_count, const double* wedges, int wedge_count, const int* rail_counts, int rail_count, const double* rail_points, double water_y, double sx, double sy, double sz, const double* tuning) {
  auto world = std::make_shared<keel::CharacterWorld>();
  for (int i = 0; i < box_count; i += 1) world->boxes.push_back(solid_at(boxes + i * 9, false));
  for (int i = 0; i < wedge_count; i += 1) world->wedges.push_back(solid_at(wedges + i * 9, true));
  for (int r = 0; r < rail_count; r += 1) {
    keel::Rail rail;
    for (int i = 0; i < rail_counts[r]; i += 1, rail_points += 3) rail.push_back({rail_points[0], rail_points[1], rail_points[2]});
    world->rails.push_back(std::move(rail));
  }
  world->water_y = water_y;
  bodies.push_back(std::make_unique<keel::Character>(world, keel::Vec3{sx, sy, sz}, tuning_at(tuning)));
  return static_cast<int>(bodies.size()) - 1;
}
KP_EXPORT void kp_body_free(int id) { bodies[static_cast<std::size_t>(id)].reset(); }

/** One step over the state in `shared`, written back there. The events, eight doubles each, are the result. */
KP_EXPORT int kp_body_step(int id) {
  KP_GUARD(
      keel::Character& body = *bodies[static_cast<std::size_t>(id)];
      read_state(body.state);
      const keel::BodyInput input{{shared[32], shared[33]}, shared[34] != 0, shared[35] != 0};
      const keel::BodyState& s = body.step(shared[31], input);
      write_state(s);
      shared[36] = static_cast<double>(s.events.size());
      if (!s.events.empty()) {
        std::vector<double> flat;
        for (const keel::BodyEvent& e : s.events) flat.insert(flat.end(), {static_cast<double>(e.type), e.at[0], e.at[1], e.at[2], e.speed, e.dir[0], e.dir[1], e.dir[2]});
        kp::out(flat);
      })
}

/** For the body made last. input: move x, move z, jump, hold per step. */
KP_EXPORT void kp_run_prepare(const double* input, int steps, double dt, double sx, double sy, double sz) {
  run_body = bodies.back().get();
  run_input.assign(input, input + static_cast<std::size_t>(steps) * 4);
  run_dt = dt;
  run_spawn = {sx, sy, sz};
}
KP_EXPORT double kp_run_repeat(int n) {
  double sum = 0;
  const std::size_t steps = run_input.size() / 4;
  for (int i = 0; i < n; i += 1) {
    run_body->state = {};
    run_body->state.pos = run_spawn;
    run_body->state.checkpoint = run_spawn;
    for (std::size_t k = 0; k < steps; k += 1) {
      const double* in = &run_input[k * 4];
      sum += run_body->step(run_dt, {{in[0], in[1]}, in[2] != 0, in[3] != 0}).pos[1];
    }
  }
  return sum;
}

/** The distance is the result; the normal lands in shared[0..2]. */
KP_EXPORT double kp_box_distance(double px, double py, double pz, double cx, double cy, double cz, double hx, double hy, double hz, double yaw) {
  keel::Solid b;
  b.c = {cx, cy, cz}; b.h = {hx, hy, hz}; b.yaw = yaw;
  const keel::Hit hit = keel::box_distance({px, py, pz}, b);
  put3(hit.n, 0);
  return hit.d;
}
KP_EXPORT void kp_box_prepare(double px, double py, double pz, double cx, double cy, double cz, double hx, double hy, double hz, double yaw) {
  held_p = {px, py, pz}; held_c = {cx, cy, cz}; held_h = {hx, hy, hz}; held_yaw = yaw;
}
KP_EXPORT double kp_box_repeat(int n) {
  keel::Solid b;
  b.c = held_c; b.h = held_h; b.yaw = held_yaw;
  double sum = 0;
  for (int i = 0; i < n; i += 1) {
    keel::Vec3 p = held_p;
    p[0] += i * 1e-9;
    sum += keel::box_distance(p, b).d;
  }
  return sum;
}
