// packages/shapes in C++, to the bit: every primitive shape defined once (docs/SHAPES.md), with its parameters, a signed
// distance, triangles at any detail and solids; nodes that place and combine them; low-poly facets and their points;
// surface nets for booleans; voxels and boxes. vectors/suites/shapes.vec holds it to the TypeScript.
//
// The TypeScript has Math from its JS host. Here that host is keel::jsmath and keel::dhypot, so every sin, cos, atan2,
// asin, pow and hypot rounds as V8 rounds it on Apple silicon, on every host.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keel::shapes {

using V2 = std::array<double, 2>;
using V3 = std::array<double, 3>;
using Quat = std::array<double, 4>;

/** Plain triangles: positions and normals three floats a vertex, counter-clockwise from outside. */
struct Mesh {
  std::vector<float> positions;
  std::vector<float> normals;
  std::vector<std::uint32_t> indices;
};

// ---------------------------------------------------------------- detail

/** Sides round a full turn at each detail level, 0 (a few pixels) to 6 (filling the screen). */
inline constexpr std::array<int, 7> DETAIL_SIDES = {8, 12, 16, 24, 32, 48, 64};
inline constexpr int MAX_DETAIL = 6;

/** A level (0 to MAX_DETAIL), or an exact number of sides round a turn, as few as 3, for a shape low-poly on purpose. */
struct Detail {
  double value = 3;
  bool sides = false;
  static Detail level(double l) { return {l, false}; }
  static Detail exact(double s) { return {s, true}; }
};
int sides_at(Detail detail);
/** A share of the sides (a half turn's, a quarter's), never less than one step. */
int sides_part(Detail detail, double over);

// ---------------------------------------------------------------- the catalog

enum class Unit { m, count, ratio };

struct ParamSpec {
  std::string key;
  std::string label;
  double min;
  double max;
  double def;
  /** 1 for a count; 0 for a free number. */
  double step;
  Unit unit;
};

/** A solid the bake mesh pass, physics and voxels take as they are. `yaw` is set once it is placed. */
struct Solid {
  enum class Kind { box, wedge, capsule };
  Kind kind = Kind::box;
  V3 c{};
  V3 h{};
  double low = 0;
  V3 a{};
  V3 b{};
  double r = 0;
  double yaw = 0;
};

/** Parameters in the order of the shape's specs. */
using Params = std::vector<double>;

using Field = std::function<double(double, double, double)>;

struct ShapeDef {
  std::string id;
  std::string label;
  /** round, box, prism, ring or special. */
  std::string family;
  /** How far to trust the distance: exact, bound (never more than the truth) or estimate. */
  std::string distance;
  std::vector<ParamSpec> params;
  /** Ties parameters to each other, or null. */
  void (*fix)(Params& p) = nullptr;
  V3 (*half)(const Params& p) = nullptr;
  double (*sdf)(const Params& p, double x, double y, double z) = nullptr;
  Mesh (*mesh)(const Params& p, Detail detail) = nullptr;
  /** The shape as exact solids, or null. */
  std::vector<Solid> (*solids)(const Params& p) = nullptr;
  Field (*prepare_sdf)(const Params& p) = nullptr;
};

/** Every shape, in the TypeScript's order. */
const std::vector<ShapeDef>& catalog();
/** A shape by id; throws std::range_error naming the ones there are. */
const ShapeDef& shape(std::string_view id);
/** Untrusted input, each value bounded (non-finite is the default), counts whole, then tied together. */
using Input = std::vector<std::pair<std::string, double>>;
Params shape_params(std::string_view id, const Input& input = {});

// ---------------------------------------------------------------- distances

namespace sd {
double sphere(double x, double y, double z, double r);
double ellipsoid(double x, double y, double z, double rx, double ry, double rz);
double box(double x, double y, double z, double hx, double hy, double hz, double round = 0);
double extrusion(double d2, double w, double h);
double frustum(double x, double y, double z, double h, double r0, double r1);
double round_cone(double x, double y, double z, double r0, double r1, double h);
double capsule(double x, double y, double z, double r, double h);
double segment(double x, double y, double z, const V3& a, const V3& b, double r);
double torus(double x, double y, double z, double R, double r);
double polygon(double px, double py, const std::vector<V2>& pts);
double planes(double x, double y, double z, const std::vector<std::array<double, 4>>& planes);
double superquadric(double x, double y, double z, double rx, double ry, double rz, double e1, double e2);
double helix(double x, double y, double z, double R, double r, double pitch, double turns);
double union_of(double a, double b);
double cut(double a, double b);
double intersect(double a, double b);
double smooth_union(double a, double b, double k);
}  // namespace sd

// ---------------------------------------------------------------- mesh builders

class MeshBuilder {
 public:
  std::vector<double> p;
  std::vector<double> n;
  std::vector<std::uint32_t> i;
  std::uint32_t vert(double x, double y, double z, double nx, double ny, double nz);
  void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c);
  void quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d);
  Mesh done() const;
};

/** Radius, height, and the outward normal in (radius, height). */
using ProfilePoint = std::array<double, 4>;
using Profile = std::vector<ProfilePoint>;
Profile line(V2 a, V2 b, int steps = 1);
Profile arc(double cr, double cy, double radius, double a0, double a1, int steps, bool inward = false);
void revolve(MeshBuilder& b, const std::vector<Profile>& segments, int sides);
void rounded_box(MeshBuilder& b, double hx, double hy, double hz, double round, int steps);
double area2(const std::vector<V2>& poly);
std::vector<std::uint32_t> triangulate(const std::vector<V2>& poly);
void extrude(MeshBuilder& b, const std::vector<V2>& polygon, double h, double taper = 1, bool smooth = false);
struct CurvePoint {
  V3 p;
  V3 u;
  V3 v;
};
void sweep(MeshBuilder& b, const std::vector<CurvePoint>& curve, double r, int sides);
/** Position and outward normal at (latitude, longitude). */
struct SurfacePoint {
  V3 p;
  V3 n;
};
void parametric(MeshBuilder& b, const std::function<SurfacePoint(double, double)>& at, int rows, int sides);

// ---------------------------------------------------------------- facets

struct PointMove {
  /** The point's number (see facet_points); not a whole number in range is a std::range_error. */
  double point;
  V3 by;
};
struct Facets {
  double sides = 8;
  std::optional<bool> flat;
  std::vector<PointMove> moves;
};
struct Welded {
  std::vector<V3> points;
  std::vector<std::uint32_t> point_of;
};
Welded weld(const Mesh& mesh, double tolerance = 1e-5);
std::vector<V3> moved_points(const Welded& welded, const std::vector<PointMove>& moves = {});
/** The longest move, metres. */
double reach_of(const Facets& facets);
Mesh facet_mesh(const Mesh& base, const Facets& facets);

// ---------------------------------------------------------------- nodes

enum class Op { none, union_, smooth, cut, intersect };

/** One catalog shape where it stands (op none), or a boolean over parts. Unset fields are the TypeScript's left out. */
struct Node {
  std::string shape;
  Input params;
  std::optional<Facets> facets;
  Op op = Op::none;
  std::optional<double> k;
  std::vector<Node> parts;
  std::optional<V3> at;
  std::optional<double> yaw;
  std::optional<Quat> turn;
  std::optional<double> scale;
};

struct Bounds {
  V3 min;
  V3 max;
};

Quat quat_of(const Node& node);
V3 rotate(const Quat& q, const V3& v, bool inverse = false);
Params params_of(const Node& node);
Field sdf_of(const Node& node);
Bounds bounds_of(const Node& node);
Mesh merge_meshes(const std::vector<Mesh>& meshes);
/** The node's triangles. `detail` is 3 and `cell` the node's size over a count set by the detail when left out. */
Mesh mesh_of(const Node& node, std::optional<double> detail = std::nullopt, std::optional<double> cell = std::nullopt);
/** A shape's points at a number of sides (its own facets' by default, else 8), moves made. */
std::vector<V3> facet_points(const Node& node, std::optional<double> sides = std::nullopt);
int detail_for(double size, double pixels_per_metre);

// ---------------------------------------------------------------- surface nets, voxels, solids

Mesh surface_nets(const Field& field, const V3& min, const V3& max, double cell);

struct Voxels {
  V3 origin;
  double cell;
  std::array<int, 3> size;
  /** 1 inside: cells[i + j * nx + k * nx * ny]. */
  std::vector<std::uint8_t> cells;
};
Voxels fill(const Node& node, double cell);
std::vector<Solid> voxel_boxes(const Voxels& v);
struct Solids {
  bool exact;
  std::vector<Solid> solids;
};
Solids solids_of(const Node& node, double cell);

}  // namespace keel::shapes
