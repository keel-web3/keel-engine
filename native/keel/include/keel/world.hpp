// packages/world/src/world.ts: entities that move, objects that don't, rails, water, a camera, input and particles held in one place and
// stepped by systems in a fixed order on a fixed step. input (0), control (100), physics (200), animation (300), particles (400), camera (500),
// custom (600 unless told). frame() gives what a renderer takes as plain data.
//
// `object` isn't ported and `entity` has only its rig here, so what the TypeScript gets from them comes in as data:
//   a WorldObject carries the colliders, rails and parts placeObject, worldColliders and worldRails would have given;
//   EntityGen is what entityOf, skinOf and posed give; EntityAnim is what animator gives.
// The manifest names every function that stands behind them.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "keel/camera.hpp"
#include "keel/input.hpp"
#include "keel/particles.hpp"
#include "keel/physics.hpp"
#include "keel/schema.hpp"
#include "keel/world_settings.hpp"

namespace keel::world {

using Vec2 = std::array<double, 2>;

struct EntityIntent {
  Vec2 move{0, 0};
  bool jump = false, hold = false;
};
struct WorldIntent : EntityIntent {
  std::optional<Vec2> axes;
  Vec2 look{0, 0};
  std::optional<bool> sprint;
  std::string driver = "autopilot";
  bool player = false;
};
/** What a driver gives: anything not there takes the input system's default. */
struct PartialIntent {
  std::optional<Vec2> move, axes, look;
  std::optional<bool> jump, hold, sprint;
  std::optional<std::string> driver;
  std::optional<bool> player;
};
struct PartialEntityIntent {
  std::optional<Vec2> move;
  std::optional<bool> jump, hold;
};

/** A body with no physics: it goes where its intent says, through everything. */
struct FreeBody {
  Vec3 pos{0, 0, 0}, vel{0, 0, 0};
  double facing = 0;
  std::string mode = "ground";
};

/** What entityOf, skinOf and posed tell the world about a made entity. */
struct EntityBuilt {
  bool quadruped = false;
  double shoulder_h = 0, body_r = 0;
  double height = 0, radius = 0;
};
struct WorldEntity;
struct Capsule {
  Vec3 a{0, 0, 0}, b{0, 0, 0};
  double r = 0, mat = 0;
};
/** What animator(spec) is to a world. */
class EntityAnim {
 public:
  virtual ~EntityAnim() = default;
  virtual void hold(const std::string& clip, const Value& params) = 0;
  virtual void release() = 0;
  virtual void step(double dt, const WorldEntity& entity) = 0;
  /** `max` none: as many as it has. */
  virtual std::vector<Capsule> capsules(const WorldEntity& entity, const Value& roles, std::optional<double> max) const = 0;
  virtual Value save() const = 0;
  virtual void load(const Value& state) = 0;
};
/** What a world can't make without packages/entity's generator. */
class EntityGen {
 public:
  virtual ~EntityGen() = default;
  /** entityOf(seed, { kind }).species */
  virtual Value natural_species(const std::string& seed, const std::string& kind) = 0;
  /** entityOf(make.seed, make) and what's read off it. Throws for a make the catalogue refuses. */
  virtual EntityBuilt build(const Value& make) = 0;
  virtual std::unique_ptr<EntityAnim> animator(const Value& make) = 0;
};

struct WorldEntity {
  std::string id;
  std::vector<std::string> tags;
  Value make;
  EntityBuilt built;
  std::unique_ptr<EntityAnim> anim;
  Value materials = Value(json::Object{});
  std::optional<std::string> brain;
  Value mind = Value(json::Object{});
  EntityIntent intent;
  Value hold;
  bool frozen = false, has_body = true;
  /** Partial Tuning, camelCase as the TypeScript's. */
  Value tuning = Value(json::Object{});
  std::string body_key;
  double height = 0, radius = 0;
  std::optional<std::string> held_key;
  std::unique_ptr<Character> character;
  FreeBody free;

  const Vec3& pos() const { return character ? character->state.pos : free.pos; }
  const Vec3& vel() const { return character ? character->state.vel : free.vel; }
  double facing() const { return character ? character->state.facing : free.facing; }
  std::string mode() const { return character ? std::string(name_of(character->state.mode)) : free.mode; }
  Thing thing() const { return Thing(id, tags); }
};

/** One part of an object, as bakeObjects reads inst.def.parts. */
struct ObjectPart {
  /** A name or a number; nothing is the definition's own 0. */
  MaybeValue mat;
  bool render = true;
  bool has_prim = true;
  bool box = true;
  Vec3 c{0, 0, 0}, h{0, 0, 0};
  double yaw = 0;
  Vec3 a{0, 0, 0}, b{0, 0, 0};
  double r = 0;
};
/** A placed object: what placeObject, worldColliders and worldRails give, as data. */
struct WorldObject {
  std::string id, key;
  std::vector<std::string> tags;
  Vec3 pos{0, 0, 0};
  double yaw = 0, scale = 1;
  std::vector<Solid> colliders;
  std::vector<Rail> rails;
  std::vector<ObjectPart> parts;
};

struct SpawnOptions {
  std::string id;
  std::optional<std::string> seed, kind;
  MaybeValue species;
  std::vector<std::string> tags;
  Value pins = Value(json::Object{});
  std::optional<double> size;
  Value materials = Value(json::Object{});
  std::optional<std::string> brain;
  Value mind = Value(json::Object{});
  bool body = true;
  Value tuning = Value(json::Object{});
  Vec3 pos{0, 0, 0};
  double yaw = 0;
  bool player = false;
};

struct RenderBudget {
  double boxes = 256, capsules = 256, ramps = 256, materials = 255;
};
inline constexpr std::string_view RENDER_FX_NAMES[] = {"glow", "outline", "dither", "grade", "rim", "fog", "vignette", "scanlines", "crt", "cycle", "flash"};

struct FrameBox {
  Vec3 c, h;
  double yaw, mat;
  std::string id;
};
struct FrameCapsule {
  Vec3 a, b;
  double r, mat;
  std::string id;
};
struct FrameView {
  camera::View view;
  double time = 0;
  Value sun;
  double water_y = 0, fog_near = 0, fog_far = 0;
};
struct FramePalette {
  std::optional<std::string> name;
  std::vector<Value> colours;
  std::vector<std::pair<std::string, std::array<double, 2>>> ramps;
  std::string key;
};
struct Frame {
  std::vector<FrameBox> boxes;
  std::vector<FrameCapsule> capsules;
  std::vector<ParticleView> particles;
  FrameView view;
  FramePalette palette;
  /** Each material without its name. */
  Value materials = Value(json::Array{});
  double screen = 0, dither = 0, outline = 0;
  std::vector<std::string> fx;
  std::vector<Value> passes;
  double width = 0, height = 0;
  ResolvedRules rules;
  double stat_boxes = 0, stat_capsules = 0, dropped_boxes = 0;
  std::vector<std::string> dropped_entities;
};

class World;

/** What world.draw talks to: the renderer's calls. */
class RendererLike {
 public:
  virtual ~RendererLike() = default;
  virtual double width() const = 0;
  virtual double height() const = 0;
  virtual void set_target(double w, double h) = 0;
  virtual void set_palette(const Frame& f) = 0;
  virtual void set_materials(const Frame& f) = 0;
  /** A renderer with no setFx says false. */
  virtual bool has_fx() const { return false; }
  virtual void set_fx(const std::vector<Value>&) {}
  virtual void set_style(const Frame& f) = 0;
  virtual void set_world(const Frame& f) = 0;
  virtual void render(const Frame& f) = 0;
};

using Brain = std::function<std::optional<PartialEntityIntent>(World&, WorldEntity&, double)>;
using DriveFn = std::function<PartialIntent(World&, double)>;
using SystemStep = std::function<void(World&, double)>;
struct SystemDef {
  std::optional<double> order;
  SystemStep step;
  std::optional<bool> enabled;
  std::function<Value(World&)> save;
  std::function<void(World&, const Value&)> load;
};
struct SystemInfo {
  std::string name;
  double order = 0;
  bool enabled = true;
};
struct WorldEvent {
  std::string type;
  double time = 0, step = 0;
  Value data = Value(json::Object{});
};
using Listener = std::function<void(const WorldEvent&, World&)>;
struct FxPass {
  std::function<std::optional<Frame>(Frame, World&, const Value&)> frame;
  std::function<void(RendererLike&, const Frame&, World&)> draw;
};
using PaletteFn = std::function<std::vector<std::pair<std::string, std::vector<Value>>>(World&, const ResolvedRules&)>;

class Gen;
struct Generator {
  std::optional<std::string> name;
  std::function<void(Gen&, World&)> build;
};

struct WorldOptions {
  std::string seed = "1";
  double width = 128, height = 128, step = 1.0 / 120;
  /** A WorldConfig object, or a string of locks. */
  Value config = Value(json::Object{});
  /** Each { name, ... }. */
  Value materials = Value(json::Array{});
  std::vector<std::pair<std::string, PaletteFn>> palettes;
  std::function<TargetRules(double, double)> rules;
  std::optional<InputOptions> input;
  std::shared_ptr<Input> input_device;
  /** createCamera options as JSON. */
  Value camera = Value(json::Object{});
  std::vector<std::pair<std::string, Recipe>> recipes;
  RenderBudget budget;
  std::shared_ptr<EntityGen> entity_gen;
};

/** A generator's hands. The ones that place objects are owed on `object` (see the manifest): add_object takes what they make. */
class Gen {
 public:
  explicit Gen(World& world) : world_(world) {}
  const Seed& seed() const;
  World& world() { return world_; }
  NamedStream stream(std::string_view label) const;
  MaybeValue choose(std::string_view key, std::span<const Value> options, const MaybeThing& thing = std::nullopt, std::optional<std::span<const double>> weights = std::nullopt);
  MaybeValue int_(std::string_view key, double a, double b, const MaybeThing& thing = std::nullopt);
  MaybeValue between(std::string_view key, double a, double b, const MaybeThing& thing = std::nullopt);
  MaybeValue chance(std::string_view key, double p, const MaybeThing& thing = std::nullopt);
  WorldEntity& spawn(const SpawnOptions& o);
  void warn(const std::string& message);

 private:
  NamedStream pick_for(std::string_view key, const MaybeThing& thing) const;
  World& world_;
};

class World {
 public:
  explicit World(WorldOptions o = {});
  World(const World&) = delete;
  World& operator=(const World&) = delete;

  const std::string seed;
  const Seed hex_seed;
  const double dt;
  double time = 0, steps = 0, width, height;
  Settings settings;
  std::vector<std::unique_ptr<WorldEntity>> entities;
  std::vector<WorldObject> objects;
  std::vector<Rail> rails;
  std::vector<Solid> boxes;
  std::vector<std::string> box_ids;
  std::shared_ptr<Input> input;
  /** Free state a system keeps: plain JSON, in the snapshot. */
  Value state = Value(json::Object{});
  WorldIntent intent;
  std::optional<std::string> player, focus;
  std::optional<Generator> generator;
  std::vector<std::string> warnings;
  std::vector<Rail> extra_rails;
  camera::Camera& camera() { return *cam_; }
  ParticlePool& particles() { return *parts_; }
  std::string boxes_version() const { return boxes_key_; }

  WorldEntity* entity(std::string_view id);
  const WorldObject* object(std::string_view id) const;

  // settings
  MaybeValue get(std::string_view key, const MaybeThing& thing = std::nullopt, const MaybeValue& fallback = std::nullopt) const { return settings.get(key, thing, fallback); }
  WriteResult set(std::string_view scope, std::string_view key, const Value& value, const SetOptions& opts = {}) { return settings.set(scope, key, value, opts); }
  WriteResult lock(std::string_view scope, std::string_view key, const MaybeValue& value = std::nullopt, const SetOptions& opts = {}) { return settings.lock(scope, key, value, opts); }
  WriteResult unlock(std::string_view scope, std::string_view key) { return settings.unlock(scope, key); }
  WriteResult unset(std::string_view scope, std::string_view key, const SetOptions& opts = {}) { return settings.unset(scope, key, opts); }
  Explanation explain(std::string_view path, const MaybeThing& thing = std::nullopt);
  std::vector<WriteResult> apply_locks(std::string_view text);
  const ResolvedRules& rules();
  void set_target(double w, std::optional<double> h = std::nullopt);

  // streams and events
  NamedStream& rng(const std::string& name);
  std::uint64_t on(const std::string& type, Listener fn);
  void off(const std::string& type, std::uint64_t id);
  WorldEvent emit(const std::string& type, Value data = Value(json::Object{}));

  // systems
  void system(const std::string& name, SystemDef def);
  std::optional<SystemInfo> system(const std::string& name) const;
  bool remove_system(const std::string& name);
  bool enabled(const std::string& name) const;
  WriteResult enable(const std::string& name, bool on = true, std::string_view scope = "runtime");
  std::vector<SystemInfo> systems() const;
  void brain(const std::string& name, Brain fn);
  void fx(const std::string& name, FxPass pass);
  void drive(DriveFn fn);
  /** Starts a log of the input system's intents. */
  void record();
  /** Ends the log and gives it (nothing if none was running). */
  std::optional<std::vector<WorldIntent>> stop_recording();
  void replay(std::vector<WorldIntent> list);

  // objects: placeObject's and settle's results come in here
  WorldObject& add_object(WorldObject inst);
  WorldObject& replace_object(WorldObject inst);
  void remove(const std::string& id);
  void add_rail(const Rail& line);
  void sync_solids();
  double mat(const Value& name);

  // entities
  WorldEntity& spawn(const SpawnOptions& o);
  void teleport(const std::string& id, const Vec3& pos, std::optional<double> yaw = std::nullopt);
  camera::Subject subject_for(const WorldEntity& ent, bool with_bounds = false);

  // stepping
  void step_once();
  /** One system's step, alone: step_once is these, in order, then the clock. */
  void step_system(const std::string& name);
  /** step(dt): real time, capped at 0.1 s; as many steps as fit. */
  int step(double dt);
  void simulate(double seconds);
  void generate(Generator g);

  // the frame
  void touch_palette() { palette_version_ += 1; }
  Frame frame();
  std::vector<Value> fx_list();
  Frame draw(RendererLike& renderer);

  // snapshots
  std::string layout() const;
  Value snapshot();
  void restore(const Value& snapshot);
  std::vector<std::uint8_t> snapshot_bytes();
  void restore_bytes(std::span<const std::uint8_t> bytes);

 private:
  friend class Gen;
  struct System {
    std::string name;
    double order = 0;
    SystemStep step;
    bool enabled = true;
    std::function<Value(World&)> save;
    std::function<void(World&, const Value&)> load;
    double at = 0;
  };

  void warn(const std::string& message);
  void add_default_systems();
  void new_camera();
  void reset_runtime();
  std::vector<System*> ordered();
  std::vector<const System*> ordered() const;
  std::string body_key_of(const WorldEntity& ent) const;
  void make_body(WorldEntity& ent, Vec3 pos, double yaw, const Value* keep);
  std::shared_ptr<CharacterWorld> solids_for(double water_y, bool collide);
  double num(std::string_view key, const MaybeThing& thing = std::nullopt) const;
  Value mat_name_for(const Thing& thing, const Value& name, const MaybeValue& primary) const;
  Value role_table(const WorldEntity& ent);
  std::string camera_mode() const;
  std::optional<camera::Subject> camera_subject();
  void aim_frame(const camera::Subject& s, const camera::CameraWorld& cw, double dt);
  Value& cycle_state();
  const FramePalette& palette_for(const ResolvedRules& r);
  void bake_objects();
  Value body_fields(const WorldEntity& ent) const;

  Value camera_options_;
  std::vector<std::pair<std::string, Recipe>> recipes_;
  double max_boxes_, max_caps_, max_ramps_, max_mats_;
  Value materials_;
  std::unordered_map<std::string, double> mat_index_;
  std::vector<std::pair<std::string, PaletteFn>> palettes_;
  std::function<TargetRules(double, double)> rule_fn_;
  std::shared_ptr<EntityGen> entity_gen_;
  std::vector<System> systems_;
  std::map<std::string, std::vector<std::pair<std::uint64_t, Listener>>> handlers_;
  std::uint64_t next_listener_ = 0;
  std::vector<std::pair<std::string, Brain>> brains_;
  std::vector<std::pair<std::string, FxPass>> fx_passes_;
  std::map<std::string, NamedStream> rngs_;
  std::vector<std::string> warned_;
  std::map<std::pair<std::uint64_t, bool>, std::shared_ptr<CharacterWorld>> solids_;
  double objects_version_ = 0, palette_version_ = 0, registration_ = 0, acc_ = 0;
  std::string boxes_key_;
  std::unique_ptr<camera::Camera> cam_;
  double base_chase_ = 0, base_orbit_ = 0;
  std::unique_ptr<ParticlePool> parts_;
  DriveFn driver_;
  std::optional<std::vector<WorldIntent>> log_;
  std::string rules_key_;
  std::optional<ResolvedRules> rules_cache_;
  std::string bake_key_;
  std::vector<FrameBox> baked_boxes_;
  std::vector<FrameCapsule> baked_capsules_;
  std::string pal_key_;
  std::optional<FramePalette> pal_cache_;
  std::unordered_map<const RendererLike*, std::array<std::string, 3>> drawn_;
};

/** tuningFor(spec): what an entity's physics gets unless it brings its own (as JSON, camelCase). */
Value tuning_for(const EntityBuilt& built);
/** Partial tuning JSON over the defaults. */
Tuning tuning_of(const Value& partial);
Value intent_json(const WorldIntent& i);
Value intent_json(const EntityIntent& i);
schema::Type settings_schema();
schema::Type world_snapshot_schema();

}  // namespace keel::world
