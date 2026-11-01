// Roads as data: packages/road. A path is samples a metre apart; a graph holds roads to their class's width; a field says what
// the ground under the roads is, texel by texel. Every angle goes through dmath. A road is a part: road_parts names each one and
// a field chunk depends on the graph alone, never on which chunks came before it. Paths, chunks and windows are plain arrays.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keel {

struct Path {
  std::vector<double> x, z, yaw, curve;
  int length = 0;
  bool closed = false;
};
struct PathOptions {
  bool closed = false;
  int per = 40, smooth = 4;
};
struct PathAt {
  double s = 0, d = 0;
  int i = 0;
};
struct PathPoint {
  double x = 0, z = 0, yaw = 0, curve = 0;
};

/** path.ts wrapAngle: the remainder of a turn, not frame.ts's (which goes through atan2). */
double wrap_road_angle(double a);
Path path_through(std::span<const double> px, std::span<const double> pz, const PathOptions& options = {});
Path with_shape(std::vector<double> x, std::vector<double> z, bool closed, int smooth = 4);
Path straight(double ax, double az, double bx, double bz);
PathAt locate(const Path& p, double x, double z, int hint = -1);
PathPoint point_at(const Path& p, double s, double d = 0);
std::array<double, 4> bounds_of(const Path& p);
bool nears_itself(const Path& p, double clear, int gap = 40, int step = 4);
double tightest(const Path& p);
/** pathPolyline: x, z pairs at a fixed stride with an explicit endpoint. `closed` defaults to the path's own. */
std::vector<float> path_polyline(const Path& p, int step = 6);
std::vector<float> path_polyline(const Path& p, int step, bool closed);

enum class RoadClass : std::uint8_t { highway, arterial, street, alley, ramp, freeway };
std::string_view name_of(RoadClass cls);
std::optional<RoadClass> road_class_named(std::string_view name);
/** A class's narrowest half width in metres, and its lanes each way. */
struct RoadRule {
  double min_half;
  int lanes;
};
RoadRule rule_of(RoadClass cls);

struct RoadNode {
  int id = 0;
  double x = 0, z = 0;
};
/** A road to add; half width and lanes default to its class's. */
struct EdgeSpec {
  int a = 0, b = 0;
  RoadClass cls = RoadClass::street;
  std::shared_ptr<const Path> path;
  std::optional<double> half;
  std::optional<int> lanes;
  bool one_way = false, bridge = false;
};
struct RoadEdge {
  int id = 0, a = 0, b = 0;
  RoadClass cls = RoadClass::street;
  std::shared_ptr<const Path> path;
  double half = 0;
  int lanes = 0;
  bool one_way = false, bridge = false;
};
struct RoadGraph {
  std::vector<RoadNode> nodes;
  std::vector<RoadEdge> edges;
  /** Per node, the edges that meet there. */
  std::vector<std::vector<int>> at;
  std::array<double, 4> bounds{};
};
/** Throws on a road narrower than its class or a node that isn't there. */
RoadGraph road_graph(std::vector<RoadNode> nodes, std::span<const EdgeSpec> specs);
RoadGraph loop_graph(std::shared_ptr<const Path> path, RoadClass cls, std::optional<double> half = std::nullopt);

/** One named road: `<class>[n]`, n counted within its class in edge order. Numeric ids stay the edge ids. */
struct RoadPart {
  std::string path, kind;
  int id = 0, a = 0, b = 0, samples = 0;
};
std::vector<RoadPart> road_parts(const RoadGraph& graph);

inline constexpr int kRoadChunk = 64, kRoadTpm = 2, kRoadChunkTexels = kRoadChunk * kRoadTpm;
inline constexpr double kRoadReach = 34, kRoadFar = 999;

struct FieldChunk {
  int cx = 0, cz = 0;
  /** Per texel, row-major: signed distance to the nearest centre, half width (negative in a junction), metres along, curvature. */
  std::vector<float> data;
  /** Per texel: the nearest road's edge id, or -1. */
  std::vector<std::int32_t> edge;
};
struct RoadAt {
  int edge = -1;
  double d = 0, s = 0, half = 0, curve = 0;
  bool junction = false;
};

class RoadField {
 public:
  explicit RoadField(std::shared_ptr<const RoadGraph> graph);
  /** A chunk by its grid coordinates: made once, then the same pointer. */
  std::shared_ptr<const FieldChunk> chunk(int cx, int cz);
  /** The nearest road at a point, exactly, or nothing past reach of any road. */
  std::optional<RoadAt> at(double x, double z) const;
  std::size_t made() const { return chunks_.size(); }

 private:
  struct Round {
    double x, z, r2;
  };
  struct Nearest {
    double dist;
    int edge, sample;
    double t;
  };
  using Key = std::pair<long long, long long>;
  Nearest nearest(const std::vector<int>& list, double px, double pz) const;
  RoadAt describe(double px, double pz, int edge, int sample, double t) const;
  bool in_junction(double x, double z) const;
  std::shared_ptr<const RoadGraph> graph_;
  std::map<Key, std::vector<int>> segs_;
  std::map<Key, std::vector<Round>> near_;
  std::map<Key, std::shared_ptr<const FieldChunk>> chunks_;
};

struct FieldWindow {
  double x0 = 0, z0 = 0;
  int width = 0, height = 0;
  double tpm = 1;
  std::vector<float> data;
  std::vector<std::int32_t> edge;
};
/** fieldWindowSteps: a road per step. Drained, it's field_window. */
class FieldWindowSteps {
 public:
  FieldWindowSteps(std::shared_ptr<const RoadGraph> graph, double x0, double z0, int width, int height, double tpm = 1, double reach = kRoadReach);
  /** One road. False when none are left. */
  bool step();
  /** How far through the roads, 0..1. */
  double progress() const;
  FieldWindow finish();

 private:
  std::shared_ptr<const RoadGraph> graph_;
  FieldWindow out_;
  double reach_;
  std::vector<double> best_;
  std::vector<std::int32_t> seen_;
  int stamp_ = 0;
  std::size_t road_ = 0;
};
FieldWindow field_window(std::shared_ptr<const RoadGraph> graph, double x0, double z0, int width, int height, double tpm = 1, double reach = kRoadReach);

/** Plain bytes and back with the same bits. */
std::vector<std::uint8_t> save_path(const Path& p);
Path load_path(std::span<const std::uint8_t> bytes);
std::vector<std::uint8_t> save_chunk(const FieldChunk& c);
FieldChunk load_chunk(std::span<const std::uint8_t> bytes);

}  // namespace keel
