// Lowers one build to the TS engine: one readable file for the whole build, and the small runtime it calls.
// Same meanings as lower_cpp.cpp, line for line where it can be. A value is never changed in place here: a write to
// part of a struct makes a new struct, so C++'s copies need no copying.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lower_cpp.hpp"
#include "tools.hpp"

namespace molten {

extern const char* const kTsRuntime;   // molten.js
std::string ts_runtime_for(const std::string& code);  // molten.js as a game with this code needs it
extern const char* const kTsRuntimeTypes;  // molten.d.ts
extern const char* const kTsRunMain;   // run.mjs, which plays a replay file as the C++ main does
extern const char* const kTsPage;     // index.html
extern const char* const kTsHost;     // host.js, the plain view
extern const char* const kTsShapeView;   // shape_view.js, the level's shapes meshed and drawn, for a build that has them
extern const char* const kTsShapesHost;  // host.js, the plain view with the level's shapes over it

struct LoweredTs {
  std::string code;
  std::set<const Decl*> consts;  // The consts it lowered.
  std::vector<std::pair<Module*, NotLowered>> skipped;
  std::vector<std::pair<Module*, LowerProblem>> problems;
};

// `typed` writes game.ts, with its types. Without them the same lines are plain JS for a browser.
LoweredTs lower_ts(const Project& project, const std::vector<Module*>& order, const Reached& reached, const std::string& entry_name, bool typed);

// `--engine ts` on snapshot, step, replay and test: play the TS output and answer in the same shape.
extern bool run_on_ts;
// Writes what a run needs into `dir`, and a `run` beside it that takes the C++ program's arguments.
bool write_ts_run(const LoweredTs& lowered, const std::string& dir, const std::string& host_js, std::string& error);

int run_build_ts(const Args& a);
int run_build_browser(const Args& a);

}  // namespace molten
