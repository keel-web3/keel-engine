// keel/lit's textures, materials and scene: packages/lit/src/texture, material and scene (r180, MIT, see packages/lit/NOTICE). These
// are CPU-side records: a texture holds a size and optional raw texels, a material its settings, a node its place. Nothing here
// touches a GPU. DOM images and canvases have no place here: a texture's image is raw texels, a size, or nothing. Fields stay KEEL's
// typed strings, and r180_number gives the number behind one.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "keel/lit_core.hpp"

namespace keel::lit {

class Texture;
class DepthTexture;
class DataTexture;
class RenderTarget;
using TexturePtr = std::shared_ptr<Texture>;
using OptionalText = std::optional<std::string>;

/** What a settings field points at: setValues writes through these, and a vector reads them all back by name. */
using FieldRef = std::variant<double*, bool*, std::string*, OptionalText*, Color*, Vector2*, Euler*, Matrix3*, TexturePtr*>;
using FieldMap = std::map<std::string, FieldRef>;
using FieldValue = std::variant<double, bool, std::string, Color, Vector2, Euler, Matrix3, TexturePtr, std::nullptr_t>;
using Values = std::vector<std::pair<std::string, FieldValue>>;

/** A texture's image: a size, with raw texels if it has them (r180's DataImage and SizeImage; undefined sizes are NaN). */
struct TextureImage {
  std::optional<TypedArray> data;
  double width = 0, height = 0;
  std::optional<double> depth;
};
using ImagePtr = std::shared_ptr<TextureImage>;

/** A texture's data, shared between textures that copy each other. */
class Source {
 public:
  int id;
  std::string uuid;
  ImagePtr data;
  bool dataReady = true;
  int version = 0;
  explicit Source(ImagePtr data = nullptr);
  Vector3& getSize(Vector3& target) const;
  void needsUpdate() { version++; }
};
using SourcePtr = std::shared_ptr<Source>;

struct TextureOptions {
  std::string mapping = "uv", wrapS = "clamp", wrapT = "clamp", magFilter = "linear", minFilter = "linear-mipmap-linear", format = "rgba", type = "u8";
  double anisotropy = 1;
  ColorSpace colorSpace = ColorSpace::none;
};

class Texture : public Emitter {
 public:
  int id;
  std::string uuid, name;
  SourcePtr source;
  std::vector<ImagePtr> mipmaps;
  std::string mapping;
  double channel = 0;
  std::string wrapS, wrapT, magFilter, minFilter;
  double anisotropy;
  std::string format;
  OptionalText internalFormat;
  std::string type;
  Vector2 offset{0, 0}, repeat{1, 1}, center{0, 0};
  double rotation = 0;
  bool matrixAutoUpdate = true;
  Matrix3 matrix;
  bool generateMipmaps = true, premultiplyAlpha = false, flipY = true;
  double unpackAlignment = 4;
  ColorSpace colorSpace;
  UserData userData;
  std::vector<UpdateRange> updateRanges;
  int version = 0;
  RenderTarget* renderTarget = nullptr;
  bool isRenderTargetTexture = false, isArrayTexture;
  int pmremVersion = 0;

  explicit Texture(ImagePtr image = nullptr, const TextureOptions& options = {});
  virtual ~Texture() = default;
  double width() const;
  double height() const;
  double depth() const;
  const ImagePtr& image() const { return source->data; }
  void image(ImagePtr value) { source->data = std::move(value); }
  void updateMatrix();
  void addUpdateRange(int start, int count) { updateRanges.push_back({start, count}); }
  void clearUpdateRanges() { updateRanges.clear(); }
  virtual TexturePtr clone() const;
  virtual Texture& copy(const Texture& source);
  void setValues(const Values& values);
  void dispose() const { dispatchEvent({"dispose"}); }
  Vector2& transformUv(Vector2& uv) const;
  void needsUpdate();
  void needsPMREMUpdate() { pmremVersion++; }

  virtual FieldMap fields();
};

class DataTexture : public Texture {
 public:
  explicit DataTexture(std::optional<TypedArray> data = std::nullopt, double width = 1, double height = 1, TextureOptions options = data_options());
  static TextureOptions data_options();
  TexturePtr clone() const override;
};
class CanvasTexture : public Texture {
 public:
  explicit CanvasTexture(ImagePtr canvas = nullptr, const TextureOptions& options = {});
  TexturePtr clone() const override;
};
class DepthTexture : public Texture {
 public:
  OptionalText compareFunction;
  explicit DepthTexture(double width = kNaNSize(), double height = kNaNSize(), TextureOptions options = depth_options(), double depth = 1);
  static TextureOptions depth_options();
  static double kNaNSize();
  TexturePtr clone() const override;
  Texture& copy(const Texture& source) override;
  FieldMap fields() override;
};
using DepthTexturePtr = std::shared_ptr<DepthTexture>;

struct RenderTargetOptions {
  std::optional<bool> generateMipmaps;
  std::optional<OptionalText> internalFormat;
  std::optional<std::string> minFilter, magFilter;
  bool depthBuffer = true, stencilBuffer = false, resolveDepthBuffer = true, resolveStencilBuffer = true;
  DepthTexturePtr depthTexture;
  int samples = 0, count = 1;
  double depth = 1;
  bool multiview = false;
  std::optional<std::string> mapping, wrapS, wrapT, format, type;
  std::optional<double> anisotropy;
  std::optional<ColorSpace> colorSpace;
  std::optional<bool> flipY;
};

/** Something to draw into instead of the canvas: colour textures and a depth buffer. Held in one place: its textures point at it. */
class RenderTarget : public Emitter {
 public:
  double width, height, depth;
  Vector4 scissor;
  bool scissorTest = false;
  Vector4 viewport;
  std::vector<TexturePtr> textures;
  bool depthBuffer, stencilBuffer, resolveDepthBuffer, resolveStencilBuffer;
  int samples;
  bool multiview;

  explicit RenderTarget(double width = 1, double height = 1, const RenderTargetOptions& options = {});
  RenderTarget(const RenderTarget&) = delete;
  RenderTarget& operator=(const RenderTarget&) = delete;
  const TexturePtr& texture() const { return textures[0]; }
  void texture(TexturePtr value) { textures[0] = std::move(value); }
  const DepthTexturePtr& depthTexture() const { return depthTexture_; }
  void depthTexture(DepthTexturePtr current);
  void setTextureOptions(const RenderTargetOptions& options);
  void setSize(double width, double height, double depth = 1);
  std::shared_ptr<RenderTarget> clone() const;
  RenderTarget& copy(const RenderTarget& source);
  void dispose() const { dispatchEvent({"dispose"}); }

 private:
  DepthTexturePtr depthTexture_;
};

using UniformValue = std::variant<std::monostate, double, bool, Color, Vector2, Vector3, Vector4, Matrix3, Matrix4, Quaternion, TexturePtr, std::vector<double>>;
struct Uniform {
  UniformValue value;
  /** The shape of a light struct list, as JSON; empty on the others. */
  std::string properties;
};
using Uniforms = std::vector<std::pair<std::string, Uniform>>;
/** r180's UniformsUtils.clone: values are copied, textures cloned, a render target's texture dropped. */
Uniforms cloneUniforms(const Uniforms& src);
/** r180's UniformsUtils.merge: later groups win; a name keeps its first place, as a JS object's does. */
Uniforms mergeUniforms(const std::vector<Uniforms>& uniforms);

/** What every material shares. */
class Material : public Emitter {
 public:
  int id;
  std::string uuid, name, type = "Material";
  std::string blending = "normal", side = "front";
  bool vertexColors = false;
  double opacity = 1;
  bool transparent = false, alphaHash = false;
  std::string blendSrc = "src-alpha", blendDst = "one-minus-src-alpha", blendEquation = "add";
  OptionalText blendSrcAlpha, blendDstAlpha, blendEquationAlpha;
  Color blendColor{0, 0, 0};
  double blendAlpha = 0;
  std::string depthFunc = "less-equal";
  bool depthTest = true, depthWrite = true;
  double stencilWriteMask = 0xff;
  std::string stencilFunc = "always";
  double stencilRef = 0, stencilFuncMask = 0xff;
  std::string stencilFail = "keep", stencilZFail = "keep", stencilZPass = "keep";
  bool stencilWrite = false;
  std::optional<std::vector<Plane>> clippingPlanes;
  bool clipIntersection = false, clipShadows = false;
  OptionalText shadowSide;
  bool colorWrite = true;
  OptionalText precision;
  bool polygonOffset = false;
  double polygonOffsetFactor = 0, polygonOffsetUnits = 0;
  bool dithering = false, alphaToCoverage = false, premultipliedAlpha = false, forceSinglePass = false, allowOverride = true, visible = true, toneMapped = true;
  UserData userData;
  int version = 0;

  Material();
  virtual ~Material() = default;
  double alphaTest() const { return alphaTest_; }
  /** Crossing zero either way changes the program, so version moves. */
  void alphaTest(double value);
  void setValues(const Values& values);
  virtual MaterialPtr clone() const = 0;
  virtual Material& copy(const Material& source);
  void dispose() const { dispatchEvent({"dispose"}); }
  void needsUpdate() { version++; }
  /** Every settable field by its TS name. */
  virtual FieldMap fields();

 private:
  double alphaTest_ = 0;
};

class FlatMaterial : public Material {
 public:
  Color color{0xffffff};
  TexturePtr map, lightMap;
  double lightMapIntensity = 1.0;
  TexturePtr aoMap;
  double aoMapIntensity = 1.0;
  TexturePtr specularMap, alphaMap, envMap;
  Euler envMapRotation;
  std::string combine = "multiply";
  double reflectivity = 1, refractionRatio = 0.98;
  bool wireframe = false;
  double wireframeLinewidth = 1;
  std::string wireframeLinecap = "round", wireframeLinejoin = "round";
  bool fog = true;
  explicit FlatMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class LitMaterial : public Material {
 public:
  std::vector<std::pair<std::string, std::string>> defines{{"STANDARD", ""}};
  Color color{0xffffff};
  double roughness = 1.0, metalness = 0.0;
  TexturePtr map, lightMap;
  double lightMapIntensity = 1.0;
  TexturePtr aoMap;
  double aoMapIntensity = 1.0;
  Color emissive{0x000000};
  double emissiveIntensity = 1.0;
  TexturePtr emissiveMap, bumpMap;
  double bumpScale = 1;
  TexturePtr normalMap;
  std::string normalMapType = "tangent";
  Vector2 normalScale{1, 1};
  TexturePtr displacementMap;
  double displacementScale = 1, displacementBias = 0;
  TexturePtr roughnessMap, metalnessMap, alphaMap, envMap;
  Euler envMapRotation;
  double envMapIntensity = 1.0;
  bool wireframe = false;
  double wireframeLinewidth = 1;
  std::string wireframeLinecap = "round", wireframeLinejoin = "round";
  bool flatShading = false, fog = true;
  explicit LitMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class ToonMaterial : public Material {
 public:
  std::vector<std::pair<std::string, std::string>> defines{{"TOON", ""}};
  Color color{0xffffff};
  TexturePtr map, gradientMap, lightMap;
  double lightMapIntensity = 1.0;
  TexturePtr aoMap;
  double aoMapIntensity = 1.0;
  Color emissive{0x000000};
  double emissiveIntensity = 1.0;
  TexturePtr emissiveMap, bumpMap;
  double bumpScale = 1;
  TexturePtr normalMap;
  std::string normalMapType = "tangent";
  Vector2 normalScale{1, 1};
  TexturePtr displacementMap;
  double displacementScale = 1, displacementBias = 0;
  TexturePtr alphaMap;
  bool wireframe = false;
  double wireframeLinewidth = 1;
  std::string wireframeLinecap = "round", wireframeLinejoin = "round";
  bool fog = true;
  explicit ToonMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class BillboardMaterial : public Material {
 public:
  Color color{0xffffff};
  TexturePtr map, alphaMap;
  double rotation = 0;
  bool sizeAttenuation = true, fog = true;
  explicit BillboardMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class DepthMaterial : public Material {
 public:
  std::string depthPacking = "basic";
  TexturePtr map, alphaMap, displacementMap;
  double displacementScale = 1, displacementBias = 0;
  bool wireframe = false;
  double wireframeLinewidth = 1;
  explicit DepthMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class DistanceMaterial : public Material {
 public:
  TexturePtr map, alphaMap, displacementMap;
  double displacementScale = 1, displacementBias = 0;
  explicit DistanceMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};
class CustomMaterial : public Material {
 public:
  static const char* const kDefaultVertex;
  static const char* const kDefaultFragment;
  std::vector<std::pair<std::string, std::string>> defines;
  Uniforms uniforms;
  std::string vertexShader = kDefaultVertex, fragmentShader = kDefaultFragment;
  double linewidth = 1;
  bool wireframe = false;
  double wireframeLinewidth = 1;
  bool fog = false, lights = false, clipping = false;
  bool clipCullDistance = false, multiDraw = false;
  OptionalText index0AttributeName;
  bool uniformsNeedUpdate = false;
  OptionalText glslVersion;
  explicit CustomMaterial(const Values& parameters = {});
  MaterialPtr clone() const override;
  Material& copy(const Material& source) override;
  FieldMap fields() override;
};

/** A camera's view offset: a window into a larger frame. */
struct CameraView {
  bool enabled = true;
  double fullWidth = 1, fullHeight = 1, offsetX = 0, offsetY = 0, width = 1, height = 1;
};

/** What every camera shares: the view and projection matrices. A camera looks down its -z. */
class Camera : public Node {
 public:
  Matrix4 matrixWorldInverse, projectionMatrix, projectionMatrixInverse;
  CoordinateSystem coordinateSystem = CoordinateSystem::webgl;
  bool _reversedDepth = false;
  Camera();
  bool reversedDepth() const { return _reversedDepth; }
  bool isCamera() const override { return true; }
  Vector3& getWorldDirection(Vector3& target) override;
  void updateMatrixWorld(bool force = false) override;
  void updateWorldMatrix(bool updateParents, bool updateChildren) override;
  /** A camera's clone takes no `recursive`: children always come along. */
  NodePtr clone(bool recursive = true) const override;
  Node& copy(const Node& source, bool recursive = true) override;
  virtual void updateProjectionMatrix() {}

 protected:
  NodePtr fresh() const override;
};
using CameraPtr = std::shared_ptr<Camera>;

class PerspectiveCamera : public Camera {
 public:
  double fov, zoom = 1, near_, far_, focus = 10, aspect;
  std::optional<CameraView> view;
  double filmGauge = 35, filmOffset = 0;
  explicit PerspectiveCamera(double fov = 50, double aspect = 1, double near = 0.1, double far = 2000);
  Node& copy(const Node& source, bool recursive = true) override;
  void setFocalLength(double focalLength);
  double getFocalLength() const;
  double getEffectiveFOV() const;
  double getFilmWidth() const;
  double getFilmHeight() const;
  void getViewBounds(double distance, Vector2& minTarget, Vector2& maxTarget) const;
  Vector2& getViewSize(double distance, Vector2& target) const;
  void setViewOffset(double fullWidth, double fullHeight, double x, double y, double width, double height);
  void clearViewOffset();
  void updateProjectionMatrix() override;

 protected:
  NodePtr fresh() const override;
};

class OrthoCamera : public Camera {
 public:
  double zoom = 1;
  std::optional<CameraView> view;
  double left, right, top, bottom, near_, far_;
  explicit OrthoCamera(double left = -1, double right = 1, double top = 1, double bottom = -1, double near = 0.1, double far = 2000);
  Node& copy(const Node& source, bool recursive = true) override;
  void setViewOffset(double fullWidth, double fullHeight, double x, double y, double width, double height);
  void clearViewOffset();
  void updateProjectionMatrix() override;

 protected:
  NodePtr fresh() const override;
};

class Group : public Node {
 public:
  Group() { type = "Group"; }

 protected:
  NodePtr fresh() const override { return std::make_shared<Group>(); }
};

struct Fog {
  std::string name;
  Color color;
  double near_ = 1, far_ = 1000;
};
struct FogExp2 {
  std::string name;
  Color color;
  double density = 0.00025;
};

/** The root of what gets drawn: background, fog, an override material. */
class Stage : public Node {
 public:
  std::optional<Color> background;
  TexturePtr backgroundTexture, environment;
  std::optional<std::variant<Fog, FogExp2>> fog;
  double backgroundBlurriness = 0, backgroundIntensity = 1;
  Euler backgroundRotation;
  double environmentIntensity = 1;
  Euler environmentRotation;
  MaterialPtr overrideMaterial;
  Stage();
  Node& copy(const Node& source, bool recursive = true) override;

 protected:
  NodePtr fresh() const override { return std::make_shared<Stage>(); }
};

/** What every light shares: a colour and an intensity. A light points its -z, as a camera does. */
class Light : public Node {
 public:
  Color color;
  double intensity;
  explicit Light(Color color = Color(), double intensity = 1);
  bool isLight() const override { return true; }
  Node& copy(const Node& source, bool recursive = true) override;

 protected:
  NodePtr fresh() const override { return std::make_shared<Light>(); }
};
class AmbientLight : public Light {
 public:
  explicit AmbientLight(Color color = Color(), double intensity = 1);

 protected:
  NodePtr fresh() const override { return std::make_shared<AmbientLight>(); }
};
class SkyLight : public Light {
 public:
  Color groundColor;
  explicit SkyLight(Color skyColor = Color(), Color groundColor = Color(), double intensity = 1);
  Node& copy(const Node& source, bool recursive = true) override;

 protected:
  NodePtr fresh() const override { return std::make_shared<SkyLight>(); }
};

/** A light's shadow: the camera it renders depth from, the map, and the matrix that reads it back. */
class LightShadow {
 public:
  CameraPtr camera;
  double intensity = 1, bias = 0, normalBias = 0, radius = 1, blurSamples = 8;
  Vector2 mapSize{512, 512};
  std::string mapType = "u8";
  std::shared_ptr<RenderTarget> map, mapPass;
  Matrix4 matrix;
  bool autoUpdate = true, needsUpdate = false;
  Frustum _frustum;
  Vector2 _frameExtents{1, 1};
  int _viewportCount = 1;
  std::vector<Vector4> _viewports{Vector4(0, 0, 1, 1)};
  explicit LightShadow(CameraPtr camera);
  virtual ~LightShadow() = default;
  int getViewportCount() const { return _viewportCount; }
  Frustum& getFrustum() { return _frustum; }
  void updateMatrices(const Node& light, const Node& target);
  const Vector2& getFrameExtents() const { return _frameExtents; }
  void dispose();
  LightShadow& copy(const LightShadow& source);
  virtual std::shared_ptr<LightShadow> clone() const;
};
class SunShadow : public LightShadow {
 public:
  SunShadow();
  std::shared_ptr<LightShadow> clone() const override;
};

/** Parallel light, shining from its position toward its target's. The target is not in the graph unless you add it. */
class SunLight : public Light {
 public:
  NodePtr target;
  std::shared_ptr<LightShadow> shadow;
  explicit SunLight(Color color = Color(), double intensity = 1);
  void updateShadow() { shadow->updateMatrices(*this, *target); }
  Node& copy(const Node& source, bool recursive = true) override;

 protected:
  NodePtr fresh() const override { return std::make_shared<SunLight>(); }
};

using MaterialSlot = std::variant<MaterialPtr, std::vector<MaterialPtr>>;

/** Triangles: a geometry drawn with a material (or one per geometry group). */
class Mesh : public Node {
 public:
  GeometryPtr geometry;
  MaterialSlot material;
  std::optional<std::map<std::string, int>> morphTargetDictionary;
  std::optional<std::vector<double>> morphTargetInfluences;
  double count = 1;
  Mesh();
  Mesh(GeometryPtr geometry, MaterialSlot material);
  /** The default geometry and material, made in that order: their ids count. */
  using Defaults = std::pair<GeometryPtr, MaterialSlot>;
  explicit Mesh(Defaults made);
  bool isMesh() const override { return true; }
  GeometryPtr nodeGeometry() const override { return geometry; }
  Node& copy(const Node& source, bool recursive = true) override;
  virtual void updateMorphTargets();
  Vector3& getVertexPosition(int index, Vector3& target) const override;

 protected:
  NodePtr fresh() const override { return std::make_shared<Mesh>(); }
};
using MeshPtr = std::shared_ptr<Mesh>;

/** A quad that always faces the camera. All billboards share one geometry. */
class Billboard : public Node {
 public:
  GeometryPtr geometry;
  std::shared_ptr<BillboardMaterial> material;
  Vector2 center{0.5, 0.5};
  double count = 1;
  Billboard();
  explicit Billboard(std::shared_ptr<BillboardMaterial> material);
  GeometryPtr nodeGeometry() const override { return geometry; }
  Node& copy(const Node& source, bool recursive = true) override;

 protected:
  NodePtr fresh() const override { return std::make_shared<Billboard>(); }
};

/** One geometry drawn `count` times, each with its own matrix and, once setColorAt is called, its own colour. */
class Instances : public Mesh {
 public:
  std::shared_ptr<InstanceAttribute> instanceMatrix, instanceColor;
  std::shared_ptr<DataTexture> morphTexture;
  std::optional<Box3> boundingBox;
  std::optional<Sphere> boundingSphere;
  Instances(GeometryPtr geometry, MaterialSlot material, double count);
  explicit Instances(double count = 0);
  Instances(Defaults made, double count);
  bool isInstancedMesh() const override { return true; }
  std::optional<Box3>* ownBoundingBox() override { return &boundingBox; }
  std::optional<Sphere>* ownBoundingSphere() override { return &boundingSphere; }
  void computeOwnBoundingBox() override { computeBoundingBox(); }
  void computeOwnBoundingSphere() override { computeBoundingSphere(); }
  void computeBoundingBox();
  void computeBoundingSphere();
  Node& copy(const Node& source, bool recursive = true) override;
  void getColorAt(int index, Color& color) const;
  void getMatrixAt(int index, Matrix4& matrix) const;
  void getMorphAt(int index, Mesh& object) const;
  void setColorAt(int index, const Color& color);
  void setMatrixAt(int index, const Matrix4& matrix);
  void setMorphAt(int index, const Mesh& object);
  void updateMorphTargets() override {}
  void dispose();

 protected:
  NodePtr fresh() const override { return std::make_shared<Instances>(); }
};

}  // namespace keel::lit
