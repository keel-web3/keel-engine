// Quaternion, ported from packages/lit/src/math/Quaternion.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {


void Quaternion::slerpFlat(std::span<double> dst, int dstOffset, std::span<const double> src0, int srcOffset0, std::span<const double> src1, int srcOffset1, double t) {
  double x0 = src0[srcOffset0 + 0],
    y0 = src0[srcOffset0 + 1],
    z0 = src0[srcOffset0 + 2],
    w0 = src0[srcOffset0 + 3];

  const double x1 = src1[srcOffset1 + 0],
    y1 = src1[srcOffset1 + 1],
    z1 = src1[srcOffset1 + 2],
    w1 = src1[srcOffset1 + 3];

  if (t == 0.0) {
    dst[dstOffset + 0] = x0;
    dst[dstOffset + 1] = y0;
    dst[dstOffset + 2] = z0;
    dst[dstOffset + 3] = w0;
    return;
  }

  if (t == 1.0) {
    dst[dstOffset + 0] = x1;
    dst[dstOffset + 1] = y1;
    dst[dstOffset + 2] = z1;
    dst[dstOffset + 3] = w1;
    return;
  }

  if (w0 != w1 || x0 != x1 || y0 != y1 || z0 != z1) {
    double s = 1.0 - t;
    const double cos = x0 * x1 + y0 * y1 + z0 * z1 + w0 * w1,
      dir = (cos >= 0.0 ? 1.0 : - 1.0),
      sqrSin = 1.0 - cos * cos;

    // (skip the slerp when the sine is too small: lerp, then normalize)
    if (sqrSin > kEpsilon) {
      const double sin = std::sqrt(sqrSin),
        len = jsmath::atan2(sin, cos * dir);

      s = jsmath::sin(s * len) / sin;
      t = jsmath::sin(t * len) / sin;
    }

    const double tDir = t * dir;

    x0 = x0 * s + x1 * tDir;
    y0 = y0 * s + y1 * tDir;
    z0 = z0 * s + z1 * tDir;
    w0 = w0 * s + w1 * tDir;

    // (normalize when it was a lerp)
    if (s == 1.0 - t) {
      const double f = 1.0 / std::sqrt(x0 * x0 + y0 * y0 + z0 * z0 + w0 * w0);

      x0 *= f;
      y0 *= f;
      z0 *= f;
      w0 *= f;
    }
  }

  dst[dstOffset] = x0;
  dst[dstOffset + 1] = y0;
  dst[dstOffset + 2] = z0;
  dst[dstOffset + 3] = w0;
}

Quaternion& Quaternion::set(double x, double y, double z, double w) {
  this->_x = x;
  this->_y = y;
  this->_z = z;
  this->_w = w;

  this->_changed();

  return *this;
}

Quaternion Quaternion::clone() const {
  return Quaternion(this->_x, this->_y, this->_z, this->_w);
}

Quaternion& Quaternion::copy(const Quaternion& quaternion) {
  this->_x = quaternion._x;
  this->_y = quaternion._y;
  this->_z = quaternion._z;
  this->_w = quaternion._w;

  this->_changed();

  return *this;
}

Quaternion& Quaternion::setFromEuler(const Euler& euler, bool update) {
  const double x = euler._x, y = euler._y, z = euler._z;
  const EulerOrder order = euler._order;

  // (http://www.mathworks.com/matlabcentral/fileexchange/20696-function-to-convert-between-dcm-euler-angles-quaternions-and-euler-vectors/content/SpinCalc.m)
  
  const double c1 = jsmath::cos(x / 2.0);
  const double c2 = jsmath::cos(y / 2.0);
  const double c3 = jsmath::cos(z / 2.0);

  const double s1 = jsmath::sin(x / 2.0);
  const double s2 = jsmath::sin(y / 2.0);
  const double s3 = jsmath::sin(z / 2.0);

  switch (order) {
    case EulerOrder::XYZ:
      this->_x = s1 * c2 * c3 + c1 * s2 * s3;
      this->_y = c1 * s2 * c3 - s1 * c2 * s3;
      this->_z = c1 * c2 * s3 + s1 * s2 * c3;
      this->_w = c1 * c2 * c3 - s1 * s2 * s3;
      break;

    case EulerOrder::YXZ:
      this->_x = s1 * c2 * c3 + c1 * s2 * s3;
      this->_y = c1 * s2 * c3 - s1 * c2 * s3;
      this->_z = c1 * c2 * s3 - s1 * s2 * c3;
      this->_w = c1 * c2 * c3 + s1 * s2 * s3;
      break;

    case EulerOrder::ZXY:
      this->_x = s1 * c2 * c3 - c1 * s2 * s3;
      this->_y = c1 * s2 * c3 + s1 * c2 * s3;
      this->_z = c1 * c2 * s3 + s1 * s2 * c3;
      this->_w = c1 * c2 * c3 - s1 * s2 * s3;
      break;

    case EulerOrder::ZYX:
      this->_x = s1 * c2 * c3 - c1 * s2 * s3;
      this->_y = c1 * s2 * c3 + s1 * c2 * s3;
      this->_z = c1 * c2 * s3 - s1 * s2 * c3;
      this->_w = c1 * c2 * c3 + s1 * s2 * s3;
      break;

    case EulerOrder::YZX:
      this->_x = s1 * c2 * c3 + c1 * s2 * s3;
      this->_y = c1 * s2 * c3 + s1 * c2 * s3;
      this->_z = c1 * c2 * s3 - s1 * s2 * c3;
      this->_w = c1 * c2 * c3 - s1 * s2 * s3;
      break;

    case EulerOrder::XZY:
      this->_x = s1 * c2 * c3 - c1 * s2 * s3;
      this->_y = c1 * s2 * c3 - s1 * c2 * s3;
      this->_z = c1 * c2 * s3 + s1 * s2 * c3;
      this->_w = c1 * c2 * c3 + s1 * s2 * s3;
      break;

    default:
    break;
  }

  if (update == true) this->_changed();

  return *this;
}

Quaternion& Quaternion::setFromAxisAngle(const Vector3& axis, double angle) {
  // (axis is taken to be unit length: http://www.euclideanspace.com/maths/geometry/rotations/conversions/angleToQuaternion/index.htm)
  const double halfAngle = angle / 2.0, s = jsmath::sin(halfAngle);

  this->_x = axis.x * s;
  this->_y = axis.y * s;
  this->_z = axis.z * s;
  this->_w = jsmath::cos(halfAngle);

  this->_changed();

  return *this;
}

Quaternion& Quaternion::setFromRotationMatrix(const Matrix4& m) {
  // (the upper 3x3 is taken to be a pure, unscaled rotation:
  // http://www.euclideanspace.com/maths/geometry/rotations/conversions/matrixToQuaternion/index.htm)
  auto& te = m.elements;
  const double m11 = te[0], m12 = te[4], m13 = te[8],
    m21 = te[1], m22 = te[5], m23 = te[9],
    m31 = te[2], m32 = te[6], m33 = te[10],

    trace = m11 + m22 + m33;

  if (trace > 0.0) {
    const double s = 0.5 / std::sqrt(trace + 1.0);

    this->_w = 0.25 / s;
    this->_x = (m32 - m23) * s;
    this->_y = (m13 - m31) * s;
    this->_z = (m21 - m12) * s;
  } else if (m11 > m22 && m11 > m33) {
    const double s = 2.0 * std::sqrt(1.0 + m11 - m22 - m33);

    this->_w = (m32 - m23) / s;
    this->_x = 0.25 * s;
    this->_y = (m12 + m21) / s;
    this->_z = (m13 + m31) / s;
  } else if (m22 > m33) {
    const double s = 2.0 * std::sqrt(1.0 + m22 - m11 - m33);

    this->_w = (m13 - m31) / s;
    this->_x = (m12 + m21) / s;
    this->_y = 0.25 * s;
    this->_z = (m23 + m32) / s;
  } else {
    const double s = 2.0 * std::sqrt(1.0 + m33 - m11 - m22);

    this->_w = (m21 - m12) / s;
    this->_x = (m13 + m31) / s;
    this->_y = (m23 + m32) / s;
    this->_z = 0.25 * s;
  }

  this->_changed();

  return *this;
}

Quaternion& Quaternion::setFromUnitVectors(const Vector3& vFrom, const Vector3& vTo) {
  // (both are taken to be normalized)
  double r = vFrom.dot(vTo) + 1.0;

  if (r < 1e-8) { // (the epsilon is discussed in upstream #31286)
    // (opposite vectors: any perpendicular axis)
    r = 0.0;

    if (std::fabs(vFrom.x) > std::fabs(vFrom.z)) {
      this->_x = - vFrom.y;
      this->_y = vFrom.x;
      this->_z = 0.0;
      this->_w = r;
    } else {
      this->_x = 0.0;
      this->_y = - vFrom.z;
      this->_z = vFrom.y;
      this->_w = r;
    }
  } else {
    // (crossVectors(vFrom, vTo), inlined)
    this->_x = vFrom.y * vTo.z - vFrom.z * vTo.y;
    this->_y = vFrom.z * vTo.x - vFrom.x * vTo.z;
    this->_z = vFrom.x * vTo.y - vFrom.y * vTo.x;
    this->_w = r;
  }

  return this->normalize();
}

double Quaternion::angleTo(const Quaternion& q) const {
  return 2.0 * jsmath::acos(std::fabs(lit::clamp(this->dot(q), - 1.0, 1.0)));
}

Quaternion& Quaternion::rotateTowards(const Quaternion& q, double step) {
  const double angle = this->angleTo(q);

  if (angle == 0.0) return *this;

  const double t = js::min(1.0, step / angle);

  this->slerp(q, t);

  return *this;
}

Quaternion& Quaternion::identity() {
  return this->set(0.0, 0.0, 0.0, 1.0);
}

Quaternion& Quaternion::invert() {
  // (q is taken to be normalized)
  return this->conjugate();
}

Quaternion& Quaternion::conjugate() {
  this->_x *= - 1.0;
  this->_y *= - 1.0;
  this->_z *= - 1.0;

  this->_changed();

  return *this;
}

double Quaternion::dot(const Quaternion& v) const {
  return this->_x * v._x + this->_y * v._y + this->_z * v._z + this->_w * v._w;
}

double Quaternion::lengthSq() const {
  return this->_x * this->_x + this->_y * this->_y + this->_z * this->_z + this->_w * this->_w;
}

double Quaternion::length() const {
  return std::sqrt(this->_x * this->_x + this->_y * this->_y + this->_z * this->_z + this->_w * this->_w);
}

Quaternion& Quaternion::normalize() {
  double l = this->length();

  if (l == 0.0) {
    this->_x = 0.0;
    this->_y = 0.0;
    this->_z = 0.0;
    this->_w = 1.0;
  } else {
    l = 1.0 / l;

    this->_x = this->_x * l;
    this->_y = this->_y * l;
    this->_z = this->_z * l;
    this->_w = this->_w * l;
  }

  this->_changed();

  return *this;
}

Quaternion& Quaternion::multiply(const Quaternion& q) {
  return this->multiplyQuaternions(*this, q);
}

Quaternion& Quaternion::premultiply(const Quaternion& q) {
  return this->multiplyQuaternions(q, *this);
}

Quaternion& Quaternion::multiplyQuaternions(const Quaternion& a, const Quaternion& b) {
  // (http://www.euclideanspace.com/maths/algebra/realNormedAlgebra/quaternions/code/index.htm)
  const double qax = a._x, qay = a._y, qaz = a._z, qaw = a._w;
  const double qbx = b._x, qby = b._y, qbz = b._z, qbw = b._w;

  this->_x = qax * qbw + qaw * qbx + qay * qbz - qaz * qby;
  this->_y = qay * qbw + qaw * qby + qaz * qbx - qax * qbz;
  this->_z = qaz * qbw + qaw * qbz + qax * qby - qay * qbx;
  this->_w = qaw * qbw - qax * qbx - qay * qby - qaz * qbz;

  this->_changed();

  return *this;
}

Quaternion& Quaternion::slerp(const Quaternion& qb, double t) {
  if (t == 0.0) return *this;
  if (t == 1.0) return this->copy(qb);

  const double x = this->_x, y = this->_y, z = this->_z, w = this->_w;

  // (http://www.euclideanspace.com/maths/algebra/realNormedAlgebra/quaternions/slerp/)
  double cosHalfTheta = w * qb._w + x * qb._x + y * qb._y + z * qb._z;

  if (cosHalfTheta < 0.0) {
    this->_w = - qb._w;
    this->_x = - qb._x;
    this->_y = - qb._y;
    this->_z = - qb._z;

    cosHalfTheta = - cosHalfTheta;
  } else {
    this->copy(qb);
  }

  if (cosHalfTheta >= 1.0) {
    this->_w = w;
    this->_x = x;
    this->_y = y;
    this->_z = z;

    return *this;
  }

  const double sqrSinHalfTheta = 1.0 - cosHalfTheta * cosHalfTheta;

  if (sqrSinHalfTheta <= kEpsilon) {
    const double s = 1.0 - t;
    this->_w = s * w + t * this->_w;
    this->_x = s * x + t * this->_x;
    this->_y = s * y + t * this->_y;
    this->_z = s * z + t * this->_z;

    this->normalize(); // (normalize fires the callback)

    return *this;
  }

  const double sinHalfTheta = std::sqrt(sqrSinHalfTheta);
  const double halfTheta = jsmath::atan2(sinHalfTheta, cosHalfTheta);
  const double ratioA = jsmath::sin((1.0 - t) * halfTheta) / sinHalfTheta,
    ratioB = jsmath::sin(t * halfTheta) / sinHalfTheta;

  this->_w = (w * ratioA + this->_w * ratioB);
  this->_x = (x * ratioA + this->_x * ratioB);
  this->_y = (y * ratioA + this->_y * ratioB);
  this->_z = (z * ratioA + this->_z * ratioB);

  this->_changed();

  return *this;
}

Quaternion& Quaternion::slerpQuaternions(const Quaternion& qa, const Quaternion& qb, double t) {
  return this->copy(qa).slerp(qb, t);
}

Quaternion& Quaternion::random() {
  // (Ken Shoemake's uniform random rotation, on mathUtils' seeded stream, not Math.random)
  const double theta1 = 2.0 * kPI * lit::random();
  const double theta2 = 2.0 * kPI * lit::random();

  const double x0 = lit::random();
  const double r1 = std::sqrt(1.0 - x0);
  const double r2 = std::sqrt(x0);

  return this->set(
    r1 * jsmath::sin(theta1),
    r1 * jsmath::cos(theta1),
    r2 * jsmath::sin(theta2),
    r2 * jsmath::cos(theta2)
  );
}

bool Quaternion::equals(const Quaternion& quaternion) const {
  return (quaternion._x == this->_x) && (quaternion._y == this->_y) && (quaternion._z == this->_z) && (quaternion._w == this->_w);
}

Quaternion& Quaternion::fromArray(std::span<const double> array, int offset) {
  this->_x = array[offset];
  this->_y = array[offset + 1];
  this->_z = array[offset + 2];
  this->_w = array[offset + 3];

  this->_changed();

  return *this;
}

}  // namespace keel::lit
