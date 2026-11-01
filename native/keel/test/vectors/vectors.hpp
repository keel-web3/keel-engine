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
/** packages/road: vectors/tools/road-ops.ts, op for op. */
void add_road_ops(Table& table);
/** packages/lit: vectors/tools/lit-ops.ts, op for op. */
void add_lit_ops(Table& table);
/** packages/lit's core and geometry: vectors/tools/lit-geo-ops.ts, op for op. */
void add_lit_geo_ops(Table& table);
void add_lit_scene_ops(Table& table);
void add_lit_shader_ops(Table& table);
/** packages/elevation: vectors/tools/elevation-ops.ts, op for op. */
void add_elevation_ops(Table& table);

}  // namespace keel::vectors

#ifdef KEEL_HAS_PLUGIN_OPS
/** Defined by a plug-in (native/cmake/plugin.cmake). */
void keel_plugin_ops(keel::vectors::Table& table);
#endif
