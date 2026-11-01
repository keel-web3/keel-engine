// Emitter, Layers, Attribute, the typed arrays and the constant tables: packages/lit/src/core and src/constants.ts (r180,
// MIT, see packages/lit/NOTICE).
#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "keel/lit_core.hpp"

namespace keel::lit {
namespace {

using Row = std::pair<std::string_view, int>;
const std::map<std::string_view, std::vector<Row>>& tables() {
  static const std::map<std::string_view, std::vector<Row>> t = {
      {"side", {{"front", 0}, {"back", 1}, {"both", 2}}},
      {"blending", {{"none", 0}, {"normal", 1}, {"add", 2}, {"subtract", 3}, {"multiply", 4}, {"custom", 5}}},
      {"blendEquation", {{"add", 100}, {"subtract", 101}, {"reverse-subtract", 102}, {"min", 103}, {"max", 104}}},
      {"blendFactor", {{"zero", 200}, {"one", 201}, {"src-color", 202}, {"one-minus-src-color", 203}, {"src-alpha", 204}, {"one-minus-src-alpha", 205}, {"dst-alpha", 206}, {"one-minus-dst-alpha", 207}, {"dst-color", 208}, {"one-minus-dst-color", 209}, {"src-alpha-saturate", 210}, {"constant-color", 211}, {"one-minus-constant-color", 212}, {"constant-alpha", 213}, {"one-minus-constant-alpha", 214}}},
      {"depthFunc", {{"never", 0}, {"always", 1}, {"less", 2}, {"less-equal", 3}, {"equal", 4}, {"greater-equal", 5}, {"greater", 6}, {"not-equal", 7}}},
      {"compareFunc", {{"never", 512}, {"less", 513}, {"equal", 514}, {"less-equal", 515}, {"greater", 516}, {"not-equal", 517}, {"greater-equal", 518}, {"always", 519}}},
      {"stencilOp", {{"zero", 0}, {"keep", 7680}, {"replace", 7681}, {"increment", 7682}, {"decrement", 7683}, {"increment-wrap", 34055}, {"decrement-wrap", 34056}, {"invert", 5386}}},
      {"combine", {{"multiply", 0}, {"mix", 1}, {"add", 2}}},
      {"normalMapType", {{"tangent", 0}, {"object", 1}}},
      {"depthPacking", {{"basic", 3200}, {"rgba", 3201}, {"rgb", 3202}, {"rg", 3203}}},
      {"mapping", {{"uv", 300}, {"cube-reflection", 301}, {"cube-refraction", 302}, {"equirect-reflection", 303}, {"equirect-refraction", 304}, {"cube-uv-reflection", 306}}},
      {"wrapping", {{"repeat", 1000}, {"clamp", 1001}, {"mirror", 1002}}},
      {"filter", {{"nearest", 1003}, {"nearest-mipmap-nearest", 1004}, {"nearest-mipmap-linear", 1005}, {"linear", 1006}, {"linear-mipmap-nearest", 1007}, {"linear-mipmap-linear", 1008}}},
      {"textureType", {{"u8", 1009}, {"i8", 1010}, {"i16", 1011}, {"u16", 1012}, {"int", 1013}, {"uint", 1014}, {"float", 1015}, {"half", 1016}, {"u4444", 1017}, {"u5551", 1018}, {"depth24-stencil8", 1020}, {"u5999", 35902}, {"u101111", 35899}}},
      {"pixelFormat", {{"alpha", 1021}, {"rgb", 1022}, {"rgba", 1023}, {"depth", 1026}, {"depth-stencil", 1027}, {"red", 1028}, {"red-integer", 1029}, {"rg", 1030}, {"rg-integer", 1031}, {"rgb-integer", 1032}, {"rgba-integer", 1033}}},
      {"usage", {{"static", 35044}, {"dynamic", 35048}, {"stream", 35040}, {"static-read", 35045}, {"dynamic-read", 35049}, {"stream-read", 35041}, {"static-copy", 35046}, {"dynamic-copy", 35050}, {"stream-copy", 35042}}},
      {"shadowMapType", {{"basic", 0}, {"pcf", 1}, {"pcf-soft", 2}, {"vsm", 3}}},
      {"toneMapping", {{"none", 0}, {"linear", 1}, {"reinhard", 2}, {"cineon", 3}, {"aces-filmic", 4}, {"custom", 5}, {"agx", 6}, {"neutral", 7}}},
      {"cullFace", {{"none", 0}, {"back", 1}, {"front", 2}, {"front-back", 3}}},
      {"coordinateSystem", {{"webgl", 2000}, {"webgpu", 2001}}},
  };
  return t;
}

int width_of(ArrayKind k) {
  switch (k) {
    case ArrayKind::f32: case ArrayKind::u32: case ArrayKind::i32: return 4;
    case ArrayKind::u16: case ArrayKind::i16: return 2;
    default: return 1;
  }
}
template <class T>
T read_at(const std::vector<std::uint8_t>& b, int i) {
  T v;
  std::memcpy(&v, b.data() + i * sizeof(T), sizeof(T));
  return v;
}
template <class T>
void write_at(std::vector<std::uint8_t>& b, int i, T v) {
  std::memcpy(b.data() + i * sizeof(T), &v, sizeof(T));
}

thread_local Vector3 _vector;
thread_local Vector2 _vector2;
int _id = 0;

}  // namespace

int r180_number(std::string_view table, std::string_view name) {
  const auto t = tables().find(table);
  if (t != tables().end()) {
    for (const Row& r : t->second) {
      if (r.first == name) return r.second;
    }
  }
  throw std::runtime_error("no r180 number for " + std::string(table) + "." + std::string(name));
}

TypedArray::TypedArray(ArrayKind k, int length) : kind(k), bytes(static_cast<std::size_t>(length) * width_of(k)) {}
TypedArray::TypedArray(ArrayKind k, std::span<const double> values) : TypedArray(k, static_cast<int>(values.size())) { set(values); }
int TypedArray::length() const { return static_cast<int>(bytes.size()) / width_of(kind); }
double TypedArray::get(int i) const {
  switch (kind) {
    case ArrayKind::f32: return read_at<float>(bytes, i);
    case ArrayKind::u32: return read_at<std::uint32_t>(bytes, i);
    case ArrayKind::u16: return read_at<std::uint16_t>(bytes, i);
    case ArrayKind::u8: return read_at<std::uint8_t>(bytes, i);
    case ArrayKind::i32: return read_at<std::int32_t>(bytes, i);
    case ArrayKind::i16: return read_at<std::int16_t>(bytes, i);
    case ArrayKind::i8: return read_at<std::int8_t>(bytes, i);
  }
  return 0;
}
void TypedArray::set(int i, double value) {
  switch (kind) {
    case ArrayKind::f32: write_at<float>(bytes, i, static_cast<float>(value)); break;
    case ArrayKind::u32: write_at<std::uint32_t>(bytes, i, to_uint32(value)); break;
    case ArrayKind::u16: write_at<std::uint16_t>(bytes, i, static_cast<std::uint16_t>(to_uint32(value))); break;
    case ArrayKind::u8: write_at<std::uint8_t>(bytes, i, static_cast<std::uint8_t>(to_uint32(value))); break;
    case ArrayKind::i32: write_at<std::int32_t>(bytes, i, to_int32(value)); break;
    case ArrayKind::i16: write_at<std::int16_t>(bytes, i, static_cast<std::int16_t>(to_uint32(value))); break;
    case ArrayKind::i8: write_at<std::int8_t>(bytes, i, static_cast<std::int8_t>(to_uint32(value))); break;
  }
}
void TypedArray::set(std::span<const double> values, int offset) {
  for (std::size_t i = 0; i < values.size(); ++i) set(offset + static_cast<int>(i), values[i]);
}

void Emitter::addEventListener(const std::string& type, const Listener& listener) {
  auto& list = _listeners[type];
  if (std::find(list.begin(), list.end(), listener) == list.end()) list.push_back(listener);
}
bool Emitter::hasEventListener(const std::string& type, const Listener& listener) const {
  const auto list = _listeners.find(type);
  return list != _listeners.end() && std::find(list->second.begin(), list->second.end(), listener) != list->second.end();
}
void Emitter::removeEventListener(const std::string& type, const Listener& listener) {
  const auto list = _listeners.find(type);
  if (list == _listeners.end()) return;
  const auto at = std::find(list->second.begin(), list->second.end(), listener);
  if (at != list->second.end()) list->second.erase(at);
}
void Emitter::dispatchEvent(EmitterEvent event) const {
  const auto list = _listeners.find(event.type);
  if (list == _listeners.end()) return;
  event.target = this;
  // (a copy, in case listeners are removed while iterating)
  const std::vector<Listener> array = list->second;
  for (const Listener& l : array) (*l)(event);
}

namespace {
std::int32_t bit(int layer) { return static_cast<std::int32_t>(1u << (layer & 31)); }
}  // namespace
void Layers::set(int layer) { mask = static_cast<std::uint32_t>(bit(layer)); }
void Layers::enable(int layer) { mask = to_int32(mask) | bit(layer); }
void Layers::enableAll() { mask = -1; }
void Layers::toggle(int layer) { mask = to_int32(mask) ^ bit(layer); }
void Layers::disable(int layer) { mask = to_int32(mask) & ~bit(layer); }
void Layers::disableAll() { mask = 0; }
bool Layers::test(const Layers& layers) const { return (to_int32(mask) & to_int32(layers.mask)) != 0; }
bool Layers::isEnabled(int layer) const { return (to_int32(mask) & bit(layer)) != 0; }

Attribute::Attribute(TypedArray array_, int itemSize_, bool normalized_) : id(_id++), array(std::move(array_)), itemSize(itemSize_), count(static_cast<double>(array.length()) / itemSize_), normalized(normalized_) {}
Attribute& Attribute::setUsage(std::string value) {
  usage = std::move(value);
  return *this;
}
void Attribute::addUpdateRange(int start, int count_) { updateRanges.push_back({start, count_}); }
void Attribute::clearUpdateRanges() { updateRanges.clear(); }
Attribute& Attribute::copy(const Attribute& source) {
  name = source.name;
  array = source.array;
  itemSize = source.itemSize;
  count = source.count;
  normalized = source.normalized;
  usage = source.usage;
  gpuType = source.gpuType;
  return *this;
}
Attribute& Attribute::copyAt(int index1, const Attribute& attribute, int index2) {
  index1 *= itemSize;
  index2 *= attribute.itemSize;
  for (int i = 0, l = itemSize; i < l; i++) array.set(index1 + i, attribute.array.get(index2 + i));
  return *this;
}
Attribute& Attribute::copyArray(std::span<const double> values) {
  array.set(values);
  return *this;
}
Attribute& Attribute::applyMatrix3(const Matrix3& m) {
  if (itemSize == 2) {
    for (int i = 0, l = static_cast<int>(count); i < l; i++) {
      _vector2.fromBufferAttribute(*this, i);
      _vector2.applyMatrix3(m);
      setXY(i, _vector2.x, _vector2.y);
    }
  } else if (itemSize == 3) {
    for (int i = 0, l = static_cast<int>(count); i < l; i++) {
      _vector.fromBufferAttribute(*this, i);
      _vector.applyMatrix3(m);
      setXYZ(i, _vector.x, _vector.y, _vector.z);
    }
  }
  return *this;
}
Attribute& Attribute::applyMatrix4(const Matrix4& m) {
  for (int i = 0, l = static_cast<int>(count); i < l; i++) {
    _vector.fromBufferAttribute(*this, i);
    _vector.applyMatrix4(m);
    setXYZ(i, _vector.x, _vector.y, _vector.z);
  }
  return *this;
}
Attribute& Attribute::applyNormalMatrix(const Matrix3& m) {
  for (int i = 0, l = static_cast<int>(count); i < l; i++) {
    _vector.fromBufferAttribute(*this, i);
    _vector.applyNormalMatrix(m);
    setXYZ(i, _vector.x, _vector.y, _vector.z);
  }
  return *this;
}
Attribute& Attribute::transformDirection(const Matrix4& m) {
  for (int i = 0, l = static_cast<int>(count); i < l; i++) {
    _vector.fromBufferAttribute(*this, i);
    _vector.transformDirection(m);
    setXYZ(i, _vector.x, _vector.y, _vector.z);
  }
  return *this;
}
Attribute& Attribute::set(std::span<const double> value, int offset) {
  array.set(value, offset);
  return *this;
}
double Attribute::getComponent(int index, int component) const {
  double value = array.get(index * itemSize + component);
  if (normalized) value = denormalize(value, array.kind);
  return value;
}
Attribute& Attribute::setComponent(int index, int component, double value) {
  if (normalized) value = normalize(value, array.kind);
  array.set(index * itemSize + component, value);
  return *this;
}
double Attribute::getX(int index) const { return getComponent(index, 0); }
double Attribute::getY(int index) const { return getComponent(index, 1); }
double Attribute::getZ(int index) const { return getComponent(index, 2); }
double Attribute::getW(int index) const { return getComponent(index, 3); }
Attribute& Attribute::setX(int index, double x) { return setComponent(index, 0, x); }
Attribute& Attribute::setY(int index, double y) { return setComponent(index, 1, y); }
Attribute& Attribute::setZ(int index, double z) { return setComponent(index, 2, z); }
Attribute& Attribute::setW(int index, double w) { return setComponent(index, 3, w); }
Attribute& Attribute::setXY(int index, double x, double y) {
  setComponent(index, 0, x);
  return setComponent(index, 1, y);
}
Attribute& Attribute::setXYZ(int index, double x, double y, double z) {
  setXY(index, x, y);
  return setComponent(index, 2, z);
}
Attribute& Attribute::setXYZW(int index, double x, double y, double z, double w) {
  setXYZ(index, x, y, z);
  return setComponent(index, 3, w);
}
AttributePtr Attribute::clone() const {
  auto a = std::make_shared<Attribute>(array, itemSize);
  a->copy(*this);
  return a;
}

InstanceAttribute::InstanceAttribute(TypedArray array_, int itemSize_, bool normalized_, int meshPerAttribute_) : Attribute(std::move(array_), itemSize_, normalized_), meshPerAttribute(meshPerAttribute_) {}
Attribute& InstanceAttribute::copy(const Attribute& source) {
  Attribute::copy(source);
  meshPerAttribute = dynamic_cast<const InstanceAttribute&>(source).meshPerAttribute;
  return *this;
}
AttributePtr InstanceAttribute::clone() const {
  auto a = std::make_shared<InstanceAttribute>(array, itemSize);
  a->copy(*this);
  return a;
}

}  // namespace keel::lit
