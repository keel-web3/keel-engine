// A play build's tunables: each top-level number const whose value the compiler doesn't need fixed is read at run time, so
// `v NAME VALUE` on the editor link reaches a playing game without a rebuild. MOLTEN.md, "Tuning a playing game".
// One the compiler proved things from is tunable too, inside the values every one of those proofs was checked again for.
// A shipping build never asks for any of this, so its bytes are what they were.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "project.hpp"

namespace molten {

struct LoweredCpp;

// A whole-number const the compiler proved things from, and the values every one of those proofs holds for.
struct Proven {
  Bounds range;
  std::string below, above;  // What breaks past each end, as `file:line: what it checks`. Empty at the type's own end.
};

// Which consts a play build reads at run time.
struct TunePlan {
  std::set<const Decl*> tunable;  // Read from the tunables table, so `v` changes them.
  std::set<const Decl*> retuned;  // Worked out again at a fresh start: the tunables, and every const that reads one.
  std::map<const Decl*, std::string> fixed;  // A number const that isn't tunable, and why. Only `v`'s refusal says it.
  std::map<const Decl*, Proven> proven;      // A tunable the compiler worked a proof out from: `v` keeps inside its range.
};

// With `paths`, the files `project` was loaded from with no errors in `checked`, each whole-number const a proof was worked
// out from is checked again as a range of values, and is tunable inside the widest one every proof holds for. `project` is
// then the one checked with those ranges, so what's lowered from it holds for any value in them. Without, those stay fixed.
TunePlan plan_tunables(Project& project, const std::vector<std::string>& paths = {}, const Diagnostics* checked = nullptr);

// One tunable or fixed const as a build lists it, in source order.
struct TuneItem {
  const Decl* decl = nullptr;
  const Module* module = nullptr;
  std::string key;  // module.NAME, as `v` and the tape name it
  std::string why;  // Empty for a tunable; for a fixed const, why it's fixed.
  const Proven* proven = nullptr;  // A tunable whose range is narrower than its type's, or null.
};

// The tunables and fixed number consts among `lowered`, the consts this build has, module by module in `order`.
std::vector<TuneItem> tune_items(const Project& project, const TunePlan& plan, const std::vector<Module*>& order, const std::set<const Decl*>& lowered);

// tunables.json, molten-tunables@1: one line per tunable, with its range, declared or proven. Paths are from the entry's folder.
std::string tunables_json(const Project& project, const std::vector<TuneItem>& items, const std::string& entry, const std::string& source);

// molten_tune.hpp, the table `v` checks against, which each module's header reads; and molten_tune_link.hpp, the C calls the
// desktop host makes. `modules` are the namespaces whose tune_apply_() a fresh start calls, each after the modules it reads.
void tune_headers_cpp(const Project& project, const std::vector<TuneItem>& items, const std::vector<std::string>& modules, const std::string& source, std::string& tune, std::string& link);

// The same table and checks for game.js, before its `retune$`.
std::string tune_table_ts(const Project& project, const std::vector<TuneItem>& items, const std::string& source);

}  // namespace molten
