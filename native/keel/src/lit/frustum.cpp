// Frustum, ported from packages/lit/src/math/Frustum.ts: r180 (MIT, see packages/lit/NOTICE), line for line.
#include <stdexcept>
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Sphere _sphere;
static thread_local Vector2 _defaultSpriteCenter{0.5, 0.5};
static thread_local Vector3 _vector;

Frustum& Frustum::set(const Plane& p0, const Plane& p1, const Plane& p2, const Plane& p3, const Plane& p4, const Plane& p5) {
  auto& planes = this->planes;

  planes[0].copy(p0);
  planes[1].copy(p1);
  planes[2].copy(p2);
  planes[3].copy(p3);
  planes[4].copy(p4);
  planes[5].copy(p5);

  return *this;
}

Frustum& Frustum::copy(const Frustum& frustum) {
  auto& planes = this->planes;

  for (int i = 0; i < 6.0; i++) {
    planes[i].copy(frustum.planes[i]);
  }

  return *this;
}

Frustum& Frustum::setFromProjectionMatrix(const Matrix4& m, CoordinateSystem coordinateSystem, bool reversedDepth) {
  auto& planes = this->planes;
  auto& me = m.elements;
  const double me0 = me[0], me1 = me[1], me2 = me[2], me3 = me[3];
  const double me4 = me[4], me5 = me[5], me6 = me[6], me7 = me[7];
  const double me8 = me[8], me9 = me[9], me10 = me[10], me11 = me[11];
  const double me12 = me[12], me13 = me[13], me14 = me[14], me15 = me[15];

  planes[0].setComponents(me3 - me0, me7 - me4, me11 - me8, me15 - me12).normalize();
  planes[1].setComponents(me3 + me0, me7 + me4, me11 + me8, me15 + me12).normalize();
  planes[2].setComponents(me3 + me1, me7 + me5, me11 + me9, me15 + me13).normalize();
  planes[3].setComponents(me3 - me1, me7 - me5, me11 - me9, me15 - me13).normalize();

  if (reversedDepth) {
    planes[4].setComponents(me2, me6, me10, me14).normalize(); // (far)
    planes[5].setComponents(me3 - me2, me7 - me6, me11 - me10, me15 - me14).normalize(); // (near)
  } else {
    planes[4].setComponents(me3 - me2, me7 - me6, me11 - me10, me15 - me14).normalize(); // (far)

    if (coordinateSystem == CoordinateSystem::webgl) {
      planes[5].setComponents(me3 + me2, me7 + me6, me11 + me10, me15 + me14).normalize(); // (near)
    } else if (coordinateSystem == CoordinateSystem::webgpu) {
      planes[5].setComponents(me2, me6, me10, me14).normalize(); // (near)
    } else {
      throw std::runtime_error("Frustum.setFromProjectionMatrix(): Invalid coordinate system");
    }
  }

  return *this;
}

bool Frustum::intersectsSphere(const Sphere& sphere) const {
  auto& planes = this->planes;
  const auto& center = sphere.center;
  const double negRadius = - sphere.radius;

  for (int i = 0; i < 6.0; i++) {
    const double distance = planes[i].distanceToPoint(center);

    if (distance < negRadius) {
      return false;
    }
  }

  return true;
}

bool Frustum::intersectsBox(const Box3& box) const {
  auto& planes = this->planes;

  for (int i = 0; i < 6.0; i++) {
    const auto& plane = planes[i];

    // (the corner farthest along the plane's normal)
    _vector.x = plane.normal.x > 0.0 ? box.max.x : box.min.x;
    _vector.y = plane.normal.y > 0.0 ? box.max.y : box.min.y;
    _vector.z = plane.normal.z > 0.0 ? box.max.z : box.min.z;

    if (plane.distanceToPoint(_vector) < 0.0) {
      return false;
    }
  }

  return true;
}

bool Frustum::containsPoint(const Vector3& point) const {
  auto& planes = this->planes;

  for (int i = 0; i < 6.0; i++) {
    if (planes[i].distanceToPoint(point) < 0.0) {
      return false;
    }
  }

  return true;
}

Frustum Frustum::clone() const {
  return Frustum().copy(*this);
}

}  // namespace keel::lit
