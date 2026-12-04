// keel/lit's shaders as data: the chunks and programs of packages/lit/src/shader (r180, MIT, see packages/lit/NOTICE), and the pure logic
// of packages/lit/src/gl that decides what a material's program says: its parameters, cache key and GLSL, the order things draw in, the
// light uniforms' layout and key, and the tree a program's uniform names make. One shader builds alone from a material, the object it
// draws and ShaderArgs. Nothing here touches a GPU: compiling, uniform upload and GL state are the renderer's.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "keel/lit_scene.hpp"

namespace keel::lit {

/** A number as JS prints it: the shortest digits that read back, in JS's layout. */
std::string js_number(double x);

/** The seven programs by their library name. */
const std::vector<std::string>& shader_program_names();
/** A chunk's text; throws for a name there is none of. */
std::string_view shader_chunk(std::string_view name);
std::vector<std::string> shader_chunk_names();
/** The two chunks pasted straight into the fragment prefix. */
std::string_view shader_prefix_chunk(std::string_view name);
std::string_view shader_vertex_text(std::string_view program);
std::string_view shader_fragment_text(std::string_view program);
/** A program's merged default uniforms, as fresh values in r180's order. */
Uniforms shader_uniforms(std::string_view program);

/** r180's includes, recursively. */
std::string resolveIncludes(std::string_view text);
/** r180's `#pragma unroll_loop_start` loops. */
std::string unrollLoops(std::string_view text);

/** What a material's GLSL can't be told from the material alone: what getParameters reads off the renderer, stage, lights and clipping. */
struct ShaderArgs {
  std::string precision = "highp";
  /** What the device gives for a material's own precision (r180's getMaxPrecision). The TS keeps a material's result for later materials; here each build stands alone. */
  std::string maxPrecision = "highp";
  bool supportsVertexTextures = true, logarithmicDepthBuffer = false, reversedDepthBuffer = false;
  /** Drawing into a render target: output is linear and tone mapping off. */
  bool toRenderTarget = false;
  ColorSpace outputColorSpace = ColorSpace::srgb;
  std::string toneMapping = "none";
  bool fog = false, fogExp2 = false;
  TexturePtr environment;
  int numDirLights = 0, numPointLights = 0, numSpotLights = 0, numSpotLightMaps = 0, numRectAreaLights = 0, numHemiLights = 0;
  int numDirLightShadows = 0, numPointLightShadows = 0, numSpotLightShadows = 0, numSpotLightShadowsWithMaps = 0, numLightProbes = 0;
  int numClippingPlanes = 0, numClipIntersection = 0;
  bool shadowMapEnabled = false;
  std::string shadowMapType = "pcf";
  bool clipCullDistanceExtension = false, multiDrawExtension = false, parallelCompileExtension = false;
  /** In the TS, by default the text of a JS function: a caller with onCompile hooks names them here. */
  std::string customProgramCacheKey;
};

/** r180's WebGLShaderCache: one id per distinct text. A table the caller owns; nothing global but the id counter, as in the TS. */
class ShaderCache {
 public:
  int id_of(const std::string& code);
  void update(const CustomMaterial& material);
  void remove(const CustomMaterial& material);
  int usedTimes(const std::string& code) const;

 private:
  struct Stage {
    int id, usedTimes;
  };
  std::map<std::string, Stage> stages_;
  std::map<const CustomMaterial*, std::vector<std::string>> materials_;
};

struct ProgramParameters {
  std::optional<std::string> shaderID;
  std::string shaderType, shaderName, vertexShader, fragmentShader;
  std::vector<std::pair<std::string, std::string>> defines;
  bool hasDefines = false;
  int customVertexShaderID = 0, customFragmentShaderID = 0;
  OptionalText glslVersion;
  std::string precision;
  bool batching = false, batchingColor = false, instancing = false, instancingColor = false, instancingMorph = false, supportsVertexTextures = false;
  ColorSpace outputColorSpace = ColorSpace::srgb;
  bool alphaToCoverage = false, map = false, matcap = false, envMap = false;
  std::string envMapMode;
  std::optional<double> envMapCubeUVHeight;
  bool aoMap = false, lightMap = false, bumpMap = false, normalMap = false, displacementMap = false, emissiveMap = false, normalMapObjectSpace = false, normalMapTangentSpace = false, metalnessMap = false, roughnessMap = false;
  bool anisotropy = false, anisotropyMap = false, clearcoat = false, clearcoatMap = false, clearcoatNormalMap = false, clearcoatRoughnessMap = false, dispersion = false, iridescence = false, iridescenceMap = false, iridescenceThicknessMap = false, sheen = false, sheenColorMap = false, sheenRoughnessMap = false;
  bool specularMap = false, specularColorMap = false, specularIntensityMap = false, transmission = false, transmissionMap = false, thicknessMap = false, gradientMap = false, opaque = false, alphaMap = false, alphaTest = false, alphaHash = false;
  OptionalText combine;
  // (a map's uv attribute: empty where the TS has false)
  std::string mapUv, aoMapUv, lightMapUv, bumpMapUv, normalMapUv, displacementMapUv, emissiveMapUv, metalnessMapUv, roughnessMapUv, anisotropyMapUv, clearcoatMapUv, clearcoatNormalMapUv, clearcoatRoughnessMapUv, iridescenceMapUv, iridescenceThicknessMapUv, sheenColorMapUv, sheenRoughnessMapUv, specularMapUv, specularColorMapUv, specularIntensityMapUv, transmissionMapUv, thicknessMapUv, alphaMapUv;
  bool vertexTangents = false, vertexColors = false, vertexAlphas = false, pointsUvs = false, fog = false, useFog = false;
  // (under a linear fog the TS holds undefined, not false, and the key shows it)
  bool fogExp2 = false, fogLinear = false;
  bool flatShading = false, sizeAttenuation = false, logarithmicDepthBuffer = false, reversedDepthBuffer = false, skinning = false, morphTargets = false, morphNormals = false, morphColors = false;
  int morphTargetsCount = 0, morphTextureStride = 0;
  int numDirLights = 0, numPointLights = 0, numSpotLights = 0, numSpotLightMaps = 0, numRectAreaLights = 0, numHemiLights = 0, numDirLightShadows = 0, numPointLightShadows = 0, numSpotLightShadows = 0, numSpotLightShadowsWithMaps = 0, numLightProbes = 0, numClippingPlanes = 0, numClipIntersection = 0;
  bool dithering = false, shadowMapEnabled = false;
  std::string shadowMapType, toneMapping;
  bool decodeVideoTexture = false, decodeVideoTextureEmissive = false, premultipliedAlpha = false, doubleSided = false, flipSided = false, useDepthPacking = false;
  int depthPacking = 0;
  OptionalText index0AttributeName;
  bool extensionClipCullDistance = false, extensionMultiDraw = false, rendererExtensionParallelShaderCompile = false;
  std::string customProgramCacheKey;
  bool vertexUv1s = false, vertexUv2s = false, vertexUv3s = false;
};

/** r180's getParameters: `object` is the drawn node. A CustomMaterial's text takes its ids from `custom`. */
ProgramParameters program_parameters(const Material& material, const Node& object, const ShaderArgs& args, ShaderCache* custom = nullptr);
/** r180's getProgramCacheKey. `rendererOutput` is the renderer's own output colour space, which the key also holds. */
std::string program_cache_key(const ProgramParameters& parameters, ColorSpace rendererOutput);

/** What gl.shaderSource would be handed: r180's text byte for byte. */
struct ProgramText {
  std::string vertex, fragment, prefixVertex, prefixFragment;
};
ProgramText program_text(const ProgramParameters& parameters);

/** One shader, alone: its text and key from its material, object and args. */
struct BuiltShader {
  ProgramParameters parameters;
  std::string cacheKey;
  ProgramText text;
};
BuiltShader build_shader(const Material& material, const Node& object, const ShaderArgs& args, ShaderCache* custom = nullptr);

/** Calls of Pixels' banned built-ins in GLSL, comments aside: name to count, in name order. `program_banned` counts every branch of a program's text, all `#ifdef`s open. */
std::map<std::string, int> banned_builtins(std::string_view glsl);
std::map<std::string, int> program_banned(std::string_view program);

/** A draw, as the painter's sorts read it. */
struct RenderItem {
  int id = 0, materialId = 0;
  double groupOrder = 0, renderOrder = 0, z = 0;
};
/** r180's opaque order. Negative: a draws first. */
double painterSortStable(const RenderItem& a, const RenderItem& b);
/** r180's transparent order. */
double reversePainterSortStable(const RenderItem& a, const RenderItem& b);
void sort_opaque(std::vector<RenderItem>& items);
void sort_transparent(std::vector<RenderItem>& items);

/** The layout of the light uniforms, and the key that says when it changed. */
struct DirectionalUniforms {
  Vector3 direction;
  Color color;
};
struct HemisphereUniforms {
  Vector3 direction;
  Color skyColor, groundColor;
};
struct ShadowUniforms {
  double shadowIntensity = 1, shadowBias = 0, shadowNormalBias = 0, shadowRadius = 1;
  Vector2 shadowMapSize;
};
struct LightsHash {
  int directionalLength = -1, pointLength = -1, spotLength = -1, rectAreaLength = -1, hemiLength = -1, numDirectionalShadows = -1, numPointShadows = -1, numSpotShadows = -1, numSpotMaps = -1, numLightProbes = -1;
};
/** r180's WebGLLights. A list of nodes as the TS takes them, castShadow first; a list is reordered, as there. */
class LightsState {
 public:
  int version = 0;
  LightsHash hash;
  double ambient[3] = {0, 0, 0};
  std::vector<Vector3> probe = std::vector<Vector3>(9);
  std::vector<DirectionalUniforms> directional;
  std::vector<ShadowUniforms> directionalShadow;
  std::vector<TexturePtr> directionalShadowMap;
  std::vector<Matrix4> directionalShadowMatrix;
  std::vector<HemisphereUniforms> hemi;
  void setup(std::vector<NodePtr>& lights);
  void setupView(const std::vector<NodePtr>& lights, const Camera& camera);
};

/** One node of a program's uniform tree (r180's Single, PureArray and Structured uniforms). An id is a member name or an array index. */
struct UniformNode {
  enum class Kind { single, pure_array, structured };
  Kind kind = Kind::single;
  std::string id;
  bool idIsIndex = false;
  std::vector<UniformNode> seq;
};
/** Adds one active uniform's name, as GL reports it, to the tree. */
void parse_uniform(std::string_view path, UniformNode& root);

}  // namespace keel::lit
