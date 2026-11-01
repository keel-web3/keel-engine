// Sphere, ported from packages/lit/src/math/Sphere.ts: three.js r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Box3 _box;
static thread_local Vector3 _v1;
static thread_local Vector3 _v2;

Sphere& Sphere::set(const Vector3& center, double radius) {
  this->center.copy(center);
  this->radius = radius;

  return *this;
}

Sphere& Sphere::setFromPoints(std::span<const Vector3> points, const Vector3* optionalCenter) {
  auto& center = this->center;

  if (optionalCenter != nullptr) {
    center.copy(*optionalCenter);
  } else {
    _box.setFromPoints(points).getCenter(center);
  }

  double maxRadiusSq = 0.0;

  for (int i = 0, il = static_cast<int>(points.size()); i < il; i++) {
    maxRadiusSq = js::max(maxRadiusSq, center.distanceToSquared(points[i]));
  }

  this->radius = std::sqrt(maxRadiusSq);

  return *this;
}

Sphere& Sphere::copy(const Sphere& sphere) {
  this->center.copy(sphere.center);
  this->radius = sphere.radius;

  return *this;
}

bool Sphere::isEmpty() const {
  return (this->radius < 0.0);
}

Sphere& Sphere::makeEmpty() {
  this->center.set(0.0, 0.0, 0.0);
  this->radius = - 1.0;

  return *this;
}

bool Sphere::containsPoint(const Vector3& point) const {
  return (point.distanceToSquared(this->center) <= (this->radius * this->radius));
}

double Sphere::distanceToPoint(const Vector3& point) const {
  return (point.distanceTo(this->center) - this->radius);
}

bool Sphere::intersectsSphere(const Sphere& sphere) const {
  const double radiusSum = this->radius + sphere.radius;

  return sphere.center.distanceToSquared(this->center) <= (radiusSum * radiusSum);
}

bool Sphere::intersectsBox(const Box3& box) const {
  return box.intersectsSphere(*this);
}

bool Sphere::intersectsPlane(const Plane& plane) const {
  return std::fabs(plane.distanceToPoint(this->center)) <= this->radius;
}

Vector3& Sphere::clampPoint(const Vector3& point, Vector3& target) const {
  const double deltaLengthSq = this->center.distanceToSquared(point);

  target.copy(point);

  if (deltaLengthSq > (this->radius * this->radius)) {
    target.sub(this->center).normalize();
    target.multiplyScalar(this->radius).add(this->center);
  }

  return target;
}

Box3& Sphere::getBoundingBox(Box3& target) const {
  if (this->isEmpty()) {
    // (empty sphere, empty box)
    target.makeEmpty();
    return target;
  }

  target.set(this->center, this->center);
  target.expandByScalar(this->radius);

  return target;
}

Sphere& Sphere::applyMatrix4(const Matrix4& matrix) {
  this->center.applyMatrix4(matrix);
  this->radius = this->radius * matrix.getMaxScaleOnAxis();

  return *this;
}

Sphere& Sphere::translate(const Vector3& offset) {
  this->center.add(offset);

  return *this;
}

Sphere& Sphere::expandByPoint(const Vector3& point) {
  if (this->isEmpty()) {
    this->center.copy(point);

    this->radius = 0.0;

    return *this;
  }

  _v1.subVectors(point, this->center);

  auto lengthSq = _v1.lengthSq();

  if (lengthSq > (this->radius * this->radius)) {
    // (grow just enough: half the overshoot on the radius, the centre moved the other half)
    const double length = std::sqrt(lengthSq);

    const double delta = (length - this->radius) * 0.5;

    this->center.addScaledVector(_v1, delta / length);

    this->radius += delta;
  }

  return *this;
}

Sphere& Sphere::union_(const Sphere& sphere) {
  if (sphere.isEmpty()) {
    return *this;
  }

  if (this->isEmpty()) {
    this->copy(sphere);

    return *this;
  }

  if (this->center.equals(sphere.center) == true) {
    this->radius = js::max(this->radius, sphere.radius);
  } else {
    // (the two far points of the other sphere along the line between centres)
    _v2.subVectors(sphere.center, this->center).setLength(sphere.radius);

    this->expandByPoint(_v1.copy(sphere.center).add(_v2));

    this->expandByPoint(_v1.copy(sphere.center).sub(_v2));
  }

  return *this;
}

bool Sphere::equals(const Sphere& sphere) const {
  return sphere.center.equals(this->center) && (sphere.radius == this->radius);
}

Sphere Sphere::clone() const {
  return Sphere().copy(*this);
}

}  // namespace keel::lit
