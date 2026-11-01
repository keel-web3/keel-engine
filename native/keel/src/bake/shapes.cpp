// keel/bake's shapes.ts and entity-design.ts, the halves that need no model or rig.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "keel/bake_shapes.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/json.hpp"
#include "keel/rng.hpp"

namespace keel {
namespace {

constexpr double pi = 3.141592653589793;
constexpr std::array<std::string_view, 16> look_roles{"skin", "fur", "furAlt", "hair", "cloth", "clothAlt", "accent", "dark", "blush", "eye", "primary", "secondary", "trim", "detail", "glow", "metal"};

std::string_view part_slot(std::string_view part) {
  static constexpr std::array<std::pair<std::string_view, std::string_view>, 3> renamed{{{"upper", "legUpper"}, {"lower", "legLower"}, {"tail", "tail"}}};
  for (const auto& [from, to] : renamed) if (part == from) return to;
  static constexpr std::array<std::string_view, 24> same{"head", "snout", "nose", "eye", "ear", "innerEar", "hair", "neck", "chest", "hips", "upperArm", "forearm", "hand", "thigh", "shin", "foot", "hood", "pack", "accessory", "antler", "brow", "body", "paw", "collar"};
  for (const std::string_view s : same) if (part == s) return s;
  return "accessory";
}
double r4(double v) { return js_round(v * 1e4) / 1e4; }
double rung(double x) { return x > 0 ? js_round(dpow(size_step, js_round(dlog(x) / dlog(size_step))) * 1e5) / 1e5 : 0; }
V3d dir(const V3d& v) {
  const double l = dhypot(v[0], v[1], v[2]);
  if (!(l > 1e-9)) return {0, 0, 0};
  return {js_round((v[0] / l) * 10) / 10, js_round((v[1] / l) * 10) / 10, js_round((v[2] / l) * 10) / 10};
}
std::string nums(std::span<const double> a, const char* sep) {
  std::string o;
  for (std::size_t i = 0; i < a.size(); i += 1) {
    if (i) o += sep;
    o += json::number_text(a[i]);
  }
  return o;
}
std::vector<RGB> ramp_around(const Oklch& c, int n) {
  const double L = c[0], C = c[1], h = c[2], L0 = js::max(0.12, L - 0.42), L1 = js::min(0.98, L + 0.16), chroma = js::max(C, 0.02), turn = 12;
  std::vector<RGB> out;
  for (int i = 0; i < n; i += 1) {
    const double k = n > 1 ? static_cast<double>(i) / (n - 1) : 0.5;
    out.push_back(oklch(L0 + (L1 - L0) * k, chroma * dsin(pi * (0.15 + 0.7 * k)), h + turn * (k - 0.5)));
  }
  return out;
}

}  // namespace

int body_slot(std::string_view name) {
  for (int i = 0; i < 32; i += 1) if (body_slots[static_cast<std::size_t>(i)] == name) return i;
  return -1;
}
int slot_of_part(std::string_view part) {
  if (part == "tail.tip") return body_slot("tailTip");
  return body_slot(part_slot(part.substr(0, part.find('.'))));
}
int worn_slot_of(std::string_view r) {
  const std::string_view kind = r == "secondary" || r == "clothAlt" ? "worn.secondary"
      : r == "dark" || r == "metal" || r == "eye" || r == "detail" ? "worn.dark"
      : r == "trim" || r == "accent" || r == "glow" || r == "blush" || r == "hair" ? "worn.trim" : "worn.primary";
  return body_slot(kind);
}
int slot_of_role(std::string_view role) {
  for (int i = 0; i < 16; i += 1) if (look_roles[static_cast<std::size_t>(i)] == role) return i;
  return 0;
}

std::string content_hash(std::string_view text) {
  std::uint32_t a = 0x811c9dc5u, b = 0x01000193u ^ 0x9e3779b9u;
  if (text.empty()) return "811c9dc5-60c887d6";  // the TS's second lane is signed until its first character
  for (const char16_t c : utf16_units(text)) {
    a = (a ^ c) * 0x01000193u;
    b = (b ^ c) * 0x0100019du;
  }
  char out[17];
  std::snprintf(out, sizeof out, "%08x%08x", a, b);
  return out;
}

std::vector<ClipSpec> humanoid_bake_clips() { return {{"idle", 6, true}, {"walk", 8, true}, {"run", 8, true}}; }
std::vector<ClipSpec> quadruped_bake_clips() { return {{"idle", 6, true}, {"walk", 8, true}, {"trot", 8, true}, {"gallop", 8, true}}; }
std::vector<ClipSpec> action_bake_clips(bool quadruped) {
  std::vector<ClipSpec> c = quadruped ? quadruped_bake_clips() : humanoid_bake_clips();
  c.push_back({"attack", 8, true});
  return c;
}
const std::map<std::string, int, std::less<>>& entity_materials() {
  static const std::map<std::string, int, std::less<>> table{{"dark", 3}, {"fur", 6}, {"cloth", 7}, {"accent", 8}, {"blush", 9}, {"furAlt", 11}, {"clothAlt", 12}, {"hair", 13}};
  return table;
}

int frame_of(const ClipInfo& info, double dist, double time) {
  const double u = info.cycle > 0 ? dist / info.cycle : time / info.period;
  const double f = std::floor((u - std::floor(u)) * info.frames);
  return f >= info.frames ? info.frames - 1 : static_cast<int>(f);
}

DirectionAxes direction_axes(int direction, int directions, double pitch) {
  const double angle = (static_cast<double>(direction) / directions) * pi * 2;
  const double yaw = -pi - angle;
  const double sy = dsin(yaw), cy = dcos(yaw), sp = dsin(pitch), cp = dcos(pitch);
  const V3d forward{sy * cp, -sp, cy * cp}, right{cy, 0, -sy};
  const V3d up{forward[1] * right[2] - forward[2] * right[1], forward[2] * right[0] - forward[0] * right[2], forward[0] * right[1] - forward[1] * right[0]};
  return {right, up, forward};
}

SocketClass socket_class(const SocketShape& socket, std::string_view plan) {
  SocketClass out;
  out.pos = {0, 0, 0};
  out.size = {rung(socket.size[0]), rung(socket.size[1]), rung(socket.size[2])};
  out.at = dir(socket.at);
  out.out = dir(socket.out);
  out.key = std::string(plan) + ":" + socket.name + ":" + nums(out.size, "x") + ":" + nums(out.at, ",") + ":" + nums(out.out, ",");
  return out;
}

AttributeShapeDesign attribute_shape(std::string_view id, std::string_view slot, const AttributePieces& design) {
  double low = 0;
  for (const AttributeCapsule& c : design.capsules) low = js::min(low, js::min(c.a[1] - c.r, c.b[1] - c.r));
  for (const AttributeBox& b : design.boxes) low = js::min(low, b.c[1] - dhypot(b.h[0], b.h[1], b.h[2]));
  const double lift = -low + 0.002;
  std::vector<std::string> roles;
  const auto role = [&](const std::optional<std::string>& r) {
    const std::string x = r.value_or("primary");
    if (std::find(roles.begin(), roles.end(), x) == roles.end()) roles.push_back(x);
    return slot_of_role(x);
  };
  auto world = std::make_shared<BakeWorld>();
  for (const AttributeCapsule& c : design.capsules) {
    BakeCapsule k;
    k.a = {c.a[0], c.a[1] + lift, c.a[2]};
    k.b = {c.b[0], c.b[1] + lift, c.b[2]};
    k.r = c.r;
    k.mat = role(c.role);
    world->capsules.push_back(k);
  }
  for (const AttributeBox& b : design.boxes) {
    BakeBox k;
    k.c = {b.c[0], b.c[1] + lift, b.c[2]};
    k.h = b.h;
    k.yaw = b.yaw.value_or(0);
    k.mat = role(b.role);
    world->boxes.push_back(k);
  }
  double height = 0, radius = 0;
  std::string text(slot);
  for (const BakeCapsule& c : world->capsules) {
    for (const V3d* p : {&c.a, &c.b}) {
      height = js::max(height, (*p)[1] + c.r);
      radius = js::max(radius, dhypot((*p)[0], (*p)[2]) + c.r);
    }
    const std::array<double, 7> g{r4(c.a[0]), r4(c.a[1]), r4(c.a[2]), r4(c.b[0]), r4(c.b[1]), r4(c.b[2]), r4(c.r)};
    text += "|" + std::to_string(c.mat) + ":" + nums(g, ",");
  }
  for (const BakeBox& b : world->boxes) {
    const double e = dhypot(b.h[0], b.h[1], b.h[2]);
    height = js::max(height, b.c[1] + e);
    radius = js::max(radius, dhypot(b.c[0], b.c[2]) + e);
    const std::array<double, 7> g{r4(b.c[0]), r4(b.c[1]), r4(b.c[2]), r4(b.h[0]), r4(b.h[1]), r4(b.h[2]), r4(b.yaw)};
    text += "|b" + std::to_string(b.mat) + ":" + nums(g, ",");
  }
  AttributeShapeDesign out;
  out.spec.key = "attr:" + std::string(id) + "~" + content_hash(text);
  out.spec.clips = {{"still", 1, false}};
  out.spec.height = js::max(height, 0.01);
  out.spec.radius = js::max(radius, 0.01);
  out.attribute = id;
  out.socket = slot;
  out.lift = lift;
  out.roles = std::move(roles);
  out.split = {0, lift, 0};
  out.world = std::move(world);
  return out;
}

EntityPalette entity_palette(const EntityColours& c, int n) {
  const std::array<std::pair<const char*, std::vector<RGB>>, 8> list{{
      {"dark", ramp_around(c.dark, std::max(3, n - 1))}, {"fur", ramp_around(c.fur, n)}, {"furAlt", ramp_around(c.fur_alt, n)}, {"cloth", ramp_around(c.cloth, n)},
      {"clothAlt", ramp_around(c.cloth_alt, n)}, {"accent", ramp_around(c.accent, n)}, {"blush", ramp_around(c.blush, std::max(3, n - 1))}, {"hair", ramp_around(c.hair, n)}}};
  EntityPalette out;
  for (const auto& [name, r] : list) {
    out.palette.ramps.push_back({name, {static_cast<int>(out.palette.colours.size()), static_cast<int>(r.size())}});
    out.palette.colours.insert(out.palette.colours.end(), r.begin(), r.end());
  }
  out.materials = {{"dark", {}}, {"dark", {}}, {"dark", {}}, {"dark", 0.8}, {"dark", {}}, {"dark", {}}, {"fur", 1.1}, {"cloth", {}}, {"accent", {}}, {"blush", {}}, {"accent", {}}, {"furAlt", 1.1}, {"clothAlt", {}}, {"hair", {}}};
  return out;
}

}  // namespace keel
