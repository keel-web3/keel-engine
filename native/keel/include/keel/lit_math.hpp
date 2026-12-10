// keel/lit's maths: packages/lit/src/math, r180's math/ classes (MIT, see packages/lit/NOTICE) under KEEL's names. Value
// types, one operation for each of r180's in r180's order: a reordered sum moves a vertex by an ulp. Angles go through keel::jsmath
// (the TS has Math from its JS host), hypot does not appear, and nothing else of core is used: the module needs nothing.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/js_math.hpp"
#include "keel/jsmath.hpp"

namespace keel::lit {

inline constexpr double kPI = 3.141592653589793, kLN2 = 0.6931471805599453, kInf = std::numeric_limits<double>::infinity(), kEpsilon = 2.220446049250313e-16;
inline constexpr double DEG2RAD = kPI / 180, RAD2DEG = 180 / kPI;

enum class EulerOrder : std::uint8_t { XYZ, YXZ, ZXY, ZYX, YZX, XZY };
std::string_view name_of(EulerOrder order);
/** r180's colour spaces: "srgb", "linear" and "" (none). */
enum class ColorSpace : std::uint8_t { none, srgb, linear };
std::string_view name_of(ColorSpace space);
enum class CoordinateSystem : std::uint8_t { webgl, webgpu };

class Vector2;
class Vector3;
class Vector4;
class Quaternion;
class Euler;
class Matrix3;
class Matrix4;
class Color;
class Box3;
class Sphere;
class Plane;
class Frustum;
class Ray;
class Node;
class Billboard;
struct Line3;
struct Triangle;

// mathUtils.ts. The stream behind generateUUID and random() is the module's own, one per thread: reseedRandom restarts it.
double random();
void reseedRandom(double seed);
std::string generateUUID();
double clamp(double value, double min, double max);
double euclideanModulo(double n, double m);
double mapLinear(double x, double a1, double a2, double b1, double b2);
double inverseLerp(double x, double y, double value);
double lerp(double x, double y, double t);
double damp(double x, double y, double lambda, double dt);
double pingpong(double x, double length = 1);
double smoothstep(double x, double min, double max);
double smootherstep(double x, double min, double max);
double randInt(double low, double high);
double randFloat(double low, double high);
double randFloatSpread(double range);
double seededRandom(std::optional<double> s = std::nullopt);
double degToRad(double degrees);
double radToDeg(double radians);
bool isPowerOfTwo(double value);
double ceilPowerOfTwo(double value);
double floorPowerOfTwo(double value);
void setQuaternionFromProperEuler(Quaternion& q, double a, double b, double c, std::string_view order);
/** The typed-array kinds behind normalize and denormalize. */
enum class ArrayKind : std::uint8_t { f32, u32, u16, u8, i32, i16, i8 };
double denormalize(double value, ArrayKind array);
double normalize(double value, ArrayKind array);

/** `x || 1`: 0 and NaN read as false. */
inline double or1(double x) { return (x == 0 || x != x) ? 1 : x; }
/** `x || 0`. */
inline double or0(double x) { return x != x || x == 0 ? 0 : x; }
/** JS ToInt32 and ToUint32, for the bitwise operators on numbers. */
std::int32_t to_int32(double x);
inline std::uint32_t to_uint32(double x) { return static_cast<std::uint32_t>(to_int32(x)); }
/** String(x) for an integer-valued number, and x.toFixed(3). */
std::string js_int_text(double x);
std::string js_fixed3(double x);

// ColorManagement.ts.
double srgbToLinear(double c);
double linearToSrgb(double c);
enum class ColorTransfer : std::uint8_t { srgb, linear };
/** What convert and its friends read: hsl and rgb out-params. */
struct HSL {
  double h = 0, s = 0, l = 0;
};
struct RGB {
  double r = 0, g = 0, b = 0;
};
struct Spherical {
  double radius = 1, phi = 0, theta = 0;
};
struct Cylindrical {
  double radius = 1, theta = 0, y = 0;
};

struct ColorManagement;
extern ColorManagement colorManagement;
ColorSpace working_color_space();

class Vector2 {
 public:
  double x = 0, y = 0;
  Vector2() = default;
  Vector2(double x_, double y_) : x(x_), y(y_) {}
  double width() const { return x; }
  double height() const { return y; }
  void width(double value) { x = value; }
  void height(double value) { y = value; }
  template <class A> Vector2& fromBufferAttribute(const A& attribute, int index) {
    x = attribute.getX(index);
    y = attribute.getY(index);
    return *this;
  }
  template <class T> T& toArray(T& array, int offset = 0) const {
    array[offset] = x;
    array[offset + 1] = y;
    return array;
  }
  Vector2& set(double x, double y);
  Vector2& setScalar(double scalar);
  Vector2& setX(double x);
  Vector2& setY(double y);
  Vector2& setComponent(int index, double value);
  double getComponent(int index) const;
  Vector2 clone() const;
  Vector2& copy(const Vector2& v);
  Vector2& add(const Vector2& v);
  Vector2& addScalar(double s);
  Vector2& addVectors(const Vector2& a, const Vector2& b);
  Vector2& addScaledVector(const Vector2& v, double s);
  Vector2& sub(const Vector2& v);
  Vector2& subScalar(double s);
  Vector2& subVectors(const Vector2& a, const Vector2& b);
  Vector2& multiply(const Vector2& v);
  Vector2& multiplyScalar(double scalar);
  Vector2& divide(const Vector2& v);
  Vector2& divideScalar(double scalar);
  Vector2& applyMatrix3(const Matrix3& m);
  Vector2& min(const Vector2& v);
  Vector2& max(const Vector2& v);
  Vector2& clamp(const Vector2& min, const Vector2& max);
  Vector2& clampScalar(double minVal, double maxVal);
  Vector2& clampLength(double min, double max);
  Vector2& floor();
  Vector2& ceil();
  Vector2& round();
  Vector2& roundToZero();
  Vector2& negate();
  double dot(const Vector2& v) const;
  double cross(const Vector2& v) const;
  double lengthSq() const;
  double length() const;
  double manhattanLength() const;
  Vector2& normalize();
  double angle() const;
  double angleTo(const Vector2& v) const;
  double distanceTo(const Vector2& v) const;
  double distanceToSquared(const Vector2& v) const;
  double manhattanDistanceTo(const Vector2& v) const;
  Vector2& setLength(double length);
  Vector2& lerp(const Vector2& v, double alpha);
  Vector2& lerpVectors(const Vector2& v1, const Vector2& v2, double alpha);
  bool equals(const Vector2& v) const;
  Vector2& fromArray(std::span<const double> array, int offset = 0.0);
  Vector2& rotateAround(const Vector2& center, double angle);
  Vector2& random();
};

class Vector3 {
 public:
  double x = 0, y = 0, z = 0;
  Vector3() = default;
  Vector3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
  template <class A> Vector3& fromBufferAttribute(const A& attribute, int index) {
    x = attribute.getX(index);
    y = attribute.getY(index);
    z = attribute.getZ(index);
    return *this;
  }
  template <class T> T& toArray(T& array, int offset = 0) const {
    array[offset] = x;
    array[offset + 1] = y;
    array[offset + 2] = z;
    return array;
  }
  /** `sprite.scale.set(x, y)`: z stays. */
  Vector3& set(double x_, double y_) { return set(x_, y_, z); }
  template <class C> Vector3& project(const C& camera) { return applyMatrix4(camera.matrixWorldInverse).applyMatrix4(camera.projectionMatrix); }
  template <class C> Vector3& unproject(const C& camera) { return applyMatrix4(camera.projectionMatrixInverse).applyMatrix4(camera.matrixWorld); }
  Vector3& set(double x, double y, double z);
  Vector3& setScalar(double scalar);
  Vector3& setX(double x);
  Vector3& setY(double y);
  Vector3& setZ(double z);
  Vector3& setComponent(int index, double value);
  double getComponent(int index) const;
  Vector3 clone() const;
  Vector3& copy(const Vector3& v);
  Vector3& add(const Vector3& v);
  Vector3& addScalar(double s);
  Vector3& addVectors(const Vector3& a, const Vector3& b);
  Vector3& addScaledVector(const Vector3& v, double s);
  Vector3& sub(const Vector3& v);
  Vector3& subScalar(double s);
  Vector3& subVectors(const Vector3& a, const Vector3& b);
  Vector3& multiply(const Vector3& v);
  Vector3& multiplyScalar(double scalar);
  Vector3& multiplyVectors(const Vector3& a, const Vector3& b);
  Vector3& applyEuler(const Euler& euler);
  Vector3& applyAxisAngle(const Vector3& axis, double angle);
  Vector3& applyMatrix3(const Matrix3& m);
  Vector3& applyNormalMatrix(const Matrix3& m);
  Vector3& applyMatrix4(const Matrix4& m);
  Vector3& applyQuaternion(const Quaternion& q);
  Vector3& transformDirection(const Matrix4& m);
  Vector3& divide(const Vector3& v);
  Vector3& divideScalar(double scalar);
  Vector3& min(const Vector3& v);
  Vector3& max(const Vector3& v);
  Vector3& clamp(const Vector3& min, const Vector3& max);
  Vector3& clampScalar(double minVal, double maxVal);
  Vector3& clampLength(double min, double max);
  Vector3& floor();
  Vector3& ceil();
  Vector3& round();
  Vector3& roundToZero();
  Vector3& negate();
  double dot(const Vector3& v) const;
  double lengthSq() const;
  double length() const;
  double manhattanLength() const;
  Vector3& normalize();
  Vector3& setLength(double length);
  Vector3& lerp(const Vector3& v, double alpha);
  Vector3& lerpVectors(const Vector3& v1, const Vector3& v2, double alpha);
  Vector3& cross(const Vector3& v);
  Vector3& crossVectors(const Vector3& a, const Vector3& b);
  Vector3& projectOnVector(const Vector3& v);
  Vector3& projectOnPlane(const Vector3& planeNormal);
  Vector3& reflect(const Vector3& normal);
  double angleTo(const Vector3& v) const;
  double distanceTo(const Vector3& v) const;
  double distanceToSquared(const Vector3& v) const;
  double manhattanDistanceTo(const Vector3& v) const;
  Vector3& setFromSpherical(const Spherical& s);
  Vector3& setFromSphericalCoords(double radius, double phi, double theta);
  Vector3& setFromCylindrical(const Cylindrical& c);
  Vector3& setFromCylindricalCoords(double radius, double theta, double y);
  Vector3& setFromMatrixPosition(const Matrix4& m);
  Vector3& setFromMatrixScale(const Matrix4& m);
  Vector3& setFromMatrixColumn(const Matrix4& m, int index);
  Vector3& setFromMatrix3Column(const Matrix3& m, int index);
  Vector3& setFromEuler(const Euler& e);
  Vector3& setFromColor(const Color& c);
  bool equals(const Vector3& v) const;
  Vector3& fromArray(std::span<const double> array, int offset = 0.0);
  Vector3& random();
  Vector3& randomDirection();
};

class Vector4 {
 public:
  double x = 0, y = 0, z = 0, w = 1;
  Vector4() = default;
  Vector4(double x_, double y_, double z_, double w_ = 1) : x(x_), y(y_), z(z_), w(w_) {}
  double width() const { return z; }
  double height() const { return w; }
  void width(double value) { z = value; }
  void height(double value) { w = value; }
  /** From a Vector3: a missing w reads as 1, as r180's copy does. */
  Vector4& copy(const Vector3& v) {
    x = v.x;
    y = v.y;
    z = v.z;
    w = 1;
    return *this;
  }
  template <class A> Vector4& fromBufferAttribute(const A& attribute, int index) {
    x = attribute.getX(index);
    y = attribute.getY(index);
    z = attribute.getZ(index);
    w = attribute.getW(index);
    return *this;
  }
  template <class T> T& toArray(T& array, int offset = 0) const {
    array[offset] = x;
    array[offset + 1] = y;
    array[offset + 2] = z;
    array[offset + 3] = w;
    return array;
  }
  Vector4& set(double x, double y, double z, double w);
  Vector4& setScalar(double scalar);
  Vector4& setX(double x);
  Vector4& setY(double y);
  Vector4& setZ(double z);
  Vector4& setW(double w);
  Vector4& setComponent(int index, double value);
  double getComponent(int index) const;
  Vector4 clone() const;
  Vector4& copy(const Vector4& v);
  Vector4& add(const Vector4& v);
  Vector4& addScalar(double s);
  Vector4& addVectors(const Vector4& a, const Vector4& b);
  Vector4& addScaledVector(const Vector4& v, double s);
  Vector4& sub(const Vector4& v);
  Vector4& subScalar(double s);
  Vector4& subVectors(const Vector4& a, const Vector4& b);
  Vector4& multiply(const Vector4& v);
  Vector4& multiplyScalar(double scalar);
  Vector4& applyMatrix4(const Matrix4& m);
  Vector4& divide(const Vector4& v);
  Vector4& divideScalar(double scalar);
  Vector4& setAxisAngleFromQuaternion(const Quaternion& q);
  Vector4& setAxisAngleFromRotationMatrix(const Matrix4& m);
  Vector4& setFromMatrixPosition(const Matrix4& m);
  Vector4& min(const Vector4& v);
  Vector4& max(const Vector4& v);
  Vector4& clamp(const Vector4& min, const Vector4& max);
  Vector4& clampScalar(double minVal, double maxVal);
  Vector4& clampLength(double min, double max);
  Vector4& floor();
  Vector4& ceil();
  Vector4& round();
  Vector4& roundToZero();
  Vector4& negate();
  double dot(const Vector4& v) const;
  double lengthSq() const;
  double length() const;
  double manhattanLength() const;
  Vector4& normalize();
  Vector4& setLength(double length);
  Vector4& lerp(const Vector4& v, double alpha);
  Vector4& lerpVectors(const Vector4& v1, const Vector4& v2, double alpha);
  bool equals(const Vector4& v) const;
  Vector4& fromArray(std::span<const double> array, int offset = 0.0);
  Vector4& random();
};

class Quaternion {
 public:
  double _x = 0, _y = 0, _z = 0, _w = 1;
  Quaternion() = default;
  Quaternion(double x, double y, double z, double w = 1) : _x(x), _y(y), _z(z), _w(w) {}
  // (the numbers, never the callback: a node's watch stays on the node's own quaternion)
  Quaternion(const Quaternion& o) : _x(o._x), _y(o._y), _z(o._z), _w(o._w) {}
  Quaternion& operator=(const Quaternion& o) {
    _x = o._x;
    _y = o._y;
    _z = o._z;
    _w = o._w;
    return *this;
  }
  double x() const { return _x; }
  double y() const { return _y; }
  double z() const { return _z; }
  double w() const { return _w; }
  void x(double value) { _x = value; _changed(); }
  void y(double value) { _y = value; _changed(); }
  void z(double value) { _z = value; _changed(); }
  void w(double value) { _w = value; _changed(); }
  template <class A> Quaternion& fromBufferAttribute(const A& attribute, int index) {
    _x = attribute.getX(index);
    _y = attribute.getY(index);
    _z = attribute.getZ(index);
    _w = attribute.getW(index);
    _changed();
    return *this;
  }
  template <class T> T& toArray(T& array, int offset = 0) const {
    array[offset] = _x;
    array[offset + 1] = _y;
    array[offset + 2] = _z;
    array[offset + 3] = _w;
    return array;
  }
  template <class T> static T& multiplyQuaternionsFlat(T& dst, int dstOffset, std::span<const double> src0, int srcOffset0, std::span<const double> src1, int srcOffset1) {
    const double x0 = src0[srcOffset0], y0 = src0[srcOffset0 + 1], z0 = src0[srcOffset0 + 2], w0 = src0[srcOffset0 + 3];
    const double x1 = src1[srcOffset1], y1 = src1[srcOffset1 + 1], z1 = src1[srcOffset1 + 2], w1 = src1[srcOffset1 + 3];
    dst[dstOffset] = x0 * w1 + w0 * x1 + y0 * z1 - z0 * y1;
    dst[dstOffset + 1] = y0 * w1 + w0 * y1 + z0 * x1 - x0 * z1;
    dst[dstOffset + 2] = z0 * w1 + w0 * z1 + x0 * y1 - y0 * x1;
    dst[dstOffset + 3] = w0 * w1 - x0 * x1 - y0 * y1 - z0 * z1;
    return dst;
  }
  static void slerpFlat(std::span<double> dst, int dstOffset, std::span<const double> src0, int srcOffset0, std::span<const double> src1, int srcOffset1, double t);
  Quaternion& _onChange(std::function<void()> callback) {
    _onChangeCallback = std::move(callback);
    return *this;
  }
  std::function<void()> _onChangeCallback;
  void _changed() const { if (_onChangeCallback) _onChangeCallback(); }
  Quaternion& set(double x, double y, double z, double w);
  Quaternion clone() const;
  Quaternion& copy(const Quaternion& quaternion);
  Quaternion& setFromEuler(const Euler& euler, bool update = true);
  Quaternion& setFromAxisAngle(const Vector3& axis, double angle);
  Quaternion& setFromRotationMatrix(const Matrix4& m);
  Quaternion& setFromUnitVectors(const Vector3& vFrom, const Vector3& vTo);
  double angleTo(const Quaternion& q) const;
  Quaternion& rotateTowards(const Quaternion& q, double step);
  Quaternion& identity();
  Quaternion& invert();
  Quaternion& conjugate();
  double dot(const Quaternion& v) const;
  double lengthSq() const;
  double length() const;
  Quaternion& normalize();
  Quaternion& multiply(const Quaternion& q);
  Quaternion& premultiply(const Quaternion& q);
  Quaternion& multiplyQuaternions(const Quaternion& a, const Quaternion& b);
  Quaternion& slerp(const Quaternion& qb, double t);
  Quaternion& slerpQuaternions(const Quaternion& qa, const Quaternion& qb, double t);
  Quaternion& random();
  bool equals(const Quaternion& quaternion) const;
  Quaternion& fromArray(std::span<const double> array, int offset = 0.0);
};

class Euler {
 public:
  double _x = 0, _y = 0, _z = 0;
  EulerOrder _order = EulerOrder::XYZ;
  static constexpr EulerOrder DEFAULT_ORDER = EulerOrder::XYZ;
  Euler() = default;
  Euler(double x, double y, double z, EulerOrder order = DEFAULT_ORDER) : _x(x), _y(y), _z(z), _order(order) {}
  // (the numbers, never the callback)
  Euler(const Euler& o) : _x(o._x), _y(o._y), _z(o._z), _order(o._order) {}
  Euler& operator=(const Euler& o) {
    _x = o._x;
    _y = o._y;
    _z = o._z;
    _order = o._order;
    return *this;
  }
  double x() const { return _x; }
  double y() const { return _y; }
  double z() const { return _z; }
  EulerOrder order() const { return _order; }
  void x(double value) { _x = value; _changed(); }
  void y(double value) { _y = value; _changed(); }
  void z(double value) { _z = value; _changed(); }
  void order(EulerOrder value) { _order = value; _changed(); }
  /** x, y, z and, if there is one, an order. */
  Euler& fromArray(std::span<const double> array, std::optional<EulerOrder> order = std::nullopt);
  Euler& _onChange(std::function<void()> callback) {
    _onChangeCallback = std::move(callback);
    return *this;
  }
  std::function<void()> _onChangeCallback;
  void _changed() const { if (_onChangeCallback) _onChangeCallback(); }
  Euler& set(double x, double y, double z, std::optional<EulerOrder> order = std::nullopt);
  Euler clone() const;
  Euler& copy(const Euler& euler);
  Euler& setFromRotationMatrix(const Matrix4& m, std::optional<EulerOrder> order = std::nullopt, bool update = true);
  Euler& setFromQuaternion(const Quaternion& q, std::optional<EulerOrder> order = std::nullopt, bool update = true);
  Euler& setFromVector3(const Vector3& v, std::optional<EulerOrder> order = std::nullopt);
  Euler& reorder(EulerOrder newOrder);
  bool equals(const Euler& euler) const;
};

class Matrix3 {
 public:
  std::array<double, 9> elements{1, 0, 0, 0, 1, 0, 0, 0, 1};
  Matrix3() = default;
  Matrix3(double n11, double n12, double n13, double n21, double n22, double n23, double n31, double n32, double n33) { set(n11, n12, n13, n21, n22, n23, n31, n32, n33); }
  template <class T> T& toArray(T& array, int offset = 0) const {
    for (int i = 0; i < 9; i++) array[offset + i] = elements[i];
    return array;
  }
  Matrix3& makeTranslation(const Vector2& v);
  Matrix3& transposeIntoArray(std::span<double> r);
  Matrix3& set(double n11, double n12, double n13, double n21, double n22, double n23, double n31, double n32, double n33);
  Matrix3& identity();
  Matrix3& copy(const Matrix3& m);
  Matrix3& extractBasis(Vector3& xAxis, Vector3& yAxis, Vector3& zAxis);
  Matrix3& setFromMatrix4(const Matrix4& m);
  Matrix3& multiply(const Matrix3& m);
  Matrix3& premultiply(const Matrix3& m);
  Matrix3& multiplyMatrices(const Matrix3& a, const Matrix3& b);
  Matrix3& multiplyScalar(double s);
  double determinant() const;
  Matrix3& invert();
  Matrix3& transpose();
  Matrix3& getNormalMatrix(const Matrix4& matrix4);
  Matrix3& setUvTransform(double tx, double ty, double sx, double sy, double rotation, double cx, double cy);
  Matrix3& scale(double sx, double sy);
  Matrix3& rotate(double theta);
  Matrix3& translate(double tx, double ty);
  Matrix3& makeTranslation(double x, double y);
  Matrix3& makeRotation(double theta);
  Matrix3& makeScale(double x, double y);
  bool equals(const Matrix3& matrix) const;
  Matrix3& fromArray(std::span<const double> array, int offset = 0.0);
  Matrix3 clone() const;
};

class Matrix4 {
 public:
  std::array<double, 16> elements{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Matrix4() = default;
  Matrix4(double n11, double n12, double n13, double n14, double n21, double n22, double n23, double n24, double n31, double n32, double n33, double n34, double n41, double n42, double n43, double n44) { set(n11, n12, n13, n14, n21, n22, n23, n24, n31, n32, n33, n34, n41, n42, n43, n44); }
  template <class T> T& toArray(T& array, int offset = 0) const {
    for (int i = 0; i < 16; i++) array[offset + i] = elements[i];
    return array;
  }
  Matrix4& setPosition(const Vector3& v);
  Matrix4& makeTranslation(const Vector3& v);
  Matrix4& set(double n11, double n12, double n13, double n14, double n21, double n22, double n23, double n24, double n31, double n32, double n33, double n34, double n41, double n42, double n43, double n44);
  Matrix4& identity();
  Matrix4 clone() const;
  Matrix4& copy(const Matrix4& m);
  Matrix4& copyPosition(const Matrix4& m);
  Matrix4& setFromMatrix3(const Matrix3& m);
  Matrix4& extractBasis(Vector3& xAxis, Vector3& yAxis, Vector3& zAxis);
  Matrix4& makeBasis(const Vector3& xAxis, const Vector3& yAxis, const Vector3& zAxis);
  Matrix4& extractRotation(const Matrix4& m);
  Matrix4& makeRotationFromEuler(const Euler& euler);
  Matrix4& makeRotationFromQuaternion(const Quaternion& q);
  Matrix4& lookAt(const Vector3& eye, const Vector3& target, const Vector3& up);
  Matrix4& multiply(const Matrix4& m);
  Matrix4& premultiply(const Matrix4& m);
  Matrix4& multiplyMatrices(const Matrix4& a, const Matrix4& b);
  Matrix4& multiplyScalar(double s);
  double determinant() const;
  Matrix4& transpose();
  Matrix4& setPosition(double x, double y, double z);
  Matrix4& invert();
  Matrix4& scale(const Vector3& v);
  double getMaxScaleOnAxis() const;
  Matrix4& makeTranslation(double x, double y, double z);
  Matrix4& makeRotationX(double theta);
  Matrix4& makeRotationY(double theta);
  Matrix4& makeRotationZ(double theta);
  Matrix4& makeRotationAxis(const Vector3& axis, double angle);
  Matrix4& makeScale(double x, double y, double z);
  Matrix4& makeShear(double xy, double xz, double yx, double yz, double zx, double zy);
  Matrix4& compose(const Vector3& position, const Quaternion& quaternion, const Vector3& scale);
  Matrix4& decompose(Vector3& position, Quaternion& quaternion, Vector3& scale);
  Matrix4& makePerspective(double left, double right, double top, double bottom, double near, double far, CoordinateSystem coordinateSystem = CoordinateSystem::webgl, bool reversedDepth = false);
  Matrix4& makeOrthographic(double left, double right, double top, double bottom, double near, double far, CoordinateSystem coordinateSystem = CoordinateSystem::webgl, bool reversedDepth = false);
  bool equals(const Matrix4& matrix) const;
  Matrix4& fromArray(std::span<const double> array, int offset = 0.0);
};

class Color {
 public:
  double r = 1, g = 1, b = 1;
  /** r180's colour keywords, lower case. */
  static const std::map<std::string, double, std::less<>>& NAMES();
  Color() = default;
  /** A hex number. */
  explicit Color(double hex) { set(hex); }
  /** A CSS string. */
  explicit Color(std::string_view style) { set(style); }
  Color(double r_, double g_, double b_) { setRGB(r_, g_, b_); }
  Color& set(const Color& value) { return copy(value); }
  Color& set(double hex) { return setHex(hex); }
  Color& set(std::string_view style) { return setStyle(style); }
  Color& set(double r_, double g_, double b_) { return setRGB(r_, g_, b_); }
  template <class A> Color& fromBufferAttribute(const A& attribute, int index) {
    r = attribute.getX(index);
    g = attribute.getY(index);
    b = attribute.getZ(index);
    return *this;
  }
  template <class T> T& toArray(T& array, int offset = 0) const {
    array[offset] = r;
    array[offset + 1] = g;
    array[offset + 2] = b;
    return array;
  }
  Color& setScalar(double scalar);
  Color& setHex(double hex, ColorSpace colorSpace = ColorSpace::srgb);
  Color& setRGB(double r, double g, double b, ColorSpace colorSpace = working_color_space());
  Color& setHSL(double h, double s, double l, ColorSpace colorSpace = working_color_space());
  Color& setStyle(std::string_view style, ColorSpace colorSpace = ColorSpace::srgb);
  Color& setColorName(std::string_view style, ColorSpace colorSpace = ColorSpace::srgb);
  Color clone() const;
  Color& copy(const Color& color);
  Color& copySRGBToLinear(const Color& color);
  Color& copyLinearToSRGB(const Color& color);
  Color& convertSRGBToLinear();
  Color& convertLinearToSRGB();
  double getHex(ColorSpace colorSpace = ColorSpace::srgb) const;
  std::string getHexString(ColorSpace colorSpace = ColorSpace::srgb) const;
  HSL& getHSL(HSL& target, ColorSpace colorSpace = working_color_space()) const;
  RGB& getRGB(RGB& target, ColorSpace colorSpace = working_color_space()) const;
  std::string getStyle(ColorSpace colorSpace = ColorSpace::srgb) const;
  Color& offsetHSL(double h, double s, double l);
  Color& add(const Color& color);
  Color& addColors(const Color& color1, const Color& color2);
  Color& addScalar(double s);
  Color& sub(const Color& color);
  Color& multiply(const Color& color);
  Color& multiplyScalar(double s);
  Color& lerp(const Color& color, double alpha);
  Color& lerpColors(const Color& color1, const Color& color2, double alpha);
  Color& lerpHSL(const Color& color, double alpha);
  Color& setFromVector3(const Vector3& v);
  Color& applyMatrix3(const Matrix3& m);
  bool equals(const Color& c) const;
  Color& fromArray(std::span<const double> array, int offset = 0.0);
};

class Box3 {
 public:
  Vector3 min{kInf, kInf, kInf};
  Vector3 max{-kInf, -kInf, -kInf};
  Box3() = default;
  Box3(const Vector3& min_, const Vector3& max_) : min(min_), max(max_) {}
  template <class A> Box3& setFromBufferAttribute(const A& attribute) {
    makeEmpty();
    Vector3 v;
    for (int i = 0, il = static_cast<int>(attribute.count); i < il; i++) expandByPoint(v.fromBufferAttribute(attribute, i));
    return *this;
  }
  Box3& set(const Vector3& min, const Vector3& max);
  Box3& setFromArray(std::span<const double> array);
  Box3& setFromPoints(std::span<const Vector3> points);
  Box3& setFromCenterAndSize(const Vector3& center, const Vector3& size);
  Box3& setFromObject(Node& object, bool precise = false);
  Box3 clone() const;
  Box3& copy(const Box3& box);
  Box3& makeEmpty();
  bool isEmpty() const;
  Vector3& getCenter(Vector3& target) const;
  Vector3& getSize(Vector3& target) const;
  Box3& expandByPoint(const Vector3& point);
  Box3& expandByVector(const Vector3& vector);
  Box3& expandByScalar(double scalar);
  Box3& expandByObject(Node& object, bool precise = false);
  bool containsPoint(const Vector3& point) const;
  bool containsBox(const Box3& box) const;
  Vector3& getParameter(const Vector3& point, Vector3& target) const;
  bool intersectsBox(const Box3& box) const;
  bool intersectsSphere(const Sphere& sphere) const;
  bool intersectsPlane(const Plane& plane) const;
  bool intersectsTriangle(const Triangle& triangle) const;
  Vector3& clampPoint(const Vector3& point, Vector3& target) const;
  double distanceToPoint(const Vector3& point) const;
  Sphere& getBoundingSphere(Sphere& target) const;
  Box3& intersect(const Box3& box);
  Box3& union_(const Box3& box);
  Box3& applyMatrix4(const Matrix4& matrix);
  Box3& translate(const Vector3& offset);
  bool equals(const Box3& box) const;
};

class Sphere {
 public:
  Vector3 center;
  double radius = -1;
  Sphere() = default;
  Sphere(const Vector3& center_, double radius_) : center(center_), radius(radius_) {}
  Sphere& set(const Vector3& center, double radius);
  Sphere& setFromPoints(std::span<const Vector3> points, const Vector3* optionalCenter = nullptr);
  Sphere& copy(const Sphere& sphere);
  bool isEmpty() const;
  Sphere& makeEmpty();
  bool containsPoint(const Vector3& point) const;
  double distanceToPoint(const Vector3& point) const;
  bool intersectsSphere(const Sphere& sphere) const;
  bool intersectsBox(const Box3& box) const;
  bool intersectsPlane(const Plane& plane) const;
  Vector3& clampPoint(const Vector3& point, Vector3& target) const;
  Box3& getBoundingBox(Box3& target) const;
  Sphere& applyMatrix4(const Matrix4& matrix);
  Sphere& translate(const Vector3& offset);
  Sphere& expandByPoint(const Vector3& point);
  Sphere& union_(const Sphere& sphere);
  bool equals(const Sphere& sphere) const;
  Sphere clone() const;
};

class Plane {
 public:
  Vector3 normal{1, 0, 0};
  double constant = 0;
  Plane() = default;
  Plane(const Vector3& normal_, double constant_) : normal(normal_), constant(constant_) {}
  Plane& set(const Vector3& normal, double constant);
  Plane& setComponents(double x, double y, double z, double w);
  Plane& setFromNormalAndCoplanarPoint(const Vector3& normal, const Vector3& point);
  Plane& setFromCoplanarPoints(const Vector3& a, const Vector3& b, const Vector3& c);
  Plane& copy(const Plane& plane);
  Plane& normalize();
  Plane& negate();
  double distanceToPoint(const Vector3& point) const;
  double distanceToSphere(const Sphere& sphere) const;
  Vector3& projectPoint(const Vector3& point, Vector3& target) const;
  Vector3* intersectLine(const Line3& line, Vector3& target) const;
  bool intersectsLine(const Line3& line) const;
  bool intersectsBox(const Box3& box) const;
  bool intersectsSphere(const Sphere& sphere) const;
  Vector3& coplanarPoint(Vector3& target) const;
  Plane& applyMatrix4(const Matrix4& matrix, const Matrix3* optionalNormalMatrix = nullptr);
  Plane& translate(const Vector3& offset);
  bool equals(const Plane& plane) const;
  Plane clone() const;
};

class Frustum {
 public:
  std::array<Plane, 6> planes;
  Frustum() = default;
  Frustum(const Plane& p0, const Plane& p1, const Plane& p2, const Plane& p3, const Plane& p4, const Plane& p5) { set(p0, p1, p2, p3, p4, p5); }
  Frustum& set(const Plane& p0, const Plane& p1, const Plane& p2, const Plane& p3, const Plane& p4, const Plane& p5);
  Frustum& copy(const Frustum& frustum);
  Frustum& setFromProjectionMatrix(const Matrix4& m, CoordinateSystem coordinateSystem = CoordinateSystem::webgl, bool reversedDepth = false);
  bool intersectsObject(Node& object) const;
  bool intersectsSprite(const Billboard& sprite) const;
  bool intersectsSphere(const Sphere& sphere) const;
  bool intersectsBox(const Box3& box) const;
  bool containsPoint(const Vector3& point) const;
  Frustum clone() const;
};

class Ray {
 public:
  Vector3 origin;
  Vector3 direction{0, 0, -1};
  Ray() = default;
  Ray(const Vector3& origin_, const Vector3& direction_) : origin(origin_), direction(direction_) {}
  Ray& set(const Vector3& origin, const Vector3& direction);
  Ray& copy(const Ray& ray);
  Vector3& at(double t, Vector3& target) const;
  Ray& lookAt(const Vector3& v);
  Ray& recast(double t);
  Vector3& closestPointToPoint(const Vector3& point, Vector3& target) const;
  double distanceToPoint(const Vector3& point) const;
  double distanceSqToPoint(const Vector3& point) const;
  double distanceSqToSegment(const Vector3& v0, const Vector3& v1, Vector3* optionalPointOnRay, Vector3* optionalPointOnSegment) const;
  Vector3* intersectSphere(const Sphere& sphere, Vector3& target) const;
  bool intersectsSphere(const Sphere& sphere) const;
  std::optional<double> distanceToPlane(const Plane& plane) const;
  Vector3* intersectPlane(const Plane& plane, Vector3& target) const;
  bool intersectsPlane(const Plane& plane) const;
  Vector3* intersectBox(const Box3& box, Vector3& target) const;
  bool intersectsBox(const Box3& box) const;
  Vector3* intersectTriangle(const Vector3& a, const Vector3& b, const Vector3& c, bool backfaceCulling, Vector3& target) const;
  Ray& applyMatrix4(const Matrix4& matrix4);
  bool equals(const Ray& ray) const;
  Ray clone() const;
};

/** What intersectLine reads: r180's Line3. */
struct Line3 {
  Vector3 start, end;
  Vector3& delta(Vector3& target) const { return target.subVectors(end, start); }
};
/** A triangle's corners. */
struct Triangle {
  Vector3 a, b, c;
};

struct ColorSpaceDefinition {
  const std::array<double, 6>* primaries;
  std::array<double, 2> whitePoint;
  ColorTransfer transfer;
  Matrix3 toXYZ, fromXYZ;
  std::array<double, 3> luminanceCoefficients;
  std::optional<ColorSpace> unpackColorSpace, drawingBufferColorSpace;
};
struct ColorManagement {
  bool enabled = true;
  ColorSpace workingColorSpace = ColorSpace::linear;
  const ColorSpaceDefinition& space(ColorSpace colorSpace) const;
  Color& convert(Color& color, ColorSpace sourceColorSpace, ColorSpace targetColorSpace) const;
  Color& workingToColorSpace(Color& color, ColorSpace targetColorSpace) const;
  Color& colorSpaceToWorking(Color& color, ColorSpace sourceColorSpace) const;
  const std::array<double, 6>& getPrimaries(ColorSpace colorSpace) const;
  ColorTransfer getTransfer(ColorSpace colorSpace) const;
  std::string_view getToneMappingMode(ColorSpace colorSpace) const;
  Vector3& getLuminanceCoefficients(Vector3& target, std::optional<ColorSpace> colorSpace = std::nullopt) const;
  Matrix3& _getMatrix(Matrix3& targetMatrix, ColorSpace sourceColorSpace, ColorSpace targetColorSpace) const;
  ColorSpace _getDrawingBufferColorSpace(ColorSpace colorSpace) const;
  ColorSpace _getUnpackColorSpace(std::optional<ColorSpace> colorSpace = std::nullopt) const;
};
extern ColorManagement colorManagement;

}  // namespace keel::lit
