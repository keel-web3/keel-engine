// Textures: packages/lit/src/texture (r180, MIT, see packages/lit/NOTICE), the CPU side. Uploads belong to the renderer.
#include <cmath>
#include <limits>
#include <stdexcept>

#include "keel/lit_scene.hpp"

namespace keel::lit {
namespace {

int _sourceId = 0;
int _textureId = 0;
thread_local Vector3 _tempVec3;

template <class T>
void assign_to(T* to, const FieldValue& v) {
  if constexpr (std::is_same_v<T, OptionalText>) {
    if (std::holds_alternative<std::nullptr_t>(v)) to->reset();
    else *to = std::get<std::string>(v);
  } else if constexpr (std::is_same_v<T, TexturePtr>) {
    if (std::holds_alternative<std::nullptr_t>(v)) to->reset();
    else *to = std::get<TexturePtr>(v);
  } else if constexpr (std::is_same_v<T, Color>) {
    if (const auto* d = std::get_if<double>(&v)) to->set(*d);
    else if (const auto* t = std::get_if<std::string>(&v)) to->set(std::string_view(*t));
    else to->copy(std::get<Color>(v));
  } else if constexpr (std::is_same_v<T, Vector2> || std::is_same_v<T, Matrix3>) {
    to->copy(std::get<T>(v));
  } else if constexpr (std::is_same_v<T, Euler>) {
    to->copy(std::get<Euler>(v));
  } else {
    *to = std::get<T>(v);
  }
}

}  // namespace

/** setValues for textures and materials: names the record doesn't have are skipped, as the TS warns and skips. */
void apply_values(FieldMap fields, const Values& values) {
  for (const auto& [key, value] : values) {
    const auto at = fields.find(key);
    if (at == fields.end()) continue;
    std::visit([&v = value](auto* to) { assign_to(to, v); }, at->second);
  }
}

Source::Source(ImagePtr data_) : id(_sourceId++), uuid(generateUUID()), data(std::move(data_)) {}
Vector3& Source::getSize(Vector3& target) const {
  if (data != nullptr) {
    target.set(data->width, data->height, or0(data->depth.value_or(0)));
  } else {
    target.set(0, 0, 0);
  }
  return target;
}

Texture::Texture(ImagePtr image_, const TextureOptions& o)
    : id(_textureId++), uuid(generateUUID()), source(std::make_shared<Source>(image_)), mapping(o.mapping), wrapS(o.wrapS), wrapT(o.wrapT), magFilter(o.magFilter), minFilter(o.minFilter), anisotropy(o.anisotropy), format(o.format), type(o.type), colorSpace(o.colorSpace) {
  isArrayTexture = image_ != nullptr && image_->depth && *image_->depth != 0 && *image_->depth > 1;
}
double Texture::width() const { return source->getSize(_tempVec3).x; }
double Texture::height() const { return source->getSize(_tempVec3).y; }
double Texture::depth() const { return source->getSize(_tempVec3).z; }
void Texture::updateMatrix() { matrix.setUvTransform(offset.x, offset.y, repeat.x, repeat.y, rotation, center.x, center.y); }
TexturePtr Texture::clone() const {
  auto t = std::make_shared<Texture>();
  t->copy(*this);
  return t;
}
Texture& Texture::copy(const Texture& s) {
  name = s.name;
  source = s.source;
  mipmaps = s.mipmaps;
  mapping = s.mapping;
  channel = s.channel;
  wrapS = s.wrapS;
  wrapT = s.wrapT;
  magFilter = s.magFilter;
  minFilter = s.minFilter;
  anisotropy = s.anisotropy;
  format = s.format;
  internalFormat = s.internalFormat;
  type = s.type;
  offset.copy(s.offset);
  repeat.copy(s.repeat);
  center.copy(s.center);
  rotation = s.rotation;
  matrixAutoUpdate = s.matrixAutoUpdate;
  matrix.copy(s.matrix);
  generateMipmaps = s.generateMipmaps;
  premultiplyAlpha = s.premultiplyAlpha;
  flipY = s.flipY;
  unpackAlignment = s.unpackAlignment;
  colorSpace = s.colorSpace;
  renderTarget = s.renderTarget;
  isRenderTargetTexture = s.isRenderTargetTexture;
  isArrayTexture = s.isArrayTexture;
  userData = s.userData;
  needsUpdate();
  return *this;
}
FieldMap Texture::fields() {
  return {{"name", &name}, {"mapping", &mapping}, {"channel", &channel}, {"wrapS", &wrapS}, {"wrapT", &wrapT}, {"magFilter", &magFilter}, {"minFilter", &minFilter}, {"anisotropy", &anisotropy}, {"format", &format}, {"internalFormat", &internalFormat}, {"type", &type}, {"offset", &offset}, {"repeat", &repeat}, {"center", &center}, {"rotation", &rotation}, {"matrixAutoUpdate", &matrixAutoUpdate}, {"matrix", &matrix}, {"generateMipmaps", &generateMipmaps}, {"premultiplyAlpha", &premultiplyAlpha}, {"flipY", &flipY}, {"unpackAlignment", &unpackAlignment}};
}
void Texture::setValues(const Values& values) { apply_values(fields(), values); }
Vector2& Texture::transformUv(Vector2& uv) const {
  if (mapping != "uv") return uv;
  uv.applyMatrix3(matrix);
  const auto wrap = [](double x, const std::string& mode) {
    if (mode == "repeat") return x - std::floor(x);
    if (mode == "clamp") return x < 0 ? 0.0 : 1.0;
    if (mode == "mirror") {
      if (std::fabs(std::fmod(std::floor(x), 2.0)) == 1) return std::ceil(x) - x;
      return x - std::floor(x);
    }
    return x;
  };
  if (uv.x < 0 || uv.x > 1) uv.x = wrap(uv.x, wrapS);
  if (uv.y < 0 || uv.y > 1) uv.y = wrap(uv.y, wrapT);
  if (flipY) uv.y = 1 - uv.y;
  return uv;
}
void Texture::needsUpdate() {
  version++;
  source->needsUpdate();
}

TextureOptions DataTexture::data_options() {
  TextureOptions o;
  o.magFilter = "nearest";
  o.minFilter = "nearest";
  return o;
}
DataTexture::DataTexture(std::optional<TypedArray> data, double width, double height, TextureOptions options) : Texture(nullptr, options) {
  auto i = std::make_shared<TextureImage>();
  i->data = std::move(data);
  i->width = width;
  i->height = height;
  image(std::move(i));
  generateMipmaps = false;
  flipY = false;
  unpackAlignment = 1;
}
TexturePtr DataTexture::clone() const {
  auto t = std::make_shared<DataTexture>();
  t->copy(*this);
  return t;
}
CanvasTexture::CanvasTexture(ImagePtr canvas, const TextureOptions& options) : Texture(std::move(canvas), options) { needsUpdate(); }
TexturePtr CanvasTexture::clone() const {
  auto t = std::make_shared<CanvasTexture>();
  t->copy(*this);
  return t;
}

double DepthTexture::kNaNSize() { return std::numeric_limits<double>::quiet_NaN(); }
TextureOptions DepthTexture::depth_options() {
  TextureOptions o;
  o.type = "uint";
  o.magFilter = "nearest";
  o.minFilter = "nearest";
  o.format = "depth";
  return o;
}
static ImagePtr depth_image(double width, double height, double depth, const std::string& format) {
  if (format != "depth" && format != "depth-stencil") throw std::invalid_argument("keel/lit DepthTexture: format must be \"depth\" or \"depth-stencil\"");
  auto i = std::make_shared<TextureImage>();
  i->width = width;
  i->height = height;
  i->depth = depth;
  return i;
}
DepthTexture::DepthTexture(double width, double height, TextureOptions options, double depth) : Texture(depth_image(width, height, depth, options.format), options) {
  flipY = false;
  generateMipmaps = false;
}
TexturePtr DepthTexture::clone() const {
  auto t = std::make_shared<DepthTexture>();
  t->copy(*this);
  return t;
}
Texture& DepthTexture::copy(const Texture& s) {
  Texture::copy(s);
  // (a size of its own)
  source = std::make_shared<Source>(s.image() ? std::make_shared<TextureImage>(*s.image()) : nullptr);
  compareFunction = dynamic_cast<const DepthTexture&>(s).compareFunction;
  return *this;
}

FieldMap DepthTexture::fields() {
  FieldMap f = Texture::fields();
  f.insert({"compareFunction", &compareFunction});
  return f;
}

RenderTarget::RenderTarget(double width_, double height_, const RenderTargetOptions& o)
    : width(width_), height(height_), depth(o.depth), scissor(0, 0, width_, height_), viewport(0, 0, width_, height_), depthBuffer(o.depthBuffer), stencilBuffer(o.stencilBuffer), resolveDepthBuffer(o.resolveDepthBuffer), resolveStencilBuffer(o.resolveStencilBuffer), samples(o.samples), multiview(o.multiview) {
  auto image = std::make_shared<TextureImage>();
  image->width = width_;
  image->height = height_;
  image->depth = o.depth;
  Texture texture(image);
  for (int i = 0; i < o.count; i++) {
    TexturePtr t = texture.clone();
    textures.push_back(t);
    t->isRenderTargetTexture = true;
    t->renderTarget = this;
  }
  setTextureOptions(o);
  depthTexture(o.depthTexture);
}
void RenderTarget::setTextureOptions(const RenderTargetOptions& o) {
  Values values{{"minFilter", std::string("linear")}, {"generateMipmaps", false}, {"flipY", false}, {"internalFormat", nullptr}};
  const auto text = [&](const char* k, const std::optional<std::string>& v) {
    if (v) values.emplace_back(k, *v);
  };
  text("mapping", o.mapping);
  text("wrapS", o.wrapS);
  text("wrapT", o.wrapT);
  text("magFilter", o.magFilter);
  text("minFilter", o.minFilter);
  text("format", o.format);
  text("type", o.type);
  if (o.anisotropy) values.emplace_back("anisotropy", *o.anisotropy);
  if (o.flipY) values.emplace_back("flipY", *o.flipY);
  if (o.generateMipmaps) values.emplace_back("generateMipmaps", *o.generateMipmaps);
  if (o.internalFormat) {
    if (*o.internalFormat) values.emplace_back("internalFormat", **o.internalFormat);
    else values.emplace_back("internalFormat", nullptr);
  }
  for (const TexturePtr& t : textures) {
    t->setValues(values);
    if (o.colorSpace) t->colorSpace = *o.colorSpace;
  }
}
void RenderTarget::depthTexture(DepthTexturePtr current) {
  if (depthTexture_ != nullptr) depthTexture_->renderTarget = nullptr;
  if (current != nullptr) current->renderTarget = this;
  depthTexture_ = std::move(current);
}
void RenderTarget::setSize(double width_, double height_, double depth_) {
  if (width != width_ || height != height_ || depth != depth_) {
    width = width_;
    height = height_;
    depth = depth_;
    for (const TexturePtr& t : textures) {
      const ImagePtr& image = t->image();
      image->width = width_;
      image->height = height_;
      image->depth = depth_;
      t->isArrayTexture = *image->depth > 1;
    }
    dispose();
  }
  viewport.set(0, 0, width_, height_);
  scissor.set(0, 0, width_, height_);
}
std::shared_ptr<RenderTarget> RenderTarget::clone() const {
  auto t = std::make_shared<RenderTarget>();
  t->copy(*this);
  return t;
}
RenderTarget& RenderTarget::copy(const RenderTarget& s) {
  width = s.width;
  height = s.height;
  depth = s.depth;
  scissor.copy(s.scissor);
  scissorTest = s.scissorTest;
  viewport.copy(s.viewport);
  textures.clear();
  for (const TexturePtr& from : s.textures) {
    TexturePtr t = from->clone();
    textures.push_back(t);
    t->isRenderTargetTexture = true;
    t->renderTarget = this;
    // (a size of its own: the texture's image can't be shared, setSize would change both)
    t->source = std::make_shared<Source>(std::make_shared<TextureImage>(*from->image()));
  }
  depthBuffer = s.depthBuffer;
  stencilBuffer = s.stencilBuffer;
  resolveDepthBuffer = s.resolveDepthBuffer;
  resolveStencilBuffer = s.resolveStencilBuffer;
  if (s.depthTexture() != nullptr) depthTexture(std::static_pointer_cast<DepthTexture>(s.depthTexture()->clone()));
  samples = s.samples;
  return *this;
}

Uniforms cloneUniforms(const Uniforms& src) {
  Uniforms dst;
  for (const auto& [name, uniform] : src) {
    Uniform to = uniform;
    if (const auto* texture = std::get_if<TexturePtr>(&uniform.value)) {
      if (*texture != nullptr) {
        if ((*texture)->isRenderTargetTexture) to.value = std::monostate{};
        else to.value = (*texture)->clone();
      }
    }
    dst.emplace_back(name, std::move(to));
  }
  return dst;
}
Uniforms mergeUniforms(const std::vector<Uniforms>& uniforms) {
  Uniforms merged;
  for (const Uniforms& group : uniforms) {
    for (auto& [name, uniform] : cloneUniforms(group)) {
      bool found = false;
      for (auto& entry : merged) {
        if (entry.first == name) {
          entry.second = uniform;
          found = true;
          break;
        }
      }
      if (!found) merged.emplace_back(name, uniform);
    }
  }
  return merged;
}

}  // namespace keel::lit
