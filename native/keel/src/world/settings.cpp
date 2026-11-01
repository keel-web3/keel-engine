// packages/world/src/settings.ts, in its order.
#include <stdexcept>
#include <algorithm>
#include <cmath>

#include "keel/world_settings.hpp"

namespace keel::world {
namespace {

bool is_global(std::string_view name) { return std::find(std::begin(GLOBAL_SCOPES), std::end(GLOBAL_SCOPES), name) != std::end(GLOBAL_SCOPES); }

// `.` in a JavaScript regular expression: anything but \n, \r, U+2028 and U+2029.
bool line_end_in(std::string_view s) {
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\n' || s[i] == '\r') return true;
    if (static_cast<unsigned char>(s[i]) == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80 && (static_cast<unsigned char>(s[i + 2]) == 0xA8 || static_cast<unsigned char>(s[i + 2]) == 0xA9)) return true;
  }
  return false;
}
struct Named {
  std::string_view kind, rest;
};
// /^(tag|id|seed):(.+)$/
std::optional<Named> thing_scope(std::string_view name) {
  for (const std::string_view kind : {std::string_view("tag"), std::string_view("id"), std::string_view("seed")}) {
    if (name.size() > kind.size() + 1 && name.substr(0, kind.size()) == kind && name[kind.size()] == ':') {
      const std::string_view rest = name.substr(kind.size() + 1);
      if (!line_end_in(rest)) return Named{kind, rest};
    }
  }
  return std::nullopt;
}
std::vector<std::string> unique_sorted(std::vector<std::string> list) {
  std::sort(list.begin(), list.end(), [](const std::string& a, const std::string& b) { return json::js_less(a, b); });
  list.erase(std::unique(list.begin(), list.end()), list.end());
  return list;
}

}  // namespace

bool is_scope(std::string_view name) { return is_global(name) || thing_scope(name); }

std::vector<std::pair<std::string, Value>>::iterator Settings::find_scope(std::string_view name) {
  return std::find_if(store_.begin(), store_.end(), [&](const auto& s) { return s.first == name; });
}
std::vector<std::pair<std::string, Value>>::const_iterator Settings::find_scope(std::string_view name) const {
  return std::find_if(store_.begin(), store_.end(), [&](const auto& s) { return s.first == name; });
}
void Settings::store_set(std::string_view name, Value values) {
  const auto it = find_scope(name);
  if (it == store_.end()) store_.emplace_back(std::string(name), std::move(values));
  else it->second = std::move(values);
}

Settings::Settings(SettingsOptions o) : lookup_(std::move(o.tags_of)) {
  store_set("engine", std::move(o.engine));
  store_set("project", std::move(o.project));
  store_set("scene", std::move(o.scene));
  store_set("runtime", std::move(o.runtime));
  store_set("seed", Value(json::Object{}));
  for (auto& [name, values] : o.scopes) {
    if (!thing_scope(name)) throw std::out_of_range("\"" + name + "\" is not a thing scope (tag:<tag>, id:<id>).");
    store_set(name, std::move(values));
  }
}

std::vector<std::string> Settings::tags_for(const MaybeThing& thing) const {
  if (!thing) return {};
  if (thing->tags) return unique_sorted(*thing->tags);
  if (!lookup_) return {};
  return unique_sorted(lookup_(thing->id).value_or(std::vector<std::string>{}));
}

Settings::Chain Settings::chain_of(const MaybeThing& thing) const {
  if (!thing) return Chain(std::begin(GLOBAL_SCOPES), std::end(GLOBAL_SCOPES));
  Chain chain{"engine", "project", "scene", "seed", "seed:" + thing->id};
  for (const std::string& t : tags_for(thing)) chain.push_back("tag:" + t);
  chain.push_back("id:" + thing->id);
  chain.emplace_back("runtime");
  return chain;
}

Settings::Chain Settings::chain_up_to(std::string_view scope, const MaybeThing& thing) const {
  if (is_global(scope)) {
    Chain out;
    for (const std::string_view s : GLOBAL_SCOPES) {
      out.emplace_back(s);
      if (s == scope) break;
    }
    return out;
  }
  const Named m = *thing_scope(scope);
  if (m.kind == "tag") return {"engine", "project", "scene", "seed", std::string(scope)};
  const Chain full = chain_of(thing ? thing : MaybeThing(Thing(std::string(m.rest))));
  Chain out;
  for (const std::string& s : full) {
    out.push_back(s);
    if (s == scope) return out;
  }
  // (indexOf -1: slice(0, 0).)
  return {};
}

Config Settings::build(const Chain& chain) const {
  std::vector<Layer> list;
  for (const std::string& name : chain) {
    const auto it = find_scope(name);
    list.push_back({name, it == store_.end() ? Value(json::Object{}) : it->second});
  }
  return Config(std::move(list));
}
const Config& Settings::config_of(const Chain& chain) const {
  std::string sig;
  for (const std::string& s : chain) sig += s + '\x01';
  const auto it = cache_.find(sig);
  if (it != cache_.end()) return it->second;
  return cache_.emplace(sig, build(chain)).first->second;
}
void Settings::touched() {
  version_ += 1;
  cache_.clear();
}

WriteResult Settings::write(std::string_view scope, const std::function<WriteResult(Config&)>& fn, const MaybeThing& thing) {
  if (!is_scope(scope)) throw std::out_of_range("No scope \"" + std::string(scope) + "\" (scopes: engine, project, scene, seed, runtime, tag:<tag>, id:<id>, seed:<id>).");
  Config cfg = build(chain_up_to(scope, thing));
  WriteResult r = fn(cfg);
  if (!r.ok) {
    refusals_.push_back(r);
    return r;
  }
  const Layer& layer = *std::find_if(cfg.layers().begin(), cfg.layers().end(), [&](const Layer& l) { return l.name == scope; });
  if (!layer.values.as_object().empty()) store_set(scope, layer.values);
  else if (!is_global(scope)) {
    const auto it = find_scope(scope);
    if (it != store_.end()) store_.erase(it);
  } else store_set(scope, Value(json::Object{}));
  touched();
  return r;
}

std::vector<std::string> Settings::scopes() const {
  std::vector<std::string> out;
  for (const auto& s : store_) out.push_back(s.first);
  return out;
}
void Settings::use_tags(std::function<std::optional<std::vector<std::string>>(const std::string&)> fn) {
  lookup_ = std::move(fn);
  cache_.clear();
}
MaybeValue Settings::get(std::string_view key, const MaybeThing& thing, const MaybeValue& fallback) const { return config_of(chain_of(thing)).get(key, fallback); }
bool Settings::has(std::string_view key, const MaybeThing& thing) const { return config_of(chain_of(thing)).has(key); }
bool Settings::locked(std::string_view key, const MaybeThing& thing) const { return config_of(chain_of(thing)).locked(key); }
Value Settings::section(std::string_view prefix, const MaybeThing& thing) const { return config_of(chain_of(thing)).section(prefix); }
Value Settings::resolved(const MaybeThing& thing) const { return config_of(chain_of(thing)).resolved(); }
Explanation Settings::explain(std::string_view key, const MaybeThing& thing) const { return config_of(chain_of(thing)).explain(key); }
WriteResult Settings::set(std::string_view scope, std::string_view key, const Value& value, const SetOptions& opts, const MaybeThing& thing) {
  return write(scope, [&](Config& c) { return c.set(scope, key, value, opts); }, thing);
}
WriteResult Settings::lock(std::string_view scope, std::string_view key, const MaybeValue& value, const SetOptions& opts, const MaybeThing& thing) {
  return write(scope, [&](Config& c) { return c.lock(scope, key, value, opts); }, thing);
}
WriteResult Settings::unlock(std::string_view scope, std::string_view key) {
  return write(scope, [&](Config& c) { return c.unlock(scope, key); }, std::nullopt);
}
WriteResult Settings::unset(std::string_view scope, std::string_view key, const SetOptions& opts) {
  return write(scope, [&](Config& c) { return c.unset(scope, key, opts); }, std::nullopt);
}

MaybeValue Settings::propose(std::string_view key, const Value& rolled, const MaybeThing& thing) {
  const std::string scope = thing ? "seed:" + thing->id : "seed";
  const Chain chain = chain_of(thing);
  const Explanation ex = config_of(chain).explain(key);
  const auto index = [&](const std::string& name) { return std::find(chain.begin(), chain.end(), name) - chain.begin(); };
  const auto seed_at = index(scope);
  const auto lock_at = ex.locked ? index(*ex.locked_at) : -1;
  if (!(ex.locked && lock_at <= seed_at)) {
    const auto it = find_scope(scope);
    Value values = it == store_.end() ? Value(json::Object{}) : it->second;
    values.set(std::string(key), rolled);
    store_set(scope, std::move(values));
    touched();
  }
  return get(key, thing);
}

void Settings::clear_seed() {
  store_.erase(std::remove_if(store_.begin(), store_.end(), [](const auto& s) { return s.first == "seed" || s.first.rfind("seed:", 0) == 0; }), store_.end());
  store_set("seed", Value(json::Object{}));
  touched();
}

Value Settings::to_json() const {
  std::vector<std::pair<std::string, Value>> names = store_;
  std::sort(names.begin(), names.end(), [](const auto& a, const auto& b) { return json::js_less(a.first, b.first); });
  json::Object out;
  for (auto& [name, v] : names) {
    json::Object o = v.as_object();
    std::sort(o.begin(), o.end(), [](const auto& a, const auto& b) { return json::js_less(a.first, b.first); });
    out.emplace_back(name, Value(std::move(o)));
  }
  return Value(json::Object{{"scopes", Value(std::move(out))}});
}

void Settings::load(const Value& data) {
  store_.clear();
  for (const std::string_view name : GLOBAL_SCOPES) store_set(name, Value(json::Object{}));
  if (const Value* scopes = data.find("scopes"))
    for (const auto& [name, values] : scopes->as_object()) {
      if (!is_scope(name)) throw std::out_of_range("No scope \"" + name + "\".");
      store_set(name, values);
    }
  touched();
}

Value Settings::scope(std::string_view name) const {
  const auto it = find_scope(name);
  return it == store_.end() ? Value(json::Object{}) : it->second;
}

// ---- locks as text

namespace {

// How many bytes of JavaScript whitespace start `s`, or 0.
std::size_t space_at(std::string_view s) {
  const auto c = static_cast<unsigned char>(s[0]);
  if (c == ' ' || (c >= 9 && c <= 13)) return 1;
  if (c == 0xC2 && s.size() > 1 && static_cast<unsigned char>(s[1]) == 0xA0) return 2;
  if (s.size() < 3) return 0;
  const auto b = static_cast<unsigned char>(s[1]), d = static_cast<unsigned char>(s[2]);
  if (c == 0xE1 && b == 0x9A && d == 0x80) return 3;                                                   // U+1680
  if (c == 0xE2 && b == 0x80 && ((d >= 0x80 && d <= 0x8A) || d == 0xA8 || d == 0xA9 || d == 0xAF)) return 3;  // U+2000..200A, 2028, 2029, 202F
  if (c == 0xE2 && b == 0x81 && d == 0x9F) return 3;                                                   // U+205F
  if (c == 0xE3 && b == 0x80 && d == 0x80) return 3;                                                   // U+3000
  if (c == 0xEF && b == 0xBB && d == 0xBF) return 3;                                                   // U+FEFF
  return 0;
}
std::string_view js_trim(std::string_view s) {
  while (!s.empty()) {
    const std::size_t n = space_at(s);
    if (!n) break;
    s.remove_prefix(n);
  }
  for (bool cut = true; cut && !s.empty();) {
    cut = false;
    for (const std::size_t n : {std::size_t{1}, std::size_t{2}, std::size_t{3}}) {
      if (n <= s.size() && space_at(s.substr(s.size() - n)) == n) {
        s.remove_suffix(n);
        cut = true;
        break;
      }
    }
  }
  return s;
}

void stringify_to(std::string& out, const Value& v) {
  switch (v.type()) {
    case json::Type::null: out += "null"; break;
    case json::Type::boolean: out += v.as_bool() ? "true" : "false"; break;
    case json::Type::number: out += std::isfinite(v.as_number()) ? json::number_text(v.as_number()) : "null"; break;
    case json::Type::string: json::write_quoted(out, v.as_string()); break;
    case json::Type::array: {
      out += '[';
      bool first = true;
      for (const Value& x : v.as_array()) {
        if (!first) out += ',';
        first = false;
        stringify_to(out, x);
      }
      out += ']';
      break;
    }
    case json::Type::object: {
      out += '{';
      bool first = true;
      for (const auto& [k, x] : v.as_object()) {
        if (!first) out += ',';
        first = false;
        json::write_quoted(out, k);
        out += ':';
        stringify_to(out, x);
      }
      out += '}';
      break;
    }
  }
}

}  // namespace

std::string stringify(const Value& value) {
  std::string out;
  stringify_to(out, value);
  return out;
}

std::vector<LockText> parse_locks(std::optional<std::string_view> text) {
  std::vector<LockText> out;
  std::string_view rest = text.value_or("");
  while (true) {
    const std::size_t semi = rest.find(';');
    const std::string_view item = js_trim(rest.substr(0, semi));
    if (!item.empty()) {
      // /^([^/]+)\/([^=]+)=(.*)$/
      const std::size_t slash = item.find('/');
      const std::size_t eq = slash == std::string_view::npos ? slash : item.find('=', slash + 1);
      const bool ok = slash != std::string_view::npos && slash > 0 && eq != std::string_view::npos && eq > slash + 1 && !line_end_in(item.substr(eq + 1));
      if (!ok) throw std::invalid_argument("A lock is scope/key=value (got \"" + std::string(item) + "\").");
      std::string_view raw = item.substr(eq + 1);
      LockText l;
      l.lock = raw.empty() || raw[0] != '~';
      if (!l.lock) raw.remove_prefix(1);
      try {
        l.value = json::parse(raw);
      } catch (const json::Error&) {
        l.value = Value(raw);
      }
      l.scope = std::string(item.substr(0, slash));
      l.key = std::string(item.substr(slash + 1, eq - slash - 1));
      out.push_back(std::move(l));
    }
    if (semi == std::string_view::npos) break;
    rest.remove_prefix(semi + 1);
  }
  return out;
}

std::string format_locks(std::span<const LockText> list) {
  std::string out;
  bool first = true;
  for (const LockText& l : list) {
    if (!first) out += ';';
    first = false;
    out += l.scope + "/" + l.key + "=" + (l.lock ? "" : "~") + (l.value.is_string() ? l.value.as_string() : stringify(l.value));
  }
  return out;
}

}  // namespace keel::world
