// Materials: packages/lit/src/material (r180, MIT, see packages/lit/NOTICE). The list of a class's fields is its TS constructor's.
// onCompile, customProgramCacheKey and the render hooks are functions on the JS object, not data: they stay with the renderer.
#include "keel/lit_scene.hpp"

namespace keel::lit {

void apply_values(FieldMap fields, const Values& values);

namespace {
int _materialId = 0;
}  // namespace

Material::Material() : id(_materialId++), uuid(generateUUID()) {}
void Material::alphaTest(double value) {
  if ((alphaTest_ > 0) != (value > 0)) version++;
  alphaTest_ = value;
}
void Material::setValues(const Values& values) {
  for (const auto& entry : values) {
    if (entry.first == "alphaTest") {
      alphaTest(std::get<double>(entry.second));
    } else {
      apply_values(fields(), Values{entry});
    }
  }
}
FieldMap Material::fields() {
  return {{"allowOverride", &allowOverride}, {"alphaHash", &alphaHash}, {"alphaToCoverage", &alphaToCoverage}, {"blendAlpha", &blendAlpha}, {"blendColor", &blendColor}, {"blendDst", &blendDst}, {"blendDstAlpha", &blendDstAlpha}, {"blendEquation", &blendEquation}, {"blendEquationAlpha", &blendEquationAlpha}, {"blendSrc", &blendSrc}, {"blendSrcAlpha", &blendSrcAlpha}, {"blending", &blending}, {"clipIntersection", &clipIntersection}, {"clipShadows", &clipShadows}, {"colorWrite", &colorWrite}, {"depthFunc", &depthFunc}, {"depthTest", &depthTest}, {"depthWrite", &depthWrite}, {"dithering", &dithering}, {"forceSinglePass", &forceSinglePass}, {"name", &name}, {"opacity", &opacity}, {"polygonOffset", &polygonOffset}, {"polygonOffsetFactor", &polygonOffsetFactor}, {"polygonOffsetUnits", &polygonOffsetUnits}, {"precision", &precision}, {"premultipliedAlpha", &premultipliedAlpha}, {"shadowSide", &shadowSide}, {"side", &side}, {"stencilFail", &stencilFail}, {"stencilFunc", &stencilFunc}, {"stencilFuncMask", &stencilFuncMask}, {"stencilRef", &stencilRef}, {"stencilWrite", &stencilWrite}, {"stencilWriteMask", &stencilWriteMask}, {"stencilZFail", &stencilZFail}, {"stencilZPass", &stencilZPass}, {"toneMapped", &toneMapped}, {"transparent", &transparent}, {"vertexColors", &vertexColors}, {"visible", &visible}};
}
Material& Material::copy(const Material& s) {
  name = s.name;
  blending = s.blending;
  side = s.side;
  vertexColors = s.vertexColors;
  opacity = s.opacity;
  transparent = s.transparent;
  blendSrc = s.blendSrc;
  blendDst = s.blendDst;
  blendEquation = s.blendEquation;
  blendSrcAlpha = s.blendSrcAlpha;
  blendDstAlpha = s.blendDstAlpha;
  blendEquationAlpha = s.blendEquationAlpha;
  blendAlpha = s.blendAlpha;
  depthFunc = s.depthFunc;
  depthTest = s.depthTest;
  depthWrite = s.depthWrite;
  stencilWriteMask = s.stencilWriteMask;
  stencilFunc = s.stencilFunc;
  stencilRef = s.stencilRef;
  stencilFuncMask = s.stencilFuncMask;
  stencilFail = s.stencilFail;
  stencilZFail = s.stencilZFail;
  stencilZPass = s.stencilZPass;
  stencilWrite = s.stencilWrite;
  blendColor.copy(s.blendColor);
  clippingPlanes = s.clippingPlanes;
  clipIntersection = s.clipIntersection;
  clipShadows = s.clipShadows;
  shadowSide = s.shadowSide;
  colorWrite = s.colorWrite;
  precision = s.precision;
  polygonOffset = s.polygonOffset;
  polygonOffsetFactor = s.polygonOffsetFactor;
  polygonOffsetUnits = s.polygonOffsetUnits;
  dithering = s.dithering;
  alphaTest(s.alphaTest());
  alphaHash = s.alphaHash;
  alphaToCoverage = s.alphaToCoverage;
  premultipliedAlpha = s.premultipliedAlpha;
  forceSinglePass = s.forceSinglePass;
  visible = s.visible;
  toneMapped = s.toneMapped;
  userData = s.userData;
  return *this;
}
FlatMaterial::FlatMaterial(const Values& parameters) {
  type = "FlatMaterial";
  setValues(parameters);
}
MaterialPtr FlatMaterial::clone() const {
  auto m = std::make_shared<FlatMaterial>();
  m->copy(*this);
  return m;
}
Material& FlatMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const FlatMaterial&>(source);
  color.copy(s.color);
  map = s.map;
  lightMap = s.lightMap;
  lightMapIntensity = s.lightMapIntensity;
  aoMap = s.aoMap;
  aoMapIntensity = s.aoMapIntensity;
  specularMap = s.specularMap;
  alphaMap = s.alphaMap;
  envMap = s.envMap;
  envMapRotation.copy(s.envMapRotation);
  combine = s.combine;
  reflectivity = s.reflectivity;
  refractionRatio = s.refractionRatio;
  wireframe = s.wireframe;
  wireframeLinewidth = s.wireframeLinewidth;
  wireframeLinecap = s.wireframeLinecap;
  wireframeLinejoin = s.wireframeLinejoin;
  fog = s.fog;
  return *this;
}
FieldMap FlatMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"color", &color}, {"map", &map}, {"lightMap", &lightMap}, {"lightMapIntensity", &lightMapIntensity}, {"aoMap", &aoMap}, {"aoMapIntensity", &aoMapIntensity}, {"specularMap", &specularMap}, {"alphaMap", &alphaMap}, {"envMap", &envMap}, {"envMapRotation", &envMapRotation}, {"combine", &combine}, {"reflectivity", &reflectivity}, {"refractionRatio", &refractionRatio}, {"wireframe", &wireframe}, {"wireframeLinewidth", &wireframeLinewidth}, {"wireframeLinecap", &wireframeLinecap}, {"wireframeLinejoin", &wireframeLinejoin}, {"fog", &fog}});
  return f;
}
LitMaterial::LitMaterial(const Values& parameters) {
  type = "LitMaterial";
  setValues(parameters);
}
MaterialPtr LitMaterial::clone() const {
  auto m = std::make_shared<LitMaterial>();
  m->copy(*this);
  return m;
}
Material& LitMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const LitMaterial&>(source);
  color.copy(s.color);
  roughness = s.roughness;
  metalness = s.metalness;
  map = s.map;
  lightMap = s.lightMap;
  lightMapIntensity = s.lightMapIntensity;
  aoMap = s.aoMap;
  aoMapIntensity = s.aoMapIntensity;
  emissive.copy(s.emissive);
  emissiveIntensity = s.emissiveIntensity;
  emissiveMap = s.emissiveMap;
  bumpMap = s.bumpMap;
  bumpScale = s.bumpScale;
  normalMap = s.normalMap;
  normalMapType = s.normalMapType;
  normalScale.copy(s.normalScale);
  displacementMap = s.displacementMap;
  displacementScale = s.displacementScale;
  displacementBias = s.displacementBias;
  roughnessMap = s.roughnessMap;
  metalnessMap = s.metalnessMap;
  alphaMap = s.alphaMap;
  envMap = s.envMap;
  envMapRotation.copy(s.envMapRotation);
  envMapIntensity = s.envMapIntensity;
  wireframe = s.wireframe;
  wireframeLinewidth = s.wireframeLinewidth;
  wireframeLinecap = s.wireframeLinecap;
  wireframeLinejoin = s.wireframeLinejoin;
  flatShading = s.flatShading;
  fog = s.fog;
  return *this;
}
FieldMap LitMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"color", &color}, {"roughness", &roughness}, {"metalness", &metalness}, {"map", &map}, {"lightMap", &lightMap}, {"lightMapIntensity", &lightMapIntensity}, {"aoMap", &aoMap}, {"aoMapIntensity", &aoMapIntensity}, {"emissive", &emissive}, {"emissiveIntensity", &emissiveIntensity}, {"emissiveMap", &emissiveMap}, {"bumpMap", &bumpMap}, {"bumpScale", &bumpScale}, {"normalMap", &normalMap}, {"normalMapType", &normalMapType}, {"normalScale", &normalScale}, {"displacementMap", &displacementMap}, {"displacementScale", &displacementScale}, {"displacementBias", &displacementBias}, {"roughnessMap", &roughnessMap}, {"metalnessMap", &metalnessMap}, {"alphaMap", &alphaMap}, {"envMap", &envMap}, {"envMapRotation", &envMapRotation}, {"envMapIntensity", &envMapIntensity}, {"wireframe", &wireframe}, {"wireframeLinewidth", &wireframeLinewidth}, {"wireframeLinecap", &wireframeLinecap}, {"wireframeLinejoin", &wireframeLinejoin}, {"flatShading", &flatShading}, {"fog", &fog}});
  return f;
}
ToonMaterial::ToonMaterial(const Values& parameters) {
  type = "ToonMaterial";
  setValues(parameters);
}
MaterialPtr ToonMaterial::clone() const {
  auto m = std::make_shared<ToonMaterial>();
  m->copy(*this);
  return m;
}
Material& ToonMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const ToonMaterial&>(source);
  color.copy(s.color);
  map = s.map;
  gradientMap = s.gradientMap;
  lightMap = s.lightMap;
  lightMapIntensity = s.lightMapIntensity;
  aoMap = s.aoMap;
  aoMapIntensity = s.aoMapIntensity;
  emissive.copy(s.emissive);
  emissiveIntensity = s.emissiveIntensity;
  emissiveMap = s.emissiveMap;
  bumpMap = s.bumpMap;
  bumpScale = s.bumpScale;
  normalMap = s.normalMap;
  normalMapType = s.normalMapType;
  normalScale.copy(s.normalScale);
  displacementMap = s.displacementMap;
  displacementScale = s.displacementScale;
  displacementBias = s.displacementBias;
  alphaMap = s.alphaMap;
  wireframe = s.wireframe;
  wireframeLinewidth = s.wireframeLinewidth;
  wireframeLinecap = s.wireframeLinecap;
  wireframeLinejoin = s.wireframeLinejoin;
  fog = s.fog;
  return *this;
}
FieldMap ToonMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"color", &color}, {"map", &map}, {"gradientMap", &gradientMap}, {"lightMap", &lightMap}, {"lightMapIntensity", &lightMapIntensity}, {"aoMap", &aoMap}, {"aoMapIntensity", &aoMapIntensity}, {"emissive", &emissive}, {"emissiveIntensity", &emissiveIntensity}, {"emissiveMap", &emissiveMap}, {"bumpMap", &bumpMap}, {"bumpScale", &bumpScale}, {"normalMap", &normalMap}, {"normalMapType", &normalMapType}, {"normalScale", &normalScale}, {"displacementMap", &displacementMap}, {"displacementScale", &displacementScale}, {"displacementBias", &displacementBias}, {"alphaMap", &alphaMap}, {"wireframe", &wireframe}, {"wireframeLinewidth", &wireframeLinewidth}, {"wireframeLinecap", &wireframeLinecap}, {"wireframeLinejoin", &wireframeLinejoin}, {"fog", &fog}});
  return f;
}
BillboardMaterial::BillboardMaterial(const Values& parameters) {
  type = "BillboardMaterial";
  transparent = true;
  setValues(parameters);
}
MaterialPtr BillboardMaterial::clone() const {
  auto m = std::make_shared<BillboardMaterial>();
  m->copy(*this);
  return m;
}
Material& BillboardMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const BillboardMaterial&>(source);
  color.copy(s.color);
  map = s.map;
  alphaMap = s.alphaMap;
  rotation = s.rotation;
  sizeAttenuation = s.sizeAttenuation;
  fog = s.fog;
  return *this;
}
FieldMap BillboardMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"color", &color}, {"map", &map}, {"alphaMap", &alphaMap}, {"rotation", &rotation}, {"sizeAttenuation", &sizeAttenuation}, {"fog", &fog}});
  return f;
}
DepthMaterial::DepthMaterial(const Values& parameters) {
  type = "DepthMaterial";
  setValues(parameters);
}
MaterialPtr DepthMaterial::clone() const {
  auto m = std::make_shared<DepthMaterial>();
  m->copy(*this);
  return m;
}
Material& DepthMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const DepthMaterial&>(source);
  depthPacking = s.depthPacking;
  map = s.map;
  alphaMap = s.alphaMap;
  displacementMap = s.displacementMap;
  displacementScale = s.displacementScale;
  displacementBias = s.displacementBias;
  wireframe = s.wireframe;
  wireframeLinewidth = s.wireframeLinewidth;
  return *this;
}
FieldMap DepthMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"depthPacking", &depthPacking}, {"map", &map}, {"alphaMap", &alphaMap}, {"displacementMap", &displacementMap}, {"displacementScale", &displacementScale}, {"displacementBias", &displacementBias}, {"wireframe", &wireframe}, {"wireframeLinewidth", &wireframeLinewidth}});
  return f;
}
DistanceMaterial::DistanceMaterial(const Values& parameters) {
  type = "DistanceMaterial";
  setValues(parameters);
}
MaterialPtr DistanceMaterial::clone() const {
  auto m = std::make_shared<DistanceMaterial>();
  m->copy(*this);
  return m;
}
Material& DistanceMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const DistanceMaterial&>(source);
  map = s.map;
  alphaMap = s.alphaMap;
  displacementMap = s.displacementMap;
  displacementScale = s.displacementScale;
  displacementBias = s.displacementBias;
  return *this;
}
FieldMap DistanceMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"map", &map}, {"alphaMap", &alphaMap}, {"displacementMap", &displacementMap}, {"displacementScale", &displacementScale}, {"displacementBias", &displacementBias}});
  return f;
}

const char* const CustomMaterial::kDefaultVertex = "\nvoid main() {\n\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n}\n";
const char* const CustomMaterial::kDefaultFragment = "\nvoid main() {\n\tgl_FragColor = vec4( 1.0, 0.0, 0.0, 1.0 );\n}\n";
CustomMaterial::CustomMaterial(const Values& parameters) {
  type = "CustomMaterial";
  forceSinglePass = true;
  setValues(parameters);
}
MaterialPtr CustomMaterial::clone() const {
  auto m = std::make_shared<CustomMaterial>();
  m->copy(*this);
  return m;
}
Material& CustomMaterial::copy(const Material& source) {
  Material::copy(source);
  const auto& s = dynamic_cast<const CustomMaterial&>(source);
  fragmentShader = s.fragmentShader;
  vertexShader = s.vertexShader;
  uniforms = cloneUniforms(s.uniforms);
  defines = s.defines;
  wireframe = s.wireframe;
  wireframeLinewidth = s.wireframeLinewidth;
  fog = s.fog;
  lights = s.lights;
  clipping = s.clipping;
  clipCullDistance = s.clipCullDistance;
  multiDraw = s.multiDraw;
  glslVersion = s.glslVersion;
  return *this;
}
FieldMap CustomMaterial::fields() {
  FieldMap f = Material::fields();
  f.insert({{"vertexShader", &vertexShader}, {"fragmentShader", &fragmentShader}, {"linewidth", &linewidth}, {"wireframe", &wireframe}, {"wireframeLinewidth", &wireframeLinewidth}, {"fog", &fog}, {"lights", &lights}, {"clipping", &clipping}, {"index0AttributeName", &index0AttributeName}, {"uniformsNeedUpdate", &uniformsNeedUpdate}, {"glslVersion", &glslVersion}});
  return f;
}

}  // namespace keel::lit
