// The op behind the elevation suite: vectors/tools/elevation-ops.ts, op for op.
#include <cstdint>
#include <span>

#include "keel/elevation.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using json::Value;

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::vector<double> numbers(const Value& v) {
  std::vector<double> out;
  for (const Value& x : v.as_array()) out.push_back(x.as_number());
  return out;
}
double at(const Value& v, std::size_t i) { return v[i].as_number(); }

Tokens build(const Tokens& in, bool saved) {
  const Value c = json::parse(s_of(in.at(0)));
  const std::vector<double> ga = numbers(c["grid"]);
  HeightGrid g = create_grid(ga[0], ga[1], ga[2], static_cast<int>(ga[3]), static_cast<int>(ga[4]), ga[5]);
  const Value& hills = c["hills"];
  HillOptions o;
  o.amplitude = hills["amplitude"].as_number();
  if (const Value* x = hills.find("scale")) o.scale = x->as_number();
  if (const Value* x = hills.find("octaves")) o.octaves = static_cast<int>(x->as_number());
  const Value& seed = hills["seed"];
  HillSteps steps(g, seed.is_string() ? seed_int(seed.as_string()) : static_cast<int>(seed.as_number()), o, static_cast<long long>(hills["slice"].as_number()));
  while (steps.step()) {
  }
  LockGrid lock;
  const bool locked = c.find("lock") != nullptr;
  if (locked) lock = lock_grid(g);
  std::vector<double> made;
  if (const Value* shapes = c.find("shapes")) {
    for (const Value& p : shapes->as_array()) {
      const std::string kind = p["kind"].as_string();
      LevelOptions level;
      level.blend = p["blend"].as_number();
      level.lock = locked ? &lock : nullptr;
      if (const Value* h = p.find("height")) level.height = h->as_number();
      if (kind == "disc") {
        made.push_back(level_disc(g, p["x"].as_number(), p["z"].as_number(), p["r"].as_number(), level));
      } else if (kind == "rect") {
        made.push_back(level_rect(g, p["x"].as_number(), p["z"].as_number(), p["width"].as_number(), p["depth"].as_number(), p["yaw"].as_number(), level));
      } else {
        CorridorOptions k;
        k.half = p["half"].as_number();
        k.blend = level.blend;
        k.max_grade = p["maxGrade"].as_number();
        if (const Value* x = p.find("smoothing")) k.smoothing = x->as_number();
        const Value& ends = p["ends"];
        if (!ends[std::size_t{0}].is_null()) k.end_a = at(ends, 0);
        if (!ends[std::size_t{1}].is_null()) k.end_b = at(ends, 1);
        if (const Value* x = p.find("endFlat")) k.end_flat = {at(*x, 0), at(*x, 1)};
        k.lock = level.lock;
        const CorridorProfile line = grade_corridor(g, numbers(p["xs"]), numbers(p["zs"]), k);
        made.insert(made.end(), line.s.begin(), line.s.end());
        made.insert(made.end(), line.y.begin(), line.y.end());
      }
    }
  }
  if (saved) g = load_grid(save_grid(g));
  const Elevation e = elevation_of(g);
  std::vector<double> probes, rays, boxes;
  for (const Value& p : c["probes"].as_array()) {
    const double x = at(p, 0), z = at(p, 1);
    const auto n = e.normal_at(x, z);
    probes.insert(probes.end(), {e.height_at(x, z), n[0], n[1], n[2]});
  }
  for (const Value& r : c["rays"].as_array()) rays.push_back(raycast(e, at(r, 0), at(r, 1), at(r, 2), at(r, 3), at(r, 4), at(r, 5), at(r, 6), at(r, 7)));
  for (const Value& b : c["boxes"].as_array()) {
    const auto r = range_under(g, at(b, 0), at(b, 1), at(b, 2), at(b, 3), at(b, 4), at(b, 5));
    boxes.insert(boxes.end(), r.begin(), r.end());
  }
  return {sha(g.data), sha(lock), d(e.min), d(e.max), d(e.slope), sha(made), sha(probes), sha(rays), sha(boxes)};
}

}  // namespace

void add_elevation_ops(Table& t) {
  t["elevation.build"] = [](const Tokens& in) { return build(in, false); };
  t["elevation.saved"] = [](const Tokens& in) { return build(in, true); };
}

}  // namespace keel::vectors
