// Tools on demand: a target's pinned toolchain and tester install on first use into one per-user folder, shared across
// projects. ~/.keel/tools, or KEEL_TOOLS_DIR. Each download is checked by sha256 before it's unpacked, everything is
// unpacked and built in a folder of its own, and only a whole install is moved into place, so a half-finished one never
// counts. Owner files (a BIOS, firmware) are never downloaded: a target that needs one stops and names it.
#pragma once
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "json_read.hpp"
#include "targets.hpp"

namespace molten {

std::filesystem::path tools_folder();
// darwin-arm64, darwin-x64, linux-x64 or linux-arm64: the machine this molten runs on.
std::string tools_platform();

// Where one pinned tool stands on this machine.
//   installed   whole, and its pins match the profile
//   missing     not here, and it can install here
//   stale       here, but not what the profile pins now: update replaces it
//   own         its env (GBDK_HOME) is set, so that one is used and nothing installs
//   elsewhere   pinned only for another machine, such as the PC's WSL
//   unpinned    no sha256 pinned yet: a gap, so it never installs
//   locked      a licensed target with no pack here
struct ToolState {
  std::string state, why, dir;
  long long bytes = 0;      // What the download comes to.
  bool size_known = true;   // False when upstream doesn't say before it's fetched.
  std::vector<ToolFile> files;
};
ToolState pin_state(const ToolPin& pin, const TargetProfile& t, const TargetList& list);

// The installed folder of a target's tool with this role, or empty.
std::string installed_tool_dir(const TargetProfile& t, const std::string& role);

// Progress goes out as lines people read, or with --json as keel-tools@1: one JSON object a line.
struct ToolsOut {
  bool json = false;
  FILE* to = stdout;
  void event(const JsonValue& v) const;
  void say(const std::string& line) const;
};

// Exit codes, also what ensure_tools returns: the gate goes on at 2 and stops at the rest.
enum ToolsCode { kToolsOk = 0, kToolsFailed = 1, kToolsElsewhere = 2, kToolsNeedsFile = 3, kToolsLocked = 4 };

// Installs what's missing for one target. role is "toolchain", "tester", "player", or empty for the toolchain and tester:
// a player is never needed to build or to pass the gate, so it installs only when asked for. A target whose tester needs an
// owner file stops before its tester when that file isn't there.
int ensure_tools(const TargetProfile& t, const TargetList& list, const std::string& role, const ToolsOut& out);

// For `molten targets --json`: each tool's state, whether the target is installed, what a download comes to, and whether
// it plays in the editor's viewport here (`viewport`, and `viewportWhy` when it doesn't).
void tools_json(const TargetProfile& t, const TargetList& list, JsonValue& v);

int run_tools(const Args& a);
// `molten play TARGET ROM`: the target's player, installed first if it isn't, becomes this process with the ROM.
// With --frames FILE, its tester's live mode does instead, drawing into FILE for the editor's viewport.
int run_play(const Args& a);

}  // namespace molten
