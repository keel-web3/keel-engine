// keel/terrain: a flow field over a map, the auto-tiling of a map, and steer, the small call each unit makes each frame.
#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <vector>

#include "keel/terrain.hpp"
#include "keel/terrain_autotile.hpp"
#include "keel/terrain_path.hpp"
#include "kp.hpp"

namespace {
using namespace keel::terrain;

PathGrid grid;
FlowField field;
std::vector<int> held_goals;
AutoTiles tiles;
std::optional<Terrain> held_terrain;
AutoOptions held_auto;
double steered[2];
double held_x = 0, held_z = 0, held_tile = 2;

template <class T>
void fill(std::vector<T>& to, const T* from) { std::copy(from, from + to.size(), to.begin()); }

void load_terrain_arrays(int width, int depth, double tile_size, double step_height, int chunk, const std::int16_t* height, const std::uint8_t* type, const std::uint8_t* flags, const std::uint8_t* dir, const std::int16_t* water, const std::int16_t* deck) {
  TerrainSpec spec;
  spec.width = width; spec.depth = depth; spec.tile_size = tile_size; spec.step_height = step_height; spec.chunk = chunk;
  held_terrain.emplace(spec);
  fill(held_terrain->height, height); fill(held_terrain->type, type); fill(held_terrain->flags, flags);
  fill(held_terrain->dir, dir); fill(held_terrain->water, water); fill(held_terrain->deck, deck);
}
}  // namespace

/** within is null for no corridor. The field stays here: flow_dist and flow_dir read it and steer walks it. */
KP_EXPORT int kp_flow(const std::uint8_t* cost, const std::uint8_t* links, int width, int depth, const int* goals, int count, const std::uint8_t* within, double max_dist) {
  KP_GUARD(
      const std::size_t n = static_cast<std::size_t>(width) * depth;
      grid.width = width; grid.depth = depth;
      grid.cost.assign(cost, cost + n);
      grid.links.assign(links, links + n);
      FlowOptions o;
      o.into = &field;
      if (within) o.within = {within, n};
      o.max_dist = max_dist;
      field = flow_field(grid, {goals, static_cast<std::size_t>(count)}, o);)
}
KP_EXPORT const std::uint32_t* kp_flow_dist() { return field.dist.data(); }
KP_EXPORT const std::uint8_t* kp_flow_dir() { return field.dir.data(); }
KP_EXPORT int kp_flow_reached() { return field.reached; }
KP_EXPORT void kp_flow_prepare(const int* goals, int count) { held_goals.assign(goals, goals + count); }
KP_EXPORT int kp_flow_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    FlowOptions o;
    o.into = &field;
    field = flow_field(grid, held_goals, o);
    sum += field.reached;
  }
  return sum;
}

KP_EXPORT const double* kp_steered() { return steered; }
KP_EXPORT void kp_steer(double x, double z, double tile_size) {
  const std::array<double, 2> s = steer(field, x, z, tile_size);
  steered[0] = s[0]; steered[1] = s[1];
}
KP_EXPORT void kp_steer_prepare(double x, double z, double tile_size) { held_x = x; held_z = z; held_tile = tile_size; }
KP_EXPORT double kp_steer_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += steer(field, held_x + i * 1e-9, held_z, held_tile)[0];
  return sum;
}

/** The engine's default rules and types. rect is i0, j0, i1, j1, or null for the map. */
KP_EXPORT int kp_auto_tile(int width, int depth, double tile_size, double step_height, int chunk, const std::int16_t* height, const std::uint8_t* type, const std::uint8_t* flags, const std::uint8_t* dir, const std::int16_t* water, const std::int16_t* deck, const int* rect, int seed) {
  KP_GUARD(
      load_terrain_arrays(width, depth, tile_size, step_height, chunk, height, type, flags, dir, water, deck);
      held_auto = {};
      if (rect) held_auto.rect = std::array<int, 4>{rect[0], rect[1], rect[2], rect[3]};
      held_auto.seed = seed;
      tiles = auto_tile(*held_terrain, held_auto);)
}
KP_EXPORT const std::uint8_t* kp_auto_mask(int rule) { return tiles.masks[static_cast<std::size_t>(rule)].data(); }
KP_EXPORT const std::uint8_t* kp_auto_applies(int rule) { return tiles.applies[static_cast<std::size_t>(rule)].data(); }
KP_EXPORT const std::uint8_t* kp_auto_overlay() { return tiles.overlay.data(); }
KP_EXPORT const std::uint8_t* kp_auto_variant() { return tiles.variant.data(); }
KP_EXPORT int kp_auto_rules() { return static_cast<int>(tiles.rules.size()); }
KP_EXPORT int kp_auto_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    const AutoTiles a = auto_tile(*held_terrain, held_auto);
    sum += a.variant[static_cast<std::size_t>(i) % a.variant.size()];
  }
  return sum;
}
