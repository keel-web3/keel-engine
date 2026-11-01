// See keel/parts.hpp. Walks the program in specimen_parts order, tiers beside it, so the level map needs no search.
#include "keel/parts.hpp"

#include <algorithm>
#include <map>

#include "keel/mesh.hpp"
#include "keel/patterns.hpp"
#include "keel/specimen.hpp"

namespace keel {
namespace {

std::string finish_of(const Program& p, int material) {
  if (!p.materials || material < 0 || material >= static_cast<int>(p.materials->size())) return {};
  return std::string(name_of((*p.materials)[static_cast<std::size_t>(material)].finish));
}

struct Namer {
  std::map<std::string, int> seen;
  std::string next(const std::string& joint, const std::string& finish, const std::string& kind) {
    const std::string stem = joint + "." + (finish.empty() ? "" : finish + ".") + kind;
    return stem + "[" + std::to_string(seen[stem]++) + "]";
  }
};

}  // namespace

std::vector<PartEntry> specimen_manifest(const Program& program, int max_detail) {
  std::vector<PartEntry> out;
  Namer names;
  int level_id = 0, full_id = 0;
  const auto add_part = [&](const Part& part, int tier) {
    const std::string joint = part.joint.value_or("root"), kind(name_of(part.kind));
    const std::string path = names.next(joint, finish_of(program, part.material.value_or(0)), kind);
    if (tier <= max_detail) {
      PartEntry e{path, kind, "structure", joint, level_id++, full_id, tier};
      LookMeshOptions options;
      options.around = 10;
      options.rings = 3;
      const LookMesh m = look_mesh(world_of(std::span<const Part>(&part, 1), V3{1, 1, 1}), options);
      e.vertices = static_cast<long long>(m.vertices());
      e.indices = static_cast<long long>(m.indices.size());
      out.push_back(std::move(e));
    }
    full_id += 1;
  };
  for (const Part& p : program.parts) add_part(p, p.detail.value_or(0));
  if (program.patterns)
    for (const Pattern& p : *program.patterns) {
      const int tier = std::max(p.detail.value_or(0), p.part.detail.value_or(0));
      for (const Part& copy : expand_pattern(p)) add_part(copy, tier);
    }
  if (program.dynamics) {
    int level = 0;
    for (std::size_t n = 0; n < program.dynamics->size(); ++n) {
      const Dynamic& d = (*program.dynamics)[n];
      const int tier = d.detail.value_or(0);
      const std::string kind(name_of(d.kind));
      const std::string path = names.next(d.joint, finish_of(program, d.material), kind);
      if (tier <= max_detail) out.push_back({path, kind, "matter", d.joint, 1000 + level++, 1000 + static_cast<int>(n), tier});
    }
  }
  if (program.emitters) {
    int level = 0;
    for (std::size_t n = 0; n < program.emitters->size(); ++n) {
      const Emitter& e = (*program.emitters)[n];
      const int tier = e.detail.value_or(0);
      const std::string kind(name_of(e.kind));
      const std::string path = names.next(e.joint, "", kind);
      if (tier <= max_detail) out.push_back({path, kind, "effect", e.joint, 2000 + level++, 2000 + static_cast<int>(n), tier});
    }
  }
  return out;
}

}  // namespace keel
