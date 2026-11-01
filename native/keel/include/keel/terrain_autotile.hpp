// Auto-tiling: packages/terrain/src/autotile.ts. Which variant each tile wears, from its neighbours, by a table of plain rules.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/terrain.hpp"

namespace keel::terrain {

enum class TileClass : std::uint8_t { any, land, water, shallow, deep, list };
enum class Relation : std::uint8_t { overlay, water, land, shallow, deep, higher, lower, same, list };
enum class AutoShape : std::uint8_t { blob47, cardinal16 };

struct AutoRule {
  std::string name;
  AutoShape shape = AutoShape::blob47;
  TileClass self = TileClass::any;
  Relation other = Relation::overlay;
  /** The type names when self or other is `list`. */
  std::vector<std::string> self_types, other_types;
  /** Off the map counts as matching. */
  bool edges = false;
};
std::span<const AutoRule> autotile_rules();

/** A blob mask reduced: corner bits kept only where both edges beside them are set. */
int reduce_blob(int mask);
/** The 47 reduced masks, ascending. */
const std::array<int, 47>& blob47();
int blob_index(int mask);
int cardinal_index(int mask);

struct AutoAt {
  int mask = 0, index = 0, variant = 0;
  bool applies = false;
};

struct AutoTiles {
  std::vector<AutoRule> rules;
  /** Per rule, per tile: the raw 8-bit neighbour mask. */
  std::vector<std::vector<std::uint8_t>> masks, applies;
  /** Per tile: the type lying over its edges, 255 for none. */
  std::vector<std::uint8_t> overlay;
  /** Per tile: 0..3, a stable hash of its place. */
  std::vector<std::uint8_t> variant;
  int width = 0;
  /** A rule's index by name, -1 for none. */
  int rule(std::string_view name) const;
  AutoAt at(int i, int j, int rule) const;
  AutoAt at(int i, int j, std::string_view rule) const;
};

struct AutoOptions {
  std::span<const AutoRule> rules{};  // empty: autotile_rules()
  std::optional<std::array<int, 4>> rect;
  int seed = 0;
};
AutoTiles auto_tile(const Terrain& t, const AutoOptions& options = {});
/** Refresh an earlier result in place, over a rectangle or the map. */
void auto_tile_into(const Terrain& t, AutoTiles& out, const AutoOptions& options = {});

std::vector<std::uint8_t> save_auto(const AutoTiles& a);
/** The rules aren't saved: a reload names them again. */
AutoTiles load_auto(std::span<const std::uint8_t> bytes, std::span<const AutoRule> rules = {});

}  // namespace keel::terrain
