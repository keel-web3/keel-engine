// packages/codec/src/evolve.ts, and document.ts's base64.
#include <algorithm>
#include <functional>
#include <string>

#include "keel/bits.hpp"
#include "keel/codec.hpp"
#include "keel/schema.hpp"

namespace keel {
namespace schema {
namespace {

using json::Array;
using json::Value;

Value count(std::uint64_t n) { return Value(static_cast<double>(n)); }
Value order(int k) { return Value(static_cast<double>(k)); }
Value number(double n) { return Value(n); }
Value list(std::initializer_list<Value> items) { return Value(Array(items)); }
Value names(const std::vector<Field>& fields) {
  Array out;
  for (const Field& f : fields) out.emplace_back(f.name);
  return Value(std::move(out));
}
std::uint64_t or_count(std::uint64_t capacity, std::size_t n) { return capacity ? capacity : n; }

class Walk {
 public:
  Compatibility out;

  void walk(const Type& w0, const Type& r0, const std::string& p) {
    const Type w = unwrap(w0), r = unwrap(r0);
    if (w->kind == Kind::array && r->kind == Kind::grow) {
      walk(w, r->base, p);
      return;
    }
    if (w->kind == Kind::grow && r->kind == Kind::array) {
      walk(w->base, r, p);
      out.warnings.push_back(at(p) + ": the writer's array has grown; data in its grown layout is past this reader's max.");
      return;
    }
    if (w->kind != r->kind) {
      problem(at(p) + ": written as " + std::string(kind_name(w->kind)) + ", read as " + std::string(kind_name(r->kind)) + ".");
      return;
    }
    const auto eq = [&](const std::string& what, const Value& a, const Value& b) {
      if (a == b) return true;
      problem(at(p) + ": " + what + " " + json::canonical(a) + " written, " + json::canonical(b) + " read.");
      return false;
    };
    const auto fields = [&](const std::vector<Field>& wf, const std::vector<Field>& rf, const std::string& where) {
      if (!eq(where + " fields", names(wf), names(rf))) return;
      for (std::size_t i = 0; i < wf.size(); ++i) walk(wf[i].type, rf[i].type, p + (p.empty() ? "" : ".") + wf[i].name);
    };
    switch (w->kind) {
      case Kind::uint_: case Kind::int_: case Kind::biguint: case Kind::planes:
        eq("bits", number(w->bits), number(r->bits));
        return;
      case Kind::fixed:
        eq("grid", list({number(w->min), number(w->max), number(w->step)}), list({number(r->min), number(r->max), number(r->step)}));
        eq("exactness", Value(w->off == OffGrid::exact), Value(r->off == OffGrid::exact));
        eq("coding (k, delta)", list({order(w->k), Value(w->delta)}), list({order(r->k), Value(r->delta)}));
        return;
      case Kind::float_:
        eq("float bits", number(w->bits), number(r->bits));
        return;
      case Kind::varuint: case Kind::varint:
        eq("varint coding", list({order(w->k), number(w->group)}), list({order(r->k), number(r->group)}));
        return;
      case Kind::string:
        eq("max", count(w->limit), count(r->limit));
        return;
      case Kind::ref:
        eq("table", list({Value(w->table), Value(w->pack_hex)}), list({Value(r->table), Value(r->pack_hex)}));
        return;
      case Kind::bytes:
        eq("length", count(w->length), count(r->length));
        return;
      case Kind::hex:
        eq("bytes", number(static_cast<double>(w->length)), number(static_cast<double>(r->length)));
        return;
      case Kind::bool_: case Kind::dyn: case Kind::num:
        return;
      case Kind::const_:
        eq("constant", w->value, r->value);
        return;
      case Kind::enum_: {
        if (!eq("open", Value(w->open), Value(r->open)) || !eq("other", Value(w->other), Value(r->other))) return;
        const std::uint64_t wc = or_count(w->capacity, w->values.size()), rc = or_count(r->capacity, r->values.size());
        if (!w->open) eq("enum width (bits)", number(bits_for(wc + (w->other ? 1 : 0))), number(bits_for(rc + (r->other ? 1 : 0))));
        if (w->other && wc != rc) problem(at(p) + ": an enum with other: grow it only within a capacity (the \"other\" code moves otherwise).");
        const std::size_t common = std::min(w->values.size(), r->values.size());
        eq("enum values", Value(Array(w->values.begin(), w->values.begin() + static_cast<std::ptrdiff_t>(common))), Value(Array(r->values.begin(), r->values.begin() + static_cast<std::ptrdiff_t>(common))));
        if (w->values.size() > r->values.size()) {
          std::string more;
          for (std::size_t i = common; i < w->values.size(); ++i) more += (i > common ? ", " : "") + json::canonical(w->values[i]);
          out.warnings.push_back(at(p) + ": the writer's enum has " + std::to_string(w->values.size() - r->values.size()) + " value(s) this reader doesn't know (" + more + ").");
        }
        return;
      }
      case Kind::array:
        eq("length", list({count(w->length), count(w->limit)}), list({count(r->length), count(r->limit)}));
        walk(w->of, r->of, p + "[]");
        return;
      case Kind::optional: case Kind::nullable: case Kind::runs: case Kind::rec:
        walk(w->of, r->of, p);
        return;
      case Kind::lz:
        eq("lz min", number(w->lz_min), number(r->lz_min));
        walk(w->of, r->of, p + "[]");
        return;
      case Kind::grow:
        walk(w->base, r->base, p);
        walk(w->of, r->of, p);
        return;
      case Kind::default_:
        eq("default", w->value, r->value);
        walk(w->of, r->of, p);
        return;
      case Kind::delta:
        eq("delta k", order(w->k), order(r->k));
        walk(w->of, r->of, p);
        return;
      case Kind::self:
        eq("recursion depth", number(static_cast<double>(w->depth)), number(static_cast<double>(r->depth)));
        return;
      case Kind::tuple:
        if (eq("tuple length", number(static_cast<double>(w->items.size())), number(static_cast<double>(r->items.size())))) {
          for (std::size_t i = 0; i < w->items.size(); ++i) walk(w->items[i], r->items[i], p + "[" + std::to_string(i) + "]");
        }
        return;
      case Kind::alt:
        if (eq("alt branches", number(static_cast<double>(w->items.size())), number(static_cast<double>(r->items.size())))) {
          for (std::size_t i = 0; i < w->items.size(); ++i) walk(w->items[i], r->items[i], p + "(" + std::to_string(i) + ")");
        }
        return;
      case Kind::map:
        eq("order", Value(w->sorted ? "sorted" : "kept"), Value(r->sorted ? "sorted" : "kept"));
        walk(w->key, r->key, p + "{key}");
        walk(w->map_value, r->map_value, p + "{}");
        return;
      case Kind::union_: {
        eq("tag field", Value(w->tag), Value(r->tag));
        eq("union width (bits)", number(bits_for(or_count(w->capacity, w->variants.size()))), number(bits_for(or_count(r->capacity, r->variants.size()))));
        const std::size_t common = std::min(w->variants.size(), r->variants.size());
        for (std::size_t i = 0; i < common; ++i) {
          const Field& a = w->variants[i];
          const Field& b = r->variants[i];
          if (eq("variant " + std::to_string(i), Value(a.name), Value(b.name))) walk(a.type, b.type, p + "(" + a.name + ")");
        }
        if (w->variants.size() > r->variants.size()) {
          std::string more;
          for (std::size_t i = common; i < w->variants.size(); ++i) more += (i > common ? ", " : "") + w->variants[i].name;
          out.warnings.push_back(at(p) + ": the writer has variant(s) this reader doesn't know (" + more + ").");
        }
        return;
      }
      case Kind::struct_: {
        if (!eq("open", Value(w->open), Value(r->open))) return;
        fields(w->fields, r->fields, "base");
        const std::size_t common = std::min(w->ext.size(), r->ext.size());
        for (std::size_t g = 0; g < common; ++g) fields(w->ext[g], r->ext[g], "extension group " + std::to_string(g + 1));
        return;
      }
      case Kind::named:
        return;  // unwrap took these off.
    }
  }

 private:
  static std::string at(const std::string& p) { return p.empty() ? "(root)" : p; }
  static Type unwrap(const Type& n) { return n->kind == Kind::named ? unwrap(n->of) : n; }
  void problem(std::string text) {
    out.problems.push_back(std::move(text));
    out.ok = false;
  }
};

}  // namespace

Compatibility compatibility(const Type& writer, const Type& reader) {
  Walk walk;
  walk.walk(writer, reader, "");
  return walk.out;
}

}  // namespace schema

namespace {
constexpr std::string_view kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
}

std::string to_base64(std::span<const std::uint8_t> b) {
  std::string out;
  for (std::size_t i = 0; i < b.size(); i += 3) {
    const int n = (b[i] << 16) | ((i + 1 < b.size() ? b[i + 1] : 0) << 8) | (i + 2 < b.size() ? b[i + 2] : 0);
    const std::size_t k = std::min<std::size_t>(3, b.size() - i) + 1;
    for (std::size_t j = 0; j < k; ++j) out += kB64[static_cast<std::size_t>((n >> (18 - 6 * j)) & 63)];
  }
  return out;
}

std::vector<std::uint8_t> from_base64(std::string_view t) {
  std::vector<std::uint8_t> out;
  for (std::size_t i = 0; i < t.size(); i += 4) {
    const std::string_view chunk = t.substr(i, 4);
    int n = 0;
    for (std::size_t j = 0; j < 4; ++j) {
      std::size_t c = 0;
      if (j < chunk.size()) {
        c = kB64.find(chunk[j]);
        if (c == std::string_view::npos) throw CodecError("Not base64url: \"" + std::string(1, chunk[j]) + "\".");
      }
      n = (n << 6) | static_cast<int>(c);
    }
    for (std::size_t j = 0; j + 1 < chunk.size(); ++j) out.push_back(static_cast<std::uint8_t>((n >> (16 - 8 * j)) & 255));
  }
  return out;
}

}  // namespace keel
