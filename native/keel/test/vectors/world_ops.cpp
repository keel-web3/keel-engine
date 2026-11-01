// The ops behind packages/world: vectors/tools/world-ops.ts, op for op. world.settings saves and reloads at the command a case names.
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/dmath.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "keel/targets.hpp"
#include "keel/world.hpp"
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


// ---- the runtime: a scene both sides build from. See vectors/tools/world-ops.ts for why the table and the stand-in animators are here.

Value vec_json(const Vec3& v) { return Value(json::Array{v[0], v[1], v[2]}); }
Vec3 vec_of(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number(), v[2].as_number()}; }

using Log = std::vector<std::string>;
struct SceneRun;
void say(Log& log, json::Array line) { log.push_back(json::canonical(json::parse(stringify(Value(std::move(line)))))); }

class TableAnim : public EntityAnim {
 public:
  TableAnim(Log* log, std::string id, double height, double radius) : log_(log), id_(std::move(id)), height_(height), radius_(radius) {}
  void hold(const std::string& clip, const Value& params) override { say(*log_, {"hold", id_, clip, params}); }
  void release() override { say(*log_, {"release", id_}); }
  void step(double, const WorldEntity&) override {}
  std::vector<Capsule> capsules(const WorldEntity& ent, const Value& roles, std::optional<double> max) const override {
    std::vector<Capsule> out;
    const Vec3& p = ent.pos();
    const Value* body = roles.find("body");
    const double n = std::min(3.0, max.value_or(3));
    for (double i = 0; i < n; i += 1) out.push_back({{p[0], p[1] + (i * height_) / 3, p[2]}, {p[0], p[1] + ((i + 1) * height_) / 3, p[2]}, radius_, body ? body->as_number() : 0});
    return out;
  }
  Value save() const override { return nullptr; }
  void load(const Value&) override {}

 private:
  Log* log_;
  std::string id_;
  double height_, radius_;
};
class TableGen : public EntityGen {
 public:
  TableGen(const Value* table, Log* log) : table_(table), log_(log) {}
  Value natural_species(const std::string& seed, const std::string& kind) override { return (*table_)["natural"][seed + "|" + kind]; }
  const Value& row(const Value& make) const { return (*table_)["built"][json::canonical(make)]; }
  EntityBuilt build(const Value& make) override {
    const Value& b = row(make);
    return {b["quadruped"].as_bool(), b["shoulderH"].as_number(), b["bodyR"].as_number(), b["height"].as_number(), b["radius"].as_number()};
  }
  std::unique_ptr<EntityAnim> animator(const Value& make) override {
    const Value& b = row(make);
    return std::make_unique<TableAnim>(log_, spawning, b["height"].as_number(), b["radius"].as_number());
  }
  std::string spawning;

 private:
  const Value* table_;
  Log* log_;
};

WorldObject object_of(const Value& v) {
  WorldObject o;
  o.id = v["id"].as_string();
  o.key = v["key"].as_string();
  for (const Value& t : v["tags"].as_array()) o.tags.push_back(t.as_string());
  o.pos = vec_of(v["pos"]);
  o.yaw = v["yaw"].as_number();
  o.scale = v["scale"].as_number();
  for (const Value& b : v["colliders"].as_array()) {
    Solid s;
    s.c = vec_of(b["c"]);
    s.h = vec_of(b["h"]);
    s.yaw = b["yaw"].as_number();
    o.colliders.push_back(s);
  }
  for (const Value& r : v["rails"].as_array()) {
    Rail line;
    for (const Value& p : r.as_array()) line.push_back(vec_of(p));
    o.rails.push_back(std::move(line));
  }
  for (const Value& p : v["parts"].as_array()) {
    ObjectPart q;
    if (const Value* m = p.find("mat")) q.mat = *m;
    q.render = p["render"].as_bool();
    q.has_prim = p.find("box") != nullptr;
    if (q.has_prim) {
      q.box = p["box"].as_bool();
      q.c = vec_of(p["c"]);
      q.h = vec_of(p["h"]);
      q.yaw = p["yaw"].as_number();
      q.a = vec_of(p["a"]);
      q.b = vec_of(p["b"]);
      q.r = p["r"].as_number();
    }
    o.parts.push_back(std::move(q));
  }
  return o;
}
SpawnOptions spawn_of(const Value& v) {
  SpawnOptions o;
  o.id = v["id"].as_string();
  if (const Value* x = v.find("seed")) o.seed = x->as_string();
  if (const Value* x = v.find("kind")) o.kind = x->as_string();
  if (const Value* x = v.find("species")) o.species = *x;
  if (const Value* x = v.find("tags"))
    for (const Value& t : x->as_array()) o.tags.push_back(t.as_string());
  if (const Value* x = v.find("pins")) o.pins = *x;
  if (const Value* x = v.find("size")) o.size = x->as_number();
  if (const Value* x = v.find("materials")) o.materials = *x;
  if (const Value* x = v.find("brain")) o.brain = x->as_string();
  if (const Value* x = v.find("body")) o.body = x->as_bool();
  if (const Value* x = v.find("tuning")) o.tuning = *x;
  if (const Value* x = v.find("pos")) o.pos = vec_of(*x);
  if (const Value* x = v.find("yaw")) o.yaw = x->as_number();
  if (const Value* x = v.find("player")) o.player = x->as_bool();
  return o;
}
Value frame_json(const Frame& f, const ResolvedRules& r) {
  json::Array boxes, caps, parts;
  for (const FrameBox& b : f.boxes) boxes.emplace_back(json::Object{{"c", vec_json(b.c)}, {"h", vec_json(b.h)}, {"yaw", b.yaw}, {"mat", b.mat}, {"id", b.id}});
  for (const FrameCapsule& c : f.capsules) caps.emplace_back(json::Object{{"a", vec_json(c.a)}, {"b", vec_json(c.b)}, {"r", c.r}, {"mat", c.mat}, {"id", c.id}});
  for (const ParticleView& q : f.particles) parts.emplace_back(json::Object{{"p", vec_json(q.p)}, {"size", q.size}, {"ramp", q.ramp}, {"light", q.light}});
  json::Object ramps;
  for (const auto& [name, span] : f.palette.ramps) ramps.emplace_back(name, Value(json::Array{span[0], span[1]}));
  json::Array colours, fx, passes, dropped;
  for (const Value& c : f.palette.colours) colours.push_back(c);
  for (const std::string& n : f.fx) fx.emplace_back(n);
  for (const Value& p : f.passes) passes.push_back(p);
  for (const std::string& e : f.dropped_entities) dropped.emplace_back(e);
  json::Object from;
  for (int i = 0; i < kRules; ++i) from.emplace_back(std::string(name_of(static_cast<Rule>(i))), r.from[static_cast<std::size_t>(i)]);
  return Value(json::Object{
      {"boxes", Value(std::move(boxes))}, {"capsules", Value(std::move(caps))}, {"particles", Value(std::move(parts))},
      {"view", Value(json::Object{{"eye", vec_json(f.view.view.eye)}, {"target", vec_json(f.view.view.target)}, {"fov", f.view.view.fov}, {"time", f.view.time}, {"sun", f.view.sun}, {"waterY", f.view.water_y}, {"fogNear", f.view.fog_near}, {"fogFar", f.view.fog_far}})},
      {"palette", Value(json::Object{{"name", f.palette.name ? Value(*f.palette.name) : Value(nullptr)}, {"colours", Value(std::move(colours))}, {"ramps", Value(std::move(ramps))}, {"key", f.palette.key}})},
      {"materials", f.materials}, {"style", Value(json::Object{{"screen", f.screen}, {"dither", f.dither}, {"outline", f.outline}})}, {"fx", Value(std::move(fx))}, {"passes", Value(std::move(passes))},
      {"target", Value(json::Object{{"width", f.width}, {"height", f.height}})},
      {"stats", Value(json::Object{{"boxes", f.stat_boxes}, {"capsules", f.stat_capsules}, {"dropped", Value(json::Object{{"boxes", f.dropped_boxes}, {"entities", Value(std::move(dropped))}})}})}, {"from", Value(std::move(from))}});
}
class LogRenderer : public RendererLike {
 public:
  explicit LogRenderer(Log* log) : log_(log) {}
  double width() const override { return w_; }
  double height() const override { return h_; }
  void set_target(double w, double h) override { w_ = w; h_ = h; say(*log_, {"setTarget", w, h}); }
  void set_palette(const Frame& f) override {
    json::Object ramps;
    for (const auto& [name, span] : f.palette.ramps) ramps.emplace_back(name, Value(json::Array{span[0], span[1]}));
    say(*log_, {"setPalette", Value(std::move(ramps))});
  }
  void set_materials(const Frame& f) override { say(*log_, {"setMaterials", f.materials}); }
  bool has_fx() const override { return true; }
  void set_fx(const std::vector<Value>& passes) override { say(*log_, {"setFx", Value(json::Array(passes.begin(), passes.end()))}); }
  void set_style(const Frame& f) override { say(*log_, {"setStyle", Value(json::Object{{"screen", f.screen}, {"dither", f.dither}, {"outline", f.outline}})}); }
  void set_world(const Frame& f) override { say(*log_, {"setWorld", static_cast<double>(f.boxes.size()), static_cast<double>(f.capsules.size())}); }
  void render(const Frame& f) override { say(*log_, {"render", f.view.time}); }

 private:
  Log* log_;
  double w_ = 128, h_ = 128;
};

Value event_json(const WorldEvent& ev) {
  Value o(json::Object{{"type", ev.type}, {"time", ev.time}, {"step", ev.step}});
  for (const auto& [k, v] : ev.data.as_object()) o.set(k, v);
  return o;
}

struct SceneRun {
  const Value scene, table;
  Log log;
  std::shared_ptr<TableGen> gen;
  std::shared_ptr<double> spin = std::make_shared<double>(0);
  std::unique_ptr<World> w;
  LogRenderer renderer{&log};
  std::optional<std::string> saved;

  SceneRun(Value sc, Value tb) : scene(std::move(sc)), table(std::move(tb)) {
    w = build();
    w->generate(generator());
    for (const Value& c : scene["commands"].as_array()) command(c);
    json::Array warnings;
    for (const std::string& t : w->warnings) warnings.emplace_back(t);
    say(log, {"end", w->steps, w->time, Value(std::move(warnings))});
  }
  std::unique_ptr<World> build() {
    WorldOptions o;
    o.seed = scene["seed"].as_string();
    if (const Value* v = scene.find("size")) {
      o.width = (*v)[std::size_t{0}].as_number();
      o.height = (*v)[1].as_number();
    }
    if (const Value* v = scene.find("step")) o.step = v->as_number();
    if (const Value* v = scene.find("config")) o.config = *v;
    if (const Value* v = scene.find("camera")) o.camera = *v;
    if (const Value* v = scene.find("materials")) o.materials = *v;
    if (const Value* v = scene.find("palettes"))
      for (const auto& [name, ramps] : v->as_object()) {
        std::vector<std::pair<std::string, std::vector<Value>>> list;
        for (const auto& [ramp, colours] : ramps.as_object()) list.emplace_back(ramp, colours.as_array());
        o.palettes.emplace_back(name, [list](World&, const ResolvedRules&) { return list; });
      }
    if (const Value* v = scene.find("budget")) {
      if (const Value* x = v->find("capsules")) o.budget.capsules = x->as_number();
      if (const Value* x = v->find("boxes")) o.budget.boxes = x->as_number();
    }
    gen = std::make_shared<TableGen>(&table, &log);
    o.entity_gen = gen;
    auto out = std::make_unique<World>(std::move(o));
    World& world = *out;
    world.on("*", [this](const WorldEvent& ev, World&) { say(log, {"ev", event_json(ev)}); });
    world.brain("walker", [](World& b, WorldEntity& ent, double) -> std::optional<PartialEntityIntent> {
      const double a = b.rng("brain:" + ent.id).f();
      PartialEntityIntent i;
      i.move = Vec2{dsin(b.time * 1.7 + a * 0.1), dcos(b.time * 1.1)};
      i.jump = std::fmod(b.steps, 240) == 100;
      return i;
    });
    world.brain("sitter", [](World& b, WorldEntity& ent, double) -> std::optional<PartialEntityIntent> {
      if (b.steps == 50) {
        ent.hold = Value(json::Object{{"clip", "sit"}, {"params", Value(json::Object{{"low", 1}})}});
        ent.frozen = true;
        ent.mind.set("sat", b.steps);
      }
      return std::nullopt;
    });
    auto n = std::make_shared<double>(0);
    SystemDef spin_def;
    spin_def.order = 650;
    spin_def.step = [n](World& b, double) {
      *n += 1;
      if (std::fmod(*n, 60) == 0) {
        ParticlePool::Emit e;
        e.count = 3;
        b.particles().emit("dust", {1, 2, 3}, e);
        b.emit("tick", Value(json::Object{{"n", *n}}));
      }
    };
    spin_def.save = [n](World&) { return Value(json::Object{{"n", *n}}); };
    spin_def.load = [n](World&, const Value& data) { *n = data["n"].as_number(); };
    world.system("spin", std::move(spin_def));
    FxPass tint;
    tint.frame = [](Frame f, World&, const Value& p) -> std::optional<Frame> {
      const Value* add = p.find("add");
      f.stat_boxes += add && !add->is_null() ? add->as_number() : 1;
      return f;
    };
    tint.draw = [this](RendererLike&, const Frame&, World&) { say(log, {"tint-draw"}); };
    world.fx("tint", std::move(tint));
    if (const Value* v = scene.find("drive"); v && v->as_string() == "walk")
      world.drive([](World& b, double) {
        PartialIntent i;
        i.move = Vec2{dsin(b.time), dcos(b.time * 0.7)};
        i.look = Vec2{0.001, 0};
        i.jump = std::fmod(b.steps, 200) == 100;
        i.player = true;
        i.driver = "player";
        return i;
      });
    return out;
  }
  Generator generator() {
    Generator g;
    g.name = "scene";
    g.build = [this](Gen& gn, World&) {
      const std::vector<Value> letters{"a", "b", "c"}, nums{1, 2, 3};
      const std::vector<double> weights{0, 1, 0};
      const auto val = [](const MaybeValue& v) { return v ? *v : Value(nullptr); };
      const Value a = val(gn.choose("pick", letters)), b = val(gn.choose("heavy", nums, std::nullopt, std::span<const double>(weights)));
      const Value c = val(gn.int_("count", 1, 9)), e = val(gn.between("wide", 0, 2, Thing("x", {}))), f = val(gn.chance("coin", 0.5));
      NamedStream S = gn.stream("s");
      say(log, {"gen", a, b, c, e, f, S.f()});
      gn.warn("a generator's warning");
      if (const Value* list = scene.find("objects"))
        for (const Value& spec : list->as_array()) gn.world().add_object(object_of(table["objects"][spec["id"].as_string()]));
      if (const Value* list = scene.find("spawns"))
        for (const Value& o : list->as_array()) {
          gen->spawning = o["id"].as_string();
          gn.spawn(spawn_of(o));
        }
    };
    return g;
  }
  void restore_named(const Value& snap) {
    w->restore(snap);
    relabel();
  }
  void relabel() {
    for (const auto& e : w->entities) e->anim = std::make_unique<TableAnim>(&log, e->id, e->height, e->radius);
  }
  std::vector<std::uint8_t> bytes() { return w->snapshot_bytes(); }
  void command(const Value& c) {
    const std::string op = c[std::size_t{0}].as_string();
    const Value& a = c.as_array().size() > 1 ? c[1] : none_;
    const Value& b = c.as_array().size() > 2 ? c[2] : none_;
    const Value& v = c.as_array().size() > 3 ? c[3] : none_;
    const auto write = [](const WriteResult& r) { return Value(write_json(r)); };
    try {
      if (op == "step") for (double i = 0; i < a.as_number(); i += 1) w->step_once();
      else if (op == "apart") for (double i = 0; i < a.as_number(); i += 1) {
        for (const SystemInfo& s2 : w->systems()) if (s2.enabled) w->step_system(s2.name);
        w->time += w->dt;
        w->steps += 1;
      }
      else if (op == "sim") w->simulate(a.as_number());
      else if (op == "real") say(log, {"real", w->step(a.as_number())});
      else if (op == "set") say(log, {"set", write(w->set(a.as_string(), b.as_string(), v))});
      else if (op == "lock") say(log, {"lock", write(w->lock(a.as_string(), b.as_string(), v))});
      else if (op == "unlock") say(log, {"unlock", write(w->unlock(a.as_string(), b.as_string()))});
      else if (op == "unset") say(log, {"unset", write(w->unset(a.as_string(), b.as_string()))});
      else if (op == "locks") {
        json::Array out;
        for (const WriteResult& r : w->apply_locks(a.as_string())) out.push_back(write(r));
        say(log, {"locks", Value(std::move(out))});
      }
      else if (op == "tele") w->teleport(a.as_string(), vec_of(b), v.is_null() ? std::nullopt : std::optional<double>(v.as_number()));
      else if (op == "remove") w->remove(a.as_string());
      else if (op == "rail") {
        Rail line;
        for (const Value& p : a.as_array()) line.push_back(vec_of(p));
        w->add_rail(line);
      }
      else if (op == "enable") say(log, {"enable", write(w->enable(a.as_string(), b.as_bool()))});
      else if (op == "target") w->set_target(a.as_number(), b.is_null() ? std::nullopt : std::optional<double>(b.as_number()));
      else if (op == "frame") { const Frame f = w->frame(); say(log, {"frame", frame_json(f, f.rules)}); }
      else if (op == "draw") { const Frame f = w->draw(renderer); say(log, {"drew", frame_json(f, f.rules)}); }
      else if (op == "snap") say(log, {"snap", s(sha256_hex(bytes()))});
      else if (op == "save") saved = stringify(w->snapshot());
      else if (op == "back") restore_named(json::parse(*saved));
      else if (op == "round") { w->restore_bytes(bytes()); relabel(); }
      else if (op == "reload") {
        const std::string snap = stringify(w->snapshot());
        w = build();
        w->generate(generator());
        restore_named(json::parse(snap));
      }
      else if (op == "regen") w->generate(generator());
      else if (op == "explain") {
        const Explanation e = w->explain(a.as_string(), b.is_null() ? MaybeThing() : MaybeThing(Thing(b.as_string(), {})));
        say(log, {"explain", Value(json::Object{{"value", e.value ? *e.value : Value(nullptr)}, {"layer", e.layer ? Value(*e.layer) : Value(nullptr)}, {"effective", e.effective ? *e.effective : Value(nullptr)}, {"rule", e.rule ? Value(*e.rule) : Value(nullptr)}})});
      }
      else if (op == "player") w->player = a.as_string();
      else if (op == "focus") w->focus = a.as_string();
      else if (op == "place") w->add_object(object_of(table["objects"][a.as_string()]));
      else if (op == "hold") w->entity(a.as_string())->hold = b;
      else if (op == "freeze") w->entity(a.as_string())->frozen = b.as_bool();
      else if (op == "key") w->input->key(a.as_string(), b.as_bool());
      else if (op == "look") w->input->look(a.as_number(), b.as_number());
      else if (op == "rec") w->record();
      else if (op == "replay") {
        auto l = *w->stop_recording();
        say(log, {"recorded", static_cast<double>(l.size()), l.empty() ? Value(nullptr) : intent_json(l[0])});
        w->replay(std::move(l));
      }
      else if (op == "mat") say(log, {"mat", w->mat(a)});
      else if (op == "emit") {
        ParticlePool::Emit e;
        if (const Value* x = v.find("count")) e.count = x->as_number();
        if (const Value* x = v.find("spread")) e.spread = x->as_number();
        if (const Value* x = v.find("vel")) e.vel = vec_of(*x);
        w->particles().emit(a.as_string(), vec_of(b), e);
      }
      else if (op == "clear") w->particles().clear();
      else if (op == "systems") {
        json::Array out;
        for (const SystemInfo& s2 : w->systems()) out.emplace_back(json::Object{{"name", s2.name}, {"order", s2.order}, {"enabled", s2.enabled}});
        say(log, {"systems", Value(std::move(out))});
      }
      else if (op == "unsystem") say(log, {"unsystem", w->remove_system(a.as_string())});
      else if (op == "layout") {
        json::Array warnings;
        for (const std::string& t : w->warnings) warnings.emplace_back(t);
        say(log, {"layout", w->layout(), Value(std::move(warnings)), static_cast<double>(w->boxes.size()), static_cast<double>(w->rails.size())});
      }
      else if (op == "spawn") { gen->spawning = a["id"].as_string(); w->spawn(spawn_of(a)); }
      else if (op == "stale") w->restore(Value(json::Object{{"v", 1}}));
      else if (op == "camera") { camera::Camera& cam = w->camera(); say(log, {"camera", cam.mode, vec_json(cam.eye), vec_json(cam.target), cam.fov}); }
      else throw std::logic_error("no command " + op);
    } catch (const std::exception& e) {
      if (std::string(e.what()).rfind("no command", 0) == 0) throw;
      say(log, {"threw", e.what()});
    }
  }
  const Value none_;
};
std::pair<Value, Value> scene_of(const std::string& text) {
  const std::size_t at = text.find('\x01');
  return {json::parse(text.substr(0, at)), json::parse(text.substr(at + 1))};
}

}  // namespace

void add_world_ops(Table& t) {
  t["world.scene"] = [](const Tokens& in) {
    auto [scene, table] = scene_of(s_of(in.at(0)));
    SceneRun run(std::move(scene), std::move(table));
    if (const char* path = std::getenv("KEEL_WORLD_DUMP")) {
      std::ofstream file(path, std::ios::app);
      for (const std::string& line : run.log) file << line << "\n";
    }
    std::string text;
    for (std::size_t i = 0; i < run.log.size(); ++i) text += (i ? "\n" : "") + run.log[i];
    return Tokens{sha_of(text), sha_of(std::span<const std::uint8_t>(run.bytes())), u(run.log.size()), d(run.w->time)};
  };
  t["world.alone"] = [](const Tokens& in) {
    auto [scene, table] = scene_of(s_of(in.at(0)));
    const auto steps = static_cast<double>(u(std::string_view(in.at(1))));
    Value apart = scene;
    apart.set("commands", Value(json::Array{Value(json::Array{"apart", steps}), Value(json::Array{"snap"})}));
    const auto bytes = SceneRun(std::move(apart), std::move(table)).bytes();
    return Tokens{sha_of(std::span<const std::uint8_t>(bytes))};
  };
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
