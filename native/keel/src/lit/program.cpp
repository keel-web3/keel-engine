// What a material's program says: packages/lit/src/gl/program.ts and programs.ts (r180, MIT, see packages/lit/NOTICE), the text side.
// Parameters, key and GLSL; compiling and linking are the renderer's. Regular expressions become small scanners, to the same match.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <stdexcept>

#include "keel/jsmath.hpp"
#include "keel/lit_shader.hpp"
#include "shader_text.hpp"

namespace keel::lit {

/** A number as JS prints it, for sizes that reach the GLSL: the shortest digits that read back, in JS's layout. */
std::string js_number(double x) {
  if (x == 0) return "0";
  char buf[40];
  int p = 0;
  for (; p < 17; p++) {
    std::snprintf(buf, sizeof buf, "%.*e", p, x);
    if (std::strtod(buf, nullptr) == x) break;
  }
  std::string text(buf);
  const auto e = text.find('e');
  const int exponent = std::atoi(text.c_str() + e + 1);
  const bool negative = text[0] == '-';
  std::string digits;
  for (std::size_t i = negative ? 1 : 0; i < e; i++) if (text[i] != '.') digits += text[i];
  std::string out;
  const int n = exponent + 1, k = static_cast<int>(digits.size());
  if (n >= k && n <= 21) out = digits + std::string(n - k, '0');
  else if (n > 0 && n <= 21) out = digits.substr(0, n) + "." + digits.substr(n);
  else if (n > -6 && n <= 0) out = "0." + std::string(-n, '0') + digits;
  else {
    out = digits.substr(0, 1);
    if (k > 1) out += "." + digits.substr(1);
    out += std::string("e") + (exponent < 0 ? "-" : "+") + std::to_string(std::abs(exponent));
  }
  return negative ? "-" + out : out;
}

namespace {

using shader_text::RowKind;

const shader_text::ProgramText& find_program(std::string_view name) {
  for (const auto& p : shader_text::programs()) if (p.name == name) return p;
  throw std::invalid_argument("keel/lit shaders: no program " + std::string(name));
}
std::string_view find_chunk(const std::vector<shader_text::Chunk>& table, std::string_view name) {
  for (const auto& c : table) if (c.name == name) return c.text;
  throw std::invalid_argument("Can not resolve #include <" + std::string(name) + ">");
}

/** Number.prototype.toFixed(4): the exact binary value, rounded half up on its size. */
std::string to_fixed4(double x) {
  char buf[1500];
  std::snprintf(buf, sizeof buf, "%.1100f", std::fabs(x));
  std::string t(buf);
  const auto dot = t.find('.');
  std::string kept = t.substr(0, dot) + t.substr(dot + 1, 4);
  if (t[dot + 5] >= '5') {
    int i = static_cast<int>(kept.size()) - 1;
    while (i >= 0 && kept[i] == '9') kept[i--] = '0';
    if (i >= 0) kept[i]++;
    else kept.insert(kept.begin(), '1');
  }
  std::string out = kept.substr(0, kept.size() - 4) + "." + kept.substr(kept.size() - 4);
  return x < 0 ? "-" + out : out;
}

void replace_all(std::string& s, std::string_view from, std::string_view to) {
  std::string out;
  std::size_t at = 0;
  for (;;) {
    const std::size_t hit = s.find(from, at);
    if (hit == std::string::npos) break;
    out.append(s, at, hit - at).append(to);
    at = hit + from.size();
  }
  out.append(s, at, std::string::npos);
  s = std::move(out);
}

std::pair<std::string, std::string> getEncodingComponents(ColorSpace colorSpace) {
  Matrix3 m0;
  colorManagement._getMatrix(m0, colorManagement.workingColorSpace, colorSpace);
  std::string encodingMatrix = "mat3( ";
  for (std::size_t i = 0; i < m0.elements.size(); i++) encodingMatrix += (i != 0 ? "," : "") + to_fixed4(m0.elements[i]);
  encodingMatrix += " )";
  return {encodingMatrix, colorManagement.getTransfer(colorSpace) == ColorTransfer::srgb ? "sRGBTransferOETF" : "LinearTransferOETF"};
}
std::string getTexelEncodingFunction(const std::string& functionName, ColorSpace colorSpace) {
  const auto components = getEncodingComponents(colorSpace);
  return "vec4 " + functionName + "( vec4 value ) {\n\treturn " + components.second + "( vec4( value.rgb * " + components.first + ", value.a ) );\n}";
}
std::string getToneMappingFunction(const std::string& functionName, const std::string& toneMapping) {
  static const std::map<std::string, std::string> names{{"linear", "Linear"}, {"reinhard", "Reinhard"}, {"cineon", "Cineon"}, {"aces-filmic", "ACESFilmic"}, {"agx", "AgX"}, {"neutral", "Neutral"}, {"custom", "Custom"}};
  const auto at = names.find(toneMapping);
  return "vec3 " + functionName + "( vec3 color ) { return " + (at == names.end() ? "Linear" : at->second) + "ToneMapping( color ); }";
}
std::string getLuminanceFunction() {
  Vector3 v;
  colorManagement.getLuminanceCoefficients(v);
  return "float luminance( const in vec3 rgb ) {\n\tconst vec3 weights = vec3( " + to_fixed4(v.x) + ", " + to_fixed4(v.y) + ", " + to_fixed4(v.z) + " );\n\treturn dot( weights, rgb );\n}";
}
std::string generateDefines(const ProgramParameters& p) {
  std::string out;
  for (std::size_t i = 0; i < p.defines.size(); i++) out += (i != 0 ? "\n" : "") + ("#define " + p.defines[i].first + " " + p.defines[i].second);
  return out;
}
std::string replaceLightNums(std::string s, const ProgramParameters& p) {
  const int numSpotLightCoords = p.numSpotLightShadows + p.numSpotLightMaps - p.numSpotLightShadowsWithMaps;
  replace_all(s, "NUM_DIR_LIGHTS", std::to_string(p.numDirLights));
  replace_all(s, "NUM_SPOT_LIGHTS", std::to_string(p.numSpotLights));
  replace_all(s, "NUM_SPOT_LIGHT_MAPS", std::to_string(p.numSpotLightMaps));
  replace_all(s, "NUM_SPOT_LIGHT_COORDS", std::to_string(numSpotLightCoords));
  replace_all(s, "NUM_RECT_AREA_LIGHTS", std::to_string(p.numRectAreaLights));
  replace_all(s, "NUM_POINT_LIGHTS", std::to_string(p.numPointLights));
  replace_all(s, "NUM_HEMI_LIGHTS", std::to_string(p.numHemiLights));
  replace_all(s, "NUM_DIR_LIGHT_SHADOWS", std::to_string(p.numDirLightShadows));
  replace_all(s, "NUM_SPOT_LIGHT_SHADOWS_WITH_MAPS", std::to_string(p.numSpotLightShadowsWithMaps));
  replace_all(s, "NUM_SPOT_LIGHT_SHADOWS", std::to_string(p.numSpotLightShadows));
  replace_all(s, "NUM_POINT_LIGHT_SHADOWS", std::to_string(p.numPointLightShadows));
  return s;
}
std::string replaceClippingPlaneNums(std::string s, const ProgramParameters& p) {
  replace_all(s, "NUM_CLIPPING_PLANES", std::to_string(p.numClippingPlanes));
  replace_all(s, "UNION_CLIPPING_PLANES", std::to_string(p.numClippingPlanes - p.numClipIntersection));
  return s;
}
std::string generatePrecision(const ProgramParameters& p) {
  std::string out;
  const std::string& x = p.precision;
  out = "precision " + x + " float;\n\tprecision " + x + " int;\n";
  for (const char* type : {"sampler2D", "samplerCube", "sampler3D", "sampler2DArray", "sampler2DShadow", "samplerCubeShadow", "sampler2DArrayShadow", "isampler2D", "isampler3D", "isamplerCube", "isampler2DArray", "usampler2D", "usampler3D", "usamplerCube", "usampler2DArray"}) out += "\tprecision " + x + " " + type + ";\n";
  out += "\t";
  if (x == "highp") out += "\n#define HIGH_PRECISION";
  else if (x == "mediump") out += "\n#define MEDIUM_PRECISION";
  else if (x == "lowp") out += "\n#define LOW_PRECISION";
  return out;
}
std::string generateShadowMapTypeDefine(const ProgramParameters& p) {
  if (p.shadowMapType == "pcf") return "SHADOWMAP_TYPE_PCF";
  if (p.shadowMapType == "pcf-soft") return "SHADOWMAP_TYPE_PCF_SOFT";
  if (p.shadowMapType == "vsm") return "SHADOWMAP_TYPE_VSM";
  return "SHADOWMAP_TYPE_BASIC";
}
std::string generateEnvMapTypeDefine(const ProgramParameters& p) { return p.envMap && p.envMapMode == "cube-uv-reflection" ? "ENVMAP_TYPE_CUBE_UV" : "ENVMAP_TYPE_CUBE"; }
std::string generateEnvMapModeDefine(const ProgramParameters& p) { return p.envMap && p.envMapMode == "cube-refraction" ? "ENVMAP_MODE_REFRACTION" : "ENVMAP_MODE_REFLECTION"; }
std::string generateEnvMapBlendingDefine(const ProgramParameters& p) {
  if (p.envMap && p.combine) {
    if (*p.combine == "multiply") return "ENVMAP_BLENDING_MULTIPLY";
    if (*p.combine == "mix") return "ENVMAP_BLENDING_MIX";
    if (*p.combine == "add") return "ENVMAP_BLENDING_ADD";
  }
  return "ENVMAP_BLENDING_NONE";
}
struct CubeUV {
  double texelWidth, texelHeight, maxMip;
};
std::optional<CubeUV> generateCubeUVSize(const ProgramParameters& p) {
  if (!p.envMapCubeUVHeight) return std::nullopt;
  const double imageHeight = *p.envMapCubeUVHeight;
  // (the mip chain of a cube-UV map is a power of two high, where a host's log2 is exact)
  int exponent = 0;
  if (imageHeight <= 0 || std::frexp(imageHeight, &exponent) != 0.5) throw std::invalid_argument("keel/lit: a cube-UV map's height must be a power of two");
  const double maxMip = exponent - 1 - 2;
  const double texelHeight = 1.0 / imageHeight;
  const double texelWidth = 1.0 / (3 * js::max(jsmath::pow(2, maxMip), 7 * 16));
  return CubeUV{texelWidth, texelHeight, maxMip};
}
std::string generateVertexExtensions(const ProgramParameters& p) {
  std::string out = p.extensionClipCullDistance ? "#extension GL_ANGLE_clip_cull_distance : require" : "";
  if (p.extensionMultiDraw) out += (out.empty() ? "" : "\n") + std::string("#extension GL_ANGLE_multi_draw : require");
  return out;
}

std::string getChannel(double value, std::set<double>& active) {
  active.insert(value);
  if (value == 0) return "uv";
  return "uv" + std::to_string(static_cast<int>(value));
}
template <class T>
T* read_field(FieldMap& fields, const char* name) {
  const auto at = fields.find(name);
  if (at == fields.end()) return nullptr;
  T* const* ref = std::get_if<T*>(&at->second);
  return ref == nullptr ? nullptr : *ref;
}
int bits(std::initializer_list<bool> flags) {
  Layers layers;
  layers.disableAll();
  int i = 0;
  for (const bool on : flags) {
    if (on) layers.enable(i);
    i++;
  }
  return static_cast<int>(layers.mask);
}
void skip_space(std::string_view s, std::size_t& i) { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) i++; }
bool eat(std::string_view s, std::size_t& i, std::string_view word) {
  if (s.substr(i, word.size()) != word) return false;
  i += word.size();
  return true;
}
bool eat_space(std::string_view s, std::size_t& i) {
  const std::size_t from = i;
  skip_space(s, i);
  return i > from;
}
bool eat_number(std::string_view s, std::size_t& i, int& out) {
  const std::size_t from = i;
  out = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) out = out * 10 + (s[i++] - '0');
  return i > from;
}
std::string loop_body(std::string_view snippet, int i) {
  std::string out;
  for (std::size_t at = 0; at < snippet.size();) {
    if (snippet[at] == '[') {
      std::size_t j = at + 1;
      skip_space(snippet, j);
      if (j < snippet.size() && snippet[j] == 'i') {
        j++;
        skip_space(snippet, j);
        if (j < snippet.size() && snippet[j] == ']') {
          out += "[ " + std::to_string(i) + " ]";
          at = j + 1;
          continue;
        }
      }
    }
    if (snippet.substr(at, 19) == "UNROLLED_LOOP_INDEX") {
      out += std::to_string(i);
      at += 19;
      continue;
    }
    out += snippet[at++];
  }
  return out;
}

}  // namespace

const std::vector<std::string>& shader_program_names() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> out;
    for (const auto& p : shader_text::programs()) out.emplace_back(p.name);
    return out;
  }();
  return names;
}
std::string_view shader_chunk(std::string_view name) { return find_chunk(shader_text::chunks(), name); }
std::vector<std::string> shader_chunk_names() {
  std::vector<std::string> out;
  for (const auto& c : shader_text::chunks()) out.emplace_back(c.name);
  return out;
}
std::string_view shader_prefix_chunk(std::string_view name) { return find_chunk(shader_text::prefix_chunks(), name); }
std::string_view shader_vertex_text(std::string_view program) { return find_program(program).vertexShader; }
std::string_view shader_fragment_text(std::string_view program) { return find_program(program).fragmentShader; }
Uniforms shader_uniforms(std::string_view program) {
  Uniforms out;
  for (const auto& row : find_program(program).uniforms) {
    Uniform u;
    switch (row.kind) {
      case RowKind::number: u.value = row.a; break;
      case RowKind::none: break;
      case RowKind::color: u.value = Color(row.a); break;
      case RowKind::vec2: u.value = Vector2(row.a, row.b); break;
      case RowKind::vec3: u.value = Vector3(row.a, row.b, row.c); break;
      case RowKind::mat3: u.value = Matrix3(); break;
      case RowKind::mat4: u.value = Matrix4(); break;
      case RowKind::list: u.value = std::vector<double>{}; break;
    }
    u.properties = std::string(row.properties);
    out.emplace_back(std::string(row.name), std::move(u));
  }
  return out;
}

std::string resolveIncludes(std::string_view s) {
  std::string out;
  std::size_t line = 0;
  while (line < s.size()) {
    std::size_t i = line;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    std::size_t j = i;
    bool found = eat(s, j, "#include") && j < s.size() && s[j] == ' ';
    if (found) {
      while (j < s.size() && s[j] == ' ') j++;
      found = j < s.size() && s[j] == '<';
    }
    if (found) {
      const std::size_t name = ++j;
      while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_' || s[j] == '.' || s[j] == '/')) j++;
      found = j > name && j < s.size() && s[j] == '>';
      if (found) {
        out += resolveIncludes(shader_chunk(s.substr(name, j - name)));
        line = j + 1;
      }
    }
    std::size_t end = s.find('\n', line);
    end = end == std::string_view::npos ? s.size() : end + 1;
    out.append(s, line, end - line);
    line = end;
  }
  return out;
}

std::string unrollLoops(std::string_view s) {
  static constexpr std::string_view kStart = "#pragma unroll_loop_start", kEnd = "#pragma unroll_loop_end";
  std::string out;
  std::size_t at = 0;
  for (;;) {
    std::size_t hit = s.find(kStart, at);
    if (hit == std::string_view::npos) break;
    std::size_t i = hit + kStart.size();
    int start = 0, end = 0;
    const auto gap = [&] { skip_space(s, i); return true; };
    bool ok = eat_space(s, i) && eat(s, i, "for") && gap() && eat(s, i, "(") && gap() && eat(s, i, "int") && eat_space(s, i) && eat(s, i, "i") && gap() && eat(s, i, "=") && gap() && eat_number(s, i, start) && gap() && eat(s, i, ";") && gap() && eat(s, i, "i") && gap() && eat(s, i, "<") && gap() && eat_number(s, i, end) && gap() && eat(s, i, ";") && gap() && eat(s, i, "i") && gap() && eat(s, i, "++") && gap() && eat(s, i, ")") && gap() && eat(s, i, "{");
    std::size_t close = std::string_view::npos, after = 0;
    if (ok) {
      for (std::size_t q = s.find('}', i + 1); q != std::string_view::npos; q = s.find('}', q + 1)) {
        std::size_t k = q + 1;
        if (eat_space(s, k) && eat(s, k, kEnd)) {
          close = q;
          after = k;
          break;
        }
      }
    }
    if (close == std::string_view::npos) {
      out.append(s, at, hit + 1 - at);
      at = hit + 1;
      continue;
    }
    out.append(s, at, hit - at);
    for (int n = start; n < end; n++) out += loop_body(s.substr(i, close - i), n);
    at = after;
  }
  out.append(s, at, std::string_view::npos);
  return out;
}

int ShaderCache::id_of(const std::string& code) {
  static int _id = 0;
  const auto at = stages_.find(code);
  if (at != stages_.end()) return at->second.id;
  stages_[code] = Stage{_id++, 0};
  return stages_[code].id;
}
void ShaderCache::update(const CustomMaterial& material) {
  id_of(material.vertexShader);
  id_of(material.fragmentShader);
  std::vector<std::string>& held = materials_[&material];
  for (const std::string* code : {&material.vertexShader, &material.fragmentShader}) {
    if (std::find(held.begin(), held.end(), *code) == held.end()) {
      held.push_back(*code);
      stages_[*code].usedTimes++;
    }
  }
}
void ShaderCache::remove(const CustomMaterial& material) {
  const auto at = materials_.find(&material);
  if (at == materials_.end()) return;
  for (const std::string& code : at->second) {
    if (--stages_[code].usedTimes == 0) stages_.erase(code);
  }
  materials_.erase(at);
}
int ShaderCache::usedTimes(const std::string& code) const {
  const auto at = stages_.find(code);
  return at == stages_.end() ? 0 : at->second.usedTimes;
}

ProgramParameters program_parameters(const Material& material_, const Node& object, const ShaderArgs& args, ShaderCache* custom) {
  // (fields() hands out pointers to read through; nothing here writes)
  Material& material = const_cast<Material&>(material_);
  FieldMap fields = material.fields();
  const auto tex = [&](const char* name) -> Texture* {
    TexturePtr* t = read_field<TexturePtr>(fields, name);
    return t == nullptr ? nullptr : t->get();
  };
  const auto flag = [&](const char* name) {
    const bool* b = read_field<bool>(fields, name);
    return b != nullptr && *b;
  };
  static const GeometryPtr none = std::make_shared<Geometry>();
  const GeometryPtr geometry_ = object.nodeGeometry();
  const Geometry& geometry = geometry_ != nullptr ? *geometry_ : *none;
  const bool isLit = dynamic_cast<const LitMaterial*>(&material) != nullptr;
  const TexturePtr* ownEnvMap = read_field<TexturePtr>(fields, "envMap");
  const Texture* envMap = ownEnvMap != nullptr && *ownEnvMap != nullptr ? ownEnvMap->get() : (isLit ? args.environment.get() : nullptr);
  if (envMap != nullptr) {
    const std::string& mapping = envMap->mapping;
    if (mapping == "equirect-reflection" || mapping == "equirect-refraction") throw std::invalid_argument("keel/lit: equirectangular environment maps are not supported");
    if (isLit && (mapping == "cube-reflection" || mapping == "cube-refraction")) throw std::invalid_argument("keel/lit: environment maps (PMREM) are not supported");
  }

  ProgramParameters p;
  static const std::map<std::string, std::pair<std::string, std::string>, std::less<>> kinds{{"FlatMaterial", {"flat", "MeshBasicMaterial"}}, {"LitMaterial", {"lit", "MeshStandardMaterial"}}, {"ToonMaterial", {"toon", "MeshToonMaterial"}}, {"BillboardMaterial", {"billboard", "SpriteMaterial"}}, {"DepthMaterial", {"depth", "MeshDepthMaterial"}}, {"DistanceMaterial", {"distance", "MeshDistanceMaterial"}}};
  const auto kind = kinds.find(material.type);
  const auto* customMaterial = dynamic_cast<const CustomMaterial*>(&material);
  p.shaderName = material.name;
  if (kind != kinds.end()) {
    p.shaderID = kind->second.first;
    p.shaderType = kind->second.second;
    p.vertexShader = shader_vertex_text(*p.shaderID);
    p.fragmentShader = shader_fragment_text(*p.shaderID);
  } else {
    p.shaderType = customMaterial != nullptr ? "ShaderMaterial" : material.type;
    p.vertexShader = customMaterial->vertexShader;
    p.fragmentShader = customMaterial->fragmentShader;
    if (custom != nullptr) {
      custom->update(*customMaterial);
      p.customVertexShaderID = custom->id_of(customMaterial->vertexShader);
      p.customFragmentShaderID = custom->id_of(customMaterial->fragmentShader);
    }
    p.glslVersion = customMaterial->glslVersion;
    p.index0AttributeName = customMaterial->index0AttributeName;
  }
  if (const auto* m = dynamic_cast<const LitMaterial*>(&material)) { p.defines = m->defines; p.hasDefines = true; }
  if (const auto* m = dynamic_cast<const ToonMaterial*>(&material)) { p.defines = m->defines; p.hasDefines = true; }
  if (customMaterial != nullptr) { p.defines = customMaterial->defines; p.hasDefines = true; }

  p.precision = args.precision;
  if (material.precision) {
    const std::string& want = *material.precision;
    p.precision = want == "highp" ? args.maxPrecision : (want == "mediump" && args.maxPrecision == "lowp" ? "lowp" : want);
  }

  const auto morph = [&](const char* name) { return geometry.morphAttributes.find(name); };
  const auto ends = geometry.morphAttributes.end();
  const auto morphAttribute = morph("position") != ends ? morph("position") : morph("normal") != ends ? morph("normal") : morph("color");
  p.morphTargetsCount = morphAttribute != ends ? static_cast<int>(morphAttribute->second.size()) : 0;
  if (morph("position") != ends) p.morphTextureStride = 1;
  if (morph("normal") != ends) p.morphTextureStride = 2;
  if (morph("color") != ends) p.morphTextureStride = 3;

  const auto* instances = dynamic_cast<const Instances*>(&object);
  p.instancing = instances != nullptr;
  p.instancingColor = instances != nullptr && instances->instanceColor != nullptr;
  p.instancingMorph = instances != nullptr && instances->morphTexture != nullptr;
  p.supportsVertexTextures = args.supportsVertexTextures;
  p.outputColorSpace = args.toRenderTarget ? ColorSpace::linear : args.outputColorSpace;
  p.alphaToCoverage = material.alphaToCoverage;

  std::set<double> channels;
  const auto uv = [&](const Texture* t) { return t != nullptr ? getChannel(t->channel, channels) : std::string(); };
  const Texture* map = tex("map"), *aoMap = tex("aoMap"), *lightMap = tex("lightMap"), *bumpMap = tex("bumpMap"), *normalMap = tex("normalMap"), *displacementMap = tex("displacementMap"), *emissiveMap = tex("emissiveMap"), *metalnessMap = tex("metalnessMap"), *roughnessMap = tex("roughnessMap"), *specularMap = tex("specularMap"), *gradientMap = tex("gradientMap"), *alphaMap = tex("alphaMap");
  p.map = map != nullptr;
  p.envMap = envMap != nullptr;
  if (envMap != nullptr) {
    p.envMapMode = envMap->mapping;
    if (envMap->mapping == "cube-uv-reflection") p.envMapCubeUVHeight = envMap->image()->height;
  }
  p.aoMap = aoMap != nullptr;
  p.lightMap = lightMap != nullptr;
  p.bumpMap = bumpMap != nullptr;
  p.normalMap = normalMap != nullptr;
  p.displacementMap = args.supportsVertexTextures && displacementMap != nullptr;
  p.emissiveMap = emissiveMap != nullptr;
  const std::string* normalMapType = read_field<std::string>(fields, "normalMapType");
  p.normalMapObjectSpace = p.normalMap && normalMapType != nullptr && *normalMapType == "object";
  p.normalMapTangentSpace = p.normalMap && normalMapType != nullptr && *normalMapType == "tangent";
  p.metalnessMap = metalnessMap != nullptr;
  p.roughnessMap = roughnessMap != nullptr;
  p.specularMap = specularMap != nullptr;
  p.gradientMap = gradientMap != nullptr;
  p.opaque = !material.transparent && material.blending == "normal" && !material.alphaToCoverage;
  p.alphaMap = alphaMap != nullptr;
  p.alphaTest = material.alphaTest() > 0;
  p.alphaHash = material.alphaHash;
  if (const std::string* combine = read_field<std::string>(fields, "combine")) p.combine = *combine;

  p.mapUv = uv(map);
  p.aoMapUv = uv(aoMap);
  p.lightMapUv = uv(lightMap);
  p.bumpMapUv = uv(bumpMap);
  p.normalMapUv = uv(normalMap);
  p.displacementMapUv = uv(displacementMap);
  p.emissiveMapUv = uv(emissiveMap);
  p.metalnessMapUv = uv(metalnessMap);
  p.roughnessMapUv = uv(roughnessMap);
  p.specularMapUv = uv(specularMap);
  p.alphaMapUv = uv(alphaMap);

  const auto colorAttribute = geometry.attributes.find("color");
  p.vertexTangents = geometry.attributes.count("tangent") != 0 && p.normalMap;
  p.vertexColors = material.vertexColors;
  p.vertexAlphas = material.vertexColors && colorAttribute != geometry.attributes.end() && colorAttribute->second->itemSize == 4;
  p.fog = args.fog;
  p.useFog = flag("fog");
  p.fogExp2 = args.fog && args.fogExp2;
  p.fogLinear = args.fog && !args.fogExp2;
  const bool* wireframe = read_field<bool>(fields, "wireframe");
  p.flatShading = flag("flatShading") && wireframe != nullptr && !*wireframe;
  p.sizeAttenuation = flag("sizeAttenuation");
  p.logarithmicDepthBuffer = args.logarithmicDepthBuffer;
  p.reversedDepthBuffer = args.reversedDepthBuffer;
  p.morphTargets = morph("position") != ends;
  p.morphNormals = morph("normal") != ends;
  p.morphColors = morph("color") != ends;

  p.numDirLights = args.numDirLights;
  p.numPointLights = args.numPointLights;
  p.numSpotLights = args.numSpotLights;
  p.numSpotLightMaps = args.numSpotLightMaps;
  p.numRectAreaLights = args.numRectAreaLights;
  p.numHemiLights = args.numHemiLights;
  p.numDirLightShadows = args.numDirLightShadows;
  p.numPointLightShadows = args.numPointLightShadows;
  p.numSpotLightShadows = args.numSpotLightShadows;
  p.numSpotLightShadowsWithMaps = args.numSpotLightShadowsWithMaps;
  p.numLightProbes = args.numLightProbes;
  p.numClippingPlanes = args.numClippingPlanes;
  p.numClipIntersection = args.numClipIntersection;

  p.dithering = material.dithering;
  p.shadowMapEnabled = args.shadowMapEnabled;
  p.shadowMapType = args.shadowMapType;
  p.toneMapping = material.toneMapped && !args.toRenderTarget ? args.toneMapping : "none";
  p.premultipliedAlpha = material.premultipliedAlpha;
  p.doubleSided = material.side == "both";
  p.flipSided = material.side == "back";
  if (const std::string* depthPacking = read_field<std::string>(fields, "depthPacking")) {
    p.useDepthPacking = true;
    p.depthPacking = static_cast<int>(r180_number("depthPacking", *depthPacking));
  }
  if (customMaterial != nullptr) {
    p.extensionClipCullDistance = customMaterial->clipCullDistance && args.clipCullDistanceExtension;
    p.extensionMultiDraw = customMaterial->multiDraw && args.multiDrawExtension;
  }
  p.rendererExtensionParallelShaderCompile = args.parallelCompileExtension;
  p.customProgramCacheKey = args.customProgramCacheKey;
  p.vertexUv1s = channels.count(1) != 0;
  p.vertexUv2s = channels.count(2) != 0;
  p.vertexUv3s = channels.count(3) != 0;
  return p;
}

std::string program_cache_key(const ProgramParameters& p, ColorSpace rendererOutput) {
  std::vector<std::string> a;
  if (p.shaderID) {
    a.push_back(*p.shaderID);
  } else {
    a.push_back(std::to_string(p.customVertexShaderID));
    a.push_back(std::to_string(p.customFragmentShaderID));
  }
  for (const auto& [name, value] : p.defines) {
    a.push_back(name);
    a.push_back(value);
  }
  const auto n = [&](int x) { a.push_back(std::to_string(x)); };
  const auto uv = [&](const std::string& x) { a.push_back(x.empty() ? "false" : x); };
  const auto space = [](ColorSpace c) { return std::string(c == ColorSpace::linear ? "srgb-linear" : name_of(c)); };
  a.push_back(p.precision);
  a.push_back(space(p.outputColorSpace));
  a.push_back(p.envMap ? std::to_string(static_cast<int>(r180_number("mapping", p.envMapMode))) : "false");
  a.push_back(p.envMapCubeUVHeight ? js_number(*p.envMapCubeUVHeight) : "");
  for (const std::string* x : {&p.mapUv, &p.alphaMapUv, &p.lightMapUv, &p.aoMapUv, &p.bumpMapUv, &p.normalMapUv, &p.displacementMapUv, &p.emissiveMapUv, &p.metalnessMapUv, &p.roughnessMapUv, &p.anisotropyMapUv, &p.clearcoatMapUv, &p.clearcoatNormalMapUv, &p.clearcoatRoughnessMapUv, &p.iridescenceMapUv, &p.iridescenceThicknessMapUv, &p.sheenColorMapUv, &p.sheenRoughnessMapUv, &p.specularMapUv, &p.specularColorMapUv, &p.specularIntensityMapUv, &p.transmissionMapUv, &p.thicknessMapUv}) uv(*x);
  a.push_back(p.combine ? std::to_string(static_cast<int>(r180_number("combine", *p.combine))) : "");
  a.push_back(p.fogExp2 ? "true" : (p.fogLinear ? "" : "false"));
  a.push_back(p.sizeAttenuation ? "true" : "false");
  n(p.morphTargetsCount);
  a.emplace_back();  // (r180 pushes a field it never sets: always empty)
  for (const int x : {p.numDirLights, p.numPointLights, p.numSpotLights, p.numSpotLightMaps, p.numHemiLights, p.numRectAreaLights, p.numDirLightShadows, p.numPointLightShadows, p.numSpotLightShadows, p.numSpotLightShadowsWithMaps, p.numLightProbes}) n(x);
  n(static_cast<int>(r180_number("shadowMapType", p.shadowMapType)));
  n(static_cast<int>(r180_number("toneMapping", p.toneMapping)));
  n(p.numClippingPlanes);
  n(p.numClipIntersection);
  n(p.depthPacking);
  n(bits({p.supportsVertexTextures, p.instancing, p.instancingColor, p.instancingMorph, p.matcap, p.envMap, p.normalMapObjectSpace, p.normalMapTangentSpace, p.clearcoat, p.iridescence, p.alphaTest, p.vertexColors, p.vertexAlphas, p.vertexUv1s, p.vertexUv2s, p.vertexUv3s, p.vertexTangents, p.anisotropy, p.alphaHash, p.batching, p.dispersion, p.batchingColor, p.gradientMap}));
  n(bits({p.fog, p.useFog, p.flatShading, p.logarithmicDepthBuffer, p.reversedDepthBuffer, p.skinning, p.morphTargets, p.morphNormals, p.morphColors, p.premultipliedAlpha, p.shadowMapEnabled, p.doubleSided, p.flipSided, p.useDepthPacking, p.dithering, p.transmission, p.sheen, p.opaque, p.pointsUvs, p.decodeVideoTexture, p.decodeVideoTextureEmissive, p.alphaToCoverage}));
  a.push_back(space(rendererOutput));
  a.push_back(p.customProgramCacheKey);
  std::string out;
  for (std::size_t i = 0; i < a.size(); i++) out += (i != 0 ? "," : "") + a[i];
  return out;
}

namespace {
class Lines {
 public:
  void operator()(const std::string& line) { if (!line.empty()) lines_.push_back(line); }
  void operator()(bool on, const std::string& line) { if (on) (*this)(line); }
  std::string join() const {
    std::string out;
    for (std::size_t i = 0; i < lines_.size(); i++) out += (i != 0 ? "\n" : "") + lines_[i];
    return out;
  }

 private:
  std::vector<std::string> lines_;
};
}  // namespace

ProgramText program_text(const ProgramParameters& p) {
  const std::string shadowMapTypeDefine = generateShadowMapTypeDefine(p), envMapTypeDefine = generateEnvMapTypeDefine(p), envMapModeDefine = generateEnvMapModeDefine(p), envMapBlendingDefine = generateEnvMapBlendingDefine(p);
  const std::optional<CubeUV> cubeUV = generateCubeUVSize(p);
  const std::string customVertexExtensions = generateVertexExtensions(p), customDefines = generateDefines(p);
  std::string prefixVertex, prefixFragment;
  {
    Lines L;
    L(generatePrecision(p));
    L("#define SHADER_TYPE " + p.shaderType);
    L("#define SHADER_NAME " + p.shaderName);
    L(customDefines);
    L(p.extensionClipCullDistance, "#define USE_CLIP_DISTANCE");
    L(p.batching, "#define USE_BATCHING");
    L(p.batchingColor, "#define USE_BATCHING_COLOR");
    L(p.instancing, "#define USE_INSTANCING");
    L(p.instancingColor, "#define USE_INSTANCING_COLOR");
    L(p.instancingMorph, "#define USE_INSTANCING_MORPH");
    L(p.useFog && p.fog, "#define USE_FOG");
    L(p.useFog && p.fogExp2, "#define FOG_EXP2");
    L(p.map, "#define USE_MAP");
    L(p.envMap, "#define USE_ENVMAP");
    L(p.envMap, std::string("#define ") + envMapModeDefine);
    L(p.lightMap, "#define USE_LIGHTMAP");
    L(p.aoMap, "#define USE_AOMAP");
    L(p.bumpMap, "#define USE_BUMPMAP");
    L(p.normalMap, "#define USE_NORMALMAP");
    L(p.normalMapObjectSpace, "#define USE_NORMALMAP_OBJECTSPACE");
    L(p.normalMapTangentSpace, "#define USE_NORMALMAP_TANGENTSPACE");
    L(p.displacementMap, "#define USE_DISPLACEMENTMAP");
    L(p.emissiveMap, "#define USE_EMISSIVEMAP");
    L(p.anisotropy, "#define USE_ANISOTROPY");
    L(p.anisotropyMap, "#define USE_ANISOTROPYMAP");
    L(p.clearcoatMap, "#define USE_CLEARCOATMAP");
    L(p.clearcoatRoughnessMap, "#define USE_CLEARCOAT_ROUGHNESSMAP");
    L(p.clearcoatNormalMap, "#define USE_CLEARCOAT_NORMALMAP");
    L(p.iridescenceMap, "#define USE_IRIDESCENCEMAP");
    L(p.iridescenceThicknessMap, "#define USE_IRIDESCENCE_THICKNESSMAP");
    L(p.specularMap, "#define USE_SPECULARMAP");
    L(p.specularColorMap, "#define USE_SPECULAR_COLORMAP");
    L(p.specularIntensityMap, "#define USE_SPECULAR_INTENSITYMAP");
    L(p.roughnessMap, "#define USE_ROUGHNESSMAP");
    L(p.metalnessMap, "#define USE_METALNESSMAP");
    L(p.alphaMap, "#define USE_ALPHAMAP");
    L(p.alphaHash, "#define USE_ALPHAHASH");
    L(p.transmission, "#define USE_TRANSMISSION");
    L(p.transmissionMap, "#define USE_TRANSMISSIONMAP");
    L(p.thicknessMap, "#define USE_THICKNESSMAP");
    L(p.sheenColorMap, "#define USE_SHEEN_COLORMAP");
    L(p.sheenRoughnessMap, "#define USE_SHEEN_ROUGHNESSMAP");
    L(!p.mapUv.empty(), std::string("#define MAP_UV ") + p.mapUv);
    L(!p.alphaMapUv.empty(), std::string("#define ALPHAMAP_UV ") + p.alphaMapUv);
    L(!p.lightMapUv.empty(), std::string("#define LIGHTMAP_UV ") + p.lightMapUv);
    L(!p.aoMapUv.empty(), std::string("#define AOMAP_UV ") + p.aoMapUv);
    L(!p.emissiveMapUv.empty(), std::string("#define EMISSIVEMAP_UV ") + p.emissiveMapUv);
    L(!p.bumpMapUv.empty(), std::string("#define BUMPMAP_UV ") + p.bumpMapUv);
    L(!p.normalMapUv.empty(), std::string("#define NORMALMAP_UV ") + p.normalMapUv);
    L(!p.displacementMapUv.empty(), std::string("#define DISPLACEMENTMAP_UV ") + p.displacementMapUv);
    L(!p.metalnessMapUv.empty(), std::string("#define METALNESSMAP_UV ") + p.metalnessMapUv);
    L(!p.roughnessMapUv.empty(), std::string("#define ROUGHNESSMAP_UV ") + p.roughnessMapUv);
    L(!p.anisotropyMapUv.empty(), std::string("#define ANISOTROPYMAP_UV ") + p.anisotropyMapUv);
    L(!p.clearcoatMapUv.empty(), std::string("#define CLEARCOATMAP_UV ") + p.clearcoatMapUv);
    L(!p.clearcoatNormalMapUv.empty(), std::string("#define CLEARCOAT_NORMALMAP_UV ") + p.clearcoatNormalMapUv);
    L(!p.clearcoatRoughnessMapUv.empty(), std::string("#define CLEARCOAT_ROUGHNESSMAP_UV ") + p.clearcoatRoughnessMapUv);
    L(!p.iridescenceMapUv.empty(), std::string("#define IRIDESCENCEMAP_UV ") + p.iridescenceMapUv);
    L(!p.iridescenceThicknessMapUv.empty(), std::string("#define IRIDESCENCE_THICKNESSMAP_UV ") + p.iridescenceThicknessMapUv);
    L(!p.sheenColorMapUv.empty(), std::string("#define SHEEN_COLORMAP_UV ") + p.sheenColorMapUv);
    L(!p.sheenRoughnessMapUv.empty(), std::string("#define SHEEN_ROUGHNESSMAP_UV ") + p.sheenRoughnessMapUv);
    L(!p.specularMapUv.empty(), std::string("#define SPECULARMAP_UV ") + p.specularMapUv);
    L(!p.specularColorMapUv.empty(), std::string("#define SPECULAR_COLORMAP_UV ") + p.specularColorMapUv);
    L(!p.specularIntensityMapUv.empty(), std::string("#define SPECULAR_INTENSITYMAP_UV ") + p.specularIntensityMapUv);
    L(!p.transmissionMapUv.empty(), std::string("#define TRANSMISSIONMAP_UV ") + p.transmissionMapUv);
    L(!p.thicknessMapUv.empty(), std::string("#define THICKNESSMAP_UV ") + p.thicknessMapUv);
    L(p.vertexTangents && p.flatShading==false, "#define USE_TANGENT");
    L(p.vertexColors, "#define USE_COLOR");
    L(p.vertexAlphas, "#define USE_COLOR_ALPHA");
    L(p.vertexUv1s, "#define USE_UV1");
    L(p.vertexUv2s, "#define USE_UV2");
    L(p.vertexUv3s, "#define USE_UV3");
    L(p.pointsUvs, "#define USE_POINTS_UV");
    L(p.flatShading, "#define FLAT_SHADED");
    L(p.skinning, "#define USE_SKINNING");
    L(p.morphTargets, "#define USE_MORPHTARGETS");
    L(p.morphNormals && p.flatShading==false, "#define USE_MORPHNORMALS");
    L(p.morphColors, "#define USE_MORPHCOLORS");
    L(p.morphTargetsCount > 0, std::string("#define MORPHTARGETS_TEXTURE_STRIDE ") + std::to_string(p.morphTextureStride));
    L(p.morphTargetsCount > 0, std::string("#define MORPHTARGETS_COUNT ") + std::to_string(p.morphTargetsCount));
    L(p.doubleSided, "#define DOUBLE_SIDED");
    L(p.flipSided, "#define FLIP_SIDED");
    L(p.shadowMapEnabled, "#define USE_SHADOWMAP");
    L(p.shadowMapEnabled, std::string("#define ") + shadowMapTypeDefine);
    L(p.sizeAttenuation, "#define USE_SIZEATTENUATION");
    L(p.numLightProbes > 0, "#define USE_LIGHT_PROBES");
    L(p.logarithmicDepthBuffer, "#define USE_LOGARITHMIC_DEPTH_BUFFER");
    L(p.reversedDepthBuffer, "#define USE_REVERSED_DEPTH_BUFFER");
    L("uniform mat4 modelMatrix;");
    L("uniform mat4 modelViewMatrix;");
    L("uniform mat4 projectionMatrix;");
    L("uniform mat4 viewMatrix;");
    L("uniform mat3 normalMatrix;");
    L("uniform vec3 cameraPosition;");
    L("uniform bool isOrthographic;");
    L("#ifdef USE_INSTANCING");
    L("	attribute mat4 instanceMatrix;");
    L("#endif");
    L("#ifdef USE_INSTANCING_COLOR");
    L("	attribute vec3 instanceColor;");
    L("#endif");
    L("#ifdef USE_INSTANCING_MORPH");
    L("	uniform sampler2D morphTexture;");
    L("#endif");
    L("attribute vec3 position;");
    L("attribute vec3 normal;");
    L("attribute vec2 uv;");
    L("#ifdef USE_UV1");
    L("	attribute vec2 uv1;");
    L("#endif");
    L("#ifdef USE_UV2");
    L("	attribute vec2 uv2;");
    L("#endif");
    L("#ifdef USE_UV3");
    L("	attribute vec2 uv3;");
    L("#endif");
    L("#ifdef USE_TANGENT");
    L("	attribute vec4 tangent;");
    L("#endif");
    L("#if defined( USE_COLOR_ALPHA )");
    L("	attribute vec4 color;");
    L("#elif defined( USE_COLOR )");
    L("	attribute vec3 color;");
    L("#endif");
    L("#ifdef USE_SKINNING");
    L("	attribute vec4 skinIndex;");
    L("	attribute vec4 skinWeight;");
    L("#endif");
    L("\n");
    prefixVertex = L.join();
  }
  {
    Lines L;
    L(generatePrecision(p));
    L("#define SHADER_TYPE " + p.shaderType);
    L("#define SHADER_NAME " + p.shaderName);
    L(customDefines);
    L(p.useFog && p.fog, "#define USE_FOG");
    L(p.useFog && p.fogExp2, "#define FOG_EXP2");
    L(p.alphaToCoverage, "#define ALPHA_TO_COVERAGE");
    L(p.map, "#define USE_MAP");
    L(p.matcap, "#define USE_MATCAP");
    L(p.envMap, "#define USE_ENVMAP");
    L(p.envMap, std::string("#define ") + envMapTypeDefine);
    L(p.envMap, std::string("#define ") + envMapModeDefine);
    L(p.envMap, std::string("#define ") + envMapBlendingDefine);
    L(cubeUV.has_value(), std::string("#define CUBEUV_TEXEL_WIDTH ") + js_number(cubeUV->texelWidth));
    L(cubeUV.has_value(), std::string("#define CUBEUV_TEXEL_HEIGHT ") + js_number(cubeUV->texelHeight));
    L(cubeUV.has_value(), std::string("#define CUBEUV_MAX_MIP ") + js_number(cubeUV->maxMip) + ".0");
    L(p.lightMap, "#define USE_LIGHTMAP");
    L(p.aoMap, "#define USE_AOMAP");
    L(p.bumpMap, "#define USE_BUMPMAP");
    L(p.normalMap, "#define USE_NORMALMAP");
    L(p.normalMapObjectSpace, "#define USE_NORMALMAP_OBJECTSPACE");
    L(p.normalMapTangentSpace, "#define USE_NORMALMAP_TANGENTSPACE");
    L(p.emissiveMap, "#define USE_EMISSIVEMAP");
    L(p.anisotropy, "#define USE_ANISOTROPY");
    L(p.anisotropyMap, "#define USE_ANISOTROPYMAP");
    L(p.clearcoat, "#define USE_CLEARCOAT");
    L(p.clearcoatMap, "#define USE_CLEARCOATMAP");
    L(p.clearcoatRoughnessMap, "#define USE_CLEARCOAT_ROUGHNESSMAP");
    L(p.clearcoatNormalMap, "#define USE_CLEARCOAT_NORMALMAP");
    L(p.dispersion, "#define USE_DISPERSION");
    L(p.iridescence, "#define USE_IRIDESCENCE");
    L(p.iridescenceMap, "#define USE_IRIDESCENCEMAP");
    L(p.iridescenceThicknessMap, "#define USE_IRIDESCENCE_THICKNESSMAP");
    L(p.specularMap, "#define USE_SPECULARMAP");
    L(p.specularColorMap, "#define USE_SPECULAR_COLORMAP");
    L(p.specularIntensityMap, "#define USE_SPECULAR_INTENSITYMAP");
    L(p.roughnessMap, "#define USE_ROUGHNESSMAP");
    L(p.metalnessMap, "#define USE_METALNESSMAP");
    L(p.alphaMap, "#define USE_ALPHAMAP");
    L(p.alphaTest, "#define USE_ALPHATEST");
    L(p.alphaHash, "#define USE_ALPHAHASH");
    L(p.sheen, "#define USE_SHEEN");
    L(p.sheenColorMap, "#define USE_SHEEN_COLORMAP");
    L(p.sheenRoughnessMap, "#define USE_SHEEN_ROUGHNESSMAP");
    L(p.transmission, "#define USE_TRANSMISSION");
    L(p.transmissionMap, "#define USE_TRANSMISSIONMAP");
    L(p.thicknessMap, "#define USE_THICKNESSMAP");
    L(p.vertexTangents && p.flatShading==false, "#define USE_TANGENT");
    L(p.vertexColors || p.instancingColor || p.batchingColor, "#define USE_COLOR");
    L(p.vertexAlphas, "#define USE_COLOR_ALPHA");
    L(p.vertexUv1s, "#define USE_UV1");
    L(p.vertexUv2s, "#define USE_UV2");
    L(p.vertexUv3s, "#define USE_UV3");
    L(p.pointsUvs, "#define USE_POINTS_UV");
    L(p.gradientMap, "#define USE_GRADIENTMAP");
    L(p.flatShading, "#define FLAT_SHADED");
    L(p.doubleSided, "#define DOUBLE_SIDED");
    L(p.flipSided, "#define FLIP_SIDED");
    L(p.shadowMapEnabled, "#define USE_SHADOWMAP");
    L(p.shadowMapEnabled, std::string("#define ") + shadowMapTypeDefine);
    L(p.premultipliedAlpha, "#define PREMULTIPLIED_ALPHA");
    L(p.numLightProbes > 0, "#define USE_LIGHT_PROBES");
    L(p.decodeVideoTexture, "#define DECODE_VIDEO_TEXTURE");
    L(p.decodeVideoTextureEmissive, "#define DECODE_VIDEO_TEXTURE_EMISSIVE");
    L(p.logarithmicDepthBuffer, "#define USE_LOGARITHMIC_DEPTH_BUFFER");
    L(p.reversedDepthBuffer, "#define USE_REVERSED_DEPTH_BUFFER");
    L("uniform mat4 viewMatrix;");
    L("uniform vec3 cameraPosition;");
    L("uniform bool isOrthographic;");
    L(p.toneMapping != "none", "#define TONE_MAPPING");
    L(p.toneMapping != "none", std::string(shader_prefix_chunk("tonemapping_pars_fragment")));
    L(p.toneMapping != "none", getToneMappingFunction("toneMapping", p.toneMapping));
    L(p.dithering, "#define DITHERING");
    L(p.opaque, "#define OPAQUE");
    L(std::string(shader_prefix_chunk("colorspace_pars_fragment")));
    L(getTexelEncodingFunction("linearToOutputTexel", p.outputColorSpace));
    L(getLuminanceFunction());
    L(p.useDepthPacking, std::string("#define DEPTH_PACKING ") + std::to_string(p.depthPacking));
    L("\n");
    prefixFragment = L.join();
  }
  std::string vertexShader = replaceClippingPlaneNums(replaceLightNums(resolveIncludes(p.vertexShader), p), p);
  std::string fragmentShader = replaceClippingPlaneNums(replaceLightNums(resolveIncludes(p.fragmentShader), p), p);
  vertexShader = unrollLoops(vertexShader);
  fragmentShader = unrollLoops(fragmentShader);

  // GLSL 3.0 conversion for built-in materials and custom ones
  const std::string versionString = "#version 300 es\n";
  prefixVertex = customVertexExtensions + "\n#define attribute in\n#define varying out\n#define texture2D texture\n" + prefixVertex;
  const bool own300 = p.glslVersion && *p.glslVersion == "300 es";
  prefixFragment = std::string("#define varying in\n") + (own300 ? "" : "layout(location = 0) out highp vec4 pc_fragColor;") + "\n" + (own300 ? "" : "#define gl_FragColor pc_fragColor") + "\n#define gl_FragDepthEXT gl_FragDepth\n#define texture2D texture\n#define textureCube texture\n#define texture2DProj textureProj\n#define texture2DLodEXT textureLod\n#define texture2DProjLodEXT textureProjLod\n#define textureCubeLodEXT textureLod\n#define texture2DGradEXT textureGrad\n#define texture2DProjGradEXT textureProjGrad\n#define textureCubeGradEXT textureGrad\n" + prefixFragment;
  return ProgramText{versionString + prefixVertex + vertexShader, versionString + prefixFragment + fragmentShader, prefixVertex, prefixFragment};
}

BuiltShader build_shader(const Material& material, const Node& object, const ShaderArgs& args, ShaderCache* custom) {
  BuiltShader out;
  out.parameters = program_parameters(material, object, args, custom);
  out.cacheKey = program_cache_key(out.parameters, args.outputColorSpace);
  out.text = program_text(out.parameters);
  return out;
}

std::map<std::string, int> banned_builtins(std::string_view s) {
  // Pixels level 1: the maths built-ins (own maths instead), the card's derivatives, and sampling, whose filtering and anisotropy are the card's.
  static const std::set<std::string, std::less<>> names{"sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "pow", "exp", "log", "exp2", "log2", "sqrt", "inversesqrt", "dFdx", "dFdy", "fwidth", "texture", "texture2D", "textureCube", "textureLod", "textureGrad", "textureProj", "textureProjLod", "textureProjGrad", "textureOffset", "texelFetch", "texture2DLodEXT", "textureCubeLodEXT", "texture2DGradEXT", "textureCubeGradEXT", "texture2DProj", "texture2DProjLodEXT", "texture2DProjGradEXT"};
  std::map<std::string, int> out;
  const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
  for (std::size_t i = 0; i < s.size();) {
    if (s.substr(i, 2) == "//") {
      const std::size_t e = s.find('\n', i);
      i = e == std::string_view::npos ? s.size() : e;
    } else if (s.substr(i, 2) == "/*") {
      const std::size_t e = s.find("*/", i + 2);
      i = e == std::string_view::npos ? s.size() : e + 2;
    } else if (word(s[i])) {
      std::size_t j = i;
      while (j < s.size() && word(s[j])) j++;
      const std::string_view name = s.substr(i, j - i);
      std::size_t k = j;
      while (k < s.size() && (s[k] == ' ' || s[k] == '\t')) k++;
      if (k < s.size() && s[k] == '(' && names.count(name) != 0) out[std::string(name)]++;
      i = j;
    } else {
      i++;
    }
  }
  return out;
}
std::map<std::string, int> program_banned(std::string_view program) {
  std::map<std::string, int> out = banned_builtins(resolveIncludes(shader_vertex_text(program)));
  for (const auto& [name, count] : banned_builtins(resolveIncludes(shader_fragment_text(program)))) out[name] += count;
  return out;
}

double painterSortStable(const RenderItem& a, const RenderItem& b) {
  if (a.groupOrder != b.groupOrder) return a.groupOrder - b.groupOrder;
  if (a.renderOrder != b.renderOrder) return a.renderOrder - b.renderOrder;
  if (a.materialId != b.materialId) return a.materialId - b.materialId;
  if (a.z != b.z) return a.z - b.z;
  return a.id - b.id;
}
double reversePainterSortStable(const RenderItem& a, const RenderItem& b) {
  if (a.groupOrder != b.groupOrder) return a.groupOrder - b.groupOrder;
  if (a.renderOrder != b.renderOrder) return a.renderOrder - b.renderOrder;
  if (a.z != b.z) return b.z - a.z;
  return a.id - b.id;
}
void sort_opaque(std::vector<RenderItem>& items) { std::stable_sort(items.begin(), items.end(), [](const RenderItem& a, const RenderItem& b) { return painterSortStable(a, b) < 0; }); }
void sort_transparent(std::vector<RenderItem>& items) { std::stable_sort(items.begin(), items.end(), [](const RenderItem& a, const RenderItem& b) { return reversePainterSortStable(a, b) < 0; }); }

namespace {
int nextVersion = 0;
}  // namespace

void LightsState::setup(std::vector<NodePtr>& lights) {
  double r = 0, g = 0, b = 0;
  for (Vector3& p : probe) p.set(0, 0, 0);
  int directionalLength = 0, hemiLength = 0, numDirectionalShadows = 0;
  const auto rank = [](const NodePtr& light) { return light->castShadow ? 2 : 0; };
  std::stable_sort(lights.begin(), lights.end(), [&](const NodePtr& lightA, const NodePtr& lightB) { return rank(lightB) - rank(lightA) < 0; });
  std::vector<DirectionalUniforms> dir;
  std::vector<HemisphereUniforms> hemis;
  std::vector<ShadowUniforms> shadows;
  std::vector<TexturePtr> shadowMaps;
  std::vector<Matrix4> shadowMatrices;
  for (const NodePtr& node : lights) {
    const auto* light = dynamic_cast<const Light*>(node.get());
    if (dynamic_cast<const AmbientLight*>(light) != nullptr) {
      r += light->color.r * light->intensity;
      g += light->color.g * light->intensity;
      b += light->color.b * light->intensity;
    } else if (const auto* sun = dynamic_cast<const SunLight*>(light)) {
      DirectionalUniforms uniforms;
      uniforms.color.copy(sun->color).multiplyScalar(sun->intensity);
      if (sun->castShadow) {
        const LightShadow& shadow = *sun->shadow;
        ShadowUniforms su;
        su.shadowIntensity = shadow.intensity;
        su.shadowBias = shadow.bias;
        su.shadowNormalBias = shadow.normalBias;
        su.shadowRadius = shadow.radius;
        su.shadowMapSize = shadow.mapSize;
        shadows.push_back(su);
        shadowMaps.push_back(shadow.map != nullptr ? shadow.map->texture() : nullptr);
        shadowMatrices.push_back(shadow.matrix);
        numDirectionalShadows++;
      }
      dir.push_back(uniforms);
      directionalLength++;
    } else if (const auto* sky = dynamic_cast<const SkyLight*>(light)) {
      HemisphereUniforms uniforms;
      uniforms.skyColor.copy(sky->color).multiplyScalar(sky->intensity);
      uniforms.groundColor.copy(sky->groundColor).multiplyScalar(sky->intensity);
      hemis.push_back(uniforms);
      hemiLength++;
    }
  }
  ambient[0] = r;
  ambient[1] = g;
  ambient[2] = b;
  directional = std::move(dir);
  hemi = std::move(hemis);
  directionalShadow = std::move(shadows);
  directionalShadowMap = std::move(shadowMaps);
  directionalShadowMatrix = std::move(shadowMatrices);
  if (hash.directionalLength != directionalLength || hash.pointLength != 0 || hash.spotLength != 0 || hash.rectAreaLength != 0 || hash.hemiLength != hemiLength || hash.numDirectionalShadows != numDirectionalShadows || hash.numPointShadows != 0 || hash.numSpotShadows != 0 || hash.numSpotMaps != 0 || hash.numLightProbes != 0) {
    hash = LightsHash{directionalLength, 0, 0, 0, hemiLength, numDirectionalShadows, 0, 0, 0, 0};
    version = nextVersion++;
  }
}
void LightsState::setupView(const std::vector<NodePtr>& lights, const Camera& camera) {
  std::size_t directionalLength = 0, hemiLength = 0;
  Vector3 vector3;
  const Matrix4& viewMatrix = camera.matrixWorldInverse;
  for (const NodePtr& node : lights) {
    if (const auto* sun = dynamic_cast<const SunLight*>(node.get())) {
      Vector3& direction = directional[directionalLength].direction;
      direction.setFromMatrixPosition(sun->matrixWorld);
      vector3.setFromMatrixPosition(sun->target->matrixWorld);
      direction.sub(vector3);
      direction.transformDirection(viewMatrix);
      directionalLength++;
    } else if (dynamic_cast<const SkyLight*>(node.get()) != nullptr) {
      Vector3& direction = hemi[hemiLength].direction;
      direction.setFromMatrixPosition(node->matrixWorld);
      direction.transformDirection(viewMatrix);
      hemiLength++;
    }
  }
}

void parse_uniform(std::string_view path, UniformNode& root) {
  // (r180's /(\w+)(\])?(\[|\.)?/g, walked along the name)
  UniformNode* container = &root;
  std::size_t at = 0;
  const auto word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
  for (;;) {
    while (!word(path[at])) at++;
    std::size_t end = at;
    while (end < path.size() && word(path[end])) end++;
    std::string id(path.substr(at, end - at));
    const bool idIsIndex = end < path.size() && path[end] == ']';
    if (idIsIndex) end++;
    char subscript = 0;
    if (end < path.size() && (path[end] == '[' || path[end] == '.')) subscript = path[end++];
    if (subscript == 0 || (subscript == '[' && end + 2 == path.size())) {
      UniformNode leaf;
      leaf.kind = subscript == 0 ? UniformNode::Kind::single : UniformNode::Kind::pure_array;
      leaf.id = id;
      leaf.idIsIndex = idIsIndex;
      container->seq.push_back(std::move(leaf));
      return;
    }
    UniformNode* next = nullptr;
    for (UniformNode& n : container->seq) if (n.id == id) next = &n;
    if (next == nullptr) {
      UniformNode inner;
      inner.kind = UniformNode::Kind::structured;
      inner.id = id;
      inner.idIsIndex = idIsIndex;
      container->seq.push_back(std::move(inner));
      next = &container->seq.back();
    }
    container = next;
    at = end;
  }
}

}  // namespace keel::lit
