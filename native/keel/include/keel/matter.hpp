// Matter: a specimen's dynamic actions -- liquids that fall, pour, jet, crawl (viscous, molten) or wave, and combustion and vapour
// plumes -- lowered to one frame's meshes, volumes and bound points. KEEL's packages/bake/src/specimen-matter.ts matterFrame, and
// the volume instance layout of bake/src/volumes.ts.
//
// Geometry goes through keel::look_mesh (exact), and the shapes are driven by Math.sin / cos / atan2 / exp in the TypeScript
// (presentation math), which this port calls as keel::jsmath -- V8's own, to the bit (Math.hypot is keel::dhypot: V8's
// algorithm exactly). So matter agrees with the TypeScript to the bit, as the sprites drawn from it must; test/specimen/
// test_specimen.cpp still allows a tolerance for its loose objects, and finds none needed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "keel/mesh.hpp"
#include "keel/program.hpp"

namespace keel {

/** What a volume is made of (VOLUME_KIND). */
enum class VolumeKind : std::uint8_t { smoke = 0, fire = 1, dust = 2, energy = 3, glow = 4 };

/** Floats per volume: x, y, z, radius, kind, seed, age (0..1), ramp base, ramp length, light. */
inline constexpr std::size_t kVolumeFloats = 10;

/** Volume instances: float32, kVolumeFloats a volume, at most `capacity` (VolumeInstances). */
struct VolumeInstances {
  explicit VolumeInstances(std::size_t capacity = 0) : capacity(capacity) { data.reserve(capacity * kVolumeFloats); }
  std::size_t capacity;
  std::size_t count = 0;
  std::vector<float> data;  // count * kVolumeFloats
  /** Add one (each value rounded to float32); false when full. */
  bool push(double x, double y, double z, double radius, double kind, double seed, double age, double ramp_base, double ramp_len, double light = 1);
};

/** One frame of one dynamic node, in the program's unscaled frame around the node's joint. */
struct MatterFrame {
  std::vector<LookMesh> meshes;
  VolumeInstances volumes{64};
  std::vector<std::array<double, 3>> points;  // extra points the object's bounds must hold (plumes, a jet's top)
};

/** matterFrame(node, seed, time, period): `time` in seconds (frame / 16 * period for the baked frames). */
MatterFrame matter_frame(const Dynamic& node, std::string_view seed, double time, double period);

}  // namespace keel
