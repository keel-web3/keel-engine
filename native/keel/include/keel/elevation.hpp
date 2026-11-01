// The height field: packages/elevation (grid.ts, shape.ts, raycast.ts), the one ground every system reads. Heights are float32 as
// in the TS: each write rounds once, after the sum is taken in double. The GLSL and the road-raster WebAssembly are not here: the
// raster is the one loop in grade_corridor, and the GLSL is the renderer's.
//
// A HeightGrid is plain data: a save is x0, z0, cell, w, h and the bytes of `data`, and reloading it gives the same bits.
#pragma once

#include <stdexcept>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace keel {

/** Ground heights (m) on a regular grid: row-major, x fastest; the first cell's corner at (x0, z0). */
struct HeightGrid {
  double x0 = 0, z0 = 0, cell = 1;
  int w = 0, h = 0;
  std::vector<float> data;
};

/** The grid as plain bytes, and back with the same bits. */
std::vector<std::uint8_t> save_grid(const HeightGrid& g);
HeightGrid load_grid(std::span<const std::uint8_t> bytes);

/** A flat grid at `height`. Throws std::range_error without a positive cell and at least 2 x 2 cells. */
HeightGrid create_grid(double x0, double z0, double cell, int w, int h, double height = 0);
/** A grid covering a world rectangle at `cell` m. */
HeightGrid grid_over(double x0, double z0, double width, double depth, double cell);
inline double cell_x(const HeightGrid& g, int i) { return g.x0 + i * g.cell; }
inline double cell_z(const HeightGrid& g, int j) { return g.z0 + j * g.cell; }
/** The height at a world point, bilinear. Past the edge the edge's heights carry on. */
double sample(const HeightGrid& g, double x, double z);

/** A grid's range and steepest slope, measured once. Read-only over the grid: it holds no copy. */
struct Elevation {
  const HeightGrid* grid = nullptr;
  double min = 0, max = 0, slope = 0;
  double height_at(double x, double z) const { return sample(*grid, x, z); }
  std::array<double, 3> normal_at(double x, double z) const;
};
Elevation elevation_of(const HeightGrid& g);
/** Lowest and highest ground under an oriented box: exact for the bilinear surface. c, s: the yaw's cosine and sine. */
std::array<double, 2> range_under(const HeightGrid& g, double x, double z, double hw, double hd, double c, double s);

/** A seed as the noise's integer (a string by FNV-1a over UTF-16 units). */
int seed_int(std::string_view seed);

struct HillOptions {
  double amplitude = 0;
  /** Amplitude as a function of place: replaces `amplitude` when set. */
  std::function<double(double, double)> amplitude_at;
  double scale = 300;
  int octaves = 4;
};

/** The hill pass a bounded number of cells at a time (addHillsSteps): same bits however it's cut up. */
class HillSteps {
 public:
  HillSteps(HeightGrid& grid, int seed, HillOptions options, long long max_cells = 8192);
  /** Writes up to max_cells more. False once the grid is done. */
  bool step();
  double progress() const;

 private:
  HeightGrid& g_;
  HillOptions o_;
  int seed_;
  long long max_cells_, done_ = 0;
};
/** Rolling hills, centred on 0, added in place. */
void add_hills(HeightGrid& g, int seed, const HillOptions& options);

/** What's been levelled flat so far (1: leave alone). Pass it to every shaping call in turn. */
using LockGrid = std::vector<std::uint8_t>;
inline LockGrid lock_grid(const HeightGrid& g) { return LockGrid(static_cast<std::size_t>(g.w) * g.h); }

struct CorridorOptions {
  double half = 0, blend = 0, max_grade = 0.1, smoothing = 40;
  std::optional<double> end_a, end_b;
  std::array<double, 2> end_flat{0, 0};
  LockGrid* lock = nullptr;
};
struct CorridorProfile {
  std::vector<double> s, y;
};
/** Grade a road along a polyline, cut and filled into the land. Returns the graded profile. */
CorridorProfile grade_corridor(HeightGrid& g, std::span<const double> xs, std::span<const double> zs, const CorridorOptions& options);

struct LevelOptions {
  std::optional<double> height;
  double blend = 0;
  LockGrid* lock = nullptr;
};
/** Level a disc flat. Returns the height it was levelled to. */
double level_disc(HeightGrid& g, double x, double z, double r, const LevelOptions& options);
/** Level a rectangle: centre, width along its yaw and depth across it. */
double level_rect(HeightGrid& g, double x, double z, double width, double depth, double yaw, const LevelOptions& options);

/** The distance along a unit ray to the ground, or -1 if it doesn't meet it within `far`. */
double raycast(const Elevation& e, double ox, double oy, double oz, double dx, double dy, double dz, double far, double near = 0);

}  // namespace keel
