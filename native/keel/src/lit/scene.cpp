// The scene's records: packages/lit/src/scene (r180, MIT, see packages/lit/NOTICE). raycast and toJSON are not ported, as there.
#include <cmath>
#include <span>

#include "keel/lit_scene.hpp"

namespace keel::lit {
namespace {

thread_local Vector3 _v3;
thread_local Vector2 _minTarget, _maxTarget;
thread_local Matrix4 _projScreenMatrix;
thread_local Vector3 _lightPositionWorld, _lookTarget;
thread_local Vector3 _tempA, _morphA;
thread_local Matrix4 _instanceLocalMatrix;
thread_local Box3 _box3;
const Matrix4 _identity;
thread_local Sphere _sphere;
const Vector2 _defaultSpriteCenter(0.5, 0.5);

}  // namespace

bool Frustum::intersectsSprite(const Billboard& sprite) const {
  _sphere.center.set(0, 0, 0);
  const double offset = _defaultSpriteCenter.distanceTo(sprite.center);
  _sphere.radius = 0.7071067811865476 + offset;
  _sphere.applyMatrix4(sprite.matrixWorld);
  return intersectsSphere(_sphere);
}

Camera::Camera() { type = "Camera"; }
NodePtr Camera::fresh() const { return std::make_shared<Camera>(); }
NodePtr Camera::clone(bool) const {
  NodePtr n = fresh();
  n->copy(*this);
  return n;
}
Node& Camera::copy(const Node& source, bool recursive) {
  Node::copy(source, recursive);
  const auto& s = dynamic_cast<const Camera&>(source);
  matrixWorldInverse.copy(s.matrixWorldInverse);
  projectionMatrix.copy(s.projectionMatrix);
  projectionMatrixInverse.copy(s.projectionMatrixInverse);
  coordinateSystem = s.coordinateSystem;
  return *this;
}
Vector3& Camera::getWorldDirection(Vector3& target) { return Node::getWorldDirection(target).negate(); }
void Camera::updateMatrixWorld(bool force) {
  Node::updateMatrixWorld(force);
  matrixWorldInverse.copy(matrixWorld).invert();
}
void Camera::updateWorldMatrix(bool updateParents, bool updateChildren) {
  Node::updateWorldMatrix(updateParents, updateChildren);
  matrixWorldInverse.copy(matrixWorld).invert();
}

PerspectiveCamera::PerspectiveCamera(double fov_, double aspect_, double near, double far) : fov(fov_), near_(near), far_(far), aspect(aspect_) {
  type = "PerspectiveCamera";
  updateProjectionMatrix();
}
NodePtr PerspectiveCamera::fresh() const { return std::make_shared<PerspectiveCamera>(); }
Node& PerspectiveCamera::copy(const Node& source, bool recursive) {
  Camera::copy(source, recursive);
  const auto& s = dynamic_cast<const PerspectiveCamera&>(source);
  fov = s.fov;
  zoom = s.zoom;
  near_ = s.near_;
  far_ = s.far_;
  focus = s.focus;
  aspect = s.aspect;
  view = s.view;
  filmGauge = s.filmGauge;
  filmOffset = s.filmOffset;
  return *this;
}
void PerspectiveCamera::setFocalLength(double focalLength) {
  const double vExtentSlope = (0.5 * getFilmHeight()) / focalLength;
  fov = RAD2DEG * 2 * jsmath::atan(vExtentSlope);
  updateProjectionMatrix();
}
double PerspectiveCamera::getFocalLength() const {
  const double vExtentSlope = jsmath::tan(DEG2RAD * 0.5 * fov);
  return (0.5 * getFilmHeight()) / vExtentSlope;
}
double PerspectiveCamera::getEffectiveFOV() const { return RAD2DEG * 2 * jsmath::atan(jsmath::tan(DEG2RAD * 0.5 * fov) / zoom); }
double PerspectiveCamera::getFilmWidth() const { return filmGauge * js::min(aspect, 1); }
double PerspectiveCamera::getFilmHeight() const { return filmGauge / js::max(aspect, 1); }
void PerspectiveCamera::getViewBounds(double distance, Vector2& minTarget, Vector2& maxTarget) const {
  _v3.set(-1, -1, 0.5).applyMatrix4(projectionMatrixInverse);
  minTarget.set(_v3.x, _v3.y).multiplyScalar(-distance / _v3.z);
  _v3.set(1, 1, 0.5).applyMatrix4(projectionMatrixInverse);
  maxTarget.set(_v3.x, _v3.y).multiplyScalar(-distance / _v3.z);
}
Vector2& PerspectiveCamera::getViewSize(double distance, Vector2& target) const {
  getViewBounds(distance, _minTarget, _maxTarget);
  return target.subVectors(_maxTarget, _minTarget);
}
void PerspectiveCamera::setViewOffset(double fullWidth, double fullHeight, double x, double y, double width, double height) {
  aspect = fullWidth / fullHeight;
  if (!view) view = CameraView();
  view->enabled = true;
  view->fullWidth = fullWidth;
  view->fullHeight = fullHeight;
  view->offsetX = x;
  view->offsetY = y;
  view->width = width;
  view->height = height;
  updateProjectionMatrix();
}
void PerspectiveCamera::clearViewOffset() {
  if (view) view->enabled = false;
  updateProjectionMatrix();
}
void PerspectiveCamera::updateProjectionMatrix() {
  const double near = near_;
  double top = (near * jsmath::tan(DEG2RAD * 0.5 * fov)) / zoom;
  double height = 2 * top;
  double width = aspect * height;
  double left = -0.5 * width;
  if (view && view->enabled) {
    const double fullWidth = view->fullWidth, fullHeight = view->fullHeight;
    left += (view->offsetX * width) / fullWidth;
    top -= (view->offsetY * height) / fullHeight;
    width *= view->width / fullWidth;
    height *= view->height / fullHeight;
  }
  const double skew = filmOffset;
  if (skew != 0) left += (near * skew) / getFilmWidth();
  projectionMatrix.makePerspective(left, left + width, top, top - height, near, far_, coordinateSystem, reversedDepth());
  projectionMatrixInverse.copy(projectionMatrix).invert();
}

OrthoCamera::OrthoCamera(double left_, double right_, double top_, double bottom_, double near, double far) : left(left_), right(right_), top(top_), bottom(bottom_), near_(near), far_(far) {
  type = "OrthoCamera";
  updateProjectionMatrix();
}
NodePtr OrthoCamera::fresh() const { return std::make_shared<OrthoCamera>(); }
Node& OrthoCamera::copy(const Node& source, bool recursive) {
  Camera::copy(source, recursive);
  const auto& s = dynamic_cast<const OrthoCamera&>(source);
  left = s.left;
  right = s.right;
  top = s.top;
  bottom = s.bottom;
  near_ = s.near_;
  far_ = s.far_;
  zoom = s.zoom;
  view = s.view;
  return *this;
}
void OrthoCamera::setViewOffset(double fullWidth, double fullHeight, double x, double y, double width, double height) {
  if (!view) view = CameraView();
  view->enabled = true;
  view->fullWidth = fullWidth;
  view->fullHeight = fullHeight;
  view->offsetX = x;
  view->offsetY = y;
  view->width = width;
  view->height = height;
  updateProjectionMatrix();
}
void OrthoCamera::clearViewOffset() {
  if (view) view->enabled = false;
  updateProjectionMatrix();
}
void OrthoCamera::updateProjectionMatrix() {
  const double dx = (right - left) / (2 * zoom);
  const double dy = (top - bottom) / (2 * zoom);
  const double cx = (right + left) / 2;
  const double cy = (top + bottom) / 2;
  double l = cx - dx;
  double r = cx + dx;
  double t = cy + dy;
  double b = cy - dy;
  if (view && view->enabled) {
    const double scaleW = (right - left) / view->fullWidth / zoom;
    const double scaleH = (top - bottom) / view->fullHeight / zoom;
    l += scaleW * view->offsetX;
    r = l + scaleW * view->width;
    t -= scaleH * view->offsetY;
    b = t - scaleH * view->height;
  }
  projectionMatrix.makeOrthographic(l, r, t, b, near_, far_, coordinateSystem, reversedDepth());
  projectionMatrixInverse.copy(projectionMatrix).invert();
}

Stage::Stage() { type = "Stage"; }
Node& Stage::copy(const Node& source, bool recursive) {
  Node::copy(source, recursive);
  const auto& s = dynamic_cast<const Stage&>(source);
  if (s.background) background = s.background;
  if (s.backgroundTexture) backgroundTexture = s.backgroundTexture->clone();
  if (s.environment) environment = s.environment->clone();
  if (s.fog) {
    // (a fog's clone keeps its colour and range, not its name)
    fog = s.fog;
    std::visit([](auto& f) { f.name.clear(); }, *fog);
  }
  backgroundBlurriness = s.backgroundBlurriness;
  backgroundIntensity = s.backgroundIntensity;
  backgroundRotation.copy(s.backgroundRotation);
  environmentIntensity = s.environmentIntensity;
  environmentRotation.copy(s.environmentRotation);
  if (s.overrideMaterial) overrideMaterial = s.overrideMaterial->clone();
  matrixAutoUpdate = s.matrixAutoUpdate;
  return *this;
}

Light::Light(Color color_, double intensity_) : color(color_), intensity(intensity_) { type = "Light"; }
Node& Light::copy(const Node& source, bool recursive) {
  Node::copy(source, recursive);
  const auto& s = dynamic_cast<const Light&>(source);
  color.copy(s.color);
  intensity = s.intensity;
  return *this;
}
AmbientLight::AmbientLight(Color color_, double intensity_) : Light(color_, intensity_) { type = "AmbientLight"; }
SkyLight::SkyLight(Color skyColor, Color groundColor_, double intensity_) : Light(skyColor, intensity_), groundColor(groundColor_) {
  type = "SkyLight";
  position.copy(Node::DEFAULT_UP);
  updateMatrix();
}
Node& SkyLight::copy(const Node& source, bool recursive) {
  Light::copy(source, recursive);
  groundColor.copy(dynamic_cast<const SkyLight&>(source).groundColor);
  return *this;
}

LightShadow::LightShadow(CameraPtr camera_) : camera(std::move(camera_)) {}
void LightShadow::updateMatrices(const Node& light, const Node& target) {
  Camera& shadowCamera = *camera;
  Matrix4& shadowMatrix = matrix;
  _lightPositionWorld.setFromMatrixPosition(light.matrixWorld);
  shadowCamera.position.copy(_lightPositionWorld);
  _lookTarget.setFromMatrixPosition(target.matrixWorld);
  shadowCamera.lookAt(_lookTarget);
  shadowCamera.updateMatrixWorld();
  _projScreenMatrix.multiplyMatrices(shadowCamera.projectionMatrix, shadowCamera.matrixWorldInverse);
  _frustum.setFromProjectionMatrix(_projScreenMatrix, shadowCamera.coordinateSystem, shadowCamera.reversedDepth());
  if (shadowCamera.reversedDepth()) {
    shadowMatrix.set(0.5, 0.0, 0.0, 0.5, 0.0, 0.5, 0.0, 0.5, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0);
  } else {
    shadowMatrix.set(0.5, 0.0, 0.0, 0.5, 0.0, 0.5, 0.0, 0.5, 0.0, 0.0, 0.5, 0.5, 0.0, 0.0, 0.0, 1.0);
  }
  shadowMatrix.multiply(_projScreenMatrix);
}
void LightShadow::dispose() {
  if (map) map->dispose();
  if (mapPass) mapPass->dispose();
}
LightShadow& LightShadow::copy(const LightShadow& s) {
  camera = std::dynamic_pointer_cast<Camera>(s.camera->clone());
  intensity = s.intensity;
  bias = s.bias;
  radius = s.radius;
  autoUpdate = s.autoUpdate;
  needsUpdate = s.needsUpdate;
  normalBias = s.normalBias;
  blurSamples = s.blurSamples;
  mapSize.copy(s.mapSize);
  return *this;
}
std::shared_ptr<LightShadow> LightShadow::clone() const {
  auto l = std::make_shared<LightShadow>(camera);
  l->copy(*this);
  return l;
}
SunShadow::SunShadow() : LightShadow(std::make_shared<OrthoCamera>(-5, 5, 5, -5, 0.5, 500)) {}
std::shared_ptr<LightShadow> SunShadow::clone() const {
  auto l = std::make_shared<SunShadow>();
  l->copy(*this);
  return l;
}

SunLight::SunLight(Color color_, double intensity_) : Light(color_, intensity_) {
  type = "SunLight";
  position.copy(Node::DEFAULT_UP);
  updateMatrix();
  target = std::make_shared<Node>();
  shadow = std::make_shared<SunShadow>();
}
// (the TS's copy takes one argument, so a clone's `recursive` never reaches it)
Node& SunLight::copy(const Node& source, bool) {
  Light::copy(source, true);
  const auto& s = dynamic_cast<const SunLight&>(source);
  target = s.target->clone();
  shadow = s.shadow->clone();
  return *this;
}

namespace {
// Each on its own line: argument order is the compiler's, and MSVC goes right to left.
Mesh::Defaults mesh_defaults() {
  GeometryPtr geometry = std::make_shared<Geometry>();
  MaterialSlot material = MaterialPtr(std::make_shared<FlatMaterial>());
  return {std::move(geometry), std::move(material)};
}
}  // namespace
Mesh::Mesh() : Mesh(mesh_defaults()) {}
Mesh::Mesh(Defaults made) : Mesh(std::move(made.first), std::move(made.second)) {}
Mesh::Mesh(GeometryPtr geometry_, MaterialSlot material_) : geometry(std::move(geometry_)), material(std::move(material_)) {
  type = "Mesh";
  Mesh::updateMorphTargets();
}
Node& Mesh::copy(const Node& source, bool recursive) {
  Node::copy(source, recursive);
  const auto& s = dynamic_cast<const Mesh&>(source);
  if (s.morphTargetInfluences) morphTargetInfluences = s.morphTargetInfluences;
  if (s.morphTargetDictionary) morphTargetDictionary = s.morphTargetDictionary;
  material = s.material;
  geometry = s.geometry;
  return *this;
}
void Mesh::updateMorphTargets() {
  if (geometry->morphOrder.empty()) return;
  const std::vector<AttributePtr>& morphAttribute = geometry->morphAttributes.at(geometry->morphOrder[0]);
  morphTargetInfluences.emplace();
  morphTargetDictionary.emplace();
  for (std::size_t m = 0, ml = morphAttribute.size(); m < ml; m++) {
    const std::string name_ = morphAttribute[m]->name.empty() ? std::to_string(m) : morphAttribute[m]->name;
    morphTargetInfluences->push_back(0);
    (*morphTargetDictionary)[name_] = static_cast<int>(m);
  }
}
Vector3& Mesh::getVertexPosition(int index, Vector3& target) const {
  const AttributePtr position_ = geometry->getAttribute("position");
  const auto morph = geometry->morphAttributes.find("position");
  const bool morphTargetsRelative = geometry->morphTargetsRelative;
  target.fromBufferAttribute(*position_, index);
  if (morph != geometry->morphAttributes.end() && morphTargetInfluences) {
    const std::vector<AttributePtr>& morphPosition = morph->second;
    _morphA.set(0, 0, 0);
    for (std::size_t i = 0, il = morphPosition.size(); i < il; i++) {
      const double influence = (*morphTargetInfluences)[i];
      if (influence == 0) continue;
      _tempA.fromBufferAttribute(*morphPosition[i], index);
      if (morphTargetsRelative) {
        _morphA.addScaledVector(_tempA, influence);
      } else {
        _morphA.addScaledVector(_tempA.sub(target), influence);
      }
    }
    target.add(_morphA);
  }
  return target;
}

Billboard::Billboard() : Billboard(std::make_shared<BillboardMaterial>()) {}
Billboard::Billboard(std::shared_ptr<BillboardMaterial> material_) : material(std::move(material_)) {
  type = "Billboard";
  static const GeometryPtr shared = [] {
    auto g = std::make_shared<Geometry>();
    const double position[] = {-0.5, -0.5, 0, 0.5, -0.5, 0, 0.5, 0.5, 0, -0.5, 0.5, 0};
    const double uv[] = {0, 0, 1, 0, 1, 1, 0, 1};
    const double index[] = {0, 1, 2, 0, 2, 3};
    g->setIndex(std::span<const double>(index));
    g->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, position), 3, false));
    g->setAttribute("uv", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, uv), 2, false));
    return g;
  }();
  geometry = shared;
}
Node& Billboard::copy(const Node& source, bool recursive) {
  Node::copy(source, recursive);
  const auto& s = dynamic_cast<const Billboard&>(source);
  center.copy(s.center);
  material = s.material;
  return *this;
}

Instances::Instances(GeometryPtr geometry_, MaterialSlot material_, double count_)
    : Mesh(std::move(geometry_), std::move(material_)), instanceMatrix(std::make_shared<InstanceAttribute>(TypedArray(ArrayKind::f32, static_cast<int>(count_ * 16)), 16)) {
  // (in the TS the constructor's call lands on this class's empty updateMorphTargets)
  morphTargetInfluences.reset();
  morphTargetDictionary.reset();
  type = "Instances";
  count = count_;
  for (int i = 0; i < count_; i++) setMatrixAt(i, _identity);
}
Instances::Instances(double count_) : Instances(mesh_defaults(), count_) {}
Instances::Instances(Defaults made, double count_) : Instances(std::move(made.first), std::move(made.second), count_) {}
void Instances::computeBoundingBox() {
  if (!boundingBox) boundingBox = Box3();
  if (!geometry->boundingBox) geometry->computeBoundingBox();
  boundingBox->makeEmpty();
  for (int i = 0; i < count; i++) {
    getMatrixAt(i, _instanceLocalMatrix);
    _box3.copy(*geometry->boundingBox).applyMatrix4(_instanceLocalMatrix);
    boundingBox->union_(_box3);
  }
}
void Instances::computeBoundingSphere() {
  if (!boundingSphere) boundingSphere = Sphere();
  if (!geometry->boundingSphere) geometry->computeBoundingSphere();
  boundingSphere->makeEmpty();
  for (int i = 0; i < count; i++) {
    getMatrixAt(i, _instanceLocalMatrix);
    _sphere.copy(*geometry->boundingSphere).applyMatrix4(_instanceLocalMatrix);
    boundingSphere->union_(_sphere);
  }
}
Node& Instances::copy(const Node& source, bool recursive) {
  Mesh::copy(source, recursive);
  const auto& s = dynamic_cast<const Instances&>(source);
  instanceMatrix->copy(*s.instanceMatrix);
  if (s.morphTexture) morphTexture = std::dynamic_pointer_cast<DataTexture>(s.morphTexture->clone());
  if (s.instanceColor) instanceColor = std::dynamic_pointer_cast<InstanceAttribute>(s.instanceColor->clone());
  count = s.count;
  if (s.boundingBox) boundingBox = s.boundingBox;
  if (s.boundingSphere) boundingSphere = s.boundingSphere;
  return *this;
}
void Instances::getColorAt(int index, Color& color) const {
  for (const auto [i, c] : {std::pair(0, &color.r), std::pair(1, &color.g), std::pair(2, &color.b)}) *c = instanceColor->array.get(index * 3 + i);
}
void Instances::getMatrixAt(int index, Matrix4& matrix) const {
  for (int i = 0; i < 16; i++) matrix.elements[i] = instanceMatrix->array.get(index * 16 + i);
}
void Instances::getMorphAt(int index, Mesh& object) const {
  std::vector<double>& objectInfluences = *object.morphTargetInfluences;
  const TypedArray& data = *morphTexture->source->data->data;
  // (all influences, plus the base influence sum first)
  const int len = static_cast<int>(objectInfluences.size()) + 1;
  const int dataIndex = index * len + 1;
  for (std::size_t i = 0; i < objectInfluences.size(); i++) objectInfluences[i] = data.get(dataIndex + static_cast<int>(i));
}
void Instances::setColorAt(int index, const Color& color) {
  if (instanceColor == nullptr) {
    TypedArray white(ArrayKind::f32, static_cast<int>(instanceMatrix->count * 3));
    for (int i = 0; i < white.length(); i++) white.set(i, 1);
    instanceColor = std::make_shared<InstanceAttribute>(std::move(white), 3);
  }
  instanceColor->array.set(index * 3 + 0, color.r);
  instanceColor->array.set(index * 3 + 1, color.g);
  instanceColor->array.set(index * 3 + 2, color.b);
}
void Instances::setMatrixAt(int index, const Matrix4& matrix) {
  for (int i = 0; i < 16; i++) instanceMatrix->array.set(index * 16 + i, matrix.elements[i]);
}
void Instances::setMorphAt(int index, const Mesh& object) {
  const std::vector<double>& objectInfluences = *object.morphTargetInfluences;
  // (the base influence, then every influence)
  const int len = static_cast<int>(objectInfluences.size()) + 1;
  if (morphTexture == nullptr) {
    TextureOptions o = DataTexture::data_options();
    o.format = "red";
    o.type = "float";
    morphTexture = std::make_shared<DataTexture>(TypedArray(ArrayKind::f32, static_cast<int>(len * count)), len, count, o);
  }
  TypedArray& array = *morphTexture->source->data->data;
  double morphInfluencesSum = 0;
  for (const double x : objectInfluences) morphInfluencesSum += x;
  const double morphBaseInfluence = geometry->morphTargetsRelative ? 1 : 1 - morphInfluencesSum;
  const int dataIndex = len * index;
  array.set(dataIndex, morphBaseInfluence);
  array.set(std::span<const double>(objectInfluences), dataIndex + 1);
}
void Instances::dispose() {
  dispatchEvent({"dispose"});
  if (morphTexture != nullptr) {
    morphTexture->dispose();
    morphTexture = nullptr;
  }
}

}  // namespace keel::lit
