// packages/world/src/config.ts, in its order.
#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <set>

#include "keel/world_settings.hpp"

namespace keel::world {
namespace {

struct Resolved {
  Value value;
  bool lock = false;
  std::optional<std::string> note;
};
Resolved entry_of(const Value& raw) {
  if (!is_entry(raw)) return {raw, false, std::nullopt};
  Resolved r{raw["value"], false, std::nullopt};
  if (const Value* l = raw.find("lock")) r.lock = l->is_bool() ? l->as_bool() : l->is_number() ? (l->as_number() != 0 && !std::isnan(l->as_number())) : l->is_string() ? !l->as_string().empty() : !l->is_null();
  if (const Value* n = raw.find("note")) r.note = n->is_string() ? std::optional<std::string>(n->as_string()) : std::nullopt;
  return r;
}

void walk(std::string_view key, const Value& v) {
  if (v.is_number() && !std::isfinite(v.as_number())) throw std::invalid_argument("Config " + std::string(key) + ": values must be JSON (got number).");
  if (v.is_array())
    for (const Value& x : v.as_array()) walk(key, x);
  else if (v.is_object())
    for (const auto& kv : v.as_object()) walk(key, kv.second);
}

void remove_key(Value& values, std::string_view key) {
  auto& o = values.as_object();
  o.erase(std::remove_if(o.begin(), o.end(), [&](const auto& kv) { return kv.first == key; }), o.end());
}
Value entry(const Value& value, bool lock, const std::string& note) {
  json::Object o{{"value", value}};
  if (lock) o.emplace_back("lock", true);
  if (!note.empty()) o.emplace_back("note", note);
  return Value(std::move(o));
}

}  // namespace

bool is_entry(const Value& v) {
  if (!v.is_object() || !v.find("value")) return false;
  for (const auto& kv : v.as_object())
    if (kv.first != "value" && kv.first != "lock" && kv.first != "note") return false;
  return true;
}

Config::Config(std::vector<Layer> list) : list_(std::move(list)) {
  for (const Layer& l : list_) {
    if (!l.values.is_object()) throw std::invalid_argument("Layer " + l.name + ": values must be a plain object.");
    for (const auto& kv : l.values.as_object()) walk(kv.first, is_entry(kv.second) ? kv.second["value"] : kv.second);
  }
  for (std::size_t i = 0; i < list_.size(); ++i)
    for (std::size_t j = 0; j < i; ++j)
      if (list_[i].name == list_[j].name) throw std::logic_error("Two layers are named " + list_[i].name + ".");
}

std::size_t Config::index_of(std::string_view name) const {
  for (std::size_t i = 0; i < list_.size(); ++i)
    if (list_[i].name == name) return i;
  throw std::out_of_range("No layer named " + std::string(name) + ".");
}

int Config::lock_above(std::string_view key, int upto) const {
  for (int i = 0; i <= upto && i < static_cast<int>(list_.size()); ++i) {
    const Value* raw = list_[static_cast<std::size_t>(i)].values.find(key);
    if (raw && entry_of(*raw).lock) return i;
  }
  return -1;
}

Config::Resolved Config::resolve(std::string_view key) const {
  int winner = -1;
  for (int i = 0; i < static_cast<int>(list_.size()); ++i) {
    const Value* raw = list_[static_cast<std::size_t>(i)].values.find(key);
    if (!raw) continue;
    winner = i;
    if (entry_of(*raw).lock) return {i, true};
  }
  return {winner, false};
}

const Value& Config::value_at(int i, std::string_view key) const {
  const Value& raw = *list_[static_cast<std::size_t>(i)].values.find(key);
  return is_entry(raw) ? raw["value"] : raw;
}

WriteResult Config::refuse(std::string_view key, std::string_view layer, int lock_at, const MaybeValue& value) {
  WriteResult r;
  r.ok = false;
  r.key = std::string(key);
  r.layer = std::string(layer);
  r.locked_at = list_[static_cast<std::size_t>(lock_at)].name;
  r.value = value;
  r.locked_value = value_at(lock_at, key);
  refusals_.push_back(r);
  return r;
}

std::vector<std::string> Config::names() const {
  std::vector<std::string> out;
  for (const Layer& l : list_) out.push_back(l.name);
  return out;
}
MaybeValue Config::get(std::string_view key, const MaybeValue& fallback) const {
  const Resolved r = resolve(key);
  return r.at < 0 ? fallback : MaybeValue(value_at(r.at, key));
}
bool Config::has(std::string_view key) const { return resolve(key).at >= 0; }
bool Config::locked(std::string_view key) const { return resolve(key).locked; }

Explanation Config::explain(std::string_view key) const {
  const Resolved r = resolve(key);
  Explanation ex;
  ex.key = std::string(key);
  for (std::size_t i = 0; i < list_.size(); ++i) {
    const Value* raw = list_[i].values.find(key);
    if (!raw) continue;
    const auto e = entry_of(*raw);
    ChainLink c;
    c.layer = list_[i].name;
    c.value = e.value;
    c.locked = e.lock;
    if (e.note && !e.note->empty()) c.note = e.note;
    c.shadowed = r.locked && static_cast<int>(i) > r.at;
    ex.chain.push_back(std::move(c));
  }
  if (r.at >= 0) {
    ex.value = value_at(r.at, key);
    ex.layer = list_[static_cast<std::size_t>(r.at)].name;
  }
  ex.locked = r.locked;
  if (r.locked) ex.locked_at = list_[static_cast<std::size_t>(r.at)].name;
  return ex;
}

WriteResult Config::set(std::string_view layer, std::string_view key, const Value& value, const SetOptions& opts) {
  walk(key, value);
  const auto at = static_cast<int>(index_of(layer));
  const int lock_at = lock_above(key, at);
  if (lock_at >= 0 && !(lock_at == at && opts.force)) return refuse(key, layer, lock_at, value);
  const bool keep_lock = lock_at == at;
  const bool lock = opts.lock || keep_lock;
  list_[static_cast<std::size_t>(at)].values.set(std::string(key), lock || !opts.note.empty() ? entry(value, lock, opts.note) : value);
  WriteResult r;
  r.key = std::string(key);
  r.layer = std::string(layer);
  return r;
}

WriteResult Config::lock(std::string_view layer, std::string_view key, const MaybeValue& value, const SetOptions& opts) {
  const auto at = index_of(layer);
  MaybeValue v = value;
  if (!v) {
    Config upto(std::vector<Layer>(list_.begin(), list_.begin() + static_cast<std::ptrdiff_t>(at) + 1));
    v = upto.get(key);
    if (!v) throw std::out_of_range("Nothing to lock: " + std::string(key) + " is unset at " + std::string(layer) + ".");
  }
  SetOptions o = opts;
  o.lock = true;
  o.force = lock_above(key, static_cast<int>(at) - 1) >= 0 ? opts.force : true;
  return set(layer, key, *v, o);
}

WriteResult Config::unlock(std::string_view layer, std::string_view key) {
  Layer& l = list_[index_of(layer)];
  WriteResult r;
  r.key = std::string(key);
  r.layer = std::string(layer);
  const Value* raw = l.values.find(key);
  if (!raw || !entry_of(*raw).lock) {
    r.changed = false;
    return r;
  }
  const auto e = entry_of(*raw);
  l.values.set(std::string(key), e.note && !e.note->empty() ? Value(json::Object{{"value", e.value}, {"note", *e.note}}) : e.value);
  r.changed = true;
  return r;
}

WriteResult Config::unset(std::string_view layer, std::string_view key, const SetOptions& opts) {
  const auto at = static_cast<int>(index_of(layer));
  const int lock_at = lock_above(key, at);
  if (lock_at >= 0 && !(lock_at == at && opts.force)) return refuse(key, layer, lock_at, std::nullopt);
  remove_key(list_[static_cast<std::size_t>(at)].values, key);
  WriteResult r;
  r.key = std::string(key);
  r.layer = std::string(layer);
  return r;
}

std::vector<std::string> Config::keys() const {
  std::vector<std::string> all;
  for (const Layer& l : list_)
    for (const auto& kv : l.values.as_object())
      if (std::find(all.begin(), all.end(), kv.first) == all.end()) all.push_back(kv.first);
  std::sort(all.begin(), all.end(), [](const std::string& a, const std::string& b) { return json::js_less(a, b); });
  return all;
}
Value Config::resolved() const {
  json::Object out;
  for (const std::string& k : keys()) out.emplace_back(k, *get(k));
  return Value(std::move(out));
}
Value Config::section(std::string_view prefix) const {
  json::Object out;
  const std::string p = std::string(prefix) + ".";
  for (const std::string& k : keys())
    if (k.rfind(p, 0) == 0) out.emplace_back(k.substr(p.size()), *get(k));
  return Value(std::move(out));
}

}  // namespace keel::world
