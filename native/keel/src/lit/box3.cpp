// Box3, ported from packages/lit/src/math/Box3.ts: three.js r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local std::array<Vector3, 8> _points;
static thread_local Vector3 _testAxis;

static bool satForAxes(std::span<const double> axes, const Vector3& v0, const Vector3& v1, const Vector3& v2, const Vector3& extents) {
  for (int i = 0, j = static_cast<int>(axes.size()) - 3; i <= j; i += 3) {
    _testAxis.fromArray(axes, i);
    // (the box's projected radius on the axis)
    const double r = extents.x * std::fabs(_testAxis.x) + extents.y * std::fabs(_testAxis.y) + extents.z * std::fabs(_testAxis.z);
    // (the triangle's projection)
    const double p0 = v0.dot(_testAxis);
    const double p1 = v1.dot(_testAxis);
    const double p2 = v2.dot(_testAxis);
    // (apart on this axis: the projections don't overlap)
    if (js::max(- js::max(p0, p1, p2), js::min(p0, p1, p2)) > r) {
      return false;
    }
  }

  return true;
}
static thread_local Vector3 _vector;
static thread_local Box3 _box;
static thread_local Vector3 _v0;
static thread_local Vector3 _v1;
static thread_local Vector3 _v2;
static thread_local Vector3 _f0;
static thread_local Vector3 _f1;
static thread_local Vector3 _f2;
static thread_local Vector3 _center;
static thread_local Vector3 _extents;
static thread_local Vector3 _triangleNormal;

Box3& Box3::set(const Vector3& min, const Vector3& max) {
  this->min.copy(min);
  this->max.copy(max);

  return *this;
}

Box3& Box3::setFromArray(std::span<const double> array) {
  this->makeEmpty();

  for (int i = 0, il = static_cast<int>(array.size()); i < il; i += 3.0) {
    this->expandByPoint(_vector.fromArray(array, i));
  }

  return *this;
}

Box3& Box3::setFromPoints(std::span<const Vector3> points) {
  this->makeEmpty();

  for (int i = 0, il = static_cast<int>(points.size()); i < il; i++) {
    this->expandByPoint(points[i]);
  }

  return *this;
}

Box3& Box3::setFromCenterAndSize(const Vector3& center, const Vector3& size) {
  auto halfSize = _vector.copy(size).multiplyScalar(0.5);

  this->min.copy(center).sub(halfSize);
  this->max.copy(center).add(halfSize);

  return *this;
}

Box3 Box3::clone() const {
  return Box3().copy(*this);
}

Box3& Box3::copy(const Box3& box) {
  this->min.copy(box.min);
  this->max.copy(box.max);

  return *this;
}

Box3& Box3::makeEmpty() {
  this->min.x = this->min.y = this->min.z = kInf;
  this->max.x = this->max.y = this->max.z = -kInf;

  return *this;
}

bool Box3::isEmpty() const {
  // (a box with min = max holds one point, and is not empty)
  return (this->max.x < this->min.x) || (this->max.y < this->min.y) || (this->max.z < this->min.z);
}

Vector3& Box3::getCenter(Vector3& target) const {
  return this->isEmpty() ? target.set(0.0, 0.0, 0.0) : target.addVectors(this->min, this->max).multiplyScalar(0.5);
}

Vector3& Box3::getSize(Vector3& target) const {
  return this->isEmpty() ? target.set(0.0, 0.0, 0.0) : target.subVectors(this->max, this->min);
}

Box3& Box3::expandByPoint(const Vector3& point) {
  this->min.min(point);
  this->max.max(point);

  return *this;
}

Box3& Box3::expandByVector(const Vector3& vector) {
  this->min.sub(vector);
  this->max.add(vector);

  return *this;
}

Box3& Box3::expandByScalar(double scalar) {
  this->min.addScalar(- scalar);
  this->max.addScalar(scalar);

  return *this;
}

bool Box3::containsPoint(const Vector3& point) const {
  return point.x >= this->min.x && point.x <= this->max.x &&
    point.y >= this->min.y && point.y <= this->max.y &&
    point.z >= this->min.z && point.z <= this->max.z;
}

bool Box3::containsBox(const Box3& box) const {
  return this->min.x <= box.min.x && box.max.x <= this->max.x &&
    this->min.y <= box.min.y && box.max.y <= this->max.y &&
    this->min.z <= box.min.z && box.max.z <= this->max.z;
}

Vector3& Box3::getParameter(const Vector3& point, Vector3& target) const {
  // (where the point sits in the box, 0 to 1 per axis)
  return target.set(
    (point.x - this->min.x) / (this->max.x - this->min.x),
    (point.y - this->min.y) / (this->max.y - this->min.y),
    (point.z - this->min.z) / (this->max.z - this->min.z)
  );
}

bool Box3::intersectsBox(const Box3& box) const {
  // (separating axes: six planes)
  return box.max.x >= this->min.x && box.min.x <= this->max.x &&
    box.max.y >= this->min.y && box.min.y <= this->max.y &&
    box.max.z >= this->min.z && box.min.z <= this->max.z;
}

bool Box3::intersectsSphere(const Sphere& sphere) const {
  // (the box point nearest the sphere's centre)
  this->clampPoint(sphere.center, _vector);

  // (inside the sphere, then they meet)
  return _vector.distanceToSquared(sphere.center) <= (sphere.radius * sphere.radius);
}

bool Box3::intersectsPlane(const Plane& plane) const {
  // (the box's nearest and farthest corners along the normal, then are they either side of the plane:
  // http://www.gamedev.net/topic/646404-box-vs-plane-collision-detection/)
  double min, max;

  if (plane.normal.x > 0.0) {
    min = plane.normal.x * this->min.x;
    max = plane.normal.x * this->max.x;
  } else {
    min = plane.normal.x * this->max.x;
    max = plane.normal.x * this->min.x;
  }

  if (plane.normal.y > 0.0) {
    min += plane.normal.y * this->min.y;
    max += plane.normal.y * this->max.y;
  } else {
    min += plane.normal.y * this->max.y;
    max += plane.normal.y * this->min.y;
  }

  if (plane.normal.z > 0.0) {
    min += plane.normal.z * this->min.z;
    max += plane.normal.z * this->max.z;
  } else {
    min += plane.normal.z * this->max.z;
    max += plane.normal.z * this->min.z;
  }

  return (min <= - plane.constant && max >= - plane.constant);
}

bool Box3::intersectsTriangle(const Triangle& triangle) const {
  if (this->isEmpty()) {
    return false;
  }

  // (the box's centre and half-extents)
  this->getCenter(_center);
  _extents.subVectors(this->max, _center);

  // (the triangle, moved so the box sits at the origin)
  _v0.subVectors(triangle.a, _center);
  _v1.subVectors(triangle.b, _center);
  _v2.subVectors(triangle.c, _center);

  // (its edges)
  _f0.subVectors(_v1, _v0);
  _f1.subVectors(_v2, _v1);
  _f2.subVectors(_v0, _v2);

  // (the nine axes from the box's axes crossed with the edges, then the box's three, then the triangle's normal)
  const std::array<double, 27> axes = {
    0.0, - _f0.z, _f0.y, 0.0, - _f1.z, _f1.y, 0.0, - _f2.z, _f2.y,
    _f0.z, 0.0, - _f0.x, _f1.z, 0.0, - _f1.x, _f2.z, 0.0, - _f2.x,
    - _f0.y, _f0.x, 0.0, - _f1.y, _f1.x, 0.0, - _f2.y, _f2.x, 0.0,
  };
  if (!satForAxes(axes, _v0, _v1, _v2, _extents)) {
    return false;
  }

  static constexpr std::array<double, 9> unitAxes = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  if (!satForAxes(unitAxes, _v0, _v1, _v2, _extents)) {
    return false;
  }

  _triangleNormal.crossVectors(_f0, _f1);
  const std::array<double, 3> normalAxis = {_triangleNormal.x, _triangleNormal.y, _triangleNormal.z};

  return satForAxes(normalAxis, _v0, _v1, _v2, _extents);
}

Vector3& Box3::clampPoint(const Vector3& point, Vector3& target) const {
  return target.copy(point).clamp(this->min, this->max);
}

double Box3::distanceToPoint(const Vector3& point) const {
  return this->clampPoint(point, _vector).distanceTo(point);
}

Sphere& Box3::getBoundingSphere(Sphere& target) const {
  if (this->isEmpty()) {
    target.makeEmpty();
  } else {
    this->getCenter(target.center);

    target.radius = this->getSize(_vector).length() * 0.5;
  }

  return target;
}

Box3& Box3::intersect(const Box3& box) {
  this->min.max(box.min);
  this->max.min(box.max);

  // (no overlap: empty, rather than inside out)
  if (this->isEmpty()) this->makeEmpty();

  return *this;
}

Box3& Box3::union_(const Box3& box) {
  this->min.min(box.min);
  this->max.max(box.max);

  return *this;
}

Box3& Box3::applyMatrix4(const Matrix4& matrix) {
  // (an empty box stays empty)
  if (this->isEmpty()) return *this;

  // (all eight corners through the matrix, then the box round them)
  _points[0].set(this->min.x, this->min.y, this->min.z).applyMatrix4(matrix); // 000
  _points[1].set(this->min.x, this->min.y, this->max.z).applyMatrix4(matrix); // 001
  _points[2].set(this->min.x, this->max.y, this->min.z).applyMatrix4(matrix); // 010
  _points[3].set(this->min.x, this->max.y, this->max.z).applyMatrix4(matrix); // 011
  _points[4].set(this->max.x, this->min.y, this->min.z).applyMatrix4(matrix); // 100
  _points[5].set(this->max.x, this->min.y, this->max.z).applyMatrix4(matrix); // 101
  _points[6].set(this->max.x, this->max.y, this->min.z).applyMatrix4(matrix); // 110
  _points[7].set(this->max.x, this->max.y, this->max.z).applyMatrix4(matrix); // 111

  this->setFromPoints(_points);

  return *this;
}

Box3& Box3::translate(const Vector3& offset) {
  this->min.add(offset);
  this->max.add(offset);

  return *this;
}

bool Box3::equals(const Box3& box) const {
  return box.min.equals(this->min) && box.max.equals(this->max);
}

}  // namespace keel::lit
