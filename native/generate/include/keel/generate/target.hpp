// A target profile, recipes/targets/<id>.json (keel-target@1). `packages/keel/src/target.ts` is the twin the build tools read.
// Targets inherit from nothing: a fix for android.small touches no other phone unless it names it.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "keel/generate/plan.hpp"

namespace keel::generate {

struct TargetProfile {
  std::string id;
  /** "onchain" or "offchain". */
  std::string route;
  Mode generate = Mode::live;
  /** The envelope forms this target can run, in load order. */
  std::vector<std::string> forms;
  /** Bytes the pool may hold. 0 means no fixed limit. */
  long long pool_bytes = 0;
  Plan prepare;
  std::vector<FixLine> fix;
};

TargetProfile parse_target(std::string_view json_text);

}  // namespace keel::generate
