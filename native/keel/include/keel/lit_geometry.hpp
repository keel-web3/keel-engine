// keel/lit's geometry: packages/lit/src/geometry, r180's curves, paths, shapes, generators and triangulation (MIT, see
// packages/lit/NOTICE). Generators return a fresh Geometry anyone may change, as in the TS; shared_geometry gives the one read-only
// copy for the same arguments. A geometry's groups are its parts: their numeric ids are the materialIndex in the mesh's groups, and
// the names live in part_names, away from the geometry's bits.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "keel/lit_core.hpp"

namespace keel::lit {

/** Tangent, normal and binormal at each of a curve's segments. */
struct FrenetFrames {
  std::vector<Vector3> tangents, normals, binormals;
};

/** A parametric curve, t from 0 to 1. Subclasses give getPoint. Lengths are cached in the curve, so nothing here is const. */
template <class V>
class Curve {
 public:
  std::string type = "Curve";
  int arcLengthDivisions = 200;
  bool needsUpdate = false;

  virtual ~Curve() = default;
  /** A CurvePath past its end has no point: the TS's null, which throws at its next use, throws here at once. */
  virtual V getPoint(double t) = 0;
  virtual V getPointAt(double u);
  /** divisions < 0 is the default: 5, or a path's 12. */
  virtual std::vector<V> getPoints(int divisions = -1);
  /** divisions < 0 is the default: 5, or a path's 40. */
  virtual std::vector<V> getSpacedPoints(int divisions = -1);
  virtual double getLength();
  const std::vector<double>& getLengths();
  const std::vector<double>& getLengths(int divisions);
  virtual void updateArcLengths();
  double getUtoTmapping(double u, std::optional<double> distance = std::nullopt);
  virtual V getTangent(double t);
  virtual V getTangentAt(double u);
  virtual std::shared_ptr<Curve<V>> clone() const = 0;
  Curve& copyBase(const Curve& source);
  /** What a path samples this curve at, for `divisions` on the path. */
  virtual int resolution(int divisions) const { return divisions; }

 private:
  std::optional<std::vector<double>> cacheArcLengths_;
};
using Curve2 = Curve<Vector2>;
using Curve3 = Curve<Vector3>;
using Curve2Ptr = std::shared_ptr<Curve2>;
using Curve3Ptr = std::shared_ptr<Curve3>;

/** Parallel-transported frames at segments + 1 points. */
FrenetFrames computeFrenetFrames(Curve3& curve, int segments, bool closed = false);

namespace interpolations {
double CatmullRom(double t, double p0, double p1, double p2, double p3);
double QuadraticBezier(double t, double p0, double p1, double p2);
double CubicBezier(double t, double p0, double p1, double p2, double p3);
}  // namespace interpolations

class EllipseCurve : public Curve2 {
 public:
  double aX, aY, xRadius, yRadius, aStartAngle, aEndAngle;
  bool aClockwise;
  double aRotation;
  explicit EllipseCurve(double aX = 0, double aY = 0, double xRadius = 1, double yRadius = 1, double aStartAngle = 0, double aEndAngle = kPI * 2, bool aClockwise = false, double aRotation = 0);
  Vector2 getPoint(double t) override;
  Curve2Ptr clone() const override;
  int resolution(int divisions) const override { return divisions * 2; }
};
class ArcCurve : public EllipseCurve {
 public:
  explicit ArcCurve(double aX = 0, double aY = 0, double aRadius = 1, double aStartAngle = 0, double aEndAngle = kPI * 2, bool aClockwise = false);
  Curve2Ptr clone() const override;
};
class LineCurve : public Curve2 {
 public:
  Vector2 v1, v2;
  explicit LineCurve(Vector2 v1 = Vector2(), Vector2 v2 = Vector2());
  Vector2 getPoint(double t) override;
  Vector2 getPointAt(double u) override { return getPoint(u); }
  Vector2 getTangent(double t) override;
  Vector2 getTangentAt(double u) override { return getTangent(u); }
  Curve2Ptr clone() const override;
  int resolution(int) const override { return 1; }
};
class LineCurve3 : public Curve3 {
 public:
  Vector3 v1, v2;
  explicit LineCurve3(Vector3 v1 = Vector3(), Vector3 v2 = Vector3());
  Vector3 getPoint(double t) override;
  Vector3 getPointAt(double u) override { return getPoint(u); }
  Vector3 getTangent(double t) override;
  Vector3 getTangentAt(double u) override { return getTangent(u); }
  Curve3Ptr clone() const override;
  int resolution(int) const override { return 1; }
};
class QuadraticBezierCurve : public Curve2 {
 public:
  Vector2 v0, v1, v2;
  explicit QuadraticBezierCurve(Vector2 v0 = Vector2(), Vector2 v1 = Vector2(), Vector2 v2 = Vector2());
  Vector2 getPoint(double t) override;
  Curve2Ptr clone() const override;
};
class QuadraticBezierCurve3 : public Curve3 {
 public:
  Vector3 v0, v1, v2;
  explicit QuadraticBezierCurve3(Vector3 v0 = Vector3(), Vector3 v1 = Vector3(), Vector3 v2 = Vector3());
  Vector3 getPoint(double t) override;
  Curve3Ptr clone() const override;
};
class CubicBezierCurve : public Curve2 {
 public:
  Vector2 v0, v1, v2, v3;
  explicit CubicBezierCurve(Vector2 v0 = Vector2(), Vector2 v1 = Vector2(), Vector2 v2 = Vector2(), Vector2 v3 = Vector2());
  Vector2 getPoint(double t) override;
  Curve2Ptr clone() const override;
};
class CubicBezierCurve3 : public Curve3 {
 public:
  Vector3 v0, v1, v2, v3;
  explicit CubicBezierCurve3(Vector3 v0 = Vector3(), Vector3 v1 = Vector3(), Vector3 v2 = Vector3(), Vector3 v3 = Vector3());
  Vector3 getPoint(double t) override;
  Curve3Ptr clone() const override;
};
class SplineCurve : public Curve2 {
 public:
  std::vector<Vector2> points;
  explicit SplineCurve(std::vector<Vector2> points = {});
  Vector2 getPoint(double t) override;
  Curve2Ptr clone() const override;
  int resolution(int divisions) const override { return divisions * static_cast<int>(points.size()); }
};
enum class CatmullRomCurveType { centripetal, chordal, catmullrom };
class CatmullRomCurve3 : public Curve3 {
 public:
  std::vector<Vector3> points;
  bool closed;
  CatmullRomCurveType curveType;
  double tension;
  explicit CatmullRomCurve3(std::vector<Vector3> points = {}, bool closed = false, CatmullRomCurveType curveType = CatmullRomCurveType::centripetal, double tension = 0.5);
  Vector3 getPoint(double t) override;
  Curve3Ptr clone() const override;
};

/** Curves joined end to end. */
template <class V>
class CurvePath : public Curve<V> {
 public:
  std::vector<std::shared_ptr<Curve<V>>> curves;
  bool autoClose = false;
  CurvePath();
  void add(std::shared_ptr<Curve<V>> curve) { curves.push_back(std::move(curve)); }
  CurvePath& closePath();
  V getPoint(double t) override;
  double getLength() override;
  void updateArcLengths() override;
  const std::vector<double>& getCurveLengths();
  std::vector<V> getSpacedPoints(int divisions = -1) override;
  std::vector<V> getPoints(int divisions = -1) override;
  std::shared_ptr<Curve<V>> clone() const override;
  CurvePath& copyPath(const CurvePath& source);

 private:
  std::optional<std::vector<double>> cacheLengths_;
};

/** A 2D path drawn like a canvas path: moveTo, lineTo, curves and arcs. */
class Path : public CurvePath<Vector2> {
 public:
  Vector2 currentPoint;
  Path();
  explicit Path(std::span<const Vector2> points);
  Path& setFromPoints(std::span<const Vector2> points);
  Path& moveTo(double x, double y);
  Path& lineTo(double x, double y);
  Path& quadraticCurveTo(double aCPx, double aCPy, double aX, double aY);
  Path& bezierCurveTo(double aCP1x, double aCP1y, double aCP2x, double aCP2y, double aX, double aY);
  Path& splineThru(std::span<const Vector2> pts);
  Path& arc(double aX, double aY, double aRadius, double aStartAngle, double aEndAngle, bool aClockwise = false);
  Path& absarc(double aX, double aY, double aRadius, double aStartAngle, double aEndAngle, bool aClockwise = false);
  Path& ellipse(double aX, double aY, double xRadius, double yRadius, double aStartAngle, double aEndAngle, bool aClockwise = false, double aRotation = 0);
  Path& absellipse(double aX, double aY, double xRadius, double yRadius, double aStartAngle, double aEndAngle, bool aClockwise = false, double aRotation = 0);
  Curve2Ptr clone() const override;
};
using PathPtr = std::shared_ptr<Path>;

struct ShapePoints {
  std::vector<Vector2> shape;
  std::vector<std::vector<Vector2>> holes;
};
/** A flat outline with holes: what shape() fills and extrude() extrudes. */
class Shape : public Path {
 public:
  std::string uuid;
  std::vector<PathPtr> holes;
  Shape();
  explicit Shape(std::span<const Vector2> points);
  std::vector<std::vector<Vector2>> getPointsHoles(int divisions = -1);
  ShapePoints extractPoints(int divisions = -1);
  Curve2Ptr clone() const override;
};
using ShapePtr = std::shared_ptr<Shape>;

std::vector<double> earcut(std::span<const double> data, std::span<const double> holeIndices = {}, int dim = 2);
double earcutDeviation(std::span<const double> data, std::span<const double> holeIndices, int dim, std::span<const double> triangles);

namespace shapeUtils {
double area(std::span<const Vector2> contour);
bool isClockWise(std::span<const Vector2> pts);
/** Drops a contour's closing point if it repeats the first, in place, as the TS does. */
std::vector<std::array<double, 3>> triangulateShape(std::vector<Vector2>& contour, std::vector<std::vector<Vector2>>& holes);
}  // namespace shapeUtils

/** What the geometry was made from, in order, before flooring and clamping (numbers only: a path or a shape is its own value). */
struct GeneratedGeometry : Geometry {
  std::vector<std::pair<std::string, double>> parameters;
};
using GeneratedPtr = std::shared_ptr<GeneratedGeometry>;
struct TubeGeometry : GeneratedGeometry, FrenetFrames {};

GeneratedPtr box(double width = 1, double height = 1, double depth = 1, double widthSegments = 1, double heightSegments = 1, double depthSegments = 1);
GeneratedPtr cylinder(double radiusTop = 1, double radiusBottom = 1, double height = 1, double radialSegments = 32, double heightSegments = 1, bool openEnded = false, double thetaStart = 0, double thetaLength = kPI * 2);
GeneratedPtr cone(double radius = 1, double height = 1, double radialSegments = 32, double heightSegments = 1, bool openEnded = false, double thetaStart = 0, double thetaLength = kPI * 2);
GeneratedPtr sphere(double radius = 1, double widthSegments = 32, double heightSegments = 16, double phiStart = 0, double phiLength = kPI * 2, double thetaStart = 0, double thetaLength = kPI);
GeneratedPtr plane(double width = 1, double height = 1, double widthSegments = 1, double heightSegments = 1);
GeneratedPtr ring(double innerRadius = 0.5, double outerRadius = 1, double thetaSegments = 32, double phiSegments = 1, double thetaStart = 0, double thetaLength = kPI * 2);
GeneratedPtr torus(double radius = 1, double tube = 0.4, double radialSegments = 12, double tubularSegments = 48, double arc = kPI * 2);
std::shared_ptr<TubeGeometry> tube(Curve3Ptr path = nullptr, int tubularSegments = 64, double radius = 1, int radialSegments = 8, bool closed = false);
GeneratedPtr lathe(std::span<const Vector2> points = {}, double segments = 12, double phiStart = 0, double phiLength = kPI * 2);
GeneratedPtr polyhedron(std::span<const double> vertices = {}, std::span<const double> indices = {}, double radius = 1, int detail = 0);
GeneratedPtr icosahedron(double radius = 1, int detail = 0);
GeneratedPtr octahedron(double radius = 1, int detail = 0);
GeneratedPtr dodecahedron(double radius = 1, int detail = 0);
GeneratedPtr tetrahedron(double radius = 1, int detail = 0);

using ShapeList = std::variant<ShapePtr, std::vector<ShapePtr>>;
GeneratedPtr shape(const ShapeList& shapes = ShapePtr(), double curveSegments = 12);

/** Makes the uvs of extrude()'s caps and side walls. */
struct UVGenerator {
  virtual ~UVGenerator() = default;
  virtual std::vector<Vector2> generateTopUV(const Geometry& geometry, std::span<const double> vertices, int indexA, int indexB, int indexC) const = 0;
  virtual std::vector<Vector2> generateSideWallUV(const Geometry& geometry, std::span<const double> vertices, int indexA, int indexB, int indexC, int indexD) const = 0;
};
const UVGenerator& worldUVGenerator();
struct ExtrudeOptions {
  std::optional<double> curveSegments, steps, depth;
  std::optional<bool> bevelEnabled;
  std::optional<double> bevelThickness, bevelSize, bevelOffset, bevelSegments;
  Curve3Ptr extrudePath;
  const UVGenerator* uvGenerator = nullptr;
};
GeneratedPtr extrude(const ShapeList& shapes = ShapePtr(), const ExtrudeOptions& options = {});

/** A generator by name and its numeric arguments: every recipe that has no path or shape in it. */
GeneratedPtr generate(std::string_view kind, std::span<const double> args);
/** The one read-only copy for these arguments: the same pointer while anyone holds it. */
std::shared_ptr<const GeneratedGeometry> shared_geometry(std::string_view kind, std::span<const double> args);

/** One group of a geometry by name; the numeric id is its materialIndex. Names only: nothing in a mesh's bits depends on this. */
struct GeometryPart {
  std::string name;
  int id = 0;
  double start = 0, count = 0;
};
/** The names a generator gives its groups, in id order: `box` px nx py ny pz nz; `cylinder` side top bottom; `extrude` caps walls. */
std::span<const char* const> part_names(std::string_view type);
std::vector<GeometryPart> geometry_parts(const Geometry& geometry);
/** One part alone: only its triangles, sharing the whole's vertices, so its bits are the whole's own at the same indices. */
GeometryPtr geometry_part(const Geometry& whole, std::string_view name);

/** Plain bytes for a geometry: attributes, index, groups, draw range, type and parameters. */
std::vector<std::uint8_t> save_geometry(const Geometry& geometry);
GeneratedPtr load_geometry(std::span<const std::uint8_t> bytes);

}  // namespace keel::lit
