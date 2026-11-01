// packages/lit's core and geometry: vectors/tools/lit-geo-ops.ts, op for op. A sweep draws inputs, runs the code and digests every
// number it gives; the two files carry the same list.
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/lit_geometry.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::lit;
using R = Draw;

std::vector<double> OUT;
void put(double x) { OUT.push_back(std::isnan(x) ? std::numeric_limits<double>::quiet_NaN() : x); }
template <class... T>
void puts(T... v) { (put(static_cast<double>(v)), ...); }
std::string digest() { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(OUT.data()), OUT.size() * sizeof(double)))); }
void PS(const std::string& t) { for (const char c : t) put(static_cast<unsigned char>(c)); }
void P2(const Vector2& v) { puts(v.x, v.y); }
void P3(const Vector3& v) { puts(v.x, v.y, v.z); }
void PM4(const Matrix4& m) { for (const double x : m.elements) put(x); }
void PBX(const Box3& b) { P3(b.min); P3(b.max); }
void PA(const Attribute& a) {
  puts(a.itemSize, a.count, a.normalized ? 1 : 0, a.version);
  for (int i = 0; i < a.array.length(); i += 1) put(a.array.get(i));
}
void PG(const Geometry& g) {
  PS(g.type);
  if (g.index) { put(1); PA(*g.index); } else put(0);
  for (const std::string& name : g.attributeOrder) { PS(name); PA(*g.attributes.at(name)); }
  for (const GeometryGroup& a : g.groups) puts(a.start, a.count, a.materialIndex);
  puts(g.drawRange.start, g.drawRange.count);
  if (g.boundingBox) PBX(*g.boundingBox);
  if (g.boundingSphere) { P3(g.boundingSphere->center); put(g.boundingSphere->radius); }
  if (const auto* made = dynamic_cast<const GeneratedGeometry*>(&g)) {
    for (const auto& [k, v] : made->parameters) { PS(k); put(v); }
  }
}
double sc(R& r) { return (r() - 0.5) * 8; }
int seg(R& r, int n) { return 1 + static_cast<int>(std::floor(r() * n)); }
Vector2 v2(R& r) { const double x = sc(r), y = sc(r); return Vector2(x, y); }
Vector3 v3(R& r) { const double x = sc(r), y = sc(r), z = sc(r); return Vector3(x, y, z); }
Quaternion qu(R& r) { const double x = sc(r), y = sc(r), z = sc(r), w = sc(r); return Quaternion(x, y, z, w).normalize(); }
Matrix4 m4(R& r) { const Vector3 p = v3(r); const Quaternion q = qu(r); const Vector3 o = v3(r); return Matrix4().compose(p, q, o); }

const ArrayKind ARRAYS[] = {ArrayKind::f32, ArrayKind::u32, ArrayKind::u16, ArrayKind::u8, ArrayKind::i32, ArrayKind::i16, ArrayKind::i8};

Curve2Ptr curve2(R& r) {
  const int k = static_cast<int>(std::floor(r() * 7));
  const Vector2 a = v2(r), b = v2(r), c = v2(r), e = v2(r);
  switch (k) {
    case 0: return std::make_shared<LineCurve>(a, b);
    case 1: return std::make_shared<QuadraticBezierCurve>(a, b, c);
    case 2: return std::make_shared<CubicBezierCurve>(a, b, c, e);
    case 3: return std::make_shared<SplineCurve>(std::vector<Vector2>{a, b, c, e});
    case 4: { const double s0 = sc(r), s1 = sc(r); const bool w = r() < 0.5; const double t = sc(r); return std::make_shared<EllipseCurve>(a.x, a.y, b.x, b.y, s0, s1, w, t); }
    case 5: { const double s0 = sc(r), s1 = sc(r); const bool w = r() < 0.5; return std::make_shared<ArcCurve>(a.x, a.y, b.x, s0, s1, w); }
    default: { const std::vector<Vector2> p{a, b, c, e}; return std::make_shared<Path>(std::span<const Vector2>(p)); }
  }
}
Curve3Ptr curve3(R& r) {
  const int k = static_cast<int>(std::floor(r() * 6));
  const Vector3 a = v3(r), b = v3(r), c = v3(r), e = v3(r);
  const std::vector<Vector3> list{a, b, c, e};
  switch (k) {
    case 0: return std::make_shared<LineCurve3>(a, b);
    case 1: return std::make_shared<QuadraticBezierCurve3>(a, b, c);
    case 2: return std::make_shared<CubicBezierCurve3>(a, b, c, e);
    case 3: { const bool w = r() < 0.5; return std::make_shared<CatmullRomCurve3>(list, w, CatmullRomCurveType::centripetal); }
    case 4: { const bool w = r() < 0.5; return std::make_shared<CatmullRomCurve3>(list, w, CatmullRomCurveType::chordal); }
    default: { const double t = r(); const bool w = r() < 0.5; return std::make_shared<CatmullRomCurve3>(list, w, CatmullRomCurveType::catmullrom, t); }
  }
}
template <class V, class F>
void sweepCurve(Curve<V>& c, R& r, F PV) {
  const double t = r(), w = r();
  const int n = seg(r, 8);
  PV(c.getPoint(t)); PV(c.getPointAt(w));
  put(c.getLength());
  put(c.getUtoTmapping(t)); put(c.getUtoTmapping(0, w));
  PV(c.getTangent(t)); PV(c.getTangentAt(w));
  for (const V& p : c.getPoints(n)) PV(p);
  for (const V& p : c.getSpacedPoints(n)) PV(p);
  for (const double l : c.getLengths(n * 3)) put(l);
  c.updateArcLengths();
  const auto k = c.clone();
  PV(k->getPoint(t));
  put(k->arcLengthDivisions);
}
ShapePtr shapeOf(R& r) {
  auto o = std::make_shared<Shape>();
  const double x = 2 + r(), y = 2 + r(), q = r(), w = r();
  o->moveTo(-x, -y);
  o->lineTo(x, -y);
  o->quadraticCurveTo(x + q, 0, x, y);
  o->bezierCurveTo(x / 2, y + w, -x / 2, y + q, -x, y);
  const std::vector<Vector2> spline{Vector2(-x - q, y / 2), Vector2(-x - w, -y / 2), Vector2(-x, -y)};
  o->splineThru(spline);
  o->autoClose = r() < 0.5;
  if (r() < 0.7) {
    auto h = std::make_shared<Path>();
    const bool cw = r() < 0.5;
    h->absellipse(-0.5, 0, 0.5 * q + 0.25, 0.5 * w + 0.25, 0, kPI * 2, cw, 0);
    o->holes.push_back(h);
  }
  if (r() < 0.5) {
    auto h = std::make_shared<Path>();
    h->moveTo(0.5, 0.5);
    h->lineTo(1.25, 0.5);
    h->absarc(1, 1, 0.25, 0, kPI, false);
    h->lineTo(0.5, 0.5);
    o->holes.push_back(h);
  }
  return o;
}
void polygon(R& r, int n, int holes, std::vector<double>& data, std::vector<double>& hole) {
  for (int i = 0; i < n; i += 1) {
    const double a = static_cast<double>(i) / n * kPI * 2, b = 4 + r() * 3;
    data.push_back(static_cast<float>(b * jsmath::cos(a)));
    data.push_back(static_cast<float>(b * jsmath::sin(a)));
  }
  for (int h = 0; h < holes; h += 1) {
    hole.push_back(static_cast<double>(data.size()) / 2);
    const double cx = (h - holes / 2.0) * 1.5, cy = r() - 0.5;
    const int m = 3 + static_cast<int>(std::floor(r() * 6));
    for (int i = 0; i < m; i += 1) {
      const double a = static_cast<double>(i) / m * kPI * 2, b = 0.25 + r() * 0.25;
      data.push_back(cx + b * jsmath::cos(a));
      data.push_back(cy + b * jsmath::sin(a));
    }
  }
}

struct Holder : Node {
  GeometryPtr g;
  GeometryPtr nodeGeometry() const override { return g; }
};

using Sweep = std::function<void(R&)>;
const std::map<std::string, Sweep>& sweeps() {
  static const std::map<std::string, Sweep> table = {
    {"lit.core.attribute", [](R& r) {
      const int K = static_cast<int>(std::floor(r() * 7));
      const int item = seg(r, 4), n = seg(r, 6);
      const bool norm = K != 0 && r() < 0.5;
      std::vector<double> list;
      for (int i = 0; i < n * item; i += 1) { const double a = std::floor(r() * 512) - 256; list.push_back(a + r()); }
      Attribute a(TypedArray(ARRAYS[K], list), item, norm);
      PA(a);
      const int i = static_cast<int>(std::floor(r() * n));
      const double x = r(), y = r(), z = r(), w = r();
      put(a.getX(i));
      a.setX(i, x); put(a.getX(i));
      if (item > 1) { a.setXY(i, x, y); puts(a.getX(i), a.getY(i)); }
      if (item > 2) { a.setXYZ(i, x, y, z); put(a.getZ(i)); }
      if (item > 3) { a.setXYZW(i, x, y, z, w); put(a.getW(i)); }
      a.copyAt(0, a, i);
      PA(a);
      PA(*a.clone());
      std::vector<double> f;
      for (int j = 0; j < 12; j += 1) f.push_back(sc(r));
      Attribute b(TypedArray(ArrayKind::f32, f), 3);
      const Matrix4 m = m4(r);
      const Matrix3 k = Matrix3().setFromMatrix4(m);
      b.applyMatrix4(m); PA(b);
      b.applyMatrix3(k); PA(b);
      b.applyNormalMatrix(k); PA(b);
      b.transformDirection(m); PA(b);
      InstanceAttribute c(TypedArray(ArrayKind::f32, f), 2, false, 3);
      const AttributePtr e = c.clone();
      PA(*e); put(dynamic_cast<InstanceAttribute&>(*e).meshPerAttribute);
    }},
    {"lit.core.layers", [](R& r) {
      Layers a, b;
      for (int i = 0; i < 6; i += 1) {
        const int n = static_cast<int>(std::floor(r() * 32)), c = static_cast<int>(std::floor(r() * 7));
        if (c == 0) a.set(n); else if (c == 1) a.enable(n); else if (c == 2) a.toggle(n); else if (c == 3) a.disable(n); else if (c == 4) b.enable(n); else if (c == 5) a.enableAll(); else b.disableAll();
        puts(a.mask, b.mask, a.test(b) ? 1 : 0, a.isEnabled(n) ? 1 : 0);
      }
    }},
    {"lit.core.emitter", [](R& r) {
      Emitter e;
      const Listener f = std::make_shared<std::function<void(const EmitterEvent&)>>([](const EmitterEvent&) { put(1); });
      auto g = std::make_shared<std::function<void(const EmitterEvent&)>>();
      Listener* self = new Listener(g);
      *g = [&e, self](const EmitterEvent&) { put(2); e.removeEventListener("a", *self); };
      if (r() < 0.5) { e.addEventListener("a", f); e.addEventListener("a", f); }
      e.addEventListener("a", g);
      puts(e.hasEventListener("a", f) ? 1 : 0, e.hasEventListener("b", f) ? 1 : 0);
      e.dispatchEvent({"a"}); e.dispatchEvent({"a"}); e.dispatchEvent({"b"});
      *g = nullptr;
      delete self;
    }},
    {"lit.core.geometry", [](R& r) {
      const double a = sc(r), b = sc(r), c = sc(r);
      const Quaternion q = qu(r);
      const Vector3 v = v3(r);
      const Matrix4 m = m4(r);
      const double b0 = 1 + r(), b1 = 1 + r(), b2 = 1 + r();
      const int s0 = seg(r, 3), s1 = seg(r, 3), s2 = seg(r, 3);
      const GeneratedPtr g = box(b0, b1, b2, s0, s1, s2);
      g->computeBoundingBox(); PBX(*g->boundingBox);
      g->computeBoundingSphere(); P3(g->boundingSphere->center); put(g->boundingSphere->radius);
      g->rotateX(a); g->rotateY(b); g->rotateZ(c); PG(*g);
      const double t0 = 1 + r(), t1 = 1 + r(), t2 = 1 + r();
      g->translate(a, b, c); g->scale(t0, t1, t2); PG(*g);
      g->applyQuaternion(q); g->lookAt(v); PG(*g);
      g->applyMatrix4(m); g->center(); PG(*g);
      g->computeVertexNormals(); PG(*g);
      PG(*g->toNonIndexed(g));
      const GeometryPtr k = g->clone(); PG(*k);
      k->setDrawRange(1, 6); k->clearGroups(); k->addGroup(0, 3, 2); PG(*k);
      k->deleteAttribute("uv"); put(k->hasAttribute("uv") ? 1 : 0);
      const Vector3 p1 = v3(r), p2 = v3(r);
      const std::vector<Vector3> pts{v, p1, p2};
      Geometry p; p.setFromPoints(pts); PG(p);
      const Vector3 p3 = v3(r);
      const double zx = sc(r), zy = sc(r);
      const std::vector<Vector3> pts2{p3, Vector3(zx, zy, 0)};
      p.setFromPoints(pts2); PG(p);
      p.computeBoundingBox(); PBX(*p.boundingBox);
      const std::vector<double> big{0, 1, 70000};
      Geometry h; h.setIndex(std::span<const double>(big)); PA(*h.index); put(h.index->array.kind == ArrayKind::u32 ? 1 : 0);
      const GeneratedPtr morph = plane();
      const std::vector<double> mv{1, 2, 3, 4, 5, 6, 7, 8, 9, -1, -2, -3};
      morph->setMorphAttribute("position", {std::make_shared<Attribute>(TypedArray(ArrayKind::f32, mv), 3)});
      morph->morphTargetsRelative = r() < 0.5; morph->computeBoundingBox(); morph->computeBoundingSphere(); PBX(*morph->boundingBox); put(morph->boundingSphere->radius);
    }},
    {"lit.core.node", [](R& r) {
      const NodePtr a = std::make_shared<Node>(), b = std::make_shared<Node>(), c = std::make_shared<Node>();
      a->name = "a"; b->name = "b"; c->name = "c";
      const auto log = [](const char* t) { return std::make_shared<std::function<void(const EmitterEvent&)>>([t](const EmitterEvent&) { PS(t); }); };
      a->addEventListener("childadded", log("ca"));
      a->addEventListener("childremoved", log("cr"));
      b->addEventListener("added", log("ad"));
      b->addEventListener("removed", log("rm"));
      for (const NodePtr& n : {a, b, c}) {
        n->position.copy(v3(r)); n->quaternion.copy(qu(r));
        const double x = 1 + r(), y = 1 + r(), z = 1 + r();
        n->scale.set(x, y, z);
      }
      a->add(b); b->add(c);
      a->updateMatrixWorld(true);
      PM4(c->matrixWorld);
      const Vector3 p = v3(r);
      Vector3 t;
      Quaternion w;
      Vector3 pa = p, pb = p;
      P3(c->localToWorld(pa)); P3(c->worldToLocal(pb));
      P3(c->getWorldPosition(t)); P3(c->getWorldScale(t)); P3(c->getWorldDirection(t));
      const Quaternion& q = c->getWorldQuaternion(w); puts(q._x, q._y, q._z, q._w);
      c->lookAt(p); puts(c->quaternion._x, c->quaternion._y, c->quaternion._z, c->quaternion._w); puts(c->rotation._x, c->rotation._y, c->rotation._z);
      c->rotateX(sc(r)); c->rotateY(sc(r)); c->rotateZ(sc(r)); c->rotateOnWorldAxis(Vector3(0, 1, 0), sc(r));
      c->translateX(sc(r)); c->translateY(sc(r)); c->translateZ(sc(r));
      c->setRotationFromAxisAngle(Vector3(1, 0, 0), sc(r)); puts(c->rotation._x, c->rotation._y, c->rotation._z);
      c->applyQuaternion(qu(r)); c->applyMatrix4(m4(r)); P3(c->position); P3(c->scale);
      a->attach(c); P3(c->position); puts(a->children.size(), b->children.size());
      const auto name = [](Node& n) { PS(n.name); };
      a->traverse(name); a->traverseVisible(name); c->traverseAncestors(name);
      PS(a->getObjectByName("c")->name); put(a->getObjectByName("z") == nullptr ? 1 : 0);
      const NodePtr k = a->clone(); put(k->children.size()); PM4(k->matrix); P3(k->children[0]->position);
      a->remove(b); b->removeFromParent(); a->clear(); puts(a->children.size(), c->parent == nullptr ? 1 : 0);
      Layers l; l.set(3); put(l.mask);
    }},
    {"lit.core.bounds", [](R& r) {
      const NodePtr a = std::make_shared<Node>();
      const Vector3 m = v3(r); a->position.copy(m); a->quaternion.copy(qu(r));
      const auto n = std::make_shared<Holder>();
      n->g = sphere(1 + r(), 8, 6);
      n->position.copy(v3(r)); a->add(n);
      a->updateMatrixWorld(true);
      Box3 b;
      PBX(b.setFromObject(*a)); PBX(b.setFromObject(*a, true));
    }},
    {"lit.geometry.curves2", [](R& r) { sweepCurve<Vector2>(*curve2(r), r, P2); }},
    {"lit.geometry.curves3", [](R& r) {
      const Curve3Ptr c = curve3(r);
      const int n = seg(r, 10);
      const bool closed = r() < 0.5;
      sweepCurve<Vector3>(*c, r, P3);
      const FrenetFrames f = computeFrenetFrames(*c, n, closed);
      for (const auto* list : {&f.tangents, &f.normals, &f.binormals}) for (const Vector3& v : *list) P3(v);
    }},
    {"lit.geometry.paths", [](R& r) {
      const ShapePtr o = shapeOf(r);
      const int n = seg(r, 12);
      put(o->getLength());
      for (const Vector2& v : o->getPoints(n)) P2(v);
      for (const Vector2& v : o->getSpacedPoints(n)) P2(v);
      for (const Vector2& v : o->getPoints()) P2(v);
      P2(o->getPoint(r() * 0.999));
      const ShapePoints e = o->extractPoints(n);
      for (const Vector2& v : e.shape) P2(v);
      for (const auto& h : e.holes) for (const Vector2& v : h) P2(v);
      const auto k = std::static_pointer_cast<Shape>(o->clone()); puts(k->curves.size(), k->holes.size(), k->autoClose ? 1 : 0); P2(k->currentPoint);
      CurvePath<Vector3> c;
      const Vector3 l0 = v3(r), l1 = v3(r);
      c.add(std::make_shared<LineCurve3>(l0, l1));
      const Vector3 q0 = v3(r), q1 = v3(r), q2 = v3(r);
      c.add(std::make_shared<QuadraticBezierCurve3>(q0, q1, q2));
      c.closePath(); puts(c.curves.size(), c.getLength()); P3(c.getPointAt(r() * 0.99));
      for (const double l : c.getCurveLengths()) put(l);
      Path p;
      const double m0 = sc(r), m1 = sc(r); p.moveTo(m0, m1);
      const double a0 = sc(r), a1 = sc(r), a2 = 1 + r(); p.arc(a0, a1, a2, 0, 2, true);
      const double e0 = sc(r), e1 = sc(r), e2 = 1 + r(), e3 = 1 + r(), e4 = sc(r); p.ellipse(e0, e1, e2, e3, 1, 3, false, e4);
      for (const Vector2& v : p.getPoints(n)) P2(v);
      const double t = r(), c0 = sc(r), c1 = sc(r), c2 = sc(r), c3 = sc(r);
      put(interpolations::CatmullRom(t, c0, c1, c2, c3));
    }},
    {"lit.geometry.earcut", [](R& r) {
      const int n = 3 + static_cast<int>(std::floor(r() * 120)), holes = static_cast<int>(std::floor(r() * 4));
      std::vector<double> data, hole;
      polygon(r, n, holes, data, hole);
      const std::vector<double> t = earcut(data, hole);
      put(t.size());
      for (const double x : t) put(x);
      put(earcutDeviation(data, hole, 2, t));
      std::vector<Vector2> c;
      if (!hole.empty()) {
        for (int i = 0; i < hole[0] * 2; i += 2) c.emplace_back(data[i], data[i + 1]);
      }
      if (!c.empty()) puts(shapeUtils::area(c), shapeUtils::isClockWise(c) ? 1 : 0);
    }},
    {"lit.geometry.primitives", [](R& r) {
      const double a = 0.5 + r(), b = 0.5 + r(), c = 0.5 + r();
      const int n = seg(r, 8), m = seg(r, 8);
      const double s0 = sc(r), s1 = 1 + r() * 5;
      const bool open = r() < 0.3;
      PG(*box(a, b, c, n, m, n));
      PG(*cylinder(a, b, c, 2 + n, m, open, s0, s1));
      PG(*cone(a, b, 2 + n, m, open, s0, s1));
      const double ts = r(), tl = r() * 3;
      PG(*sphere(a, 2 + n, 1 + m, s0, s1, ts, tl));
      PG(*sphere(a));
      PG(*plane(a, b, n + 0.5, m));
      PG(*ring(a, a + b, 2 + n, m, s0, s1));
      PG(*torus(a, b, 2 + n, 2 + m, s1));
    }},
    {"lit.geometry.polyhedra", [](R& r) {
      const double a = 0.5 + r();
      const int d = static_cast<int>(std::floor(r() * 3));
      PG(*icosahedron(a, d)); PG(*octahedron(a, d)); PG(*dodecahedron(a, d)); PG(*tetrahedron(a, d));
    }},
    {"lit.geometry.sweeps", [](R& r) {
      const int n = 2 + seg(r, 10), m = 2 + seg(r, 6);
      const double a = 0.1 + r();
      const bool closed = r() < 0.5;
      const double s0 = sc(r), s1 = r() * 8;
      const auto t = tube(curve3(r), n, a, m, closed);
      PG(*t);
      for (const auto* l : {&t->tangents, &t->normals, &t->binormals}) for (const Vector3& v : *l) P3(v);
      PG(*tube(nullptr, 8));
      std::vector<Vector2> pts;
      for (int i = 0; i < m; i += 1) { const double x = 0.25 + r(); pts.emplace_back(x, i * 0.25); }
      PG(*lathe(pts, n, s0, s1));
      PG(*lathe());
    }},
    {"lit.geometry.shapes", [](R& r) {
      const ShapePtr o = shapeOf(r), k = shapeOf(r);
      const int n = seg(r, 8);
      PG(*shape(o, n));
      const std::vector<ShapePtr> both{o, k};
      PG(*shape(both, n));
      const bool bevel = r() < 0.6;
      const double depth = 0.5 + r();
      const int steps = seg(r, 3), bs = seg(r, 3);
      ExtrudeOptions e;
      e.curveSegments = n; e.steps = steps; e.depth = depth; e.bevelEnabled = bevel;
      e.bevelThickness = 0.2 * r(); e.bevelSize = 0.1 * r(); e.bevelOffset = 0.05 * r(); e.bevelSegments = bs;
      PG(*extrude(o, e));
      ExtrudeOptions f;
      f.curveSegments = 2; f.depth = depth; f.bevelEnabled = false;
      PG(*extrude(both, f));
      ExtrudeOptions h;
      h.curveSegments = 2; h.steps = 2 + steps; h.extrudePath = curve3(r);
      PG(*extrude(o, h));
      PG(*extrude()); PG(*shape());
    }},
  };
  return table;
}

Tokens part_op(const Tokens& in) {
  const std::string kind = s_of(in.at(0)), name = s_of(in.at(2));
  R r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const double a = 0.5 + r(), b = 0.5 + r(), c = 0.5 + r();
  const int n = seg(r, 3), m = seg(r, 3);
  GeneratedPtr g;
  if (kind == "box") g = box(a, b, c, n, m, n);
  else if (kind == "cylinder") g = cylinder(a, b, c, 2 + n, m);
  else if (kind == "cone") g = cone(a, c, 2 + n, m);
  else {
    ExtrudeOptions e;
    e.curveSegments = n; e.depth = a;
    g = extrude(ShapePtr(), e);
  }
  // (nothing here looks at the whole again: the part is all this reads)
  const GeometryPtr part = geometry_part(*g, name);
  g.reset();
  const GeometryGroup group = part->groups.at(0);
  OUT.clear();
  puts(group.materialIndex, group.start, group.count);
  for (const std::string& k : part->attributeOrder) {
    const Attribute& at = *part->attributes.at(k);
    for (double i = part->drawRange.start; i < part->drawRange.start + part->drawRange.count; i += 1) {
      const int v = static_cast<int>(part->index ? part->index->getX(static_cast<int>(i)) : i);
      for (int j = 0; j < at.itemSize; j += 1) put(at.array.get(v * at.itemSize + j));
    }
  }
  return Tokens{digest()};
}

Tokens saved_op(const Tokens& in) {
  const std::string kind = s_of(in.at(0));
  R r = drawer(static_cast<std::uint32_t>(u(in.at(1))));
  const double a = 0.5 + r(), b = 0.5 + r();
  const double n = seg(r, 6), m = seg(r, 6);
  const std::vector<double> args = kind == "box" ? std::vector<double>{a, b, 1, n, m} : kind == "sphere" ? std::vector<double>{a, 2 + n, 1 + m} : kind == "cylinder" ? std::vector<double>{a, b, 1, 2 + n, m} : std::vector<double>{a, b, 2 + n, 2 + m};
  const auto one = shared_geometry(kind, args);
  if (one != shared_geometry(kind, args)) throw std::runtime_error("the same arguments gave two copies");
  const GeneratedPtr back = load_geometry(save_geometry(*one));
  OUT.clear();
  PG(*back);
  const std::string from_save = digest();
  OUT.clear();
  PG(*one);
  if (digest() != from_save) throw std::runtime_error("a saved geometry reloaded different");
  return Tokens{from_save};
}

}  // namespace

void add_lit_geo_ops(Table& table) {
  for (const auto& [name, fn] : sweeps()) {
    table[name] = [fn = fn](const Tokens& in) {
      Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
      OUT.clear();
      reseedRandom(static_cast<double>(u(in.at(0))));
      for (unsigned long long i = 0; i < u(in.at(1)); ++i) fn(r);
      return Tokens{digest()};
    };
  }
  table["lit.core.r180"] = [](const Tokens& in) { return Tokens{keel::vectors::u(static_cast<std::uint64_t>(r180_number(s_of(in.at(0)), s_of(in.at(1)))))}; };
  table["lit.core.uuid"] = [](const Tokens& in) {
    reseedRandom(static_cast<double>(u(in.at(0))));
    { std::make_shared<Node>(); Geometry g; }
    return Tokens{s(generateUUID())};
  };
  table["lit.geometry.part"] = part_op;
  table["lit.geometry.saved"] = saved_op;
}

}  // namespace keel::vectors
