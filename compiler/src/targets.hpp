// Targets: profiles, classes, packs, builders and testers. Each target is one small set of files on shared classes.
// A profile is recipes/targets/<id>.json. A pack is a folder a licensed console's code lives in, found through
// KEEL_TARGET_PACKS (a colon list) and $KEEL_PRIVATE_DIR/packs. Nothing here names a console's SDK.
#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "json_read.hpp"
#include "tools.hpp"

namespace molten {

// What one row of TARGETS.md's class table asks of the engine. The rules live here and nowhere else.
struct TargetClass {
  std::string id;
  std::string label;
  std::string cut;       // The source cut every target of the class shares, or empty for its own.
  std::string numbers;   // What a game's numbers lower to.
  std::string art;       // How art reaches the machine.
  std::string generate;  // When things generate.
  bool shares_c = false; // Its cut lowers to C that a builder compiles.
};
const std::vector<TargetClass>& target_classes();
const TargetClass* find_class(const std::string& id);

struct Toolchain {
  std::string name, host, version, env, probe;
};

// One download a tool is made from, pinned by sha256. See `tools` in recipes/targets/README.md.
struct ToolFile {
  std::string url, sha256, unpack, into, as;
  long long bytes = -1;  // -1 when upstream doesn't say before the download.
  int strip = 0;
  std::vector<std::string> pick;
};

// A target's toolchain, tester or player, pinned in its profile and installed on first use into the tools folder. A player
// is an emulator a person plays the built ROM in: nothing builds or tests with it.
struct ToolPin {
  std::string id, role, name, version, host, check, env, build, gap, from;
  std::string live;  // A tester's live mode: the program that plays for the editor's viewport. See run_play.
  std::map<std::string, std::string> checks;  // `check` by platform, when it differs: a .app's binary on a Mac, an .exe on Windows.
  std::vector<std::string> needs;  // Commands its build runs, such as make.
  std::map<std::string, std::vector<ToolFile>> assets;  // By platform: darwin-arm64, linux-x64, or unix for any.
};

struct TargetProfile {
  std::string id, label, cls, lane, builder, tester, pack, borrow;
  std::string generate;  // When its paths generate unless a `fix PATH generate:` says: build, first_run or live.
  Toolchain toolchain;
  std::map<std::string, long long> budgets;
  std::map<std::string, std::string> machine;
  std::vector<std::string> proven;
  int table_bits = 8;  // The least a table column takes: `tableBits`. More only costs bytes, and a test can hold a value wider this way.
  int word_bits = 32;  // What a range is held in by default: `wordBits`, or what its class has.
  std::vector<std::string> tester_files;  // What only the owner can supply, under the tester folder: a BIOS, never ours to hold.
  std::vector<ToolPin> tools;             // What installs on first use: see target_tools.hpp.
  std::string source;  // The file it came from.
  JsonValue facts;     // Its hardware, for scopes: `facts` in the profile. See target_groups.hpp.
  JsonValue art;       // How art is made for it, as artists for the machine made it: `art` in the profile. See machine_art.hpp.
};

// A pack adds targets, a builder, a tester, a keel_gpu backend and a platform layer. See compiler/test/standin_pack.
struct Pack {
  std::string id, dir;
  std::string builder_cmd, tester_cmd;  // Paths inside the pack, or empty.
  std::string gpu, platform;            // CMake folders inside the pack, or empty.
  std::vector<std::string> targets;
};

struct TargetList {
  std::vector<TargetProfile> targets;
  std::vector<Pack> packs;
  std::string folder;      // recipes/targets, or empty if it wasn't found.
  std::string problem;     // A file that wouldn't read.
  const TargetProfile* find(const std::string& id) const;
  const Pack* pack_of(const TargetProfile& t) const;
};
const TargetList& target_list();

// A licensed target with no pack here. It stays listed, and nothing builds.
bool target_locked(const TargetProfile& t, const TargetList& list);

// ~/.keel/testers, or KEEL_TESTERS_DIR: the owner's own files. Only yes or no, or a missing file's name from its profile,
// ever leaves it.
std::filesystem::path testers_folder();
bool tester_ready(const TargetProfile& t);
std::vector<std::string> missing_tester_files(const TargetProfile& t);

// One machine's costs after a build, however it was built.
struct Compiled {
  long long rom = 0, ram = 0;
  std::map<std::string, long long> symbol_bytes;
  std::string artifact;
};

// Turns a folder of Molten's output into a ROM, an app or a page. One per toolchain, reused across its targets.
struct Builder {
  std::string name;
  // Is its toolchain here? Says why not.
  bool (*ready)(const TargetProfile&, const Pack*, std::string& why);
  // Reports its own errors, and returns -1 when it could carry on.
  int (*compile)(const std::string& dir, const std::string& entry, const TargetProfile&, const Pack*, Compiled&, const Args&);
};
const Builder* builder_for(const TargetProfile& t, const Pack* pack);
const Builder* early_builder(const TargetProfile& t);
// A build with no cut: the builder takes the entry whole, and this reports what it made.
int build_app(const TargetProfile& t, const Pack* pack, const std::string& entry, const Args& a);

// Runs a shell line and hands back what it printed.
std::string run_shell(const std::string& command, int& status);

int run_targets(const Args& a);
int run_art_check(const Args& a);  // tools_art.cpp
// `molten art ENTRY --target ID`: the art a target's build would ship, as pictures the editor can show. tools_art.cpp
int run_art(const Args& a);
struct JsonValue;
struct Project;
// Every `target` section the entry's game and modules write, as `molten targets ENTRY --json` lists them.
void sections_written(const Project& project, const std::string& entry, JsonValue& list);
using Rgba = std::array<int, 4>;
JsonValue art_picture(const std::string& name, int width, int height, const std::vector<Rgba>& pixels);  // tools_art.cpp
// Each class bakes its art as its build does, with no builder, into `out`: before (no rules) and after (the profile's).
int art_of_tiles(const TargetProfile& t, const std::string& entry, const Args& a, JsonValue& out);      // class_tiles.cpp
int art_of_early3d(const TargetProfile& t, const std::string& entry, const Args& a, JsonValue& out);    // class_early3d.cpp
// Loads and checks a game as one machine's build sees it: its class's section, then the machine's own on top. A
// `section` takes that one section alone instead (`fit --cut`). Says MOL0516, naming what to write, when none reaches it.
bool load_target_cut(const std::string& entry, const TargetProfile& t, const std::string& section, Project& project, const Args& a, int& code);
// A machine of a class with a shared cut builds only what a section gives it: with none, nothing reaches it (MOL0516).
bool needs_section(const TargetProfile& t);
// A cut build's replay: one of its machine, its class's section or another machine of its class, holding only input.pad.
// -1 when it's fine or there's none, else the code the build returns.
int check_build_replay(const TargetProfile& t, const Args& a, const std::string& holder);
// What MOL0516 says when no section reaches the machine, for fit, build and check alike.
std::string no_section_message(const TargetProfile& t, const std::string& section);
// `"sections": ["early3d", "ps1"]` and the old-name note, for a report the editor reads.
void report_sections(const Project& project, JsonValue& out);
// Which target stops a build or a fit, and why. Returns -1 when it may go on.
int target_gate(const TargetProfile& t, const TargetList& list, const Args& a);

}  // namespace molten
