// A placed thing's transform (EU1): its "rot", "scale" and "parent", and the world transform they make. One source: the
// compiler runs it for `level check` and `level edit`, and a build that carries transforms (a play build of a level game,
// or any build whose level has one) carries the same text, kLevelXformCpp, beside level_start. level_xform_ts.cpp has its
// TS twin, which the suite holds to this one value for value.
//
// It's a template over the JSON type, LJ in the compiler and mol::Json in a build: both have kind, text (a number as
// spelled), items and fields. Every number is a 64-bit integer, so C++ and TS (BigInt) make the same bits:
//   a spot and a scale count ten-thousandths (kSpot), an angle thousandths of a degree (kTurn),
//   sin and cos are 2^30ths (kQ), from a fixed 12-term series after folding the angle to 0..45 degrees,
//   and every division rounds half away from zero (rdiv).
// The world transform of a thing with a parent: at = parent.at + Ryaw(parent.yaw) * (parent.scale.x * at.x,
// parent.scale.z * at.y), yaw = parent.yaw + yaw, pitch and roll its own, scale = parent.scale * scale per axis. On the
// map, yaw 90 turns +x onto +y. A thing with no parent is its own world.
#pragma once
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#define MOLTEN_LEVEL_XFORM(...) \
  __VA_ARGS__                   \
  inline constexpr const char* kLevelXformCpp = #__VA_ARGS__;

namespace molten {

MOLTEN_LEVEL_XFORM(
namespace mol_xform {

typedef long long i64;
inline constexpr i64 kSpot = 10000;
inline constexpr i64 kTurn = 1000;
inline constexpr i64 kQ = 1073741824;
inline constexpr i64 kPi = 3373259426;
inline constexpr i64 kFar = 2147483647;
inline constexpr i64 kMostTurn = 360000;
inline constexpr i64 kLeastScale = 10;
inline constexpr i64 kMostScale = 10000000;

inline i64 rdiv(i64 a, i64 b) { return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b); }
inline i64 mag(i64 a) { return a < 0 ? -a : a; }

struct Xf {
  i64 x = 0, y = 0;
  i64 yaw = 0, pitch = 0, roll = 0;
  i64 sx = kSpot, sy = kSpot, sz = kSpot;
};

inline bool units(const std::string& t, i64 unit, i64& out, bool* exact) {
  int places = unit == kSpot ? 4 : 3;
  size_t i = 0;
  bool neg = false;
  if (i < t.size() && (t[i] == '-' || t[i] == '+')) neg = t[i] == '-', i += 1;
  std::string digits;
  int exp = 0;
  bool dot = false;
  for (; i < t.size(); i += 1) {
    const char c = t[i];
    if (c >= '0' && c <= '9') {
      digits += c;
      if (dot) exp -= 1;
    } else if (c == '.' && !dot) {
      dot = true;
    } else {
      break;
    }
  }
  if (digits.empty()) return false;
  if (i < t.size()) {
    if (t[i] != 'e' && t[i] != 'E') return false;
    i += 1;
    bool eneg = false;
    if (i < t.size() && (t[i] == '-' || t[i] == '+')) eneg = t[i] == '-', i += 1;
    int e = 0;
    bool any = false;
    for (; i < t.size() && t[i] >= '0' && t[i] <= '9'; i += 1) {
      if (e < 100000) e = e * 10 + (t[i] - '0');
      any = true;
    }
    if (!any || i != t.size()) return false;
    exp += eneg ? -e : e;
  }
  size_t lead = 0;
  while (lead < digits.size() && digits[lead] == '0') lead += 1;
  digits = digits.substr(lead);
  if (exact != nullptr) *exact = true;
  if (digits.empty()) {
    out = 0;
    return true;
  }
  const i64 shift = i64(exp) + places;
  i64 v = 0;
  if (shift >= 0) {
    if (i64(digits.size()) + shift > 15) return false;
    for (char c : digits) v = v * 10 + (c - '0');
    for (i64 k = 0; k < shift; k += 1) v *= 10;
  } else {
    const i64 keep = i64(digits.size()) + shift;
    if (keep > 15) return false;
    for (i64 k = 0; k < keep; k += 1) v = v * 10 + (digits[size_t(k)] - '0');
    const i64 from = keep < 0 ? 0 : keep;
    if (keep >= 0 && digits[size_t(keep)] >= '5') v += 1;
    if (exact != nullptr)
      for (i64 k = from; k < i64(digits.size()); k += 1) {
        if (digits[size_t(k)] != '0') *exact = false;
      }
  }
  out = neg ? -v : v;
  return true;
}

inline std::string text(i64 u, i64 unit) {
  const bool neg = u < 0;
  const i64 a = mag(u);
  std::string out = std::to_string(a / unit);
  i64 f = a % unit;
  if (f != 0) {
    std::string fs = std::to_string(f);
    while (i64(fs.size()) < (unit == kSpot ? 4 : 3)) fs = "0" + fs;
    while (fs.back() == '0') fs.pop_back();
    out += "." + fs;
  }
  return neg ? "-" + out : out;
}

inline i64 fixed(i64 u, i64 unit, int frac) {
  const i64 a = mag(u), one = i64(1) << frac;
  const i64 raw = a / unit * one + rdiv(a % unit * one, unit);
  return u < 0 ? -raw : raw;
}

inline std::string value(i64 u, i64 unit, int kind) {
  if (kind < 0) return text(u, unit);
  if (kind == 0) return std::to_string(rdiv(u, unit));
  return std::to_string(fixed(u, unit, kind));
}

inline void sincos(i64 m, i64& s, i64& c) {
  m %= 360000;
  if (m < 0) m += 360000;
  const i64 quad = m / 90000, r = m % 90000;
  const bool flip = r > 45000;
  const i64 x = (flip ? 90000 - r : r) * kPi / 180000;
  i64 sn = x, cs = kQ, ts = x, tc = kQ;
  for (i64 n = 1; n <= 12; n += 1) {
    ts = ts * x / kQ * x / kQ / ((2 * n) * (2 * n + 1));
    tc = tc * x / kQ * x / kQ / ((2 * n - 1) * (2 * n));
    if (n % 2 == 1) {
      sn -= ts;
      cs -= tc;
    } else {
      sn += ts;
      cs += tc;
    }
  }
  const i64 s0 = flip ? cs : sn, c0 = flip ? sn : cs;
  if (quad == 0) s = s0, c = c0;
  if (quad == 1) s = c0, c = -s0;
  if (quad == 2) s = -s0, c = -c0;
  if (quad == 3) s = -c0, c = s0;
}

inline std::string compose(const Xf& p, const Xf& l, Xf& w) {
  const i64 lx = rdiv(l.x * p.sx, kSpot), ly = rdiv(l.y * p.sz, kSpot);
  if (mag(lx) > kFar || mag(ly) > kFar) return "its spot from its parent, scaled, is too far";
  i64 s = 0, c = kQ;
  sincos(p.yaw, s, c);
  w.x = p.x + rdiv(lx * c - ly * s, kQ);
  w.y = p.y + rdiv(lx * s + ly * c, kQ);
  if (mag(w.x) > kFar || mag(w.y) > kFar) return "its world spot is too far";
  w.yaw = p.yaw + l.yaw;
  w.pitch = l.pitch;
  w.roll = l.roll;
  w.sx = rdiv(p.sx * l.sx, kSpot);
  w.sy = rdiv(p.sy * l.sy, kSpot);
  w.sz = rdiv(p.sz * l.sz, kSpot);
  if (w.sx < 1 || w.sy < 1 || w.sz < 1 || w.sx > kMostScale || w.sy > kMostScale || w.sz > kMostScale) return "its world scale is out of 0.0001 to 1000";
  if (mag(w.yaw) > 1000000000) return "its world yaw is too far round";
  return "";
}

template <class J>
const J& part(const J& o, const std::string& name) {
  static const J none;
  for (const auto& f : o.fields) {
    if (f.first == name) return f.second;
  }
  return none;
}

template <class J>
std::string name_of(const J& t) {
  return part(t, std::string("kind")).text + " " + part(t, std::string("key")).text;
}

template <class J>
std::string parent_of(const J& t) {
  const J& p = part(t, std::string("parent"));
  if (p.kind != J::Obj) return "";
  return name_of(p);
}

template <class J>
bool moved(const J& t) {
  return part(t, std::string("rot")).kind != J::Null || part(t, std::string("scale")).kind != J::Null || part(t, std::string("parent")).kind != J::Null;
}

template <class J>
std::string local_of(const J& t, Xf& out) {
  const J& at = part(t, std::string("at"));
  if (at.kind == J::Arr) {
    if (at.items.size() != 2 || !units(at.items[0].text, kSpot, out.x, nullptr) || !units(at.items[1].text, kSpot, out.y, nullptr) || mag(out.x) > kFar || mag(out.y) > kFar) return "its at isn't [x, y] in reach";
  }
  const J& rot = part(t, std::string("rot"));
  if (rot.kind == J::Num) {
    if (!units(rot.text, kTurn, out.yaw, nullptr)) return "its rot isn't degrees";
  } else if (rot.kind == J::Arr) {
    if (rot.items.size() != 3 || !units(rot.items[0].text, kTurn, out.yaw, nullptr) || !units(rot.items[1].text, kTurn, out.pitch, nullptr) || !units(rot.items[2].text, kTurn, out.roll, nullptr)) return "its rot isn't [yaw, pitch, roll] in degrees";
  } else if (rot.kind != J::Null) {
    return "its rot isn't degrees";
  }
  if (mag(out.yaw) > kMostTurn || mag(out.pitch) > kMostTurn || mag(out.roll) > kMostTurn) return "its rot is -360 to 360 degrees";
  const J& scale = part(t, std::string("scale"));
  if (scale.kind == J::Num) {
    if (!units(scale.text, kSpot, out.sx, nullptr)) return "its scale isn't a number";
    out.sy = out.sx, out.sz = out.sx;
  } else if (scale.kind == J::Arr) {
    if (scale.items.size() != 3 || !units(scale.items[0].text, kSpot, out.sx, nullptr) || !units(scale.items[1].text, kSpot, out.sy, nullptr) || !units(scale.items[2].text, kSpot, out.sz, nullptr)) return "its scale isn't [x, up, y]";
  } else if (scale.kind != J::Null) {
    return "its scale isn't a number";
  }
  if (out.sx < kLeastScale || out.sy < kLeastScale || out.sz < kLeastScale || out.sx > kMostScale || out.sy > kMostScale || out.sz > kMostScale) return "its scale is 0.001 to 1000";
  return "";
}

// What a kind's field takes of a world transform (`what`: 0 x, 1 y, 2 yaw, 3 pitch, 4 roll, 5 scale, 6 scale_x, 7 scale_y,
// 8 scale_z, 9 rot as a vec3, 10 scale as a vec3), as JSON, written as the field holds it (`kind`: -1 a real, 0 a whole
// number, F fixed point's raw value, -2 a vec3 of reals).
inline std::string take(const Xf& w, int what, int kind) {
  const int k = kind == -2 ? -1 : kind;
  switch (what) {
    case 0: return value(w.x, kSpot, k);
    case 1: return value(w.y, kSpot, k);
    case 2: return value(w.yaw, kTurn, k);
    case 3: return value(w.pitch, kTurn, k);
    case 4: return value(w.roll, kTurn, k);
    case 5: return value(w.sx, kSpot, k);
    case 6: return value(w.sx, kSpot, k);
    case 7: return value(w.sy, kSpot, k);
    case 8: return value(w.sz, kSpot, k);
    case 9: return "[" + value(w.yaw, kTurn, k) + ", " + value(w.pitch, kTurn, k) + ", " + value(w.roll, kTurn, k) + "]";
    case 10: return "[" + value(w.sx, kSpot, k) + ", " + value(w.sy, kSpot, k) + ", " + value(w.sz, kSpot, k) + "]";
  }
  return "null";
}

// The level without its parented things, which go to `children`: what the scene solver plays, as they take no part in it.
template <class J>
J rooted(J level, std::vector<J>& children) {
  for (auto& f : level.fields) {
    if (f.first != "things") continue;
    std::vector<J> roots;
    for (const J& t : f.second.items) (part(t, std::string("parent")).kind == J::Null ? roots : children).push_back(t);
    f.second.items = roots;
  }
  return level;
}

template <class J>
std::string place(std::vector<J>& things, std::map<std::string, Xf>& worlds, std::vector<std::string>* notes) {
  std::map<std::string, size_t> named;
  for (size_t i = 0; i < things.size(); i += 1) named[name_of(things[i])] = i;
  std::vector<bool> done(things.size(), false);
  std::vector<J> out;
  for (bool more = true; more;) {
    more = false;
    for (size_t i = 0; i < things.size(); i += 1) {
      if (done[i]) continue;
      const std::string name = name_of(things[i]), parent = parent_of(things[i]);
      if (part(things[i], std::string("parent")).kind != J::Null && parent.empty()) return name + "'s parent isn't {\"kind\", \"key\"}";
      if (!parent.empty() && worlds.count(parent) == 0) continue;
      Xf local;
      const std::string why = local_of(things[i], local);
      if (!why.empty()) return name + ": " + why;
      Xf world = local;
      if (!parent.empty()) {
        const std::string far = compose(worlds[parent], local, world);
        if (!far.empty()) return name + ": " + far;
      }
      worlds[name] = world;
      done[i] = true;
      out.push_back(things[i]);
      more = true;
    }
  }
  for (size_t i = 0; i < things.size(); i += 1) {
    if (done[i]) continue;
    const std::string name = name_of(things[i]), parent = parent_of(things[i]);
    if (named.count(parent) == 0 && notes != nullptr) {
      notes->push_back(name + ": its parent " + parent + " isn't made");
      continue;
    }
    if (named.count(parent) == 0) return name + "'s parent " + parent + " isn't placed";
    return name + "'s parents go round in a loop";
  }
  things = out;
  return "";
}

}  // namespace mol_xform
)


// World placements opt in separately, so map-only shipping helpers stay byte-identical.
#define MOLTEN_WORLD_XFORM(...) __VA_ARGS__ inline constexpr const char* kWorldXformCpp = #__VA_ARGS__;
MOLTEN_WORLD_XFORM(
namespace mol_world {
using namespace mol_xform;
template <class J> bool point(const J& p) { return p.kind == J::Arr && p.items.size() == 3; }
template <class J> std::string spot(const J& p) {
  if (!point(p)) return "world at is [x, y, z]";
  for (const J& v : p.items) {
    const double x = std::strtod(v.text.c_str(), nullptr);
    if (v.kind != J::Num || !std::isfinite(x) || std::abs(x) > 1e12) return "world coordinates are finite numbers within +/-1000000000000";
  }
  return "";
}
template <class J> std::string local(const J& t, Xf& xf) {
  J copy = t;
  if (point(part(t, std::string("at")))) {
    if (std::string why = spot(part(t, std::string("at"))); !why.empty()) return why;
    if (part(t, std::string("parent")).kind != J::Null) return "3D parenting is unsupported";
    for (auto& f : copy.fields) if (f.first == "at") f.second = J{};
  }
  return local_of(copy, xf);
}
template <class J> std::string place(std::vector<J>& things, std::map<std::string, Xf>& worlds, std::vector<std::string>* notes) {
  std::vector<J> maps, space;
  for (const J& t : things) (point(part(t, std::string("at"))) ? space : maps).push_back(t);
  for (const J& t : maps) for (const J& w : space)
    if (parent_of(t) == name_of(w)) return "3D parenting is unsupported";
  if (std::string why = mol_xform::place(maps, worlds, notes); !why.empty()) return why;
  for (const J& t : space) {
    Xf xf;
    if (std::string why = local(t, xf); !why.empty()) return name_of(t) + ": " + why;
    worlds[name_of(t)] = xf;
    maps.push_back(t);
  }
  things = maps;
  return "";
}
template <class J> std::string record(const J& t,bool world,bool quat,bool scalar,bool sized) {
  const J& at=part(t,std::string("at")), &rot=part(t,std::string("rot")), &scale=part(t,std::string("scale"));
  const J& fields=part(t,std::string("fields")), &rule=part(t,std::string("spawn"));
  if (!world) return point(at)?"world at [x,y,z] cannot fit map inputs":std::string();
  if (part(t,std::string("parent")).kind!=J::Null) return "3D parenting is unsupported";
  if (at.kind!=J::Null) { if(std::string why=spot(at);!why.empty()) return why; }
  else if(rule.kind!=J::Obj) return "world placement needs at [x,y,z] or a world spawn rule";
  if(part(fields,std::string("at")).kind!=J::Null) return "world position is supplied by at, not fields.at";
  if(rot.kind!=J::Null&&!quat) return "rot requires in turn with floating x/y/z/w quaternion fields";
  if(scale.kind!=J::Null&&!sized) return "scale requires a numeric or Vec3 in scale";
  Xf xf; if(std::string why=local(t,xf);!why.empty()) return why;
  if(scalar&&scale.kind!=J::Null&&(xf.sx!=xf.sy||xf.sy!=xf.sz)) return "nonuniform world scale cannot fit scalar in scale";
  for (const auto& entry: {std::pair<const J*,i64>{&rot,kTurn},{&scale,kSpot}}) {
    std::vector<J> values=entry.first->kind==J::Arr?entry.first->items:std::vector<J>{*entry.first};
    for(const J& v:values) { if(v.kind==J::Null) continue;i64 u=0;bool exact=false;if(v.kind!=J::Num||!units(v.text,entry.second,u,&exact)||!exact) return "world rot and scale must fit their exact decimal step"; }
  }
  const J& q=part(fields,std::string("turn"));
  if(quat&&q.kind!=J::Null) {
    if(q.kind!=J::Obj||q.fields.size()!=4) return "turn is a quaternion object with x/y/z/w";
    for(const char* name:{"x","y","z","w"}) { const J& v=part(q,std::string(name)); if(v.kind!=J::Num||!std::isfinite(std::strtod(v.text.c_str(),nullptr))) return "turn needs four finite numeric x/y/z/w fields"; }
  }
  if(quat&&q.kind==J::Null&&rot.kind==J::Null) return "world placement is missing turn";
  const J& size=part(fields,std::string("scale"));
  if(sized&&size.kind==J::Null&&scale.kind==J::Null) return "world placement is missing scale";
  if(sized&&size.kind!=J::Null) {
    const std::vector<J> values=scalar?std::vector<J>{size}:size.items;
    if(!scalar&&(size.kind!=J::Arr||size.items.size()!=3))return "scale input needs three finite numbers";
    for(const J& v:values)if(v.kind!=J::Num||!std::isfinite(std::strtod(v.text.c_str(),nullptr)))return "scale input needs finite numbers";
  }
  if(rule.kind!=J::Null) {
    const J& pt=part(rule,std::string("point")), &anchor=part(rule,std::string("anchor")), &offset=part(rule,std::string("offset"));
    if(rule.kind!=J::Obj||(pt.kind!=J::Null)==(anchor.kind!=J::Null)||part(rule,std::string("region")).kind!=J::Null||part(rule,std::string("player")).kind!=J::Null) return "world spawn needs a point [x,y,z] or anchor with offset [dx,dy,dz]";
    if(pt.kind!=J::Null) {if(std::string why=spot(pt);!why.empty())return why;if(offset.kind!=J::Null)return "offset needs an anchor";}
    if(anchor.kind!=J::Null) {if(anchor.kind!=J::Obj||part(anchor,std::string("kind")).kind!=J::Str||part(anchor,std::string("key")).kind==J::Null)return "world anchor is {kind,key}";if(std::string why=spot(offset);!why.empty())return why;}
    for(const char* f:{"radius","apart"}) {const J& v=part(rule,std::string(f));if(v.kind==J::Null)continue;const double x=std::strtod(v.text.c_str(),nullptr);if(v.kind!=J::Num||!std::isfinite(x)||x<0||x>(std::string(f)=="radius"?1e9:1e12))return "invalid world radius or apart";}
  }
  return "";
}
// Half-angle trig keeps the editor's 0.001 degree resolution, including odd thousandths.
inline void half(i64 m, i64& s, i64& c) {
  m %= 720000; if (m < 0) m += 720000;
  const i64 quad = m / 180000, r = m % 180000;
  const bool flip = r > 90000;
  const i64 x = (flip ? 180000 - r : r) * kPi / 360000;
  i64 sn = x, cs = kQ, ts = x, tc = kQ;
  for (i64 n = 1; n <= 12; n += 1) {
    ts = ts * x / kQ * x / kQ / ((2*n)*(2*n+1));
    tc = tc * x / kQ * x / kQ / ((2*n-1)*(2*n));
    if (n % 2) sn -= ts, cs -= tc; else sn += ts, cs += tc;
  }
  const i64 a = flip ? cs : sn, b = flip ? sn : cs;
  if (quad == 0) s=a,c=b; if (quad == 1) s=b,c=-a;
  if (quad == 2) s=-a,c=-b; if (quad == 3) s=-b,c=a;
}
inline std::string component(i64 u) {
  std::string out = u < 0 ? "-" : ""; u = mag(u);
  out += std::to_string(u / kQ); u %= kQ;
  if (u) out += ".";
  while (u) { u *= 10; out += char('0' + u / kQ); u %= kQ; }
  return out;
}
inline std::string turn(const Xf& w) {
  i64 sx,cx,sy,cy,sz,cz;
  half(w.pitch,sx,cx); half(w.yaw,sy,cy); half(w.roll,sz,cz);
  const auto mul = [](i64 a,i64 b) { return rdiv(a*b,kQ); };
  const i64 x=mul(mul(cy,sx),cz)+mul(mul(sy,cx),sz);
  const i64 y=mul(mul(sy,cx),cz)-mul(mul(cy,sx),sz);
  const i64 z=mul(mul(cy,cx),sz)-mul(mul(sy,sx),cz);
  const i64 q=mul(mul(cy,cx),cz)+mul(mul(sy,sx),sz);
  return "{\"x\":"+component(x)+",\"y\":"+component(y)+",\"z\":"+component(z)+",\"w\":"+component(q)+"}";
}
inline std::string take(const Xf& w,int what,int kind) { return what == 11 ? turn(w) : mol_xform::take(w,what,kind); }
}
)

inline constexpr const char* kWorldXformTs = R"TS(
function world_point$(p$T)$T { return Array.isArray(p) && p.length === 3 }
function world_spot$(p$T)$S {
  if (!world_point$(p)) return 'world at is [x, y, z]'
  for (const v of p) {
    if (typeof v !== 'number' || !Number.isFinite(v) || Math.abs(v) > 1e12) return 'world coordinates are finite numbers within +/-1000000000000'
  }
  return ''
}
function world_place$(things$T, worlds$T, notes$T)$T {
  const space = things.filter((t$T) => world_point$(t.at))
  const maps = things.filter((t$T) => !world_point$(t.at))
  for (const t of maps) for (const w of space) if (xf_parent$(t) === xf_name$(w)) return ['3D parenting is unsupported', []]
  const [why, placed] = xf_place$(maps, worlds, notes)
  if (why !== '') return [why, []]
  for (const t of space) {
    const bad = world_spot$(t.at)
    if (bad !== '') return [xf_name$(t) + ': ' + bad, []]
    if (xf_has$(t.parent)) return ['3D parenting is unsupported', []]
    const xf = xf_new$()
    const badLocal = xf_local$({ ...t, at: null }, xf)
    if (badLocal !== '') return [badLocal, []]
    worlds.set(xf_name$(t), xf); placed.push(t)
  }
  return ['', placed]
}
function world_record$(t$T,world$T,quat$T,scalar$T,sized$T)$S {
  if(!world) return world_point$(t.at)?'world at [x,y,z] cannot fit map inputs':''
  if(xf_has$(t.parent)) return '3D parenting is unsupported'
  if(xf_has$(t.at)){const why=world_spot$(t.at);if(why!=='')return why}else if(!t.spawn||typeof t.spawn!=='object')return 'world placement needs at [x,y,z] or a world spawn rule'
  if(xf_has$(t.fields?.at))return 'world position is supplied by at, not fields.at'
  if(xf_has$(t.rot)&&!quat)return 'rot requires in turn with floating x/y/z/w quaternion fields'
  if(xf_has$(t.scale)&&!sized)return 'scale requires a numeric or Vec3 in scale'
  const xf=xf_new$(),why=xf_local$({...t,at:null},xf);if(why!=='')return why
  if(scalar&&xf_has$(t.scale)&&(xf.sx!==xf.sy||xf.sy!==xf.sz))return 'nonuniform world scale cannot fit scalar in scale'
  for(const [value,unit] of [[t.rot,1000],[t.scale,10000]])for(const v of Array.isArray(value)?value:[value])if(xf_has$(v)&&(!Number.isFinite(v)||Number(xf_units$(v,BigInt(unit)))/unit!==v))return 'world rot and scale must fit their exact decimal step'
  const q=t.fields?.turn
  if(quat&&xf_has$(q)){if(typeof q!=='object'||Array.isArray(q)||Object.keys(q).length!==4||!['x','y','z','w'].every(n=>typeof q[n]==='number'&&Number.isFinite(q[n])))return 'turn needs four finite numeric x/y/z/w fields'}
  if(quat&&!xf_has$(q)&&!xf_has$(t.rot))return 'world placement is missing turn'
  if(sized&&!xf_has$(t.fields?.scale)&&!xf_has$(t.scale))return 'world placement is missing scale'
  if(sized&&xf_has$(t.fields?.scale)){const v=t.fields.scale;if(scalar?typeof v!=='number'||!Number.isFinite(v):!Array.isArray(v)||v.length!==3||v.some((n$T)=>typeof n!=='number'||!Number.isFinite(n)))return 'scale input needs finite numbers'}
  const rule=t.spawn
  if(xf_has$(rule)) {
    if(!rule||typeof rule!=='object'||xf_has$(rule.point)===xf_has$(rule.anchor)||xf_has$(rule.region)||xf_has$(rule.player))return 'world spawn needs a point [x,y,z] or anchor with offset [dx,dy,dz]'
    if(xf_has$(rule.point)){const why=world_spot$(rule.point);if(why!=='')return why;if(xf_has$(rule.offset))return 'offset needs an anchor'}
    if(xf_has$(rule.anchor)){if(typeof rule.anchor!=='object'||typeof rule.anchor.kind!=='string'||!xf_has$(rule.anchor.key))return 'world anchor is {kind,key}';const why=world_spot$(rule.offset);if(why!=='')return why}
    for(const f of ['radius','apart']){const v=rule[f];if(xf_has$(v)&&(typeof v!=='number'||!Number.isFinite(v)||v<0||v>(f==='radius'?1e9:1e12)))return 'invalid world radius or apart'}
  }
  return ''
}
function world_half$(m$T)$T {
  m %= 720000n; if (m < 0n) m += 720000n
  const quad=m/180000n, r=m%180000n, flip=r>90000n
  const x=(flip?180000n-r:r)*xf_pi$/360000n
  let sn=x, cs=xf_q$, ts=x, tc=xf_q$
  for (let n=1n;n<=12n;n+=1n) {
    ts=ts*x/xf_q$*x/xf_q$/((2n*n)*(2n*n+1n)); tc=tc*x/xf_q$*x/xf_q$/((2n*n-1n)*(2n*n))
    if (n%2n) { sn-=ts;cs-=tc } else { sn+=ts;cs+=tc }
  }
  const a=flip?cs:sn,b=flip?sn:cs
  return quad===0n?[a,b]:quad===1n?[b,-a]:quad===2n?[-a,-b]:[-b,a]
}
function world_component$(u$T)$S {
  let out=u<0n?'-':'';u=xf_mag$(u);out+=String(u/xf_q$);u%=xf_q$
  if (u) out+='.'
  while (u) { u*=10n;out+=String(u/xf_q$);u%=xf_q$ }
  return out
}
function world_take$(w$T,what$T,kind$T)$S {
  if (what!==11) return xf_take$(w,what,kind)
  const [sx,cx]=world_half$(w.pitch),[sy,cy]=world_half$(w.yaw),[sz,cz]=world_half$(w.roll)
  const mul=(a$T,b$T) => xf_rdiv$(a*b,xf_q$)
  const x=mul(mul(cy,sx),cz)+mul(mul(sy,cx),sz),y=mul(mul(sy,cx),cz)-mul(mul(cy,sx),sz)
  const z=mul(mul(cy,cx),sz)-mul(mul(sy,sx),cz),q=mul(mul(cy,cx),cz)+mul(mul(sy,sx),sz)
  return '{"x":'+world_component$(x)+',"y":'+world_component$(y)+',"z":'+world_component$(z)+',"w":'+world_component$(q)+'}'
}
)TS";

}  // namespace molten
