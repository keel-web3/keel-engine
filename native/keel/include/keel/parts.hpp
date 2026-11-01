// A specimen's parts by name: a table beside the geometry, so no vectored bit moves. Numeric ids stay underneath, in
// PartMesh.parts and ParticleView.part:
//
//   id    0..    a part, in specimen_parts order at that level
//         1000+n a dynamic
//         2000+n an emitter
//
// A path is <joint>.<finish>.<kind>[n], or <joint>.<kind>[n] without a material: names the program already has, and nothing made
// up. n counts that name through the WHOLE program, so a path means the same part at every level, and full_id maps a level's id
// back to the whole program. Pattern copies are parts like any other.
#pragma once

#include <string>
#include <vector>

#include "keel/program.hpp"

namespace keel {

struct PartEntry {
  std::string path;   // arm.metal.capsule[0]
  std::string kind;   // box, wedge, capsule; liquid, combustion, vapor; ember, smoke, ...
  std::string tag;    // structure, matter or effect
  std::string on;     // its joint
  int id = 0;         // at this level
  int full_id = 0;    // at the whole program
  int detail = 0;     // its tier, 0..2
  long long vertices = -1, indices = -1;  // what its rest mesh costs. -1: built per frame, so not known ahead
};

/** The manifest at a level: every entry drawn there. Costs come from each part's own rest mesh. */
std::vector<PartEntry> specimen_manifest(const Program& program, int max_detail = kMaxDetail);

}  // namespace keel
