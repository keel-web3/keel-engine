// molten.json: where a project's modules live, and which lint rules it raises or turns off. Optional: a folder
// without one works as before. Found by walking up from a path, stopping at the repository's top.
#pragma once
#include <set>
#include <string>
#include <vector>

namespace molten {

// A target a project ships on, as molten.json names it: a machine, a class or a lane (open, homebrew, licensed,
// store), and what it does differently there.
struct ProjectTarget {
  std::string name;    // As written.
  std::string entry;   // Its own entry, resolved like `entry`, or empty for the project's.
  std::string replay;  // The replay that proves it, resolved, or empty.
  int deterministic = -1;  // "deterministic" on this entry: 1 or 0, or -1 when it doesn't say. See determinism.hpp.
  int weight = -1;         // "weight" on this entry, 0 (core) to 4 (extra), or -1 when it doesn't say. See weights.hpp.
};

struct ProjectFile {
  bool found = false;
  int version = 1;     // molten-project@1 or @2.
  std::string path;    // The molten.json itself.
  std::string dir;     // Its folder.
  // @2: the game as a project, the way an editor opens it. Paths are resolved like root.
  std::string name, title;
  std::string entry;    // The file a build starts at.
  std::string host;     // Where ENTRY.host.hpp, ENTRY.app.cpp and the rest are found. Defaults to the entry's folder.
  std::string replays;  // Where its replays are. Defaults to the entry's folder.
  std::string replay;   // The one a plain run plays.
  std::string assets;   // Its art, sound and data, or empty.
  std::string saves;    // The id its saved games keep under, or empty.
  std::vector<ProjectTarget> targets;
  // @2: "deterministic", true unless it says false. False lets a rule or an on read `now` and `entropy()`; the maths,
  // the tick and generation stay as they are. See determinism.hpp.
  bool deterministic = true;
  bool says_deterministic = false;  // The file names it.
  // @2: "weight", the level of a piece that says none and has no parent or group that does. core (0) unless it says.
  int weight = 0;
  bool says_weight = false;
  // @2: "record", false unless it says true. A play build keeps a tape of each Play in the editor only when it's true, or
  // when the editor's link says `record on`: the tape, its held states and its kept moments. Saved states work either way.
  bool record = false;
  // @2: "cameras", the camera kinds this game can use (M16): ["follow", "orbit"]. A `cameras` line in the source adds to it.
  std::vector<std::string> cameras;
  bool has_cameras = false;
  std::string root;    // The module root, as a path: the file's folder joined with "root".
  std::string prefix;  // The module prefix the root stands for, or empty.
  std::vector<std::string> paths;  // More folders a `use` looks in, after the project's own: "paths", resolved.
  bool has_paths = false;          // The file names "paths", even an empty list.
  std::set<std::string> deny, allow;  // Codes, or "all".
  std::string error;   // Set when the file is there but wrong.
};

// The project file above `path` (a file or a folder), or one with found == false.
ProjectFile find_project_file(const std::string& path);

// The text molten.json at `path` reads as, in place of what's on disk: what `project set` would write, checked before
// it's written. Null for the file as it is.
void set_project_text(const std::string& path, const std::string* text);

// Where module `name` lives under a project's root, or empty when the prefix doesn't cover it.
std::string module_path(const ProjectFile& project, const std::string& name);

// The engine checkout this molten was built in, else ~/.keel/engine, else empty: what ${KEEL_ENGINE} means unset.
// KEEL_ENGINE when it's an engine, then the checkout this molten was built in, then ~/.keel/engine: the one place every
// tool finds what the engine supplies (target profiles, the shared examples, native code), so an installed molten works.
std::string engine_folder();
// What to tell someone when there's no engine: where molten looked, and how to point it at one.
extern const char* const kEngineHelp;
// The private companion (licensed packs, its games): KEEL_PRIVATE_DIR, else ~/.keel/private, else empty.
std::string private_folder();

// `${NAME}` replaced by the environment's NAME, and `${NAME:-text}` by text when NAME isn't set. Sets `error` and
// returns empty when a NAME with no fallback isn't set.
std::string expand_vars(const std::string& text, std::string& error);

// Whether `file` sits under one of the project's module paths and not under its own root: a module the project
// uses but doesn't own, so lint and fmt leave it alone.
bool from_module_path(const ProjectFile& project, const std::string& file);

// A file that goes with an entry by its name, such as ENTRY.host.hpp or ENTRY.app.cpp: in its project's host folder
// when molten.json names one and the file is there, else beside the entry.
std::string sidecar_path(const std::string& entry, const std::string& suffix);

// Where an entry's replays are: its project's replays folder, else the entry's own folder.
std::string replays_folder(const std::string& entry);

// Every .mol under `dir`, sorted, skipping hidden folders, build/ and node_modules/.
std::vector<std::string> mol_files_under(const std::string& dir);

}  // namespace molten
