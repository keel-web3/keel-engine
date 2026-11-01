// keel/matter.hpp: specimen-matter.ts matterFrame, branch for branch and in the TypeScript's operation order (Math.* -> keel::jsmath,
// V8's own to the bit; Math.hypot -> dhypot; JavaScript's % on doubles -> std::fmod). Values that pass through the TypeScript's Float32Arrays (look
// meshes edited in place, volume data) pass through float here at the same points.
#include "keel/matter.hpp"

#include <algorithm>
#include <cmath>

#include "keel/curl.hpp"
#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"
#include "keel/particles.hpp"
#include "keel/rng.hpp"
#include "keel/js_math.hpp"

namespace keel {

bool VolumeInstances::push(double x, double y, double z, double radius, double kind, double seed, double age, double ramp_base, double ramp_len, double light) {
  if (count >= capacity) return false;
  for (double v : {x, y, z, radius, kind, seed, age, ramp_base, ramp_len, light}) data.push_back(static_cast<float>(v));
  count += 1;
  return true;
}

namespace {

using D3 = std::array<double, 3>;
using js::max;
using js::min;
double jmod(double a, double b) { return std::fmod(a, b); }

BakeCapsule capsule(const D3& a, const D3& b, double r, int mat) { return BakeCapsule{a, b, r, mat}; }

LookMesh mesh_of(std::vector<BakeBox> boxes, std::vector<BakeCapsule> capsules, int around, int rings) {
  BakeWorld w;
  w.boxes = std::move(boxes);
  w.capsules = std::move(capsules);
  LookMeshOptions o;
  o.around = around;
  o.rings = rings;
  return look_mesh(w, o);
}

}  // namespace

MatterFrame matter_frame(const Dynamic& node, std::string_view seed, double time, double period) {
  const D3 at = node.at;
  const double s = node.size;
  MatterFrame out;
  auto world = [&](const D3& p) { return D3{at[0] + p[0] * s, at[1] + p[1] * s, at[2] + p[2] * s}; };
  const int mat = node.material * 3;
  const bool liquid = node.kind == DynamicKind::liquid;
  const std::optional<Flow> flow = node.flow;

  if (liquid && (flow == Flow::viscous || flow == Flow::molten)) {
    const double phase = jmod(jmod(time / period, 1) + 1, 1);
    const std::vector<D3> path = node.path ? *node.path : std::vector<D3>{{-.35, .2, -.1}, {-.1, .05, 0}, {.1, -.12, .1}, {.35, -.3, .2}};
    const double count = static_cast<double>(path.size());
    auto sample = [&](double u) {
      const double a = min(count - 1.000001, max(0, u) * (count - 1));
      const double i = std::floor(a), f = a - i;
      const D3& p0 = path[static_cast<std::size_t>(i)];
      const D3& p1 = path[static_cast<std::size_t>(i) + 1];
      return D3{p0[0] + (p1[0] - p0[0]) * f, p0[1] + (p1[1] - p0[1]) * f, p0[2] + (p1[2] - p0[2]) * f};
    };
    std::vector<BakeCapsule> capsules;
    // Continuous downhill channel with advected bulges, rather than falling water.
    for (int i = 0; i < 20; ++i) {
      const double u = i / 20.0, q = (u - phase) * kPi * 4, r = .075 + .016 * jsmath::sin(q);
      capsules.push_back(capsule(world(sample(u)), world(sample((i + 1) / 20.0)), r * s, mat));
    }
    out.meshes.push_back(mesh_of({}, std::move(capsules), 8, 2));
    std::vector<BakeBox> plates;
    std::vector<BakeCapsule> seams;
    for (int i = 0; i < 7; ++i) {
      const double u = jmod(i / 7.0 + phase, 1), fade = jsmath::sin(kPi * u);
      const D3 p = sample(u), next = sample(min(1, u + .07));
      const double yaw = jsmath::atan2(next[0] - p[0], next[2] - p[2]);
      if (flow == Flow::molten) {
        BakeBox b;
        b.c = world({p[0], p[1] + .047, p[2]});
        b.h = {.052 * s * fade, .013 * s * fade, .083 * s * fade};
        b.yaw = yaw;
        b.lo = 0;
        b.mat = mat + 1;
        plates.push_back(b);
      }
      seams.push_back(capsule(world({p[0] - .025, p[1] + .058, p[2]}), world({next[0] - .025, next[1] + .058, next[2]}), max(.001, .012 * s * fade), mat + 2));
    }
    out.meshes.push_back(mesh_of(std::move(plates), std::move(seams), 6, 1));
  } else if (liquid && (flow == Flow::pour || flow == Flow::jet)) {
    // A continuous stream with bulges travelling down it, staggered splash crowns where it lands and ripple rings crossing the pool.
    const double phase = jmod(jmod(time / period, 1) + 1, 1);
    const bool has_path = node.path && !node.path->empty();
    const double top = has_path ? (*node.path)[0][1] : .95, x0 = has_path ? (*node.path)[0][0] : 0, z0 = has_path ? (*node.path)[0][2] : 0;
    const double radius = .48 * s;
    const D3 center = world({0, 0, 0});
    LookMesh pool = mesh_of({}, {capsule(center, center, radius, mat)}, 24, 6);
    for (std::size_t i = 0; i < pool.positions.size(); i += 3) {
      const bool upper = pool.positions[i + 1] >= center[1];
      pool.positions[i + 1] = static_cast<float>(center[1] + (pool.positions[i + 1] - center[1]) * .14);
      if (upper) {
        pool.normals[i] = 0;
        pool.normals[i + 1] = 1;
        pool.normals[i + 2] = 0;
      }
    }
    out.meshes.push_back(std::move(pool));
    std::vector<BakeCapsule> capsules;
    // pour: bulges travel down to the pool; jet: up from the vent, and the spray falls back from the top.
    const bool jet = flow == Flow::jet;
    const double up = jet ? -1 : 1;
    const int n = 12;
    auto y = [&](double t) { return top + (.05 - top) * t; };
    auto bulge = [&](double t) { return .075 + .025 * jsmath::sin((t * 3 - up * phase) * kPi * 2) * (jet ? .6 + .4 * t : 1); };
    auto xs = [&](double t) { return x0 * (1 - t); };
    for (int i = 0; i < n; ++i) {
      const double u = static_cast<double>(i) / n, v = static_cast<double>(i + 1) / n;
      capsules.push_back(capsule(world({xs(u), y(u), z0 * (1 - u)}), world({xs(v), y(v), z0 * (1 - v)}), bulge((u + v) / 2) * s, mat));
    }
    if (jet)
      for (int k = 0; k < 8; ++k) {
        const double age = jmod(phase + k / 8.0, 1) * period, a = k * 2.4;
        const MotionSample m = motion_at({x0, top, z0}, {jsmath::cos(a) * .3, .25, jsmath::sin(a) * .3}, {0, 0, 0}, 0, 0, 1.6, age * .6, 10);
        if (m.p[1] < .05) continue;
        const D3 p = world(m.p);
        const double f = 1 - age / period;
        capsules.push_back(capsule(p, p, max(.012, .04 * f) * s, mat + 2));
      }
    for (int crown = 0; crown < 2; ++crown) {
      const double age = jmod(phase + crown * .5, 1) * period * .5, u = age / (period * .5);
      for (int k = 0; k < 5; ++k) {
        const double a = k * kPi * 2 / 5 + crown * .6;
        const MotionSample m = motion_at({0, .03, 0}, {jsmath::cos(a) * .38, .55, jsmath::sin(a) * .38}, {0, 0, 0}, 0, 0, 2.2, age, 10);
        if (m.p[1] < .03) continue;
        const D3 p = world(m.p);
        capsules.push_back(capsule(p, p, max(.012, .03 * (1 - u)) * s, mat + 2));
      }
      const double ring = .1 + u * .34;
      for (int k = 0; k < 14; ++k) {
        const double a = k * kPi / 7, b = (k + 1) * kPi / 7;
        capsules.push_back(capsule(world({jsmath::cos(a) * ring, .04, jsmath::sin(a) * ring}), world({jsmath::cos(b) * ring, .04, jsmath::sin(b) * ring}), .016 * s * (1 - u * .6), mat + 2));
      }
    }
    out.meshes.push_back(mesh_of({}, std::move(capsules), 8, 2));
    out.points.push_back(world({0, top + .1, 0}));
  } else if (liquid && flow == Flow::wave) {
    const double phase = time / period;
    std::vector<BakeCapsule> segments;
    for (int row = 0; row < 5; ++row)
      for (int i = 0; i < 18; ++i) {
        const double x = -.55 + i / 18.0 * 1.1, z = -.32 + row * .16;
        auto height = [&](double q) { return .08 + .095 * jsmath::sin((q * 1.5 - phase) * kPi * 2) + .02 * jsmath::sin(z * 5 + phase * kPi * 2); };
        segments.push_back(capsule(world({x, height(x), z}), world({x + 1.1 / 18, height(x + 1.1 / 18), z}), .082 * s, row == 2 ? mat + 2 : mat));
      }
    out.meshes.push_back(mesh_of({}, std::move(segments), 6, 1));
  } else if (liquid) {
    const double cycle = period, drop_age = jmod(jmod(time, cycle) + cycle, cycle), flight = cycle * .75;
    // Impact happens at the end of the fall. Its splash and wave continue across the loop join.
    const double age = jmod(drop_age - flight + cycle, cycle), u = age / cycle;
    // Stationary edge, a physically localized travelling ring on the upper fluid surface.
    const double radius = .48 * s;
    const D3 center = world({0, 0, 0});
    LookMesh pool = mesh_of({}, {capsule(center, center, radius, mat)}, 24, 6);
    for (std::size_t i = 0; i < pool.positions.size(); i += 3) {
      const double x = pool.positions[i] - center[0], z = pool.positions[i + 2] - center[2], r = dhypot(x, z) / s;
      const bool upper = pool.positions[i + 1] >= center[1];
      const double front = .08 + u * .48;
      const double q = (r - front) / .065, h = upper ? .055 * jsmath::exp(-q * q) * (1 - u) : 0;
      pool.positions[i + 1] = static_cast<float>(center[1] + (pool.positions[i + 1] - center[1]) * .12 + h * s);
      if (upper) {
        const double dh = -q / .065 * .11 * jsmath::exp(-q * q) * (1 - u), nx = r > 0 ? -dh * x / (r * s) : 0, nz = r > 0 ? -dh * z / (r * s) : 0,
                     nn = dhypot(nx, 1, nz);
        pool.normals[i] = static_cast<float>(nx / nn);
        pool.normals[i + 1] = static_cast<float>(1 / nn);
        pool.normals[i + 2] = static_cast<float>(nz / nn);
      }
    }
    out.meshes.push_back(std::move(pool));
    std::vector<BakeCapsule> capsules;
    // The next falling packet of water, accelerated by the same ballistic solver as particles.
    const MotionSample position = motion_at({0, .80, 0}, {0, -.12, 0}, {0, 0, 0}, 0, 0, 1.6 / (flight * flight) - .24 / flight, drop_age, 10);
    if (drop_age < flight) {
      const double birth = min(1, drop_age / (cycle * .12));
      const D3 drop = world({position.p[0], max(.03, position.p[1]), position.p[2]});
      const D3 tip = world({0, max(.03, position.p[1]) + (.06 + drop_age / cycle * .09) * birth, 0});
      capsules.push_back(capsule(drop, tip, max(.002, .085 * birth) * s, mat));
    }
    // An impact crown breaks into separate droplets, each following its own ballistic arc.
    if (age < .72)
      for (int k = 0; k < 6; ++k) {
        const double a = k * kPi / 3;
        const MotionSample m = motion_at({0, .025, 0}, {jsmath::cos(a) * .45, .65, jsmath::sin(a) * .45}, {0, 0, 0}, 0, 0, 1.8, age, 10);
        if (m.p[1] < .025) continue;
        const D3 p = world(m.p);
        capsules.push_back(capsule(age < .22 ? world({jsmath::cos(a) * .045, .02, jsmath::sin(a) * .045}) : p, p, max(.015, .035 * (1 - u)) * s, mat + 2));
      }
    // White crest of the wave travels away from the impact, rather than moving the whole puddle.
    const double ring = .08 + u * .48;
    if (u < .88)
      for (int k = 0; k < 16; ++k) {
        const double a = k * kPi / 8, b = (k + 1) * kPi / 8;
        capsules.push_back(capsule(world({jsmath::cos(a) * ring, .045, jsmath::sin(a) * ring}), world({jsmath::cos(b) * ring, .045, jsmath::sin(b) * ring}), .018 * s * (1 - u * .7), mat + 2));
      }
    out.meshes.push_back(mesh_of({}, std::move(capsules), 8, 2));
  } else {
    // Each plume is born, advected by KEEL physics, then consumed/expanded by its age.
    const int births = 11;
    const bool fire = node.kind == DynamicKind::combustion;
    const Roll roll(normalize_seed(seed));
    for (int birth = 0; birth < births; ++birth) {
      const double age = jmod(time / period - static_cast<double>(birth) / births + 1, 1) * period;
      const double life = period * (fire ? .44 : .74);
      if (age >= life) continue;
      Stream S(roll, 90 + static_cast<std::uint32_t>(birth));
      const double x = S.between(-.19, .19), z = S.between(-.1, .1);
      Recipe recipe;
      recipe.life = {life, life};
      recipe.speed = {.01, .04};
      recipe.up = {(fire ? .6 : .43) * s, (fire ? .85 : .56) * s};
      recipe.gravity = (fire ? -.16 : -.06) * s;
      recipe.drag = .5;
      recipe.size = {fire ? .24 : .2, fire ? .35 : .29};
      recipe.light = {1, 1};
      recipe.fade = .1;
      recipe.ramp = fire ? "fire" : "smoke";
      Particles pool(1, recipe);
      EmitOptions eo;
      eo.count = 1;
      eo.spread = .12;
      pool.emit(world({x, 0, z}), S, eo);
      for (double t = 0; t < age - 1e-9;) {
        const double dt = min(1.0 / 120, age - t);
        pool.step(dt);
        t += dt;
      }
      if (pool.count() == 0) continue;
      const ParticleState& state = pool.save()[0];
      const double q = age / life;
      const auto fl = curl_noise(x * 3 + birth * .31, age * 2, z * 3, age);
      const double envelope = min(1, q / .16, (1 - q) / .18);
      const D3 p{state.p[0] + fl[0] * .11 * s, state.p[1] + 0, state.p[2] + fl[2] * .1 * s};
      const double r = max(.002, state.size * s * (fire ? 1 - q * .45 : 1 + q * .9) * envelope);
      out.volumes.push(p[0], p[1], p[2], r, static_cast<double>(fire ? VolumeKind::fire : VolumeKind::smoke), birth * 1.317, q, 0, 4, 1);
      out.points.push_back({p[0] - r, p[1] - r, p[2] - r});
      out.points.push_back({p[0] + r, p[1] + r * 1.8, p[2] + r});
      // Combustion products detach from the hot upper tongue and continue upward as cooling smoke.
      if (fire && q > .35) {
        const D3 smoke = world({x + fl[0] * .15, .6 + q * .6, z});
        const double fade = min(1, (q - .35) / .16, (1 - q) / .18);
        const double sr = max(.002, .12 * s * (.6 + q) * fade);
        out.volumes.push(smoke[0], smoke[1], smoke[2], sr, static_cast<double>(VolumeKind::smoke), birth * 2.13, (q - .35) / .65, 0, 4, .6 * fade);
        out.points.push_back({smoke[0] - sr * 2, smoke[1] - sr, smoke[2] - sr * 2});
        out.points.push_back({smoke[0] + sr * 2, smoke[1] + sr * 2, smoke[2] + sr * 2});
      }
    }
  }
  return out;
}

}  // namespace keel
