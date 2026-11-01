// The ops behind packages/world: vectors/tools/world-ops.ts, op for op. world.settings saves and reloads at the command a case names.
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/targets.hpp"
#include "keel/world_settings.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::world;

std::string sha_of(std::span<const std::uint8_t> a) { return s(sha256_hex(a)); }
std::string sha_of(const std::vector<double>& a) { return sha_of(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(double))); }
std::string sha_of(const std::string& t) { return sha_of(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(t.data()), t.size())); }

MaybeValue maybe(const Value& v) { return v; }
Value or_undefined(const MaybeValue& v) { return v ? *v : Value(json::Object{{"<undefined>", true}}); }

Value write_json(const WriteResult& r) {
  json::Object o{{"key", r.key}, {"layer", r.layer}, {"ok", r.ok}};
  if (r.changed) o.emplace_back("changed", *r.changed);
  if (!r.ok) {
    o.emplace_back("lockedAt", r.locked_at);
    o.emplace_back("lockedValue", r.locked_value);
    if (r.value) o.emplace_back("value", *r.value);
  }
  return Value(std::move(o));
}
Value explain_json(const Explanation& e) {
  json::Array chain;
  for (const ChainLink& c : e.chain) {
    json::Object o{{"layer", c.layer}, {"value", c.value}, {"locked", c.locked}, {"shadowed", c.shadowed}};
    if (c.note) o.emplace_back("note", *c.note);
    chain.emplace_back(std::move(o));
  }
  json::Object o{{"key", e.key}, {"layer", e.layer ? Value(*e.layer) : Value(nullptr)}, {"locked", e.locked}, {"lockedAt", e.locked_at ? Value(*e.locked_at) : Value(nullptr)}, {"chain", Value(std::move(chain))}};
  if (e.value) o.emplace_back("value", *e.value);
  return Value(std::move(o));
}
SetOptions options_of(const Value& v) {
  SetOptions o;
  if (const Value* x = v.find("lock")) o.lock = x->as_bool();
  if (const Value* x = v.find("note")) o.note = x->as_string();
  if (const Value* x = v.find("force")) o.force = x->as_bool();
  return o;
}
const Value kNull;
const Value& at(const Value& c, std::size_t i) { return i < c.as_array().size() ? c[i] : kNull; }
MaybeThing thing_of(const Value& v) {
  if (v.is_null()) return std::nullopt;
  if (v.is_string()) return Thing(v.as_string());
  std::vector<std::string> tags;
  for (const Value& t : v["tags"].as_array()) tags.push_back(t.as_string());
  return Thing(v["id"].as_string(), std::move(tags));
}
// JSON has no undefined: lock's value slot is left null or missing in the script for it. A null value is set() of null, so the drawn
// script writes "lock" with a value of undefined by leaving it out of the JSON, which JSON.stringify turns to null in an array.
MaybeValue lock_value(const Value& v) { return v.is_null() ? MaybeValue() : MaybeValue(v); }
Value object_or(const Value& start, std::string_view key) {
  const Value* v = start.find(key);
  return v ? *v : Value(json::Object{});
}

Value run_command(Settings& set, const Value& c) {
  const std::string& op = c[std::size_t{0}].as_string();
  const Value& a = at(c, 1);
  const Value& b = at(c, 2);
  const Value& v = at(c, 3);
  const Value& o = at(c, 4);
  const Value& th = at(c, 5);
  try {
    const SetOptions opts = options_of(o);
    if (op == "set") return write_json(set.set(a.as_string(), b.as_string(), v, opts, thing_of(th)));
    if (op == "lock") return write_json(set.lock(a.as_string(), b.as_string(), lock_value(v), opts, thing_of(th)));
    if (op == "unlock") return write_json(set.unlock(a.as_string(), b.as_string()));
    if (op == "unset") return write_json(set.unset(a.as_string(), b.as_string(), opts));
    if (op == "propose") {
      const MaybeValue r = set.propose(a.as_string(), b, thing_of(v));
      return r ? Value(json::Object{{"value", *r}}) : Value(json::Object{});
    }
    if (op == "clearSeed") {
      set.clear_seed();
      return Value(json::Object{});
    }
    if (op == "get") {
      const MaybeValue r = set.get(a.as_string(), thing_of(b), v.is_null() ? MaybeValue() : maybe(v));
      return r ? Value(json::Object{{"value", *r}}) : Value(json::Object{});
    }
    if (op == "has") return Value(json::Array{set.has(a.as_string(), thing_of(b)), set.locked(a.as_string(), thing_of(b))});
    if (op == "section") return set.section(a.as_string(), thing_of(b));
    if (op == "resolved") return set.resolved(thing_of(a));
    if (op == "explain") return explain_json(set.explain(a.as_string(), thing_of(b)));
    if (op == "scope") return set.scope(a.as_string());
    return set.to_json();
  } catch (const std::exception& e) {
    return Value(json::Object{{"threw", std::string(e.what())}});
  }
}

Tokens rule_numbers(const TargetRules& x) {
  Tokens o;
  for (const double v : {x.width, x.height, x.min, x.screen, x.steps, x.dither, x.pattern, x.fov, x.arm, x.particle_size, x.outline, x.ramp_length}) o.push_back(d(v));
  return o;
}

}  // namespace

void add_world_ops(Table& t) {
  t["world.scopes"] = [](const Tokens& in) {
    Tokens out;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& n : list.as_array()) out.push_back(u(is_scope(n.as_string()) ? 1 : 0));
    return out;
  };
  t["world.entries"] = [](const Tokens& in) {
    Tokens out;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& n : list.as_array()) out.push_back(u(is_entry(n) ? 1 : 0));
    return out;
  };
  t["world.config"] = [](const Tokens& in) {
    std::vector<Layer> list;
    const Value names = json::parse(s_of(in.at(0)));
    for (const Value& n : names.as_array()) list.push_back({n.as_string()});
    json::Array out;
    try {
      Config cfg(std::move(list));
      const Value script = json::parse(s_of(in.at(1)));
      for (const Value& c : script.as_array()) {
        const std::string& op = c[std::size_t{0}].as_string();
        try {
          if (op == "set") out.push_back(write_json(cfg.set(c[1].as_string(), c[2].as_string(), c[3], options_of(at(c, 4)))));
          else if (op == "lock") out.push_back(write_json(cfg.lock(c[1].as_string(), c[2].as_string(), lock_value(at(c, 3)), options_of(at(c, 4)))));
          else if (op == "unlock") out.push_back(write_json(cfg.unlock(c[1].as_string(), c[2].as_string())));
          else if (op == "unset") out.push_back(write_json(cfg.unset(c[1].as_string(), c[2].as_string(), options_of(at(c, 4)))));
          else if (op == "explain") out.push_back(explain_json(cfg.explain(c[1].as_string())));
          else out.push_back(cfg.resolved());
        } catch (const std::exception& e) {
          out.emplace_back(json::Object{{"threw", std::string(e.what())}});
        }
      }
      json::Array refusals;
      for (const WriteResult& r : cfg.refusals()) refusals.push_back(write_json(r));
      out.emplace_back(std::move(refusals));
      json::Array keys, layer_names, layers;
      for (const std::string& k : cfg.keys()) keys.emplace_back(k);
      out.emplace_back(std::move(keys));
      for (const std::string& k : cfg.names()) layer_names.emplace_back(k);
      out.emplace_back(std::move(layer_names));
      for (const Layer& l : cfg.layers()) layers.emplace_back(json::Object{{"name", l.name}, {"values", l.values}});
      out.emplace_back(json::Object{{"layers", Value(std::move(layers))}});
    } catch (const std::exception& e) {
      return Tokens{s(std::string("threw: ") + e.what())};
    }
    return Tokens{s(json::canonical(Value(std::move(out))))};
  };
  t["world.settings"] = [](const Tokens& in) {
    const Value start = json::parse(s_of(in.at(0)));
    SettingsOptions o;
    o.engine = object_or(start, "engine");
    o.project = object_or(start, "project");
    o.scene = object_or(start, "scene");
    o.runtime = object_or(start, "runtime");
    if (const Value* x = start.find("scopes"))
      for (const auto& kv : x->as_object()) o.scopes.push_back(kv);
    o.tags_of = [](const std::string& id) -> std::optional<std::vector<std::string>> {
      if (id == "bench-1") return std::vector<std::string>{"seat", "wood"};
      if (id == "cat-1") return std::vector<std::string>{"animal"};
      if (id == "b\xC3\xA4r") return std::vector<std::string>{"animal", "animal", "Z", "a"};
      return std::nullopt;
    };
    Settings set(o);
    const Value script = json::parse(s_of(in.at(1)));
    const auto reload_at = u(in.at(2));
    json::Array out;
    std::uint64_t i = 0;
    for (const Value& c : script.as_array()) {
      out.push_back(run_command(set, c));
      if (++i == reload_at) set.load(json::parse(json::canonical(set.to_json())));
    }
    return Tokens{sha_of(json::canonical(Value(std::move(out)))), s(json::canonical(set.to_json()))};
  };
  t["world.locks"] = [](const Tokens& in) {
    try {
      const auto list = parse_locks(s_of(in.at(0)));
      json::Array a;
      for (const LockText& l : list) a.emplace_back(json::Object{{"scope", l.scope}, {"key", l.key}, {"value", l.value}, {"lock", l.lock}});
      return Tokens{s(stringify(Value(std::move(a)))), s(format_locks(list))};
    } catch (const std::exception& e) {
      return Tokens{s(e.what()), s("")};
    }
  };
  t["world.format"] = [](const Tokens& in) {
    std::vector<LockText> list;
    const Value v = json::parse(s_of(in.at(0)));
    for (const Value& l : v.as_array()) {
      LockText x{l["scope"].as_string(), l["key"].as_string(), l["value"], true};
      if (const Value* k = l.find("lock")) x.lock = k->as_bool();
      list.push_back(std::move(x));
    }
    return Tokens{s(format_locks(list))};
  };
  t["world.seed"] = [](const Tokens& in) {
    Tokens out;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& n : list.as_array()) out.push_back(s(world_seed(n.as_string())));
    return out;
  };
  t["world.stream"] = [](const Tokens& in) {
    NamedStream S(s_of(in.at(0)), s_of(in.at(1)), static_cast<double>(u(in.at(3))));
    std::vector<double> o;
    const auto n = u(in.at(2));
    const std::array<double, 4> weights{1, 2.5, 0.25, 0};
    for (std::uint64_t i = 0; i < n; ++i) {
      const auto k = i % 6;
      if (k == 0) o.push_back(S.f());
      else if (k == 1) o.push_back(S.between(-3, 8));
      else if (k == 2) o.push_back(S.int_(-4, 40));
      else if (k == 3) o.push_back(static_cast<double>(S.pick_index(7)));
      else if (k == 4) o.push_back(S.chance(0.3) ? 1 : 0);
      else o.push_back(static_cast<double>(S.weighted_index(weights)));
    }
    return Tokens{sha_of(o), u(static_cast<std::uint64_t>(S.cursor))};
  };
  t["world.defaults"] = [](const Tokens&) { return Tokens{s(stringify(engine_defaults()))}; };
  t["world.rules"] = [](const Tokens& in) {
    const TargetRules r = target_rules(d(in.at(0)), d(in.at(1)));
    const Value o = json::parse(s_of(in.at(2)));
    const ResolvedRules x = resolve_rules(r, [&](std::string_view k) -> MaybeValue {
      const Value* v = o.find(k);
      return v ? MaybeValue(*v) : MaybeValue();
    });
    Tokens out = rule_numbers(r);
    out.push_back(s(name_of(r.band)));
    out.push_back(s(name_of(r.screen_id)));
    for (const std::string& t2 : rule_numbers(x.rules)) out.push_back(t2);
    for (const std::string& f : x.from) out.push_back(s(f));
    return out;
  };
  t["world.ramps"] = [](const Tokens& in) {
    Tokens out;
    const Value list = json::parse(s_of(in.at(0)));
    for (const Value& e : list.as_array()) {
      const double budget = ramp_budget(e[1].as_number());
      json::Array idx;
      for (const std::size_t i : ramp_indices_for_target(static_cast<std::size_t>(e[std::size_t{0}].as_number()), e[1].as_number())) idx.emplace_back(static_cast<double>(i));
      out.push_back(s(stringify(Value(json::Array{std::isfinite(budget) ? Value(budget) : Value(nullptr), Value(std::move(idx))}))));
    }
    return out;
  };
}

}  // namespace keel::vectors
