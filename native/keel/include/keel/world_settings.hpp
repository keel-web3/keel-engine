// packages/world's settings: config.ts (layers with locks), settings.ts (those layers as scopes: engine, project, scene, seed, runtime, tag:*,
// id:*, seed:*), streams.ts (seeded streams with the cursor in the open), defaults.ts and rules.ts.
//
// A value is a json::Value and undefined is an empty optional. A layer's values are a json object, in JavaScript's own key order.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "keel/dither.hpp"
#include "keel/json.hpp"
#include "keel/rng.hpp"

namespace keel::world {

using json::Value;
using MaybeValue = std::optional<Value>;

// ---- config.ts

/** A layer: its name and its flat { key: raw } values. A raw value is plain JSON, or an entry { value, lock?, note? }. */
struct Layer {
  std::string name;
  Value values = Value(json::Object{});
};

struct ChainLink {
  std::string layer;
  Value value;
  bool locked = false;
  std::optional<std::string> note;
  bool shadowed = false;
};
struct Explanation {
  std::string key;
  MaybeValue value;
  std::optional<std::string> layer;
  bool locked = false;
  std::optional<std::string> locked_at;
  std::vector<ChainLink> chain;
  /** world.explain's: the rule's number, and how the rule came by it. */
  MaybeValue effective;
  std::optional<std::string> rule;
};

/** Accepted (ok) or Refusal. `changed` is only said by unlock; the rest of the fields only by a refusal. */
struct WriteResult {
  bool ok = true;
  std::string key, layer;
  std::optional<bool> changed;
  std::string locked_at;
  MaybeValue value;
  Value locked_value;
};

struct SetOptions {
  bool lock = false;
  std::string note;  // empty: none
  bool force = false;
};

/** Is `v` an entry rather than a plain value? */
bool is_entry(const Value& v);

class Config {
 public:
  /** layers(list): least specific first; the values are copied, and checked to be JSON. Two of a name throw. */
  explicit Config(std::vector<Layer> list = {});

  std::vector<std::string> names() const;
  const std::vector<WriteResult>& refusals() const { return refusals_; }
  MaybeValue get(std::string_view key, const MaybeValue& fallback = std::nullopt) const;
  bool has(std::string_view key) const;
  bool locked(std::string_view key) const;
  Explanation explain(std::string_view key) const;
  WriteResult set(std::string_view layer, std::string_view key, const Value& value, const SetOptions& opts = {});
  WriteResult lock(std::string_view layer, std::string_view key, const MaybeValue& value = std::nullopt, const SetOptions& opts = {});
  WriteResult unlock(std::string_view layer, std::string_view key);
  WriteResult unset(std::string_view layer, std::string_view key, const SetOptions& opts = {});
  std::vector<std::string> keys() const;
  /** key -> value, keys sorted as JavaScript sorts strings. */
  Value resolved() const;
  Value section(std::string_view prefix) const;
  const std::vector<Layer>& layers() const { return list_; }

 private:
  struct Resolved {
    int at = -1;
    bool locked = false;
  };
  std::size_t index_of(std::string_view name) const;
  int lock_above(std::string_view key, int upto) const;
  Resolved resolve(std::string_view key) const;
  const Value& value_at(int i, std::string_view key) const;
  WriteResult refuse(std::string_view key, std::string_view layer, int lock_at, const MaybeValue& value);

  std::vector<Layer> list_;
  std::vector<WriteResult> refusals_;
};

// ---- settings.ts

inline constexpr std::string_view GLOBAL_SCOPES[] = {"engine", "project", "scene", "seed", "runtime"};
bool is_scope(std::string_view name);

/** A thing settings are resolved for: an id, with its tags if the caller knows them (else they're looked up). */
struct Thing {
  std::string id;
  std::optional<std::vector<std::string>> tags;
  Thing(std::string i) : id(std::move(i)) {}
  Thing(const char* i) : id(i) {}
  Thing(std::string i, std::vector<std::string> t) : id(std::move(i)), tags(std::move(t)) {}
};
using MaybeThing = std::optional<Thing>;

struct SettingsOptions {
  Value engine = Value(json::Object{}), project = Value(json::Object{}), scene = Value(json::Object{}), runtime = Value(json::Object{});
  /** Thing scopes to start with, in order. */
  std::vector<std::pair<std::string, Value>> scopes;
  std::function<std::optional<std::vector<std::string>>(const std::string&)> tags_of;
};

class Settings {
 public:
  explicit Settings(SettingsOptions o = {});

  std::uint64_t version() const { return version_; }
  const std::vector<WriteResult>& refusals() const { return refusals_; }
  std::vector<std::string> scopes() const;
  void use_tags(std::function<std::optional<std::vector<std::string>>(const std::string&)> fn);
  MaybeValue get(std::string_view key, const MaybeThing& thing = std::nullopt, const MaybeValue& fallback = std::nullopt) const;
  bool has(std::string_view key, const MaybeThing& thing = std::nullopt) const;
  bool locked(std::string_view key, const MaybeThing& thing = std::nullopt) const;
  Value section(std::string_view prefix, const MaybeThing& thing = std::nullopt) const;
  Value resolved(const MaybeThing& thing = std::nullopt) const;
  Explanation explain(std::string_view key, const MaybeThing& thing = std::nullopt) const;
  WriteResult set(std::string_view scope, std::string_view key, const Value& value, const SetOptions& opts = {}, const MaybeThing& thing = std::nullopt);
  WriteResult lock(std::string_view scope, std::string_view key, const MaybeValue& value = std::nullopt, const SetOptions& opts = {}, const MaybeThing& thing = std::nullopt);
  WriteResult unlock(std::string_view scope, std::string_view key);
  WriteResult unset(std::string_view scope, std::string_view key, const SetOptions& opts = {});
  MaybeValue propose(std::string_view key, const Value& rolled, const MaybeThing& thing = std::nullopt);
  void clear_seed();
  /** { scopes: { name: { key: raw } } }, both sorted. */
  Value to_json() const;
  void load(const Value& json);
  /** A copy of the raw values one scope holds. */
  Value scope(std::string_view name) const;

 private:
  using Chain = std::vector<std::string>;
  std::vector<std::string> tags_for(const MaybeThing& thing) const;
  Chain chain_of(const MaybeThing& thing) const;
  Chain chain_up_to(std::string_view scope, const MaybeThing& thing) const;
  Config build(const Chain& chain) const;
  const Config& config_of(const Chain& chain) const;
  void touched();
  WriteResult write(std::string_view scope, const std::function<WriteResult(Config&)>& fn, const MaybeThing& thing);
  std::vector<std::pair<std::string, Value>>::iterator find_scope(std::string_view name);
  std::vector<std::pair<std::string, Value>>::const_iterator find_scope(std::string_view name) const;
  void store_set(std::string_view name, Value values);

  std::vector<std::pair<std::string, Value>> store_;  // a Map: in the order first set
  std::vector<WriteResult> refusals_;
  std::uint64_t version_ = 0;
  std::function<std::optional<std::vector<std::string>>(const std::string&)> lookup_;
  mutable std::unordered_map<std::string, Config> cache_;  // what createSettings keeps: chain -> config, gone on any change
};

/** A lock (or a plain setting) as text: "scope/key=value"; lock false is "~" before the value. */
struct LockText {
  std::string scope, key;
  Value value;
  bool lock = true;
};
std::vector<LockText> parse_locks(std::optional<std::string_view> text);
std::string format_locks(std::span<const LockText> list);
/** JSON.stringify(value): keys in the value's own order, where json::canonical sorts them. */
std::string stringify(const Value& value);

// ---- streams.ts

/** A core stream whose cursor is in the open. */
class NamedStream {
 public:
  NamedStream(std::string_view seed, std::string name, double cursor = 0);
  const std::string& name() const { return name_; }
  double cursor = 0;
  double f();
  double between(double a, double b);
  double int_(double a, double b);
  /** pick's index into a list of n. */
  std::size_t pick_index(std::size_t n);
  bool chance(double p);
  /** weighted's index: the entry the ticket lands on. */
  std::size_t weighted_index(std::span<const double> weights);

 private:
  std::string name_;
  Roll roll_;
};
Seed world_seed(std::string_view seed);

// ---- defaults.ts

/** ENGINE_DEFAULTS, in its order. */
Value engine_defaults();

// ---- rules.ts

struct TargetRules {
  double width = 0, height = 0, min = 0;
  Band band = Band::large;
  double screen = 0;
  ScreenId screen_id = ScreenId::bayer4;
  double steps = 0, dither = 0, pattern = 0, fov = 0, arm = 0, particle_size = 0, outline = 0, ramp_length = 0;
};
TargetRules target_rules(double width, double height);
inline TargetRules target_rules(double width) { return target_rules(width, width); }

/** The rules a setting can override, in RULE_KEYS's order. */
enum class Rule : std::uint8_t { screen, dither, outline, ramp_length, fov, arm, particle_size, pattern };
inline constexpr int kRules = 8;
std::string_view name_of(Rule rule);
std::string_view key_of(Rule rule);

struct ResolvedRules {
  TargetRules rules;
  /** `from`, by Rule: the setting that overrode it, or "auto". */
  std::array<std::string, kRules> from;
  /** A number the settings gave is in `rules`. A non-number is kept here as it was given (rules' number is NaN then). */
  std::array<MaybeValue, kRules> given;
};
ResolvedRules resolve_rules(const TargetRules& rules, const std::function<MaybeValue(std::string_view)>& get);

}  // namespace keel::world
