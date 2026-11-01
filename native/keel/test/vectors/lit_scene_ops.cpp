// packages/lit's textures, materials and scene: vectors/tools/lit-scene-ops.ts, op for op. A dump reads every field under its TS name,
// so a default or a field the port lost changes the digest; the two files carry the same list.
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/lit_scene.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

using namespace keel::lit;
using R = Draw;

std::vector<double> OUT;
void put(double x) { OUT.push_back(std::isnan(x) ? std::numeric_limits<double>::quiet_NaN() : x); }
template <class... T>
void puts(T... v) { (put(static_cast<double>(v)), ...); }
std::string digest() { return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(OUT.data()), OUT.size() * sizeof(double)))); }
void PS(std::string_view t) { for (const char c : t) put(static_cast<unsigned char>(c)); }
void P2(const Vector2& v) { puts(v.x, v.y); }
void P3(const Vector3& v) { puts(v.x, v.y, v.z); }
void PC(const Color& c) { puts(c.r, c.g, c.b); }
void PM(const Matrix4& m) { for (const double x : m.elements) put(x); }
void PM(const Matrix3& m) { for (const double x : m.elements) put(x); }
double sc(R& r) { return (r() - 0.5) * 8; }
template <class T>
T pick(R& r, const std::vector<T>& list) { return list[static_cast<std::size_t>(std::floor(r() * static_cast<double>(list.size())))]; }
Vector2 v2(R& r) { const double x = sc(r), y = sc(r); return Vector2(x, y); }
Vector3 v3(R& r) { const double x = sc(r), y = sc(r), z = sc(r); return Vector3(x, y, z); }
Quaternion qu(R& r) { const double x = sc(r), y = sc(r), z = sc(r), w = sc(r); Quaternion q(x, y, z, w); q.normalize(); return q; }
Matrix4 m4(R& r) { const Vector3 p = v3(r); const Quaternion q = qu(r); const Vector3 o = v3(r); Matrix4 m; m.compose(p, q, o); return m; }

void dump(FieldMap fields) {
  for (const auto& [key, ref] : fields) {
    PS(key);
    std::visit([](auto* v) {
      using T = std::remove_pointer_t<decltype(v)>;
      if constexpr (std::is_same_v<T, double>) put(*v);
      else if constexpr (std::is_same_v<T, bool>) put(*v ? 1 : 0);
      else if constexpr (std::is_same_v<T, std::string>) PS(*v);
      else if constexpr (std::is_same_v<T, OptionalText>) { if (*v) PS(**v); else put(-1); }
      else if constexpr (std::is_same_v<T, Color>) PC(*v);
      else if constexpr (std::is_same_v<T, Vector2>) P2(*v);
      else if constexpr (std::is_same_v<T, Euler>) { puts(v->x(), v->y(), v->z()); PS(name_of(v->order())); }
      else if constexpr (std::is_same_v<T, Matrix3>) PM(*v);
      else { if (*v) PS((*v)->name); else put(-1); }
    }, ref);
  }
}
void PT(Texture& t) {
  dump(t.fields());
  PS(t.uuid); PS(t.source->uuid); PS(name_of(t.colorSpace));
  puts(t.width(), t.height(), t.depth(), t.version, t.source->version, t.pmremVersion, t.isArrayTexture ? 1 : 0, t.isRenderTargetTexture ? 1 : 0);
}
void PMAT(Material& m) {
  dump(m.fields()); PS(m.type); PS(m.uuid); puts(m.version, m.alphaTest());
}

const std::vector<std::string> WRAPS{"repeat", "clamp", "mirror"};
const std::vector<std::string> FILTERS{"nearest", "linear", "linear-mipmap-linear"};
TexturePtr texture(R& r) {
  auto t = std::make_shared<Texture>(nullptr);
  const Vector2 a = v2(r), b = v2(r), c = v2(r);
  const double rot = sc(r);
  const std::string wrapS = pick(r, WRAPS), wrapT = pick(r, WRAPS);
  const bool flip = r() < 0.5;
  t->setValues({{"name", std::string("tex")}, {"wrapS", wrapS}, {"wrapT", wrapT}, {"flipY", flip}, {"offset", a}, {"repeat", b}, {"center", c}, {"rotation", rot}, {"nothing", 1.0}});
  return t;
}

const std::vector<double> COLORS{0xff0000, 0x336699, 0x000000, 0xabcdef};
void settings(R& r, Material& target) {
  const double color = pick(r, COLORS), opacity = r(), alphaTest = r() < 0.5 ? 0 : r();
  const std::string side = pick(r, std::vector<std::string>{"front", "back", "double"});
  const bool wire = r() < 0.5;
  TexturePtr map = texture(r);
  FieldValue shadow = r() < 0.5 ? FieldValue(nullptr) : FieldValue(std::string("back"));
  target.setValues({{"opacity", opacity}, {"alphaTest", alphaTest}, {"side", side}, {"transparent", wire}, {"shadowSide", shadow}, {"color", color}, {"map", map}, {"wireframe", wire}, {"nothing", 2.0}});
}
std::vector<std::function<MaterialPtr()>> materials() {
  return {[] { return std::make_shared<FlatMaterial>(); }, [] { return std::make_shared<LitMaterial>(); }, [] { return std::make_shared<ToonMaterial>(); }, [] { return std::make_shared<BillboardMaterial>(); }, [] { return std::make_shared<DepthMaterial>(); }, [] { return std::make_shared<DistanceMaterial>(); }, [] { return std::make_shared<CustomMaterial>(); }};
}

void PN(const Node& n) { PS(n.type); PS(n.uuid); P3(n.position); PM(n.matrix); PM(n.matrixWorld); put(static_cast<double>(n.children.size())); }
void PCAM(const Camera& c) { PN(c); PM(c.projectionMatrix); PM(c.projectionMatrixInverse); PM(c.matrixWorldInverse); }

GeometryPtr morphing(R& r, bool relative) {
  auto g = std::make_shared<Geometry>();
  std::vector<double> base, m0, m1;
  for (int i = 0; i < 12; i += 1) { const double a = sc(r), b = sc(r), c = sc(r); base.push_back(a); m0.push_back(b); m1.push_back(c); }
  g->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, std::span<const double>(base)), 3));
  auto one = std::make_shared<Attribute>(TypedArray(ArrayKind::f32, std::span<const double>(m0)), 3);
  auto two = std::make_shared<Attribute>(TypedArray(ArrayKind::f32, std::span<const double>(m1)), 3);
  two->name = "second";
  g->setMorphAttribute("position", {one, two});
  g->morphTargetsRelative = relative;
  return g;
}
MaterialSlot flat() { return MaterialPtr(std::make_shared<FlatMaterial>()); }
template <class T>
std::shared_ptr<T> as(const NodePtr& n) { return std::dynamic_pointer_cast<T>(n); }

void texture_uniforms(R& r) {
  const double a = sc(r);
  auto plain = std::make_shared<Texture>();
  RenderTarget target(2, 2);
  Uniforms one{{"x", {a}}, {"c", {Color(static_cast<double>(0x336699))}}, {"t", {TexturePtr(plain)}}, {"rt", {target.texture()}}, {"n", {std::monostate{}}}, {"v", {Vector2(1, a)}}, {"list", {std::vector<double>{a, 2}}}};
  Uniforms two{{"x", {2 * a}}, {"m", {Matrix3()}}};
  const auto look = [](const Uniforms& u) {
    for (const auto& [k, entry] : u) {
      PS(k);
      std::visit([](const auto& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, double>) put(v);
        else if constexpr (std::is_same_v<T, std::monostate>) put(-1);
        else if constexpr (std::is_same_v<T, Color>) PC(v);
        else if constexpr (std::is_same_v<T, Vector2>) P2(v);
        else if constexpr (std::is_same_v<T, Matrix3>) PM(v);
        else if constexpr (std::is_same_v<T, TexturePtr>) PS(v->uuid);
        else if constexpr (std::is_same_v<T, std::vector<double>>) { for (const double x : v) put(x); }
      }, entry.value);
    }
  };
  look(cloneUniforms(one));
  puts(0, 0);
  look(mergeUniforms({one, two}));
}

std::map<std::string, std::function<void(R&)>> sweeps() {
  std::map<std::string, std::function<void(R&)>> table;
  table["lit.texture.transform"] = [](R& r) {
    TexturePtr t = texture(r);
    t->updateMatrix();
    PM(t->matrix);
    for (int i = 0; i < 8; i += 1) { Vector2 uv = v2(r); P2(t->transformUv(uv)); }
    t->mapping = "cube-reflection";
    Vector2 uv(3, -2);
    P2(t->transformUv(uv));
  };
  table["lit.texture.clone"] = [](R& r) {
    TexturePtr t = texture(r);
    PT(*t);
    TexturePtr c = t->clone();
    PT(*c);
    put(c->source == t->source ? 1 : 0);
    t->needsPMREMUpdate();
    t->needsUpdate();
    PT(*t); PT(*c);
    t->addUpdateRange(1, 2); put(static_cast<double>(t->updateRanges.size())); t->clearUpdateRanges(); put(static_cast<double>(t->updateRanges.size()));
  };
  table["lit.texture.data"] = [](R& r) {
    const double w = 1 + std::floor(r() * 4), h = 1 + std::floor(r() * 4);
    TextureOptions o = DataTexture::data_options();
    o.format = "red";
    o.type = "float";
    DataTexture t(TypedArray(ArrayKind::f32, static_cast<int>(w * h)), w, h, o);
    PT(t);
    TexturePtr c = t.clone();
    PT(*c);
    DataTexture n;
    PT(n);
    Vector3 size;
    P3(t.source->getSize(size));
    Texture empty;
    PT(empty);
    P3(empty.source->getSize(size));
    auto image = std::make_shared<TextureImage>();
    image->width = 5; image->height = 6; image->depth = 3;
    Texture sized(image);
    PT(sized);
    auto rect = std::make_shared<TextureImage>();
    rect->width = w; rect->height = h;
    CanvasTexture canvas(rect);
    PT(canvas);
    TexturePtr k = canvas.clone();
    PT(*k);
  };
  table["lit.texture.depth"] = [](R& r) {
    const double w = 1 + std::floor(r() * 64), h = 1 + std::floor(r() * 64), d = 1 + std::floor(r() * 3);
    DepthTexture t(w, h, DepthTexture::depth_options(), d);
    PT(t);
    t.compareFunction = "less";
    TexturePtr c = t.clone();
    PT(*c);
    puts(c->source == t.source ? 1 : 0, c->image() == t.image() ? 1 : 0);
    PS(*std::dynamic_pointer_cast<DepthTexture>(c)->compareFunction);
    int thrown = 0;
    TextureOptions bad = DepthTexture::depth_options();
    bad.format = "rgba";
    try { DepthTexture no(w, h, bad, 1); } catch (const std::invalid_argument&) { thrown = 1; }
    put(thrown);
  };
  table["lit.texture.target"] = [](R& r) {
    const double w = 1 + std::floor(r() * 64), h = 1 + std::floor(r() * 64);
    const int count = 1 + static_cast<int>(std::floor(r() * 3));
    const bool mips = r() < 0.5;
    const double d = r() < 0.5 ? 1 : 3;
    const bool withDepth = r() < 0.5;
    const std::string wrap = pick(r, WRAPS), mag = pick(r, FILTERS);
    RenderTargetOptions o;
    o.count = count; o.generateMipmaps = mips; o.depth = d; o.wrapS = wrap; o.magFilter = mag; o.samples = 2;
    if (withDepth) o.depthTexture = std::make_shared<DepthTexture>(w, h);
    auto t = std::make_shared<RenderTarget>(w, h, o);
    const auto look = [](RenderTarget& x) {
      puts(x.width, x.height, x.depth, x.textures.size(), x.depthBuffer ? 1 : 0, x.stencilBuffer ? 1 : 0, x.samples, x.multiview ? 1 : 0, x.depthTexture() ? 1 : 0, x.scissorTest ? 1 : 0);
      puts(x.viewport.x, x.viewport.y, x.viewport.z, x.viewport.w, x.scissor.z, x.scissor.w);
      for (const TexturePtr& i : x.textures) { PT(*i); put(i->renderTarget == &x ? 1 : 0); }
      if (x.depthTexture()) { PT(*x.depthTexture()); put(x.depthTexture()->renderTarget == &x ? 1 : 0); }
    };
    look(*t);
    int disposed = 0;
    t->addEventListener("dispose", std::make_shared<Listener::element_type>([&disposed](const EmitterEvent&) { disposed += 1; }));
    t->setSize(w, h, d);
    put(disposed);
    t->setSize(w + 1, h + 2, d + 1);
    put(disposed);
    look(*t);
    auto c = t->clone();
    look(*c);
    c->setSize(3, 4);
    puts(t->width, t->textures[0]->width(), c->textures[0]->width());
  };
  table["lit.texture.uniforms"] = texture_uniforms;
  table["lit.material.defaults"] = [](R&) { for (const auto& make : materials()) { MaterialPtr m = make(); PMAT(*m); } };
  table["lit.material.values"] = [](R& r) {
    for (const auto& make : materials()) {
      MaterialPtr m = make();
      settings(r, *m);
      PMAT(*m);
      MaterialPtr c = m->clone();
      PMAT(*c);
    }
  };
  table["lit.material.alphatest"] = [](R& r) {
    FlatMaterial m;
    for (int i = 0; i < 12; i += 1) { m.alphaTest(r() < 0.5 ? 0 : r()); puts(m.version, m.alphaTest()); }
    m.needsUpdate(); put(m.version);
    LitMaterial made({{"color", std::string("steelblue")}, {"roughness", 0.25}, {"emissive", 0x112233 * 1.0}, {"normalScale", Vector2(2, 3)}, {"envMapRotation", Euler(1, 2, 3, EulerOrder::ZYX)}});
    PMAT(made);
  };
  table["lit.material.custom"] = [](R& r) {
    CustomMaterial m({{"vertexShader", std::string("v")}, {"fragmentShader", std::string("f")}, {"fog", true}, {"lights", true}, {"wireframe", true}});
    const double a = sc(r);
    m.uniforms = {{"a", {a}}, {"c", {Color(1, 2, 3)}}};
    m.defines = {{"X", "1"}};
    PMAT(m);
    MaterialPtr c = m.clone();
    PMAT(*c);
    puts(std::get<double>(std::dynamic_pointer_cast<CustomMaterial>(c)->uniforms[0].second.value), 0);
    PS(CustomMaterial().vertexShader); PS(CustomMaterial().fragmentShader);
  };
  table["lit.scene.perspective"] = [](R& r) {
    const double fov = 20 + r() * 90, aspect = 0.5 + r() * 2, near = 0.1 + r(), far = near + 1 + r() * 900;
    auto c = std::make_shared<PerspectiveCamera>(fov, aspect, near, far);
    PCAM(*c);
    c->zoom = 0.5 + r();
    c->filmOffset = r() < 0.5 ? 0 : r();
    c->updateProjectionMatrix();
    PM(c->projectionMatrix);
    puts(c->getFocalLength(), c->getEffectiveFOV(), c->getFilmWidth(), c->getFilmHeight());
    Vector2 a, b;
    const double distance = 1 + r() * 10;
    c->getViewBounds(distance, a, b); P2(a); P2(b); P2(c->getViewSize(distance, a));
    c->setFocalLength(20 + r() * 80);
    put(c->fov); PM(c->projectionMatrix);
    c->setViewOffset(1920, 1080, 10, 20, 300 + r(), 200);
    PM(c->projectionMatrix);
    auto m = as<PerspectiveCamera>(c->clone());
    PCAM(*m); puts(m->fov, m->aspect, m->view->width);
    c->clearViewOffset();
    PM(c->projectionMatrix);
    c->position.copy(v3(r)); c->quaternion.copy(qu(r)); c->updateMatrixWorld();
    PM(c->matrixWorldInverse);
    Vector3 dir;
    P3(c->getWorldDirection(dir));
    c->updateWorldMatrix(false, false);
    PM(c->matrixWorldInverse);
  };
  table["lit.scene.ortho"] = [](R& r) {
    const double a = sc(r); const double b = a + 1 + r(); const double c = sc(r); const double d = c + 1 + r();
    auto o = std::make_shared<OrthoCamera>(a, b, d, c, 0.5, 100);
    PCAM(*o);
    o->zoom = 0.5 + r(); o->updateProjectionMatrix();
    PM(o->projectionMatrix);
    o->setViewOffset(800, 600, 1, 2, 100, 50 + r());
    PM(o->projectionMatrix);
    auto m = as<OrthoCamera>(o->clone());
    PCAM(*m); puts(m->left, m->right, m->top, m->bottom, m->near_, m->far_, m->zoom);
    o->clearViewOffset();
    PM(o->projectionMatrix);
    OrthoCamera webgpu(a, b, d, c);
    webgpu.coordinateSystem = CoordinateSystem::webgpu; webgpu.updateProjectionMatrix();
    PM(webgpu.projectionMatrix);
  };
  table["lit.scene.lights"] = [](R& r) {
    const double hex = pick(r, COLORS), i = r() * 3;
    auto a = std::make_shared<AmbientLight>(Color(hex), i);
    auto s = std::make_shared<SkyLight>(Color(hex), Color(static_cast<double>(0x00ff00)), i);
    auto l = std::make_shared<SunLight>(Color(hex), i);
    for (const Light* x : {static_cast<Light*>(a.get()), static_cast<Light*>(s.get()), static_cast<Light*>(l.get())}) { PN(*x); PC(x->color); put(x->intensity); }
    PC(s->groundColor);
    PC(AmbientLight().color); PC(SkyLight().groundColor);
    auto c = as<SkyLight>(s->clone()); PN(*c); PC(c->groundColor);
    l->position.copy(v3(r)); l->target->position.copy(v3(r)); l->updateMatrixWorld(); l->target->updateMatrixWorld();
    l->shadow->bias = r(); l->shadow->mapSize.set(1024, 2048); l->shadow->normalBias = r(); l->shadow->radius = 2; l->shadow->blurSamples = 4;
    l->updateShadow();
    PM(l->shadow->matrix); PCAM(*l->shadow->camera);
    for (const Plane& p : l->shadow->getFrustum().planes) { P3(p.normal); put(p.constant); }
    put(l->shadow->getViewportCount()); P2(l->shadow->getFrameExtents());
    auto k = as<SunLight>(l->clone());
    PN(*k); PS(k->target->uuid); P3(k->target->position);
    puts(k->shadow->bias, k->shadow->normalBias, k->shadow->radius, k->shadow->blurSamples, k->shadow->autoUpdate ? 1 : 0); P2(k->shadow->mapSize); PCAM(*k->shadow->camera);
    PM(k->shadow->matrix);
  };
  table["lit.scene.mesh"] = [](R& r) {
    const bool relative = r() < 0.5;
    GeometryPtr g = morphing(r, relative);
    auto m = std::make_shared<Mesh>(g, flat());
    PN(*m);
    puts(m->morphTargetInfluences->size(), m->morphTargetDictionary->at("0"), m->morphTargetDictionary->at("second"));
    (*m->morphTargetInfluences)[0] = r() < 0.5 ? 0 : r();
    (*m->morphTargetInfluences)[1] = r();
    for (int i = 0; i < 4; i += 1) { Vector3 v; P3(m->getVertexPosition(i, v)); }
    auto c = as<Mesh>(m->clone());
    PN(*c);
    puts(c->geometry == m->geometry ? 1 : 0, c->material == m->material ? 1 : 0, (*c->morphTargetInfluences)[1], 0);
    auto plain = std::make_shared<Mesh>();
    PN(*plain); PS(plain->geometry->uuid); PS(std::get<MaterialPtr>(plain->material)->uuid); put(plain->morphTargetInfluences ? 1 : 0);
    Mesh list(g, std::vector<MaterialPtr>{std::make_shared<FlatMaterial>(), std::make_shared<LitMaterial>()});
    put(static_cast<double>(std::get<std::vector<MaterialPtr>>(list.material).size()));
    Group group;
    PN(group);
  };
  table["lit.scene.billboard"] = [](R& r) {
    auto a = std::make_shared<Billboard>();
    const double rotation = r();
    auto b = std::make_shared<Billboard>(std::make_shared<BillboardMaterial>(Values{{"rotation", rotation}}));
    PN(*a); puts(a->geometry == b->geometry ? 1 : 0, a->geometry->index->count, a->geometry->getAttribute("position")->count);
    for (int i = 0; i < 4; i += 1) { const AttributePtr x = a->geometry->getAttribute("position"); puts(x->getX(i), x->getY(i), x->getZ(i)); }
    const double cx = r(), cy = r();
    a->center.set(cx, cy);
    a->position.copy(v3(r)); a->updateMatrixWorld();
    auto c = as<Billboard>(a->clone()); PN(*c); P2(c->center); puts(c->material == a->material ? 1 : 0, c->geometry == a->geometry ? 1 : 0);
    PerspectiveCamera cam(60, 1, 0.1, 100);
    cam.position.set(0, 0, 5 + r() * 90); cam.updateMatrixWorld();
    Frustum f;
    Matrix4 m;
    m.multiplyMatrices(cam.projectionMatrix, cam.matrixWorldInverse);
    f.setFromProjectionMatrix(m);
    put(f.intersectsSprite(*a) ? 1 : 0);
    auto mesh = std::make_shared<Mesh>(morphing(r, true), flat());
    mesh->position.copy(v3(r)); mesh->updateMatrixWorld();
    put(f.intersectsObject(*mesh) ? 1 : 0);
  };
  table["lit.scene.instances"] = [](R& r) {
    const int count = 1 + static_cast<int>(std::floor(r() * 5));
    const bool relative = r() < 0.5;
    GeometryPtr g = morphing(r, relative);
    auto m = std::make_shared<Instances>(g, flat(), count);
    PN(*m); puts(m->morphTargetInfluences ? 1 : 0, m->count);
    for (int i = 0; i < m->instanceMatrix->array.length(); i += 1) put(m->instanceMatrix->array.get(i));
    for (int i = 0; i < count; i += 1) { const Matrix4 x = m4(r); m->setMatrixAt(i, x); }
    Matrix4 at;
    for (int i = 0; i < count; i += 1) { m->getMatrixAt(i, at); PM(at); }
    m->computeBoundingBox(); m->computeBoundingSphere();
    P3(m->boundingBox->min); P3(m->boundingBox->max); P3(m->boundingSphere->center); put(m->boundingSphere->radius);
    const double hex = pick(r, COLORS);
    m->setColorAt(0, Color(hex));
    for (int i = 0; i < m->instanceColor->array.length(); i += 1) put(m->instanceColor->array.get(i));
    Color c; m->getColorAt(0, c); PC(c);
    Mesh one(g, flat());
    (*one.morphTargetInfluences)[0] = r();
    (*one.morphTargetInfluences)[1] = r();
    m->setMorphAt(count - 1, one);
    const TypedArray& data = *m->morphTexture->image()->data;
    PT(*m->morphTexture);
    for (int i = 0; i < data.length(); i += 1) put(data.get(i));
    Mesh back(g, flat());
    m->getMorphAt(count - 1, back);
    for (const double x : *back.morphTargetInfluences) put(x);
    auto k = as<Instances>(m->clone());
    PN(*k); puts(k->count, k->morphTexture ? 1 : 0, k->instanceColor->array.get(0), k->boundingSphere->radius);
    int disposed = 0;
    m->addEventListener("dispose", std::make_shared<Listener::element_type>([&disposed](const EmitterEvent&) { disposed += 1; }));
    m->dispose(); puts(disposed, m->morphTexture ? 0 : 1);
    Instances two(2);
    PN(two);
  };
  table["lit.scene.stage"] = [](R& r) {
    auto s = std::make_shared<Stage>();
    PN(*s);
    s->background = Color(pick(r, COLORS));
    s->environment = std::make_shared<Texture>();
    if (r() < 0.5) {
      Fog f{"", Color(static_cast<double>(0x112233)), 2, 3};
      f.name = "mist";
      s->fog = f;
    } else {
      FogExp2 f{"", Color(static_cast<double>(0x445566)), 0.5};
      f.name = "mist";
      s->fog = f;
    }
    s->backgroundBlurriness = r(); s->backgroundIntensity = r(); s->environmentIntensity = r();
    { const double x = r(), y = r(), z = r(); s->backgroundRotation.set(x, y, z); }
    { const double x = r(), y = r(), z = r(); s->environmentRotation.set(x, y, z, EulerOrder::YXZ); }
    s->overrideMaterial = std::make_shared<FlatMaterial>();
    s->add(std::make_shared<Group>());
    auto c = as<Stage>(s->clone(false));
    PN(*c);
    PC(*c->background); PS(c->environment->uuid); PS(c->environment->source->uuid);
    std::visit([](const auto& f) { PC(f.color); PS(f.name); }, *c->fog);
    puts(c->backgroundBlurriness, c->backgroundIntensity, c->environmentIntensity, c->backgroundRotation.x(), c->environmentRotation.z());
    PMAT(*c->overrideMaterial);
    NodePtr deep = s->clone();
    PN(*deep);
    PC(Fog().color); puts(Fog().near_, Fog().far_, FogExp2().density);
  };
  return table;
}

}  // namespace

void add_lit_scene_ops(Table& table) {
  for (const auto& [name, fn] : sweeps()) {
    table[name] = [fn = fn](const Tokens& in) {
      Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
      OUT.clear();
      reseedRandom(static_cast<double>(u(in.at(0))));
      for (unsigned long long i = 0; i < u(in.at(1)); ++i) fn(r);
      return Tokens{digest()};
    };
  }
}

}  // namespace keel::vectors
