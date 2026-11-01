// What a frame hands the renderer and what's drawn once: sprite instances (sprites.ts), a unit's own layer streams and frame
// (population.ts), and the native wall and ground surface atlases (wall-art.ts, ground-art.ts).
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "keel/bake_shapes.hpp"
#include "keel/rng.hpp"

namespace keel {

inline constexpr int instance_floats = 12, layer_instance_floats = 14;

/** Per instance: x, y, z, u0, v0, w, h, ax, ay, layer, flags, scale. */
class SpriteInstances {
 public:
  explicit SpriteInstances(int capacity) : capacity(capacity), data(static_cast<std::size_t>(capacity) * instance_floats) {}
  bool push(double x, double y, double z, double u0, double v0, double w, double h, double ax, double ay, double layer, double flags = 0, double scale = 1);
  void clear() { count = 0; }
  int capacity, count = 0;
  std::vector<float> data;
};
/** Per instance: x, y, z, u0, v0, w, h, ax, ay, layer, look, bias, scale, spare. */
class LayerInstances {
 public:
  explicit LayerInstances(int capacity) : capacity(capacity), data(static_cast<std::size_t>(capacity) * layer_instance_floats) {}
  bool push(double x, double y, double z, double u0, double v0, double w, double h, double ax, double ay, double layer, double look, double bias = 0, double scale = 1);
  void clear() { count = 0; }
  int capacity, count = 0;
  std::vector<float> data;
};

/** A unit's animation variation: its own layer. */
struct PopAnim {
  double speed = 1, stride = 1;
  int idle = 0;
  double phase = 0;
};
inline constexpr std::array<std::string_view, 4> idle_styles{"calm", "restless", "sleepy", "alert"};
inline constexpr std::array<double, 4> idle_period{1, 0.72, 1.45, 0.88};
/** A unit's layer's own stream: (seed, unit, layer): "body", "wear", "anim"; any other name is its own seed. */
Stream layer_stream(std::string_view seed, std::uint32_t unit, std::string_view layer);
/** The frame a unit shows of a clip: a moving clip over its own stride, idle by time in its own style and phase. */
int unit_frame(const ClipInfo& info, const PopAnim& anim, double dist, double time);

inline constexpr int wall_art_width = 256, wall_art_height = 128, wall_art_layers = 4;
inline constexpr int ground_art_size = 256, ground_art_layers = 4, ground_art_metres = 8;
/** RG8 surface map: luminance and vegetation coverage. */
std::vector<std::uint8_t> wall_art_pixels();
/** RG8: shade and grass coverage. Layers: lawn, rough grass, soil, gravel. */
std::vector<std::uint8_t> ground_art_pixels();

}  // namespace keel
