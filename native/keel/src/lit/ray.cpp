// Ray, ported from packages/lit/src/math/Ray.ts: three.js r180 (MIT, see packages/lit/NOTICE), line for line.
#include "keel/lit_math.hpp"

namespace keel::lit {

static thread_local Vector3 _vector;
static thread_local Vector3 _segCenter;
static thread_local Vector3 _segDir;
static thread_local Vector3 _diff;
static thread_local Vector3 _edge1;
static thread_local Vector3 _edge2;
static thread_local Vector3 _normal;

Ray& Ray::set(const Vector3& origin, const Vector3& direction) {
  this->origin.copy(origin);
  this->direction.copy(direction);

  return *this;
}

Ray& Ray::copy(const Ray& ray) {
  this->origin.copy(ray.origin);
  this->direction.copy(ray.direction);

  return *this;
}

Vector3& Ray::at(double t, Vector3& target) const {
  return target.copy(this->origin).addScaledVector(this->direction, t);
}

Ray& Ray::lookAt(const Vector3& v) {
  this->direction.copy(v).sub(this->origin).normalize();

  return *this;
}

Ray& Ray::recast(double t) {
  this->origin.copy(this->at(t, _vector));

  return *this;
}

Vector3& Ray::closestPointToPoint(const Vector3& point, Vector3& target) const {
  target.subVectors(point, this->origin);

  const double directionDistance = target.dot(this->direction);

  if (directionDistance < 0.0) {
    return target.copy(this->origin);
  }

  return target.copy(this->origin).addScaledVector(this->direction, directionDistance);
}

double Ray::distanceToPoint(const Vector3& point) const {
  return std::sqrt(this->distanceSqToPoint(point));
}

double Ray::distanceSqToPoint(const Vector3& point) const {
  auto directionDistance = _vector.subVectors(point, this->origin).dot(this->direction);

  // (behind the origin: the origin is the nearest point)
  if (directionDistance < 0.0) {
    return this->origin.distanceToSquared(point);
  }

  _vector.copy(this->origin).addScaledVector(this->direction, directionDistance);

  return _vector.distanceToSquared(point);
}

double Ray::distanceSqToSegment(const Vector3& v0, const Vector3& v1, Vector3* optionalPointOnRay, Vector3* optionalPointOnSegment) const {
  // (Geometric Tools' DistRaySegment: https://github.com/pmjoniak/GeometricTools/blob/master/GTEngine/Include/Mathematics/GteDistRaySegment.h
  // The segment is centre, direction and extent; the ray is origin and direction.)
  _segCenter.copy(v0).add(v1).multiplyScalar(0.5);
  _segDir.copy(v1).sub(v0).normalize();
  _diff.copy(this->origin).sub(_segCenter);

  const double segExtent = v0.distanceTo(v1) * 0.5;
  const double a01 = - this->direction.dot(_segDir);
  auto b0 = _diff.dot(this->direction);
  const double b1 = - _diff.dot(_segDir);
  auto c = _diff.lengthSq();
  const double det = std::fabs(1.0 - a01 * a01);
  double s0, s1, sqrDist, extDet;

  if (det > 0.0) {
    // (not parallel)
    s0 = a01 * b1 - b0;
    s1 = a01 * b0 - b1;
    extDet = segExtent * det;

    if (s0 >= 0.0) {
      if (s1 >= - extDet) {
        if (s1 <= extDet) {
          // (region 0: the minimum is at interior points of both)
          const double invDet = 1.0 / det;
          s0 *= invDet;
          s1 *= invDet;
          sqrDist = s0 * (s0 + a01 * s1 + 2.0 * b0) + s1 * (a01 * s0 + s1 + 2.0 * b1) + c;
        } else {
          // (region 1)
          s1 = segExtent;
          s0 = js::max(0.0, - (a01 * s1 + b0));
          sqrDist = - s0 * s0 + s1 * (s1 + 2.0 * b1) + c;
        }
      } else {
        // (region 5)
        s1 = - segExtent;
        s0 = js::max(0.0, - (a01 * s1 + b0));
        sqrDist = - s0 * s0 + s1 * (s1 + 2.0 * b1) + c;
      }
    } else {
      if (s1 <= - extDet) {
        // (region 4)
        s0 = js::max(0.0, - (- a01 * segExtent + b0));
        s1 = (s0 > 0.0) ? - segExtent : js::min(js::max(- segExtent, - b1), segExtent);
        sqrDist = - s0 * s0 + s1 * (s1 + 2.0 * b1) + c;
      } else if (s1 <= extDet) {
        // (region 3)
        s0 = 0.0;
        s1 = js::min(js::max(- segExtent, - b1), segExtent);
        sqrDist = s1 * (s1 + 2.0 * b1) + c;
      } else {
        // (region 2)
        s0 = js::max(0.0, - (a01 * segExtent + b0));
        s1 = (s0 > 0.0) ? segExtent : js::min(js::max(- segExtent, - b1), segExtent);
        sqrDist = - s0 * s0 + s1 * (s1 + 2.0 * b1) + c;
      }
    }
  } else {
    // (parallel)
    s1 = (a01 > 0.0) ? - segExtent : segExtent;
    s0 = js::max(0.0, - (a01 * s1 + b0));
    sqrDist = - s0 * s0 + s1 * (s1 + 2.0 * b1) + c;
  }

  if (optionalPointOnRay) {
    optionalPointOnRay->copy(this->origin).addScaledVector(this->direction, s0);
  }

  if (optionalPointOnSegment) {
    optionalPointOnSegment->copy(_segCenter).addScaledVector(_segDir, s1);
  }

  return sqrDist;
}

Vector3* Ray::intersectSphere(const Sphere& sphere, Vector3& target) const {
  _vector.subVectors(sphere.center, this->origin);
  auto tca = _vector.dot(this->direction);
  auto d2 = _vector.dot(_vector) - tca * tca;
  const double radius2 = sphere.radius * sphere.radius;

  if (d2 > radius2) return nullptr;

  const double thc = std::sqrt(radius2 - d2);

  // (the near and far hits)
  const double t0 = tca - thc;
  const double t1 = tca + thc;

  // (both behind the origin)
  if (t1 < 0.0) return nullptr;

  // (the origin is inside: the far hit)
  if (t0 < 0.0) return &this->at(t1, target);

  return &this->at(t0, target);
}

bool Ray::intersectsSphere(const Sphere& sphere) const {
  if (sphere.radius < 0.0) return false; // (an empty sphere, three.js #31187)

  return this->distanceSqToPoint(sphere.center) <= (sphere.radius * sphere.radius);
}

std::optional<double> Ray::distanceToPlane(const Plane& plane) const {
  const double denominator = plane.normal.dot(this->direction);

  if (denominator == 0.0) {
    // (in the plane)
    if (plane.distanceToPoint(this->origin) == 0.0) {
      return 0.0;
    }

    // (parallel and apart)
    return std::nullopt;
  }

  const double t = - (this->origin.dot(plane.normal) + plane.constant) / denominator;

  // (behind the origin: no hit)
  if (t >= 0.0) return t;
  return std::nullopt;
}

Vector3* Ray::intersectPlane(const Plane& plane, Vector3& target) const {
  const std::optional<double> t = this->distanceToPlane(plane);

  if (!t) {
    return nullptr;
  }

  return &this->at(*t, target);
}

bool Ray::intersectsPlane(const Plane& plane) const {
  // (the origin on the plane, or heading towards it)
  const double distToPoint = plane.distanceToPoint(this->origin);

  if (distToPoint == 0.0) {
    return true;
  }

  const double denominator = plane.normal.dot(this->direction);

  if (denominator * distToPoint < 0.0) {
    return true;
  }

  return false;
}

Vector3* Ray::intersectBox(const Box3& box, Vector3& target) const {
  double tmin, tmax, tymin, tymax, tzmin, tzmax;

  const double invdirx = 1.0 / this->direction.x,
    invdiry = 1.0 / this->direction.y,
    invdirz = 1.0 / this->direction.z;

  const auto& origin = this->origin;

  if (invdirx >= 0.0) {
    tmin = (box.min.x - origin.x) * invdirx;
    tmax = (box.max.x - origin.x) * invdirx;
  } else {
    tmin = (box.max.x - origin.x) * invdirx;
    tmax = (box.min.x - origin.x) * invdirx;
  }

  if (invdiry >= 0.0) {
    tymin = (box.min.y - origin.y) * invdiry;
    tymax = (box.max.y - origin.y) * invdiry;
  } else {
    tymin = (box.max.y - origin.y) * invdiry;
    tymax = (box.min.y - origin.y) * invdiry;
  }

  if ((tmin > tymax) || (tymin > tmax)) return nullptr;

  if (tymin > tmin || std::isnan(tmin)) tmin = tymin;

  if (tymax < tmax || std::isnan(tmax)) tmax = tymax;

  if (invdirz >= 0.0) {
    tzmin = (box.min.z - origin.z) * invdirz;
    tzmax = (box.max.z - origin.z) * invdirz;
  } else {
    tzmin = (box.max.z - origin.z) * invdirz;
    tzmax = (box.min.z - origin.z) * invdirz;
  }

  if ((tmin > tzmax) || (tzmin > tmax)) return nullptr;

  if (tzmin > tmin || tmin != tmin) tmin = tzmin;

  if (tzmax < tmax || tmax != tmax) tmax = tzmax;

  // (the box is behind the ray)
  if (tmax < 0.0) return nullptr;

  return &this->at(tmin >= 0.0 ? tmin : tmax, target);
}

bool Ray::intersectsBox(const Box3& box) const {
  return this->intersectBox(box, _vector) != nullptr;
}

Vector3* Ray::intersectTriangle(const Vector3& a, const Vector3& b, const Vector3& c, bool backfaceCulling, Vector3& target) const {
  // (Geometric Tools' IntrRay3Triangle3: https://github.com/pmjoniak/GeometricTools/blob/master/GTEngine/Include/Mathematics/GteIntrRay3Triangle3.h)
  _edge1.subVectors(b, a);
  _edge2.subVectors(c, a);
  _normal.crossVectors(_edge1, _edge2);

  // (Q = origin, D = direction, E1, E2 the edges, N = E1 x E2: solve Q + t D = b1 E1 + b2 E2)
  double DdN = this->direction.dot(_normal);
  double sign;

  if (DdN > 0.0) {
    if (backfaceCulling) return nullptr;
    sign = 1.0;
  } else if (DdN < 0.0) {
    sign = - 1.0;
    DdN = - DdN;
  } else {
    return nullptr;
  }

  _diff.subVectors(this->origin, a);
  const double DdQxE2 = sign * this->direction.dot(_edge2.crossVectors(_diff, _edge2));

  // (b1 < 0: no hit)
  if (DdQxE2 < 0.0) {
    return nullptr;
  }

  const double DdE1xQ = sign * this->direction.dot(_edge1.cross(_diff));

  // (b2 < 0: no hit)
  if (DdE1xQ < 0.0) {
    return nullptr;
  }

  // (b1 + b2 > 1: no hit)
  if (DdQxE2 + DdE1xQ > DdN) {
    return nullptr;
  }

  // (the line hits; does the ray?)
  const double QdN = - sign * _diff.dot(_normal);

  // (t < 0: no hit)
  if (QdN < 0.0) {
    return nullptr;
  }

  return &this->at(QdN / DdN, target);
}

Ray& Ray::applyMatrix4(const Matrix4& matrix4) {
  this->origin.applyMatrix4(matrix4);
  this->direction.transformDirection(matrix4);

  return *this;
}

bool Ray::equals(const Ray& ray) const {
  return ray.origin.equals(this->origin) && ray.direction.equals(this->direction);
}

Ray Ray::clone() const {
  return Ray().copy(*this);
}

}  // namespace keel::lit
