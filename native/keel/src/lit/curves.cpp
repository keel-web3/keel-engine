// Curves, paths and shapes: packages/lit/src/geometry (r180, MIT, see packages/lit/NOTICE). toJSON and fromJSON are not ported, as
// there.
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/lit_geometry.hpp"

namespace keel::lit {
namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();

/** An array read past either end: undefined, so NaN in arithmetic. */
double at(const std::vector<double>& a, double i) { return i >= 0 && i < static_cast<double>(a.size()) ? a[static_cast<std::size_t>(i)] : kNaN; }

}  // namespace

template <class V>
V Curve<V>::getPointAt(double u) {
  const double t = getUtoTmapping(u);
  return getPoint(t);
}
template <class V>
std::vector<V> Curve<V>::getPoints(int divisions) {
  if (divisions < 0) divisions = 5;
  std::vector<V> points;
  for (int d = 0; d <= divisions; d++) points.push_back(getPoint(static_cast<double>(d) / divisions));
  return points;
}
template <class V>
std::vector<V> Curve<V>::getSpacedPoints(int divisions) {
  if (divisions < 0) divisions = 5;
  std::vector<V> points;
  for (int d = 0; d <= divisions; d++) points.push_back(getPointAt(static_cast<double>(d) / divisions));
  return points;
}
template <class V>
double Curve<V>::getLength() {
  const std::vector<double>& lengths = getLengths();
  return lengths[lengths.size() - 1];
}
template <class V>
const std::vector<double>& Curve<V>::getLengths() {
  return getLengths(arcLengthDivisions);
}
template <class V>
const std::vector<double>& Curve<V>::getLengths(int divisions) {
  if (cacheArcLengths_ && static_cast<int>(cacheArcLengths_->size()) == divisions + 1 && !needsUpdate) return *cacheArcLengths_;
  needsUpdate = false;
  std::vector<double> cache;
  V current, last = getPoint(0);
  double sum = 0;
  cache.push_back(0);
  for (int p = 1; p <= divisions; p++) {
    current = getPoint(static_cast<double>(p) / divisions);
    sum += current.distanceTo(last);
    cache.push_back(sum);
    last = current;
  }
  cacheArcLengths_ = std::move(cache);
  // (the sum is the last element)
  return *cacheArcLengths_;
}
template <class V>
void Curve<V>::updateArcLengths() {
  needsUpdate = true;
  getLengths();
}
template <class V>
double Curve<V>::getUtoTmapping(double u, std::optional<double> distance) {
  const std::vector<double>& arcLengths = getLengths();
  double i = 0;
  const double il = static_cast<double>(arcLengths.size());
  // (the targeted arc length)
  double targetArcLength;
  if (distance && *distance != 0 && *distance == *distance) {
    targetArcLength = *distance;
  } else {
    targetArcLength = u * at(arcLengths, il - 1);
  }
  // (binary search for the index with the largest value smaller than the target)
  double low = 0, high = il - 1, comparison;
  while (low <= high) {
    i = std::floor(low + (high - low) / 2);
    comparison = at(arcLengths, i) - targetArcLength;
    if (comparison < 0) {
      low = i + 1;
    } else if (comparison > 0) {
      high = i - 1;
    } else {
      high = i;
      break;
    }
  }
  i = high;
  if (at(arcLengths, i) == targetArcLength) return i / (il - 1);
  // (interpolated between the samples either side)
  const double lengthBefore = at(arcLengths, i);
  const double lengthAfter = at(arcLengths, i + 1);
  const double segmentLength = lengthAfter - lengthBefore;
  const double segmentFraction = (targetArcLength - lengthBefore) / segmentLength;
  const double t = (i + segmentFraction) / (il - 1);
  return t;
}
template <class V>
V Curve<V>::getTangent(double t) {
  const double delta = 0.0001;
  double t1 = t - delta;
  double t2 = t + delta;
  // (capping in case of danger)
  if (t1 < 0) t1 = 0;
  if (t2 > 1) t2 = 1;
  const V pt1 = getPoint(t1);
  const V pt2 = getPoint(t2);
  V tangent;
  tangent.copy(pt2).sub(pt1).normalize();
  return tangent;
}
template <class V>
V Curve<V>::getTangentAt(double u) {
  const double t = getUtoTmapping(u);
  return getTangent(t);
}
template <class V>
Curve<V>& Curve<V>::copyBase(const Curve& source) {
  arcLengthDivisions = source.arcLengthDivisions;
  return *this;
}
template class Curve<Vector2>;
template class Curve<Vector3>;

FrenetFrames computeFrenetFrames(Curve3& curve, int segments, bool closed) {
  Vector3 normal;
  std::vector<Vector3> tangents(segments + 1), normals(segments + 1), binormals(segments + 1);
  Vector3 vec;
  Matrix4 mat;

  // (the tangent at each segment)
  for (int i = 0; i <= segments; i++) {
    const double u = static_cast<double>(i) / segments;
    tangents[i] = curve.getTangentAt(u);
  }

  // (a first normal perpendicular to the first tangent, toward its smallest component)
  double min = std::numeric_limits<double>::max();
  const double tx = std::fabs(tangents[0].x);
  const double ty = std::fabs(tangents[0].y);
  const double tz = std::fabs(tangents[0].z);
  if (tx <= min) {
    min = tx;
    normal.set(1, 0, 0);
  }
  if (ty <= min) {
    min = ty;
    normal.set(0, 1, 0);
  }
  if (tz <= min) normal.set(0, 0, 1);

  vec.crossVectors(tangents[0], normal).normalize();
  normals[0].crossVectors(tangents[0], vec);
  binormals[0].crossVectors(tangents[0], normals[0]);

  // (then the slowly varying normal and binormal along the curve)
  for (int i = 1; i <= segments; i++) {
    normals[i] = normals[i - 1].clone();
    binormals[i] = binormals[i - 1].clone();
    vec.crossVectors(tangents[i - 1], tangents[i]);
    if (vec.length() > kEpsilon) {
      vec.normalize();
      // (clamped for floating point error)
      const double theta = jsmath::acos(clamp(tangents[i - 1].dot(tangents[i]), -1, 1));
      normals[i].applyMatrix4(mat.makeRotationAxis(vec, theta));
    }
    binormals[i].crossVectors(tangents[i], normals[i]);
  }

  // (closed: twist them so the first and last normals agree)
  if (closed == true) {
    double theta = jsmath::acos(clamp(normals[0].dot(normals[segments]), -1, 1));
    theta /= segments;
    if (tangents[0].dot(vec.crossVectors(normals[0], normals[segments])) > 0) theta = -theta;
    for (int i = 1; i <= segments; i++) {
      // (a little twist each)
      normals[i].applyMatrix4(mat.makeRotationAxis(tangents[i], theta * i));
      binormals[i].crossVectors(tangents[i], normals[i]);
    }
  }
  return {std::move(tangents), std::move(normals), std::move(binormals)};
}

namespace interpolations {
double CatmullRom(double t, double p0, double p1, double p2, double p3) {
  const double v0 = (p2 - p0) * 0.5;
  const double v1 = (p3 - p1) * 0.5;
  const double t2 = t * t;
  const double t3 = t * t2;
  return (2 * p1 - 2 * p2 + v0 + v1) * t3 + (-3 * p1 + 3 * p2 - 2 * v0 - v1) * t2 + v0 * t + p1;
}
static double QuadraticBezierP0(double t, double p) {
  const double k = 1 - t;
  return k * k * p;
}
static double QuadraticBezierP1(double t, double p) { return 2 * (1 - t) * t * p; }
static double QuadraticBezierP2(double t, double p) { return t * t * p; }
double QuadraticBezier(double t, double p0, double p1, double p2) { return QuadraticBezierP0(t, p0) + QuadraticBezierP1(t, p1) + QuadraticBezierP2(t, p2); }
static double CubicBezierP0(double t, double p) {
  const double k = 1 - t;
  return k * k * k * p;
}
static double CubicBezierP1(double t, double p) {
  const double k = 1 - t;
  return 3 * k * k * t * p;
}
static double CubicBezierP2(double t, double p) { return 3 * (1 - t) * t * t * p; }
static double CubicBezierP3(double t, double p) { return t * t * t * p; }
double CubicBezier(double t, double p0, double p1, double p2, double p3) { return CubicBezierP0(t, p0) + CubicBezierP1(t, p1) + CubicBezierP2(t, p2) + CubicBezierP3(t, p3); }
}  // namespace interpolations

EllipseCurve::EllipseCurve(double aX_, double aY_, double xRadius_, double yRadius_, double aStartAngle_, double aEndAngle_, bool aClockwise_, double aRotation_)
    : aX(aX_), aY(aY_), xRadius(xRadius_), yRadius(yRadius_), aStartAngle(aStartAngle_), aEndAngle(aEndAngle_), aClockwise(aClockwise_), aRotation(aRotation_) {
  type = "EllipseCurve";
}
Vector2 EllipseCurve::getPoint(double t) {
  const double twoPi = kPI * 2;
  double deltaAngle = aEndAngle - aStartAngle;
  const bool samePoints = std::fabs(deltaAngle) < kEpsilon;
  // (deltaAngle into 0 .. 2 PI)
  while (deltaAngle < 0) deltaAngle += twoPi;
  while (deltaAngle > twoPi) deltaAngle -= twoPi;
  if (deltaAngle < kEpsilon) {
    if (samePoints) {
      deltaAngle = 0;
    } else {
      deltaAngle = twoPi;
    }
  }
  if (aClockwise == true && !samePoints) {
    if (deltaAngle == twoPi) {
      deltaAngle = -twoPi;
    } else {
      deltaAngle = deltaAngle - twoPi;
    }
  }
  const double angle = aStartAngle + t * deltaAngle;
  double x = aX + xRadius * jsmath::cos(angle);
  double y = aY + yRadius * jsmath::sin(angle);
  if (aRotation != 0) {
    const double cos = jsmath::cos(aRotation);
    const double sin = jsmath::sin(aRotation);
    const double tx = x - aX;
    const double ty = y - aY;
    // (rotated about the centre)
    x = tx * cos - ty * sin + aX;
    y = tx * sin + ty * cos + aY;
  }
  return Vector2(x, y);
}
Curve2Ptr EllipseCurve::clone() const {
  auto c = std::make_shared<EllipseCurve>(*this);
  c->copyBase(*this);
  return c;
}
ArcCurve::ArcCurve(double aX_, double aY_, double aRadius, double aStartAngle_, double aEndAngle_, bool aClockwise_) : EllipseCurve(aX_, aY_, aRadius, aRadius, aStartAngle_, aEndAngle_, aClockwise_) { type = "ArcCurve"; }
Curve2Ptr ArcCurve::clone() const {
  auto c = std::make_shared<ArcCurve>(*this);
  c->copyBase(*this);
  return c;
}

LineCurve::LineCurve(Vector2 v1_, Vector2 v2_) : v1(v1_), v2(v2_) { type = "LineCurve"; }
Vector2 LineCurve::getPoint(double t) {
  Vector2 point;
  if (t == 1) {
    point.copy(v2);
  } else {
    point.copy(v2).sub(v1);
    point.multiplyScalar(t).add(v1);
  }
  return point;
}
Vector2 LineCurve::getTangent(double) { return Vector2().subVectors(v2, v1).normalize(); }
LineCurve3::LineCurve3(Vector3 v1_, Vector3 v2_) : v1(v1_), v2(v2_) { type = "LineCurve3"; }
Vector3 LineCurve3::getPoint(double t) {
  Vector3 point;
  if (t == 1) {
    point.copy(v2);
  } else {
    point.copy(v2).sub(v1);
    point.multiplyScalar(t).add(v1);
  }
  return point;
}
Vector3 LineCurve3::getTangent(double) { return Vector3().subVectors(v2, v1).normalize(); }

QuadraticBezierCurve::QuadraticBezierCurve(Vector2 a, Vector2 b, Vector2 c) : v0(a), v1(b), v2(c) { type = "QuadraticBezierCurve"; }
Vector2 QuadraticBezierCurve::getPoint(double t) {
  const double x = interpolations::QuadraticBezier(t, v0.x, v1.x, v2.x);
  const double y = interpolations::QuadraticBezier(t, v0.y, v1.y, v2.y);
  return Vector2(x, y);
}
QuadraticBezierCurve3::QuadraticBezierCurve3(Vector3 a, Vector3 b, Vector3 c) : v0(a), v1(b), v2(c) { type = "QuadraticBezierCurve3"; }
Vector3 QuadraticBezierCurve3::getPoint(double t) {
  const double x = interpolations::QuadraticBezier(t, v0.x, v1.x, v2.x);
  const double y = interpolations::QuadraticBezier(t, v0.y, v1.y, v2.y);
  const double z = interpolations::QuadraticBezier(t, v0.z, v1.z, v2.z);
  return Vector3(x, y, z);
}
CubicBezierCurve::CubicBezierCurve(Vector2 a, Vector2 b, Vector2 c, Vector2 d) : v0(a), v1(b), v2(c), v3(d) { type = "CubicBezierCurve"; }
Vector2 CubicBezierCurve::getPoint(double t) {
  const double x = interpolations::CubicBezier(t, v0.x, v1.x, v2.x, v3.x);
  const double y = interpolations::CubicBezier(t, v0.y, v1.y, v2.y, v3.y);
  return Vector2(x, y);
}
CubicBezierCurve3::CubicBezierCurve3(Vector3 a, Vector3 b, Vector3 c, Vector3 d) : v0(a), v1(b), v2(c), v3(d) { type = "CubicBezierCurve3"; }
Vector3 CubicBezierCurve3::getPoint(double t) {
  const double x = interpolations::CubicBezier(t, v0.x, v1.x, v2.x, v3.x);
  const double y = interpolations::CubicBezier(t, v0.y, v1.y, v2.y, v3.y);
  const double z = interpolations::CubicBezier(t, v0.z, v1.z, v2.z, v3.z);
  return Vector3(x, y, z);
}

SplineCurve::SplineCurve(std::vector<Vector2> points_) : points(std::move(points_)) { type = "SplineCurve"; }
Vector2 SplineCurve::getPoint(double t) {
  const int n = static_cast<int>(points.size());
  const double p = (n - 1) * t;
  const double fl = std::floor(p);
  const int intPoint = static_cast<int>(fl);
  const double weight = p - fl;
  const Vector2& p0 = points[intPoint == 0 ? intPoint : intPoint - 1];
  const Vector2& p1 = points[intPoint];
  const Vector2& p2 = points[intPoint > n - 2 ? n - 1 : intPoint + 1];
  const Vector2& p3 = points[intPoint > n - 3 ? n - 1 : intPoint + 2];
  const double x = interpolations::CatmullRom(weight, p0.x, p1.x, p2.x, p3.x);
  const double y = interpolations::CatmullRom(weight, p0.y, p1.y, p2.y, p3.y);
  return Vector2(x, y);
}

namespace {
// (a cubic p(s) = c0 + c1*s + c2*s^2 + c3*s^3 with p(0) = x0, p(1) = x1, p'(0) = t0, p'(1) = t1)
struct CubicPoly {
  double c0 = 0, c1 = 0, c2 = 0, c3 = 0;
  void init(double x0, double x1, double t0, double t1) {
    c0 = x0;
    c1 = t0;
    c2 = -3 * x0 + 3 * x1 - 2 * t0 - t1;
    c3 = 2 * x0 - 2 * x1 + t0 + t1;
  }
  void initCatmullRom(double x0, double x1, double x2, double x3, double tension) { init(x1, x2, tension * (x2 - x0), tension * (x3 - x1)); }
  void initNonuniformCatmullRom(double x0, double x1, double x2, double x3, double dt0, double dt1, double dt2) {
    // (tangents parameterized in [t1, t2])
    double t1 = (x1 - x0) / dt0 - (x2 - x0) / (dt0 + dt1) + (x2 - x1) / dt1;
    double t2 = (x2 - x1) / dt1 - (x3 - x1) / (dt1 + dt2) + (x3 - x2) / dt2;
    // (rescaled for [0, 1])
    t1 *= dt1;
    t2 *= dt1;
    init(x1, x2, t1, t2);
  }
  double calc(double t) const {
    const double t2 = t * t;
    const double t3 = t2 * t;
    return c0 + c1 * t + c2 * t2 + c3 * t3;
  }
};
}  // namespace

CatmullRomCurve3::CatmullRomCurve3(std::vector<Vector3> points_, bool closed_, CatmullRomCurveType curveType_, double tension_) : points(std::move(points_)), closed(closed_), curveType(curveType_), tension(tension_) { type = "CatmullRomCurve3"; }
Vector3 CatmullRomCurve3::getPoint(double t) {
  // (the TS's px, py, pz persist between calls; every path through here sets them first, so locals do)
  CubicPoly px, py, pz;
  Vector3 tmp;
  const int l = static_cast<int>(points.size());
  const double p = (l - (closed ? 0 : 1)) * t;
  const double fl = std::floor(p);
  int intPoint = static_cast<int>(fl);
  double weight = p - fl;
  if (closed) {
    intPoint += intPoint > 0 ? 0 : (static_cast<int>(std::floor(std::fabs(static_cast<double>(intPoint)) / l)) + 1) * l;
  } else if (weight == 0 && intPoint == l - 1) {
    intPoint = l - 2;
    weight = 1;
  }
  // (four points: p1 and p2 below)
  Vector3 p0, p3;
  if (closed || intPoint > 0) {
    p0 = points[(intPoint - 1) % l];
  } else {
    // (the first point extrapolated)
    tmp.subVectors(points[0], points[1]).add(points[0]);
    p0 = tmp;
  }
  const Vector3& p1 = points[intPoint % l];
  const Vector3& p2 = points[(intPoint + 1) % l];
  if (closed || intPoint + 2 < l) {
    p3 = points[(intPoint + 2) % l];
  } else {
    // (the last point extrapolated)
    tmp.subVectors(points[l - 1], points[l - 2]).add(points[l - 1]);
    p3 = tmp;
  }
  if (curveType == CatmullRomCurveType::centripetal || curveType == CatmullRomCurveType::chordal) {
    // (centripetal or chordal Catmull-Rom)
    const double pow = curveType == CatmullRomCurveType::chordal ? 0.5 : 0.25;
    double dt0 = jsmath::pow(p0.distanceToSquared(p1), pow);
    double dt1 = jsmath::pow(p1.distanceToSquared(p2), pow);
    double dt2 = jsmath::pow(p2.distanceToSquared(p3), pow);
    // (safety check for repeated points)
    if (dt1 < 1e-4) dt1 = 1.0;
    if (dt0 < 1e-4) dt0 = dt1;
    if (dt2 < 1e-4) dt2 = dt1;
    px.initNonuniformCatmullRom(p0.x, p1.x, p2.x, p3.x, dt0, dt1, dt2);
    py.initNonuniformCatmullRom(p0.y, p1.y, p2.y, p3.y, dt0, dt1, dt2);
    pz.initNonuniformCatmullRom(p0.z, p1.z, p2.z, p3.z, dt0, dt1, dt2);
  } else {
    px.initCatmullRom(p0.x, p1.x, p2.x, p3.x, tension);
    py.initCatmullRom(p0.y, p1.y, p2.y, p3.y, tension);
    pz.initCatmullRom(p0.z, p1.z, p2.z, p3.z, tension);
  }
  return Vector3(px.calc(weight), py.calc(weight), pz.calc(weight));
}

#define KEEL_LIT_CLONE(Class, Ptr)            \
  Ptr Class::clone() const {                  \
    auto c = std::make_shared<Class>(*this);  \
    c->copyBase(*this);                       \
    return c;                                 \
  }
KEEL_LIT_CLONE(LineCurve, Curve2Ptr)
KEEL_LIT_CLONE(LineCurve3, Curve3Ptr)
KEEL_LIT_CLONE(QuadraticBezierCurve, Curve2Ptr)
KEEL_LIT_CLONE(QuadraticBezierCurve3, Curve3Ptr)
KEEL_LIT_CLONE(CubicBezierCurve, Curve2Ptr)
KEEL_LIT_CLONE(CubicBezierCurve3, Curve3Ptr)
KEEL_LIT_CLONE(SplineCurve, Curve2Ptr)
KEEL_LIT_CLONE(CatmullRomCurve3, Curve3Ptr)

template <class V>
CurvePath<V>::CurvePath() {
  this->type = "CurvePath";
}
template <class V>
CurvePath<V>& CurvePath<V>::closePath() {
  const V startPoint = curves[0]->getPoint(0);
  const V endPoint = curves[curves.size() - 1]->getPoint(1);
  if (!startPoint.equals(endPoint)) {
    if constexpr (std::is_same_v<V, Vector2>) {
      curves.push_back(std::make_shared<LineCurve>(endPoint, startPoint));
    } else {
      curves.push_back(std::make_shared<LineCurve3>(endPoint, startPoint));
    }
  }
  return *this;
}
template <class V>
V CurvePath<V>::getPoint(double t) {
  // (the curve that holds distance t * length, and the point at the matching fraction of its own arc length)
  const double d = t * getLength();
  const std::vector<double>& curveLengths = getCurveLengths();
  std::size_t i = 0;
  while (i < curveLengths.size()) {
    if (curveLengths[i] >= d) {
      const double diff = curveLengths[i] - d;
      Curve<V>& curve = *curves[i];
      const double segmentLength = curve.getLength();
      const double u = segmentLength == 0 ? 0 : 1 - diff / segmentLength;
      return curve.getPointAt(u);
    }
    i++;
  }
  throw std::out_of_range("CurvePath.getPoint: past the end of the path");
}
template <class V>
double CurvePath<V>::getLength() {
  const std::vector<double>& lens = getCurveLengths();
  return lens.empty() ? kNaN : lens[lens.size() - 1];
}
template <class V>
void CurvePath<V>::updateArcLengths() {
  // (the cached lengths are recomputed)
  this->needsUpdate = true;
  cacheLengths_.reset();
  getCurveLengths();
}
template <class V>
const std::vector<double>& CurvePath<V>::getCurveLengths() {
  // (not getLengths, which the u-to-t mapping uses)
  if (cacheLengths_ && cacheLengths_->size() == curves.size()) return *cacheLengths_;
  std::vector<double> lengths;
  double sums = 0;
  for (const auto& curve : curves) {
    sums += curve->getLength();
    lengths.push_back(sums);
  }
  cacheLengths_ = std::move(lengths);
  return *cacheLengths_;
}
template <class V>
std::vector<V> CurvePath<V>::getSpacedPoints(int divisions) {
  if (divisions < 0) divisions = 40;
  std::vector<V> points;
  for (int i = 0; i <= divisions; i++) points.push_back(getPoint(static_cast<double>(i) / divisions));
  if (autoClose) points.push_back(points[0]);
  return points;
}
template <class V>
std::vector<V> CurvePath<V>::getPoints(int divisions) {
  if (divisions < 0) divisions = 12;
  std::vector<V> points;
  std::optional<V> last;
  for (const auto& curve : curves) {
    const int resolution = curve->resolution(divisions);
    const std::vector<V> pts = curve->getPoints(resolution);
    for (const V& point : pts) {
      // (no consecutive duplicates)
      if (last && last->equals(point)) continue;
      points.push_back(point);
      last = point;
    }
  }
  if (autoClose && points.size() > 1 && !points[points.size() - 1].equals(points[0])) points.push_back(points[0]);
  return points;
}
template <class V>
std::shared_ptr<Curve<V>> CurvePath<V>::clone() const {
  auto c = std::make_shared<CurvePath<V>>();
  c->copyPath(*this);
  return c;
}
template <class V>
CurvePath<V>& CurvePath<V>::copyPath(const CurvePath& source) {
  this->copyBase(source);
  curves.clear();
  for (const auto& curve : source.curves) curves.push_back(curve->clone());
  autoClose = source.autoClose;
  return *this;
}
template class CurvePath<Vector2>;
template class CurvePath<Vector3>;

Path::Path() { type = "Path"; }
Path::Path(std::span<const Vector2> points) : Path() {
  if (!points.empty()) setFromPoints(points);
}
Path& Path::setFromPoints(std::span<const Vector2> points) {
  moveTo(points[0].x, points[0].y);
  for (std::size_t i = 1, l = points.size(); i < l; i++) lineTo(points[i].x, points[i].y);
  return *this;
}
Path& Path::moveTo(double x, double y) {
  // (copied, not referenced)
  currentPoint.set(x, y);
  return *this;
}
Path& Path::lineTo(double x, double y) {
  curves.push_back(std::make_shared<LineCurve>(currentPoint.clone(), Vector2(x, y)));
  currentPoint.set(x, y);
  return *this;
}
Path& Path::quadraticCurveTo(double aCPx, double aCPy, double aX, double aY) {
  curves.push_back(std::make_shared<QuadraticBezierCurve>(currentPoint.clone(), Vector2(aCPx, aCPy), Vector2(aX, aY)));
  currentPoint.set(aX, aY);
  return *this;
}
Path& Path::bezierCurveTo(double aCP1x, double aCP1y, double aCP2x, double aCP2y, double aX, double aY) {
  curves.push_back(std::make_shared<CubicBezierCurve>(currentPoint.clone(), Vector2(aCP1x, aCP1y), Vector2(aCP2x, aCP2y), Vector2(aX, aY)));
  currentPoint.set(aX, aY);
  return *this;
}
Path& Path::splineThru(std::span<const Vector2> pts) {
  std::vector<Vector2> npts{currentPoint.clone()};
  npts.insert(npts.end(), pts.begin(), pts.end());
  curves.push_back(std::make_shared<SplineCurve>(std::move(npts)));
  currentPoint.copy(pts[pts.size() - 1]);
  return *this;
}
Path& Path::arc(double aX, double aY, double aRadius, double aStartAngle, double aEndAngle, bool aClockwise) {
  const double x0 = currentPoint.x;
  const double y0 = currentPoint.y;
  absarc(aX + x0, aY + y0, aRadius, aStartAngle, aEndAngle, aClockwise);
  return *this;
}
Path& Path::absarc(double aX, double aY, double aRadius, double aStartAngle, double aEndAngle, bool aClockwise) {
  absellipse(aX, aY, aRadius, aRadius, aStartAngle, aEndAngle, aClockwise);
  return *this;
}
Path& Path::ellipse(double aX, double aY, double xRadius, double yRadius, double aStartAngle, double aEndAngle, bool aClockwise, double aRotation) {
  const double x0 = currentPoint.x;
  const double y0 = currentPoint.y;
  absellipse(aX + x0, aY + y0, xRadius, yRadius, aStartAngle, aEndAngle, aClockwise, aRotation);
  return *this;
}
Path& Path::absellipse(double aX, double aY, double xRadius, double yRadius, double aStartAngle, double aEndAngle, bool aClockwise, double aRotation) {
  auto curve = std::make_shared<EllipseCurve>(aX, aY, xRadius, yRadius, aStartAngle, aEndAngle, aClockwise, aRotation);
  if (!curves.empty()) {
    // (joined to the previous curve by a line, if it doesn't start there)
    const Vector2 firstPoint = curve->getPoint(0);
    if (!firstPoint.equals(currentPoint)) lineTo(firstPoint.x, firstPoint.y);
  }
  curves.push_back(curve);
  const Vector2 lastPoint = curve->getPoint(1);
  currentPoint.copy(lastPoint);
  return *this;
}
Curve2Ptr Path::clone() const {
  auto c = std::make_shared<Path>();
  c->copyPath(*this);
  c->currentPoint.copy(currentPoint);
  return c;
}

Shape::Shape() : uuid(generateUUID()) { type = "Shape"; }
// (in the TS the outline goes in before the uuid is drawn; neither draws from the other)
Shape::Shape(std::span<const Vector2> points) : Shape() {
  if (!points.empty()) setFromPoints(points);
}
std::vector<std::vector<Vector2>> Shape::getPointsHoles(int divisions) {
  std::vector<std::vector<Vector2>> holesPts;
  for (const PathPtr& hole : holes) holesPts.push_back(hole->getPoints(divisions));
  return holesPts;
}
ShapePoints Shape::extractPoints(int divisions) {
  ShapePoints r;
  r.shape = getPoints(divisions);
  r.holes = getPointsHoles(divisions);
  return r;
}
Curve2Ptr Shape::clone() const {
  auto c = std::make_shared<Shape>();
  c->copyPath(*this);
  c->currentPoint.copy(currentPoint);
  for (const PathPtr& hole : holes) c->holes.push_back(std::static_pointer_cast<Path>(hole->clone()));
  return c;
}

}  // namespace keel::lit
