// Hand-made assets get what generated ones get. A thing's parts come from a level table, and each level picks where it comes from:
//
//   file     you supply it: a .glb, bound by digest. Named nodes become parts, and an unnamed mesh is one part until it's labelled
//   derive   the engine makes it from another level: lod, sprite (with a view) or tiles. Deterministic, so nothing is stored
//
// `agent` and `blender` come later, and their results will be files with digests, so builds read them the same way. A level with no source
// is flagged by check_levels.
//
//   chair.seat.art.level[low]     one part at one level
//   chair.art.level[sprite]       the whole thing at one level
//
// `keel-levels@1`, the table Molten will write from `level full = file "chair.glb#seat"`:
//
//   { "format": "keel-levels@1", "thing": "chair",
//     "files": { "chair.glb": "0x<sha256>" },
//     "parts": { "seat": { "levels": {
//        "full": { "file": "chair.glb#seat" },
//        "low": { "derive": "lod", "from": "full", "ratio": 0.5 },
//        "sprite": { "derive": "sprite", "from": "full", "view": "eight", "size": 64 },
//        "tiles": { "derive": "tiles", "from": "sprite", "size": 16, "colours": 4 } } } } }
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/generate/engine.hpp"

namespace keel::generate {

struct MeshPart {
  std::string name;
  /** xyz per vertex, world frame. */
  std::vector<float> positions, normals;
  std::vector<std::uint32_t> indices;
  /** 0..255. The material's base colour, multiplied into sprites. */
  std::array<int, 3> colour{200, 200, 200};
};

/** Every part in a .glb. Refuses (GEN211) anything but plain triangle meshes: no Draco, no sparse accessors, no strips. */
std::vector<MeshPart> read_glb(std::span<const std::uint8_t> file);
Bytes save_mesh(const MeshPart& mesh);
MeshPart load_mesh(std::span<const std::uint8_t> bytes);

/** Cells merged on a grid, `ratio` 0..1 of a 32-cell side. Refuses a ratio outside that. */
MeshPart derive_lod(const MeshPart& mesh, double ratio);

struct Sheet {
  int width = 0, height = 0, cells = 1;
  std::vector<std::uint8_t> rgba;
};
/** one, four, eight, sixteen, iso, top or side, as views.md's `view`. */
int view_count(std::string_view view);
/** One row of cells, each size by size, drawn by the exact renderer so any host gives the same pixels. */
Sheet derive_sprite(const MeshPart& mesh, std::string_view view, int size);
Bytes save_sheet(const Sheet& sheet);
Sheet load_sheet(std::span<const std::uint8_t> bytes);

struct TileSet {
  int size = 0, cells = 0;
  /** Index 0 is clear. */
  std::vector<std::array<int, 3>> palette;
  std::vector<std::uint8_t> indices;
};
/** Each cell down to size by size, then one palette of `colours` for the whole set. */
TileSet derive_tiles(const Sheet& sheet, int size, int colours);
Bytes save_tiles(const TileSet& tiles);
TileSet load_tiles(std::span<const std::uint8_t> bytes);

using ReadFile = std::function<Bytes(std::string_view name)>;

/** Reads a table and adds its thing to the engine. A file is read when first needed, and refused (GEN210) unless it hashes to the table's digest. */
void add_levels(Engine& engine, std::string_view table_json, ReadFile read);
/** Levels a table's parts lack from `wanted`, as part.level, and where each level comes from: what `molten check` and the manifest will show. */
json::Value check_levels(std::string_view table_json, std::span<const std::string> wanted);

}  // namespace keel::generate
