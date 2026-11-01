// Schemas as data (see keel/schema.hpp): the DSL with schema.ts's checks, SCHEMA_SCHEMA, and canonical.ts's records.
#include "keel/schema.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <unordered_map>

#include "keel/bits.hpp"
#include "keel/codec.hpp"
#include "keel/sha256.hpp"

namespace keel::schema {

namespace {

[[noreturn]] void bad(const std::string& why) { throw SchemaError(why); }

std::string num_text(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::isinf(x)) return x > 0 ? "Infinity" : "-Infinity";
  return json::number_text(x);
}

double whole(double v, double lo, double hi, const char* what) {
  if (!(std::isfinite(v) && v == std::floor(v)) || v < lo || v > hi)
    bad(std::string(what) + " must be a whole number in " + num_text(lo) + ".." + num_text(hi) + " (got " + num_text(v) + ").");
  return v;
}

/** Math.round. */
double js_round(double x) {
  if (!std::isfinite(x) || std::fabs(x) >= 4503599627370496.0) return x;
  double r = std::floor(x);
  if (x - r >= 0.5) r += 1;
  if (r == 0 && std::signbit(x)) return -0.0;
  return r;
}

Type make(Node n) { return std::make_shared<const Node>(std::move(n)); }

Node of_kind(Kind k) {
  Node n;
  n.kind = k;
  return n;
}

std::vector<Field> checked_fields(std::vector<Field> fields, const char* what) {
  for (const Field& f : fields) {
    if (f.name.empty()) bad(std::string(what) + ": a field needs a name.");
    if (!f.type) bad(std::string(what) + ": field " + f.name + " is not a schema.");
  }
  return fields;
}

}  // namespace

double Grid::units(double v) const { return den != 0 ? js_round(v * den) : js_round(v / step); }

std::string_view kind_name(Kind k) {
  static constexpr std::string_view names[kKindCount] = {
      "uint", "int", "bool", "fixed", "float", "enum", "varuint", "varint", "string", "ref", "bytes", "hex", "biguint",
      "array", "optional", "nullable", "default", "struct", "tuple", "union", "alt", "map", "delta", "runs", "planes",
      "dyn", "num", "const", "named", "rec", "self", "lz", "grow",
  };
  const auto i = static_cast<std::size_t>(k);
  return i < kKindCount ? names[i] : std::string_view{};
}

std::string_view category_name(Category c) {
  static constexpr std::string_view names[] = {"number", "string", "boolean", "bigint", "null", "array", "bytes", "object", "any"};
  return names[static_cast<std::size_t>(c)];
}

// ---------------------------------------------------------------- numbers

Type uint_(int bits) {
  Node n = of_kind(Kind::uint_);
  n.bits = static_cast<int>(whole(bits, 1, 53, "uint bits"));
  return make(std::move(n));
}
Type int_(int bits) {
  Node n = of_kind(Kind::int_);
  n.bits = static_cast<int>(whole(bits, 2, 53, "int bits"));
  return make(std::move(n));
}
Type boolean() { return make(of_kind(Kind::bool_)); }

Type fixed(double min, double max, double step, OffGrid off, int k, bool delta) {
  if (!std::isfinite(min) || !std::isfinite(max) || !std::isfinite(step)) bad("fixed(min, max, step) takes finite numbers.");
  if (!(step > 0)) bad("fixed step must be positive (got " + num_text(step) + ").");
  if (!(max > min)) bad("fixed max must be above min (got " + num_text(min) + ".." + num_text(max) + ").");
  const double steps = js_round((max - min) / step);
  if (steps > 4503599627370496.0) bad("fixed(" + num_text(min) + ", " + num_text(max) + ", " + num_text(step) + ") has more than 2^52 steps.");
  if (delta && k < 0) bad("fixed delta needs a Golomb k (the differences are Golomb-coded).");
  Node n = of_kind(Kind::fixed);
  n.min = min, n.max = max, n.step = step, n.off = off, n.delta = delta;
  n.k = static_cast<int>(whole(k, -1, 31, "fixed k"));
  // gridOf(): k / den when 1/step is (within 1e-9) whole -- every decimal step -- so 0.3 is 300 / 1000, never 300 * 0.001.
  Grid& g = n.grid;
  const double inv = 1 / step;
  g.den = std::fabs(inv - js_round(inv)) < 1e-9 * std::max(1.0, inv) ? js_round(inv) : 0;
  g.step = step;
  // (Grid points are whole multiples of the step within [min, max]; a bound a hair off one, by float error, is on it.)
  auto near = [](double x, double& out) {
    if (std::fabs(x - js_round(x)) <= 1e-9 * std::max(1.0, std::fabs(x))) {
      out = js_round(x);
      return true;
    }
    return false;
  };
  if (!near(min / step, g.lo)) g.lo = std::ceil(min / step);
  if (!near(max / step, g.hi)) g.hi = std::floor(max / step);
  g.bits = bits_for(static_cast<std::uint64_t>(g.hi - g.lo + 1));
  // (Powers of ten by exact integer products, not pow.)
  if (g.den != 0) {
    double ten = 1;
    for (int p = 0; p <= 15; ++p, ten *= 10)
      if (std::fmod(ten, g.den) == 0) {
        g.places = p;
        break;
      }
  }
  return make(std::move(n));
}

Type float16() {
  Node n = of_kind(Kind::float_);
  n.bits = 16;
  return make(std::move(n));
}
Type float32() {
  Node n = of_kind(Kind::float_);
  n.bits = 32;
  return make(std::move(n));
}
Type float64() {
  Node n = of_kind(Kind::float_);
  n.bits = 64;
  return make(std::move(n));
}
Type varuint(int k, int group) {
  Node n = of_kind(Kind::varuint);
  n.k = static_cast<int>(whole(k, 0, 31, "varuint k"));
  n.group = static_cast<int>(whole(group, 0, 31, "varuint group"));
  return make(std::move(n));
}
Type varint(int k, int group) {
  Node n = of_kind(Kind::varint);
  n.k = static_cast<int>(whole(k, 0, 31, "varint k"));
  n.group = static_cast<int>(whole(group, 0, 31, "varint group"));
  return make(std::move(n));
}
Type num() { return make(of_kind(Kind::num)); }
Type biguint(int bits) {
  Node n = of_kind(Kind::biguint);
  n.bits = static_cast<int>(whole(bits, 1, 256, "biguint bits"));
  return make(std::move(n));
}

// ---------------------------------------------------------------- choices and text

Type enum_of(json::Array values, std::uint64_t capacity, bool open, bool other) {
  if (values.empty()) bad("An enum needs values.");
  std::set<std::string> seen;
  for (const json::Value& v : values) {
    // (The TypeScript keys duplicates by `${typeof v}:${String(v)}`: 0 and -0 are the same value.)
    std::string key;
    if (v.is_string()) key = "string:" + v.as_string();
    else if (v.is_number()) key = "number:" + num_text(v.as_number());
    else if (v.is_bool()) key = std::string("boolean:") + (v.as_bool() ? "true" : "false");
    else bad("Enum values are strings, numbers or booleans (got " + std::string(v.is_null() ? "object" : "object") + ").");
    if (!seen.insert(key).second) {
      std::string shown;
      if (v.is_number() && !std::isfinite(v.as_number())) shown = "null";
      else shown = json::canonical(v);
      bad("Enum value " + shown + " is listed twice.");
    }
  }
  if (capacity && capacity < values.size()) bad("Enum capacity " + std::to_string(capacity) + " is below its " + std::to_string(values.size()) + " values.");
  Node n = of_kind(Kind::enum_);
  n.capacity = static_cast<std::uint64_t>(whole(static_cast<double>(capacity), 0, 4294967296.0, "enum capacity"));
  n.values = std::move(values);
  n.open = open, n.other = other;
  return make(std::move(n));
}
Type string(std::uint64_t max, bool pack_hex) {
  Node n = of_kind(Kind::string);
  n.limit = static_cast<std::uint64_t>(whole(static_cast<double>(max), 0, 4294967296.0, "string max"));
  n.pack_hex = pack_hex;
  return make(std::move(n));
}
Type ref(std::string table, bool pack_hex) {
  if (table.empty()) bad("ref needs a table name.");
  Node n = of_kind(Kind::ref);
  n.table = std::move(table);
  n.pack_hex = pack_hex;
  return make(std::move(n));
}
Type bytes(std::uint64_t length) {
  Node n = of_kind(Kind::bytes);
  n.length = static_cast<std::uint64_t>(whole(static_cast<double>(length), 0, 4294967296.0, "bytes length"));
  return make(std::move(n));
}
Type hex(std::uint64_t count) {
  Node n = of_kind(Kind::hex);
  n.length = static_cast<std::uint64_t>(whole(static_cast<double>(count), 0, 1048576, "hex bytes"));
  return make(std::move(n));
}
Type constant(json::Value value) {
  Node n = of_kind(Kind::const_);
  n.value = std::move(value);
  return make(std::move(n));
}
Type dyn() { return make(of_kind(Kind::dyn)); }

// ---------------------------------------------------------------- containers

Type array(Type of, std::uint64_t length, std::uint64_t max) {
  if (length && max) bad("An array has a fixed length or a max, not both.");
  Node n = of_kind(Kind::array);
  n.of = std::move(of);
  n.length = static_cast<std::uint64_t>(whole(static_cast<double>(length), 0, 4294967296.0, "array length"));
  n.limit = static_cast<std::uint64_t>(whole(static_cast<double>(max), 0, 4294967296.0, "array max"));
  return make(std::move(n));
}
Type optional(Type of) {
  Node n = of_kind(Kind::optional);
  n.of = std::move(of);
  return make(std::move(n));
}
Type nullable(Type of) {
  Node n = of_kind(Kind::nullable);
  n.of = std::move(of);
  return make(std::move(n));
}
Type with_default(Type of, json::Value value) {
  // (The default must itself be a value of its type: it is written once, as the codec's compile() does.)
  try {
    (void)codec::encode_raw(of, value);
  } catch (const CodecError& e) {
    bad(std::string("withDefault(): the default isn't a value of its type: ") + e.what());
  }
  Node n = of_kind(Kind::default_);
  n.of = std::move(of);
  n.value = std::move(value);
  return make(std::move(n));
}
Type struct_(std::vector<Field> fields, bool open) {
  Node n = of_kind(Kind::struct_);
  n.fields = checked_fields(std::move(fields), "struct");
  n.open = open;
  return make(std::move(n));
}
Type extend(const Type& base, std::vector<Field> fields) {
  if (!base || base->kind != Kind::struct_) bad("extend() takes a struct.");
  if (!base->open) bad("Only an open struct can be extended: declare it struct({...}, { open: true }) from its first version.");
  std::vector<Field> group = checked_fields(std::move(fields), "extend");
  if (group.empty()) bad("extend() needs at least one field.");
  std::set<std::string> names;
  for (const Field& f : base->fields) names.insert(f.name);
  for (const auto& g : base->ext)
    for (const Field& f : g) names.insert(f.name);
  for (const Field& f : group) {
    if (names.count(f.name)) bad("extend(): the struct already has a field " + f.name + ".");
    if (f.type->kind != Kind::optional && f.type->kind != Kind::default_)
      bad("extend(): new field " + f.name + " must be optional() or withDefault() (old data doesn't carry it).");
  }
  Node n = *base;
  n.ext.push_back(std::move(group));
  return make(std::move(n));
}
Type tuple(std::vector<Type> items) {
  Node n = of_kind(Kind::tuple);
  n.items = std::move(items);
  return make(std::move(n));
}
Type union_(std::string tag, std::vector<Field> variants, std::uint64_t capacity) {
  std::vector<Field> list = checked_fields(std::move(variants), "union");
  if (list.empty()) bad("A union needs variants.");
  for (const Field& v : list) {
    if (v.type->kind != Kind::struct_) bad("Union variant " + v.name + " must be a struct.");
    bool clash = std::any_of(v.type->fields.begin(), v.type->fields.end(), [&](const Field& f) { return f.name == tag; });
    for (const auto& g : v.type->ext) clash = clash || std::any_of(g.begin(), g.end(), [&](const Field& f) { return f.name == tag; });
    if (clash) bad("Union variant " + v.name + " has a field called " + tag + ", its tag.");
  }
  if (capacity && capacity < list.size()) bad("Union capacity " + std::to_string(capacity) + " is below its " + std::to_string(list.size()) + " variants.");
  Node n = of_kind(Kind::union_);
  n.tag = std::move(tag);
  n.variants = std::move(list);
  n.capacity = static_cast<std::uint64_t>(whole(static_cast<double>(capacity), 0, 65536, "union capacity"));
  return make(std::move(n));
}
Type alt(std::vector<Type> of) {
  if (of.size() < 2) bad("alt() takes two or more types.");
  std::set<Category> seen;
  for (const Type& t : of) {
    const Category c = category_of(*t);
    if (c == Category::any) bad("alt() branches must have a definite category (not dyn, optional or a recursion).");
    if (!seen.insert(c).second) bad("alt() has two " + std::string(category_name(c)) + " branches: nothing tells them apart.");
  }
  Node n = of_kind(Kind::alt);
  n.items = std::move(of);
  return make(std::move(n));
}
Type map(Type key, Type value, bool sorted) {
  if (category_of(*key) != Category::string) bad("A map's key must be a string type (string, ref, hex or an enum of strings).");
  Node n = of_kind(Kind::map);
  n.key = std::move(key);
  n.map_value = std::move(value);
  n.sorted = sorted;
  return make(std::move(n));
}
Type delta(Type of, int k) {
  const Kind c = of->kind;
  if (c != Kind::uint_ && c != Kind::int_ && c != Kind::varuint && c != Kind::varint && c != Kind::fixed) bad("delta() takes uint, int, varuint, varint or fixed.");
  if (c == Kind::fixed && of->delta) bad("delta() of a fixed that is already delta-coded: give it a plain fixed().");
  Node n = of_kind(Kind::delta);
  n.of = std::move(of);
  n.k = static_cast<int>(whole(k, 0, 31, "delta k"));
  return make(std::move(n));
}
Type runs(Type of) {
  Node n = of_kind(Kind::runs);
  n.of = std::move(of);
  return make(std::move(n));
}
Type lz(Type of, int min) {
  const Category c = category_of(*of);
  if (c != Category::number && c != Category::string && c != Category::boolean) bad("lz() takes numbers, strings or booleans (a scalar type).");
  Node n = of_kind(Kind::lz);
  n.of = std::move(of);
  n.lz_min = static_cast<int>(whole(min, 2, 15, "lz min"));
  return make(std::move(n));
}
Type grow(Type base, Type of) {
  if (!base || base->kind != Kind::array || base->length || !base->limit) bad("grow() takes a base array with a max (and no fixed length).");
  if ((std::uint64_t{1} << bits_for(base->limit + 1)) - 1 <= base->limit)
    bad("grow(): a max of " + std::to_string(base->limit) + " fills its length field; there is no spare length code to grow through.");
  if (category_of(*of) != Category::array) bad("grow(): it grows into an array type.");
  Node n = of_kind(Kind::grow);
  n.base = std::move(base);
  n.of = std::move(of);
  return make(std::move(n));
}
Type planes(int bits) {
  Node n = of_kind(Kind::planes);
  n.bits = static_cast<int>(whole(bits, 1, 32, "planes bits"));
  return make(std::move(n));
}
Type named(std::string name, Type of, std::uint64_t version, std::string doc) {
  if (name.empty()) bad("named() needs a name.");
  Node n = of_kind(Kind::named);
  n.name = std::move(name);
  n.of = std::move(of);
  n.version = static_cast<std::uint64_t>(whole(static_cast<double>(version), 0, 4294967296.0, "version"));
  n.doc = std::move(doc);
  return make(std::move(n));
}
Type rec(Type of) {
  Node n = of_kind(Kind::rec);
  n.of = std::move(of);
  return make(std::move(n));
}
Type self(std::uint64_t depth) {
  Node n = of_kind(Kind::self);
  n.depth = depth;
  return make(std::move(n));
}

Category category_of(const Node& n) {
  switch (n.kind) {
    case Kind::uint_: case Kind::int_: case Kind::fixed: case Kind::float_: case Kind::varuint: case Kind::varint: case Kind::num: return Category::number;
    case Kind::bool_: return Category::boolean;
    case Kind::string: case Kind::ref: case Kind::hex: return Category::string;
    case Kind::biguint: return Category::bigint;
    case Kind::bytes: return Category::bytes;
    case Kind::array: case Kind::delta: case Kind::runs: case Kind::planes: case Kind::tuple: case Kind::lz: case Kind::grow: return Category::array;
    case Kind::struct_: case Kind::union_: case Kind::map: return Category::object;
    case Kind::nullable: return Category::any;
    case Kind::enum_: {
      std::set<Category> c;
      for (const json::Value& v : n.values) c.insert(v.is_string() ? Category::string : v.is_number() ? Category::number : Category::boolean);
      if (n.other) c.insert(Category::string);
      return c.size() == 1 ? *c.begin() : Category::any;
    }
    case Kind::const_:
      return n.value.is_null() ? Category::null
             : n.value.is_array() ? Category::array
             : n.value.is_string() ? Category::string
             : n.value.is_number() ? Category::number
             : n.value.is_bool() ? Category::boolean
                                 : Category::object;
    case Kind::named: case Kind::default_: return category_of(*n.of);
    default: return Category::any;
  }
}

// ---------------------------------------------------------------- the schema of schemas

const Type& schema_schema() {
  static const Type s = [] {
    const std::string NAMES = "$names";
    const Type me = self(0);
    auto field = [&] { return struct_({{"name", ref(NAMES)}, {"type", me}}); };
    auto strs = [](std::initializer_list<const char*> l) {
      json::Array a;
      for (const char* x : l) a.emplace_back(x);
      return a;
    };
    std::vector<Field> variants = {
        {"uint", struct_({{"bits", uint_(6)}})},
        {"int", struct_({{"bits", uint_(6)}})},
        {"bool", struct_({})},
        {"fixed", struct_({{"min", num()}, {"max", num()}, {"step", num()}, {"off", enum_of(strs({"round", "strict", "exact"}))}, {"k", int_(7)}, {"delta", boolean()}})},
        {"float", struct_({{"bits", enum_of(json::Array{json::Value(16), json::Value(32), json::Value(64)})}})},
        {"enum", struct_({{"values", array(alt({string(), num(), boolean()}))}, {"capacity", varuint()}, {"open", boolean()}, {"other", boolean()}})},
        {"varuint", struct_({{"k", uint_(5)}, {"group", uint_(5)}})},
        {"varint", struct_({{"k", uint_(5)}, {"group", uint_(5)}})},
        {"string", struct_({{"max", varuint()}, {"packHex", boolean()}})},
        {"ref", struct_({{"table", ref(NAMES)}, {"packHex", boolean()}})},
        {"bytes", struct_({{"length", varuint()}})},
        {"hex", struct_({{"bytes", varuint()}})},
        {"biguint", struct_({{"bits", uint_(9)}})},
        {"array", struct_({{"of", me}, {"length", varuint()}, {"max", varuint()}})},
        {"optional", struct_({{"of", me}})},
        {"nullable", struct_({{"of", me}})},
        {"default", struct_({{"of", me}, {"value", bytes()}})},
        {"struct", struct_({{"fields", array(field())}, {"open", boolean()}, {"ext", array(array(field()))}})},
        {"tuple", struct_({{"items", array(me)}})},
        {"union", struct_({{"tag", ref(NAMES)}, {"variants", array(field())}, {"capacity", varuint()}})},
        {"alt", struct_({{"of", array(me)}})},
        {"map", struct_({{"key", me}, {"value", me}, {"order", enum_of(strs({"sorted", "kept"}))}})},
        {"delta", struct_({{"of", me}, {"k", uint_(5)}})},
        {"runs", struct_({{"of", me}})},
        {"planes", struct_({{"bits", uint_(6)}})},
        {"dyn", struct_({})},
        {"num", struct_({})},
        {"const", struct_({{"value", dyn()}})},
        {"named", struct_({{"name", ref(NAMES)}, {"version", varuint()}, {"doc", string()}, {"of", me}})},
        {"rec", struct_({{"of", me}})},
        {"self", struct_({{"depth", varuint()}})},
        {"lz", struct_({{"of", me}, {"min", uint_(4)}})},
        {"grow", struct_({{"base", me}, {"of", me}})},
    };
    return named("keel/codec/schema", rec(union_("kind", std::move(variants), 64)), 1, "Every schema, as data: a document can carry its own.");
  }();
  return s;
}

// ---------------------------------------------------------------- records

json::Value to_record(const Type& type, bool docs) {
  using json::Array;
  using json::Object;
  using json::Value;
  const Node& n = *type;
  Value r{Object{}};
  r.set("kind", Value(kind_name(n.kind)));
  auto fl = [&](const std::vector<Field>& fs) {
    Array out;
    for (const Field& f : fs) {
      Value e{Object{}};
      e.set("name", f.name);
      e.set("type", to_record(f.type, docs));
      out.push_back(std::move(e));
    }
    return Value(std::move(out));
  };
  auto big = [](std::uint64_t v) { return Value(static_cast<double>(v)); };
  switch (n.kind) {
    case Kind::uint_: case Kind::int_: case Kind::biguint: case Kind::planes: r.set("bits", n.bits); break;
    case Kind::bool_: case Kind::dyn: case Kind::num: break;
    case Kind::fixed:
      r.set("min", n.min), r.set("max", n.max), r.set("step", n.step);
      r.set("off", Value(n.off == OffGrid::round ? "round" : n.off == OffGrid::strict ? "strict" : "exact"));
      r.set("k", n.k), r.set("delta", n.delta);
      break;
    case Kind::float_: r.set("bits", n.bits); break;
    case Kind::enum_: r.set("values", Value(n.values)), r.set("capacity", big(n.capacity)), r.set("open", n.open), r.set("other", n.other); break;
    case Kind::varuint: case Kind::varint: r.set("k", n.k), r.set("group", n.group); break;
    case Kind::string: r.set("max", big(n.limit)), r.set("packHex", n.pack_hex); break;
    case Kind::ref: r.set("table", n.table), r.set("packHex", n.pack_hex); break;
    case Kind::bytes: r.set("length", big(n.length)); break;
    case Kind::hex: r.set("bytes", big(n.length)); break;
    case Kind::array: r.set("of", to_record(n.of, docs)), r.set("length", big(n.length)), r.set("max", big(n.limit)); break;
    case Kind::optional: case Kind::nullable: case Kind::runs: case Kind::rec: r.set("of", to_record(n.of, docs)); break;
    case Kind::default_: {
      std::vector<std::uint8_t> b;
      try {
        b = codec::encode_raw(n.of, n.value);
      } catch (const CodecError& e) {
        throw SchemaError(std::string("A default can't be written as data: ") + e.what());
      }
      r.set("of", to_record(n.of, docs)), r.set("value", Value("0x" + to_hex(b)));
      break;
    }
    case Kind::struct_: {
      r.set("fields", fl(n.fields)), r.set("open", n.open);
      Array ext;
      for (const auto& g : n.ext) ext.push_back(fl(g));
      r.set("ext", Value(std::move(ext)));
      break;
    }
    case Kind::tuple: {
      Array items;
      for (const Type& t : n.items) items.push_back(to_record(t, docs));
      r.set("items", Value(std::move(items)));
      break;
    }
    case Kind::union_: r.set("tag", n.tag), r.set("variants", fl(n.variants)), r.set("capacity", big(n.capacity)); break;
    case Kind::alt: {
      Array of;
      for (const Type& t : n.items) of.push_back(to_record(t, docs));
      r.set("of", Value(std::move(of)));
      break;
    }
    case Kind::map: r.set("key", to_record(n.key, docs)), r.set("value", to_record(n.map_value, docs)), r.set("order", Value(n.sorted ? "sorted" : "kept")); break;
    case Kind::delta: r.set("of", to_record(n.of, docs)), r.set("k", n.k); break;
    case Kind::const_: r.set("value", n.value); break;
    case Kind::named: r.set("name", n.name), r.set("version", big(n.version)), r.set("doc", docs ? n.doc : std::string()), r.set("of", to_record(n.of, docs)); break;
    case Kind::self: r.set("depth", big(n.depth)); break;
    case Kind::lz: r.set("of", to_record(n.of, docs)), r.set("min", n.lz_min); break;
    case Kind::grow: r.set("base", to_record(n.base, docs)), r.set("of", to_record(n.of, docs)); break;
  }
  return r;
}

namespace {

int int_of(const json::Value& r, const char* key) { return static_cast<int>(r[key].as_number()); }
std::uint64_t u64_of(const json::Value& r, const char* key) { return static_cast<std::uint64_t>(r[key].as_number()); }

std::vector<Field> record_fields(const json::Value& list) {
  std::vector<Field> out;
  std::set<std::string> seen;
  for (const json::Value& f : list.as_array()) {
    const std::string& name = f["name"].as_string();
    if (!seen.insert(name).second) bad("A struct has two fields called " + name + ".");
    out.push_back({name, from_record(f["type"])});
  }
  return out;
}

}  // namespace

Type from_record(const json::Value& r) {
  const std::string& kind = r["kind"].as_string();
  auto of = [&](const char* key = "of") { return from_record(r[key]); };
  if (kind == "uint") return uint_(int_of(r, "bits"));
  if (kind == "int") return int_(int_of(r, "bits"));
  if (kind == "bool") return boolean();
  if (kind == "fixed") {
    const std::string& off = r["off"].as_string();
    if (off != "round" && off != "strict" && off != "exact") bad("fixed off must be \"round\", \"strict\" or \"exact\" (got " + off + ").");
    return fixed(r["min"].as_number(), r["max"].as_number(), r["step"].as_number(), off == "round" ? OffGrid::round : off == "strict" ? OffGrid::strict : OffGrid::exact,
                 int_of(r, "k"), r["delta"].as_bool());
  }
  if (kind == "float") {
    const int bits = int_of(r, "bits");
    return bits == 16 ? float16() : bits == 32 ? float32() : float64();
  }
  if (kind == "enum") return enum_of(r["values"].as_array(), u64_of(r, "capacity"), r["open"].as_bool(), r["other"].as_bool());
  if (kind == "varuint") return varuint(int_of(r, "k"), int_of(r, "group"));
  if (kind == "varint") return varint(int_of(r, "k"), int_of(r, "group"));
  if (kind == "string") return string(u64_of(r, "max"), r["packHex"].as_bool());
  if (kind == "ref") return ref(r["table"].as_string(), r["packHex"].as_bool());
  if (kind == "bytes") return bytes(u64_of(r, "length"));
  if (kind == "hex") return hex(u64_of(r, "bytes"));
  if (kind == "biguint") return biguint(int_of(r, "bits"));
  if (kind == "array") return array(of(), u64_of(r, "length"), u64_of(r, "max"));
  if (kind == "optional") return optional(of());
  if (kind == "nullable") return nullable(of());
  if (kind == "default") {
    // (Built directly, as fromRecord does: the default's value is decoded from its bytes with its own type.)
    const Type t = of();
    const std::string& hex_text = r["value"].as_string();
    std::vector<std::uint8_t> b;
    for (std::size_t i = 2; i + 1 < hex_text.size(); i += 2) b.push_back(static_cast<std::uint8_t>(std::stoi(hex_text.substr(i, 2), nullptr, 16)));
    Node n = of_kind(Kind::default_);
    n.of = t;
    n.value = codec::decode_raw(t, b);
    return make(std::move(n));
  }
  if (kind == "struct") {
    // (Through struct() and extend(): an extension's fields are checked as they were when it was written.)
    Type st = struct_(record_fields(r["fields"]), r["open"].as_bool());
    for (const json::Value& g : r["ext"].as_array()) st = extend(st, record_fields(g));
    return st;
  }
  if (kind == "tuple") {
    std::vector<Type> items;
    for (const json::Value& x : r["items"].as_array()) items.push_back(from_record(x));
    return tuple(std::move(items));
  }
  if (kind == "union") return union_(r["tag"].as_string(), record_fields(r["variants"]), u64_of(r, "capacity"));
  if (kind == "alt") {
    std::vector<Type> items;
    for (const json::Value& x : r["of"].as_array()) items.push_back(from_record(x));
    return alt(std::move(items));
  }
  if (kind == "map") return map(of("key"), of("value"), r["order"].as_string() != "kept");
  if (kind == "delta") return delta(of(), int_of(r, "k"));
  if (kind == "runs") return runs(of());
  if (kind == "planes") return planes(int_of(r, "bits"));
  if (kind == "dyn") return dyn();
  if (kind == "num") return num();
  if (kind == "const") return constant(r["value"]);
  if (kind == "named") return named(r["name"].as_string(), of(), u64_of(r, "version"), r["doc"].as_string());
  if (kind == "rec") return rec(of());
  if (kind == "self") return self(u64_of(r, "depth"));
  if (kind == "lz") return lz(of(), int_of(r, "min"));
  if (kind == "grow") return grow(of("base"), of());
  bad("No schema kind " + json::quote(kind) + ".");
}

std::vector<std::uint8_t> encode_schema(const Type& type, bool docs) { return codec::encode_raw(schema_schema(), to_record(type, docs)); }

Type decode_schema(std::span<const std::uint8_t> bytes) { return from_record(codec::decode_raw(schema_schema(), bytes)); }

std::string schema_id(const Type& type) {
  // (Cached per schema object, as the TypeScript's WeakMap does: a weak pointer tells a live entry from a reused address.)
  static std::mutex lock;
  static std::unordered_map<const Node*, std::pair<std::weak_ptr<const Node>, std::string>> cache;
  {
    std::lock_guard<std::mutex> guard(lock);
    const auto it = cache.find(type.get());
    if (it != cache.end() && it->second.first.lock() == type) return it->second.second;
  }
  std::string id = sha256_hex(encode_schema(type, false));
  std::lock_guard<std::mutex> guard(lock);
  if (cache.size() > 4096)
    for (auto it = cache.begin(); it != cache.end();) it = it->second.first.expired() ? cache.erase(it) : std::next(it);
  cache[type.get()] = {type, id};
  return id;
}

std::string short_id(const Type& type) { return schema_id(type).substr(0, 8); }

}  // namespace keel::schema
