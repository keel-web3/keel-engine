// Euler, ported from packages/lit/src/math/Euler.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Matrix4 _matrix;
static thread_local Quaternion _quaternion;

Euler& Euler::set(double x, double y, double z, std::optional<EulerOrder> order_) {
  const EulerOrder order = order_.value_or(this->_order);
  this->_x = x;
  this->_y = y;
  this->_z = z;
  this->_order = order;

  this->_changed();

  return *this;
}

Euler Euler::clone() const {
  return Euler(this->_x, this->_y, this->_z, this->_order);
}

Euler& Euler::copy(const Euler& euler) {
  this->_x = euler._x;
  this->_y = euler._y;
  this->_z = euler._z;
  this->_order = euler._order;

  this->_changed();

  return *this;
}

Euler& Euler::setFromRotationMatrix(const Matrix4& m, std::optional<EulerOrder> order_, bool update) {
  const EulerOrder order = order_.value_or(this->_order);
  // (the upper 3x3 is taken to be a pure, unscaled rotation)
  auto& te = m.elements;
  const double m11 = te[0], m12 = te[4], m13 = te[8];
  const double m21 = te[1], m22 = te[5], m23 = te[9];
  const double m31 = te[2], m32 = te[6], m33 = te[10];

  switch (order) {
    case EulerOrder::XYZ:
      this->_y = jsmath::asin(lit::clamp(m13, - 1.0, 1.0));

      if (std::fabs(m13) < 0.9999999) {
        this->_x = jsmath::atan2(- m23, m33);
        this->_z = jsmath::atan2(- m12, m11);
      } else {
        this->_x = jsmath::atan2(m32, m22);
        this->_z = 0.0;
      }

      break;

    case EulerOrder::YXZ:
      this->_x = jsmath::asin(- lit::clamp(m23, - 1.0, 1.0));

      if (std::fabs(m23) < 0.9999999) {
        this->_y = jsmath::atan2(m13, m33);
        this->_z = jsmath::atan2(m21, m22);
      } else {
        this->_y = jsmath::atan2(- m31, m11);
        this->_z = 0.0;
      }

      break;

    case EulerOrder::ZXY:
      this->_x = jsmath::asin(lit::clamp(m32, - 1.0, 1.0));

      if (std::fabs(m32) < 0.9999999) {
        this->_y = jsmath::atan2(- m31, m33);
        this->_z = jsmath::atan2(- m12, m22);
      } else {
        this->_y = 0.0;
        this->_z = jsmath::atan2(m21, m11);
      }

      break;

    case EulerOrder::ZYX:
      this->_y = jsmath::asin(- lit::clamp(m31, - 1.0, 1.0));

      if (std::fabs(m31) < 0.9999999) {
        this->_x = jsmath::atan2(m32, m33);
        this->_z = jsmath::atan2(m21, m11);
      } else {
        this->_x = 0.0;
        this->_z = jsmath::atan2(- m12, m22);
      }

      break;

    case EulerOrder::YZX:
      this->_z = jsmath::asin(lit::clamp(m21, - 1.0, 1.0));

      if (std::fabs(m21) < 0.9999999) {
        this->_x = jsmath::atan2(- m23, m22);
        this->_y = jsmath::atan2(- m31, m11);
      } else {
        this->_x = 0.0;
        this->_y = jsmath::atan2(m13, m33);
      }

      break;

    case EulerOrder::XZY:
      this->_z = jsmath::asin(- lit::clamp(m12, - 1.0, 1.0));

      if (std::fabs(m12) < 0.9999999) {
        this->_x = jsmath::atan2(m32, m22);
        this->_y = jsmath::atan2(m13, m11);
      } else {
        this->_x = jsmath::atan2(- m23, m33);
        this->_y = 0.0;
      }

      break;

    default:
    break;
  }

  this->_order = order;

  if (update == true) this->_changed();

  return *this;
}

Euler& Euler::setFromQuaternion(const Quaternion& q, std::optional<EulerOrder> order, bool update) {
  _matrix.makeRotationFromQuaternion(q);

  // (undefined order and update fall to their defaults, as in r180)
  return this->setFromRotationMatrix(_matrix, order, update);
}

Euler& Euler::setFromVector3(const Vector3& v, std::optional<EulerOrder> order) {
  return this->set(v.x, v.y, v.z, order);
}

Euler& Euler::reorder(EulerOrder newOrder) {
  // (through a quaternion: the change discards revolution information, as r180 warns)
  _quaternion.setFromEuler(*this);

  return this->setFromQuaternion(_quaternion, newOrder);
}

bool Euler::equals(const Euler& euler) const {
  return (euler._x == this->_x) && (euler._y == this->_y) && (euler._z == this->_z) && (euler._order == this->_order);
}

Euler& Euler::fromArray(std::span<const double> array, std::optional<EulerOrder> order) {
  this->_x = array[0];
  this->_y = array[1];
  this->_z = array[2];
  if (order) this->_order = *order;

  this->_changed();

  return *this;
}

}  // namespace keel::lit
