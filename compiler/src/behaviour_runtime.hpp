// The attachment reader shared by compiler LJ and generated native mol::Json. No expression evaluation lives here.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#define MOLTEN_BEHAVIOURS(...) __VA_ARGS__ inline constexpr const char* kBehaviourRuntimeCpp = #__VA_ARGS__;
namespace molten {
MOLTEN_BEHAVIOURS(
namespace mol_behaviour {
template<class J> const J& get(const J& j, const std::string& name) {
  for (const auto& f : j.fields) if (f.first == name) return f.second;
  static const J empty;
  return empty;
}
template<class J> J str(const std::string& text) { J j; j.kind = J::Str; j.text = text; return j; }
template<class J> J object(std::vector<std::pair<std::string, J>> fields) { J j; j.kind = J::Obj; j.fields = std::move(fields); return j; }
// JSON numbers use the same IEEE binary64 conversion on Mac, Linux and TS.
template<class J> double number(const J& j) { return std::strtod(j.text.c_str(), nullptr); }
template<class J> bool u32(const J& j, bool nonzero = false) {
  const long double n = number(j);
  return j.kind == J::Num && std::isfinite(n) && n >= (nonzero ? 1 : 0) && n <= 4294967295.0L && std::floor(n) == n;
}
template<class J> bool keys(const J& j, std::initializer_list<const char*> names) {
  if (j.kind != J::Obj) return false;
  std::vector<std::string> seen;
  for (const auto& f : j.fields) {
    bool known = false;
    for (const char* n : names) known = known || f.first == n;
    if (!known || std::find(seen.begin(), seen.end(), f.first) != seen.end()) return false;
    seen.push_back(f.first);
  }
  return true;
}
template<class J> bool same_key(const J& a, const J& b) {
  return a.kind == b.kind && (a.kind == J::Num ? number(a) == number(b) : a.text == b.text);
}
template<class J> bool reference(const J& j) {
  return keys(j, {"kind", "key"}) && j.fields.size() == 2 && get(j, "kind").kind == J::Str && !get(j, "kind").text.empty() && u32(get(j, "key"));
}
template<class J> bool exists(const J& ref, const std::vector<J>& owners) {
  for (const J& row : owners) if (get(row, "kind").text == get(ref, "kind").text && same_key(get(row, "key"), get(ref, "key"))) return true;
  return false;
}
template<class J> std::string context(const J& a) {
  const J& owner = get(a, "owner");
  return get(owner, "kind").text + "#" + get(owner, "key").text + " attachment " + get(a, "id").text + " (" + get(a, "behaviour").text + ")";
}
template<class J> std::string shape(const J& a) {
  if (!keys(a, {"schema", "id", "behaviour", "owner", "fields"}) || a.fields.size() != 5) return "attachment is {schema,id,behaviour,owner,fields}";
  if (get(a, "schema").kind != J::Str || get(a, "schema").text != "molten-behaviour@1") return "unsupported attachment version: expected molten-behaviour@1";
  if (!u32(get(a, "id"), true)) return "id is a nonzero u32";
  if (get(a, "behaviour").kind != J::Str || get(a, "behaviour").text.empty()) return "behaviour is its module-qualified name";
  if (!reference(get(a, "owner"))) return "owner is {kind,key}, with a u32 key";
  if (get(a, "fields").kind != J::Obj) return "fields is an object of overrides";
  std::vector<std::string> fields;
  for (const auto& f : get(a, "fields").fields) {
    if (std::find(fields.begin(), fields.end(), f.first) != fields.end()) return "duplicate override " + f.first;
    fields.push_back(f.first);
  }
  return "";
}
template<class J> const J* named(const J& rows, const std::string& name) {
  for (const J& row : rows.items) if (get(row, "name").text == name) return &row;
  return nullptr;
}
template<class J> std::string fits(const J& v, const J& type, const std::vector<J>& owners) {
  const std::string kind = get(type, "kind").text;
  if (kind == "optional") return v.kind == J::Null ? "" : fits(v, get(type, "element"), owners);
  if (kind == "number") {
    if (v.kind != J::Num || !std::isfinite(number(v))) return "expected a finite number";
    const long double n = number(v);
    if (get(type, "low").kind != J::Null && (n < number(get(type, "low")) || n > number(get(type, "high")))) return "number is outside its type's range";
    const J& frac = get(type, "frac");
    if (frac.kind != J::Null) { const long double raw = std::ldexp(n, int(number(frac))); if (std::floor(raw) != raw) return "number is not on its type's step"; if (std::fabs(raw) > 9007199254740991.0L) return "integer override exceeds exact JSON range"; }
    return "";
  }
  if (kind == "text") return v.kind == J::Str ? "" : "expected text";
  if (kind == "bool") return v.kind == J::Bool ? "" : "expected bool";
  if (kind == "enum") {
    if (v.kind == J::Str) for (const J& value : get(type, "values").items) if (value.text == v.text) return "";
    return "expected a declared enum member";
  }
  if (kind == "vec3") {
    if (v.kind != J::Arr || v.items.size() != 3) return "expected [x,y,z]";
    for (const J& n : v.items) {
      if (n.kind != J::Num || !std::isfinite(number(n))) return "expected finite Vec3 components";
      if (get(type, "element").kind != J::Null) if (std::string why = fits(n, get(type, "element"), owners); !why.empty()) return "Vec3 component: " + why;
    }
    return "";
  }
  if (kind == "object") return reference(v) && exists(v, owners) ? "" : "object reference has no valid level target";
  if (kind == "colour") {
    if (v.kind != J::Obj || v.fields.size() != 4) return "colour is {r,g,b,a}";
    for (const J& field : get(type, "fields").items) {
      const std::string name = get(field, "name").text;
      if (std::string why = fits(get(v, name), get(field, "type"), owners); !why.empty()) return name + ": " + why;
    }
    return "";
  }
  return "unsupported behaviour field type";
}
// Typed JSON conversion, without evaluating expressions. Preserve logical values for schema consumers.
template<class J> J logical(J value, const J& type) {
  const std::string kind = get(type, "kind").text;
  if (kind == "optional") return value.kind == J::Null ? value : logical(value, get(type, "element"));
  if (kind == "number" && value.kind == J::Num && get(type, "floatBits").text == "32") {
    const double n = double(float(number(value)));
    if (std::isfinite(n)) { char text[64]; std::snprintf(text, sizeof text, "%.17g", n); value.text = text; }
  }
  return value;
}
// Fixed-point overrides become the same raw values that the normal spawn reader accepts.
template<class J> J lowered(J value, const J& type) {
  value = logical(std::move(value), type);
  const std::string kind = get(type, "kind").text;
  if (kind == "optional") return value.kind == J::Null ? value : lowered(value, get(type, "element"));
  if (kind == "number" && get(type, "frac").kind != J::Null) {
    const int frac = int(number(get(type, "frac")));
    value.text = std::to_string((long long)std::ldexp(number(value), frac));
  }
  if (kind == "object") for (auto& f : value.fields) if (f.first == "key") f.second.text = std::to_string((unsigned long long)number(f.second));
  if (kind == "colour") for (auto& f : value.fields) {
    const J* field = named(get(type, "fields"), f.first);
    if (field) f.second = lowered(f.second, get(*field, "type"));
  }
  return value;
}
// A behaviour table is never a placed thing or a kind generator, even when identity inputs are supplied.
template<class J> std::string outside(const J& level, const J& schema, const J** record = nullptr) {
  for (const auto& section : std::vector<std::pair<std::string, std::string>>{{"things", "kind"}, {"gens", "gen"}}) {
    for (const J& row : get(level, section.first).items) {
      for (const J& b : get(schema, "behaviours").items) {
        if (get(row, section.second).text != get(b, "table").text) continue;
        if (record) *record = &row;
        const std::string who = section.first == "things" ? get(row, "kind").text + "#" + get(row, "key").text : "generator " + get(row, "id").text;
        return who + ": behaviour rows come from attachments, never " + section.first;
      }
    }
  }
  return "";
}
template<class J> std::string append(const J& level, const J& schema, const std::vector<J>& owners, std::vector<std::pair<std::string, J>>& spawns, std::string* code = nullptr, size_t* index = nullptr) {
  auto bad = [&](const std::string& message, const char* c, size_t i) { if (code) *code = c; if (index) *index = i; return message; };
  const J& rows = get(level, "behaviours");
  if (rows.kind == J::Null) {
    for (const auto& f : level.fields) if (f.first == "behaviours") return bad("behaviours is an array", "MOL1603", 0);
    return "";
  }
  if (rows.kind != J::Arr) return bad("behaviours is an array", "MOL1603", 0);
  std::vector<unsigned long long> ids;
  std::vector<const J*> order;
  for (size_t i = 0; i < rows.items.size(); ++i) {
    const J& a = rows.items[i];
    auto fail = [&](const std::string& why, const char* c = "MOL1603") { return bad(context(a) + ": " + why, c, i); };
    if (std::string why = shape(a); !why.empty()) return fail(why);
    const auto id = (unsigned long long)number(get(a, "id"));
    if (std::find(ids.begin(), ids.end(), id) != ids.end()) return fail("duplicate attachment id");
    ids.push_back(id);
    const J* behaviour = named(get(schema, "behaviours"), get(a, "behaviour").text);
    if (!behaviour) return fail("no loaded behaviour source", "MOL1602");
    const J& owner = get(a, "owner");
    const J* kind = named(get(schema, "kinds"), get(owner, "kind").text);
    if (!kind || get(*kind, "u32").kind != J::Bool || !get(*kind, "u32").yes || !exists(owner, owners)) return fail("owner has no existing u32-keyed level row");
    for (const auto& f : get(a, "fields").fields) {
      const J* field = named(get(*behaviour, "fields"), f.first);
      if (!field) return fail("no mutable field " + f.first);
      if (std::string why = fits(f.second, get(*field, "type"), owners); !why.empty()) return fail(f.first + ": " + why);
    }
    order.push_back(&a);
  }
  std::sort(order.begin(), order.end(), [](const J* a, const J* b) { return number(get(*a, "id")) < number(get(*b, "id")); });
  for (const J* a : order) {
    const J& behaviour = *named(get(schema, "behaviours"), get(*a, "behaviour").text);
    const J& owner = get(*a, "owner");
    J id = get(*a, "id"), key = get(owner, "key");
    id.text = std::to_string((unsigned long long)number(id)); key.text = std::to_string((unsigned long long)number(key));
    J v = object<J>({{"id", id}, {"owner_kind", get(owner, "kind")}, {"owner_key", key}});
    for (const auto& f : get(*a, "fields").fields) {
      const J& field = *named(get(behaviour, "fields"), f.first);
      v.fields.emplace_back(f.first, lowered(f.second, get(field, "type")));
      J yes; yes.kind = J::Bool; yes.yes = true;
      v.fields.emplace_back("mol_override_" + f.first, yes);
    }
    spawns.emplace_back(get(behaviour, "table").text, std::move(v));
  }
  return "";
}
}
)
}  // namespace molten
#undef MOLTEN_BEHAVIOURS
