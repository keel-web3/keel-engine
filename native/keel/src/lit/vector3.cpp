// Vector3, ported from packages/lit/src/math/Vector3.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include <stdexcept>
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Vector3 _vector;
static thread_local Quaternion _quaternion;

Vector3& Vector3::set(double x, double y, double z) {

  this->x = x;
  this->y = y;
  this->z = z;

  return *this;
}

Vector3& Vector3::setScalar(double scalar) {
  this->x = scalar;
  this->y = scalar;
  this->z = scalar;
  return *this;
}

Vector3& Vector3::setX(double x) {
  this->x = x;
  return *this;
}

Vector3& Vector3::setY(double y) {
  this->y = y;
  return *this;
}

Vector3& Vector3::setZ(double z) {
  this->z = z;
  return *this;
}

Vector3& Vector3::setComponent(int index, double value) {
  switch (index) {
    case 0: this->x = value; break;
    case 1: this->y = value; break;
    case 2: this->z = value; break;
    default: throw std::runtime_error("index is out of range");
  }
  return *this;
}

double Vector3::getComponent(int index) const {
  switch (index) {
    case 0: return this->x;
    case 1: return this->y;
    case 2: return this->z;
    default: throw std::runtime_error("index is out of range");
  }
}

Vector3 Vector3::clone() const {
  return Vector3(this->x, this->y, this->z);
}

Vector3& Vector3::copy(const Vector3& v) {
  this->x = v.x;
  this->y = v.y;
  this->z = v.z;
  return *this;
}

Vector3& Vector3::add(const Vector3& v) {
  this->x += v.x;
  this->y += v.y;
  this->z += v.z;
  return *this;
}

Vector3& Vector3::addScalar(double s) {
  this->x += s;
  this->y += s;
  this->z += s;
  return *this;
}

Vector3& Vector3::addVectors(const Vector3& a, const Vector3& b) {
  this->x = a.x + b.x;
  this->y = a.y + b.y;
  this->z = a.z + b.z;
  return *this;
}

Vector3& Vector3::addScaledVector(const Vector3& v, double s) {
  this->x += v.x * s;
  this->y += v.y * s;
  this->z += v.z * s;
  return *this;
}

Vector3& Vector3::sub(const Vector3& v) {
  this->x -= v.x;
  this->y -= v.y;
  this->z -= v.z;
  return *this;
}

Vector3& Vector3::subScalar(double s) {
  this->x -= s;
  this->y -= s;
  this->z -= s;
  return *this;
}

Vector3& Vector3::subVectors(const Vector3& a, const Vector3& b) {
  this->x = a.x - b.x;
  this->y = a.y - b.y;
  this->z = a.z - b.z;
  return *this;
}

Vector3& Vector3::multiply(const Vector3& v) {
  this->x *= v.x;
  this->y *= v.y;
  this->z *= v.z;
  return *this;
}

Vector3& Vector3::multiplyScalar(double scalar) {
  this->x *= scalar;
  this->y *= scalar;
  this->z *= scalar;
  return *this;
}

Vector3& Vector3::multiplyVectors(const Vector3& a, const Vector3& b) {
  this->x = a.x * b.x;
  this->y = a.y * b.y;
  this->z = a.z * b.z;
  return *this;
}

Vector3& Vector3::applyEuler(const Euler& euler) {
  return this->applyQuaternion(_quaternion.setFromEuler(euler));
}

Vector3& Vector3::applyAxisAngle(const Vector3& axis, double angle) {
  return this->applyQuaternion(_quaternion.setFromAxisAngle(axis, angle));
}

Vector3& Vector3::applyMatrix3(const Matrix3& m) {
  const double x = this->x, y = this->y, z = this->z;
  auto& e = m.elements;

  this->x = e[0] * x + e[3] * y + e[6] * z;
  this->y = e[1] * x + e[4] * y + e[7] * z;
  this->z = e[2] * x + e[5] * y + e[8] * z;

  return *this;
}

Vector3& Vector3::applyNormalMatrix(const Matrix3& m) {
  return this->applyMatrix3(m).normalize();
}

Vector3& Vector3::applyMatrix4(const Matrix4& m) {
  const double x = this->x, y = this->y, z = this->z;
  auto& e = m.elements;

  const double w = 1.0 / (e[3] * x + e[7] * y + e[11] * z + e[15]);

  this->x = (e[0] * x + e[4] * y + e[8] * z + e[12]) * w;
  this->y = (e[1] * x + e[5] * y + e[9] * z + e[13]) * w;
  this->z = (e[2] * x + e[6] * y + e[10] * z + e[14]) * w;

  return *this;
}

Vector3& Vector3::applyQuaternion(const Quaternion& q) {
  // (the quaternion-vector product, done as t = 2q x v; v' = v + w t + q x t)
  const double vx = this->x, vy = this->y, vz = this->z;
  const double qx = q._x, qy = q._y, qz = q._z, qw = q._w;

  const double tx = 2.0 * (qy * vz - qz * vy);
  const double ty = 2.0 * (qz * vx - qx * vz);
  const double tz = 2.0 * (qx * vy - qy * vx);

  this->x = vx + qw * tx + qy * tz - qz * ty;
  this->y = vy + qw * ty + qz * tx - qx * tz;
  this->z = vz + qw * tz + qx * ty - qy * tx;

  return *this;
}

Vector3& Vector3::transformDirection(const Matrix4& m) {
  // (the upper 3x3 only, then normalized: m is taken to be affine)
  const double x = this->x, y = this->y, z = this->z;
  auto& e = m.elements;

  this->x = e[0] * x + e[4] * y + e[8] * z;
  this->y = e[1] * x + e[5] * y + e[9] * z;
  this->z = e[2] * x + e[6] * y + e[10] * z;

  return this->normalize();
}

Vector3& Vector3::divide(const Vector3& v) {
  this->x /= v.x;
  this->y /= v.y;
  this->z /= v.z;
  return *this;
}

Vector3& Vector3::divideScalar(double scalar) {
  return this->multiplyScalar(1.0 / scalar);
}

Vector3& Vector3::min(const Vector3& v) {
  this->x = js::min(this->x, v.x);
  this->y = js::min(this->y, v.y);
  this->z = js::min(this->z, v.z);
  return *this;
}

Vector3& Vector3::max(const Vector3& v) {
  this->x = js::max(this->x, v.x);
  this->y = js::max(this->y, v.y);
  this->z = js::max(this->z, v.z);
  return *this;
}

Vector3& Vector3::clamp(const Vector3& min, const Vector3& max) {
  // (assumes min < max, componentwise)
  this->x = lit::clamp(this->x, min.x, max.x);
  this->y = lit::clamp(this->y, min.y, max.y);
  this->z = lit::clamp(this->z, min.z, max.z);
  return *this;
}

Vector3& Vector3::clampScalar(double minVal, double maxVal) {
  this->x = lit::clamp(this->x, minVal, maxVal);
  this->y = lit::clamp(this->y, minVal, maxVal);
  this->z = lit::clamp(this->z, minVal, maxVal);
  return *this;
}

Vector3& Vector3::clampLength(double min, double max) {
  const double length = this->length();
  return this->divideScalar(or1(length)).multiplyScalar(lit::clamp(length, min, max));
}

Vector3& Vector3::floor() {
  this->x = std::floor(this->x);
  this->y = std::floor(this->y);
  this->z = std::floor(this->z);
  return *this;
}

Vector3& Vector3::ceil() {
  this->x = std::ceil(this->x);
  this->y = std::ceil(this->y);
  this->z = std::ceil(this->z);
  return *this;
}

Vector3& Vector3::round() {
  this->x = jsmath::round(this->x);
  this->y = jsmath::round(this->y);
  this->z = jsmath::round(this->z);
  return *this;
}

Vector3& Vector3::roundToZero() {
  this->x = std::trunc(this->x);
  this->y = std::trunc(this->y);
  this->z = std::trunc(this->z);
  return *this;
}

Vector3& Vector3::negate() {
  this->x = -this->x;
  this->y = -this->y;
  this->z = -this->z;
  return *this;
}

double Vector3::dot(const Vector3& v) const {
  return this->x * v.x + this->y * v.y + this->z * v.z;
}

double Vector3::lengthSq() const {
  return this->x * this->x + this->y * this->y + this->z * this->z;
}

double Vector3::length() const {
  return std::sqrt(this->x * this->x + this->y * this->y + this->z * this->z);
}

double Vector3::manhattanLength() const {
  return std::fabs(this->x) + std::fabs(this->y) + std::fabs(this->z);
}

Vector3& Vector3::normalize() {
  return this->divideScalar(or1(this->length()));
}

Vector3& Vector3::setLength(double length) {
  return this->normalize().multiplyScalar(length);
}

Vector3& Vector3::lerp(const Vector3& v, double alpha) {
  this->x += (v.x - this->x) * alpha;
  this->y += (v.y - this->y) * alpha;
  this->z += (v.z - this->z) * alpha;
  return *this;
}

Vector3& Vector3::lerpVectors(const Vector3& v1, const Vector3& v2, double alpha) {
  this->x = v1.x + (v2.x - v1.x) * alpha;
  this->y = v1.y + (v2.y - v1.y) * alpha;
  this->z = v1.z + (v2.z - v1.z) * alpha;
  return *this;
}

Vector3& Vector3::cross(const Vector3& v) {
  return this->crossVectors(*this, v);
}

Vector3& Vector3::crossVectors(const Vector3& a, const Vector3& b) {
  const double ax = a.x, ay = a.y, az = a.z;
  const double bx = b.x, by = b.y, bz = b.z;

  this->x = ay * bz - az * by;
  this->y = az * bx - ax * bz;
  this->z = ax * by - ay * bx;

  return *this;
}

Vector3& Vector3::projectOnVector(const Vector3& v) {
  const double denominator = v.lengthSq();

  if (denominator == 0.0) return this->set(0.0, 0.0, 0.0);

  const double scalar = v.dot(*this) / denominator;

  return this->copy(v).multiplyScalar(scalar);
}

Vector3& Vector3::projectOnPlane(const Vector3& planeNormal) {
  _vector.copy(*this).projectOnVector(planeNormal);
  return this->sub(_vector);
}

Vector3& Vector3::reflect(const Vector3& normal) {
  // (normal is taken to be unit length)
  return this->sub(_vector.copy(normal).multiplyScalar(2.0 * this->dot(normal)));
}

double Vector3::angleTo(const Vector3& v) const {
  const double denominator = std::sqrt(this->lengthSq() * v.lengthSq());

  if (denominator == 0.0) return kPI / 2.0;

  const double theta = this->dot(v) / denominator;

  // (clamped: rounding can take it just past +-1)
  return jsmath::acos(lit::clamp(theta, -1.0, 1.0));
}

double Vector3::distanceTo(const Vector3& v) const {
  return std::sqrt(this->distanceToSquared(v));
}

double Vector3::distanceToSquared(const Vector3& v) const {
  const double dx = this->x - v.x, dy = this->y - v.y, dz = this->z - v.z;
  return dx * dx + dy * dy + dz * dz;
}

double Vector3::manhattanDistanceTo(const Vector3& v) const {
  return std::fabs(this->x - v.x) + std::fabs(this->y - v.y) + std::fabs(this->z - v.z);
}

Vector3& Vector3::setFromSpherical(const Spherical& s) {
  return this->setFromSphericalCoords(s.radius, s.phi, s.theta);
}

Vector3& Vector3::setFromSphericalCoords(double radius, double phi, double theta) {
  const double sinPhiRadius = jsmath::sin(phi) * radius;

  this->x = sinPhiRadius * jsmath::sin(theta);
  this->y = jsmath::cos(phi) * radius;
  this->z = sinPhiRadius * jsmath::cos(theta);

  return *this;
}

Vector3& Vector3::setFromCylindrical(const Cylindrical& c) {
  return this->setFromCylindricalCoords(c.radius, c.theta, c.y);
}

Vector3& Vector3::setFromCylindricalCoords(double radius, double theta, double y) {
  this->x = radius * jsmath::sin(theta);
  this->y = y;
  this->z = radius * jsmath::cos(theta);

  return *this;
}

Vector3& Vector3::setFromMatrixPosition(const Matrix4& m) {
  auto& e = m.elements;

  this->x = e[12];
  this->y = e[13];
  this->z = e[14];

  return *this;
}

Vector3& Vector3::setFromMatrixScale(const Matrix4& m) {
  const double sx = this->setFromMatrixColumn(m, 0.0).length();
  const double sy = this->setFromMatrixColumn(m, 1.0).length();
  const double sz = this->setFromMatrixColumn(m, 2.0).length();

  this->x = sx;
  this->y = sy;
  this->z = sz;

  return *this;
}

Vector3& Vector3::setFromMatrixColumn(const Matrix4& m, int index) {
  return this->fromArray(m.elements, index * 4.0);
}

Vector3& Vector3::setFromMatrix3Column(const Matrix3& m, int index) {
  return this->fromArray(m.elements, index * 3.0);
}

Vector3& Vector3::setFromEuler(const Euler& e) {
  this->x = e._x;
  this->y = e._y;
  this->z = e._z;

  return *this;
}

Vector3& Vector3::setFromColor(const Color& c) {
  this->x = c.r;
  this->y = c.g;
  this->z = c.b;

  return *this;
}

bool Vector3::equals(const Vector3& v) const {
  return v.x == this->x && v.y == this->y && v.z == this->z;
}

Vector3& Vector3::fromArray(std::span<const double> array, int offset) {
  this->x = array[offset];
  this->y = array[offset + 1];
  this->z = array[offset + 2];

  return *this;
}

Vector3& Vector3::random() {
  // (mathUtils' seeded stream, not Math.random)
  this->x = lit::random();
  this->y = lit::random();
  this->z = lit::random();

  return *this;
}

Vector3& Vector3::randomDirection() {
  // (uniform on the sphere: https://mathworld.wolfram.com/SpherePointPicking.html)
  const double theta = lit::random() * kPI * 2.0;
  const double u = lit::random() * 2.0 - 1.0;
  const double c = std::sqrt(1.0 - u * u);

  this->x = c * jsmath::cos(theta);
  this->y = u;
  this->z = c * jsmath::sin(theta);

  return *this;
}

}  // namespace keel::lit
