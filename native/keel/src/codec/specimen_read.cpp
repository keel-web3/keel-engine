// readSpecimen, ported line for line from packages/bake/src/specimen-read.ts (see keel/specimen_read.hpp). The order of the
// checks is the TypeScript's evaluation order, so the first problem found is the same one, with the same message.
#include "keel/specimen_read.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

namespace keel {

namespace {

[[noreturn]] void refuse(const char* why) { throw SpecimenError(why); }

/** Math.round. */
double js_round(double x) {
  if (!std::isfinite(x) || std::fabs(x) >= 4503599627370496.0) return x;
  double r = std::floor(x);
  if (x - r >= 0.5) r += 1;
  return r;
}

// The TypeScript helpers, by name. (`typeof v === 'number'` always holds here: Program fields are typed.)
double number(double v, double lo, double hi) {
  if (!std::isfinite(v) || v < lo || v > hi) refuse("program number outside bounds");
  return v;
}
V3 vec(const V3& v, bool positive = false) {
  for (double x : v) number(x, positive ? 0.015 : -2, 2);
  return v;
}
V3 vector(const V3& v, double lo, double hi) {
  for (double x : v) number(x, lo, hi);
  return v;
}
int integer(int v, int lo, int hi) {
  number(v, lo, hi);  // (an int is always whole)
  return v;
}
template <class T>
const std::vector<T>& list(const std::vector<T>& v, std::size_t max) {
  if (v.size() > max) refuse("program list exceeds budget");
  return v;
}
// The names readSpecimen accepts, as its own literals spell them (not the schema's lists: the reader decides what the
// compiler runs, and a value the schema gains is refused here until the TypeScript reader accepts it too).
constexpr std::string_view kAnimations[] = {"still", "fire", "flow", "float", "sway", "spark"};
constexpr std::string_view kValues[] = {"pale", "light", "mid", "deep"};
constexpr std::string_view kChromas[] = {"gray", "muted", "rich", "vivid"};
constexpr std::string_view kFinishes[] = {"matte", "wood", "leaf", "water", "glass", "metal", "glow", "vapor"};
constexpr std::string_view kScreens[] = {"bayer2", "bayer4", "hatch", "auto", "stipple", "bayer8", "lines", "diagonal", "halftone", "checker", "weave"};
constexpr std::string_view kPatterns[] = {"none", "grain", "vein", "crack"};
constexpr std::string_view kEasings[] = {"linear", "smooth"};
constexpr std::string_view kEmitters[] = {"ember", "smoke", "rain", "splash", "spark", "dust", "bubble"};
constexpr std::string_view kFlows[] = {"fall", "pour", "jet", "viscous", "molten", "wave"};
constexpr std::string_view kMatter[] = {"liquid", "combustion", "vapor"};

template <std::size_t N>
bool among(std::string_view v, const std::string_view (&choices)[N]) {
  return std::find(std::begin(choices), std::end(choices), v) != std::end(choices);
}
/** choice(v, choices) */
template <class E, std::size_t N>
const Choice<E>& choice(const Choice<E>& v, const std::string_view (&choices)[N]) {
  if (!among(v.name, choices)) refuse("unsupported material or emitter");
  return v;
}

/** /^[a-z][a-z0-9-]{0,23}$/ */
const std::string& joint_name(const std::string& v) {
  bool ok = !v.empty() && v.size() <= 24 && v[0] >= 'a' && v[0] <= 'z';
  for (std::size_t k = 1; ok && k < v.size(); ++k) ok = (v[k] >= 'a' && v[k] <= 'z') || (v[k] >= '0' && v[k] <= '9') || v[k] == '-';
  if (!ok) refuse("invalid joint name");
  return v;
}

/** The next code point of well-formed UTF-8 (anything else counts one byte as one code point). */
std::uint32_t next_cp(std::string_view s, std::size_t& i, std::size_t& len) {
  const auto b0 = static_cast<unsigned char>(s[i]);
  len = b0 < 0x80 ? 1 : (b0 & 0xE0) == 0xC0 ? 2 : (b0 & 0xF0) == 0xE0 ? 3 : (b0 & 0xF8) == 0xF0 ? 4 : 1;
  if (i + len > s.size()) len = 1;
  std::uint32_t cp = len == 1 ? b0 : len == 2 ? (b0 & 0x1F) : len == 3 ? (b0 & 0x0F) : (b0 & 0x07);
  for (std::size_t k = 1; k < len; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
  i += len;
  return cp;
}

/** JavaScript's WhiteSpace and LineTerminator: what trim() removes. */
bool js_space(std::uint32_t c) {
  return c == 0x09 || c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D || c == 0x20 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

/** label(v, max): a non-blank one-line string of at most `max` UTF-16 units, trimmed. */
std::string label(const std::string& v, std::size_t max) {
  const bool control = std::any_of(v.begin(), v.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; });
  const std::string t = js_trim(v);
  if (t.empty() || js_length(v) > max || control) refuse("invalid label");
  return t;
}

/** An entry's detail tier, 0..2: kept only when above 0, so a program without tiers reads back without them. */
std::optional<int> tier_of(const std::optional<int>& v) {
  const int d = integer(v.value_or(0), 0, 2);
  return d ? std::optional<int>(d) : std::nullopt;
}
/** An entry the detail-0 object draws: no tier, or 0 (a tier that isn't one is refused where the entry is read). */
bool at_zero(const std::optional<int>& d) { return d.value_or(0) == 0; }
/** The detail-0 object keeps the cartridge's limits: at most `max` of a list's untiered entries. */
template <class T, class F>
const std::vector<T>& level0(const std::vector<T>& v, std::size_t max, F&& at) {
  if (static_cast<std::size_t>(std::count_if(v.begin(), v.end(), at)) > max) refuse("program list exceeds budget");
  return v;
}
template <class T>
const std::vector<T>& level0(const std::vector<T>& v, std::size_t max) {
  return level0(v, max, [](const T& e) { return at_zero(e.detail); });
}

Part read_part(const Part& p) {
  Part out;
  const int tone = integer(p.tone.value_or(0), 0, 2), material = integer(p.material.value_or(0), 0, 3);
  const std::string joint = joint_name(p.joint.value_or("root"));
  out.detail = tier_of(p.detail);
  out.kind = p.kind;
  if (p.kind == PartKind::capsule) {
    out.a = vec(p.a);
    out.b = vec(p.b);
    out.r = number(p.r, 0.015, 1.5);
  } else if (p.kind == PartKind::box || p.kind == PartKind::wedge) {
    out.c = vec(p.c);
    out.h = vec(p.h, true);
    out.yaw = number(p.yaw, -6.284, 6.284);
    out.lo = number(p.lo, 0, 1);
  } else {
    refuse("unknown primitive");
  }
  out.tone = tone;
  out.material = material;
  out.joint = joint;
  return out;
}

}  // namespace

std::size_t js_length(std::string_view s) {
  std::size_t n = 0;
  for (std::size_t i = 0, len = 0; i < s.size();) n += next_cp(s, i, len) >= 0x10000 ? 2 : 1;
  return n;
}

std::string js_trim(std::string_view s) {
  std::size_t start = 0, end = s.size();
  for (std::size_t i = 0, len = 0; i < s.size();) {
    if (!js_space(next_cp(s, i, len))) break;
    start = i;
  }
  // (From the end: step back over continuation bytes to each code point's start.)
  while (end > start) {
    std::size_t b = end - 1;
    while (b > start && (static_cast<unsigned char>(s[b]) & 0xC0) == 0x80) --b;
    std::size_t i = b, len = 0;
    if (!js_space(next_cp(s, i, len)) || i != end) break;
    end = b;
  }
  return std::string(s.substr(start, end - start));
}

Program read_specimen(const Program& o) {
  // (Two budgets: the detail-0 object keeps the cartridge's limits -- so a program without tiers reads as it always did -- and
  // the whole program has 64 parts and expanded parts, 8 patterns, 16 joints and tracks, 8 emitters, 4 dynamics.)
  if ((o.version != 1 && o.version != 2) || o.parts.empty() || o.parts.size() > 64 ||
      std::count_if(o.parts.begin(), o.parts.end(), [](const Part& p) { return at_zero(p.detail); }) > 24)
    refuse("unsupported program or part budget");
  std::vector<Part> parts;
  parts.reserve(o.parts.size());
  for (const Part& raw : o.parts) parts.push_back(read_part(raw));

  std::vector<Pattern> patterns;
  if (o.patterns)
    for (const Pattern& raw : level0(list(*o.patterns, 8), 4, [](const Pattern& p) { return at_zero(p.detail) && at_zero(p.part.detail); })) {
      Pattern p;
      p.part = read_part(raw.part);
      if (p.part.joint != "root") refuse("patterns require a rigid root attachment; moving reflected joints are explicit");
      p.detail = tier_of(raw.detail);
      p.kind = raw.kind;
      if (raw.kind == RepeatKind::mirror) {
        p.axis = integer(raw.axis, 0, 2);
      } else if (raw.kind == RepeatKind::line) {
        p.count = integer(raw.count, 1, 12);
        p.step = vec(raw.step);
      } else if (raw.kind == RepeatKind::ring) {
        p.count = integer(raw.count, 1, 12);
        p.center = vec(raw.center);
      } else {
        refuse("unsupported primitive pattern");
      }
      patterns.push_back(std::move(p));
    }

  std::size_t zero = static_cast<std::size_t>(std::count_if(parts.begin(), parts.end(), [](const Part& p) { return !p.detail; }));
  for (const Pattern& p : patterns)
    if (!p.detail && !p.part.detail) zero += expand_pattern(p).size();
  if (zero == 0) refuse("detail 0 needs a part");
  if (zero > 24) refuse("expanded specimen part budget 1..24");
  const std::vector<Part> expanded = specimen_parts(parts, &patterns);
  // Reuse the geometry bounds on every expanded copy.
  for (const Part& p : expanded) {
    if (p.kind == PartKind::capsule) {
      vec(p.a);
      vec(p.b);
    } else {
      vec(p.c);
      vec(p.h, true);
    }
  }
  if (o.animation && !among(o.animation->name, kAnimations)) refuse("unknown animation");
  std::optional<Color> color;
  if (o.color) color = Color{choice(o.color->value, kValues), choice(o.color->chroma, kChromas)};

  Program out;
  out.version = o.version;
  out.hue = number(o.hue, 0, 360);
  out.variation = number(o.variation, 0, o.version == 2 ? .08 : .16);
  if (o.displayScale) out.displayScale = number(*o.displayScale, .84, 1);
  if (o.displayLift) out.displayLift = number(*o.displayLift, 0, .4);
  out.color = color;
  out.parts = parts;
  if (!patterns.empty()) out.patterns = patterns;
  if (o.version == 1) {
    out.animation = o.animation;
    return out;
  }

  if (!o.materials) refuse("program list exceeds budget");
  std::vector<Material> materials;
  for (const Material& m : list(*o.materials, 4)) materials.push_back({choice(m.finish, kFinishes), choice(m.screen, kScreens), choice(m.pattern, kPatterns)});
  if (materials.empty()) refuse("material slot required");

  std::set<std::string> names{"root"};
  std::vector<Joint> joints;
  // Joints belong to every level: 8, as on the cartridge, unless some entry has a tier above 0.
  bool tiered = std::any_of(o.parts.begin(), o.parts.end(), [](const Part& p) { return !at_zero(p.detail); });
  if (o.patterns)
    for (const Pattern& p : *o.patterns) tiered = tiered || !at_zero(p.detail) || !at_zero(p.part.detail);
  if (o.motion)
    for (const Track& t : o.motion->tracks) tiered = tiered || !at_zero(t.detail);
  if (o.emitters)
    for (const Emitter& e : *o.emitters) tiered = tiered || !at_zero(e.detail);
  if (o.dynamics)
    for (const Dynamic& d : *o.dynamics) tiered = tiered || !at_zero(d.detail);
  if (o.joints)
    for (const Joint& j : list(*o.joints, tiered ? 16 : 8)) {
      const std::string& name = joint_name(j.name);
      const std::string& parent = joint_name(j.parent);
      if (names.count(name) || !names.count(parent)) refuse("joints require unique names and preceding parents");
      names.insert(name);
      joints.push_back({name, parent, vec(j.pivot)});
    }
  for (const Part& part : expanded)
    if (!names.count(*part.joint) || static_cast<std::size_t>(*part.material) >= materials.size()) refuse("unknown joint or material on part");

  if (!o.motion) refuse("expected object");
  const Motion& m = *o.motion;
  const double period = number(m.period, .8, 3.2);
  if (std::fabs(period / .8 - js_round(period / .8)) > 1e-6) refuse("period must be .8, 1.6, 2.4 or 3.2 seconds");

  std::set<std::string> used;
  std::vector<Track> tracks;
  for (const Track& t : level0(list(m.tracks, 16), 8)) {
    const std::string& joint = joint_name(t.joint);
    if (joint == "root" || !names.count(joint) || used.count(joint)) refuse("track must target a unique attached joint");
    used.insert(joint);
    std::vector<PoseKey> keys;
    for (const PoseKey& k : list(t.keys, 8)) keys.push_back({number(k.at, 0, 1), vector(k.rot, -12.567, 12.567), vector(k.off, -.5, .5)});
    bool ordered = keys.size() >= 2 && keys.front().at == 0 && keys.back().at == 1;
    for (std::size_t i = 1; ordered && i < keys.size(); ++i) ordered = !(keys[i].at <= keys[i - 1].at);
    if (!ordered) refuse("ordered pose keys must span 0 to 1");
    // Rotations may differ by whole turns; translations must close exactly.
    const PoseKey &first = keys.front(), &last = keys.back();
    bool open = false;
    for (std::size_t i = 0; i < 3 && !open; ++i) open = std::fabs(first.off[i] - last.off[i]) > 1e-6;
    for (std::size_t i = 0; i < 3 && !open; ++i) {
      const double turns = (last.rot[i] - first.rot[i]) / (std::numbers::pi * 2);
      open = std::fabs(turns - js_round(turns)) > 1e-4;
    }
    if (open) refuse("motion must form a closed loop");
    if (t.easing == Easing::linear) {
      const PoseKey &next = keys[1], &previous = keys[keys.size() - 2];
      for (V3 PoseKey::*vector : {&PoseKey::rot, &PoseKey::off})
        for (std::size_t i = 0; i < 3; ++i)
          if (std::fabs(((next.*vector)[i] - (first.*vector)[i]) / (next.at - first.at) - ((last.*vector)[i] - (previous.*vector)[i]) / (last.at - previous.at)) > .02)
            refuse("linear loop must preserve its velocity at the join");
    }
    const std::optional<int> detail = tier_of(t.detail);
    const Easing easing = t.easing.value_or(Easing::smooth);
    if (!among(name_of(easing), kEasings)) refuse("unsupported material or emitter");
    tracks.push_back({joint, std::move(keys), easing, detail});
  }

  std::vector<Emitter> emitters;
  if (o.emitters)
    for (const Emitter& e : level0(list(*o.emitters, 8), 4)) {
      const std::string& joint = joint_name(e.joint);
      if (!names.count(joint)) refuse("unknown emitter joint");
      Emitter x;
      x.kind = choice(e.kind, kEmitters);
      x.joint = joint;
      x.at = vec(e.at);
      x.velocity = vector(e.velocity, -1.5, 1.5);
      x.count = integer(e.count, 1, 3);
      x.spread = number(e.spread, 0, .4);
      x.detail = tier_of(e.detail);
      emitters.push_back(std::move(x));
    }

  std::vector<Dynamic> dynamics;
  if (o.dynamics)
    for (const Dynamic& d : level0(list(*o.dynamics, 4), 2)) {
      const std::string& joint = joint_name(d.joint);
      const int material = integer(d.material, 0, 3);
      if (!names.count(joint) || static_cast<std::size_t>(material) >= materials.size()) refuse("unknown dynamic matter attachment or material");
      std::optional<Choice<Flow>> flow;
      if (d.flow) flow = choice(*d.flow, kFlows);
      std::optional<std::vector<V3>> path;
      if (d.path) {
        path.emplace();
        for (const V3& p : list(*d.path, 6)) path->push_back(vec(p));
      }
      if (flow && d.kind.name != "liquid") refuse("flow requires liquid matter");
      if (path && path->size() < 2) refuse("flow path needs 2..6 points");
      Dynamic x;
      x.kind = choice(d.kind, kMatter);
      x.joint = joint;
      x.at = vec(d.at);
      x.size = number(d.size, .15, 1);
      x.material = material;
      x.flow = flow;
      x.path = std::move(path);
      x.detail = tier_of(d.detail);
      dynamics.push_back(std::move(x));
    }

  out.materials = materials;
  out.joints = std::move(joints);
  out.dynamics = std::move(dynamics);
  out.motion = Motion{label(m.action, 160), period, std::move(tracks)};
  out.emitters = std::move(emitters);
  return out;
}

}  // namespace keel
