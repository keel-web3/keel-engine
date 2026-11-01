// packages/lit's shaders and the pure logic of src/gl: vectors/tools/lit-shader-ops.ts, op for op. The TS side runs the real assembly
// against a stand-in for WebGL and digests what gl.shaderSource is handed; here one shader builds alone from a material and args.
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "keel/lit_shader.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::lit;
using R = Draw;

std::string hex(std::string_view text) { return sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size())); }
std::string LOG;
std::string text_of(const std::string& v) { return v; }
std::string text_of(const char* v) { return v; }
std::string text_of(double x) { return js_number(x); }
std::string text_of(int x) { return std::to_string(x); }
template <class... T>
void say(T... v) {
  std::string line;
  bool first = true;
  ((line += (first ? "" : " ") + text_of(v), first = false), ...);
  LOG += line + "\n";
}

template <class T>
T pick(R& r, const std::vector<T>& list) { return list[static_cast<std::size_t>(std::floor(r() * static_cast<double>(list.size())))]; }
bool chance(R& r, double p = 0.5) { return r() < p; }
int whole(R& r, int n) { return static_cast<int>(std::floor(r() * n)); }

MaterialPtr make_material(int kind) {
  switch (kind) {
    case 0: return std::make_shared<FlatMaterial>();
    case 1: return std::make_shared<LitMaterial>();
    case 2: return std::make_shared<ToonMaterial>();
    case 3: return std::make_shared<BillboardMaterial>();
    case 4: return std::make_shared<DepthMaterial>();
    case 5: return std::make_shared<DistanceMaterial>();
    default: return std::make_shared<CustomMaterial>();
  }
}
std::vector<std::string> text_list(std::initializer_list<const char*> v) { return std::vector<std::string>(v.begin(), v.end()); }
AttributePtr attr(int n, int size) { return std::make_shared<Attribute>(TypedArray(ArrayKind::f32, n), size); }

struct Drawn {
  int kind;
  ShaderArgs args;
  MaterialPtr material;
  NodePtr object;
};

Drawn draw(R& r) {
  Drawn d;
  d.kind = whole(r, 7);
  MaterialPtr material = make_material(d.kind);
  const std::optional<std::string> own = pick(r, std::vector<std::optional<std::string>>{std::nullopt, std::nullopt, "highp", "mediump", "lowp"});
  Values values;
  for (const char* name : {"map", "aoMap", "lightMap", "bumpMap", "normalMap", "displacementMap", "emissiveMap", "metalnessMap", "roughnessMap", "specularMap", "gradientMap", "alphaMap"}) {
    const bool on = chance(r, 0.3);
    const int channel = whole(r, 4);
    if (on) {
      auto t = std::make_shared<Texture>();
      t->channel = channel;
      values.emplace_back(name, TexturePtr(t));
    }
  }
  const int envKind = whole(r, 4), mips = 4 + whole(r, 6);
  if (envKind > 0 && d.kind <= 1) {
    auto image = std::make_shared<TextureImage>();
    image->width = 16;
    image->height = std::ldexp(1.0, mips);
    auto t = std::make_shared<Texture>(image);
    t->mapping = envKind == 1 ? "uv" : envKind == 2 ? "cube-uv-reflection" : d.kind == 0 ? "cube-reflection" : "cube-uv-reflection";
    values.emplace_back("envMap", TexturePtr(t));
  }
  values.emplace_back("alphaTest", chance(r) ? 0.0 : 0.5);
  for (const char* f : {"alphaHash", "vertexColors", "transparent", "dithering", "premultipliedAlpha", "alphaToCoverage", "flatShading", "wireframe", "sizeAttenuation", "fog"}) {
    const bool on = chance(r);
    values.emplace_back(f, on);
  }
  values.emplace_back("toneMapped", chance(r, 0.8));
  values.emplace_back("side", pick(r, text_list({"front", "back", "both"})));
  values.emplace_back("blending", pick(r, text_list({"normal", "additive"})));
  values.emplace_back("normalMapType", pick(r, text_list({"tangent", "object"})));
  values.emplace_back("combine", pick(r, text_list({"multiply", "mix", "add"})));
  values.emplace_back("depthPacking", pick(r, text_list({"basic", "rgba"})));
  values.emplace_back("name", pick(r, text_list({"", "wood", "bark"})));
  material->setValues(values);
  material->precision = own;
  const std::optional<std::string> version = pick(r, std::vector<std::optional<std::string>>{std::nullopt, std::nullopt, "300 es"});
  const bool clipExt = chance(r), multiExt = chance(r), bare = chance(r);
  if (auto* c = dynamic_cast<CustomMaterial*>(material.get())) {
    c->vertexShader = "#include <common>\nvoid main() { gl_Position = vec4( position, NUM_DIR_LIGHTS ); }\n";
    c->fragmentShader = "#pragma unroll_loop_start\nfor ( int i = 0; i < 3; i ++ ) {\n  x[ i ] += UNROLLED_LOOP_INDEX;\n}\n#pragma unroll_loop_end\nvoid main() { gl_FragColor = vec4( NUM_HEMI_LIGHTS ); }\n";
    if (!bare) c->defines = {{"ALPHA", "1"}, {"BETA", "two"}};
    c->glslVersion = version;
    c->clipCullDistance = clipExt;
    c->multiDraw = multiExt;
  }
  auto g = std::make_shared<Geometry>();
  g->setAttribute("position", attr(9, 3));
  const bool tangent = chance(r);
  const int colors = whole(r, 3);
  const bool morphP = chance(r, 0.3), morphN = chance(r, 0.2), morphC = chance(r, 0.1);
  const int objectKind = whole(r, 3);
  if (tangent) g->setAttribute("tangent", attr(12, 4));
  if (colors > 0) g->setAttribute("color", attr(colors == 1 ? 9 : 12, colors == 1 ? 3 : 4));
  if (morphP) g->setMorphAttribute("position", {attr(9, 3)});
  if (morphN) g->setMorphAttribute("normal", {attr(9, 3), attr(9, 3)});
  if (morphC) g->setMorphAttribute("color", {attr(9, 3)});
  if (d.kind == 3) {
    d.object = std::make_shared<Billboard>(std::dynamic_pointer_cast<BillboardMaterial>(material));
  } else if (objectKind == 0) {
    d.object = std::make_shared<Mesh>(g, material);
  } else {
    auto i = std::make_shared<Instances>(g, material, 2);
    if (objectKind == 2) i->setColorAt(0, Color(1, 0, 0));
    d.object = i;
  }
  ShaderArgs& a = d.args;
  a.precision = pick(r, text_list({"highp", "mediump"}));
  a.maxPrecision = pick(r, text_list({"highp", "mediump", "lowp"}));
  a.supportsVertexTextures = chance(r, 0.8);
  a.logarithmicDepthBuffer = chance(r, 0.2);
  a.reversedDepthBuffer = chance(r, 0.2);
  a.toRenderTarget = chance(r, 0.2);
  a.outputColorSpace = pick(r, std::vector<ColorSpace>{ColorSpace::srgb, ColorSpace::linear});
  a.toneMapping = pick(r, text_list({"none", "linear", "reinhard", "cineon", "aces-filmic", "agx", "neutral", "custom"}));
  const int fog = whole(r, 3);
  a.fog = fog != 0;
  a.fogExp2 = fog == 2;
  a.numDirLights = whole(r, 4);
  a.numHemiLights = whole(r, 3);
  a.numClippingPlanes = whole(r, 4);
  a.shadowMapEnabled = chance(r);
  a.shadowMapType = pick(r, text_list({"basic", "pcf", "pcf-soft", "vsm"}));
  a.clipCullDistanceExtension = chance(r);
  a.multiDrawExtension = chance(r);
  a.numDirLightShadows = whole(r, a.numDirLights + 1);
  a.numClipIntersection = whole(r, a.numClippingPlanes + 1);
  a.customProgramCacheKey = "own";
  d.material = material;
  return d;
}

void say_uniforms(const std::string& name) {
  for (const auto& [k, u] : shader_uniforms(name)) {
    std::string line = k + " ";
    const auto nums = [&](std::span<const double> v) { for (const double x : v) line += js_number(x) + " "; };
    std::visit([&](const auto& v) {
      using T = std::decay_t<decltype(v)>;
      if constexpr (std::is_same_v<T, std::monostate>) line += "null ";
      else if constexpr (std::is_same_v<T, double>) line += js_number(v) + " ";
      else if constexpr (std::is_same_v<T, Color>) { const double c[] = {v.r, v.g, v.b}; nums(c); }
      else if constexpr (std::is_same_v<T, Vector2>) { const double c[] = {v.x, v.y}; nums(c); }
      else if constexpr (std::is_same_v<T, Vector3>) { const double c[] = {v.x, v.y, v.z}; nums(c); }
      else if constexpr (std::is_same_v<T, Matrix3> || std::is_same_v<T, Matrix4>) nums(v.elements);
      else if constexpr (std::is_same_v<T, std::vector<double>>) line += "list ";
    }, u.value);
    LOG += line + u.properties + "\n";
  }
}

void tree(const UniformNode& n, int depth) {
  for (const UniformNode& u : n.seq) {
    say(depth, u.id, u.idIsIndex ? "index" : "name", u.kind == UniformNode::Kind::structured ? "structured" : u.kind == UniformNode::Kind::pure_array ? "array" : "single");
    if (u.kind == UniformNode::Kind::structured) tree(u, depth + 1);
  }
}

std::map<std::string, std::function<void(R&)>> sweeps() {
  std::map<std::string, std::function<void(R&)>> table;
  table["lit.shader.build"] = [](R& r) {
    const Drawn d = draw(r);
    ShaderCache custom;
    const BuiltShader b = build_shader(*d.material, *d.object, d.args, &custom);
    say(d.kind, hex(b.text.vertex), hex(b.text.fragment), hex(b.cacheKey));
  };
  table["lit.shader.order"] = [](R& r) {
    std::vector<RenderItem> items;
    for (int id = 0; id < 12; id += 1) {
      const int groupOrder = whole(r, 2), renderOrder = whole(r, 3), m = whole(r, 3), z = whole(r, 4);
      items.push_back(RenderItem{id, m, static_cast<double>(groupOrder), static_cast<double>(renderOrder), static_cast<double>(z)});
    }
    for (int pass = 0; pass < 2; pass += 1) {
      std::vector<RenderItem> sorted = items;
      if (pass == 0) sort_opaque(sorted); else sort_transparent(sorted);
      std::string line;
      for (std::size_t i = 0; i < sorted.size(); i += 1) line += (i != 0 ? " " : "") + std::to_string(sorted[i].id);
      LOG += line + "\n";
    }
  };
  table["lit.shader.lights"] = [](R& r) {
    LightsState t;
    std::vector<NodePtr> nodes;
    const int n = 1 + whole(r, 6);
    for (int i = 0; i < n; i += 1) {
      const int k = whole(r, 3);
      const double a = r();
      const bool cast = chance(r);
      const double x = r(), y = r(), z = r();
      NodePtr node;
      if (k == 0) node = std::make_shared<AmbientLight>(Color(static_cast<double>(0x336699)), a);
      else if (k == 1) node = std::make_shared<SkyLight>(Color(static_cast<double>(0xff0000)), Color(static_cast<double>(0x00ff00)), a);
      else node = std::make_shared<SunLight>(Color(static_cast<double>(0xabcdef)), a);
      node->castShadow = cast;
      node->position.set(x, y, z);
      node->updateMatrixWorld();
      if (auto* sun = dynamic_cast<SunLight*>(node.get())) {
        sun->shadow->bias = a;
        sun->shadow->mapSize.set(256, 128);
        sun->target->updateMatrixWorld();
      }
      nodes.push_back(node);
    }
    PerspectiveCamera cam;
    { const double x = r(), y = r(), z = r(); cam.position.set(x, y, z); }
    cam.updateMatrixWorld();
    t.setup(nodes);
    t.setupView(nodes, cam);
    say(t.version, t.ambient[0], t.ambient[1], t.ambient[2]);
    const LightsHash& h = t.hash;
    say(h.directionalLength, h.pointLength, h.spotLength, h.rectAreaLength, h.hemiLength, h.numDirectionalShadows, h.numPointShadows, h.numSpotShadows, h.numSpotMaps, h.numLightProbes);
    for (const auto& d : t.directional) say(d.direction.x, d.direction.y, d.direction.z, d.color.r, d.color.g, d.color.b);
    for (const auto& d : t.hemi) say(d.direction.x, d.direction.y, d.direction.z, d.skyColor.r, d.groundColor.g);
    for (const auto& d : t.directionalShadow) say(d.shadowIntensity, d.shadowBias, d.shadowNormalBias, d.shadowRadius, d.shadowMapSize.x, d.shadowMapSize.y);
  };
  return table;
}

}  // namespace

void add_lit_shader_ops(Table& table) {
  for (const auto& [name, fn] : sweeps()) {
    table[name] = [fn = fn](const Tokens& in) {
      Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
      LOG.clear();
      reseedRandom(static_cast<double>(u(in.at(0))));
      for (unsigned long long i = 0; i < u(in.at(1)); ++i) fn(r);
      return Tokens{s(hex(LOG))};
    };
  }
  table["lit.shader.chunk"] = [](const Tokens& in) { return Tokens{s(hex(shader_chunk(s_of(in.at(0)))))}; };
  table["lit.shader.prefix"] = [](const Tokens& in) { return Tokens{s(hex(shader_prefix_chunk(s_of(in.at(0)))))}; };
  table["lit.shader.program"] = [](const Tokens& in) { return Tokens{s(hex(shader_vertex_text(s_of(in.at(0))))), s(hex(shader_fragment_text(s_of(in.at(0)))))}; };
  table["lit.shader.uniforms"] = [](const Tokens& in) {
    LOG.clear();
    say_uniforms(s_of(in.at(0)));
    return Tokens{s(hex(LOG))};
  };
  table["lit.shader.banned"] = [](const Tokens& in) {
    std::string out;
    for (const auto& [name, count] : program_banned(s_of(in.at(0)))) out += (out.empty() ? "" : " ") + name + ":" + std::to_string(count);
    return Tokens{s(out)};
  };
  table["lit.shader.tree"] = [](const Tokens&) {
    UniformNode root;
    for (const char* name : {"diffuse", "uvs[0]", "directionalLights[0].direction", "directionalLights[0].color", "directionalLights[1].direction", "directionalLights[1].color", "hemi[0].sky[0]", "hemi[0].sky[1]", "hemi[1].a.b", "m[2][3]", "bones[0]"}) parse_uniform(name, root);
    LOG.clear();
    tree(root, 0);
    return Tokens{s(hex(LOG))};
  };
}

}  // namespace keel::vectors
