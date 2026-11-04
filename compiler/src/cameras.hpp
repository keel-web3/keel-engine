// M16: cameras. A camera is a top-level line, `camera NAME KIND [on TARGET] [when COND] [blend N [EASE] | cut] [read]
// { FIELD: NUMBER }`, and `cameras KIND, KIND` (or molten.json's "cameras") lists the kinds a game can use. This file checks
// them, and writes the rig each runtime runs after every tick: C++ (molten_camera.hpp, after molten_game.hpp, in a run or play
// build) and TS (appended to game.ts). The rig reads its targets and its `when`s through the tables walker, and lives in the
// World beside the tables, never in them, so a game's digest is the same with or without cameras unless a camera says `read`.
// A game with no camera line gets none of this, byte for byte.
#pragma once
#include <set>
#include <string>
#include <vector>

#include "diag.hpp"
#include "project.hpp"

namespace molten {

// One camera kind: its name, whether it looks at the x-y plane from +z (a 2D kind) or has +y up (3D), and its params with
// their defaults, in the order `cams` and cameras.json list them.
struct CamKind {
  const char* name;
  const char* also;  // Another spelling: fps, tps. Empty when none.
  bool flat;
  std::vector<std::pair<const char*, double>> params;
  bool path;  // Takes `path: "x y z; x y z"`.
};
const std::vector<CamKind>& camera_kinds();
const CamKind* camera_kind(const std::string& name);

// What a camera's `when` reads: a state's field, row 0.
struct CamValue {
  std::string table, module, column;
};

struct CamPlan {
  const Decl* decl = nullptr;
  std::string name, kind, written, file;
  int line = 0, kind_id = 0;
  bool flat = false;
  // The target: a kind's row by key, a kind's first row, or a state. Empty table for none.
  std::string table, module, key_column, target_text, x = "x", y = "y", z, yaw, at;
  bool keyed = false;
  double key = 0;
  std::vector<std::pair<std::string, double>> params;  // Every param of its kind, the source's value or the default.
  std::set<std::string> written_params;
  std::vector<double> path;  // x y z, flat.
  std::string path_text;
  std::string when_text, when_cpp, when_ts;  // Empty when it always holds.
  int blend = 0;
  std::string ease = "smooth";
  bool cut = false, read = false;
};

struct CameraPlan {
  std::vector<CamPlan> cams;
  std::vector<CamValue> values;
  std::vector<std::string> allowed;  // The kinds the game lists.
  bool listed = false;
  bool any() const { return !cams.empty(); }
  bool reads() const;
};

// Every camera the project declares, checked. Problems go to `d` when it isn't null.
CameraPlan camera_plan(const Project& project, Diagnostics* d);
// For the checker: MOL0901 and MOL0902.
void check_cameras(Project& project, Diagnostics& d);

// The C++ rig, the walker glue and the play build's link. Each is empty for a game with no camera.
std::string camera_cpp(const CameraPlan& plan);
std::string camera_link_cpp(const CameraPlan& plan);
// What the run layer's files change to hold the rig: World gains `cams`, and one_frame and new_game run it.
void camera_into_cpp(const CameraPlan& plan, std::string& world, std::string& game_hpp, std::string& run_main);
// TS: appended to game.ts, and its world(), step(), settle() and tables changed to hold and run it.
void camera_into_ts(const CameraPlan& plan, std::string& code);
// molten-cameras@1, for a play build: each camera, its kind, target, when, transition and params.
std::string cameras_json(const CameraPlan& plan, const std::string& entry);
// One camera as JSON, what `cams` and `molten assets` list: id, kind, target, when, transition, params, path, file, line.
std::string camera_json(const CamPlan& c);
// What a device class draws of each camera: the kind itself, or the nearest it can, and why. `cls` is a class id
// (tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders, modern-gpu).
std::string camera_support_json(const CameraPlan& plan, const std::string& cls);
// The kind a class draws for this kind, and why when it's another.
std::string camera_as(const std::string& kind, const std::string& cls, std::string* why);

}  // namespace molten
