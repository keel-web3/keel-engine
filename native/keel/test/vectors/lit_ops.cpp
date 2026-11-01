// The ops behind packages/lit: vectors/tools/lit-ops.ts, op for op. A sweep runs a list of methods over drawn inputs and digests
// every number they give; the two files carry the same list.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/lit_math.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::lit;

using R = Draw;

std::vector<double> OUT;
void put(double x) { OUT.push_back(std::isnan(x) ? std::numeric_limits<double>::quiet_NaN() : x); }
template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
void PN(double x) { put(x); }
void PB(bool x) { put(x ? 1 : 0); }
void PS(const std::string& t) {
  for (const char c : t) put(static_cast<unsigned char>(c));
}
void P2(const Vector2& v) { put(v.x); put(v.y); }
void P3(const Vector3& v) { put(v.x); put(v.y); put(v.z); }
void P4(const Vector4& v) { put(v.x); put(v.y); put(v.z); put(v.w); }
void PQ(const Quaternion& q) { put(q._x); put(q._y); put(q._z); put(q._w); }
void PE(const Euler& e) { put(e._x); put(e._y); put(e._z); put(static_cast<int>(e._order)); }
void PM3(const Matrix3& m) { for (const double x : m.elements) put(x); }
void PM4(const Matrix4& m) { for (const double x : m.elements) put(x); }
void PC(const Color& c) { put(c.r); put(c.g); put(c.b); }
void PBX(const Box3& b) { P3(b.min); P3(b.max); }
void PSP(const Sphere& o) { P3(o.center); put(o.radius); }
void PPL(const Plane& l) { P3(l.normal); put(l.constant); }
void PRY(const Ray& o) { P3(o.origin); P3(o.direction); }
void PFR(const Frustum& f) { for (const Plane& l : f.planes) PPL(l); }
void PHSL(const HSL& h) { put(h.h); put(h.s); put(h.l); }
void PRGB(const RGB& c) { put(c.r); put(c.g); put(c.b); }
void PQY(const Vector3* v) {
  if (v) { put(1); P3(*v); } else put(-9);
}
void PNY(std::optional<double> x) { put(x ? *x : -9); }

double sc(R& r) { return (r() - 0.5) * 8; }
Vector2 v2(R& r) { const double x = sc(r), y = sc(r); return Vector2(x, y); }
Vector3 v3(R& r) { const double x = sc(r), y = sc(r), z = sc(r); return Vector3(x, y, z); }
Vector4 v4(R& r) { const double x = sc(r), y = sc(r), z = sc(r), w = sc(r); return Vector4(x, y, z, w); }
Quaternion qu(R& r) { const double x = sc(r), y = sc(r), z = sc(r), w = sc(r); return Quaternion(x, y, z, w).normalize(); }
Euler eu(R& r) { const double x = sc(r), y = sc(r), z = sc(r), o = std::floor(r() * 6); return Euler(x, y, z, static_cast<EulerOrder>(static_cast<int>(o))); }
Matrix3 m3(R& r) { std::array<double, 9> a{}; for (double& x : a) x = sc(r); return Matrix3().fromArray(a); }
Matrix4 m4(R& r) { const Vector3 p = v3(r); const Quaternion q = qu(r); const Vector3 o = v3(r); return Matrix4().compose(p, q, o); }
Matrix4 MR(const Quaternion& q) { return Matrix4().makeRotationFromQuaternion(q); }
EulerOrder EO(int i) { return static_cast<EulerOrder>(i); }
CoordinateSystem CS(int i) { return i ? CoordinateSystem::webgpu : CoordinateSystem::webgl; }
ColorSpace CSP(int i) { return static_cast<ColorSpace>(i); }
template <class... A> std::vector<Vector3> PTS(const A&... a) { return {a...}; }
template <class... A> std::vector<double> ARR(const A&... a) { return {a...}; }
Line3 LN(const Vector3& a, const Vector3& b) { return {a, b}; }
Triangle TR(const Vector3& a, const Vector3& b, const Vector3& c) { return {a, b, c}; }
#define P3R(x) P3(x)

void sweep_vector2(R& r) {
  const Vector2 u = v2(r);
  const Vector2 w = v2(r);
  const Vector2 lo = v2(r);
  const Matrix3 k = m3(r);
  const double s = sc(r);
  const double t = r();
  P2(u.clone().add(w)); P2(u.clone().addScalar(s)); P2(u.clone().addVectors(u, w)); P2(u.clone().addScaledVector(w, s));
  P2(u.clone().sub(w)); P2(u.clone().subScalar(s)); P2(u.clone().subVectors(u, w)); P2(u.clone().multiply(w)); P2(u.clone().multiplyScalar(s));
  P2(u.clone().divide(w)); P2(u.clone().divideScalar(s)); P2(u.clone().applyMatrix3(k)); P2(u.clone().min(w)); P2(u.clone().max(w));
  P2(u.clone().clamp(lo, lo.clone().addScalar(2))); P2(u.clone().clampScalar(-1, 1)); P2(u.clone().clampLength(0.5, 2)); P2(u.clone().floor()); P2(u.clone().ceil());
  P2(u.clone().round()); P2(u.clone().roundToZero()); P2(u.clone().negate()); P2(u.clone().normalize()); P2(u.clone().setLength(s)); P2(u.clone().lerp(w, t));
  P2(u.clone().lerpVectors(u, w, t)); P2(u.clone().rotateAround(w, s));
  PN(u.dot(w)); PN(u.cross(w)); PN(u.lengthSq()); PN(u.length()); PN(u.manhattanLength()); PN(u.angle()); PN(u.angleTo(w)); PN(u.distanceTo(w)); PN(u.distanceToSquared(w)); PN(u.manhattanDistanceTo(w));
}
void sweep_vector3(R& r) {
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 lo = v3(r);
  const Vector3 n = v3(r).normalize();
  const Matrix3 k = m3(r);
  const Matrix4 m = m4(r);
  const Quaternion q = qu(r);
  const Euler e = eu(r);
  const double s = sc(r);
  const double t = r();
  P3(a.clone().add(b)); P3(a.clone().addScalar(s)); P3(a.clone().addVectors(a, b)); P3(a.clone().addScaledVector(b, s)); P3(a.clone().sub(b)); P3(a.clone().subScalar(s)); P3(a.clone().subVectors(a, b));
  P3(a.clone().multiply(b)); P3(a.clone().multiplyScalar(s)); P3(a.clone().multiplyVectors(a, b)); P3(a.clone().applyEuler(e)); P3(a.clone().applyAxisAngle(n, s)); P3(a.clone().applyMatrix3(k)); P3(a.clone().applyNormalMatrix(k));
  P3(a.clone().applyMatrix4(m)); P3(a.clone().applyQuaternion(q)); P3(a.clone().transformDirection(m)); P3(a.clone().divide(b)); P3(a.clone().divideScalar(s)); P3(a.clone().min(b)); P3(a.clone().max(b));
  P3(a.clone().clamp(lo, lo.clone().addScalar(2))); P3(a.clone().clampScalar(-1, 1)); P3(a.clone().clampLength(0.5, 2)); P3(a.clone().floor()); P3(a.clone().ceil()); P3(a.clone().round()); P3(a.clone().roundToZero()); P3(a.clone().negate());
  P3(a.clone().normalize()); P3(a.clone().setLength(s)); P3(a.clone().lerp(b, t)); P3(a.clone().lerpVectors(a, b, t)); P3(a.clone().cross(b)); P3(a.clone().crossVectors(a, b)); P3(a.clone().projectOnVector(b)); P3(a.clone().projectOnPlane(n)); P3(a.clone().reflect(n));
  P3(a.clone().setFromSphericalCoords(s, t, a.x)); P3(a.clone().setFromCylindricalCoords(s, t, a.y)); P3(a.clone().setFromMatrixPosition(m)); P3(a.clone().setFromMatrixScale(m)); P3(a.clone().setFromMatrixColumn(m, 2)); P3(a.clone().setFromMatrix3Column(k, 1));
  P3(a.clone().setFromEuler(e)); P3(a.clone().setFromColor(Color(a.x, a.y, a.z)));
  PN(a.dot(b)); PN(a.lengthSq()); PN(a.length()); PN(a.manhattanLength()); PN(a.angleTo(b)); PN(a.distanceTo(b)); PN(a.distanceToSquared(b)); PN(a.manhattanDistanceTo(b));
}
void sweep_vector4(R& r) {
  const Vector4 a = v4(r);
  const Vector4 b = v4(r);
  const Vector4 lo = v4(r);
  const Matrix4 m = m4(r);
  const Quaternion q = qu(r);
  const double s = sc(r);
  const double t = r();
  P4(a.clone().add(b)); P4(a.clone().addScalar(s)); P4(a.clone().addVectors(a, b)); P4(a.clone().addScaledVector(b, s)); P4(a.clone().sub(b)); P4(a.clone().subScalar(s)); P4(a.clone().subVectors(a, b)); P4(a.clone().multiply(b));
  P4(a.clone().multiplyScalar(s)); P4(a.clone().applyMatrix4(m)); P4(a.clone().divide(b)); P4(a.clone().divideScalar(s)); P4(a.clone().setAxisAngleFromQuaternion(q)); P4(a.clone().setAxisAngleFromRotationMatrix(MR(q)));
  P4(a.clone().setFromMatrixPosition(m)); P4(a.clone().min(b)); P4(a.clone().max(b)); P4(a.clone().clamp(lo, lo.clone().addScalar(2))); P4(a.clone().clampScalar(-1, 1)); P4(a.clone().clampLength(0.5, 2)); P4(a.clone().floor()); P4(a.clone().ceil());
  P4(a.clone().round()); P4(a.clone().roundToZero()); P4(a.clone().negate()); P4(a.clone().normalize()); P4(a.clone().setLength(s)); P4(a.clone().lerp(b, t)); P4(a.clone().lerpVectors(a, b, t));
  PN(a.dot(b)); PN(a.lengthSq()); PN(a.length()); PN(a.manhattanLength());
}
void sweep_quaternion(R& r) {
  const Quaternion p = qu(r);
  const Quaternion q = qu(r);
  const Euler e = eu(r);
  const Vector3 a = v3(r).normalize();
  const Vector3 b = v3(r).normalize();
  const Matrix4 m = m4(r);
  const double s = sc(r);
  const double t = r();
  PQ(p.clone().setFromEuler(e)); PQ(p.clone().setFromAxisAngle(a, s)); PQ(p.clone().setFromRotationMatrix(MR(q))); PQ(p.clone().setFromRotationMatrix(m)); PQ(p.clone().setFromUnitVectors(a, b)); PQ(p.clone().rotateTowards(q, t));
  PQ(p.clone().identity()); PQ(p.clone().invert()); PQ(p.clone().conjugate()); PQ(p.clone().normalize()); PQ(p.clone().multiply(q)); PQ(p.clone().premultiply(q)); PQ(p.clone().multiplyQuaternions(p, q)); PQ(p.clone().slerp(q, t)); PQ(p.clone().slerpQuaternions(p, q, t));
  PQ(p.clone().slerp(p.clone().rotateTowards(q, 1e-9), t));
  PN(p.angleTo(q)); PN(p.dot(q)); PN(p.lengthSq()); PN(p.length());
}
void sweep_euler(R& r) {
  const Quaternion q = qu(r);
  const Matrix4 m = m4(r);
  const Vector3 a = v3(r);
  const Euler e = eu(r);
  PE(e.clone().setFromRotationMatrix(m)); PE(e.clone().setFromRotationMatrix(MR(q), EO(0))); PE(e.clone().setFromRotationMatrix(MR(q), EO(1))); PE(e.clone().setFromRotationMatrix(MR(q), EO(2)));
  PE(e.clone().setFromRotationMatrix(MR(q), EO(3))); PE(e.clone().setFromRotationMatrix(MR(q), EO(4))); PE(e.clone().setFromRotationMatrix(MR(q), EO(5))); PE(e.clone().setFromQuaternion(q));
  PE(e.clone().setFromQuaternion(q, EO(2))); PE(e.clone().setFromVector3(a)); PE(e.clone().setFromVector3(a, EO(4))); PE(e.clone().reorder(EO(3)));
}
void sweep_matrix3(R& r) {
  const Matrix3 k = m3(r);
  const Matrix3 l = m3(r);
  const Matrix4 m = m4(r);
  const double s = sc(r);
  const double t = sc(r);
  const double u = r();
  PM3(k.clone().multiply(l)); PM3(k.clone().premultiply(l)); PM3(k.clone().multiplyMatrices(k, l)); PM3(k.clone().multiplyScalar(s)); PN(k.determinant()); PM3(k.clone().invert()); PM3(k.clone().transpose()); PM3(k.clone().getNormalMatrix(m));
  PM3(k.clone().setUvTransform(s, t, u, s, t, u, s)); PM3(k.clone().scale(s, t)); PM3(k.clone().rotate(s)); PM3(k.clone().translate(s, t)); PM3(k.clone().makeTranslation(s, t)); PM3(k.clone().makeRotation(s)); PM3(k.clone().makeScale(s, t));
}
void sweep_matrix4(R& r) {
  const Matrix4 m = m4(r);
  const Matrix4 l = m4(r);
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 c = v3(r);
  const Vector3 n = v3(r).normalize();
  const Quaternion q = qu(r);
  const Euler e = eu(r);
  const double s = sc(r);
  const double t = sc(r);
  const double f = 0.1 + r();
  PM4(m.clone().copyPosition(l)); PM4(m.clone().makeBasis(a, b, c)); PM4(m.clone().extractRotation(l)); PM4(m.clone().makeRotationFromEuler(e)); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(1)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(2))));
  PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(3)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(4)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(5)))); PM4(m.clone().makeRotationFromQuaternion(q)); PM4(m.clone().lookAt(a, b, c)); PM4(m.clone().lookAt(a, a, c));
  PM4(m.clone().multiply(l)); PM4(m.clone().premultiply(l)); PM4(m.clone().multiplyMatrices(m, l)); PM4(m.clone().multiplyScalar(s)); PN(m.determinant()); PM4(m.clone().transpose()); PM4(m.clone().setPosition(s, t, f)); PM4(m.clone().setPosition(a)); PM4(m.clone().invert()); PM4(m.clone().scale(a)); PN(m.getMaxScaleOnAxis());
  PM4(m.clone().makeTranslation(s, t, f)); PM4(m.clone().makeTranslation(a)); PM4(m.clone().makeRotationX(s)); PM4(m.clone().makeRotationY(s)); PM4(m.clone().makeRotationZ(s)); PM4(m.clone().makeRotationAxis(n, s)); PM4(m.clone().makeScale(s, t, f)); PM4(m.clone().makeShear(s, t, f, s, t, f)); PM4(m.clone().compose(a, q, b));
  PM4(m.clone().makePerspective(-f, f, f, -f, f, 10 + f)); PM4(m.clone().makePerspective(-f, f, f, -f, f, 10 + f, CS(1))); PM4(m.clone().makeOrthographic(-f, f, f, -f, f, 10 + f)); PM4(m.clone().makeOrthographic(-f, f, f, -f, f, 10 + f, CS(1)));
  { Vector3 x = Vector3(); Vector3 y = Vector3(); Vector3 z = Vector3(); m.clone().extractBasis(x, y, z); P3(x); P3(y); P3(z); }
  { Vector3 x = Vector3(); Quaternion y = Quaternion(); Vector3 z = Vector3(); m.clone().decompose(x, y, z); P3(x); PQ(y); P3(z); }
}
void sweep_sphere(R& r) {
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 c = v3(r);
  const double s = r() * 3;
  const Sphere o = Sphere(a, s);
  const Sphere p = Sphere(b, r() * 2);
  const Box3 x = Box3().setFromCenterAndSize(c, b.clone().addScalar(5));
  const Plane l = Plane().setFromCoplanarPoints(a, b, c);
  PSP(o.clone().setFromPoints(PTS(a, b, c, a.clone().negate()))); PSP(o.clone().setFromPoints(PTS(a, b, c, a.clone().negate()), &c)); PSP(o.clone().makeEmpty()); PSP(o.clone().translate(a)); PSP(o.clone().expandByPoint(c)); PSP(o.clone().union_(p)); PSP(o.clone().applyMatrix4(m4(r)));
  PB(o.isEmpty()); PB(o.containsPoint(b)); PN(o.distanceToPoint(c)); PB(o.intersectsSphere(p)); PB(o.intersectsBox(x)); PB(o.intersectsPlane(l));
  { Vector3 t = Vector3(); P3(o.clampPoint(c, t)); Box3 q = Box3(); PBX(o.getBoundingBox(q)); }
}
void sweep_plane(R& r) {
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 c = v3(r);
  const Vector3 d = v3(r);
  const Plane l = Plane().setFromCoplanarPoints(a, b, c);
  const Plane o = Plane().setFromNormalAndCoplanarPoint(d.clone().normalize(), a);
  const Sphere s = Sphere(c, r() * 2);
  const Box3 x = Box3().setFromCenterAndSize(d, a.clone().addScalar(5));
  const Matrix4 k = m4(r);
  PPL(l.clone().normalize()); PPL(l.clone().negate()); PPL(l.clone().translate(d)); PPL(l.clone().applyMatrix4(k)); PPL(o.clone().setComponents(a.x, a.y, a.z, b.x));
  PN(l.distanceToPoint(d)); PN(l.distanceToSphere(s)); PB(l.intersectsBox(x)); PB(l.intersectsSphere(s)); PB(l.intersectsLine(LN(a, d))); PB(l.intersectsLine(LN(d, b)));
  { Vector3 t = Vector3(); P3(l.projectPoint(d, t)); PQY(l.intersectLine(LN(a, d), t)); PQY(l.intersectLine(LN(d, d.clone().add(b)), t)); P3(l.coplanarPoint(t)); }
}
void sweep_box3(R& r) {
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 c = v3(r);
  const Vector3 d = v3(r);
  const Box3 x = Box3().setFromCenterAndSize(a, b.clone().addScalar(5));
  const Box3 y = Box3().setFromPoints(PTS(a, b, c, d));
  const Sphere s = Sphere(c, r() * 2);
  const Plane l = Plane().setFromCoplanarPoints(a, b, d);
  const Matrix4 k = m4(r);
  PBX(x.clone().setFromArray(ARR(a.x, b.y, c.z, d.x, a.y, b.z))); PBX(x.clone().makeEmpty()); PBX(x.clone().expandByPoint(c)); PBX(x.clone().expandByVector(d)); PBX(x.clone().expandByScalar(a.x)); PBX(x.clone().intersect(y)); PBX(x.clone().union_(y)); PBX(x.clone().applyMatrix4(k)); PBX(x.clone().translate(d));
  PB(x.isEmpty()); PB(x.containsPoint(c)); PB(x.containsBox(y)); PB(x.intersectsBox(y)); PB(x.intersectsSphere(s)); PB(x.intersectsPlane(l)); PB(x.intersectsTriangle(TR(a, c, d))); PB(x.intersectsTriangle(TR(c, d, b))); PN(x.distanceToPoint(c));
  { Vector3 t = Vector3(); P3(x.getCenter(t)); P3(x.getSize(t)); P3(x.getParameter(c, t)); P3(x.clampPoint(c, t)); Sphere q = Sphere(); PSP(x.getBoundingSphere(q)); }
}
void sweep_ray(R& r) {
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Vector3 c = v3(r);
  const Vector3 d = v3(r);
  const Ray o = Ray(a, b.clone().normalize());
  const Sphere s = Sphere(c, r() * 4);
  const Plane l = Plane().setFromCoplanarPoints(b, c, d);
  const Box3 x = Box3().setFromCenterAndSize(c, d.clone().addScalar(5));
  const Matrix4 k = m4(r);
  const double t = r() * 4;
  PRY(o.clone().lookAt(c)); PRY(o.clone().recast(t)); PRY(o.clone().applyMatrix4(k));
  PN(o.distanceToPoint(c)); PN(o.distanceSqToPoint(c)); PB(o.intersectsSphere(s)); PB(o.intersectsPlane(l)); PB(o.intersectsBox(x)); PNY(o.distanceToPlane(l));
  { Vector3 p = Vector3(); P3(o.at(t, p)); P3(o.closestPointToPoint(c, p)); PQY(o.intersectSphere(s, p)); PQY(o.intersectPlane(l, p)); PQY(o.intersectBox(x, p)); PQY(o.intersectTriangle(a, c, d, false, p)); PQY(o.intersectTriangle(c, d, b.clone().add(a), true, p)); PQY(o.intersectTriangle(a.clone().add(b), c, d, false, p)); }
  { Vector3 p = Vector3(); Vector3 q = Vector3(); PN(o.distanceSqToSegment(c, d, &p, &q)); P3(p); P3(q); }
}
void sweep_frustum(R& r) {
  const Matrix4 p = Matrix4().makePerspective(-1, 1, 1, -1, 1 + r(), 100);
  const Matrix4 w = m4(r);
  const Matrix4 v = p.clone().multiply(w);
  const Matrix4 o = Matrix4().makeOrthographic(-3, 3, 3, -3, 0.1, 50);
  const Vector3 a = v3(r);
  const Vector3 b = v3(r);
  const Sphere s = Sphere(a, r() * 2);
  const Box3 x = Box3().setFromCenterAndSize(b, a.clone().addScalar(5));
  const Frustum f = Frustum().setFromProjectionMatrix(v);
  const Frustum g = Frustum().setFromProjectionMatrix(o, CS(1));
  const Frustum h = Frustum().setFromProjectionMatrix(p, CS(1), true);
  const Frustum j = Frustum().setFromProjectionMatrix(p, CS(0), true);
  PFR(f); PFR(g); PFR(h); PFR(j); PB(f.intersectsSphere(s)); PB(f.intersectsBox(x)); PB(f.containsPoint(a)); PB(g.intersectsSphere(s)); PB(g.intersectsBox(x)); PB(g.containsPoint(a));
}
void sweep_color(R& r) {
  const double s = r();
  const double t = r();
  const double u = r();
  const double v = r() * 3 - 1;
  const Color c = Color(s, t, u);
  const Color d = Color(u, s, t);
  PC(c.clone().setHex(s * 16777215)); PC(c.clone().setHex(t * 16777215, CSP(2))); PC(c.clone().setRGB(s, t, u, CSP(1))); PC(c.clone().setRGB(v, t, u, CSP(1))); PC(c.clone().setHSL(v, t, u)); PC(c.clone().setHSL(s, t, u, CSP(1))); PC(c.clone().setHSL(s, 0, u)); PC(c.clone().setScalar(v));
  PC(c.clone().copySRGBToLinear(d)); PC(c.clone().copyLinearToSRGB(d)); PC(c.clone().convertSRGBToLinear()); PC(c.clone().convertLinearToSRGB()); PC(c.clone().offsetHSL(0.1, -0.1, 0.05)); PC(c.clone().add(d)); PC(c.clone().addColors(c, d)); PC(c.clone().addScalar(v)); PC(c.clone().sub(d)); PC(c.clone().multiply(d)); PC(c.clone().multiplyScalar(v));
  PC(c.clone().lerp(d, s)); PC(c.clone().lerpColors(c, d, t)); PC(c.clone().lerpHSL(d, u)); PC(c.clone().setFromVector3(Vector3(s, t, v))); PC(c.clone().applyMatrix3(m3(r)));
  PN(c.getHex()); PN(c.getHex(CSP(2))); PS(c.getHexString()); PS(c.getStyle()); PS(c.getStyle(CSP(2))); PS(c.clone().multiplyScalar(0.0625).getStyle(CSP(2)));
  { HSL h = HSL{}; PHSL(c.getHSL(h)); PHSL(c.getHSL(h, CSP(1))); RGB g = RGB{}; PRGB(c.getRGB(g)); PRGB(c.getRGB(g, CSP(1))); }
}

const std::map<std::string, std::function<void(R&)>>& sweeps() {
  static const std::map<std::string, std::function<void(R&)>> table = {
      {"math.vector2", sweep_vector2},
      {"math.vector3", sweep_vector3},
      {"math.vector4", sweep_vector4},
      {"math.quaternion", sweep_quaternion},
      {"math.euler", sweep_euler},
      {"math.matrix3", sweep_matrix3},
      {"math.matrix4", sweep_matrix4},
      {"math.sphere", sweep_sphere},
      {"math.plane", sweep_plane},
      {"math.box3", sweep_box3},
      {"math.ray", sweep_ray},
      {"math.frustum", sweep_frustum},
      {"math.color", sweep_color},
  };
  return table;
}

double host(const std::string& fn, double x) {
  if (fn == "asin") return jsmath::asin(x);
  if (fn == "acos") return jsmath::acos(x);
  if (fn == "tan") return jsmath::tan(x);
  return jsmath::log(x);
}
double number_of(const std::string& t) {
  if (t == "Infinity") return kInf;
  if (t == "-Infinity") return -kInf;
  if (t == "NaN") return std::numeric_limits<double>::quiet_NaN();
  return std::strtod(t.c_str(), nullptr);
}

Tokens host_op(const Tokens& in) {
  const std::string fn = s_of(in.at(0));
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const double a = number_of(s_of(in.at(3))), b = number_of(s_of(in.at(4)));
  std::vector<double> out;
  for (unsigned long long i = 0; i < u(in.at(2)); ++i) {
    const double x = host(fn, a + r() * (b - a));
    out.push_back(std::isnan(x) ? std::numeric_limits<double>::quiet_NaN() : x);
  }
  return {sha(out)};
}

Tokens utils_op(const Tokens& in) {
  Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
  OUT.clear();
  std::vector<std::string> ids;
  reseedRandom(static_cast<double>(u(in.at(0))));
  seededRandom(static_cast<double>(u(in.at(0))));
  for (unsigned long long i = 0; i < u(in.at(1)); ++i) {
    const double a = sc(r), b = sc(r), t = r(), n = std::floor(r() * 70000);
    Quaternion o;
    put(lit::clamp(a, -1, 1)); put(euclideanModulo(a, 1 + t)); put(mapLinear(a, -4, 4, b, b + 1)); put(inverseLerp(a, b, t)); put(inverseLerp(a, a, t)); put(lerp(a, b, t)); put(damp(a, b, 1 + t, t)); put(pingpong(a, 1 + t)); put(smoothstep(a, -1, 1)); put(smootherstep(b, -1, 1));
    put(randInt(-5, 5)); put(randFloat(a, b)); put(randFloatSpread(a)); put(seededRandom()); put(degToRad(a)); put(radToDeg(b)); put(isPowerOfTwo(n) ? 1 : 0); put(ceilPowerOfTwo(n + 1)); put(floorPowerOfTwo(n + 1));
    for (const char* order : {"XYX", "YZY", "ZXZ", "XZX", "YXY", "ZYZ"}) { setQuaternionFromProperEuler(o, a, b, t, order); PQ(o); }
    const int ni = static_cast<int>(n);
    put(denormalize(n, ArrayKind::u32)); put(denormalize(n, ArrayKind::u16)); put(denormalize(ni & 255, ArrayKind::u8)); put(denormalize(n - 35000, ArrayKind::i32)); put(denormalize(n - 35000, ArrayKind::i16)); put(denormalize((ni & 255) - 128, ArrayKind::i8)); put(denormalize(a, ArrayKind::f32));
    put(normalize(t, ArrayKind::u32)); put(normalize(t, ArrayKind::u16)); put(normalize(t, ArrayKind::u8)); put(normalize(a, ArrayKind::i32)); put(normalize(a, ArrayKind::i16)); put(normalize(a, ArrayKind::i8)); put(normalize(a, ArrayKind::f32)); put(lit::random());
    ids.push_back(generateUUID());
  }
  std::string first;
  for (std::size_t i = 0; i < 4 && i < ids.size(); ++i) first += (i ? "," : "") + ids[i];
  return {sha(OUT), s(first), s(ids.back())};
}


}  // namespace

void add_lit_ops(Table& table) {
  for (const auto& [name, fn] : sweeps()) {
    table["lit." + name] = [fn = fn](const Tokens& in) {
      Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
      OUT.clear();
      reseedRandom(static_cast<double>(u(in.at(0))));
      for (unsigned long long i = 0; i < u(in.at(1)); ++i) fn(r);
      return Tokens{sha(OUT)};
    };
  }
  table["lit.math.host"] = host_op;
  table["lit.math.host1"] = [](const Tokens& in) { return Tokens{d(host(s_of(in.at(0)), number_of(s_of(in.at(1)))))}; };
  table["lit.math.utils"] = utils_op;
  table["lit.math.style"] = [](const Tokens& in) {
    const Color c = Color().setStyle(s_of(in.at(0)), static_cast<ColorSpace>(u(in.at(1))));
    return Tokens{d(c.r), d(c.g), d(c.b)};
  };
  table["lit.math.management"] = [](const Tokens&) {
    Vector3 v;
    colorManagement.getLuminanceCoefficients(v);
    Matrix3 m;
    colorManagement._getMatrix(m, ColorSpace::srgb, ColorSpace::linear);
    Tokens out{d(v.x), d(v.y), d(v.z)};
    for (const double x : m.elements) out.push_back(d(x));
    const auto transfer = [](ColorTransfer t) { return s(t == ColorTransfer::srgb ? "srgb" : "linear"); };
    out.push_back(transfer(colorManagement.getTransfer(ColorSpace::srgb)));
    out.push_back(transfer(colorManagement.getTransfer(ColorSpace::none)));
    out.push_back(s(name_of(colorManagement._getUnpackColorSpace())));
    out.push_back(s(name_of(colorManagement._getDrawingBufferColorSpace(ColorSpace::linear))));
    for (const double x : colorManagement.getPrimaries(ColorSpace::linear)) out.push_back(d(x));
    return out;
  };
}

}  // namespace keel::vectors
