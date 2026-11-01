// Node: packages/lit/src/core/Node.ts (r180's Object3D, MIT, see packages/lit/NOTICE), and the parts of Box3 and Frustum
// that walk it. raycast and toJSON are not ported, as there.
#include <algorithm>

#include "keel/lit_core.hpp"

namespace keel::lit {
namespace {

int _object3DId = 0;
thread_local Vector3 _v1;
thread_local Quaternion _q1;
thread_local Matrix4 _m1;
thread_local Vector3 _target;
thread_local Vector3 _position;
thread_local Vector3 _scale;
thread_local Quaternion _quaternion;
const Vector3 _xAxis(1, 0, 0), _yAxis(0, 1, 0), _zAxis(0, 0, 1);
thread_local Vector3 _vector;
thread_local Box3 _box;
thread_local Sphere _sphere;

}  // namespace

const Vector3 Node::DEFAULT_UP(0, 1, 0);

Node::Node() : id(_object3DId++), uuid(generateUUID()), up(DEFAULT_UP) {
  rotation._onChange([this] { quaternion.setFromEuler(rotation, false); });
  quaternion._onChange([this] { rotation.setFromQuaternion(quaternion, std::nullopt, false); });
}

Vector3& Node::getVertexPosition(int, Vector3& target) const { return target; }

void Node::applyMatrix4(const Matrix4& m) {
  if (matrixAutoUpdate) updateMatrix();
  matrix.premultiply(m);
  matrix.decompose(position, quaternion, scale);
}
Node& Node::applyQuaternion(const Quaternion& q) {
  quaternion.premultiply(q);
  return *this;
}
void Node::setRotationFromAxisAngle(const Vector3& axis, double angle) { quaternion.setFromAxisAngle(axis, angle); }
void Node::setRotationFromEuler(const Euler& euler) { quaternion.setFromEuler(euler, true); }
void Node::setRotationFromMatrix(const Matrix4& m) { quaternion.setFromRotationMatrix(m); }
void Node::setRotationFromQuaternion(const Quaternion& q) { quaternion.copy(q); }
Node& Node::rotateOnAxis(const Vector3& axis, double angle) {
  _q1.setFromAxisAngle(axis, angle);
  quaternion.multiply(_q1);
  return *this;
}
Node& Node::rotateOnWorldAxis(const Vector3& axis, double angle) {
  _q1.setFromAxisAngle(axis, angle);
  quaternion.premultiply(_q1);
  return *this;
}
Node& Node::rotateX(double angle) { return rotateOnAxis(_xAxis, angle); }
Node& Node::rotateY(double angle) { return rotateOnAxis(_yAxis, angle); }
Node& Node::rotateZ(double angle) { return rotateOnAxis(_zAxis, angle); }
Node& Node::translateOnAxis(const Vector3& axis, double distance) {
  _v1.copy(axis).applyQuaternion(quaternion);
  position.add(_v1.multiplyScalar(distance));
  return *this;
}
Node& Node::translateX(double distance) { return translateOnAxis(_xAxis, distance); }
Node& Node::translateY(double distance) { return translateOnAxis(_yAxis, distance); }
Node& Node::translateZ(double distance) { return translateOnAxis(_zAxis, distance); }
Vector3& Node::localToWorld(Vector3& vector) {
  updateWorldMatrix(true, false);
  return vector.applyMatrix4(matrixWorld);
}
Vector3& Node::worldToLocal(Vector3& vector) {
  updateWorldMatrix(true, false);
  return vector.applyMatrix4(_m1.copy(matrixWorld).invert());
}
void Node::lookAt(double x, double y, double z) { lookAt(Vector3(x, y, z)); }
void Node::lookAt(const Vector3& target) {
  _target.copy(target);
  Node* const parent_ = parent;
  updateWorldMatrix(true, false);
  _position.setFromMatrixPosition(matrixWorld);
  if (isCamera() || isLight()) {
    _m1.lookAt(_position, _target, up);
  } else {
    _m1.lookAt(_target, _position, up);
  }
  quaternion.setFromRotationMatrix(_m1);
  if (parent_) {
    _m1.extractRotation(parent_->matrixWorld);
    _q1.setFromRotationMatrix(_m1);
    quaternion.premultiply(_q1.invert());
  }
}

Node& Node::add(const NodePtr& object) {
  if (object.get() == this || object == nullptr) return *this;
  object->removeFromParent();
  object->parent = this;
  children.push_back(object);
  object->dispatchEvent({"added"});
  dispatchEvent({"childadded", nullptr, object.get()});
  return *this;
}
Node& Node::remove(const NodePtr& object) {
  const auto at = std::find(children.begin(), children.end(), object);
  if (at != children.end()) {
    object->parent = nullptr;
    children.erase(at);
    object->dispatchEvent({"removed"});
    dispatchEvent({"childremoved", nullptr, object.get()});
  }
  return *this;
}
Node& Node::removeFromParent() {
  if (parent != nullptr) parent->remove(shared_from_this());
  return *this;
}
Node& Node::clear() {
  const std::vector<NodePtr> list = children;
  for (const NodePtr& child : list) remove(child);
  return *this;
}
Node& Node::attach(const NodePtr& object) {
  updateWorldMatrix(true, false);
  _m1.copy(matrixWorld).invert();
  if (object->parent != nullptr) {
    object->parent->updateWorldMatrix(true, false);
    _m1.multiply(object->parent->matrixWorld);
  }
  object->applyMatrix4(_m1);
  object->removeFromParent();
  object->parent = this;
  children.push_back(object);
  object->updateWorldMatrix(false, true);
  object->dispatchEvent({"added"});
  dispatchEvent({"childadded", nullptr, object.get()});
  return *this;
}
Node* Node::getObjectById(int id_) {
  if (id == id_) return this;
  for (const NodePtr& child : children) {
    if (Node* object = child->getObjectById(id_)) return object;
  }
  return nullptr;
}
Node* Node::getObjectByName(const std::string& name_) {
  if (name == name_) return this;
  for (const NodePtr& child : children) {
    if (Node* object = child->getObjectByName(name_)) return object;
  }
  return nullptr;
}
void Node::getObjectsByName(const std::string& name_, std::vector<Node*>& result) {
  if (name == name_) result.push_back(this);
  for (const NodePtr& child : children) child->getObjectsByName(name_, result);
}
Vector3& Node::getWorldPosition(Vector3& target) {
  updateWorldMatrix(true, false);
  return target.setFromMatrixPosition(matrixWorld);
}
Quaternion& Node::getWorldQuaternion(Quaternion& target) {
  updateWorldMatrix(true, false);
  matrixWorld.decompose(_position, target, _scale);
  return target;
}
Vector3& Node::getWorldScale(Vector3& target) {
  updateWorldMatrix(true, false);
  matrixWorld.decompose(_position, _quaternion, target);
  return target;
}
Vector3& Node::getWorldDirection(Vector3& target) {
  updateWorldMatrix(true, false);
  const auto& e = matrixWorld.elements;
  return target.set(e[8], e[9], e[10]).normalize();
}
void Node::traverse(const std::function<void(Node&)>& callback) {
  callback(*this);
  for (const NodePtr& child : children) child->traverse(callback);
}
void Node::traverseVisible(const std::function<void(Node&)>& callback) {
  if (visible == false) return;
  callback(*this);
  for (const NodePtr& child : children) child->traverseVisible(callback);
}
void Node::traverseAncestors(const std::function<void(Node&)>& callback) {
  if (parent != nullptr) {
    callback(*parent);
    parent->traverseAncestors(callback);
  }
}
void Node::updateMatrix() {
  matrix.compose(position, quaternion, scale);
  matrixWorldNeedsUpdate = true;
}
void Node::updateMatrixWorld(bool force) {
  if (matrixAutoUpdate) updateMatrix();
  if (matrixWorldNeedsUpdate || force) {
    if (matrixWorldAutoUpdate == true) {
      if (parent == nullptr) {
        matrixWorld.copy(matrix);
      } else {
        matrixWorld.multiplyMatrices(parent->matrixWorld, matrix);
      }
    }
    matrixWorldNeedsUpdate = false;
    force = true;
  }
  // (descendants follow when this one changed)
  for (const NodePtr& child : children) child->updateMatrixWorld(force);
}
void Node::updateWorldMatrix(bool updateParents, bool updateChildren) {
  if (updateParents == true && parent != nullptr) parent->updateWorldMatrix(true, false);
  if (matrixAutoUpdate) updateMatrix();
  if (matrixWorldAutoUpdate == true) {
    if (parent == nullptr) {
      matrixWorld.copy(matrix);
    } else {
      matrixWorld.multiplyMatrices(parent->matrixWorld, matrix);
    }
  }
  if (updateChildren == true) {
    for (const NodePtr& child : children) child->updateWorldMatrix(false, true);
  }
}
NodePtr Node::fresh() const { return std::make_shared<Node>(); }
NodePtr Node::clone(bool recursive) const {
  NodePtr n = fresh();
  n->copy(*this, recursive);
  return n;
}
Node& Node::copy(const Node& source, bool recursive) {
  name = source.name;
  up.copy(source.up);
  position.copy(source.position);
  rotation.order(source.rotation._order);
  quaternion.copy(source.quaternion);
  scale.copy(source.scale);
  matrix.copy(source.matrix);
  matrixWorld.copy(source.matrixWorld);
  matrixAutoUpdate = source.matrixAutoUpdate;
  matrixWorldAutoUpdate = source.matrixWorldAutoUpdate;
  matrixWorldNeedsUpdate = source.matrixWorldNeedsUpdate;
  layers.mask = source.layers.mask;
  visible = source.visible;
  castShadow = source.castShadow;
  receiveShadow = source.receiveShadow;
  frustumCulled = source.frustumCulled;
  renderOrder = source.renderOrder;
  userData = source.userData;
  if (recursive == true) {
    for (const NodePtr& child : source.children) add(child->clone());
  }
  return *this;
}

Box3& Box3::setFromObject(Node& object, bool precise) {
  makeEmpty();
  return expandByObject(object, precise);
}

Box3& Box3::expandByObject(Node& object, bool precise) {
  // (the world-space box of the object and its children; the world matrices are brought up to date first)
  object.updateWorldMatrix(false, false);

  const GeometryPtr geometry = object.nodeGeometry();

  if (geometry != nullptr) {
    const AttributePtr positionAttribute = geometry->getAttribute("position");

    // (precise: every vertex, through the world matrix; skipped for instanced meshes)
    if (precise == true && positionAttribute != nullptr && object.isInstancedMesh() != true) {
      for (int i = 0, l = static_cast<int>(positionAttribute->count); i < l; i++) {
        if (object.isMesh() == true) {
          object.getVertexPosition(i, _vector);
        } else {
          _vector.fromBufferAttribute(*positionAttribute, i);
        }
        _vector.applyMatrix4(object.matrixWorld);
        expandByPoint(_vector);
      }
    } else {
      if (object.ownBoundingBox() != nullptr) {
        // (an object with its own box: instanced meshes, batches)
        if (!object.ownBoundingBox()->has_value()) object.computeOwnBoundingBox();
        _box.copy(**object.ownBoundingBox());
      } else {
        // (the geometry's box)
        if (!geometry->boundingBox) geometry->computeBoundingBox();
        _box.copy(*geometry->boundingBox);
      }
      _box.applyMatrix4(object.matrixWorld);
      union_(_box);
    }
  }

  for (const NodePtr& child : object.children) expandByObject(*child, precise);

  return *this;
}

bool Frustum::intersectsObject(Node& object) const {
  if (object.ownBoundingSphere() != nullptr) {
    if (!object.ownBoundingSphere()->has_value()) object.computeOwnBoundingSphere();
    _sphere.copy(**object.ownBoundingSphere()).applyMatrix4(object.matrixWorld);
  } else {
    const GeometryPtr geometry = object.nodeGeometry();
    if (!geometry->boundingSphere) geometry->computeBoundingSphere();
    _sphere.copy(*geometry->boundingSphere).applyMatrix4(object.matrixWorld);
  }
  return intersectsSphere(_sphere);
}

}  // namespace keel::lit
