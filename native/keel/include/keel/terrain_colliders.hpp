// Colliders: packages/terrain/src/colliders.ts. The terrain as the solids keel_physics' character stands on, merged per chunk so a
// chunk is tens of solids, not a thousand. A merged solid is a lower level of its tiles: collider_tile takes a hit back to one.
#pragma once

#include <array>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "keel/physics.hpp"
#include "keel/terrain.hpp"

namespace keel::terrain {

inline constexpr int kDeckMat = -1;

/** A physics solid and what it's made of: a terrain type's id, or kDeckMat. */
struct Collider {
  Solid solid;
  int mat = 0;
};
struct ChunkColliders {
  int chunk = 0;
  std::vector<Collider> boxes, wedges;
  std::uint32_t version = 0;
};
struct ColliderOptions {
  bool decks = true;
  double deck_thickness = 0.25;
  /** Where every column starts, a level in steps. Default: a step under the lowest ground in and round the chunk. */
  std::optional<double> floor;
};
/** A ramp rising toward dir d: a wedge whose foot faces away from d. */
extern const std::array<double, 4> kRampYaw;

ChunkColliders chunk_colliders(const Terrain& t, int c, const ColliderOptions& options = {});
struct TerrainColliders {
  std::vector<Collider> boxes, wedges;
  std::vector<ChunkColliders> chunks;
};
TerrainColliders terrain_colliders(const Terrain& t, const ColliderOptions& options = {});
struct NearColliders {
  std::vector<Collider> boxes, wedges;
};
NearColliders colliders_near(const Terrain& t, double x, double z, double radius, std::map<int, ChunkColliders>* cache = nullptr, const ColliderOptions& options = {});

/** The bare solids, for a physics World. */
std::vector<Solid> solids_of(std::span<const Collider> list);
/** Which tile of a merged solid a world point hit: the full level under the merged one. */
std::array<int, 2> collider_tile(const Terrain& t, double x, double z);

std::vector<std::uint8_t> save_colliders(const ChunkColliders& c);
ChunkColliders load_colliders(std::span<const std::uint8_t> bytes);

}  // namespace keel::terrain
