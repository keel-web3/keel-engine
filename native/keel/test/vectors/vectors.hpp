// The shared vector runner's interface. A vector file (format: vectors/README.md) is lines of `op in... = out...`, every token
// typed text, so comparing a case is comparing strings; an op takes the input tokens and returns the output tokens.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace keel::vectors {

using Tokens = std::vector<std::string>;
using Op = std::function<Tokens(const Tokens&)>;
using Table = std::map<std::string, Op>;

/** `d:` plus a double's bits as 16 big-endian hex digits; every NaN is `d:nan`, because JavaScript cannot see its payload. */
std::string d(double x);
double d(std::string_view token);
/** `u:` plus a decimal unsigned integer. */
std::string u(unsigned long long x);
unsigned long long u(std::string_view token);
/** `s:` plus percent-encoded UTF-8: letters, digits and `-_.:` pass through. */
std::string s(std::string_view text);
std::string s_of(std::string_view token);

/** The public engine's ops. */
void add_core_ops(Table& table);
/** keel_generate and envelopes: vectors/tools/generate-ops.ts, op for op. */
void add_generate_ops(Table& table);
/** packages/bake and the modules under it: vectors/tools/specimen-ops.ts, op for op. */
void add_specimen_ops(Table& table);
/** Look tables, screens and sprites: vectors/tools/look-ops.ts, op for op. */
void add_look_ops(Table& table);
/** The rest of packages/core: vectors/tools/maths-ops.ts, op for op. */
void add_maths_ops(Table& table);
/** Screens, quantize and the depth plan: vectors/tools/screen-ops.ts, op for op. */
void add_screen_ops(Table& table);
/** Byte layouts and cartridge codecs: vectors/tools/retro-ops.ts, op for op. */
void add_retro_ops(Table& table);
/** packages/physics: vectors/tools/physics-ops.ts, op for op. */
void add_physics_ops(Table& table);
/** packages/tree-mechanics: vectors/tools/tree-ops.ts, op for op. */
void add_tree_ops(Table& table);
/** keel-modules' tree-growth: vectors/tools/tree-growth-ops.ts, op for op. */
void add_tree_growth_ops(Table& table);
void add_tree_render_ops(Table& table);
/** packages/road: vectors/tools/road-ops.ts, op for op. */
void add_road_ops(Table& table);
/** packages/terrain: vectors/tools/terrain-ops.ts, op for op. */
void add_terrain_ops(Table& table);
/** packages/city: vectors/tools/city-ops.ts, op for op. */
void add_city_ops(Table& table);
/** packages/architecture: vectors/tools/architecture-ops.ts, op for op. */
void add_architecture_ops(Table& table);
/** packages/lit: vectors/tools/lit-ops.ts, op for op. */
void add_lit_ops(Table& table);
/** packages/lit's core and geometry: vectors/tools/lit-geo-ops.ts, op for op. */
void add_lit_geo_ops(Table& table);
void add_lit_scene_ops(Table& table);
void add_lit_shader_ops(Table& table);
/** packages/materials: vectors/tools/materials-ops.ts, op for op. */
void add_materials_ops(Table& table);
/** packages/lod: vectors/tools/lod-ops.ts, op for op. */
void add_lod_ops(Table& table);
/** packages/shapes: vectors/tools/shapes-ops.ts, op for op. */
void add_shapes_ops(Table& table);
/** packages/tiles: vectors/tools/tiles-ops.ts, op for op. */
void add_tiles_ops(Table& table);
/** packages/flora: vectors/tools/flora-ops.ts, op for op. */
void add_flora_ops(Table& table);
/** packages/biome: vectors/tools/biome-ops.ts, op for op. */
void add_biome_ops(Table& table);
void add_input_ops(Table& table);
/** packages/camera: vectors/tools/camera-ops.ts, op for op. */
void add_camera_ops(Table& table);
/** packages/world: vectors/tools/world-ops.ts, op for op. */
void add_world_ops(Table& table);
void add_level_ops(Table& table);
/** packages/worldgen: vectors/tools/worldgen-ops.ts, op for op. */
void add_worldgen_ops(Table& table);
/** packages/elevation: vectors/tools/elevation-ops.ts, op for op. */
void add_elevation_ops(Table& table);
/** Bake's plans, atlases, queue, budget and cache: vectors/tools/bake-store-ops.ts, op for op. */
void add_bake_store_ops(Table& table);
/** Bake's views, culling and detail maths: vectors/tools/bake-view-ops.ts, op for op. */
void add_bake_view_ops(Table& table);
/** Bake's indexed sprites, depth, stages, rays, soft bake and sway: vectors/tools/bake-indexed-ops.ts, op for op. */
void add_bake_indexed_ops(Table& table);
/** Bake's sprite stream: vectors/tools/bake-stream-ops.ts, op for op. */
void add_bake_stream_ops(Table& table);
/** Bake's shapes (what needs no rig) and portraits: vectors/tools/bake-portrait-ops.ts, op for op. */
void add_bake_portrait_ops(Table& table);
/** Bake's instances, unit streams and art: vectors/tools/bake-art-ops.ts, op for op. */
void add_bake_art_ops(Table& table);
/** Bake's mesh detail: vectors/tools/bake-mesh-ops.ts, op for op. */
void add_bake_mesh_ops(Table& table);
/** Bake's draw plan: vectors/tools/bake-draw-ops.ts, op for op. */
void add_bake_draw_ops(Table& table);
/** Bake's shaders as data: vectors/tools/bake-shaders-ops.ts, op for op. */
void add_bake_shaders_ops(Table& table);
/** Bake's hybrid records: vectors/tools/bake-hybrid-ops.ts, op for op. */
void add_bake_hybrid_ops(Table& table);

}  // namespace keel::vectors

#ifdef KEEL_HAS_PLUGIN_OPS
/** Defined by a plug-in (native/cmake/plugin.cmake). */
void keel_plugin_ops(keel::vectors::Table& table);
#endif
