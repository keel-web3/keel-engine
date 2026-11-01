// Plane, ported from packages/lit/src/math/Plane.ts: three.js r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Vector3 _vector1;
static thread_local Vector3 _vector2;
static thread_local Matrix3 _normalMatrix;

Plane& Plane::set(const Vector3& normal, double constant) {
  this->normal.copy(normal);
  this->constant = constant;

  return *this;
}

Plane& Plane::setComponents(double x, double y, double z, double w) {
  this->normal.set(x, y, z);
  this->constant = w;

  return *this;
}

Plane& Plane::setFromNormalAndCoplanarPoint(const Vector3& normal, const Vector3& point) {
  this->normal.copy(normal);
  this->constant = - point.dot(this->normal);

  return *this;
}

Plane& Plane::setFromCoplanarPoints(const Vector3& a, const Vector3& b, const Vector3& c) {
  // (counter-clockwise winding faces the normal)
  auto normal = _vector1.subVectors(c, b).cross(_vector2.subVectors(a, b)).normalize();

  this->setFromNormalAndCoplanarPoint(normal, a);

  return *this;
}

Plane& Plane::copy(const Plane& plane) {
  this->normal.copy(plane.normal);
  this->constant = plane.constant;

  return *this;
}

Plane& Plane::normalize() {
  const double inverseNormalLength = 1.0 / this->normal.length();
  this->normal.multiplyScalar(inverseNormalLength);
  this->constant *= inverseNormalLength;

  return *this;
}

Plane& Plane::negate() {
  this->constant *= - 1.0;
  this->normal.negate();

  return *this;
}

double Plane::distanceToPoint(const Vector3& point) const {
  return this->normal.dot(point) + this->constant;
}

double Plane::distanceToSphere(const Sphere& sphere) const {
  return this->distanceToPoint(sphere.center) - sphere.radius;
}

Vector3& Plane::projectPoint(const Vector3& point, Vector3& target) const {
  return target.copy(point).addScaledVector(this->normal, - this->distanceToPoint(point));
}

Vector3* Plane::intersectLine(const Line3& line, Vector3& target) const {
  auto& direction = line.delta(_vector1);

  const double denominator = this->normal.dot(direction);

  if (denominator == 0.0) {
    // (the line lies in the plane)
    if (this->distanceToPoint(line.start) == 0.0) {
      return &target.copy(line.start);
    }

    // (r180 notes that the unsolvable case returns null too)
    return nullptr;
  }

  const double t = - (line.start.dot(this->normal) + this->constant) / denominator;

  if (t < 0.0 || t > 1.0) {
    return nullptr;
  }

  return &target.copy(line.start).addScaledVector(direction, t);
}

bool Plane::intersectsLine(const Line3& line) const {
  // (the ends either side of the plane)
  const double startSign = this->distanceToPoint(line.start);
  const double endSign = this->distanceToPoint(line.end);

  return (startSign < 0.0 && endSign > 0.0) || (endSign < 0.0 && startSign > 0.0);
}

bool Plane::intersectsBox(const Box3& box) const {
  return box.intersectsPlane(*this);
}

bool Plane::intersectsSphere(const Sphere& sphere) const {
  return sphere.intersectsPlane(*this);
}

Vector3& Plane::coplanarPoint(Vector3& target) const {
  return target.copy(this->normal).multiplyScalar(- this->constant);
}

Plane& Plane::applyMatrix4(const Matrix4& matrix, const Matrix3* optionalNormalMatrix) {
  // (pass the normal matrix when you have it: it saves an inversion)
  const Matrix3& normalMatrix = optionalNormalMatrix ? *optionalNormalMatrix : _normalMatrix.getNormalMatrix(matrix);

  auto& referencePoint = this->coplanarPoint(_vector1).applyMatrix4(matrix);

  auto& normal = this->normal.applyMatrix3(normalMatrix).normalize();

  this->constant = - referencePoint.dot(normal);

  return *this;
}

Plane& Plane::translate(const Vector3& offset) {
  this->constant -= offset.dot(this->normal);

  return *this;
}

bool Plane::equals(const Plane& plane) const {
  return plane.normal.equals(this->normal) && (plane.constant == this->constant);
}

Plane Plane::clone() const {
  return Plane().copy(*this);
}

}  // namespace keel::lit
