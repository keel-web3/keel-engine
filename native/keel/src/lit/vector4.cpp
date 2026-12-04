// Vector4, ported from packages/lit/src/math/Vector4.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include <stdexcept>
#include "keel/lit_math.hpp"

namespace keel::lit {


Vector4& Vector4::set(double x, double y, double z, double w) {
  this->x = x;
  this->y = y;
  this->z = z;
  this->w = w;
  return *this;
}

Vector4& Vector4::setScalar(double scalar) {
  this->x = scalar;
  this->y = scalar;
  this->z = scalar;
  this->w = scalar;
  return *this;
}

Vector4& Vector4::setX(double x) {
  this->x = x;
  return *this;
}

Vector4& Vector4::setY(double y) {
  this->y = y;
  return *this;
}

Vector4& Vector4::setZ(double z) {
  this->z = z;
  return *this;
}

Vector4& Vector4::setW(double w) {
  this->w = w;
  return *this;
}

Vector4& Vector4::setComponent(int index, double value) {
  switch (index) {
    case 0: this->x = value; break;
    case 1: this->y = value; break;
    case 2: this->z = value; break;
    case 3: this->w = value; break;
    default: throw std::runtime_error("index is out of range");
  }
  return *this;
}

double Vector4::getComponent(int index) const {
  switch (index) {
    case 0: return this->x;
    case 1: return this->y;
    case 2: return this->z;
    case 3: return this->w;
    default: throw std::runtime_error("index is out of range");
  }
}

Vector4 Vector4::clone() const {
  return Vector4(this->x, this->y, this->z, this->w);
}

Vector4& Vector4::copy(const Vector4& v) {
  this->x = v.x;
  this->y = v.y;
  this->z = v.z;
  // (a Vector3 copies in with w = 1)
  this->w = v.w;
  return *this;
}

Vector4& Vector4::add(const Vector4& v) {
  this->x += v.x;
  this->y += v.y;
  this->z += v.z;
  this->w += v.w;
  return *this;
}

Vector4& Vector4::addScalar(double s) {
  this->x += s;
  this->y += s;
  this->z += s;
  this->w += s;
  return *this;
}

Vector4& Vector4::addVectors(const Vector4& a, const Vector4& b) {
  this->x = a.x + b.x;
  this->y = a.y + b.y;
  this->z = a.z + b.z;
  this->w = a.w + b.w;
  return *this;
}

Vector4& Vector4::addScaledVector(const Vector4& v, double s) {
  this->x += v.x * s;
  this->y += v.y * s;
  this->z += v.z * s;
  this->w += v.w * s;
  return *this;
}

Vector4& Vector4::sub(const Vector4& v) {
  this->x -= v.x;
  this->y -= v.y;
  this->z -= v.z;
  this->w -= v.w;
  return *this;
}

Vector4& Vector4::subScalar(double s) {
  this->x -= s;
  this->y -= s;
  this->z -= s;
  this->w -= s;
  return *this;
}

Vector4& Vector4::subVectors(const Vector4& a, const Vector4& b) {
  this->x = a.x - b.x;
  this->y = a.y - b.y;
  this->z = a.z - b.z;
  this->w = a.w - b.w;
  return *this;
}

Vector4& Vector4::multiply(const Vector4& v) {
  this->x *= v.x;
  this->y *= v.y;
  this->z *= v.z;
  this->w *= v.w;
  return *this;
}

Vector4& Vector4::multiplyScalar(double scalar) {
  this->x *= scalar;
  this->y *= scalar;
  this->z *= scalar;
  this->w *= scalar;
  return *this;
}

Vector4& Vector4::applyMatrix4(const Matrix4& m) {
  const double x = this->x, y = this->y, z = this->z, w = this->w;
  auto& e = m.elements;

  this->x = e[0] * x + e[4] * y + e[8] * z + e[12] * w;
  this->y = e[1] * x + e[5] * y + e[9] * z + e[13] * w;
  this->z = e[2] * x + e[6] * y + e[10] * z + e[14] * w;
  this->w = e[3] * x + e[7] * y + e[11] * z + e[15] * w;

  return *this;
}

Vector4& Vector4::divide(const Vector4& v) {
  this->x /= v.x;
  this->y /= v.y;
  this->z /= v.z;
  this->w /= v.w;
  return *this;
}

Vector4& Vector4::divideScalar(double scalar) {
  return this->multiplyScalar(1.0 / scalar);
}

Vector4& Vector4::setAxisAngleFromQuaternion(const Quaternion& q) {
  // (q is taken to be normalized)
  this->w = 2.0 * jsmath::acos(q._w);

  const double s = std::sqrt(1.0 - q._w * q._w);

  if (s < 0.0001) {
    this->x = 1.0;
    this->y = 0.0;
    this->z = 0.0;
  } else {
    this->x = q._x / s;
    this->y = q._y / s;
    this->z = q._z / s;
  }

  return *this;
}

Vector4& Vector4::setAxisAngleFromRotationMatrix(const Matrix4& m) {
  // (the upper 3x3 is taken to be a pure rotation)
  double angle, x, y, z;
  auto& te = m.elements;
  const double epsilon = 0.01; // (margin for rounding errors)
  const double epsilon2 = 0.1; // (margin to tell 0 degrees from 180)
  const double m11 = te[0], m12 = te[4], m13 = te[8],
    m21 = te[1], m22 = te[5], m23 = te[9],
    m31 = te[2], m32 = te[6], m33 = te[10];

  if (
    std::fabs(m12 - m21) < epsilon &&
    std::fabs(m13 - m31) < epsilon &&
    std::fabs(m23 - m32) < epsilon
  ) {
    // (symmetric: an angle of 0 or 180 degrees)
    if (
      std::fabs(m12 + m21) < epsilon2 &&
      std::fabs(m13 + m31) < epsilon2 &&
      std::fabs(m23 + m32) < epsilon2 &&
      std::fabs(m11 + m22 + m33 - 3.0) < epsilon2
    ) {
      this->set(1.0, 0.0, 0.0, 0.0);
      return *this; // (zero angle, any axis)
    }

    angle = kPI;

    const double xx = (m11 + 1.0) / 2.0;
    const double yy = (m22 + 1.0) / 2.0;
    const double zz = (m33 + 1.0) / 2.0;
    const double xy = (m12 + m21) / 4.0;
    const double xz = (m13 + m31) / 4.0;
    const double yz = (m23 + m32) / 4.0;

    if (xx > yy && xx > zz) {
      if (xx < epsilon) {
        x = 0.0;
        y = 0.707106781;
        z = 0.707106781;
      } else {
        x = std::sqrt(xx);
        y = xy / x;
        z = xz / x;
      }
    } else if (yy > zz) {
      if (yy < epsilon) {
        x = 0.707106781;
        y = 0.0;
        z = 0.707106781;
      } else {
        y = std::sqrt(yy);
        x = xy / y;
        z = yz / y;
      }
    } else {
      if (zz < epsilon) {
        x = 0.707106781;
        y = 0.707106781;
        z = 0.0;
      } else {
        z = std::sqrt(zz);
        x = xz / z;
        y = yz / z;
      }
    }

    this->set(x, y, z, angle);
    return *this; // (a 180 degree turn)
  }

  double s = std::sqrt(
    (m32 - m23) * (m32 - m23) +
    (m13 - m31) * (m13 - m31) +
    (m21 - m12) * (m21 - m12)
  ); // (to normalize)

  if (std::fabs(s) < 0.001) s = 1.0;

  // (no 0 or 180 degree singularity left: the plain formula)
  this->x = (m32 - m23) / s;
  this->y = (m13 - m31) / s;
  this->z = (m21 - m12) / s;
  this->w = jsmath::acos((m11 + m22 + m33 - 1.0) / 2.0);

  return *this;
}

Vector4& Vector4::setFromMatrixPosition(const Matrix4& m) {
  auto& e = m.elements;

  this->x = e[12];
  this->y = e[13];
  this->z = e[14];
  this->w = e[15];

  return *this;
}

Vector4& Vector4::min(const Vector4& v) {
  this->x = js::min(this->x, v.x);
  this->y = js::min(this->y, v.y);
  this->z = js::min(this->z, v.z);
  this->w = js::min(this->w, v.w);
  return *this;
}

Vector4& Vector4::max(const Vector4& v) {
  this->x = js::max(this->x, v.x);
  this->y = js::max(this->y, v.y);
  this->z = js::max(this->z, v.z);
  this->w = js::max(this->w, v.w);
  return *this;
}

Vector4& Vector4::clamp(const Vector4& min, const Vector4& max) {
  // (assumes min < max, componentwise)
  this->x = lit::clamp(this->x, min.x, max.x);
  this->y = lit::clamp(this->y, min.y, max.y);
  this->z = lit::clamp(this->z, min.z, max.z);
  this->w = lit::clamp(this->w, min.w, max.w);
  return *this;
}

Vector4& Vector4::clampScalar(double minVal, double maxVal) {
  this->x = lit::clamp(this->x, minVal, maxVal);
  this->y = lit::clamp(this->y, minVal, maxVal);
  this->z = lit::clamp(this->z, minVal, maxVal);
  this->w = lit::clamp(this->w, minVal, maxVal);
  return *this;
}

Vector4& Vector4::clampLength(double min, double max) {
  const double length = this->length();
  return this->divideScalar(or1(length)).multiplyScalar(lit::clamp(length, min, max));
}

Vector4& Vector4::floor() {
  this->x = std::floor(this->x);
  this->y = std::floor(this->y);
  this->z = std::floor(this->z);
  this->w = std::floor(this->w);
  return *this;
}

Vector4& Vector4::ceil() {
  this->x = std::ceil(this->x);
  this->y = std::ceil(this->y);
  this->z = std::ceil(this->z);
  this->w = std::ceil(this->w);
  return *this;
}

Vector4& Vector4::round() {
  this->x = jsmath::round(this->x);
  this->y = jsmath::round(this->y);
  this->z = jsmath::round(this->z);
  this->w = jsmath::round(this->w);
  return *this;
}

Vector4& Vector4::roundToZero() {
  this->x = std::trunc(this->x);
  this->y = std::trunc(this->y);
  this->z = std::trunc(this->z);
  this->w = std::trunc(this->w);
  return *this;
}

Vector4& Vector4::negate() {
  this->x = -this->x;
  this->y = -this->y;
  this->z = -this->z;
  this->w = -this->w;
  return *this;
}

double Vector4::dot(const Vector4& v) const {
  return this->x * v.x + this->y * v.y + this->z * v.z + this->w * v.w;
}

double Vector4::lengthSq() const {
  return this->x * this->x + this->y * this->y + this->z * this->z + this->w * this->w;
}

double Vector4::length() const {
  return std::sqrt(this->x * this->x + this->y * this->y + this->z * this->z + this->w * this->w);
}

double Vector4::manhattanLength() const {
  return std::fabs(this->x) + std::fabs(this->y) + std::fabs(this->z) + std::fabs(this->w);
}

Vector4& Vector4::normalize() {
  return this->divideScalar(or1(this->length()));
}

Vector4& Vector4::setLength(double length) {
  return this->normalize().multiplyScalar(length);
}

Vector4& Vector4::lerp(const Vector4& v, double alpha) {
  this->x += (v.x - this->x) * alpha;
  this->y += (v.y - this->y) * alpha;
  this->z += (v.z - this->z) * alpha;
  this->w += (v.w - this->w) * alpha;
  return *this;
}

Vector4& Vector4::lerpVectors(const Vector4& v1, const Vector4& v2, double alpha) {
  this->x = v1.x + (v2.x - v1.x) * alpha;
  this->y = v1.y + (v2.y - v1.y) * alpha;
  this->z = v1.z + (v2.z - v1.z) * alpha;
  this->w = v1.w + (v2.w - v1.w) * alpha;
  return *this;
}

bool Vector4::equals(const Vector4& v) const {
  return v.x == this->x && v.y == this->y && v.z == this->z && v.w == this->w;
}

Vector4& Vector4::fromArray(std::span<const double> array, int offset) {
  this->x = array[offset];
  this->y = array[offset + 1];
  this->z = array[offset + 2];
  this->w = array[offset + 3];
  return *this;
}

Vector4& Vector4::random() {
  // (mathUtils' seeded stream, not Math.random)
  this->x = lit::random();
  this->y = lit::random();
  this->z = lit::random();
  this->w = lit::random();
  return *this;
}

}  // namespace keel::lit
