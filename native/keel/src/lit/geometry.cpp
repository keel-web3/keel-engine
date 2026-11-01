// Geometry: packages/lit/src/core/Geometry.ts (r180's BufferGeometry, MIT, see packages/lit/NOTICE). computeTangents,
// setIndirect and toJSON are not ported, as there.
#include <algorithm>

#include "keel/lit_core.hpp"

namespace keel::lit {
namespace {

int _id = 0;
thread_local Matrix4 _m1;
thread_local Vector3 _offset;
thread_local Box3 _box;
thread_local Box3 _boxMorphTargets;
thread_local Vector3 _vector;

bool arrayNeedsUint32(std::span<const double> array) {
  // (larger values usually come last)
  for (int i = static_cast<int>(array.size()) - 1; i >= 0; --i) {
    if (array[i] >= 65535) return true;
  }
  return false;
}

AttributePtr convertBufferAttribute(const Attribute& attribute, const TypedArray& indices) {
  const int itemSize = attribute.itemSize;
  TypedArray array2(attribute.array.kind, indices.length() * itemSize);
  int index = 0, index2 = 0;
  for (int i = 0, l = indices.length(); i < l; i++) {
    index = static_cast<int>(indices.get(i)) * itemSize;
    for (int j = 0; j < itemSize; j++) array2.set(index2++, attribute.array.get(index++));
  }
  return std::make_shared<Attribute>(std::move(array2), itemSize, attribute.normalized);
}

}  // namespace

Geometry::Geometry() : id(_id++), uuid(generateUUID()) {}

Geometry& Geometry::setIndex(AttributePtr attribute) {
  this->index = std::move(attribute);
  return *this;
}
Geometry& Geometry::setIndex(std::span<const double> list) {
  this->index = std::make_shared<Attribute>(TypedArray(arrayNeedsUint32(list) ? ArrayKind::u32 : ArrayKind::u16, list), 1);
  return *this;
}
AttributePtr Geometry::getAttribute(const std::string& name_) const {
  const auto at = attributes.find(name_);
  return at == attributes.end() ? nullptr : at->second;
}
Geometry& Geometry::setAttribute(const std::string& name_, AttributePtr attribute) {
  if (!attributes.count(name_)) attributeOrder.push_back(name_);
  attributes[name_] = std::move(attribute);
  return *this;
}
Geometry& Geometry::deleteAttribute(const std::string& name_) {
  attributes.erase(name_);
  attributeOrder.erase(std::remove(attributeOrder.begin(), attributeOrder.end(), name_), attributeOrder.end());
  return *this;
}
bool Geometry::hasAttribute(const std::string& name_) const { return attributes.count(name_) != 0; }
void Geometry::setMorphAttribute(const std::string& name_, std::vector<AttributePtr> list) {
  if (!morphAttributes.count(name_)) morphOrder.push_back(name_);
  morphAttributes[name_] = std::move(list);
}
void Geometry::addGroup(double start, double count, int materialIndex) { groups.push_back({start, count, materialIndex}); }
void Geometry::clearGroups() { groups.clear(); }
void Geometry::setDrawRange(double start, double count) {
  drawRange.start = start;
  drawRange.count = count;
}

Geometry& Geometry::applyMatrix4(const Matrix4& matrix) {
  const AttributePtr position = getAttribute("position");
  if (position != nullptr) {
    position->applyMatrix4(matrix);
    position->needsUpdate();
  }
  const AttributePtr normal = getAttribute("normal");
  if (normal != nullptr) {
    const Matrix3 normalMatrix = Matrix3().getNormalMatrix(matrix);
    normal->applyNormalMatrix(normalMatrix);
    normal->needsUpdate();
  }
  const AttributePtr tangent = getAttribute("tangent");
  if (tangent != nullptr) {
    tangent->transformDirection(matrix);
    tangent->needsUpdate();
  }
  if (boundingBox) computeBoundingBox();
  if (boundingSphere) computeBoundingSphere();
  return *this;
}
Geometry& Geometry::applyQuaternion(const Quaternion& q) {
  _m1.makeRotationFromQuaternion(q);
  return applyMatrix4(_m1);
}
Geometry& Geometry::rotateX(double angle) {
  _m1.makeRotationX(angle);
  return applyMatrix4(_m1);
}
Geometry& Geometry::rotateY(double angle) {
  _m1.makeRotationY(angle);
  return applyMatrix4(_m1);
}
Geometry& Geometry::rotateZ(double angle) {
  _m1.makeRotationZ(angle);
  return applyMatrix4(_m1);
}
Geometry& Geometry::translate(double x, double y, double z) {
  _m1.makeTranslation(x, y, z);
  return applyMatrix4(_m1);
}
Geometry& Geometry::scale(double x, double y, double z) {
  _m1.makeScale(x, y, z);
  return applyMatrix4(_m1);
}
Geometry& Geometry::lookAt(const Vector3& vector) {
  // (the TS's one scratch node, at the origin with no parent, looks at `vector`; nothing of a node survives but its rotation, so a
  // node isn't made here, and no id or uuid is spent)
  static const Vector3 origin;
  const Vector3 up(0, 1, 0);
  _m1.lookAt(vector, origin, up);
  Quaternion q;
  q.setFromRotationMatrix(_m1);
  Matrix4 m;
  m.compose(origin, q, Vector3(1, 1, 1));
  return applyMatrix4(m);
}
Geometry& Geometry::center() {
  computeBoundingBox();
  boundingBox->getCenter(_offset).negate();
  translate(_offset.x, _offset.y, _offset.z);
  return *this;
}
Geometry& Geometry::setFromPoints(std::span<const Vector3> points) {
  const AttributePtr positionAttribute = getAttribute("position");
  if (positionAttribute == nullptr) {
    std::vector<double> position;
    for (const Vector3& point : points) {
      position.push_back(point.x);
      position.push_back(point.y);
      position.push_back(or0(point.z));
    }
    setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, position), 3));
  } else {
    // (no more points than the buffer holds)
    const int l = static_cast<int>(js::min(static_cast<double>(points.size()), positionAttribute->count));
    for (int i = 0; i < l; i++) {
      const Vector3& point = points[i];
      positionAttribute->setXYZ(i, point.x, point.y, or0(point.z));
    }
    positionAttribute->needsUpdate();
  }
  return *this;
}

void Geometry::computeBoundingBox() {
  if (!this->boundingBox) {
    this->boundingBox = Box3();
  }

  const AttributePtr position = this->getAttribute("position");
  const std::vector<AttributePtr>* morphAttributesPosition = this->morphAttributes.count("position") ? &this->morphAttributes.at("position") : nullptr;

  if (position != nullptr) {
    this->boundingBox->setFromBufferAttribute(*position);

    // (the morph targets stretch it)
    if (morphAttributesPosition) {
      for (int i = 0, il = static_cast<int>(morphAttributesPosition->size()); i < il; i++) {
        const Attribute& morphAttribute = *(*morphAttributesPosition)[i];
        _box.setFromBufferAttribute(morphAttribute);

        if (this->morphTargetsRelative) {
          _vector.addVectors(this->boundingBox->min, _box.min);
          this->boundingBox->expandByPoint(_vector);

          _vector.addVectors(this->boundingBox->max, _box.max);
          this->boundingBox->expandByPoint(_vector);
        } else {
          this->boundingBox->expandByPoint(_box.min);
          this->boundingBox->expandByPoint(_box.max);
        }
      }
    }
  } else {
    this->boundingBox->makeEmpty();
  }
}

void Geometry::computeBoundingSphere() {
  if (!this->boundingSphere) {
    this->boundingSphere = Sphere();
  }

  const AttributePtr position = this->getAttribute("position");
  const std::vector<AttributePtr>* morphAttributesPosition = this->morphAttributes.count("position") ? &this->morphAttributes.at("position") : nullptr;

  if (position) {
    // (first the centre: the box's)
    Vector3& center = this->boundingSphere->center;

    _box.setFromBufferAttribute(*position);

    if (morphAttributesPosition) {
      for (int i = 0, il = static_cast<int>(morphAttributesPosition->size()); i < il; i++) {
        const Attribute& morphAttribute = *(*morphAttributesPosition)[i];
        _boxMorphTargets.setFromBufferAttribute(morphAttribute);

        if (this->morphTargetsRelative) {
          _vector.addVectors(_box.min, _boxMorphTargets.min);
          _box.expandByPoint(_vector);

          _vector.addVectors(_box.max, _boxMorphTargets.max);
          _box.expandByPoint(_vector);
        } else {
          _box.expandByPoint(_boxMorphTargets.min);
          _box.expandByPoint(_boxMorphTargets.max);
        }
      }
    }

    _box.getCenter(center);

    // (then the radius: the farthest vertex from it, which may be tighter than the box's)
    double maxRadiusSq = 0;

    for (int i = 0, il = static_cast<int>(position->count); i < il; i++) {
      _vector.fromBufferAttribute(*position, i);
      maxRadiusSq = js::max(maxRadiusSq, center.distanceToSquared(_vector));
    }

    if (morphAttributesPosition) {
      for (int i = 0, il = static_cast<int>(morphAttributesPosition->size()); i < il; i++) {
        const Attribute& morphAttribute = *(*morphAttributesPosition)[i];
        const bool morphTargetsRelative = this->morphTargetsRelative;

        for (int j = 0, jl = static_cast<int>(morphAttribute.count); j < jl; j++) {
          _vector.fromBufferAttribute(morphAttribute, j);

          if (morphTargetsRelative) {
            _offset.fromBufferAttribute(*position, j);
            _vector.add(_offset);
          }

          maxRadiusSq = js::max(maxRadiusSq, center.distanceToSquared(_vector));
        }
      }
    }

    this->boundingSphere->radius = std::sqrt(maxRadiusSq);
  }
}

void Geometry::computeVertexNormals() {
  const AttributePtr index = this->index;
  const AttributePtr positionAttribute = this->getAttribute("position");

  if (positionAttribute != nullptr) {
    AttributePtr normalAttribute = this->getAttribute("normal");

    if (normalAttribute == nullptr) {
      normalAttribute = std::make_shared<Attribute>(TypedArray(ArrayKind::f32, static_cast<int>(positionAttribute->count * 3)), 3);
      this->setAttribute("normal", normalAttribute);
    } else {
      // (reset existing normals to zero)
      for (int i = 0, il = static_cast<int>(normalAttribute->count); i < il; i++) {
        normalAttribute->setXYZ(i, 0, 0, 0);
      }
    }

    Vector3 pA, pB, pC;
    Vector3 nA, nB, nC;
    Vector3 cb, ab;

    if (index) {
      // (indexed: face normals summed into each vertex)
      for (int i = 0, il = static_cast<int>(index->count); i < il; i += 3) {
        const int vA = static_cast<int>(index->getX(i + 0));
        const int vB = static_cast<int>(index->getX(i + 1));
        const int vC = static_cast<int>(index->getX(i + 2));

        pA.fromBufferAttribute(*positionAttribute, vA);
        pB.fromBufferAttribute(*positionAttribute, vB);
        pC.fromBufferAttribute(*positionAttribute, vC);

        cb.subVectors(pC, pB);
        ab.subVectors(pA, pB);
        cb.cross(ab);

        nA.fromBufferAttribute(*normalAttribute, vA);
        nB.fromBufferAttribute(*normalAttribute, vB);
        nC.fromBufferAttribute(*normalAttribute, vC);

        nA.add(cb);
        nB.add(cb);
        nC.add(cb);

        normalAttribute->setXYZ(vA, nA.x, nA.y, nA.z);
        normalAttribute->setXYZ(vB, nB.x, nB.y, nB.z);
        normalAttribute->setXYZ(vC, nC.x, nC.y, nC.z);
      }
    } else {
      // (non-indexed: each triangle's own face normal)
      for (int i = 0, il = static_cast<int>(positionAttribute->count); i < il; i += 3) {
        pA.fromBufferAttribute(*positionAttribute, i + 0);
        pB.fromBufferAttribute(*positionAttribute, i + 1);
        pC.fromBufferAttribute(*positionAttribute, i + 2);

        cb.subVectors(pC, pB);
        ab.subVectors(pA, pB);
        cb.cross(ab);

        normalAttribute->setXYZ(i + 0, cb.x, cb.y, cb.z);
        normalAttribute->setXYZ(i + 1, cb.x, cb.y, cb.z);
        normalAttribute->setXYZ(i + 2, cb.x, cb.y, cb.z);
      }
    }

    this->normalizeNormals();

    normalAttribute->needsUpdate();
  }
}

void Geometry::normalizeNormals() {
  const AttributePtr normals = this->getAttribute("normal");

  for (int i = 0, il = static_cast<int>(normals->count); i < il; i++) {
    _vector.fromBufferAttribute(*normals, i);
    _vector.normalize();
    normals->setXYZ(i, _vector.x, _vector.y, _vector.z);
  }
}

std::shared_ptr<Geometry> Geometry::toNonIndexed(const std::shared_ptr<Geometry>& self) {
  if (index == nullptr) return self;

  auto geometry2 = std::make_shared<Geometry>();
  const TypedArray& indices = index->array;

  for (const std::string& name_ : attributeOrder) geometry2->setAttribute(name_, convertBufferAttribute(*attributes.at(name_), indices));

  for (const std::string& name_ : morphOrder) {
    std::vector<AttributePtr> morphArray;
    for (const AttributePtr& attribute : morphAttributes.at(name_)) morphArray.push_back(convertBufferAttribute(*attribute, indices));
    geometry2->setMorphAttribute(name_, std::move(morphArray));
  }

  geometry2->morphTargetsRelative = morphTargetsRelative;
  for (const GeometryGroup& group : groups) geometry2->addGroup(group.start, group.count, group.materialIndex);
  return geometry2;
}

GeometryPtr Geometry::clone() const {
  auto g = std::make_shared<Geometry>();
  g->copy(*this);
  return g;
}

Geometry& Geometry::copy(const Geometry& source) {
  // (reset)
  index = nullptr;
  attributes.clear();
  attributeOrder.clear();
  morphAttributes.clear();
  morphOrder.clear();
  groups.clear();
  boundingBox.reset();
  boundingSphere.reset();

  name = source.name;
  if (source.index != nullptr) setIndex(source.index->clone());
  for (const std::string& name_ : source.attributeOrder) setAttribute(name_, source.attributes.at(name_)->clone());
  for (const std::string& name_ : source.morphOrder) {
    std::vector<AttributePtr> array;
    for (const AttributePtr& a : source.morphAttributes.at(name_)) array.push_back(a->clone());
    setMorphAttribute(name_, std::move(array));
  }
  morphTargetsRelative = source.morphTargetsRelative;
  for (const GeometryGroup& group : source.groups) addGroup(group.start, group.count, group.materialIndex);
  if (source.boundingBox) boundingBox = source.boundingBox->clone();
  if (source.boundingSphere) boundingSphere = source.boundingSphere->clone();
  drawRange = source.drawRange;
  userData = source.userData;
  return *this;
}

void Geometry::dispose() const { dispatchEvent({"dispose"}); }

}  // namespace keel::lit
