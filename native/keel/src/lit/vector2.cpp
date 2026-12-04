// Vector2, ported from packages/lit/src/math/Vector2.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include <stdexcept>
#include "keel/lit_math.hpp"

namespace keel::lit {


Vector2& Vector2::set(double x, double y) {
  this->x = x;
  this->y = y;
  return *this;
}

Vector2& Vector2::setScalar(double scalar) {
  this->x = scalar;
  this->y = scalar;
  return *this;
}

Vector2& Vector2::setX(double x) {
  this->x = x;
  return *this;
}

Vector2& Vector2::setY(double y) {
  this->y = y;
  return *this;
}

Vector2& Vector2::setComponent(int index, double value) {
  switch (index) {
    case 0: this->x = value; break;
    case 1: this->y = value; break;
    default: throw std::runtime_error("index is out of range");
  }
  return *this;
}

double Vector2::getComponent(int index) const {
  switch (index) {
    case 0: return this->x;
    case 1: return this->y;
    default: throw std::runtime_error("index is out of range");
  }
}

Vector2 Vector2::clone() const {
  return Vector2(this->x, this->y);
}

Vector2& Vector2::copy(const Vector2& v) {
  this->x = v.x;
  this->y = v.y;
  return *this;
}

Vector2& Vector2::add(const Vector2& v) {
  this->x += v.x;
  this->y += v.y;
  return *this;
}

Vector2& Vector2::addScalar(double s) {
  this->x += s;
  this->y += s;
  return *this;
}

Vector2& Vector2::addVectors(const Vector2& a, const Vector2& b) {
  this->x = a.x + b.x;
  this->y = a.y + b.y;
  return *this;
}

Vector2& Vector2::addScaledVector(const Vector2& v, double s) {
  this->x += v.x * s;
  this->y += v.y * s;
  return *this;
}

Vector2& Vector2::sub(const Vector2& v) {
  this->x -= v.x;
  this->y -= v.y;
  return *this;
}

Vector2& Vector2::subScalar(double s) {
  this->x -= s;
  this->y -= s;
  return *this;
}

Vector2& Vector2::subVectors(const Vector2& a, const Vector2& b) {
  this->x = a.x - b.x;
  this->y = a.y - b.y;
  return *this;
}

Vector2& Vector2::multiply(const Vector2& v) {
  this->x *= v.x;
  this->y *= v.y;
  return *this;
}

Vector2& Vector2::multiplyScalar(double scalar) {
  this->x *= scalar;
  this->y *= scalar;
  return *this;
}

Vector2& Vector2::divide(const Vector2& v) {
  this->x /= v.x;
  this->y /= v.y;
  return *this;
}

Vector2& Vector2::divideScalar(double scalar) {
  return this->multiplyScalar(1.0 / scalar);
}

Vector2& Vector2::applyMatrix3(const Matrix3& m) {
  const double x = this->x, y = this->y;
  auto& e = m.elements;

  this->x = e[0] * x + e[3] * y + e[6];
  this->y = e[1] * x + e[4] * y + e[7];

  return *this;
}

Vector2& Vector2::min(const Vector2& v) {
  this->x = js::min(this->x, v.x);
  this->y = js::min(this->y, v.y);
  return *this;
}

Vector2& Vector2::max(const Vector2& v) {
  this->x = js::max(this->x, v.x);
  this->y = js::max(this->y, v.y);
  return *this;
}

Vector2& Vector2::clamp(const Vector2& min, const Vector2& max) {
  // (assumes min < max, componentwise)
  this->x = lit::clamp(this->x, min.x, max.x);
  this->y = lit::clamp(this->y, min.y, max.y);
  return *this;
}

Vector2& Vector2::clampScalar(double minVal, double maxVal) {
  this->x = lit::clamp(this->x, minVal, maxVal);
  this->y = lit::clamp(this->y, minVal, maxVal);
  return *this;
}

Vector2& Vector2::clampLength(double min, double max) {
  const double length = this->length();
  return this->divideScalar(or1(length)).multiplyScalar(lit::clamp(length, min, max));
}

Vector2& Vector2::floor() {
  this->x = std::floor(this->x);
  this->y = std::floor(this->y);
  return *this;
}

Vector2& Vector2::ceil() {
  this->x = std::ceil(this->x);
  this->y = std::ceil(this->y);
  return *this;
}

Vector2& Vector2::round() {
  this->x = jsmath::round(this->x);
  this->y = jsmath::round(this->y);
  return *this;
}

Vector2& Vector2::roundToZero() {
  this->x = std::trunc(this->x);
  this->y = std::trunc(this->y);
  return *this;
}

Vector2& Vector2::negate() {
  this->x = -this->x;
  this->y = -this->y;
  return *this;
}

double Vector2::dot(const Vector2& v) const {
  return this->x * v.x + this->y * v.y;
}

double Vector2::cross(const Vector2& v) const {
  return this->x * v.y - this->y * v.x;
}

double Vector2::lengthSq() const {
  return this->x * this->x + this->y * this->y;
}

double Vector2::length() const {
  return std::sqrt(this->x * this->x + this->y * this->y);
}

double Vector2::manhattanLength() const {
  return std::fabs(this->x) + std::fabs(this->y);
}

Vector2& Vector2::normalize() {
  return this->divideScalar(or1(this->length()));
}

double Vector2::angle() const {
  // (the angle from +x, in [0, 2pi))
  const double angle = jsmath::atan2(-this->y, -this->x) + kPI;
  return angle;
}

double Vector2::angleTo(const Vector2& v) const {
  const double denominator = std::sqrt(this->lengthSq() * v.lengthSq());
  if (denominator == 0.0) return kPI / 2.0;
  const double theta = this->dot(v) / denominator;
  // (clamped: rounding can take it just past +-1)
  return jsmath::acos(lit::clamp(theta, -1.0, 1.0));
}

double Vector2::distanceTo(const Vector2& v) const {
  return std::sqrt(this->distanceToSquared(v));
}

double Vector2::distanceToSquared(const Vector2& v) const {
  const double dx = this->x - v.x, dy = this->y - v.y;
  return dx * dx + dy * dy;
}

double Vector2::manhattanDistanceTo(const Vector2& v) const {
  return std::fabs(this->x - v.x) + std::fabs(this->y - v.y);
}

Vector2& Vector2::setLength(double length) {
  return this->normalize().multiplyScalar(length);
}

Vector2& Vector2::lerp(const Vector2& v, double alpha) {
  this->x += (v.x - this->x) * alpha;
  this->y += (v.y - this->y) * alpha;
  return *this;
}

Vector2& Vector2::lerpVectors(const Vector2& v1, const Vector2& v2, double alpha) {
  this->x = v1.x + (v2.x - v1.x) * alpha;
  this->y = v1.y + (v2.y - v1.y) * alpha;
  return *this;
}

bool Vector2::equals(const Vector2& v) const {
  return v.x == this->x && v.y == this->y;
}

Vector2& Vector2::fromArray(std::span<const double> array, int offset) {
  this->x = array[offset];
  this->y = array[offset + 1];
  return *this;
}

Vector2& Vector2::rotateAround(const Vector2& center, double angle) {
  const double c = jsmath::cos(angle), s = jsmath::sin(angle);

  const double x = this->x - center.x;
  const double y = this->y - center.y;

  this->x = x * c - y * s + center.x;
  this->y = x * s + y * c + center.y;

  return *this;
}

Vector2& Vector2::random() {
  // (mathUtils' seeded stream, not Math.random)
  this->x = lit::random();
  this->y = lit::random();
  return *this;
}

}  // namespace keel::lit
