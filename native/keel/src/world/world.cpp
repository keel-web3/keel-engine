// packages/world/src/world.ts, in its order. world.place, Gen.piece, Gen.place, Gen.fits, world.attach and what stands behind EntityGen and
// EntityAnim are not here: the manifest says why.
#include "keel/world.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

#include "keel/camera_json.hpp"
#include "keel/codec.hpp"
#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/targets.hpp"

namespace keel::world {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kOrderInput = 0, kOrderControl = 100, kOrderPhysics = 200, kOrderAnimation = 300, kOrderParticles = 400, kOrderCamera = 500, kOrderCustom = 600;

Value arr(const Vec3& v) { return Value(json::Array{v[0], v[1], v[2]}); }
Value arr(const Vec2& v) { return Value(json::Array{v[0], v[1]}); }
Vec3 vec3(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number(), v[2].as_number()}; }
Vec2 vec2(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number()}; }
Value strings(const std::vector<std::string>& list) {
  json::Array out;
  for (const std::string& s : list) out.emplace_back(s);
  return Value(std::move(out));
}
std::vector<std::string> strings_of(const Value& v) {
  std::vector<std::string> out;
  for (const Value& s : v.as_array()) out.push_back(s.as_string());
  return out;
}
Value opt_text(const std::optional<std::string>& s) { return s ? Value(*s) : Value(nullptr); }
std::optional<std::string> text_of(const Value& v) { return v.is_null() ? std::nullopt : std::optional<std::string>(v.as_string()); }
void member_remove(Value& o, std::string_view key) {
  auto& list = o.as_object();
  list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& kv) { return kv.first == key; }), list.end());
}
// `v ? ...`, as JavaScript reads a setting.
bool truthy(const MaybeValue& v) {
  if (!v) return false;
  switch (v->type()) {
    case json::Type::null: return false;
    case json::Type::boolean: return v->as_bool();
    case json::Type::number: return v->as_number() != 0 && !std::isnan(v->as_number());
    case json::Type::string: return !v->as_string().empty();
    default: return true;
  }
}
bool is_false(const MaybeValue& v) { return v && v->is_bool() && !v->as_bool(); }
bool is_true(const MaybeValue& v) { return v && v->is_bool() && v->as_bool(); }
// `v | 0`
double to_int32(double v) {
  if (!std::isfinite(v)) return 0;
  const double m = std::fmod(std::trunc(v), 4294967296.0);
  const double u = m < 0 ? m + 4294967296.0 : m;
  return u >= 2147483648.0 ? u - 4294967296.0 : u;
}
std::string digest(std::string_view text) {
  // (FNV-1a over UTF-16 code units: a short digest for layouts and snapshots.)
  std::uint32_t h = 0x811c9dc5;
  const auto unit = [&](std::uint32_t c) { h = (h ^ c) * 0x01000193u; };
  for (std::size_t i = 0; i < text.size();) {
    const auto c = static_cast<unsigned char>(text[i]);
    std::uint32_t cp = c;
    std::size_t n = 1;
    if (c >= 0xF0) { cp = c & 7; n = 4; }
    else if (c >= 0xE0) { cp = c & 15; n = 3; }
    else if (c >= 0xC0) { cp = c & 31; n = 2; }
    for (std::size_t k = 1; k < n && i + k < text.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 63);
    i += n;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      unit(0xD800 + (cp >> 10));
      unit(0xDC00 + (cp & 1023));
    } else unit(cp);
  }
  char out[9];
  std::snprintf(out, sizeof out, "%08x", h);
  return out;
}
double r6(double v) { return js_round(v * 1e6) / 1e6; }
std::string js_number(double v) {
  if (std::isnan(v)) return "NaN";
  if (std::isinf(v)) return v > 0 ? "Infinity" : "-Infinity";
  return json::number_text(v);
}
Value merged(const Value& a, const Value& b) {
  Value out = a;
  for (const auto& kv : b.as_object()) out.set(kv.first, kv.second);
  return out;
}

Value body_json(const BodyState& b) {
  const auto opt = [](const std::optional<Vec3>& v) { return v ? arr(*v) : Value(nullptr); };
  return Value(json::Object{{"pos", arr(b.pos)}, {"vel", arr(b.vel)}, {"mode", std::string(name_of(b.mode))}, {"facing", b.facing}, {"time", b.time}, {"wall", opt(b.wall)}, {"wallFace", opt(b.wall_face)},
                            {"wallTime", b.wall_time}, {"rail", b.rail < 0 ? Value(nullptr) : Value(b.rail)}, {"railS", b.rail_s}, {"railDir", b.rail_dir}, {"coyote", b.coyote}, {"buffer", b.buffer},
                            {"sinking", b.sinking}, {"checkpoint", arr(b.checkpoint)}, {"slope", opt(b.slope)}});
}
BodyMode mode_named(const std::string& name) {
  for (const BodyMode m : {BodyMode::ground, BodyMode::air, BodyMode::wall, BodyMode::grind, BodyMode::skim, BodyMode::sink})
    if (name_of(m) == name) return m;
  throw std::invalid_argument("no body mode " + name);
}
void body_from(BodyState& b, const Value& v) {
  const auto opt = [&](std::string_view key) { const Value& x = v[key]; return x.is_null() ? std::nullopt : std::optional<Vec3>(vec3(x)); };
  b.pos = vec3(v["pos"]);
  b.vel = vec3(v["vel"]);
  b.mode = mode_named(v["mode"].as_string());
  b.facing = v["facing"].as_number();
  b.time = v["time"].as_number();
  b.wall = opt("wall");
  b.wall_face = opt("wallFace");
  b.wall_time = v["wallTime"].as_number();
  b.rail = v["rail"].is_null() ? -1 : static_cast<int>(v["rail"].as_number());
  b.rail_s = v["railS"].as_number();
  b.rail_dir = v["railDir"].as_number();
  b.coyote = v["coyote"].as_number();
  b.buffer = v["buffer"].as_number();
  b.sinking = v["sinking"].as_number();
  b.checkpoint = vec3(v["checkpoint"]);
  b.slope = opt("slope");
}
Value event_data(const BodyEvent& e, const std::string& id) {
  json::Object o{{"at", arr(e.at)}};
  switch (e.type) {
    case BodyEventType::landed: o.emplace_back("speed", e.speed); break;
    case BodyEventType::wall_start:
    case BodyEventType::wall_running:
    case BodyEventType::wall_jump: o.emplace_back("n", arr(e.dir)); break;
    case BodyEventType::grinding: o.emplace_back("tan", arr(e.dir)); break;
    default: break;
  }
  o.emplace_back("id", id);
  return Value(std::move(o));
}
EntityIntent entity_intent_of(const Value& v) { return {vec2(v["move"]), v["jump"].as_bool(), v["hold"].as_bool()}; }
WorldIntent world_intent_of(const Value& v) {
  WorldIntent i;
  static_cast<EntityIntent&>(i) = entity_intent_of(v);
  if (const Value* x = v.find("axes")) i.axes = vec2(*x);
  i.look = vec2(v["look"]);
  if (const Value* x = v.find("sprint")) i.sprint = x->as_bool();
  i.driver = v["driver"].as_string();
  i.player = v["player"].as_bool();
  return i;
}
EntityIntent with_idle(const PartialEntityIntent& p) { return {p.move.value_or(Vec2{0, 0}), p.jump.value_or(false), p.hold.value_or(false)}; }
PartialIntent partial_of(const WorldIntent& i) { return {i.move, i.axes, i.look, i.jump, i.hold, i.sprint, i.driver, i.player}; }
PartialIntent partial_of(const Intent& i) {
  PartialIntent p;
  p.move = Vec2{i.move[0], i.move[1]};
  p.axes = Vec2{i.axes[0], i.axes[1]};
  p.look = Vec2{i.look[0], i.look[1]};
  p.jump = i.jump;
  p.hold = i.hold;
  p.sprint = i.sprint;
  p.driver = std::string(name_of(i.driver));
  p.player = i.player;
  return p;
}
Value pool_json(const PoolParticle& q) {
  return Value(json::Object{{"kind", q.kind}, {"p", arr(q.p)}, {"v", arr(q.v)}, {"age", q.age}, {"life", q.life}, {"size", q.size}, {"light", q.light}, {"ramp", q.ramp}});
}
PoolParticle pool_of(const Value& v) {
  PoolParticle q;
  q.kind = v["kind"].as_string();
  q.p = vec3(v["p"]);
  q.v = vec3(v["v"]);
  q.age = v["age"].as_number();
  q.life = v["life"].as_number();
  q.size = v["size"].as_number();
  q.light = v["light"].as_number();
  q.ramp = v["ramp"].as_string();
  return q;
}
// The TypeScript's clone: through JSON, so -0 comes back 0.
Value plain(const Value& v) { return json::parse(stringify(v)); }

}  // namespace

Value intent_json(const EntityIntent& i) { return Value(json::Object{{"move", arr(i.move)}, {"jump", i.jump}, {"hold", i.hold}}); }
Value intent_json(const WorldIntent& i) {
  // (Before the first step the world's intent is the idle one, in its own key order.)
  if (!i.axes && !i.sprint) return Value(json::Object{{"move", arr(i.move)}, {"jump", i.jump}, {"hold", i.hold}, {"look", arr(i.look)}, {"player", i.player}, {"driver", i.driver}});
  json::Object o{{"move", arr(i.move)}};
  if (i.axes) o.emplace_back("axes", arr(*i.axes));
  o.emplace_back("look", arr(i.look));
  o.emplace_back("jump", i.jump);
  o.emplace_back("hold", i.hold);
  if (i.sprint) o.emplace_back("sprint", *i.sprint);
  o.emplace_back("driver", i.driver);
  o.emplace_back("player", i.player);
  return Value(std::move(o));
}

Value tuning_for(const EntityBuilt& b) {
  if (!b.quadruped) return Value(json::Object{});
  const double sh = b.shoulder_h;
  return Value(json::Object{{"runSpeed", js::min(7, js::max(1.6, sh * 9))}, {"runAccel", 20}, {"jump", 0}, {"wallMin", 1e9}, {"railSnap", -1}, {"radius", js::min(0.32, js::max(0.1, b.body_r * 1.3))}});
}

Tuning tuning_of(const Value& p) {
  Tuning t;
  const std::pair<std::string_view, double*> fields[] = {{"radius", &t.radius}, {"gravity", &t.gravity}, {"runSpeed", &t.run_speed}, {"runAccel", &t.run_accel}, {"friction", &t.friction}, {"airAccel", &t.air_accel}, {"jump", &t.jump},
    {"coyote", &t.coyote}, {"buffer", &t.buffer}, {"wallMin", &t.wall_min}, {"wallGravity", &t.wall_gravity}, {"wallTime", &t.wall_time}, {"wallKick", &t.wall_kick}, {"wallUp", &t.wall_up},
    {"railSnap", &t.rail_snap}, {"railLift", &t.rail_lift}, {"railPush", &t.rail_push}, {"railCruise", &t.rail_cruise}, {"railMax", &t.rail_max}, {"skimMin", &t.skim_min}, {"skimDrag", &t.skim_drag}, {"respawn", &t.respawn},
    {"slopeMax", &t.slope_max}, {"maxFall", &t.max_fall}, {"stepDown", &t.step_down}};
  for (const auto& [name, field] : fields)
    if (const Value* v = p.find(name); v && v->is_number()) *field = v->as_number();
  return t;
}

// ---- the world

namespace {
SettingsOptions settings_options(const Value& in) {
  SettingsOptions o;
  o.engine = merged(engine_defaults(), in.find("engine") ? in["engine"] : Value(json::Object{}));
  if (const Value* v = in.find("project")) o.project = *v;
  if (const Value* v = in.find("scene")) o.scene = *v;
  if (const Value* v = in.find("runtime")) o.runtime = *v;
  for (const auto& kv : in.as_object())
    if (kv.first.rfind("tag:", 0) == 0 || kv.first.rfind("id:", 0) == 0) o.scopes.push_back(kv);
  return o;
}
Value config_in(const Value& config) { return config.is_string() ? Value(json::Object{{"locks", config}}) : config; }
}  // namespace

World::World(WorldOptions o)
    : seed(o.seed), hex_seed(world_seed(o.seed)), dt(o.step), width(o.width), height(o.height), settings(settings_options(config_in(o.config))),
      camera_options_(o.camera), recipes_(base_recipes()), max_boxes_(o.budget.boxes), max_caps_(o.budget.capsules), max_ramps_(o.budget.ramps), max_mats_(o.budget.materials),
      materials_(o.materials), palettes_(std::move(o.palettes)), rule_fn_(o.rules ? o.rules : [](double w, double h) { return target_rules(w, h); }), entity_gen_(std::move(o.entity_gen)) {
  const auto count = static_cast<double>(materials_.as_array().size());
  if (count > max_mats_) throw std::out_of_range(json::number_text(count) + " materials: the renderer holds " + json::number_text(max_mats_) + ".");
  for (const auto& r : o.recipes) {
    const auto it = std::find_if(recipes_.begin(), recipes_.end(), [&](const auto& x) { return x.first == r.first; });
    if (it == recipes_.end()) recipes_.push_back(r);
    else it->second = r.second;
  }
  if (o.input_device) input = o.input_device;
  else {
    InputOptions in;
    in.idle = 8;
    input = std::make_shared<Input>(o.input ? *o.input : in);
  }
  double i = 0;
  for (const Value& m : materials_.as_array()) {
    const std::string& name = m["name"].as_string();
    mat_index_[name] = i;  // (a later one of a name wins, as new Map(entries) does)
    i += 1;
  }
  settings.use_tags([this](const std::string& id) -> std::optional<std::vector<std::string>> {
    if (const WorldEntity* e = entity(id)) return e->tags;
    if (const WorldObject* b = object(id)) return b->tags;
    return std::vector<std::string>{};
  });
  const Value in = config_in(o.config);
  if (truthy(in.find("locks") ? MaybeValue(in["locks"]) : MaybeValue())) apply_locks(in["locks"].as_string());
  add_default_systems();
  reset_runtime();
}

WorldEntity* World::entity(std::string_view id) {
  for (const auto& e : entities)
    if (e->id == id) return e.get();
  return nullptr;
}
const WorldObject* World::object(std::string_view id) const {
  for (const WorldObject& b : objects)
    if (b.id == id) return &b;
  return nullptr;
}
void World::warn(const std::string& message) {
  if (std::find(warned_.begin(), warned_.end(), message) != warned_.end()) return;
  warned_.push_back(message);
  warnings.push_back(message);
}
double World::num(std::string_view key, const MaybeThing& thing) const { return settings.get(key, thing)->as_number(); }

// ---- settings

Explanation World::explain(std::string_view path, const MaybeThing& thing) {
  Explanation ex = settings.explain(path, thing);
  for (int i = 0; i < kRules; ++i) {
    const auto rule = static_cast<Rule>(i);
    if (key_of(rule) != path) continue;
    const ResolvedRules& r = rules();
    const double fields[kRules] = {r.rules.screen, r.rules.dither, r.rules.outline, r.rules.ramp_length, r.rules.fov, r.rules.arm, r.rules.particle_size, r.rules.pattern};
    const auto k = static_cast<std::size_t>(i);
    ex.effective = r.given[k] ? *r.given[k] : (std::isfinite(fields[i]) ? Value(fields[i]) : Value(nullptr));
    ex.rule = r.from[k] == "auto" ? "auto: targetRules(" + js_number(width) + "x" + js_number(height) + ")." + std::string(name_of(rule)) + " = " + js_number(fields[i]) : "set: " + std::string(path);
    break;
  }
  return ex;
}
std::vector<WriteResult> World::apply_locks(std::string_view text) {
  std::vector<WriteResult> out;
  for (const LockText& l : parse_locks(text)) {
    WriteResult r = l.lock ? settings.lock(l.scope, l.key, l.value) : settings.set(l.scope, l.key, l.value);
    if (!r.ok) out.push_back(std::move(r));
  }
  return out;
}
const ResolvedRules& World::rules() {
  const std::string key = js_number(width) + "x" + js_number(height) + "|" + std::to_string(settings.version());
  if (key != rules_key_ || !rules_cache_) {
    rules_cache_ = resolve_rules(rule_fn_(width, height), [this](std::string_view k) { return settings.get(k); });
    rules_key_ = key;
  }
  return *rules_cache_;
}
void World::set_target(double w, std::optional<double> h) {
  width = js::max(8, to_int32(w));
  height = js::max(8, to_int32(h.value_or(w)));
  cam_->set_target(width, height);
}

// ---- streams, events

NamedStream& World::rng(const std::string& name) {
  const auto it = rngs_.find(name);
  if (it != rngs_.end()) return it->second;
  return rngs_.emplace(name, NamedStream(hex_seed, "rng:" + name)).first->second;
}
std::uint64_t World::on(const std::string& type, Listener fn) {
  const std::uint64_t id = ++next_listener_;
  handlers_[type].emplace_back(id, std::move(fn));
  return id;
}
void World::off(const std::string& type, std::uint64_t id) {
  const auto it = handlers_.find(type);
  if (it == handlers_.end()) return;
  auto& list = it->second;
  list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& h) { return h.first == id; }), list.end());
}
WorldEvent World::emit(const std::string& type, Value data) {
  WorldEvent ev{type, time, steps, std::move(data)};
  for (const std::string& key : {type, std::string("*")}) {
    const auto it = handlers_.find(key);
    if (it == handlers_.end()) continue;
    const auto list = it->second;  // (a listener may take itself off)
    for (const auto& h : list) h.second(ev, *this);
  }
  return ev;
}

// ---- systems

void World::system(const std::string& name, SystemDef def) {
  if (!def.step) throw std::invalid_argument("System " + name + " needs step(world, dt).");
  const auto it = std::find_if(systems_.begin(), systems_.end(), [&](const System& s) { return s.name == name; });
  System s{name, def.order.value_or(kOrderCustom), std::move(def.step), def.enabled.value_or(true), std::move(def.save), std::move(def.load), it != systems_.end() ? it->at : registration_};
  if (it != systems_.end()) *it = std::move(s);
  else {
    registration_ += 1;
    systems_.push_back(std::move(s));
  }
}
std::optional<SystemInfo> World::system(const std::string& name) const {
  for (const System& s : systems_)
    if (s.name == name) return SystemInfo{s.name, s.order, s.enabled};
  return std::nullopt;
}
bool World::remove_system(const std::string& name) {
  const auto it = std::find_if(systems_.begin(), systems_.end(), [&](const System& s) { return s.name == name; });
  if (it == systems_.end()) return false;
  systems_.erase(it);
  return true;
}
bool World::enabled(const std::string& name) const {
  const MaybeValue v = settings.get("system." + name + ".enabled");
  if (v && v->is_bool()) return v->as_bool();
  for (const System& s : systems_)
    if (s.name == name) return s.enabled;
  return false;
}
WriteResult World::enable(const std::string& name, bool on, std::string_view scope) { return settings.set(scope, "system." + name + ".enabled", on); }
std::vector<World::System*> World::ordered() {
  std::vector<System*> out;
  for (System& s : systems_) out.push_back(&s);
  std::stable_sort(out.begin(), out.end(), [](const System* a, const System* b) { return a->order != b->order ? a->order < b->order : a->at < b->at; });
  return out;
}
std::vector<const World::System*> World::ordered() const {
  std::vector<const System*> out;
  for (const System& s : systems_) out.push_back(&s);
  std::stable_sort(out.begin(), out.end(), [](const System* a, const System* b) { return a->order != b->order ? a->order < b->order : a->at < b->at; });
  return out;
}
std::vector<SystemInfo> World::systems() const {
  std::vector<SystemInfo> out;
  for (const System* s : ordered()) out.push_back({s->name, s->order, enabled(s->name)});
  return out;
}
void World::brain(const std::string& name, Brain fn) {
  for (auto& b : brains_)
    if (b.first == name) {
      b.second = std::move(fn);
      return;
    }
  brains_.emplace_back(name, std::move(fn));
}
void World::fx(const std::string& name, FxPass pass) {
  for (auto& p : fx_passes_)
    if (p.first == name) {
      p.second = std::move(pass);
      return;
    }
  fx_passes_.emplace_back(name, std::move(pass));
}
void World::drive(DriveFn fn) { driver_ = std::move(fn); }
void World::record() { log_.emplace(); }
std::optional<std::vector<WorldIntent>> World::stop_recording() {
  auto out = std::move(log_);
  log_.reset();
  return out;
}
void World::replay(std::vector<WorldIntent> list) {
  std::size_t i = 0;
  drive([list = std::move(list), i](World&, double) mutable -> PartialIntent {
    if (list.empty()) {
      PartialIntent p;
      p.move = Vec2{0, 0};
      p.jump = false;
      p.hold = false;
      return p;
    }
    const std::size_t at = std::min(i, list.size() - 1);
    i += 1;
    return partial_of(list[at]);
  });
}

// ---- objects

WorldObject& World::add_object(WorldObject inst) {
  if (inst.id.empty()) throw std::invalid_argument("world.place needs an id (ids are how settings find things).");
  if (object(inst.id) || entity(inst.id)) throw std::logic_error("Two things are called " + inst.id + ".");
  objects.push_back(std::move(inst));
  objects_version_ += 1;
  return objects.back();
}
WorldObject& World::replace_object(WorldObject inst) {
  objects_version_ += 1;
  for (WorldObject& b : objects)
    if (b.id == inst.id) {
      b = std::move(inst);
      return b;
    }
  objects.push_back(std::move(inst));
  return objects.back();
}
void World::remove(const std::string& id) {
  const auto it = std::find_if(objects.begin(), objects.end(), [&](const WorldObject& b) { return b.id == id; });
  if (it != objects.end()) {
    objects.erase(it);
    objects_version_ += 1;
  }
  entities.erase(std::remove_if(entities.begin(), entities.end(), [&](const auto& e) { return e->id == id; }), entities.end());
  if (player == id) player.reset();
  if (focus == id) focus.reset();
}
void World::add_rail(const Rail& line) {
  extra_rails.push_back(line);
  objects_version_ += 1;
}

// The physics boxes and rails: every object whose "collide" is on. The bodies' lists are refilled in place when anything changes.
void World::sync_solids() {
  const std::string key = js_number(objects_version_) + "|" + std::to_string(settings.version());
  if (key == boxes_key_) return;
  boxes_key_ = key;
  boxes.clear();
  box_ids.clear();
  rails.clear();
  for (const WorldObject& inst : objects) {
    if (is_false(settings.get("collide", Thing(inst.id, inst.tags)))) continue;
    for (const Solid& b : inst.colliders) {
      boxes.push_back(b);
      box_ids.push_back(inst.id);
    }
    rails.insert(rails.end(), inst.rails.begin(), inst.rails.end());
  }
  rails.insert(rails.end(), extra_rails.begin(), extra_rails.end());
  for (auto& [key2, w] : solids_) {
    w->boxes = key2.second ? boxes : std::vector<Solid>{};
    w->rails = rails;
  }
}

std::shared_ptr<CharacterWorld> World::solids_for(double water_y, bool collide) {
  const std::pair<std::uint64_t, bool> key{std::bit_cast<std::uint64_t>(water_y), collide};
  const auto it = solids_.find(key);
  if (it != solids_.end()) return it->second;
  auto w = std::make_shared<CharacterWorld>();
  if (collide) w->boxes = boxes;
  w->rails = rails;
  w->water_y = water_y;
  solids_[key] = w;
  return w;
}

// ---- entities

Value World::mat_name_for(const Thing& thing, const Value& name, const MaybeValue& primary) const {
  if (primary && name == *primary) {
    const MaybeValue m = settings.get("material", thing);
    if (truthy(m)) return *m;
  }
  const std::string text = name.is_string() ? name.as_string() : js_number(name.as_number());
  const MaybeValue alias = settings.get("mat." + text, thing);
  return alias && !alias->is_null() ? *alias : name;
}
double World::mat(const Value& name) {
  if (name.is_number()) return name.as_number();
  const auto it = mat_index_.find(name.as_string());
  if (it != mat_index_.end()) return it->second;
  warn("No material \"" + name.as_string() + "\" in the world's table.");
  return 0;
}
std::string World::body_key_of(const WorldEntity& ent) const {
  const Thing t = ent.thing();
  return stringify(Value(json::Array{settings.get("system.physics.gravity", t).value_or(Value(nullptr)), settings.get("system.physics.waterY", t).value_or(Value(nullptr)), !is_false(settings.get("collide", t))}));
}
void World::make_body(WorldEntity& ent, Vec3 pos, double yaw, const Value* keep) {
  ent.body_key = body_key_of(ent);
  ent.character.reset();
  if (!ent.has_body) {
    if (keep) {
      ent.free.pos = vec3((*keep)["pos"]);
      ent.free.vel = vec3((*keep)["vel"]);
      ent.free.facing = (*keep)["facing"].as_number();
      ent.free.mode = (*keep)["mode"].as_string();
    } else ent.free = {pos, {0, 0, 0}, yaw, "ground"};
    return;
  }
  const Thing t = ent.thing();
  Value tuning = ent.tuning;
  tuning.set("gravity", num("system.physics.gravity", t));
  auto solids = solids_for(num("system.physics.waterY", t), !is_false(settings.get("collide", t)));
  ent.character = std::make_unique<Character>(solids, pos, tuning_of(tuning));
  ent.character->state.facing = yaw;
  ent.character->state.mode = BodyMode::ground;
  if (keep) body_from(ent.character->state, *keep);
}

WorldEntity& World::spawn(const SpawnOptions& o) {
  if (o.id.empty()) throw std::invalid_argument("world.spawn needs an id.");
  if (object(o.id) || entity(o.id)) throw std::logic_error("Two things are called " + o.id + ".");
  if (!entity_gen_) throw std::logic_error("world.spawn needs an EntityGen: entityOf, animator, posed and skinOf aren't ported.");
  std::vector<std::string> tags = o.tags;
  std::sort(tags.begin(), tags.end(), [](const std::string& a, const std::string& b) { return json::js_less(a, b); });
  tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
  const Thing thing(o.id, tags);
  const std::string make_seed = o.seed ? *o.seed : hex_seed + "|entity:" + o.id;
  const std::string kind = o.kind.value_or("animal");
  json::Object make{{"seed", make_seed}, {"kind", kind}};
  const Value natural = o.species ? *o.species : entity_gen_->natural_species(make_seed, kind);
  const Value species = settings.propose("species", natural, thing).value_or(Value(nullptr));
  const Value pins = merged(o.pins, settings.section("pins", thing));
  const MaybeValue set_size = settings.get("size", thing);
  make.emplace_back("species", species);
  if (!pins.as_object().empty()) make.emplace_back("pins", pins);
  if (set_size && !set_size->is_null()) make.emplace_back("size", *set_size);
  else if (o.size) make.emplace_back("size", *o.size);
  auto ent = std::make_unique<WorldEntity>();
  ent->id = o.id;
  ent->tags = tags;
  ent->make = Value(std::move(make));
  try {
    ent->built = entity_gen_->build(ent->make);
  } catch (const std::exception& e) {
    const Explanation ex = settings.explain("species", thing);
    throw std::out_of_range(o.id + ": " + e.what() + " (species from " + ex.layer.value_or("its seed") + (ex.locked ? ", locked at " + *ex.locked_at : "") + ").");
  }
  ent->anim = entity_gen_->animator(ent->make);
  ent->materials = o.materials;
  ent->brain = o.brain;
  ent->mind = o.mind;
  ent->has_body = o.body;
  ent->tuning = merged(tuning_for(ent->built), o.tuning);
  ent->height = ent->built.height;
  ent->radius = ent->built.radius;
  make_body(*ent, o.pos, o.yaw, nullptr);
  entities.push_back(std::move(ent));
  if (o.player) player = o.id;
  emit("spawned", Value(json::Object{{"id", o.id}}));
  return *entities.back();
}

void World::teleport(const std::string& id, const Vec3& pos, std::optional<double> yaw) {
  WorldEntity* ent = entity(id);
  if (!ent) throw std::out_of_range("No entity " + id + ".");
  if (ent->character) {
    ent->character->state.pos = pos;
    ent->character->state.vel = {0, 0, 0};
    if (yaw) ent->character->state.facing = *yaw;
  } else {
    ent->free.pos = pos;
    ent->free.vel = {0, 0, 0};
    if (yaw) ent->free.facing = *yaw;
  }
}

// ---- the default systems

void World::add_default_systems() {
  SystemDef in;
  in.order = kOrderInput;
  in.step = [](World& w, double step) {
    const PartialIntent it = w.driver_ ? w.driver_(w, step) : partial_of(w.input->sample(step, w.cam_ ? w.cam_->yaw : 0));
    WorldIntent next;
    next.move = it.move.value_or(Vec2{0, 0});
    next.axes = it.axes.value_or(Vec2{0, 0});
    next.look = it.look.value_or(Vec2{0, 0});
    next.jump = it.jump.value_or(false);
    next.hold = it.hold.value_or(false);
    next.sprint = it.sprint.value_or(false);
    next.driver = it.driver.value_or("player");
    next.player = it.player.value_or(true);
    w.intent = std::move(next);
    if (w.log_) w.log_->push_back(w.intent);
  };
  system("input", std::move(in));

  SystemDef control;
  control.order = kOrderControl;
  control.step = [](World& w, double step) {
    for (const auto& e : w.entities) {
      WorldEntity& ent = *e;
      if (is_true(w.settings.get("static", ent.thing()))) {
        ent.intent = {};
        continue;
      }
      if (w.player && ent.id == *w.player && w.intent.player) {
        // (The player takes over: whatever the brain had it holding -- a seat, a pose -- lets go.)
        if (ent.frozen || !ent.hold.is_null()) {
          ent.frozen = false;
          ent.hold = nullptr;
          ent.mind = Value(json::Object{});
          w.emit("takeover", Value(json::Object{{"id", ent.id}}));
        }
        ent.intent = {w.intent.move, w.intent.jump, w.intent.hold};
        continue;
      }
      const Brain* brain = nullptr;
      if (ent.brain)
        for (const auto& b : w.brains_)
          if (b.first == *ent.brain) brain = &b.second;
      if (brain) {
        const auto out = (*brain)(w, ent, step);
        ent.intent = out ? with_idle(*out) : EntityIntent{};
      } else ent.intent = {};
    }
  };
  system("control", std::move(control));

  SystemDef physics;
  physics.order = kOrderPhysics;
  physics.step = [](World& w, double step) {
    w.sync_solids();
    for (const auto& e : w.entities) {
      WorldEntity& ent = *e;
      if (ent.frozen || is_true(w.settings.get("static", ent.thing()))) {
        if (ent.character) ent.character->state.vel = {0, 0, 0};
        else ent.free.vel = {0, 0, 0};
        continue;
      }
      if (w.body_key_of(ent) != ent.body_key) {
        const Value keep = w.body_fields(ent);
        w.make_body(ent, ent.pos(), ent.facing(), &keep);
      }
      if (!ent.character) {
        // (No physics: it goes where its intent says, at its tuning's speed, through everything.)
        const Value* run = ent.tuning.find("runSpeed");
        const double sp = run && !run->is_null() ? run->as_number() : 3;
        FreeBody& body = ent.free;
        body.vel = {ent.intent.move[0] * sp, 0, ent.intent.move[1] * sp};
        body.pos = {body.pos[0] + body.vel[0] * step, body.pos[1], body.pos[2] + body.vel[2] * step};
        if (dhypot(body.vel[0], body.vel[2]) > 0.05) body.facing = datan2(body.vel[0], body.vel[2]);
        continue;
      }
      ent.character->step(step, BodyInput{ent.intent.move, ent.intent.jump, ent.intent.hold});
      const std::vector<BodyEvent> events = ent.character->state.events;
      for (const BodyEvent& ev : events) w.emit(std::string(name_of(ev.type)), event_data(ev, ent.id));
    }
  };
  system("physics", std::move(physics));

  SystemDef animation;
  animation.order = kOrderAnimation;
  animation.step = [](World& w, double step) {
    for (const auto& e : w.entities) {
      WorldEntity& ent = *e;
      const std::string want = ent.hold.is_null() ? "" : stringify(ent.hold);
      if (want != ent.held_key.value_or("")) {
        if (ent.anim) {
          if (!ent.hold.is_null()) {
            const Value* params = ent.hold.find("params");
            ent.anim->hold(ent.hold["clip"].as_string(), params && !params->is_null() ? *params : Value(json::Object{}));
          } else ent.anim->release();
        }
        ent.held_key = want;
      }
      if (ent.anim) ent.anim->step(step, ent);
    }
  };
  system("animation", std::move(animation));

  SystemDef particles;
  particles.order = kOrderParticles;
  particles.step = [](World& w, double step) {
    const MaybeValue max = w.settings.get("system.particles.max");
    w.parts_->max = max && !max->is_null() ? max->as_number() : 600;
    w.parts_->step(step);
  };
  system("particles", std::move(particles));

  SystemDef cam;
  cam.order = kOrderCamera;
  cam.step = [](World& w, double step) {
    const auto subject = w.camera_subject();
    if (!subject) return;
    w.cam_->set_mode(w.camera_mode(), 0.35);
    const ResolvedRules& r = w.rules();
    w.cam_->chase().opt.distance = w.base_chase_ * r.rules.arm;
    w.cam_->orbit().opt.distance = w.base_orbit_ * r.rules.arm;
    // What the camera must keep out of: the solids, but not one the subject is IN (sat on a bench: the arm starts from its middle, and
    // would never leave). A box under its feet stays.
    const double h = subject->height.value_or(1.1);
    std::vector<Solid> kept;
    bool any_inside = false;
    for (const Solid& b : w.boxes) {
      const bool inside = b.c[1] + b.h[1] > subject->pos[1] + 0.05 && b.c[1] - b.h[1] < subject->pos[1] + h && box_distance(Vec3{subject->pos[0], b.c[1], subject->pos[2]}, b).d < 0;
      if (inside) any_inside = true;
      else kept.push_back(b);
    }
    camera::CameraWorld cw;
    cw.boxes = any_inside ? std::span<const Solid>(kept) : std::span<const Solid>(w.boxes);
    if (w.cam_->mode == "frame") w.aim_frame(*subject, cw, step);
    camera::LookInput look;
    look.look = w.intent.look;
    w.cam_->step(step, *subject, cw, look);
    if (r.from[static_cast<std::size_t>(Rule::fov)] != "auto") w.cam_->fov = r.rules.fov;
  };
  system("camera", std::move(cam));
}

Value& World::cycle_state() {
  for (auto& kv : state.as_object())
    if (kv.first == "camera") return kv.second;
  state.set("camera", Value(json::Object{{"at", 0}, {"index", 0}}));
  return state.as_object().back().second;
}

// Frame shots show a FRONT, but a thing facing a hedge has no room in front of it. So the world aims them itself: every quarter second it
// tries the three-quarter view on either side, wider, then square on, and takes the first whose eye has room and sees the subject.
void World::aim_frame(const camera::Subject& s, const camera::CameraWorld& cw, double step) {
  Value& st = cycle_state();
  const auto text = [&](std::string_view key) -> std::optional<std::string> {
    const Value* v = st.find(key);
    return v && v->is_string() ? std::optional<std::string>(v->as_string()) : std::nullopt;
  };
  const auto put = [&](std::string_view key, const std::optional<std::string>& v) {
    if (v) st.set(std::string(key), *v);
    else member_remove(st, key);
  };
  const Value* in = st.find("aimIn");
  const double aim_in = (in ? in->as_number() : 0) - step;
  st.set("aimIn", aim_in);
  if (aim_in > 0 && text("aimFor") == text("showing")) return;
  st.set("aimIn", 0.25);
  put("aimFor", text("showing"));
  camera::FrameRig& rig = cam_->frame();
  const Value* co_frame = camera_options_.find("frame");
  const Value* co_turn = co_frame ? co_frame->find("turn") : nullptr;
  const double turn = co_turn && !co_turn->is_null() ? co_turn->as_number() : 0.45;
  const double abs_turn = std::fabs(turn);
  const double base = abs_turn != 0 && !std::isnan(abs_turn) ? abs_turn : 0.45;
  const double fill = rig.opt.fill ? *rig.opt.fill : camera::fill_for_target(cam_->width, cam_->height);
  const auto& b = *s.bounds;
  const Vec3 mid{(b[0] + b[3]) / 2, (b[1] + b[4]) / 2, (b[2] + b[5]) / 2};
  const std::array<Vec3, 6> marks{mid, Vec3{mid[0], b[4], mid[2]}, Vec3{b[0], mid[1], mid[2]}, Vec3{b[3], mid[1], mid[2]}, Vec3{mid[0], mid[1], b[2]}, Vec3{mid[0], mid[1], b[5]}};
  const auto seen = [&](const Vec3& from, const Vec3& to) {
    const double dist = dhypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]);
    const double d = dist != 0 && !std::isnan(dist) ? dist : 1;
    return camera::sphere_cast(cw, from, to, 0.02) / d >= 0.97;
  };
  std::optional<std::pair<double, double>> best;
  for (const double t : {rig.turn, base, -base, base * 1.8, -base * 1.8, 0.0}) {
    camera::FrameViewOptions fv;
    fv.turn = t;
    fv.elevation = rig.opt.elevation;
    fv.fov = cam_->base_fov();
    fv.aspect = cam_->aspect();
    fv.fill = fill;
    const camera::FrameViewResult v = camera::frame_view(s, fv);
    const double room = js::min(1, camera::clearance(cw, v.eye) / rig.opt.radius);
    double count = 0;
    for (const Vec3& p : marks)
      if (seen(v.eye, p)) count += 1;
    const double score = (room >= 1 ? 1 : room * 0.5) * (count / 6);
    if (!best || score > best->second + 0.02) best = {t, score};
    if (score >= 0.99) break;
  }
  // (A new subject or a new side is a cut, not a swing: an eased swing can pass through a hedge.)
  if (best->first != rig.turn || text("cutFor") != text("showing")) {
    rig.eye.reset();
    rig.target.reset();
    put("cutFor", text("showing"));
  }
  rig.turn = best->first;
}

std::string World::camera_mode() const {
  const MaybeValue m = settings.get("system.camera.mode");
  if (!truthy(m) || (m->is_string() && m->as_string() == "auto")) return intent.player && player && !player->empty() ? "orbit" : "chase";
  return m->as_string();
}

std::optional<camera::Subject> World::camera_subject() {
  const std::string mode = camera_mode();
  std::optional<std::string> id = focus ? focus : player;
  if (!id && !entities.empty()) id = entities.front()->id;
  if (mode == "frame") {
    const MaybeValue tag = settings.get("system.camera.frameTag");
    std::vector<std::string> list;
    for (const auto& e : entities)
      if (!truthy(tag) || std::find(e->tags.begin(), e->tags.end(), tag->as_string()) != e->tags.end()) list.push_back(e->id);
    std::sort(list.begin(), list.end(), [](const std::string& a, const std::string& b) { return json::js_less(a, b); });
    if (!list.empty()) {
      Value& cyc = cycle_state();
      double at = cyc["at"].as_number() + dt;
      double index = cyc["index"].as_number();
      const MaybeValue c = settings.get("system.camera.cycle");
      if (at >= (c && !c->is_null() ? c->as_number() : 4)) {
        at = 0;
        index += 1;
      }
      cyc.set("at", at);
      cyc.set("index", index);
      id = list[static_cast<std::size_t>(std::fmod(index, static_cast<double>(list.size())))];
      cyc.set("showing", *id);
    }
  }
  WorldEntity* ent = id ? entity(*id) : nullptr;
  if (!ent) return std::nullopt;
  return subject_for(*ent, mode == "frame");
}

camera::Subject World::subject_for(const WorldEntity& ent, bool with_bounds) {
  camera::Subject s;
  if (ent.character) s = camera::subject_of(ent.character->state, ent.height, ent.radius);
  else {
    s.pos = ent.free.pos;
    s.yaw = ent.free.facing;
    s.vel = ent.free.vel;
    s.height = ent.height;
    s.radius = ent.radius;
    s.mode = ent.free.mode;
  }
  if (with_bounds) {
    camera::Bounds6 bb{kInf, kInf, kInf, -kInf, -kInf, -kInf};
    if (ent.anim)
      for (const Capsule& c : ent.anim->capsules(ent, role_table(ent), std::nullopt))
        for (const Vec3& p : {c.a, c.b})
          for (int k = 0; k < 3; ++k) {
            const auto i = static_cast<std::size_t>(k);
            bb[i] = js::min(bb[i], p[i] - c.r);
            bb[i + 3] = js::max(bb[i + 3], p[i] + c.r);
          }
    s.bounds = bb;
  }
  return s;
}

void World::new_camera() {
  // (Frame shots are aimed by the world, so the rig itself doesn't collide, unless asked.)
  Value frame_opt(json::Object{{"collide", false}});
  if (const Value* f = camera_options_.find("frame")) frame_opt = merged(frame_opt, *f);
  Value o(json::Object{{"mode", "chase"}, {"width", width}, {"height", height}});
  o = merged(o, camera_options_);
  o.set("frame", std::move(frame_opt));
  cam_ = std::make_unique<camera::Camera>(camera::camera_options_from(o));
  base_chase_ = cam_->chase().opt.distance;
  base_orbit_ = cam_->orbit().opt.distance;
}

void World::reset_runtime() {
  new_camera();
  const MaybeValue max = settings.get("system.particles.max");
  parts_ = std::make_unique<ParticlePool>(max && !max->is_null() ? max->as_number() : 600, recipes_, [this] {
    return std::function<double()>([this] { return rng("particles").f(); });
  });
}

// ---- stepping

void World::step_once() {
  // (The list as it stood when the step began: a system may add or take off systems as it runs.)
  std::vector<std::pair<std::string, SystemStep>> list;
  for (const System* s : static_cast<const World*>(this)->ordered()) list.emplace_back(s->name, s->step);
  for (const auto& [name, step] : list)
    if (enabled(name)) step(*this, dt);
  time += dt;
  steps += 1;
}
void World::step_system(const std::string& name) {
  for (const System& s : systems_)
    if (s.name == name) {
      const SystemStep step = s.step;
      step(*this, dt);
      return;
    }
  throw std::out_of_range("No system " + name + ".");
}
int World::step(double real) {
  acc_ += js::min(js::max(0, real), 0.1);
  int n = 0;
  while (acc_ >= dt - 1e-12) {
    step_once();
    acc_ -= dt;
    n += 1;
  }
  return n;
}
void World::simulate(double seconds) {
  const double n = js_round(seconds / dt);
  for (double i = 0; i < n; i += 1) step_once();
}

// ---- generation

void World::generate(Generator g) {
  settings.clear_seed();
  entities.clear();
  objects.clear();
  extra_rails.clear();
  objects_version_ += 1;
  rngs_.clear();
  state = Value(json::Object{});
  warnings.clear();
  warned_.clear();
  time = 0;
  steps = 0;
  player.reset();
  focus.reset();
  acc_ = 0;
  reset_runtime();
  Gen gen(*this);
  g.build(gen, *this);
  const std::optional<std::string> name = g.name;
  generator = std::move(g);
  palette_version_ += 1;
  sync_solids();
  emit("generated", Value(json::Object{{"name", opt_text(name)}}));
}

const Seed& Gen::seed() const { return world_.hex_seed; }
NamedStream Gen::stream(std::string_view label) const { return NamedStream(world_.hex_seed, "gen:" + std::string(label)); }
NamedStream Gen::pick_for(std::string_view key, const MaybeThing& thing) const { return NamedStream(world_.hex_seed, "choose:" + (thing ? thing->id : std::string()) + ":" + std::string(key)); }
MaybeValue Gen::choose(std::string_view key, std::span<const Value> options, const MaybeThing& thing, std::optional<std::span<const double>> weights) {
  NamedStream S = pick_for(key, thing);
  const std::size_t i = weights ? S.weighted_index(*weights) : S.pick_index(options.size());
  return world_.settings.propose(key, options[i], thing);
}
MaybeValue Gen::int_(std::string_view key, double a, double b, const MaybeThing& thing) { return world_.settings.propose(key, pick_for(key, thing).int_(a, b), thing); }
MaybeValue Gen::between(std::string_view key, double a, double b, const MaybeThing& thing) { return world_.settings.propose(key, pick_for(key, thing).between(a, b), thing); }
MaybeValue Gen::chance(std::string_view key, double p, const MaybeThing& thing) { return world_.settings.propose(key, pick_for(key, thing).chance(p), thing); }
WorldEntity& Gen::spawn(const SpawnOptions& o) { return world_.spawn(o); }
void Gen::warn(const std::string& message) { world_.warn(message); }

// ---- the frame

Value World::role_table(const WorldEntity& ent) {
  json::Object out;
  for (const auto& [role, name] : ent.materials.as_object()) out.emplace_back(role, mat(mat_name_for(ent.thing(), name, std::nullopt)));
  return Value(std::move(out));
}

void World::bake_objects() {
  const std::string key = js_number(objects_version_) + "|" + std::to_string(settings.version());
  if (key == bake_key_) return;
  std::vector<FrameBox> out_boxes;
  std::vector<FrameCapsule> out_caps;
  for (const WorldObject& inst : objects) {
    const Thing thing(inst.id, inst.tags);
    if (is_false(settings.get("show", thing))) continue;
    const MaybeValue primary = inst.parts.empty() ? std::nullopt : inst.parts[0].mat;
    const double c = dcos(inst.yaw), s = dsin(inst.yaw), scale = inst.scale;
    const Vec3& pos = inst.pos;
    const auto W = [&](const Vec3& p) { return Vec3{pos[0] + (p[0] * c + p[2] * s) * scale, pos[1] + p[1] * scale, pos[2] + (-p[0] * s + p[2] * c) * scale}; };
    for (const ObjectPart& p : inst.parts) {
      if (!p.render || !p.has_prim) continue;
      const double m = mat(mat_name_for(thing, p.mat ? *p.mat : Value(0), primary));
      if (p.box) out_boxes.push_back({W(p.c), Vec3{p.h[0] * scale, p.h[1] * scale, p.h[2] * scale}, inst.yaw + p.yaw, m, inst.id});
      else out_caps.push_back({W(p.a), W(p.b), p.r * scale, m, inst.id});
    }
  }
  bake_key_ = key;
  baked_boxes_ = std::move(out_boxes);
  baked_capsules_ = std::move(out_caps);
}

const FramePalette& World::palette_for(const ResolvedRules& r) {
  const MaybeValue set = settings.get("render.palette");
  std::optional<std::string> name;
  if (truthy(set)) name = set->as_string();
  const auto known = [&](const std::string& n) { return std::any_of(palettes_.begin(), palettes_.end(), [&](const auto& p) { return p.first == n; }); };
  if (!name || !known(*name)) {
    const std::optional<std::string> first = palettes_.empty() ? std::nullopt : std::optional<std::string>(palettes_.front().first);
    if (name && *name != "default" && first) warn("No palette \"" + *name + "\"; using \"" + *first + "\".");
    name = first;
  }
  const double ramp_length = r.rules.ramp_length;
  const std::string key = name.value_or("undefined") + "|" + js_number(ramp_length) + "|" + js_number(r.rules.min) + "|" + js_number(palette_version_);
  if (key == pal_key_ && pal_cache_) return *pal_cache_;
  FramePalette out;
  out.name = name;
  out.key = key;
  std::vector<std::pair<std::string, std::vector<Value>>> src;
  if (name) {
    for (const auto& p : palettes_)
      if (p.first == *name) src = p.second(*this, r);
  } else {
    src = {{"grey", {Value(json::Array{20, 20, 24}), Value(json::Array{90, 90, 96}), Value(json::Array{170, 170, 176}), Value(json::Array{240, 240, 244})}}};
  }
  const bool auto_ramp = r.from[static_cast<std::size_t>(Rule::ramp_length)] == "auto";
  for (const auto& [rname, list] : src) {
    std::vector<Value> kept = list;
    const auto length = static_cast<double>(list.size());
    if (auto_ramp) {
      kept.clear();
      for (const std::size_t i : ramp_indices_for_target(list.size(), r.rules.min)) kept.push_back(list[i]);
    } else if (std::isfinite(ramp_length) && ramp_length < length) {
      const double n = js::max(1, to_int32(ramp_length));
      kept.clear();
      if (n <= 1) kept.push_back(list.back());
      else
        for (double i = 0; i < n; i += 1) kept.push_back(list[static_cast<std::size_t>(js_round((i * (length - 1)) / (n - 1)))]);
    }
    out.ramps.push_back({rname, {static_cast<double>(out.colours.size()), static_cast<double>(kept.size())}});
    out.colours.insert(out.colours.end(), kept.begin(), kept.end());
  }
  const auto ramps = static_cast<double>(out.ramps.size());
  if (ramps > max_ramps_) warn("Palette \"" + name.value_or("undefined") + "\" has " + js_number(ramps) + " ramps; the GPU renderer holds " + js_number(max_ramps_) + ".");
  pal_key_ = key;
  pal_cache_ = std::move(out);
  return *pal_cache_;
}

std::vector<Value> World::fx_list() {
  std::vector<std::pair<std::string, Value>> by_name;
  const auto find = [&](const std::string& name) { return std::find_if(by_name.begin(), by_name.end(), [&](const auto& p) { return p.first == name; }); };
  const auto put = [&](const std::string& name, const Value& over) {
    const auto it = find(name);
    if (it == by_name.end()) by_name.emplace_back(name, over);
    else it->second = merged(it->second, over);
  };
  const MaybeValue list = settings.get("render.fx");
  if (list && list->is_array())
    for (const Value& e : list->as_array()) {
      if (e.is_string()) put(e.as_string(), Value(json::Object{{"name", e}}));
      else put(e["name"].as_string(), e);
    }
  const Value section = settings.section("fx");
  for (const auto& [name, v] : section.as_object()) {
    if (v.is_null() || (v.is_bool() && !v.as_bool())) {
      const auto it = find(name);
      if (it != by_name.end()) by_name.erase(it);
    } else if (v.is_bool()) {
      if (find(name) == by_name.end()) by_name.emplace_back(name, Value(json::Object{{"name", name}}));
    } else if (v.is_object()) {
      Value over = v;
      over.set("name", name);
      put(name, over);
    }
  }
  std::vector<Value> out;
  for (const auto& entry : by_name) {
    const std::string& name = entry.first;
    const Value& p = entry.second;
    const bool own = std::any_of(fx_passes_.begin(), fx_passes_.end(), [&](const auto& f) { return f.first == name; });
    if (own || std::find(std::begin(RENDER_FX_NAMES), std::end(RENDER_FX_NAMES), name) != std::end(RENDER_FX_NAMES)) {
      out.push_back(p);
      continue;
    }
    std::string mine, theirs;
    for (const auto& f : fx_passes_) mine += (mine.empty() ? "" : ", ") + f.first;
    for (const std::string_view f : RENDER_FX_NAMES) theirs += (theirs.empty() ? "" : ", ") + std::string(f);
    warn("No fx pass \"" + name + "\" (the world's: " + (mine.empty() ? "none" : mine) + "; the renderer's: " + theirs + ").");
  }
  return out;
}

// (Capsules are budgeted: the objects' first, then entities nearest the camera, the focus first; one that can't have enough to read is left out.)
Frame World::frame() {
  const ResolvedRules r = rules();
  bake_objects();
  const camera::View view = cam_->view();
  Frame f;
  f.boxes.assign(baked_boxes_.begin(), baked_boxes_.begin() + static_cast<std::ptrdiff_t>(js::min(static_cast<double>(baked_boxes_.size()), max_boxes_)));
  f.capsules.assign(baked_capsules_.begin(), baked_capsules_.begin() + static_cast<std::ptrdiff_t>(js::min(static_cast<double>(baked_capsules_.size()), max_caps_)));
  f.dropped_boxes = js::max(0, static_cast<double>(baked_boxes_.size()) - max_boxes_);
  std::optional<std::string> focus_id;
  if (cam_->mode == "frame") {
    const Value* c = state.find("camera");
    const Value* showing = c ? c->find("showing") : nullptr;
    if (showing) focus_id = showing->as_string();
  } else focus_id = focus ? focus : player;
  const bool hide = cam_->hides_subject() && cam_->mode != "frame";
  std::vector<WorldEntity*> list;
  for (const auto& e : entities)
    if (!is_false(settings.get("show", e->thing())) && !(hide && focus_id && e->id == *focus_id)) list.push_back(e.get());
  const auto far = [&](const WorldEntity* e) {
    if (focus_id && e->id == *focus_id) return -1.0;
    const Vec3& p = e->pos();
    return dhypot(p[0] - view.eye[0], p[1] - view.eye[1], p[2] - view.eye[2]);
  };
  std::stable_sort(list.begin(), list.end(), [&](const WorldEntity* a, const WorldEntity* b) {
    const double d = far(a) - far(b);
    if (d != 0 && !std::isnan(d)) return d < 0;
    return json::js_less(a->id, b->id);
  });
  for (std::size_t i = 0; i < list.size(); ++i) {
    WorldEntity& ent = *list[i];
    const double left = max_caps_ - static_cast<double>(f.capsules.size());
    const double share = std::floor(left / static_cast<double>(list.size() - i));
    const double max = js::min(28, i == 0 ? left : js::max(share, js::min(left, 14)));
    if (max < 10) {
      f.dropped_entities.push_back(ent.id);
      continue;
    }
    if (ent.anim)
      for (const Capsule& c : ent.anim->capsules(ent, role_table(ent), max)) f.capsules.push_back({c.a, c.b, c.r, c.mat, ent.id});
  }
  std::vector<Value> passes = fx_list();
  const Value fog = *settings.get("render.fog");
  if (enabled("particles")) f.particles = parts_->list(r.rules.particle_size);
  f.view = {view, time, *settings.get("render.sun"), num("render.waterY"), fog[std::size_t{0}].as_number(), fog[1].as_number()};
  f.palette = palette_for(r);
  json::Array materials;
  for (const Value& m : materials_.as_array()) {
    json::Object o;
    for (const auto& kv : m.as_object())
      if (kv.first != "name") o.push_back(kv);
    materials.emplace_back(std::move(o));
  }
  f.materials = Value(std::move(materials));
  f.screen = r.rules.screen;
  f.dither = r.rules.dither;
  f.outline = r.rules.outline;
  const auto own = [&](const std::string& name) -> const FxPass* {
    for (const auto& p : fx_passes_)
      if (p.first == name) return &p.second;
    return nullptr;
  };
  for (const Value& p : passes) {
    f.fx.push_back(p["name"].as_string());
    if (!own(p["name"].as_string())) f.passes.push_back(p);
  }
  f.width = width;
  f.height = height;
  f.rules = r;
  f.stat_boxes = static_cast<double>(f.boxes.size());
  f.stat_capsules = static_cast<double>(f.capsules.size());
  for (const Value& p : passes) {
    const FxPass* pass = own(p["name"].as_string());
    if (pass && pass->frame) {
      if (auto next = pass->frame(f, *this, p)) f = std::move(*next);
    }
  }
  return f;
}

// (Only what changed is set: palette, materials, fx; then style, world and render.)
Frame World::draw(RendererLike& renderer) {
  Frame f = frame();
  const auto last = drawn_.find(&renderer);
  json::Array passes;
  for (const Value& p : f.passes) passes.push_back(p);
  const std::array<std::string, 3> now{f.palette.key, stringify(f.materials), stringify(Value(std::move(passes)))};
  const bool had = last != drawn_.end();
  if (renderer.width() != f.width || renderer.height() != f.height) renderer.set_target(f.width, f.height);
  if (!had || last->second[0] != now[0]) renderer.set_palette(f);
  if (!had || last->second[0] != now[0] || last->second[1] != now[1]) renderer.set_materials(f);
  if (renderer.has_fx() && (!had || last->second[2] != now[2])) renderer.set_fx(f.passes);
  drawn_[&renderer] = now;
  renderer.set_style(f);
  renderer.set_world(f);
  renderer.render(f);
  for (const std::string& name : f.fx)
    for (const auto& p : fx_passes_)
      if (p.first == name && p.second.draw) p.second.draw(renderer, f, *this);
  return f;
}

// ---- snapshots

std::string World::layout() const {
  std::vector<std::string> lines;
  for (const WorldObject& o : objects) lines.push_back(o.id + ":" + o.key + ":" + js_number(r6(o.pos[0])) + "," + js_number(r6(o.pos[1])) + "," + js_number(r6(o.pos[2])) + ":" + js_number(r6(o.yaw)) + ":" + js_number(r6(o.scale)));
  std::sort(lines.begin(), lines.end(), [](const std::string& a, const std::string& b) { return json::js_less(a, b); });
  std::string text;
  for (std::size_t i = 0; i < lines.size(); ++i) text += (i ? "|" : "") + lines[i];
  return digest(text);
}

Value World::body_fields(const WorldEntity& ent) const {
  if (ent.character) return plain(body_json(ent.character->state));
  return plain(Value(json::Object{{"pos", arr(ent.free.pos)}, {"vel", arr(ent.free.vel)}, {"facing", ent.free.facing}, {"mode", ent.free.mode}}));
}

Value World::snapshot() {
  std::vector<std::pair<std::string, double>> sorted;
  for (const auto& [k, S] : rngs_) sorted.emplace_back(k, S.cursor);
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return json::js_less(a.first, b.first); });
  json::Object rngs_json;
  for (const auto& [k, c] : sorted) rngs_json.emplace_back(k, c);
  json::Array ents;
  for (const auto& e : entities) {
    json::Object o{{"id", e->id}, {"tags", strings(e->tags)}, {"make", e->make}, {"materials", e->materials}, {"brain", opt_text(e->brain)}, {"mind", e->mind}, {"intent", intent_json(e->intent)},
                   {"hold", e->hold}, {"frozen", e->frozen}, {"hasBody", e->has_body}, {"tuning", e->tuning}, {"body", body_fields(*e)}};
    if (e->held_key) o.emplace_back("heldKey", *e->held_key);
    o.emplace_back("anim", e->anim ? e->anim->save() : Value(nullptr));
    ents.emplace_back(std::move(o));
  }
  json::Array pool;
  for (const PoolParticle& q : parts_->save()) pool.push_back(pool_json(q));
  json::Object saved;
  for (const System* s : static_cast<const World*>(this)->ordered())
    if (s->save) saved.emplace_back(s->name, s->save(*this));
  return plain(Value(json::Object{{"v", 2}, {"seed", seed}, {"steps", steps}, {"time", time}, {"target", Value(json::Array{width, height})}, {"settings", settings.to_json()}, {"layout", layout()}, {"state", state},
                            {"rngs", Value(std::move(rngs_json))}, {"intent", intent_json(intent)}, {"input", Value(json::Object{{"driver", std::string(name_of(input->arbiter().driver))}, {"idleFor", input->arbiter().idle_for}})},
                            {"player", opt_text(player)}, {"focus", opt_text(focus)}, {"entities", Value(std::move(ents))}, {"particles", Value(std::move(pool))}, {"camera", camera::camera_state_json(cam_->save())}, {"systems", Value(std::move(saved))}}));
}

void World::restore(const Value& s) {
  const Value* version = s.find("v");
  if (!version || !version->is_number() || version->as_number() != 2) throw std::invalid_argument("A v" + (version ? stringify(*version) : std::string("undefined")) + " snapshot: this world restores v2 (the proof of concept's v1 carried no camera or animator state).");
  if (s["layout"].as_string() != layout()) {
    if (!generator) throw std::logic_error("This snapshot is of another level, and the world has no generator to rebuild it with.");
    settings.load(s["settings"]);
    generate(*generator);
    if (s["layout"].as_string() != layout()) throw std::logic_error("Rebuilt the level from the snapshot's settings, and it still differs.");
  }
  settings.load(s["settings"]);
  set_target(s["target"][std::size_t{0}].as_number(), s["target"][1].as_number());
  entities.clear();
  for (const Value& e : s["entities"].as_array()) {
    auto ent = std::make_unique<WorldEntity>();
    ent->id = e["id"].as_string();
    ent->tags = strings_of(e["tags"]);
    ent->make = e["make"];
    if (!entity_gen_) throw std::logic_error("world.restore needs an EntityGen for its entities.");
    ent->built = entity_gen_->build(ent->make);
    ent->anim = entity_gen_->animator(ent->make);
    if (ent->anim) ent->anim->load(e["anim"]);
    ent->materials = e["materials"];
    ent->brain = text_of(e["brain"]);
    ent->mind = e["mind"];
    ent->intent = entity_intent_of(e["intent"]);
    ent->hold = e["hold"];
    ent->frozen = e["frozen"].as_bool();
    ent->has_body = e["hasBody"].as_bool();
    ent->tuning = e["tuning"];
    ent->height = ent->built.height;
    ent->radius = ent->built.radius;
    if (const Value* h = e.find("heldKey")) ent->held_key = h->as_string();
    const Value& body = e["body"];
    make_body(*ent, vec3(body["pos"]), body["facing"].as_number(), &body);
    entities.push_back(std::move(ent));
  }
  steps = s["steps"].as_number();
  time = s["time"].as_number();
  state = s["state"];
  rngs_.clear();
  for (const auto& [k, cursor] : s["rngs"].as_object()) rngs_.emplace(k, NamedStream(hex_seed, "rng:" + k, cursor.as_number()));
  intent = world_intent_of(s["intent"]);
  if (const Value& d = s["input"]["driver"]; !d.is_null()) {
    input->arbiter().driver = *driver_named(d.as_string());
    input->arbiter().idle_for = s["input"]["idleFor"].as_number();
  }
  player = text_of(s["player"]);
  focus = text_of(s["focus"]);
  acc_ = 0;
  std::vector<PoolParticle> pool;
  for (const Value& q : s["particles"].as_array()) pool.push_back(pool_of(q));
  parts_->load(std::move(pool));
  new_camera();
  cam_->load(camera::camera_state_of(s["camera"], *cam_));
  palette_version_ += 1;
  if (const Value* saved = s.find("systems"))
    for (const auto& [name, data] : saved->as_object())
      for (const System& sys : systems_)
        if (sys.name == name && sys.load) sys.load(*this, data);
  sync_solids();
}

// ---- the snapshot as bytes: packages/codec/src/schemas/world.ts, look.ts and particles.ts

schema::Type settings_schema() {
  using namespace schema;
  const Type layer = map(ref("settings"), dyn(), false);
  return named("keel/world/settings", struct_({{"scopes", map(ref("scopes"), layer, false)}}), 1, "A world's settings: scopes (engine, project, scene, seed, runtime, tag:*, id:*, seed:*), their values and locks.");
}

namespace {
schema::Type entity_make_schema() {
  using namespace schema;
  const auto names = [](std::initializer_list<const char*> list) {
    json::Array a;
    for (const char* s : list) a.emplace_back(s);
    return a;
  };
  const auto scale = [] { return optional(fixed(0, 4, 0.001, OffGrid::exact)); };
  const Type seed_text = ref("str", true);
  const Type oklch = tuple({fixed(0, 1, 0.001, OffGrid::exact), fixed(0, 0.5, 0.001, OffGrid::exact), fixed(0, 360, 0.01, OffGrid::exact)});
  const json::Array species = names({"human", "cat", "fox", "bunny", "rabbit", "bear", "mouse", "frog", "dog", "deer"});
  const Type pins = struct_({
      {"kind", optional(enum_of(names({"humanoid", "anthro", "animal"})))}, {"species", optional(enum_of(species, 32, false, true))},
      {"height", scale()}, {"head", scale()}, {"legs", scale()}, {"arms", scale()}, {"girth", scale()},
      {"ears", optional(enum_of(names({"none", "point", "tuft", "tall", "long", "lop", "round", "big", "flop", "side"}), 16, false, true))},
      {"earSize", scale()}, {"snout", scale()}, {"tail", scale()}, {"eyes", scale()},
      {"coat", optional(enum_of(names({"plain", "socks", "muzzle", "tipped"}), 8, false, true))}, {"hair", optional(enum_of(names({"none", "short", "long", "bun", "spiky", "pony"}), 8, false, true))},
      {"top", optional(enum_of(names({"jacket", "hoodie", "tee", "vest", "none"}), 8, false, true))}, {"hood", optional(boolean())},
      {"pants", optional(enum_of(names({"long", "shorts", "none"}), 4, false, true))}, {"shoes", optional(enum_of(names({"sneakers", "boots", "bare"}), 4, false, true))},
      {"pack", optional(enum_of(names({"round", "tall", "small", "none"}), 8, false, true))}, {"accessory", optional(enum_of(names({"none", "scarf", "cap", "goggles", "headband", "collar"}), 8, false, true))},
      {"antlers", optional(boolean())}, {"stride", scale()}, {"furColour", optional(oklch)},
      {"outfitColour", optional(struct_({{"cloth", oklch}, {"clothAlt", oklch}, {"accent", oklch}}))}, {"hairColour", optional(oklch)}}, true);
  return named("keel/entity/make", struct_({{"seed", seed_text}, {"kind", enum_of(names({"humanoid", "anthro", "animal"}), 8)}, {"species", optional(enum_of(species, 32, false, true))}, {"pins", optional(pins)},
                                            {"size", optional(fixed(0, 64, 0.001, OffGrid::exact))}}, true), 1, "An entity's seed and pins: everything its spec is rebuilt from.");
}
}  // namespace

schema::Type world_snapshot_schema() {
  using namespace schema;
  const Type particle = struct_({{"kind", ref("recipes")}, {"p", tuple({num(), num(), num()})}, {"v", tuple({num(), num(), num()})}, {"age", num()}, {"life", num()}, {"size", num()}, {"light", num()}, {"ramp", ref("ramps")}});
  const Type entity = struct_({{"id", ref("ids")}, {"tags", array(ref("tags"))}, {"make", entity_make_schema()}, {"materials", map(ref("roles"), ref("mats"), false)}, {"brain", nullable(ref("brains"))},
                               {"mind", dyn()}, {"intent", dyn()}, {"hold", dyn()}, {"frozen", boolean()}, {"hasBody", boolean()}, {"tuning", dyn()}, {"body", dyn()}, {"heldKey", optional(ref("clips"))}, {"anim", dyn()}}, true);
  return named("keel/world/snapshot", struct_({{"v", constant(2)}, {"seed", ref("str", true)}, {"steps", varuint(8)}, {"time", num()}, {"target", tuple({uint_(16), uint_(16)})}, {"settings", settings_schema()}, {"layout", string()}, {"state", dyn()},
                                               {"rngs", map(ref("rngs"), varuint(4), false)}, {"intent", dyn()}, {"input", struct_({{"driver", nullable(ref("drivers"))}, {"idleFor", num()}})}, {"player", nullable(ref("ids"))}, {"focus", nullable(ref("ids"))},
                                               {"entities", array(entity)}, {"particles", array(particle)}, {"camera", dyn()}, {"systems", map(ref("systems"), dyn(), false)}}, true), 1, "A world's snapshot: everything the simulation needs to go on exactly (world.restore takes it back).");
}

std::vector<std::uint8_t> World::snapshot_bytes() { return codec::encode(world_snapshot_schema(), snapshot()); }
void World::restore_bytes(std::span<const std::uint8_t> bytes) {
  Value snap;
  try {
    snap = codec::decode(world_snapshot_schema(), bytes);
  } catch (const std::exception& e) {
    throw std::invalid_argument(std::string("These bytes aren't a world snapshot (keel/world/snapshot): ") + e.what());
  }
  restore(snap);
}

}  // namespace keel::world
