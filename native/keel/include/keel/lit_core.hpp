// keel/lit's core: packages/lit/src/core and src/constants.ts, r180's scene core (MIT, see packages/lit/NOTICE) under
// KEEL's names. Constants stay KEEL's typed strings, as in the TS, and r180_number maps one back to r180's number. Attributes,
// geometries and nodes are shared objects (a mesh holds a pointer, as in the TS); ids and uuids come from the same counters and
// the same stream in the same order, so a run's identities match too.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/lit_math.hpp"

namespace keel::lit {

/** r180's number for a KEEL constant: r180_number("side", "both") is 2. Throws on a table or name that isn't there. */
int r180_number(std::string_view table, std::string_view name);

/** A JS typed array: stored as its kind, written with JS's conversions, read back as a double. */
class TypedArray {
 public:
  ArrayKind kind = ArrayKind::f32;
  std::vector<std::uint8_t> bytes;
  TypedArray() = default;
  TypedArray(ArrayKind k, int length);
  TypedArray(ArrayKind k, std::span<const double> values);
  int length() const;
  double get(int i) const;
  void set(int i, double value);
  void set(std::span<const double> values, int offset = 0);
  double operator[](int i) const { return get(i); }
};

using UserData = std::map<std::string, std::string>;
struct UpdateRange {
  int start = 0, count = 0;
};

class Emitter;
struct EmitterEvent {
  std::string type;
  const Emitter* target = nullptr;
  class Node* child = nullptr;
};
using Listener = std::shared_ptr<std::function<void(const EmitterEvent&)>>;

class Emitter {
 public:
  virtual ~Emitter() = default;
  void addEventListener(const std::string& type, const Listener& listener);
  bool hasEventListener(const std::string& type, const Listener& listener) const;
  void removeEventListener(const std::string& type, const Listener& listener);
  void dispatchEvent(EmitterEvent event) const;

 private:
  std::map<std::string, std::vector<Listener>> _listeners;
};

class Layers {
 public:
  // (a JS number: `set` leaves it unsigned, the others signed)
  double mask = 1;
  void set(int layer);
  void enable(int layer);
  void enableAll();
  void toggle(int layer);
  void disable(int layer);
  void disableAll();
  bool test(const Layers& layers) const;
  bool isEnabled(int layer) const;
};

class Attribute;
using AttributePtr = std::shared_ptr<Attribute>;

class Attribute {
 public:
  int id;
  std::string name;
  TypedArray array;
  int itemSize;
  double count;
  bool normalized;
  std::string usage = "static";
  std::vector<UpdateRange> updateRanges;
  std::string gpuType = "float";
  int version = 0;

  Attribute(TypedArray array, int itemSize, bool normalized = false);
  virtual ~Attribute() = default;
  void needsUpdate() { version++; }
  Attribute& setUsage(std::string value);
  void addUpdateRange(int start, int count);
  void clearUpdateRanges();
  virtual Attribute& copy(const Attribute& source);
  Attribute& copyAt(int index1, const Attribute& attribute, int index2);
  Attribute& copyArray(std::span<const double> values);
  Attribute& applyMatrix3(const Matrix3& m);
  Attribute& applyMatrix4(const Matrix4& m);
  Attribute& applyNormalMatrix(const Matrix3& m);
  Attribute& transformDirection(const Matrix4& m);
  Attribute& set(std::span<const double> value, int offset = 0);
  double getComponent(int index, int component) const;
  Attribute& setComponent(int index, int component, double value);
  double getX(int index) const;
  double getY(int index) const;
  double getZ(int index) const;
  double getW(int index) const;
  Attribute& setX(int index, double x);
  Attribute& setY(int index, double y);
  Attribute& setZ(int index, double z);
  Attribute& setW(int index, double w);
  Attribute& setXY(int index, double x, double y);
  Attribute& setXYZ(int index, double x, double y, double z);
  Attribute& setXYZW(int index, double x, double y, double z, double w);
  virtual AttributePtr clone() const;
};

class InstanceAttribute : public Attribute {
 public:
  int meshPerAttribute;
  InstanceAttribute(TypedArray array, int itemSize, bool normalized = false, int meshPerAttribute = 1);
  Attribute& copy(const Attribute& source) override;
  AttributePtr clone() const override;
};

struct GeometryGroup {
  double start = 0, count = 0;
  int materialIndex = 0;
};
struct DrawRange {
  double start = 0, count = kInf;
};

class Geometry;
using GeometryPtr = std::shared_ptr<Geometry>;

/** Vertex data for a mesh: attributes, an optional index, groups and bounds (r180's BufferGeometry). */
class Geometry : public Emitter {
 public:
  int id;
  std::string uuid, name, type = "Geometry";
  AttributePtr index, indirect;
  // (insertion order is kept beside the map: the TS's `for in` walks that order)
  std::map<std::string, AttributePtr> attributes;
  std::vector<std::string> attributeOrder;
  std::map<std::string, std::vector<AttributePtr>> morphAttributes;
  std::vector<std::string> morphOrder;
  bool morphTargetsRelative = false;
  std::vector<GeometryGroup> groups;
  std::optional<Box3> boundingBox;
  std::optional<Sphere> boundingSphere;
  DrawRange drawRange;
  std::shared_ptr<UserData> userData = std::make_shared<UserData>();

  Geometry();
  AttributePtr getIndex() const { return index; }
  Geometry& setIndex(AttributePtr attribute);
  /** Uint32 when an index reaches 65535, else Uint16. */
  Geometry& setIndex(std::span<const double> list);
  AttributePtr getAttribute(const std::string& name) const;
  Geometry& setAttribute(const std::string& name, AttributePtr attribute);
  Geometry& deleteAttribute(const std::string& name);
  bool hasAttribute(const std::string& name) const;
  void setMorphAttribute(const std::string& name, std::vector<AttributePtr> list);
  void addGroup(double start, double count, int materialIndex = 0);
  void clearGroups();
  void setDrawRange(double start, double count);
  Geometry& applyMatrix4(const Matrix4& matrix);
  Geometry& applyQuaternion(const Quaternion& q);
  Geometry& rotateX(double angle);
  Geometry& rotateY(double angle);
  Geometry& rotateZ(double angle);
  Geometry& translate(double x, double y, double z);
  Geometry& scale(double x, double y, double z);
  Geometry& lookAt(const Vector3& vector);
  Geometry& center();
  Geometry& setFromPoints(std::span<const Vector3> points);
  void computeBoundingBox();
  void computeBoundingSphere();
  void computeVertexNormals();
  void normalizeNormals();
  /** A copy with every indexed vertex written out; this geometry itself if it has no index. */
  std::shared_ptr<Geometry> toNonIndexed(const std::shared_ptr<Geometry>& self);
  GeometryPtr clone() const;
  Geometry& copy(const Geometry& source);
  void dispose() const;
};

class Node;
using NodePtr = std::shared_ptr<Node>;
class Material;
using MaterialPtr = std::shared_ptr<Material>;

/** A thing in the scene graph with a transform (r180's Object3D). Made with make_shared, never copied: its watches hold `this`. */
class Node : public Emitter, public std::enable_shared_from_this<Node> {
 public:
  static const Vector3 DEFAULT_UP;
  int id;
  std::string uuid, name, type = "Node";
  Node* parent = nullptr;
  std::vector<NodePtr> children;
  Vector3 up;
  Vector3 position;
  Euler rotation;
  Quaternion quaternion;
  Vector3 scale{1, 1, 1};
  Matrix4 modelViewMatrix;
  Matrix3 normalMatrix;
  Matrix4 matrix, matrixWorld;
  bool matrixAutoUpdate = true, matrixWorldAutoUpdate = true, matrixWorldNeedsUpdate = false;
  Layers layers;
  bool visible = true, castShadow = false, receiveShadow = false, frustumCulled = true;
  double renderOrder = 0;
  MaterialPtr customDepthMaterial, customDistanceMaterial;
  UserData userData;

  Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  // What the TS reads from flags and optional fields.
  virtual bool isCamera() const { return false; }
  virtual bool isLight() const { return false; }
  virtual bool isMesh() const { return false; }
  virtual bool isInstancedMesh() const { return false; }
  virtual GeometryPtr nodeGeometry() const { return nullptr; }
  /** An object with its own bounds keeps them here (r180's instanced mesh). */
  virtual bool hasOwnBounds() const { return false; }
  virtual std::optional<Box3>* ownBoundingBox() { return nullptr; }
  virtual std::optional<Sphere>* ownBoundingSphere() { return nullptr; }
  virtual void computeOwnBoundingBox() {}
  virtual void computeOwnBoundingSphere() {}
  virtual Vector3& getVertexPosition(int index, Vector3& target) const;

  void applyMatrix4(const Matrix4& matrix);
  Node& applyQuaternion(const Quaternion& q);
  void setRotationFromAxisAngle(const Vector3& axis, double angle);
  void setRotationFromEuler(const Euler& euler);
  void setRotationFromMatrix(const Matrix4& m);
  void setRotationFromQuaternion(const Quaternion& q);
  Node& rotateOnAxis(const Vector3& axis, double angle);
  Node& rotateOnWorldAxis(const Vector3& axis, double angle);
  Node& rotateX(double angle);
  Node& rotateY(double angle);
  Node& rotateZ(double angle);
  Node& translateOnAxis(const Vector3& axis, double distance);
  Node& translateX(double distance);
  Node& translateY(double distance);
  Node& translateZ(double distance);
  Vector3& localToWorld(Vector3& vector);
  Vector3& worldToLocal(Vector3& vector);
  void lookAt(const Vector3& target);
  void lookAt(double x, double y, double z);
  Node& add(const NodePtr& object);
  Node& remove(const NodePtr& object);
  Node& removeFromParent();
  Node& clear();
  Node& attach(const NodePtr& object);
  Node* getObjectById(int id);
  Node* getObjectByName(const std::string& name);
  void getObjectsByName(const std::string& name, std::vector<Node*>& result);
  Vector3& getWorldPosition(Vector3& target);
  Quaternion& getWorldQuaternion(Quaternion& target);
  Vector3& getWorldScale(Vector3& target);
  virtual Vector3& getWorldDirection(Vector3& target);
  void traverse(const std::function<void(Node&)>& callback);
  void traverseVisible(const std::function<void(Node&)>& callback);
  void traverseAncestors(const std::function<void(Node&)>& callback);
  void updateMatrix();
  virtual void updateMatrixWorld(bool force = false);
  virtual void updateWorldMatrix(bool updateParents, bool updateChildren);
  virtual NodePtr clone(bool recursive = true) const;
  virtual Node& copy(const Node& source, bool recursive = true);

 protected:
  /** `new this.constructor()`. */
  virtual NodePtr fresh() const;
};

}  // namespace keel::lit
