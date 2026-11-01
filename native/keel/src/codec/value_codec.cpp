// The generic codec (see keel/codec.hpp): every schema kind of packages/codec/src/codec.ts, read and written over
// keel::json::Value, with codec-primitives.ts's numbers and errors and document.ts's headers. Where the TypeScript compiles a
// closure per schema position, this walks the schema; the two places that depend on "which position" -- a recursion's self
// and a delta-coded fixed's last value -- are kept by the walk's own stack.
//
// Error paths follow the TypeScript's: struct fields and array items add their label and no bit; tuple items, union bodies,
// alt branches, map entries, extension fields, runs, lz items and a delta's first item go through rd(), which also places an
// error that has no bit yet at the bit the field started.
#include <stdexcept>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

#include "keel/codec.hpp"
#include "keel/sha256.hpp"

namespace keel::codec {

using json::Value;
using schema::Category;
using schema::Field;
using schema::Kind;
using schema::Node;
using VP = const Value*;  // a value or undefined (nullptr)

std::size_t Tables::add(const std::string& table, const std::string& s) {
  Strings& t = strings_[table];
  if (const auto it = t.index.find(s); it != t.index.end()) return it->second;
  t.list.push_back(s);
  t.index.emplace(s, t.list.size() - 1);
  return t.list.size() - 1;
}

namespace {

constexpr double kTwo53 = 9007199254740992.0;
constexpr double kTwo51 = 2251799813685248.0;

[[noreturn]] void fail(const std::string& why) { throw CodecError(why); }

/**
 * An error the TypeScript raises outside its codec (TextDecoder's TypeError, new Array's RangeError): the first wrapper turns
 * it into a CodecError with its label but no bit -- under() places a bit only on what is already a CodecError -- so it gets one
 * from the next rd() out, if any.
 */
struct PlainError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// ---------------------------------------------------------------- JavaScript, as the codec sees it

std::string js_num(double x) {
  if (std::isnan(x)) return "NaN";
  if (std::isinf(x)) return x > 0 ? "Infinity" : "-Infinity";
  return json::number_text(x);
}
bool is_integer(double x) { return std::isfinite(x) && x == std::floor(x); }
bool is_safe_integer(double x) { return is_integer(x) && std::fabs(x) <= kTwo53 - 1; }
double js_round(double x) {
  if (!std::isfinite(x) || std::fabs(x) >= 4503599627370496.0) return x;
  double r = std::floor(x);
  if (x - r >= 0.5) r += 1;
  if (r == 0 && std::signbit(x)) return -0.0;
  return r;
}
bool object_is(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
  return a == b && std::signbit(a) == std::signbit(b);
}
double zig(double v) { return v >= 0 ? v * 2 : -v * 2 - 1; }
double unzig(double u) { return std::fmod(u, 2) != 0 ? -(u + 1) / 2 : u / 2; }

/** JSON.stringify for a message (non-finite numbers as null). */
void stringify(std::string& out, const Value& v) {
  if (v.is_number() && !std::isfinite(v.as_number())) {
    out += "null";
    return;
  }
  if (v.is_array()) {
    out += '[';
    bool first = true;
    for (const Value& x : v.as_array()) {
      if (!first) out += ',';
      first = false;
      stringify(out, x);
    }
    out += ']';
    return;
  }
  if (v.is_object()) {
    out += '{';
    bool first = true;
    for (const auto& [k, x] : v.as_object()) {
      if (!first) out += ',';
      first = false;
      json::write_quoted(out, k);
      out += ':';
      stringify(out, x);
    }
    out += '}';
    return;
  }
  json::write_canonical(out, v);
}
std::string stringify(const Value& v) {
  std::string out;
  stringify(out, v);
  return out;
}

/** A string's first 40 UTF-16 units (whole code points), as describe() cuts it. */
std::string cut40(const std::string& s, bool& cut) {
  std::size_t units = 0, i = 0;
  while (i < s.size()) {
    const auto b = static_cast<unsigned char>(s[i]);
    const std::size_t len = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : 4;
    const std::size_t u = len == 4 ? 2 : 1;
    if (units + u > 40) break;
    units += u;
    i += len;
  }
  cut = i < s.size();
  return s.substr(0, i);
}
/** describe(): a value in a message. */
std::string describe(VP v) {
  if (!v) return "undefined";
  if (v->is_string()) {
    bool cut = false;
    const std::string head = cut40(v->as_string(), cut);
    return json::quote(cut ? head + "..." : head);
  }
  if (v->is_array()) return "an array of " + std::to_string(v->as_array().size());
  if (v->is_null()) return "null";
  if (v->is_object()) return "an object";
  if (v->is_bool()) return v->as_bool() ? "true" : "false";
  return js_num(v->as_number());
}

bool is_none(VP v) {
  if (!v) return true;
  if (!v->is_object()) return false;
  const auto& o = v->as_object();
  return o.size() == 1 && o[0].first == "$none" && o[0].second.is_bool() && o[0].second.as_bool();
}
Value none() {
  Value v{json::Object{}};
  v.set("$none", true);
  return v;
}

/** An array index key ("0".."4294967294", canonical): JavaScript enumerates these first, ascending. */
bool index_key(const std::string& k, std::uint64_t& n) {
  if (k.empty() || k.size() > 10 || (k.size() > 1 && k[0] == '0')) return false;
  n = 0;
  for (char c : k) {
    if (c < '0' || c > '9') return false;
    n = n * 10 + static_cast<std::uint64_t>(c - '0');
  }
  return n <= 4294967294ull;
}
/** Object.keys order: array indices ascending, then the other keys in insertion order. */
std::vector<const std::pair<std::string, Value>*> js_keys(const json::Object& o) {
  std::vector<std::pair<std::uint64_t, const std::pair<std::string, Value>*>> idx;
  std::vector<const std::pair<std::string, Value>*> rest, out;
  for (const auto& m : o) {
    std::uint64_t n;
    if (index_key(m.first, n)) idx.emplace_back(n, &m);
    else rest.push_back(&m);
  }
  std::sort(idx.begin(), idx.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& [n, m] : idx) out.push_back(m);
  out.insert(out.end(), rest.begin(), rest.end());
  return out;
}

/** same(): deep equality as the codec sees it (numbers by Object.is, objects in any key order). */
bool same(VP a, VP b) {
  if (!a || !b) return a == b;
  if (a->is_number() || b->is_number()) return a->is_number() && b->is_number() && object_is(a->as_number(), b->as_number());
  if (a->type() != b->type()) return false;
  switch (a->type()) {
    case json::Type::null: return true;
    case json::Type::boolean: return a->as_bool() == b->as_bool();
    case json::Type::string: return a->as_string() == b->as_string();
    case json::Type::array: {
      const auto &x = a->as_array(), &y = b->as_array();
      if (x.size() != y.size()) return false;
      for (std::size_t k = 0; k < x.size(); ++k)
        if (!same(&x[k], &y[k])) return false;
      return true;
    }
    case json::Type::object: {
      const auto &x = a->as_object(), &y = b->as_object();
      if (x.size() != y.size()) return false;
      for (const auto& [k, v] : x) {
        VP w = b->find(k);
        if (!w || !same(&v, w)) return false;
      }
      return true;
    }
    default: return false;
  }
}

/** valueCategory() in the JSON view: bytes and big numbers are "0x" strings here, so a string can stand for either. */
Category value_category(VP v) {
  if (!v) return Category::any;
  switch (v->type()) {
    case json::Type::null: return Category::null;
    case json::Type::boolean: return Category::boolean;
    case json::Type::number: return Category::number;
    case json::Type::string: return Category::string;
    case json::Type::array: return Category::array;
    default: return Category::object;
  }
}

/**
 * holds() (codec.ts): whether a schema holds a value as far as its shape goes -- no array longer than its max, no field (but an
 * absent one) that a struct or a union's variant doesn't have. It is what grow() asks of its base layout; anything else wrong
 * with the value (a type, a range) is left for the writer to say, in either layout. `recs`: the rec nodes around `n`.
 */
bool holds(const Node& n, VP v, const std::vector<const Node*>& recs);

bool holds_fields(const Node& st, VP v, const std::string* tag, const std::vector<const Node*>& recs) {
  if (is_none(v) || !v->is_object()) return true;
  auto field = [&](const std::string& name) -> const Field* {
    for (const Field& f : st.fields)
      if (f.name == name) return &f;
    for (const auto& g : st.ext)
      for (const Field& f : g)
        if (f.name == name) return &f;
    return nullptr;
  };
  for (const auto& [key, x] : v->as_object())
    if (!is_none(&x) && !(tag && key == *tag) && !field(key)) return false;
  for (const auto& [key, x] : v->as_object()) {
    const Field* f = is_none(&x) || (tag && key == *tag) ? nullptr : field(key);
    if (f && !holds(*f->type, &x, recs)) return false;
  }
  return true;
}

bool holds(const Node& n, VP v, const std::vector<const Node*>& recs) {
  switch (n.kind) {
    case Kind::named: case Kind::default_: case Kind::optional: return is_none(v) || holds(*n.of, v, recs);
    case Kind::nullable: return is_none(v) || v->is_null() || holds(*n.of, v, recs);
    case Kind::rec: {
      std::vector<const Node*> inner = recs;
      inner.push_back(&n);
      return holds(*n.of, v, inner);
    }
    case Kind::self: {
      if (n.depth >= recs.size()) return true;
      const std::size_t at = recs.size() - 1 - static_cast<std::size_t>(n.depth);
      return holds(*recs[at], v, std::vector<const Node*>(recs.begin(), recs.begin() + static_cast<std::ptrdiff_t>(at)));
    }
    case Kind::array: case Kind::runs: case Kind::lz: {
      if (is_none(v) || !v->is_array()) return true;
      const json::Array& a = v->as_array();
      if (n.kind == Kind::array && n.limit && a.size() > n.limit) return false;
      return std::all_of(a.begin(), a.end(), [&](const Value& x) { return holds(*n.of, &x, recs); });
    }
    case Kind::tuple: {
      if (is_none(v) || !v->is_array()) return true;
      const json::Array& a = v->as_array();
      for (std::size_t k = 0; k < n.items.size(); ++k)
        if (!holds(*n.items[k], k < a.size() ? &a[k] : nullptr, recs)) return false;
      return true;
    }
    case Kind::struct_: return holds_fields(n, v, nullptr, recs);
    case Kind::union_: {
      if (is_none(v) || !v->is_object()) return true;
      VP tag = v->find(n.tag);
      for (const Field& variant : n.variants)
        if (tag && tag->is_string() && variant.name == tag->as_string()) return holds_fields(*variant.type, v, &n.tag, recs);
      return true;
    }
    case Kind::alt: {
      if (is_none(v)) return true;
      const Category cat = value_category(v);
      for (const schema::Type& b : n.items)
        if (schema::category_of(*b) == cat) return holds(*b, v, recs);
      return true;
    }
    case Kind::map: {
      if (is_none(v) || !v->is_object()) return true;
      for (const auto& [key, x] : v->as_object())
        if (!is_none(&x) && !holds(*n.map_value, &x, recs)) return false;
      return true;
    }
    case Kind::grow: return holds(*n.of, v, recs);
    default: return true;
  }
}

/** A Map key for a number (SameValueZero: -0 is 0, every NaN one key). */
std::uint64_t number_key(double v) {
  if (std::isnan(v)) return 0x7FF8000000000000ull;
  if (v == 0) return 0;
  return std::bit_cast<std::uint64_t>(v);
}

bool is_hex_pairs(const std::string& s, bool at_least_one) {
  if (s.size() < 2 || s[0] != '0' || s[1] != 'x' || (s.size() % 2) != 0) return false;
  if (at_least_one && s.size() < 4) return false;
  for (std::size_t i = 2; i < s.size(); ++i)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
  return true;
}
std::vector<std::uint8_t> hex_bytes(const std::string& s) {
  std::vector<std::uint8_t> out;
  auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
  for (std::size_t i = 2; i + 1 < s.size(); i += 2) out.push_back(static_cast<std::uint8_t>(nib(s[i]) * 16 + nib(s[i + 1])));
  return out;
}

// ---------------------------------------------------------------- numbers without a schema (num, dyn)

constexpr double kTen[] = {1, 10, 100, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8};

int places_of(double v) {
  if (!std::isfinite(v) || object_is(v, -0.0) || std::fabs(v) > 1099511627776.0) return 0;
  for (int p = 1; p <= 8; ++p) {
    const double m = js_round(v * kTen[p]);
    if (std::fabs(m) <= kTwo51 && m / kTen[p] == v) return p;
  }
  return 0;
}
bool fround_exact(double v) {
  if (std::isinf(v)) return true;
  if (std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max())) return false;
  return object_is(static_cast<double>(static_cast<float>(v)), v);
}
void write_num(BitWriter& o, double v, int tag_bits) {
  if (is_safe_integer(v) && !object_is(v, -0.0) && std::fabs(v) <= kTwo51) {
    o.bits(0, tag_bits);
    o.golomb(static_cast<std::uint64_t>(zig(v)), 0);
    return;
  }
  if (const int p = places_of(v)) {
    o.bits(1, tag_bits);
    o.bits(static_cast<std::uint64_t>(p - 1), 3);
    o.golomb(static_cast<std::uint64_t>(zig(js_round(v * kTen[p]))), 0);
    return;
  }
  if (std::isnan(v) || fround_exact(v)) {
    o.bits(2, tag_bits);
    o.f32(v);
    return;
  }
  o.bits(3, tag_bits);
  o.f64(v);
}
double read_num(BitReader& i, int tag) {
  if (tag == 0) return unzig(i.golomb(0));
  if (tag == 1) {
    const int p = static_cast<int>(i.bits(3)) + 1;
    const double m = unzig(i.golomb(0));
    const double v = m / kTen[p];
    if (is_integer(v) || places_of(v) != p) fail("A decimal with " + std::to_string(p) + " places that isn't its shortest spelling (not canonical).");
    return v;
  }
  if (tag == 2) return i.f32();
  return i.f64();
}

// ---------------------------------------------------------------- UTF-8

bool decode_utf8(const std::vector<std::uint8_t>& b, std::string& out) {
  out.assign(b.begin(), b.end());
  if (!well_formed_utf8(out)) return false;
  // (TextDecoder drops a leading byte order mark; the TypeScript's ASCII fast path never sees one.)
  if (out.size() >= 3 && out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3);
  return true;
}

// ---------------------------------------------------------------- the walk

/** Run `f`; an error comes out with `label` in front of its path (wr(), and the struct/array fast paths). */
template <class L, class F>
decltype(auto) under(const L& label, F&& f) {
  try {
    return f();
  } catch (const CodecError& e) {
    throw e.under(label);
  } catch (const PlainError& e) {
    throw CodecError(e.what()).under(label);
  }
}
/** rd(): the same, and a CodecError with no bit yet is placed at `start`. */
template <class L, class F>
decltype(auto) under_rd(const L& label, long long start, F&& f) {
  try {
    return f();
  } catch (const CodecError& e) {
    throw e.under(label).at_bit(start);
  } catch (const PlainError& e) {
    throw CodecError(e.what()).under(label);
  }
}

class Walk {
 public:
  Walk(Tables& tables, bool strict) : tables_(tables), strict_(strict) {}

  BitWriter* text = nullptr;  // encoding: the text section
  BitReader* tr = nullptr;    // decoding: the text section

  // ---------------------------------------------------------------- writing

  void write(const Node& n, VP v, BitWriter& o) {
    switch (n.kind) {
      case Kind::uint_: {
        const double k = whole_number(v, "uint(" + std::to_string(n.bits) + ")");
        const double max = std::ldexp(1.0, n.bits);
        if (k < 0 || k >= max) fail(js_num(k) + " is outside uint(" + std::to_string(n.bits) + ")'s 0.." + js_num(max - 1) + ".");
        o.bits(static_cast<std::uint64_t>(k), n.bits);
        return;
      }
      case Kind::int_: {
        const double k = whole_number(v, "int(" + std::to_string(n.bits) + ")");
        const double half = std::ldexp(1.0, n.bits - 1);
        if (k < -half || k >= half) fail(js_num(k) + " is outside int(" + std::to_string(n.bits) + ")'s " + js_num(-half) + ".." + js_num(half - 1) + ".");
        o.bits(static_cast<std::uint64_t>(zig(k)), n.bits);
        return;
      }
      case Kind::bool_:
        if (!v || !v->is_bool()) fail(describe(v) + " is not a boolean.");
        o.boolean(v->as_bool());
        return;
      case Kind::fixed: return write_fixed(n, v, o);
      case Kind::float_: {
        if (!v || !v->is_number()) fail(describe(v) + " is not a number.");
        const double x = v->as_number();
        if (n.bits == 32) {
          if (!std::isnan(x) && !fround_exact(x)) fail(js_num(x) + " is not exactly a float32 (use float64 or fixed()).");
          o.f32(x);
        } else if (n.bits == 16) {
          if (!std::isnan(x) && !object_is(from_half(to_half(x)), x)) fail(js_num(x) + " is not exactly a float16 (use float32, float64 or fixed()).");
          o.f16(x);
        } else {
          o.f64(x);
        }
        return;
      }
      case Kind::varuint: case Kind::varint: {
        const bool sign = n.kind == Kind::varint;
        const double k = whole_number(v, sign ? "varint" : "varuint");
        if (!is_safe_integer(k)) fail(js_num(k) + " is beyond a safe integer.");
        if (!sign && k < 0) fail(js_num(k) + " is negative (a varuint).");
        if (sign && std::fabs(k) > kTwo51) fail(js_num(k) + " is beyond a varint's ±2^51.");
        const auto u = static_cast<std::uint64_t>(sign ? zig(k) : k);
        if (n.group) o.groups(u, n.group);
        else o.golomb(u, n.k);
        return;
      }
      case Kind::num:
        if (!v || !v->is_number()) fail(describe(v) + " is not a number.");
        write_num(o, v->as_number(), 2);
        return;
      case Kind::biguint: {
        // (The JSON view's spelling: "0x" hex; a safe whole number is taken too.)
        std::vector<int> bitsv;  // most significant first
        if (v && v->is_number() && is_safe_integer(v->as_number()) && v->as_number() >= 0) {
          auto x = static_cast<std::uint64_t>(v->as_number());
          for (int b = 63; b >= 0; --b) bitsv.push_back(static_cast<int>((x >> b) & 1));
        } else if (v && v->is_string() && v->as_string().size() > 2 && v->as_string().rfind("0x", 0) == 0 &&
                   std::all_of(v->as_string().begin() + 2, v->as_string().end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); })) {
          for (std::size_t i = 2; i < v->as_string().size(); ++i) {
            const char c = v->as_string()[i];
            const int d = c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
            for (int b = 3; b >= 0; --b) bitsv.push_back((d >> b) & 1);
          }
        } else {
          fail(describe(v) + " is not a bigint (biguint(" + std::to_string(n.bits) + ")).");
        }
        const auto first = std::find(bitsv.begin(), bitsv.end(), 1);
        if (bitsv.end() - first > n.bits) fail(describe(v) + " is outside biguint(" + std::to_string(n.bits) + ").");
        for (int b = n.bits; b > bitsv.end() - first; --b) o.boolean(false);
        for (auto it = first; it != bitsv.end(); ++it) o.boolean(*it == 1);
        return;
      }
      case Kind::enum_: {
        const std::uint64_t limit = n.capacity ? n.capacity : n.values.size();
        const int width = bits_for(limit + (n.other ? 1 : 0));
        std::optional<std::size_t> k;
        if (v)
          for (std::size_t j = 0; j < n.values.size() && !k; ++j) {
            const Value& e = n.values[j];
            if (e.type() != v->type()) continue;
            if (e.is_number() ? (e.as_number() == v->as_number() || (std::isnan(e.as_number()) && std::isnan(v->as_number()))) : e == *v) k = j;
          }
        if (!k) {
          if (n.other && v && v->is_string()) {
            if (n.open) o.golomb(limit, 0);
            else o.bits(limit, width);
            write_string(0, false, v, o);
            return;
          }
          json::Array shown(n.values.begin(), n.values.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(n.values.size(), 12)));
          if (n.values.size() > 12) shown.emplace_back("...");
          fail(describe(v) + " is not one of " + stringify(Value(shown)) + ".");
        }
        if (n.open) o.golomb(*k, 0);
        else o.bits(*k, width);
        return;
      }
      case Kind::string: return write_string(n.limit, n.pack_hex, v, o);
      case Kind::ref: return write_ref(n.table, n.pack_hex, v, o);
      case Kind::bytes: {
        if (!v || !v->is_string() || !is_hex_pairs(v->as_string(), false)) fail(describe(v) + " is not a Uint8Array.");
        const std::vector<std::uint8_t> b = hex_bytes(v->as_string());
        if (n.length) {
          if (b.size() != n.length) fail(std::to_string(b.size()) + " bytes; this is exactly " + std::to_string(n.length) + ".");
        } else {
          o.golomb(b.size(), 0);
        }
        o.bytes(b);
        return;
      }
      case Kind::hex: {
        if (!v || !v->is_string() || !is_hex_pairs(v->as_string(), false)) fail(describe(v) + " is not \"0x\" + lower-case hex byte pairs.");
        const std::vector<std::uint8_t> b = hex_bytes(v->as_string());
        if (n.length) {
          if (b.size() != n.length) fail(std::to_string(b.size()) + " bytes of hex; this is exactly " + std::to_string(n.length) + ".");
        } else {
          o.golomb(b.size(), 0);
        }
        for (std::uint8_t x : b) o.bits(x, 8);
        return;
      }
      case Kind::const_:
        if (!same(v, &n.value)) fail(describe(v) + " is not the constant " + stringify(n.value) + ".");
        return;
      case Kind::dyn: return write_dyn(v, o);
      case Kind::array: {
        if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
        const json::Array& a = v->as_array();
        if (n.length) {
          if (a.size() != n.length) fail(std::to_string(a.size()) + " items; this is exactly " + std::to_string(n.length) + ".");
        } else if (n.limit) {
          if (a.size() > n.limit) fail(std::to_string(a.size()) + " items; the max is " + std::to_string(n.limit) + ".");
          o.bits(a.size(), bits_for(n.limit + 1));
        } else {
          o.golomb(a.size(), 0);
        }
        Place p(*this, 0);
        for (std::size_t k = 0; k < a.size(); ++k) under(k, [&] { write(*n.of, &a[k], o); });
        return;
      }
      case Kind::grow: {
        // (The base layout here, items at place 0; the grown one is `of`'s own, at place 1.)
        const Node& b = *n.base;
        const int lw = bits_for(b.limit + 1);
        if (!holds(b, v, rec_nodes())) {
          o.bits((std::uint64_t{1} << lw) - 1, lw);
          Place p(*this, 1);
          return write(*n.of, v, o);
        }
        if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
        const json::Array& a = v->as_array();
        o.bits(a.size(), lw);
        Place p(*this, 0);
        for (std::size_t k = 0; k < a.size(); ++k) under(k, [&] { write(*b.of, &a[k], o); });
        return;
      }
      case Kind::optional: case Kind::nullable: {
        const bool optional = n.kind == Kind::optional;
        const bool has = optional ? !is_none(v) : !(v && v->is_null());
        if (!optional && !v && n.of->kind != Kind::optional && n.of->kind != Kind::default_) fail("undefined is not a value here (nullable: give null).");
        o.boolean(has);
        Place p(*this, 0);
        if (has) write(*n.of, v, o);
        return;
      }
      case Kind::default_: {
        if (is_none(v) || same(v, &n.value)) {
          o.boolean(false);
          return;
        }
        o.boolean(true);
        Place p(*this, 0);
        write(*n.of, v, o);
        return;
      }
      case Kind::struct_: return write_struct(n, v, o, nullptr);
      case Kind::tuple: {
        if (!v || !v->is_array()) fail(describe(v) + " is not a tuple (an array of " + std::to_string(n.items.size()) + ").");
        const json::Array& a = v->as_array();
        if (a.size() != n.items.size()) fail("A tuple of " + std::to_string(n.items.size()) + "; got " + std::to_string(a.size()) + " items.");
        for (std::size_t k = 0; k < n.items.size(); ++k) {
          Place p(*this, static_cast<std::uint32_t>(k));
          under(k, [&] { write(*n.items[k], &a[k], o); });
        }
        return;
      }
      case Kind::union_: {
        if (!v || !v->is_object()) fail(describe(v) + " is not an object (a union by \"" + n.tag + "\").");
        VP tag = v->find(n.tag);
        std::optional<std::size_t> k;
        if (tag && tag->is_string())
          for (std::size_t j = 0; j < n.variants.size(); ++j)
            if (n.variants[j].name == tag->as_string()) k = j;
        if (!k) {
          std::string names;
          for (std::size_t j = 0; j < n.variants.size(); ++j) names += (j ? ", " : "") + n.variants[j].name;
          fail(n.tag + " " + describe(tag) + " is not one of " + names + ".");
        }
        o.bits(*k, bits_for(n.capacity ? n.capacity : n.variants.size()));
        Place p(*this, static_cast<std::uint32_t>(*k));
        under(n.tag + "(" + tag->as_string() + ")", [&] { write_struct(*n.variants[*k].type, v, o, &n.tag); });
        return;
      }
      case Kind::alt: {
        Category cat = value_category(v);
        std::optional<std::size_t> k;
        for (std::size_t j = 0; j < n.items.size() && !k; ++j)
          if (schema::category_of(*n.items[j]) == cat) k = j;
        // (A "0x" string stands for bytes or a big number when no branch takes strings.)
        if (!k && cat == Category::string)
          for (std::size_t j = 0; j < n.items.size() && !k; ++j) {
            const Category c = schema::category_of(*n.items[j]);
            if (c == Category::bytes || c == Category::bigint) k = j, cat = c;
          }
        if (!k) {
          std::string cats;
          for (std::size_t j = 0; j < n.items.size(); ++j) cats += (j ? ", " : "") + std::string(schema::category_name(schema::category_of(*n.items[j])));
          fail(describe(v) + " (" + std::string(v ? schema::category_name(cat) : "undefined") + ") matches none of " + cats + ".");
        }
        o.bits(*k, bits_for(n.items.size()));
        Place p(*this, static_cast<std::uint32_t>(*k));
        under("(" + std::string(schema::category_name(cat)) + ")", [&] { write(*n.items[*k], v, o); });
        return;
      }
      case Kind::map: {
        if (!v || !v->is_object()) fail(describe(v) + " is not a record.");
        std::vector<const std::pair<std::string, Value>*> keys = js_keys(v->as_object());
        if (n.sorted) std::stable_sort(keys.begin(), keys.end(), [](auto* a, auto* b) { return json::js_less(a->first, b->first); });
        o.golomb(keys.size(), 0);
        for (const auto* m : keys) {
          const Value key(m->first);
          {
            Place p(*this, 0);
            under(m->first + "(key)", [&] { write(*n.key, &key, o); });
          }
          Place p(*this, 1);
          under(m->first, [&] { write(*n.map_value, &m->second, o); });
        }
        return;
      }
      case Kind::delta: return write_delta(n, v, o);
      case Kind::runs: {
        if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
        const json::Array& a = v->as_array();
        o.golomb(a.size(), 0);
        Place p(*this, 0);
        std::size_t k = 0;
        while (k < a.size()) {
          std::size_t j = k + 1;
          while (j < a.size() && same(&a[j], &a[k])) ++j;
          under(k, [&] { write(*n.of, &a[k], o); });
          o.golomb(j - k - 1, 0);
          k = j;
        }
        return;
      }
      case Kind::lz: return write_lz(n, v, o);
      case Kind::planes: {
        if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
        const json::Array& a = v->as_array();
        const double lim = std::ldexp(1.0, n.bits);
        for (std::size_t k = 0; k < a.size(); ++k) {
          const Value& e = a[k];
          if (!e.is_number() || !is_integer(e.as_number()) || e.as_number() < 0 || e.as_number() >= lim)
            throw CodecError(describe(&e) + " is outside planes(" + std::to_string(n.bits) + ")'s 0.." + js_num(lim - 1) + ".").under(k);
        }
        o.golomb(a.size(), 0);
        for (int b = n.bits - 1; b >= 0; --b)
          for (const Value& e : a) o.boolean((static_cast<std::uint64_t>(e.as_number()) >> b) & 1);
        return;
      }
      case Kind::named: {
        Place p(*this, 0);
        return write(*n.of, v, o);
      }
      case Kind::rec: {
        Rec r(*this, n);
        return write(*n.of, v, o);
      }
      case Kind::self: {
        Jump j(*this, n);
        return write(*j.body, v, o);
      }
    }
  }

  // ---------------------------------------------------------------- reading

  /** The value, or nullopt for undefined (an absent optional). */
  std::optional<Value> read(const Node& n, BitReader& i) {
    switch (n.kind) {
      case Kind::uint_: return Value(static_cast<double>(i.bits(n.bits)));
      case Kind::int_: return Value(unzig(static_cast<double>(i.bits(n.bits))));
      case Kind::bool_: return Value(i.boolean());
      case Kind::fixed: return Value(read_fixed(n, i));
      case Kind::float_: return Value(n.bits == 32 ? i.f32() : n.bits == 16 ? i.f16() : i.f64());
      case Kind::varuint: case Kind::varint: {
        const double u = n.group ? i.groups(n.group) : i.golomb(n.k);
        return Value(n.kind == Kind::varint ? unzig(u) : u);
      }
      case Kind::num: return Value(read_num(i, static_cast<int>(i.bits(2))));
      case Kind::biguint: {
        std::string out = "0x";
        std::string digits;
        const int pad = (n.bits + 3) / 4;
        // (Most significant first in 32-bit pieces, as the TypeScript's big(); then its hex, padded to the width.)
        std::vector<int> b(static_cast<std::size_t>(pad * 4), 0);
        std::size_t at = static_cast<std::size_t>(pad * 4 - n.bits);
        for (int left = n.bits; left > 0;) {
          const int take = left > 32 ? 32 : left;
          const std::uint64_t chunk = i.bits(take);
          for (int q = take - 1; q >= 0; --q) b[at++] = static_cast<int>((chunk >> q) & 1);
          left -= take;
        }
        for (int d = 0; d < pad; ++d) {
          const int x = b[static_cast<std::size_t>(d * 4)] * 8 + b[static_cast<std::size_t>(d * 4 + 1)] * 4 + b[static_cast<std::size_t>(d * 4 + 2)] * 2 +
                        b[static_cast<std::size_t>(d * 4 + 3)];
          out += "0123456789abcdef"[x];
        }
        return Value(out);
      }
      case Kind::enum_: {
        const std::uint64_t limit = n.capacity ? n.capacity : n.values.size();
        const int width = bits_for(limit + (n.other ? 1 : 0));
        const double k = n.open ? i.golomb(0) : static_cast<double>(i.bits(width));
        if (n.other && k == static_cast<double>(limit)) return read_string(0, false, i);
        if (k >= static_cast<double>(n.values.size()))
          fail("Enum index " + js_num(k) + " is not a value this reader knows (it knows " + std::to_string(n.values.size()) + ": data from a newer schema?).");
        return n.values[static_cast<std::size_t>(k)];
      }
      case Kind::string: return read_string(n.limit, n.pack_hex, i);
      case Kind::ref: return read_ref(n.table, n.pack_hex, i);
      case Kind::bytes: {
        const double len = n.length ? static_cast<double>(n.length) : i.golomb(0);
        return Value("0x" + to_hex(i.bytes(len)));
      }
      case Kind::hex: {
        const double len = n.length ? static_cast<double>(n.length) : i.golomb(0);
        std::string out = "0x";
        for (double k = 0; k < len; ++k) {
          const auto b = i.bits(8);
          out += "0123456789abcdef"[b >> 4];
          out += "0123456789abcdef"[b & 15];
        }
        return Value(out);
      }
      case Kind::const_: return n.value;
      case Kind::dyn: return read_dyn(i);
      case Kind::array: {
        const double len = n.length ? static_cast<double>(n.length) : n.limit ? static_cast<double>(i.bits(bits_for(n.limit + 1))) : i.golomb(0);
        if (n.limit && len > static_cast<double>(n.limit)) fail(js_num(len) + " items; the max is " + std::to_string(n.limit) + ".");
        // (Items can take no bits at all -- a constant, a one-value enum -- so only an absurd length is refused outright.)
        if (len > 268435456.0) fail(js_num(len) + " items: corrupt data.");
        json::Array out;
        out.reserve(static_cast<std::size_t>(len));
        Place p(*this, 0);
        for (std::size_t k = 0; k < static_cast<std::size_t>(len); ++k) out.push_back(under(k, [&] { return or_none(read(*n.of, i)); }));
        return Value(std::move(out));
      }
      case Kind::grow: {
        const Node& b = *n.base;
        const int lw = bits_for(b.limit + 1);
        const std::uint64_t len = i.bits(lw);
        if (len == (std::uint64_t{1} << lw) - 1) {
          std::optional<Value> v;
          {
            Place p(*this, 1);
            v = read(*n.of, i);
          }
          if (holds(b, v ? &*v : nullptr, rec_nodes())) fail("Written in the grown layout, but the original layout holds it (not canonical).");
          return v;
        }
        if (len > b.limit) fail(std::to_string(len) + " items; the max is " + std::to_string(b.limit) + ".");
        json::Array out;
        out.reserve(static_cast<std::size_t>(len));
        Place p(*this, 0);
        for (std::size_t k = 0; k < len; ++k) out.push_back(under(k, [&] { return or_none(read(*b.of, i)); }));
        return Value(std::move(out));
      }
      case Kind::optional: case Kind::nullable: {
        const bool has = i.boolean();
        Place p(*this, 0);
        if (has) return read(*n.of, i);
        if (n.kind == Kind::optional) return std::nullopt;
        return Value(nullptr);
      }
      case Kind::default_: {
        const bool given = i.boolean();
        Place p(*this, 0);
        return given ? read(*n.of, i) : std::optional<Value>(n.value);
      }
      case Kind::struct_: return read_struct(n, i, nullptr);
      case Kind::tuple: {
        json::Array out;
        for (std::size_t k = 0; k < n.items.size(); ++k) {
          Place p(*this, static_cast<std::uint32_t>(k));
          const long long start = i.at();
          out.push_back(under_rd(k, start, [&] { return or_none(read(*n.items[k], i)); }));
        }
        return Value(std::move(out));
      }
      case Kind::union_: {
        const auto k = i.bits(bits_for(n.capacity ? n.capacity : n.variants.size()));
        if (k >= n.variants.size())
          fail("Union tag " + std::to_string(k) + " is not a variant this reader knows (it knows " + std::to_string(n.variants.size()) + ": data from a newer schema?).");
        const Field& vt = n.variants[k];
        Place p(*this, static_cast<std::uint32_t>(k));
        const long long start = i.at();
        Value body = under_rd(n.tag + "(" + vt.name + ")", start, [&] { return *read_struct(*vt.type, i, &n.tag); });
        Value out{json::Object{}};
        out.set(n.tag, vt.name);
        for (auto& [key, x] : body.as_object()) out.set(key, std::move(x));
        return out;
      }
      case Kind::alt: {
        const auto k = i.bits(bits_for(n.items.size()));
        if (k >= n.items.size()) fail("Alt branch " + std::to_string(k) + " doesn't exist.");
        Place p(*this, static_cast<std::uint32_t>(k));
        const long long start = i.at();
        return under_rd("(" + std::string(schema::category_name(schema::category_of(*n.items[k]))) + ")", start, [&] { return read(*n.items[k], i); });
      }
      case Kind::map: {
        const double count = i.golomb(0);
        Value out{json::Object{}};
        std::vector<std::string> seen;
        std::optional<std::string> last;
        for (double k = 0; k < count; ++k) {
          std::string key;
          {
            Place p(*this, 0);
            const long long start = i.at();
            const std::string label = "#" + js_num(k) + "(key)";
            key = under_rd(label, start, [&] { return or_none(read(*n.key, i)); }).as_string();
          }
          if (std::find(seen.begin(), seen.end(), key) != seen.end()) fail("The key " + json::quote(key) + " is in the map twice.");
          if (n.sorted && last && !json::js_less(*last, key)) fail("Map keys out of order (" + json::quote(*last) + " before " + json::quote(key) + "): not canonical.");
          last = key;
          seen.push_back(key);
          Place p(*this, 1);
          const long long start = i.at();
          std::optional<Value> v = under_rd(key, start, [&] { return read(*n.map_value, i); });
          if (v) out.set(key, std::move(*v));
        }
        return out;
      }
      case Kind::delta: return read_delta(n, i);
      case Kind::runs: {
        const double len = array_length(i.golomb(0));
        json::Array out;
        Place p(*this, 0);
        double k = 0;
        std::optional<Value> prev;
        while (k < len) {
          const long long start = i.at();
          Value v = under_rd(static_cast<std::size_t>(k), start, [&] { return or_none(read(*n.of, i)); });
          if (k > 0 && same(&v, prev ? &*prev : nullptr)) fail("Two runs of the same value at " + js_num(k) + ": not canonical.");
          const double run = i.golomb(0) + 1;
          if (k + run > len) fail("A run of " + js_num(run) + " overruns the " + js_num(len) + " items.");
          for (double j = 0; j < run; ++j) out.push_back(v);
          k += run;
          prev = std::move(v);
        }
        return Value(std::move(out));
      }
      case Kind::lz: {
        const double len = array_length(i.golomb(0));
        json::Array out;
        Place p(*this, 0);
        double k = 0;
        while (k < len) {
          if (i.boolean()) {
            const double dist = i.golomb(0) + 1;
            const double count = i.golomb(0) + n.lz_min;
            if (dist > k) fail("A copy from " + js_num(dist) + " back at item " + js_num(k) + " reaches before the start.");
            if (k + count > len) fail("A copy of " + js_num(count) + " at item " + js_num(k) + " overruns the " + js_num(len) + " items.");
            for (double q = 0; q < count; ++q) out.push_back(Value(out[static_cast<std::size_t>(k + q - dist)]));
            k += count;
          } else {
            const long long start = i.at();
            out.push_back(under_rd(static_cast<std::size_t>(k), start, [&] { return or_none(read(*n.of, i)); }));
            k += 1;
          }
        }
        return Value(std::move(out));
      }
      case Kind::planes: {
        const double len = array_length(i.golomb(0));
        // (More bits than are left: the TypeScript reads them one by one and runs out at the end.)
        if (len * n.bits > static_cast<double>(i.left())) {
          i.skip(static_cast<double>(i.left()));
          (void)i.boolean();
        }
        std::vector<double> out(static_cast<std::size_t>(len), 0);
        for (int b = n.bits - 1; b >= 0; --b) {
          const double m = std::ldexp(1.0, b);
          for (double& x : out)
            if (i.boolean()) x += m;
        }
        json::Array a;
        for (double x : out) a.emplace_back(x);
        return Value(std::move(a));
      }
      case Kind::named: {
        Place p(*this, 0);
        return read(*n.of, i);
      }
      case Kind::rec: {
        Rec r(*this, n);
        return read(*n.of, i);
      }
      case Kind::self: {
        Jump j(*this, n);
        return read(*j.body, i);
      }
    }
    return std::nullopt;
  }

  static Value or_none(std::optional<Value> v) { return v ? std::move(*v) : none(); }

  /** The rec nodes around the walk's place (what holds() resolves a self with). */
  std::vector<const Node*> rec_nodes() const {
    std::vector<const Node*> out;
    for (const Frame& f : recs_) out.push_back(f.node);
    return out;
  }

 private:
  Tables& tables_;
  bool strict_;
  // Where in the schema the walk is (child slots from the root): a delta-coded fixed keeps its last value per place.
  std::vector<std::uint32_t> place_;
  std::map<std::vector<std::uint32_t>, double> last_;
  struct Frame {
    const Node* node;
    std::vector<std::uint32_t> place;
  };
  std::vector<Frame> recs_;

  struct Place {
    Walk& w;
    Place(Walk& walk, std::uint32_t slot) : w(walk) { w.place_.push_back(slot); }
    ~Place() { w.place_.pop_back(); }
  };
  struct Rec {
    Walk& w;
    Rec(Walk& walk, const Node& n) : w(walk) {
      w.recs_.push_back({&n, w.place_});
      w.place_.push_back(0);
    }
    ~Rec() {
      w.place_.pop_back();
      w.recs_.pop_back();
    }
  };
  /** self(depth): run the rec it names, in that rec's own context (its outer recs, its place). */
  struct Jump {
    Walk& w;
    const Node* body;
    std::vector<Frame> above;
    std::vector<std::uint32_t> place;
    Jump(Walk& walk, const Node& n) : w(walk) {
      if (n.depth >= w.recs_.size()) throw schema::SchemaError("A self node (depth " + std::to_string(n.depth) + ") outside its recursive().");
      const std::size_t at = w.recs_.size() - 1 - n.depth;
      above.assign(w.recs_.begin() + static_cast<std::ptrdiff_t>(at) + 1, w.recs_.end());
      w.recs_.resize(at + 1);
      place = w.place_;
      w.place_ = w.recs_.back().place;
      w.place_.push_back(0);
      body = w.recs_.back().node->of.get();
    }
    ~Jump() {
      w.place_ = std::move(place);
      w.recs_.insert(w.recs_.end(), above.begin(), above.end());
    }
  };

  /** new Array(len): JavaScript refuses a length past 2^32 - 1. */
  static double array_length(double len) {
    if (len > 4294967295.0) throw PlainError("Invalid array length");
    return len;
  }

  static double whole_number(VP v, const std::string& what) {
    if (!v || !v->is_number() || !is_integer(v->as_number())) fail(describe(v) + " is not a whole number (" + what + ").");
    return v->as_number();
  }

  // ---- fixed

  static std::string fixed_what(const Node& n) { return "fixed(" + js_num(n.min) + ", " + js_num(n.max) + ", " + js_num(n.step) + ")"; }

  void put_units(const Node& n, double k, BitWriter& o) {
    const schema::Grid& g = n.grid;
    if (n.delta) {
      double& m = last_.try_emplace(place_, 0).first->second;
      const double d = k - m;
      if (d == 0) o.boolean(false);
      else {
        o.boolean(true);
        o.golomb(static_cast<std::uint64_t>(zig(d) - 1), n.k);
      }
      m = k;
    } else if (n.k >= 0) {
      o.golomb(static_cast<std::uint64_t>(g.lo < 0 ? zig(k) : k), n.k);
    } else {
      o.bits(static_cast<std::uint64_t>(k - g.lo), g.bits);
    }
  }

  void write_fixed(const Node& n, VP v, BitWriter& o) {
    if (!v || !v->is_number()) fail(describe(v) + " is not a number (" + fixed_what(n) + ").");
    const double x = v->as_number();
    const schema::Grid& g = n.grid;
    if (n.off == schema::OffGrid::exact) {
      // (On the grid and in range: the step count. Anything else -- off the grid, out of range, -0, NaN -- whole.)
      const double k = std::isfinite(x) ? g.units(x) : NAN;
      if (k >= g.lo && k <= g.hi) {
        double at = g.value(k);
        if (at == 0) at = 0;
        if (object_is(at, x)) {
          o.boolean(false);
          put_units(n, k, o);
          return;
        }
      }
      o.boolean(true);
      o.f64(x);
      return;
    }
    if (!std::isfinite(x)) fail(js_num(x) + " is not a finite number (" + fixed_what(n) + ").");
    const double k = g.units(x);
    if (k < g.lo) fail(js_num(x) + " is below " + fixed_what(n) + "'s min " + js_num(n.min) + ".");
    if (k > g.hi) fail(js_num(x) + " is above " + fixed_what(n) + "'s max " + js_num(n.max) + ".");
    if (n.off == schema::OffGrid::strict && g.value(k) != x) fail(js_num(x) + " is not on " + fixed_what(n) + "'s grid (nearest " + js_num(g.value(k)) + ").");
    put_units(n, k, o);
  }

  double read_fixed(const Node& n, BitReader& i) {
    if (n.off == schema::OffGrid::exact && i.boolean()) return i.f64();
    const schema::Grid& g = n.grid;
    double k;
    if (n.delta) {
      double& m = last_.try_emplace(place_, 0).first->second;
      k = m + (i.boolean() ? unzig(i.golomb(n.k) + 1) : 0);
      if (k < g.lo || k > g.hi) fail(js_num(g.value(k)) + " is outside " + fixed_what(n) + " (corrupt data).");
      m = k;
    } else if (n.k >= 0) {
      const double u = i.golomb(n.k);
      k = g.lo < 0 ? unzig(u) : u;
      if (k < g.lo || k > g.hi) fail(js_num(g.value(k)) + " is outside " + fixed_what(n) + " (corrupt data).");
    } else {
      k = static_cast<double>(i.bits(g.bits)) + g.lo;
    }
    const double v = g.value(k);
    return v == 0 ? 0.0 : v;
  }

  // ---- text

  void write_string(std::uint64_t max, bool pack_hex, VP v, BitWriter& o) {
    if (!v || !v->is_string()) fail(describe(v) + " is not a string.");
    const std::string& s = v->as_string();
    if (pack_hex) {
      const bool packed = is_hex_pairs(s, true);
      o.boolean(packed);
      if (packed) {
        const std::vector<std::uint8_t> b = hex_bytes(s);
        o.golomb(b.size() - 1, 0);
        text->bytes(b);
        return;
      }
    }
    if (!well_formed_utf8(s)) fail("The string has a lone surrogate (not UTF-8 encodable).");
    if (max && s.size() > max) fail("The string is " + std::to_string(s.size()) + " bytes; the max is " + std::to_string(max) + ".");
    if (max) o.bits(s.size(), bits_for(max + 1));
    else o.golomb(s.size(), 0);
    text->bytes(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()));
  }

  Value read_string(std::uint64_t max, bool pack_hex, BitReader& i) {
    if (pack_hex && i.boolean()) {
      const double len = i.golomb(0) + 1;
      std::string out = "0x";
      for (double k = 0; k < len; ++k) {
        const auto b = tr->bits(8);
        out += "0123456789abcdef"[b >> 4];
        out += "0123456789abcdef"[b & 15];
      }
      return Value(out);
    }
    const double len = max ? static_cast<double>(i.bits(bits_for(max + 1))) : i.golomb(0);
    if (max && len > static_cast<double>(max)) fail("The string is " + js_num(len) + " bytes; the max is " + std::to_string(max) + ".");
    std::string s;
    if (!decode_utf8(tr->bytes(len), s)) throw PlainError("The encoded data was not valid for encoding utf-8");
    return Value(std::move(s));
  }

  void write_ref(const std::string& table, bool pack_hex, VP v, BitWriter& o) {
    if (!v || !v->is_string()) fail(describe(v) + " is not a string (ref \"" + table + "\").");
    const std::string& s = v->as_string();
    Tables::Strings& t = tables_.strings(table);
    const std::size_t size = t.list.size();
    if (const auto it = t.index.find(s); it != t.index.end()) {
      o.bits(it->second, bits_for(size + 1));
      return;
    }
    o.bits(size, bits_for(size + 1));
    write_string(0, pack_hex, v, o);
    t.list.push_back(s);
    t.index.emplace(s, size);
  }

  Value read_ref(const std::string& table, bool pack_hex, BitReader& i) {
    Tables::Strings& t = tables_.strings(table);
    const std::size_t size = t.list.size();
    const auto k = i.bits(bits_for(size + 1));
    if (k < size) return Value(t.list[k]);
    if (k > size) fail("Table " + table + " has " + std::to_string(size) + " strings; the data names #" + std::to_string(k) + ".");
    std::string s = read_string(0, pack_hex, i).as_string();
    if (const auto it = t.index.find(s); it != t.index.end())
      fail(json::quote(s) + " written again in full (not canonical: it's table " + table + " #" + std::to_string(it->second) + ").");
    t.list.push_back(s);
    t.index.emplace(s, size);
    return Value(std::move(s));
  }

  // ---- struct

  void write_struct(const Node& n, VP v, BitWriter& o, const std::string* tag_key) {
    if (!v || !v->is_object()) fail(describe(v) + " is not an object.");
    const Value& rec = *v;
    auto field_of = [&](const std::string& name) -> VP {
      VP f = rec.find(name);
      return is_none(f) ? nullptr : f;
    };
    std::size_t given = tag_key && rec.find(*tag_key) ? 1 : 0;
    for (std::size_t k = 0; k < n.fields.size(); ++k) {
      const Field& f = n.fields[k];
      VP fv = field_of(f.name);
      if (fv) ++given;
      Place p(*this, static_cast<std::uint32_t>(k));
      under(f.name, [&] { write(*f.type, fv, o); });
    }
    if (strict_) {
      // (Strict: no fields it doesn't have. The slow path names the stranger.)
      const std::size_t all = rec.as_object().size();
      if (all > given) {
        for (const auto& g : n.ext)
          for (const Field& f : g)
            if (field_of(f.name)) ++given;
        if (all > given) {
          std::vector<std::string> known;
          for (const Field& f : n.fields) known.push_back(f.name);
          for (const auto& g : n.ext)
            for (const Field& f : g) known.push_back(f.name);
          if (tag_key && std::find(known.begin(), known.end(), *tag_key) == known.end()) known.push_back(*tag_key);
          for (const auto* m : js_keys(rec.as_object()))
            if (std::find(known.begin(), known.end(), m->first) == known.end()) {
              std::string list;
              for (std::size_t j = 0; j < known.size(); ++j) list += (j ? ", " : "") + known[j];
              fail("Unknown field " + json::quote(m->first) + " (the fields are " + list + ").");
            }
        }
      }
    }
    if (!n.open) return;
    std::size_t count = n.ext.size();
    auto empty = [&](const std::vector<Field>& g) {
      return std::all_of(g.begin(), g.end(), [&](const Field& f) {
        VP fv = field_of(f.name);
        return !fv || (f.type->kind == Kind::default_ && same(fv, &f.type->value));
      });
    };
    while (count > 0 && empty(n.ext[count - 1])) --count;
    o.golomb(count, 0);
    for (std::size_t g = 0; g < count; ++g) {
      BitWriter s;
      const std::size_t t0 = text->length();
      for (std::size_t j = 0; j < n.ext[g].size(); ++j) {
        const Field& f = n.ext[g][j];
        Place p(*this, static_cast<std::uint32_t>(0x100000 + g * 0x1000 + j));
        VP fv = field_of(f.name);
        under(f.name, [&] { write(*f.type, fv, s); });
      }
      // (Its bits' length and its text's: an old reader skips both.)
      o.golomb(s.length(), 0);
      o.golomb((text->length() - t0) / 8, 0);
      o.append(s);
    }
  }

  std::optional<Value> read_struct(const Node& n, BitReader& i, const std::string* tag_key) {
    Value out{json::Object{}};
    // (A field called "__proto__" sends the TypeScript down its careful path: every field through rd().)
    const bool proto = std::any_of(n.fields.begin(), n.fields.end(), [](const Field& f) { return f.name == "__proto__"; }) ||
                       std::any_of(n.ext.begin(), n.ext.end(), [](const auto& g) { return std::any_of(g.begin(), g.end(), [](const Field& f) { return f.name == "__proto__"; }); }) ||
                       (tag_key && *tag_key == "__proto__");
    for (std::size_t k = 0; k < n.fields.size(); ++k) {
      const Field& f = n.fields[k];
      Place p(*this, static_cast<std::uint32_t>(k));
      std::optional<Value> v;
      if (proto) {
        const long long start = i.at();
        v = under_rd(f.name, start, [&] { return read(*f.type, i); });
      } else {
        v = under(f.name, [&] { return read(*f.type, i); });
      }
      if (v) out.set(f.name, std::move(*v));
    }
    if (!n.open) return out;
    const double count = i.golomb(0);
    for (std::size_t g = 0; static_cast<double>(g) < std::max(count, static_cast<double>(n.ext.size())); ++g) {
      const std::vector<Field>* group = g < n.ext.size() ? &n.ext[g] : nullptr;
      if (static_cast<double>(g) >= count) {
        // (Old data: the fields this group added take their defaults.)
        for (const Field& f : *group)
          if (f.type->kind == Kind::default_) out.set(f.name, f.type->value);
        continue;
      }
      const double len = i.golomb(0);
      const double text_len = i.golomb(0);
      const long long start = i.at();
      const long long t0 = tr->at();
      if (!group) {
        i.skip(len);
        tr->skip(text_len * 8);
        continue;
      }
      for (std::size_t j = 0; j < group->size(); ++j) {
        const Field& f = (*group)[j];
        Place p(*this, static_cast<std::uint32_t>(0x100000 + g * 0x1000 + j));
        const long long s1 = i.at();
        std::optional<Value> v = under_rd(f.name, s1, [&] { return read(*f.type, i); });
        if (v) out.set(f.name, std::move(*v));
      }
      if (static_cast<double>(i.at() - start) != len)
        fail("Extension group " + std::to_string(g + 1) + " is " + js_num(len) + " bits long but its fields read " + std::to_string(i.at() - start) + ".");
      if (static_cast<double>(tr->at() - t0) != text_len * 8)
        fail("Extension group " + std::to_string(g + 1) + " has " + js_num(text_len) + " bytes of text but its fields read " + js_num(static_cast<double>(tr->at() - t0) / 8) + ".");
    }
    return out;
  }

  // ---- delta

  struct DeltaRange {
    const schema::Grid* g = nullptr;
    double lo2, hi;
  };
  static DeltaRange delta_range(const Node& of) {
    DeltaRange r;
    if (of.kind == Kind::fixed) r.g = &of.grid;
    const double lo = r.g ? r.g->lo : (of.kind == Kind::uint_ || of.kind == Kind::varuint) ? 0 : -INFINITY;
    r.hi = r.g ? r.g->hi : of.kind == Kind::uint_ ? std::ldexp(1.0, of.bits) - 1 : of.kind == Kind::int_ ? std::ldexp(1.0, of.bits - 1) - 1 : INFINITY;
    r.lo2 = of.kind == Kind::int_ ? -std::ldexp(1.0, of.bits - 1) : lo;
    return r;
  }

  void write_delta(const Node& n, VP v, BitWriter& o) {
    if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
    const json::Array& a = v->as_array();
    o.golomb(a.size(), 0);
    if (a.empty()) return;
    const DeltaRange r = delta_range(*n.of);
    auto units = [&](const Value& e) { return r.g ? r.g->units(e.as_number()) : e.as_number(); };
    Place p(*this, 0);
    under(std::size_t{0}, [&] { write(*n.of, &a[0], o); });
    double prev = units(a[0]);
    for (std::size_t k = 1; k < a.size(); ++k) {
      BitWriter scratch;
      under(k, [&] { write(*n.of, &a[k], scratch); });
      const double u = units(a[k]);
      o.golomb(static_cast<std::uint64_t>(zig(u - prev)), n.k);
      prev = u;
    }
  }

  Value read_delta(const Node& n, BitReader& i) {
    const double len = array_length(i.golomb(0));
    json::Array out;
    if (len == 0) return Value(std::move(out));
    const DeltaRange r = delta_range(*n.of);
    Place p(*this, 0);
    const long long start = i.at();
    out.push_back(under_rd(std::size_t{0}, start, [&] { return or_none(read(*n.of, i)); }));
    double prev = r.g ? r.g->units(out[0].as_number()) : out[0].as_number();
    for (std::size_t k = 1; static_cast<double>(k) < len; ++k) {
      const long long s1 = i.at();
      const double d = unzig(i.golomb(n.k));
      prev += d;
      if (prev < r.lo2 || prev > r.hi) throw CodecError("A delta walks out of range (" + js_num(prev) + ").").under(k).at_bit(s1);
      double x = r.g ? r.g->value(prev) : prev;
      if (r.g && x == 0) x = 0;
      out.emplace_back(x);
    }
    return Value(std::move(out));
  }

  // ---- lz

  /** The `===` of two lz items. */
  static bool strict_equal(const Value& a, const Value& b) {
    if (a.type() != b.type()) return false;
    if (a.is_number()) return a.as_number() == b.as_number();
    return a == b;
  }
  static std::string lz_key(const json::Array& a, std::size_t p, int min) {
    std::string key;
    for (int q = 0; q < min; ++q) {
      const Value& x = a[p + static_cast<std::size_t>(q)];
      if (x.is_string()) key += "s" + x.as_string();
      else if (x.is_number()) key += js_num(x.as_number());
      else if (x.is_bool()) key += x.as_bool() ? "true" : "false";
      else if (x.is_null()) key += "null";
      else key += "[object]";
      key += '\0';
    }
    return key;
  }

  void write_lz(const Node& n, VP v, BitWriter& o) {
    if (!v || !v->is_array()) fail(describe(v) + " is not an array.");
    const json::Array& a = v->as_array();
    const std::size_t L = a.size();
    const int MIN = n.lz_min;
    constexpr std::size_t WINDOW = 1 << 16;
    constexpr std::size_t CHAIN = 48;
    o.golomb(L, 0);
    // (Hash chains over MIN-item windows; greedy: the longest match, the nearest of equals.)
    std::unordered_map<std::string, std::vector<std::size_t>> heads;
    auto insert = [&](std::size_t p) {
      if (p + static_cast<std::size_t>(MIN) > L) return;
      std::vector<std::size_t>& c = heads[lz_key(a, p, MIN)];
      c.push_back(p);
      if (c.size() > CHAIN * 2) c.erase(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(c.size() - CHAIN));
    };
    Place p(*this, 0);
    std::size_t i = 0;
    while (i < L) {
      std::size_t best_len = 0, best_dist = 0;
      if (i + static_cast<std::size_t>(MIN) <= L) {
        const auto it = heads.find(lz_key(a, i, MIN));
        if (it != heads.end()) {
          const std::vector<std::size_t>& c = it->second;
          std::size_t tries = 0;
          for (std::size_t q = c.size(); q-- > 0 && tries < CHAIN; ++tries) {
            const std::size_t j = c[q];
            if (i - j > WINDOW) break;
            std::size_t len = 0;
            while (i + len < L && strict_equal(a[j + len], a[i + len])) ++len;
            if (len > best_len) {
              best_len = len;
              best_dist = i - j;
              if (i + len == L) break;
            }
          }
        }
      }
      if (best_len >= static_cast<std::size_t>(MIN)) {
        o.boolean(true);
        o.golomb(best_dist - 1, 0);
        o.golomb(best_len - static_cast<std::size_t>(MIN), 0);
        for (std::size_t q = 0; q < best_len; ++q) insert(i + q);
        i += best_len;
      } else {
        o.boolean(false);
        under(i, [&] { write(*n.of, &a[i], o); });
        insert(i);
        i += 1;
      }
    }
  }

  // ---- dyn

  static constexpr const char* kDynTable = "str";
  static constexpr const char* kDynNums = "$dyn";

  static std::string shape_sig(const std::vector<std::string>& keys) {
    std::string sig = "[";
    for (std::size_t k = 0; k < keys.size(); ++k) sig += (k ? "," : "") + json::quote(keys[k]);
    return sig + "]";
  }

  void write_dyn(VP v, BitWriter& o) {
    if (!v) fail("undefined isn't JSON-like (dyn).");
    switch (v->type()) {
      case json::Type::null: o.bits(0, 3); return;
      case json::Type::boolean: o.bits(v->as_bool() ? 2 : 1, 3); return;
      case json::Type::number: {
        const double x = v->as_number();
        if (is_safe_integer(x) && !object_is(x, -0.0) && std::fabs(x) <= kTwo51) {
          o.bits(3, 3);
          o.golomb(static_cast<std::uint64_t>(zig(x)), 0);
          return;
        }
        // (Not a whole number: 2 bits more say which kind -- one seen before (its index), a decimal, a float32, a float64.)
        o.bits(4, 3);
        Tables::Numbers& t = tables_.numbers(kDynNums);
        if (const auto it = t.index.find(number_key(x)); it != t.index.end()) {
          o.bits(0, 2);
          o.bits(it->second, bits_for(t.list.size()));
          return;
        }
        write_num(o, x, 2);
        t.index.emplace(number_key(x), t.list.size());
        t.list.push_back(x);
        return;
      }
      case json::Type::string:
        o.bits(5, 3);
        write_ref(kDynTable, false, v, o);
        return;
      case json::Type::array: {
        o.bits(6, 3);
        const json::Array& a = v->as_array();
        o.golomb(a.size(), 0);
        for (std::size_t k = 0; k < a.size(); ++k) under(k, [&] { write_dyn(&a[k], o); });
        return;
      }
      case json::Type::object: {
        const auto members = js_keys(v->as_object());
        std::vector<std::string> keys;
        for (const auto* m : members) keys.push_back(m->first);
        o.bits(7, 3);
        // (Its shape: the same keys in the same order as an object before -- that shape's index; else the keys, and it joins.)
        Tables::Shapes& t = tables_.shapes(kDynNums);
        const std::string sig = shape_sig(keys);
        const auto it = keys.empty() ? t.index.end() : t.index.find(sig);
        if (it != t.index.end()) {
          o.boolean(true);
          o.bits(it->second, bits_for(t.list.size()));
        } else {
          o.boolean(false);
          o.golomb(keys.size(), 0);
          for (const std::string& k : keys) {
            const Value kv(k);
            write_ref(kDynTable, false, &kv, o);
          }
          if (!keys.empty()) {
            t.index.emplace(sig, t.list.size());
            t.list.push_back(keys);
          }
        }
        for (const auto* m : members) under(m->first, [&] { write_dyn(&m->second, o); });
        return;
      }
    }
  }

  Value read_dyn(BitReader& i) {
    const auto tag = i.bits(3);
    switch (tag) {
      case 0: return Value(nullptr);
      case 1: return Value(false);
      case 2: return Value(true);
      case 3: return Value(unzig(i.golomb(0)));
      case 4: {
        const int k = static_cast<int>(i.bits(2));
        Tables::Numbers& t = tables_.numbers(kDynNums);
        if (k == 0) {
          const auto at = i.bits(bits_for(t.list.size()));
          if (at >= t.list.size()) fail("The number #" + std::to_string(at) + " again, of " + std::to_string(t.list.size()) + ".");
          return Value(t.list[at]);
        }
        const double v = read_num(i, k);
        if (t.index.count(number_key(v))) fail("A number written again in full (not canonical: it repeats by index).");
        t.index.emplace(number_key(v), t.list.size());
        t.list.push_back(v);
        return Value(v);
      }
      case 5: return read_ref(kDynTable, false, i);
      case 6: {
        const double len = array_length(i.golomb(0));
        json::Array out;
        for (double k = 0; k < len; ++k) out.push_back(read_dyn(i));
        return Value(std::move(out));
      }
      default: {
        Tables::Shapes& t = tables_.shapes(kDynNums);
        std::vector<std::string> keys;
        if (i.boolean()) {
          const auto at = i.bits(bits_for(t.list.size()));
          if (at >= t.list.size()) fail("Object shape #" + std::to_string(at) + " of " + std::to_string(t.list.size()) + ".");
          keys = t.list[at];
        } else {
          const double count = i.golomb(0);
          for (double k = 0; k < count; ++k) {
            std::string key = read_ref(kDynTable, false, i).as_string();
            if (std::find(keys.begin(), keys.end(), key) != keys.end()) fail("The key " + json::quote(key) + " is in the object twice.");
            keys.push_back(std::move(key));
          }
          if (count > 0) {
            const std::string sig = shape_sig(keys);
            if (t.index.count(sig)) fail("An object's keys written again in full (not canonical: its shape repeats by index).");
            t.index.emplace(sig, t.list.size());
            t.list.push_back(keys);
          }
        }
        Value out{json::Object{}};
        for (const std::string& key : keys) out.set(key, read_dyn(i));
        return out;
      }
    }
  }
};

// ---------------------------------------------------------------- bodies

void write_body(BitWriter& o, const schema::Type& schema, const Value& value, Tables& tables, bool strict) {
  Walk w(tables, strict);
  BitWriter bits, text;
  w.text = &text;
  w.write(*schema, is_none(&value) ? nullptr : &value, bits);
  std::uint64_t n = text.length() / 8;
  o.align();
  do {
    const std::uint64_t b = n % 128;
    n /= 128;
    o.bits(b | (n > 0 ? 128 : 0), 8);
  } while (n > 0);
  o.append(bits);
  o.align();
  o.append(text);
}

Value read_body(BitReader& i, std::span<const std::uint8_t> bytes, const schema::Type& schema, Tables& tables) {
  i.align();
  const long long s0 = i.at();
  double text_len = 0, scale = 1;
  for (;;) {
    const auto b = i.bits(8);
    text_len += static_cast<double>(b & 127) * scale;
    if (!(b & 128)) break;
    scale *= 128;
    if (scale > 4398046511104.0) throw CodecError("The text length is too long.");
  }
  const std::size_t end = i.end_byte();
  const double follow = static_cast<double>(end) - static_cast<double>(i.at()) / 8;
  if (text_len > follow) throw CodecError("The text section is " + js_num(text_len) + " bytes; only " + js_num(follow) + " follow.", s0);
  BitReader tr(bytes, end - static_cast<std::size_t>(text_len), end);
  i.limit(end - static_cast<std::size_t>(text_len));
  Walk w(tables, true);
  w.tr = &tr;
  Value v;
  try {
    v = Walk::or_none(w.read(*schema, i));
  } catch (const PlainError& e) {
    throw CodecError(e.what());
  }
  if (tr.left() > 0) throw CodecError(std::to_string(tr.left() / 8) + " bytes of text are left unread (not canonical data).", tr.at());
  return v;
}

void finish_reading(BitReader& i) {
  i.align();
  if (i.left() > 0) throw CodecError(std::to_string(i.left() / 8) + " bytes are left after the value (not canonical data).", i.at());
}

}  // namespace

// ---------------------------------------------------------------- the API

std::vector<std::uint8_t> encode_raw(const schema::Type& schema, const Value& value, Tables* tables, bool strict) {
  Tables own;
  BitWriter o;
  write_body(o, schema, value, tables ? *tables : own, strict);
  return o.data();
}

Value decode_raw(const schema::Type& schema, std::span<const std::uint8_t> bytes, Tables* tables) {
  Tables own;
  BitReader i(bytes);
  Value v = read_body(i, bytes, schema, tables ? *tables : own);
  finish_reading(i);
  return v;
}

Header read_header(std::span<const std::uint8_t> bytes) {
  Header h;
  if (!bytes.empty() && bytes[0] == 0xB1 && bytes.size() >= 5) {
    h.mode = HeaderMode::id;
    h.id = to_hex(bytes.subspan(1, 4));
    h.body_byte = 5;
    return h;
  }
  if (!bytes.empty() && bytes[0] == 0xB2) {
    BitReader i(bytes, 1);
    double len = 0, scale = 1;
    for (;;) {
      const auto b = i.bits(8);
      len += static_cast<double>(b & 127) * scale;
      if (!(b & 128)) break;
      scale *= 128;
      if (scale > 562949953421312.0) throw CodecError("A header length is too long.", i.at());
    }
    const auto start = static_cast<std::size_t>(i.at() / 8);
    if (static_cast<double>(start) + len > static_cast<double>(bytes.size()))
      throw CodecError("The header's schema is " + js_num(len) + " bytes; only " + std::to_string(bytes.size() - start) + " follow.", i.at());
    h.mode = HeaderMode::self;
    h.schema = schema::decode_schema(bytes.subspan(start, static_cast<std::size_t>(len)));
    h.id = schema::schema_id(h.schema);
    h.body_byte = start + static_cast<std::size_t>(len);
    return h;
  }
  return h;
}

std::string Registry::add(const schema::Type& schema) {
  const std::string id = schema::schema_id(schema);
  by_key_[id] = schema;
  by_key_[id.substr(0, 8)] = schema;
  if (schema->kind == Kind::named) by_key_[schema->name + "@" + std::to_string(schema->version)] = schema;
  return id;
}

schema::Type Registry::find(const std::string& key) const {
  const auto it = by_key_.find(key);
  return it == by_key_.end() ? nullptr : it->second;
}

std::vector<std::uint8_t> encode(const schema::Type& schema, const Value& value, HeaderMode header, Tables* tables, bool strict) {
  BitWriter o;
  if (header == HeaderMode::id) {
    o.bits(0xB1, 8);
    o.bits(std::stoul(schema::short_id(schema), nullptr, 16), 32);
  } else if (header == HeaderMode::self) {
    const std::vector<std::uint8_t> s = schema::encode_schema(schema);
    o.bits(0xB2, 8);
    std::uint64_t n = s.size();
    do {
      const std::uint64_t b = n % 128;
      n /= 128;
      o.bits(b | (n > 0 ? 128 : 0), 8);
    } while (n > 0);
    o.bytes(s);
  }
  Tables own;
  write_body(o, schema, value, tables ? *tables : own, strict);
  return o.data();
}

Value decode(const schema::Type& schema, std::span<const std::uint8_t> bytes, const Registry* registry, Tables* tables) {
  const Header h = read_header(bytes);
  if (h.mode == HeaderMode::id) {
    const std::string mine = schema::short_id(schema);
    if (h.id != mine) {
      if (!registry || !registry->find(h.id))
        throw CodecError("This document was written with schema " + h.id + ", not this one (" + mine + "), and the registry doesn't know " + h.id + ".");
      throw CodecError("This document's schema " + h.id + " can't be read as " + mine + ": KEEL native reads a document only with the schema it was written with.");
    }
  }
  if (h.mode == HeaderMode::self && h.id != schema::schema_id(schema))
    throw CodecError("This document's schema " + h.id.substr(0, 8) + " can't be read as " + schema::short_id(schema) + ": KEEL native reads a document only with the schema it was written with.");
  Tables own;
  BitReader i(bytes, h.body_byte);
  Value v = read_body(i, bytes, schema, tables ? *tables : own);
  finish_reading(i);
  return v;
}

Document read_document(std::span<const std::uint8_t> bytes, const Registry* registry) {
  Document d;
  d.header = read_header(bytes);
  if (d.header.mode == HeaderMode::self) d.schema = d.header.schema;
  else if (d.header.mode == HeaderMode::id && registry) d.schema = registry->find(d.header.id);
  if (!d.schema)
    throw CodecError(d.header.mode == HeaderMode::none ? std::string("This data has no header: say which schema it is (decodeRaw).")
                                                       : "Schema " + d.header.id + " isn't in the registry (ask the pack that wrote it, or write documents with header \"self\").");
  Tables own;
  BitReader i(bytes, d.header.body_byte);
  d.value = read_body(i, bytes, d.schema, own);
  finish_reading(i);
  d.id = schema::schema_id(d.schema);
  return d;
}

}  // namespace keel::codec
