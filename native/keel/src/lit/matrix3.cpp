// Matrix3, ported from packages/lit/src/math/Matrix3.ts: three.js r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Matrix3 _m3;

Matrix3& Matrix3::set(double n11, double n12, double n13, double n21, double n22, double n23, double n31, double n32, double n33) {
  auto& te = this->elements;

  te[0] = n11; te[1] = n21; te[2] = n31;
  te[3] = n12; te[4] = n22; te[5] = n32;
  te[6] = n13; te[7] = n23; te[8] = n33;

  return *this;
}

Matrix3& Matrix3::identity() {
  this->set(
    1.0, 0.0, 0.0,
    0.0, 1.0, 0.0,
    0.0, 0.0, 1.0
  );

  return *this;
}

Matrix3& Matrix3::copy(const Matrix3& m) {
  auto& te = this->elements;
  auto& me = m.elements;

  te[0] = me[0]; te[1] = me[1]; te[2] = me[2];
  te[3] = me[3]; te[4] = me[4]; te[5] = me[5];
  te[6] = me[6]; te[7] = me[7]; te[8] = me[8];

  return *this;
}

Matrix3& Matrix3::extractBasis(Vector3& xAxis, Vector3& yAxis, Vector3& zAxis) {
  xAxis.setFromMatrix3Column(*this, 0.0);
  yAxis.setFromMatrix3Column(*this, 1.0);
  zAxis.setFromMatrix3Column(*this, 2.0);

  return *this;
}

Matrix3& Matrix3::setFromMatrix4(const Matrix4& m) {
  auto& me = m.elements;

  this->set(
    me[0], me[4], me[8],
    me[1], me[5], me[9],
    me[2], me[6], me[10]
  );

  return *this;
}

Matrix3& Matrix3::multiply(const Matrix3& m) {
  return this->multiplyMatrices(*this, m);
}

Matrix3& Matrix3::premultiply(const Matrix3& m) {
  return this->multiplyMatrices(m, *this);
}

Matrix3& Matrix3::multiplyMatrices(const Matrix3& a, const Matrix3& b) {
  auto& ae = a.elements;
  auto& be = b.elements;
  auto& te = this->elements;

  const double a11 = ae[0], a12 = ae[3], a13 = ae[6];
  const double a21 = ae[1], a22 = ae[4], a23 = ae[7];
  const double a31 = ae[2], a32 = ae[5], a33 = ae[8];

  const double b11 = be[0], b12 = be[3], b13 = be[6];
  const double b21 = be[1], b22 = be[4], b23 = be[7];
  const double b31 = be[2], b32 = be[5], b33 = be[8];

  te[0] = a11 * b11 + a12 * b21 + a13 * b31;
  te[3] = a11 * b12 + a12 * b22 + a13 * b32;
  te[6] = a11 * b13 + a12 * b23 + a13 * b33;

  te[1] = a21 * b11 + a22 * b21 + a23 * b31;
  te[4] = a21 * b12 + a22 * b22 + a23 * b32;
  te[7] = a21 * b13 + a22 * b23 + a23 * b33;

  te[2] = a31 * b11 + a32 * b21 + a33 * b31;
  te[5] = a31 * b12 + a32 * b22 + a33 * b32;
  te[8] = a31 * b13 + a32 * b23 + a33 * b33;

  return *this;
}

Matrix3& Matrix3::multiplyScalar(double s) {
  auto& te = this->elements;

  te[0] *= s; te[3] *= s; te[6] *= s;
  te[1] *= s; te[4] *= s; te[7] *= s;
  te[2] *= s; te[5] *= s; te[8] *= s;

  return *this;
}

double Matrix3::determinant() const {
  auto& te = this->elements;

  const double a = te[0], b = te[1], c = te[2],
    d = te[3], e = te[4], f = te[5],
    g = te[6], h = te[7], i = te[8];

  return a * e * i - a * f * h - b * d * i + b * f * g + c * d * h - c * e * g;
}

Matrix3& Matrix3::invert() {
  auto& te = this->elements;
  const double n11 = te[0], n21 = te[1], n31 = te[2],
    n12 = te[3], n22 = te[4], n32 = te[5],
    n13 = te[6], n23 = te[7], n33 = te[8],

    t11 = n33 * n22 - n32 * n23,
    t12 = n32 * n13 - n33 * n12,
    t13 = n23 * n12 - n22 * n13,

    det = n11 * t11 + n21 * t12 + n31 * t13;

  // (a singular matrix inverts to all zeros)
  if (det == 0.0) return this->set(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);

  const double detInv = 1.0 / det;

  te[0] = t11 * detInv;
  te[1] = (n31 * n23 - n33 * n21) * detInv;
  te[2] = (n32 * n21 - n31 * n22) * detInv;

  te[3] = t12 * detInv;
  te[4] = (n33 * n11 - n31 * n13) * detInv;
  te[5] = (n31 * n12 - n32 * n11) * detInv;

  te[6] = t13 * detInv;
  te[7] = (n21 * n13 - n23 * n11) * detInv;
  te[8] = (n22 * n11 - n21 * n12) * detInv;

  return *this;
}

Matrix3& Matrix3::transpose() {
  double tmp;
  auto& m = this->elements;

  tmp = m[1]; m[1] = m[3]; m[3] = tmp;
  tmp = m[2]; m[2] = m[6]; m[6] = tmp;
  tmp = m[5]; m[5] = m[7]; m[7] = tmp;

  return *this;
}

Matrix3& Matrix3::getNormalMatrix(const Matrix4& matrix4) {
  return this->setFromMatrix4(matrix4).invert().transpose();
}

Matrix3& Matrix3::transposeIntoArray(std::span<double> r) {
  auto& m = this->elements;

  r[0] = m[0];
  r[1] = m[3];
  r[2] = m[6];
  r[3] = m[1];
  r[4] = m[4];
  r[5] = m[7];
  r[6] = m[2];
  r[7] = m[5];
  r[8] = m[8];

  return *this;
}

Matrix3& Matrix3::setUvTransform(double tx, double ty, double sx, double sy, double rotation, double cx, double cy) {
  const double c = jsmath::cos(rotation);
  const double s = jsmath::sin(rotation);

  this->set(
    sx * c, sx * s, - sx * (c * cx + s * cy) + cx + tx,
    - sy * s, sy * c, - sy * (- s * cx + c * cy) + cy + ty,
    0.0, 0.0, 1.0
  );

  return *this;
}

Matrix3& Matrix3::scale(double sx, double sy) {
  this->premultiply(_m3.makeScale(sx, sy));

  return *this;
}

Matrix3& Matrix3::rotate(double theta) {
  this->premultiply(_m3.makeRotation(- theta));

  return *this;
}

Matrix3& Matrix3::translate(double tx, double ty) {
  this->premultiply(_m3.makeTranslation(tx, ty));

  return *this;
}

Matrix3& Matrix3::makeTranslation(const Vector2& v) { return this->makeTranslation(v.x, v.y); }

Matrix3& Matrix3::makeTranslation(double x, double y) {
  this->set(1.0, 0.0, x, 0.0, 1.0, y, 0.0, 0.0, 1.0);

  return *this;
}

Matrix3& Matrix3::makeRotation(double theta) {
  // (counterclockwise, in radians)
  const double c = jsmath::cos(theta);
  const double s = jsmath::sin(theta);

  this->set(
    c, - s, 0.0,
    s, c, 0.0,
    0.0, 0.0, 1.0
  );

  return *this;
}

Matrix3& Matrix3::makeScale(double x, double y) {
  this->set(
    x, 0.0, 0.0,
    0.0, y, 0.0,
    0.0, 0.0, 1.0
  );

  return *this;
}

bool Matrix3::equals(const Matrix3& matrix) const {
  auto& te = this->elements;
  auto& me = matrix.elements;

  for (int i = 0; i < 9.0; i++) {
    if (te[i] != me[i]) return false;
  }

  return true;
}

Matrix3& Matrix3::fromArray(std::span<const double> array, int offset) {
  for (int i = 0; i < 9.0; i++) {
    this->elements[i] = array[i + offset];
  }

  return *this;
}

Matrix3 Matrix3::clone() const {
  return Matrix3().fromArray(this->elements);
}

}  // namespace keel::lit
