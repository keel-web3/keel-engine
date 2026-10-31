// Specimen programs over the generic codec (see keel/codec.hpp): the schema comes as data -- the embedded copy, or the
// schema.kbin a target ships -- and Program is the compiler's view of the decoded value.
#include <algorithm>
#include <cmath>

#include "keel/codec.hpp"
#include "keel/sha256.hpp"
#include "specimen_schema.inc"

namespace keel {

namespace {

/** The next code point, or -1 for a malformed sequence (overlong, truncated, a stray continuation byte, past U+10FFFF). */
long next_cp(std::string_view s, std::size_t& i) {
  const auto b0 = static_cast<unsigned char>(s[i]);
  if (b0 < 0x80) {
    ++i;
    return b0;
  }
  int len;
  long cp, min;
  if ((b0 & 0xE0) == 0xC0) len = 2, cp = b0 & 0x1F, min = 0x80;
  else if ((b0 & 0xF0) == 0xE0) len = 3, cp = b0 & 0x0F, min = 0x800;
  else if ((b0 & 0xF8) == 0xF0) len = 4, cp = b0 & 0x07, min = 0x10000;
  else return -1;
  if (i + static_cast<std::size_t>(len) > s.size()) return -1;
  for (int k = 1; k < len; ++k) {
    const auto b = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
    if ((b & 0xC0) != 0x80) return -1;
    cp = (cp << 6) | (b & 0x3F);
  }
  if (cp < min || cp > 0x10FFFF) return -1;
  i += static_cast<std::size_t>(len);
  return cp;
}

}  // namespace

bool well_formed_utf8(std::string_view s) {
  for (std::size_t i = 0; i < s.size();) {
    const long cp = next_cp(s, i);
    if (cp < 0 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
  }
  return true;
}

// ---------------------------------------------------------------- the schema

const schema::Type& specimen_schema() {
  static const schema::Type s = schema::decode_schema(std::span<const std::uint8_t>(generated::kSpecimenSchema, sizeof generated::kSpecimenSchema));
  return s;
}

const std::string& specimen_schema_id() {
  static const std::string id = schema::schema_id(specimen_schema());
  return id;
}

std::string specimen_codec(const schema::Type& schema) {
  std::string name = "keel/bake/specimen", version = "1";
  if (schema->kind == schema::Kind::named) name = schema->name, version = std::to_string(schema->version);
  return name + "@" + version + ":" + schema::schema_id(schema);
}

// ---------------------------------------------------------------- the JSON view

namespace {

json::Value vec_json(const V3& v) { return json::Value(json::Array{json::Value(v[0]), json::Value(v[1]), json::Value(v[2])}); }
template <class E>
json::Value name_json(const Choice<E>& c) {
  return json::Value(c.name);
}

}  // namespace

json::Value part_to_json(const Part& x) {
  json::Value o{json::Object{}};
  o.set("kind", json::Value(name_of(x.kind)));
  if (x.kind == PartKind::capsule) {
    o.set("a", vec_json(x.a));
    o.set("b", vec_json(x.b));
    o.set("r", x.r);
  } else {
    o.set("c", vec_json(x.c));
    o.set("h", vec_json(x.h));
    o.set("yaw", x.yaw);
    o.set("lo", x.lo);
  }
  if (x.tone) o.set("tone", *x.tone);
  if (x.material) o.set("material", *x.material);
  if (x.joint) o.set("joint", *x.joint);
  if (x.detail) o.set("detail", *x.detail);
  return o;
}

json::Value program_to_json(const Program& p) {
  using json::Array;
  using json::Object;
  using json::Value;
  Value o{Object{}};
  o.set("version", p.version);
  o.set("hue", p.hue);
  o.set("variation", p.variation);
  if (p.displayScale) o.set("displayScale", *p.displayScale);
  if (p.displayLift) o.set("displayLift", *p.displayLift);
  if (p.color) {
    Value c{Object{}};
    c.set("value", name_json(p.color->value));
    c.set("chroma", name_json(p.color->chroma));
    o.set("color", std::move(c));
  }
  if (p.animation) o.set("animation", name_json(*p.animation));
  {
    Array parts;
    for (const Part& x : p.parts) parts.push_back(part_to_json(x));
    o.set("parts", Value(std::move(parts)));
  }
  if (p.patterns) {
    Array a;
    for (const Pattern& x : *p.patterns) {
      Value r{Object{}};
      r.set("kind", Value(name_of(x.kind)));
      if (x.kind == RepeatKind::mirror) {
        r.set("axis", x.axis);
      } else {
        r.set("count", x.count);
        r.set(x.kind == RepeatKind::line ? "step" : "center", vec_json(x.kind == RepeatKind::line ? x.step : x.center));
      }
      Value e{Object{}};
      e.set("part", part_to_json(x.part));
      e.set("repeat", std::move(r));
      if (x.detail) e.set("detail", *x.detail);
      a.push_back(std::move(e));
    }
    o.set("patterns", Value(std::move(a)));
  }
  if (p.materials) {
    Array a;
    for (const Material& m : *p.materials) {
      Value e{Object{}};
      e.set("finish", name_json(m.finish));
      e.set("screen", name_json(m.screen));
      e.set("pattern", name_json(m.pattern));
      a.push_back(std::move(e));
    }
    o.set("materials", Value(std::move(a)));
  }
  if (p.joints) {
    Array a;
    for (const Joint& j : *p.joints) {
      Value e{Object{}};
      e.set("name", j.name);
      e.set("parent", j.parent);
      e.set("pivot", vec_json(j.pivot));
      a.push_back(std::move(e));
    }
    o.set("joints", Value(std::move(a)));
  }
  if (p.motion) {
    Value m{Object{}};
    m.set("action", p.motion->action);
    m.set("period", p.motion->period);
    Array tracks;
    for (const Track& t : p.motion->tracks) {
      Value e{Object{}};
      e.set("joint", t.joint);
      Array keys;
      for (const PoseKey& k : t.keys) {
        Value kv{Object{}};
        kv.set("at", k.at);
        kv.set("rot", vec_json(k.rot));
        kv.set("off", vec_json(k.off));
        keys.push_back(std::move(kv));
      }
      e.set("keys", Value(std::move(keys)));
      if (t.easing) e.set("easing", Value(name_of(*t.easing)));
      if (t.detail) e.set("detail", *t.detail);
      tracks.push_back(std::move(e));
    }
    m.set("tracks", Value(std::move(tracks)));
    o.set("motion", std::move(m));
  }
  if (p.emitters) {
    Array a;
    for (const Emitter& x : *p.emitters) {
      Value e{Object{}};
      e.set("kind", name_json(x.kind));
      e.set("joint", x.joint);
      e.set("at", vec_json(x.at));
      e.set("velocity", vec_json(x.velocity));
      e.set("count", x.count);
      e.set("spread", x.spread);
      if (x.detail) e.set("detail", *x.detail);
      a.push_back(std::move(e));
    }
    o.set("emitters", Value(std::move(a)));
  }
  if (p.dynamics) {
    Array a;
    for (const Dynamic& x : *p.dynamics) {
      Value e{Object{}};
      e.set("kind", name_json(x.kind));
      e.set("joint", x.joint);
      e.set("at", vec_json(x.at));
      e.set("size", x.size);
      e.set("material", x.material);
      if (x.flow) e.set("flow", name_json(*x.flow));
      if (x.path) {
        Array path;
        for (const V3& v : *x.path) path.push_back(vec_json(v));
        e.set("path", Value(std::move(path)));
      }
      if (x.detail) e.set("detail", *x.detail);
      a.push_back(std::move(e));
    }
    o.set("dynamics", Value(std::move(a)));
  }
  return o;
}

std::string program_canonical(const Program& program) { return json::canonical(program_to_json(program)); }

// ---------------------------------------------------------------- from JSON

namespace {

/** Run `f`; an error inside comes out with `label` in front of its path. */
template <class L, class F>
decltype(auto) under(const L& label, F&& f) {
  try {
    return f();
  } catch (const CodecError& e) {
    throw e.under(label);
  }
}

class FromJson {
 public:
  Program program(const json::Value& v) {
    object(v);
    Program p;
    p.version = under(std::string("version"), [&] { return whole(req(v, "version")); });
    p.hue = under(std::string("hue"), [&] { return num(req(v, "hue")); });
    p.variation = under(std::string("variation"), [&] { return num(req(v, "variation")); });
    if (auto* x = v.find("displayScale")) p.displayScale = under(std::string("displayScale"), [&] { return num(*x); });
    if (auto* x = v.find("displayLift")) p.displayLift = under(std::string("displayLift"), [&] { return num(*x); });
    if (auto* x = v.find("color")) {
      p.color = under(std::string("color"), [&] {
        object(*x);
        Color c;
        c.value = under(std::string("value"), [&] { return choice<ColorValue>(req(*x, "value")); });
        c.chroma = under(std::string("chroma"), [&] { return choice<ColorChroma>(req(*x, "chroma")); });
        return c;
      });
    }
    if (auto* x = v.find("animation")) p.animation = under(std::string("animation"), [&] { return choice<Animation>(*x); });
    p.parts = under(std::string("parts"), [&] { return list<Part>(req(v, "parts"), [&](const json::Value& e) { return part(e); }); });
    if (auto* x = v.find("patterns")) p.patterns = under(std::string("patterns"), [&] { return list<Pattern>(*x, [&](const json::Value& e) { return pattern(e); }); });
    if (auto* x = v.find("materials")) {
      p.materials = under(std::string("materials"), [&] {
        return list<Material>(*x, [&](const json::Value& e) {
          object(e);
          Material m;
          m.finish = under(std::string("finish"), [&] { return choice<Finish>(req(e, "finish")); });
          m.screen = under(std::string("screen"), [&] { return choice<Screen>(req(e, "screen")); });
          m.pattern = under(std::string("pattern"), [&] { return choice<SurfacePattern>(req(e, "pattern")); });
          return m;
        });
      });
    }
    if (auto* x = v.find("joints")) {
      p.joints = under(std::string("joints"), [&] {
        return list<Joint>(*x, [&](const json::Value& e) {
          object(e);
          Joint j;
          j.name = under(std::string("name"), [&] { return str(req(e, "name")); });
          j.parent = under(std::string("parent"), [&] { return str(req(e, "parent")); });
          j.pivot = under(std::string("pivot"), [&] { return vec(req(e, "pivot")); });
          return j;
        });
      });
    }
    if (auto* x = v.find("motion")) {
      p.motion = under(std::string("motion"), [&] {
        object(*x);
        Motion m;
        m.action = under(std::string("action"), [&] { return str(req(*x, "action")); });
        m.period = under(std::string("period"), [&] { return num(req(*x, "period")); });
        m.tracks = under(std::string("tracks"), [&] {
          return list<Track>(req(*x, "tracks"), [&](const json::Value& e) {
            object(e);
            Track t;
            t.joint = under(std::string("joint"), [&] { return str(req(e, "joint")); });
            t.keys = under(std::string("keys"), [&] {
              return list<PoseKey>(req(e, "keys"), [&](const json::Value& k) {
                object(k);
                PoseKey pk;
                pk.at = under(std::string("at"), [&] { return num(req(k, "at")); });
                pk.rot = under(std::string("rot"), [&] { return vec(req(k, "rot")); });
                pk.off = under(std::string("off"), [&] { return vec(req(k, "off")); });
                return pk;
              });
            });
            if (auto* ez = e.find("easing")) t.easing = under(std::string("easing"), [&] { return plain<Easing>(*ez); });
            if (auto* d = e.find("detail")) t.detail = under(std::string("detail"), [&] { return whole(*d); });
            return t;
          });
        });
        return m;
      });
    }
    if (auto* x = v.find("emitters")) {
      p.emitters = under(std::string("emitters"), [&] {
        return list<Emitter>(*x, [&](const json::Value& e) {
          object(e);
          Emitter m;
          m.kind = under(std::string("kind"), [&] { return choice<EmitterKind>(req(e, "kind")); });
          m.joint = under(std::string("joint"), [&] { return str(req(e, "joint")); });
          m.at = under(std::string("at"), [&] { return vec(req(e, "at")); });
          m.velocity = under(std::string("velocity"), [&] { return vec(req(e, "velocity")); });
          m.count = under(std::string("count"), [&] { return whole(req(e, "count")); });
          m.spread = under(std::string("spread"), [&] { return num(req(e, "spread")); });
          if (auto* d = e.find("detail")) m.detail = under(std::string("detail"), [&] { return whole(*d); });
          return m;
        });
      });
    }
    if (auto* x = v.find("dynamics")) {
      p.dynamics = under(std::string("dynamics"), [&] {
        return list<Dynamic>(*x, [&](const json::Value& e) {
          object(e);
          Dynamic d;
          d.kind = under(std::string("kind"), [&] { return choice<DynamicKind>(req(e, "kind")); });
          d.joint = under(std::string("joint"), [&] { return str(req(e, "joint")); });
          d.at = under(std::string("at"), [&] { return vec(req(e, "at")); });
          d.size = under(std::string("size"), [&] { return num(req(e, "size")); });
          d.material = under(std::string("material"), [&] { return whole(req(e, "material")); });
          if (auto* f = e.find("flow")) d.flow = under(std::string("flow"), [&] { return choice<Flow>(*f); });
          if (auto* f = e.find("path")) d.path = under(std::string("path"), [&] { return list<V3>(*f, [&](const json::Value& q) { return vec(q); }); });
          if (auto* f = e.find("detail")) d.detail = under(std::string("detail"), [&] { return whole(*f); });
          return d;
        });
      });
    }
    return p;
  }

 private:
  [[noreturn]] static void fail(const std::string& why) { throw CodecError(why); }

  static void object(const json::Value& v) {
    if (!v.is_object()) fail("not an object.");
  }
  static const json::Value& req(const json::Value& v, const char* key) {
    const json::Value* x = v.find(key);
    if (!x) throw CodecError("missing (a required field).", -1, key);
    return *x;
  }
  static double num(const json::Value& v) {
    if (!v.is_number()) fail(json::canonical(v) + " is not a number.");
    return v.as_number();
  }
  static int whole(const json::Value& v) {
    const double x = num(v);
    if (x != std::floor(x) || std::fabs(x) > 2147483647.0) fail(json::number_text(x) + " is not a whole number.");
    return static_cast<int>(x);
  }
  static std::string str(const json::Value& v) {
    if (!v.is_string()) fail(json::canonical(v) + " is not a string.");
    return v.as_string();
  }
  static V3 vec(const json::Value& v) {
    if (!v.is_array()) fail("not a tuple (an array of 3).");
    if (v.as_array().size() != 3) fail("A tuple of 3; got " + std::to_string(v.as_array().size()) + " items.");
    V3 out;
    for (std::size_t k = 0; k < 3; ++k) out[k] = under(k, [&] { return num(v[k]); });
    return out;
  }
  /** A growable enumeration: any name (one this build doesn't know is an unknown Choice). */
  template <class E>
  static Choice<E> choice(const json::Value& v) {
    if (!v.is_string()) fail(json::canonical(v) + " is not a string.");
    return Choice<E>::named(v.as_string());
  }
  /** A shape or timing enumeration this build must know. */
  template <class E>
  static E plain(const json::Value& v) {
    if (v.is_string())
      if (const auto e = enum_named<E>(v.as_string())) return *e;
    fail(json::canonical(v) + " is not a value this build of KEEL native knows.");
  }
  template <class T, class F>
  static std::vector<T> list(const json::Value& v, F&& item) {
    if (!v.is_array()) fail("not an array.");
    std::vector<T> out;
    const auto& a = v.as_array();
    for (std::size_t k = 0; k < a.size(); ++k) out.push_back(under(k, [&] { return item(a[k]); }));
    return out;
  }

  static Part part(const json::Value& v) {
    object(v);
    Part x;
    x.kind = under(std::string("kind"), [&] { return plain<PartKind>(req(v, "kind")); });
    return under("kind(" + std::string(name_of(x.kind)) + ")", [&] {
      if (x.kind == PartKind::capsule) {
        x.a = under(std::string("a"), [&] { return vec(req(v, "a")); });
        x.b = under(std::string("b"), [&] { return vec(req(v, "b")); });
        x.r = under(std::string("r"), [&] { return num(req(v, "r")); });
      } else {
        x.c = under(std::string("c"), [&] { return vec(req(v, "c")); });
        x.h = under(std::string("h"), [&] { return vec(req(v, "h")); });
        x.yaw = under(std::string("yaw"), [&] { return num(req(v, "yaw")); });
        x.lo = under(std::string("lo"), [&] { return num(req(v, "lo")); });
      }
      if (auto* t = v.find("tone")) x.tone = under(std::string("tone"), [&] { return whole(*t); });
      if (auto* t = v.find("material")) x.material = under(std::string("material"), [&] { return whole(*t); });
      if (auto* t = v.find("joint")) x.joint = under(std::string("joint"), [&] { return str(*t); });
      if (auto* t = v.find("detail")) x.detail = under(std::string("detail"), [&] { return whole(*t); });
      return x;
    });
  }

  static Pattern pattern(const json::Value& v) {
    object(v);
    Pattern p;
    p.part = under(std::string("part"), [&] { return part(req(v, "part")); });
    under(std::string("repeat"), [&] {
      const json::Value& r = req(v, "repeat");
      object(r);
      p.kind = under(std::string("kind"), [&] { return plain<RepeatKind>(req(r, "kind")); });
      under("kind(" + std::string(name_of(p.kind)) + ")", [&] {
        if (p.kind == RepeatKind::mirror) {
          p.axis = under(std::string("axis"), [&] { return whole(req(r, "axis")); });
        } else if (p.kind == RepeatKind::line) {
          p.count = under(std::string("count"), [&] { return whole(req(r, "count")); });
          p.step = under(std::string("step"), [&] { return vec(req(r, "step")); });
        } else {
          p.count = under(std::string("count"), [&] { return whole(req(r, "count")); });
          p.center = under(std::string("center"), [&] { return vec(req(r, "center")); });
        }
      });
    });
    if (auto* d = v.find("detail")) p.detail = under(std::string("detail"), [&] { return whole(*d); });
    return p;
  }
};

}  // namespace

Program program_from_json(const json::Value& value) { return FromJson().program(value); }

// ---------------------------------------------------------------- bytes

Program decode_program(std::span<const std::uint8_t> bytes, const schema::Type& schema) {
  return program_from_json(codec::decode(schema, bytes));
}

std::vector<std::uint8_t> encode_program(const Program& program, const schema::Type& schema) {
  return codec::encode(schema, program_to_json(program));
}

std::string item_hash(std::string_view concept_, std::string_view name, std::string_view text, std::string_view category, std::span<const std::string> tags,
                      const json::Value& program) {
  json::Value meta{json::Object{}};
  meta.set("concept", json::Value(concept_));
  meta.set("name", json::Value(name));
  meta.set("text", json::Value(text));
  meta.set("category", json::Value(category));
  json::Array t;
  for (const std::string& s : tags) t.emplace_back(s);
  meta.set("tags", json::Value(std::move(t)));
  meta.set("program", program);
  return sha256_hex(json::canonical(meta));
}

std::string item_hash(std::string_view concept_, std::string_view name, std::string_view text, std::string_view category, std::span<const std::string> tags,
                      const Program& program) {
  return item_hash(concept_, name, text, category, tags, program_to_json(program));
}

}  // namespace keel
