// keel::gpu::Gfx on GL: WebGL2 under emscripten, the same code on desktop GL. It runs in WebGL's own coordinates, so a texture's
// row 0 is the picture's bottom row and clip z is -w..w; nothing here flips. glClipControl and the like aren't in WebGL2, and aren't
// needed. The one ES / desktop difference in the shaders is adapt_shader(); everything else goes through the table in gl_table.hpp.

#include "keel/gpu/gfx_gl.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <tuple>
#include <vector>

#include "gl_table.hpp"
#include "gles_text.hpp"
#include "keel/gpu/mesh_pass.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <cstdlib>
// clang-format off
EM_JS(char*, keel_webgl_renderer, (), {
  const gl = GLctx;
  const ext = gl.getExtension("WEBGL_debug_renderer_info");
  const text = (ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER)) + " / " + gl.getParameter(gl.VERSION) + (ext ? "" : " (masked)");
  return stringToNewUTF8(text);
});
// clang-format on
#endif

namespace keel::gpu {

namespace {

using detail::GlTable;

struct GlBuffer {
  GLuint id;
  GLenum target;
};
struct GlTexture {
  GLuint id;
  GLenum target;
  Format format;
  int width, height;
  bool is_default;
  int layers = 1;
};
struct GlSampler {
  GLuint id;
};
struct GlProgram {
  GLuint id;
  std::vector<int> vertex_units, fragment_units;       // a stage's sampler slot -> texture unit
  std::vector<std::pair<std::string, int>> names;      // a sampler's name -> texture unit
};
struct GlPipeline {
  const GlProgram* program;
  GLuint vao;
  PipelineDesc desc;
};

/** A begin_read: the rectangle in a pixel pack buffer, and the fence after the copy into it. */
struct GlRead {
  GLuint buffer;
  GLsync fence;
  std::size_t bytes;
  bool narrow;  // rgba16i: read as 32-bit ints, kept as 16
};

template <typename T, typename H>
T* of(H h) {
  return reinterpret_cast<T*>(h);
}
void say(std::string* error, const std::string& text) {
  if (error) *error = text;
  else std::fprintf(stderr, "keel gfx (gl): %s\n", text.c_str());
}

struct TexelFormat {
  GLint internal;
  GLenum format, type;
};
bool texel_format(Format f, TexelFormat& out) {
  switch (f) {
    case Format::rgba8: out = {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE}; return true;
    case Format::r8: out = {GL_R8, GL_RED, GL_UNSIGNED_BYTE}; return true;
    case Format::rgba16i: out = {GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT}; return true;
    case Format::rgba32ui: out = {GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT}; return true;
    case Format::rgba16f: out = {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT}; return true;
    case Format::rgba32f: out = {GL_RGBA32F, GL_RGBA, GL_FLOAT}; return true;
    case Format::depth32f: out = {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT}; return true;
    default: return false;
  }
}
GLenum gl_compare(Compare c) {
  switch (c) {
    case Compare::less: return GL_LESS;
    case Compare::less_equal: return GL_LEQUAL;
    case Compare::equal: return GL_EQUAL;
    case Compare::greater: return GL_GREATER;
    case Compare::greater_equal: return GL_GEQUAL;
    default: return GL_ALWAYS;
  }
}

/**
 * The differences between GLSL ES 3.00 and what a desktop context compiles, all of them:
 *   the #version line. Desktop GLSL 4.10 reads every ES 3.00 construct these shaders use, precision qualifiers included (they mean
 *   nothing there: its float is IEEE single already)
 *   `invariant name;` on a varying. 4.10 wants it on both stages to link, ES 3.00 forbids it on a fragment input, so natively only
 *   gl_Position keeps it
 */
std::string adapt_shader(std::string_view text) {
#ifdef __EMSCRIPTEN__
  return std::string(text);
#else
  constexpr std::string_view es = "#version 300 es", invariant = "invariant ";
  const std::size_t at = text.find(es);
  if (at == std::string_view::npos) return std::string(text);
  std::string out(text.substr(0, at));
  out += "#version 410 core";
  std::string_view rest = text.substr(at + es.size());
  for (std::size_t i = 0; i < rest.size();) {
    const bool cut = rest.compare(i, invariant.size(), invariant) == 0 && (i == 0 || rest[i - 1] == '\n' || rest[i - 1] == ' ' || rest[i - 1] == ';') && rest.compare(i + invariant.size(), 11, "gl_Position") != 0;
    if (!cut) {
      out += rest[i++];
      continue;
    }
    const std::size_t end = rest.find(';', i);
    if (end == std::string_view::npos) break;
    i = end + 1;
  }
  return out;
#endif
}

/** A stage's sampler names, in declaration order: its slots. Comments are skipped; arrays of samplers aren't supported. */
std::vector<std::string> declared_samplers(std::string_view s) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < s.size();) {
    if (s.substr(i, 2) == "//") {
      i = std::min(s.find('\n', i), s.size());
    } else if (s.substr(i, 2) == "/*") {
      const std::size_t e = s.find("*/", i + 2);
      i = e == std::string_view::npos ? s.size() : e + 2;
    } else if (s.substr(i, 7) == "uniform" && (i == 0 || !(std::isalnum(static_cast<unsigned char>(s[i - 1])) || s[i - 1] == '_'))) {
      const std::size_t end = std::min(s.find(';', i), s.size());
      const std::string_view statement = s.substr(i, end - i);
      if (statement.find("ampler") != std::string_view::npos && statement.find('{') == std::string_view::npos) {
        std::size_t last = statement.size();
        while (last && std::isspace(static_cast<unsigned char>(statement[last - 1]))) last--;
        std::size_t first = last;
        while (first && (std::isalnum(static_cast<unsigned char>(statement[first - 1])) || statement[first - 1] == '_')) first--;
        out.emplace_back(statement.substr(first, last - first));
      }
      i = end;
    } else {
      i++;
    }
  }
  return out;
}

class GfxGl final : public Gfx {
 public:
  explicit GfxGl(const GlTable& table) : gl(table) {
    gl.GenFramebuffers(1, &fbo_);
    gl.GenFramebuffers(1, &read_fbo_);
    gl.GenFramebuffers(1, &draw_fbo_);
    gl.GenBuffers(2, ubos_);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl.PixelStorei(GL_PACK_ALIGNMENT, 1);
    gl.FrontFace(GL_CCW);
    default_ = GlTexture{0, GL_TEXTURE_2D, Format::rgba8, 0, 0, true};
  }
  ~GfxGl() override {
    while (!reads_.empty()) forget(reads_.back());
    gl.DeleteFramebuffers(1, &fbo_);
    gl.DeleteFramebuffers(1, &read_fbo_);
    gl.DeleteFramebuffers(1, &draw_fbo_);
    gl.DeleteBuffers(2, ubos_);
  }

  Backend backend() const override { return Backend::gl; }
  bool bottom_up() const override { return true; }
  std::string renderer() const override {
#ifdef __EMSCRIPTEN__
    char* text = keel_webgl_renderer();
    std::string out(text);
    std::free(text);
    return out;
#else
    return std::string(reinterpret_cast<const char*>(gl.GetString(GL_RENDERER))) + " / " + reinterpret_cast<const char*>(gl.GetString(GL_VERSION));
#endif
  }

  Buffer create_buffer(BufferUse use, std::size_t bytes, std::string*) override {
    auto* b = new GlBuffer{0, use == BufferUse::index ? GLenum(GL_ELEMENT_ARRAY_BUFFER) : GLenum(GL_ARRAY_BUFFER)};
    gl.GenBuffers(1, &b->id);
    bind_for_update(*b);
    gl.BufferData(b->target, static_cast<GLsizeiptr>(bytes), nullptr, GL_STATIC_DRAW);
    return reinterpret_cast<Buffer>(b);
  }
  void update_buffer(Buffer buffer, const void* data, std::size_t bytes, std::size_t offset) override {
    const GlBuffer& b = *of<GlBuffer>(buffer);
    bind_for_update(b);
    gl.BufferSubData(b.target, static_cast<GLintptr>(offset), static_cast<GLsizeiptr>(bytes), data);
  }
  void destroy(Buffer buffer) override {
    if (!buffer) return;
    forget_vaos([id = of<GlBuffer>(buffer)->id](const VaoKey& k) { return std::get<1>(k) == id; });
    if (index_id_ == of<GlBuffer>(buffer)->id) index_id_ = 0;
    gl.DeleteBuffers(1, &of<GlBuffer>(buffer)->id);
    delete of<GlBuffer>(buffer);
  }

  Texture create_texture(const TextureDesc& d, std::string* error) override {
    TexelFormat f;
    if (!texel_format(d.format, f)) return say(error, "this format isn't available on GL"), nullptr;
    auto* t = new GlTexture{0, GLenum(d.array || d.layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D), d.format, d.width, d.height, false, d.layers};
    gl.GenTextures(1, &t->id);
    gl.BindTexture(t->target, t->id);
    if (t->target == GL_TEXTURE_2D) gl.TexImage2D(t->target, 0, f.internal, d.width, d.height, 0, f.format, f.type, nullptr);
    else gl.TexImage3D(t->target, 0, f.internal, d.width, d.height, d.layers, 0, f.format, f.type, nullptr);
    // (One level, so it's complete with any sampler. TexStorage isn't on a Mac's 4.1.)
    gl.TexParameteri(t->target, GL_TEXTURE_MAX_LEVEL, 0);
    gl.TexParameteri(t->target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl.TexParameteri(t->target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl.BindTexture(t->target, 0);
    return reinterpret_cast<Texture>(t);
  }
  void update_texture(Texture texture, const TextureRegion& r, const void* data) override {
    const GlTexture& t = *of<GlTexture>(texture);
    TexelFormat f;
    texel_format(t.format, f);
    const int w = r.width ? r.width : t.width, h = r.width ? r.height : t.height;
    gl.BindTexture(t.target, t.id);
    if (t.target == GL_TEXTURE_2D) gl.TexSubImage2D(t.target, 0, r.x, r.y, w, h, f.format, f.type, data);
    else gl.TexSubImage3D(t.target, 0, r.x, r.y, r.layer, w, h, 1, f.format, f.type, data);
    gl.BindTexture(t.target, 0);
  }
  void destroy(Texture texture) override {
    if (!texture || of<GlTexture>(texture)->is_default) return;
    gl.DeleteTextures(1, &of<GlTexture>(texture)->id);
    delete of<GlTexture>(texture);
  }

  Sampler create_sampler(const SamplerDesc& d, std::string*) override {
    auto* s = new GlSampler{0};
    gl.GenSamplers(1, &s->id);
    const GLint filter = d.filter == Filter::linear ? GL_LINEAR : GL_NEAREST, wrap = d.wrap == Wrap::repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    gl.SamplerParameteri(s->id, GL_TEXTURE_MIN_FILTER, filter);
    gl.SamplerParameteri(s->id, GL_TEXTURE_MAG_FILTER, filter);
    for (GLenum axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) gl.SamplerParameteri(s->id, axis, wrap);
    return reinterpret_cast<Sampler>(s);
  }
  void destroy(Sampler sampler) override {
    if (!sampler) return;
    gl.DeleteSamplers(1, &of<GlSampler>(sampler)->id);
    delete of<GlSampler>(sampler);
  }

  Program create_program(std::string_view vertex_glsl, std::string_view fragment_glsl, std::string* error) override {
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex_glsl, error);
    const GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, fragment_glsl, error) : 0;
    if (!fs) {
      if (vs) gl.DeleteShader(vs);
      return nullptr;
    }
    const GLuint id = gl.CreateProgram();
    gl.AttachShader(id, vs);
    gl.AttachShader(id, fs);
    gl.LinkProgram(id);
    gl.DeleteShader(vs);
    gl.DeleteShader(fs);
    GLint linked = 0, length = 0;
    gl.GetProgramiv(id, GL_LINK_STATUS, &linked);
    if (!linked) {
      gl.GetProgramiv(id, GL_INFO_LOG_LENGTH, &length);
      std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
      gl.GetProgramInfoLog(id, length, nullptr, log.data());
      gl.DeleteProgram(id);
      say(error, "link: " + std::string(log.c_str()));
      return nullptr;
    }
    auto* p = new GlProgram{id, {}, {}, {}};
    gl.UseProgram(id);
    const auto units = [&](std::string_view text, std::vector<int>& slots) {
      for (const std::string& name : declared_samplers(text)) {
        int unit = -1;
        for (const auto& [known, at] : p->names)
          if (known == name) unit = at;
        if (unit < 0) {
          unit = static_cast<int>(p->names.size());
          p->names.emplace_back(name, unit);
          const GLint location = gl.GetUniformLocation(id, name.c_str());
          if (location >= 0) gl.Uniform1i(location, unit);
        }
        slots.push_back(unit);
      }
    };
    units(vertex_glsl, p->vertex_units);
    units(fragment_glsl, p->fragment_units);
    gl.UseProgram(pipeline_ ? pipeline_->program->id : 0);
    for (GLuint binding = 0; binding < 2; binding++) {
      const GLuint block = gl.GetUniformBlockIndex(id, binding ? "KeelFragment" : "KeelVertex");
      if (block != GL_INVALID_INDEX) gl.UniformBlockBinding(id, block, binding);
    }
    return reinterpret_cast<Program>(p);
  }
  Program embedded_program(std::string_view vertex_name, std::string_view fragment_name, std::string* error) override {
    const std::string vs = detail::gles_shader_text(vertex_name), fs = detail::gles_shader_text(fragment_name);
    if (vs.empty() || fs.empty()) return say(error, "no live shader " + std::string(vs.empty() ? vertex_name : fragment_name)), nullptr;
    std::string why;
    Program p = create_program(vs, fs, &why);
    if (!p) say(error, std::string(vertex_name) + " + " + std::string(fragment_name) + ": " + why);
    return p;
  }
  void destroy(Program program) override {
    if (!program) return;
    gl.DeleteProgram(of<GlProgram>(program)->id);
    delete of<GlProgram>(program);
  }

  Pipeline create_pipeline(const PipelineDesc& d, std::string* error) override {
    if (!d.program) return say(error, "a pipeline needs a program"), nullptr;
    auto* p = new GlPipeline{of<GlProgram>(d.program), 0, d};
    gl.GenVertexArrays(1, &p->vao);
    return reinterpret_cast<Pipeline>(p);
  }
  void destroy(Pipeline pipeline) override {
    if (!pipeline) return;
    if (pipeline_ == of<GlPipeline>(pipeline)) pipeline_ = nullptr;
    forget_vaos([p = of<GlPipeline>(pipeline)](const VaoKey& k) { return std::get<0>(k) == p; });
    gl.DeleteVertexArrays(1, &of<GlPipeline>(pipeline)->vao);
    delete of<GlPipeline>(pipeline);
  }

  void begin_frame() override {}
  void end_frame() override { gl.Flush(); }
  void finish() override { gl.Finish(); }

  void begin_pass(const PassDesc& pass) override {
    int width = 0, height = 0;
    const bool to_default = !pass.colours.empty() && of<GlTexture>(pass.colours[0].texture)->is_default;
    gl.BindFramebuffer(GL_FRAMEBUFFER, to_default ? 0 : fbo_);
    if (!to_default) {
      GLenum buffers[8];
      const int count = std::min<int>(8, static_cast<int>(pass.colours.size()));
      for (int i = 0; i < count; i++) {
        const ColourAttachment& c = pass.colours[static_cast<std::size_t>(i)];
        const GlTexture& t = *of<GlTexture>(c.texture);
        attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i), t, c.layer);
        buffers[i] = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i);
        width = t.width, height = t.height;
      }
      for (int i = count; i < attached_colours_; i++) gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i), GL_TEXTURE_2D, 0, 0);
      attached_colours_ = count;
      if (count) {
        gl.DrawBuffers(count, buffers);
      } else {
        const GLenum none = GL_NONE;
        gl.DrawBuffers(1, &none);
        gl.ReadBuffer(GL_NONE);
      }
      if (pass.depth) {
        const GlTexture& t = *of<GlTexture>(pass.depth->texture);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.id, 0);
        width = t.width, height = t.height;
      } else {
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
      }
      const GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
      if (status != GL_FRAMEBUFFER_COMPLETE) std::fprintf(stderr, "keel gfx (gl): framebuffer incomplete: 0x%x\n", status);
    } else {
      width = default_.width, height = default_.height;
    }
    gl.Viewport(0, 0, width, height);
    gl.Disable(GL_SCISSOR_TEST);
    for (std::size_t i = 0; i < pass.colours.size(); i++) {
      const ColourAttachment& c = pass.colours[i];
      if (c.clear) clear_colour(static_cast<GLint>(i), *of<GlTexture>(c.texture), c.clear_colour);
    }
    if (pass.depth && pass.depth->clear) {
      gl.DepthMask(GL_TRUE);
      gl.ClearBufferfv(GL_DEPTH, 0, &pass.depth->clear_depth);
    }
    pipeline_ = nullptr;
  }
  void end_pass() override {
    gl.Disable(GL_SCISSOR_TEST);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl.BindVertexArray(0);
    pipeline_ = nullptr;
  }

  void bind_pipeline(Pipeline pipeline) override {
    pipeline_ = of<GlPipeline>(pipeline);
    const PipelineDesc& d = pipeline_->desc;
    gl.UseProgram(pipeline_->program->id);
    gl.BindVertexArray(pipeline_->vao);
    if (d.depth_test) gl.Enable(GL_DEPTH_TEST);
    else gl.Disable(GL_DEPTH_TEST);
    gl.DepthFunc(gl_compare(d.depth_compare));
    gl.DepthMask(d.depth_write ? GL_TRUE : GL_FALSE);
    if (d.cull == Cull::none) {
      gl.Disable(GL_CULL_FACE);
    } else {
      gl.Enable(GL_CULL_FACE);
      gl.CullFace(d.cull == Cull::back ? GL_BACK : GL_FRONT);
    }
    if (d.blend == Blend::none) {
      gl.Disable(GL_BLEND);
    } else {
      gl.Enable(GL_BLEND);
      gl.BlendFunc(d.blend == Blend::alpha ? GL_SRC_ALPHA : GL_ONE, d.blend == Blend::additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    }
  }
  void set_uniforms(Stage stage, const void* data, std::size_t bytes) override {
    // (Fresh storage a block, by stage, never a write into one buffer queued draws still read. A ring of offsets stalled the driver: on the slice's 280-draw frame it took
    // desktop GL on an M4 Max from 3.4 ms to 27, and Chrome from 5.8 to 240. A ring's wrap also pulled the other stage's block out from under its binding.)
    const int index = stage == Stage::vertex ? 0 : 1;
    gl.BindBuffer(GL_UNIFORM_BUFFER, ubos_[index]);
    gl.BufferData(GL_UNIFORM_BUFFER, static_cast<GLsizeiptr>(bytes), data, GL_STREAM_DRAW);
    gl.BindBufferRange(GL_UNIFORM_BUFFER, static_cast<GLuint>(index), ubos_[index], 0, static_cast<GLsizeiptr>(bytes));
  }
  bool bind_texture(std::string_view name, Texture texture, Sampler sampler) override {
    for (const auto& [known, unit] : pipeline_->program->names)
      if (known == name) return bind_unit(unit, texture, sampler), true;
    return false;
  }
  void bind_texture(Stage stage, int slot, Texture texture, Sampler sampler) override {
    const std::vector<int>& units = stage == Stage::vertex ? pipeline_->program->vertex_units : pipeline_->program->fragment_units;
    if (slot >= 0 && static_cast<std::size_t>(slot) < units.size()) bind_unit(units[static_cast<std::size_t>(slot)], texture, sampler);
  }
  void bind_vertex_buffer(int slot, Buffer buffer, std::size_t offset) override {
    const PipelineDesc& d = pipeline_->desc;
    // (One slot, the common case: a vertex array per buffer, so a scene of many meshes doesn't respecify attributes a draw.)
    if (d.layouts.size() == 1) {
      const VaoKey key{pipeline_, of<GlBuffer>(buffer)->id, offset};
      const auto found = vaos_.find(key);
      if (found != vaos_.end()) {
        gl.BindVertexArray(found->second);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_id_);
        return;
      }
      GLuint vao = 0;
      gl.GenVertexArrays(1, &vao);
      gl.BindVertexArray(vao);
      gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_id_);
      vaos_.emplace(key, vao);
    }
    gl.BindBuffer(GL_ARRAY_BUFFER, of<GlBuffer>(buffer)->id);
    const VertexLayout& layout = d.layouts[static_cast<std::size_t>(slot)];
    for (const VertexAttribute& a : d.attributes) {
      if (a.slot != slot) continue;
      const auto location = static_cast<GLuint>(a.location);
      const void* at = reinterpret_cast<const void*>(offset + static_cast<std::size_t>(a.offset));
      gl.EnableVertexAttribArray(location);
      switch (a.format) {
        case VertexFormat::float1: case VertexFormat::float2: case VertexFormat::float3: case VertexFormat::float4:
          gl.VertexAttribPointer(location, static_cast<int>(a.format) - static_cast<int>(VertexFormat::float1) + 1, GL_FLOAT, GL_FALSE, layout.stride, at);
          break;
        case VertexFormat::int1: case VertexFormat::int2: case VertexFormat::int3: case VertexFormat::int4:
          gl.VertexAttribIPointer(location, static_cast<int>(a.format) - static_cast<int>(VertexFormat::int1) + 1, GL_INT, layout.stride, at);
          break;
        default:
          gl.VertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_TRUE, layout.stride, at);
      }
      gl.VertexAttribDivisor(location, layout.instanced ? 1 : 0);
    }
  }
  void bind_index_buffer(Buffer buffer, IndexType type, std::size_t offset) override {
    index_id_ = of<GlBuffer>(buffer)->id;
    gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_id_);
    index_type_ = type == IndexType::u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    index_size_ = type == IndexType::u16 ? 2 : 4;
    index_offset_ = offset;
  }
  void set_scissor(int x, int y, int width, int height) override {
    gl.Enable(GL_SCISSOR_TEST);
    gl.Scissor(x, y, width, height);
  }
  void draw(int vertices, int instances, int first_vertex) override { gl.DrawArraysInstanced(mode(), first_vertex, vertices, instances); }
  void draw_indexed(int indices, int instances, int first_index) override {
    gl.DrawElementsInstanced(mode(), indices, index_type_, reinterpret_cast<const void*>(index_offset_ + static_cast<std::size_t>(first_index) * index_size_), instances);
  }

  void blit(Texture src, Texture dst, bool flip_vertical, Filter filter) override {
    const GlTexture& s = *of<GlTexture>(src);
    const GlTexture& d = *of<GlTexture>(dst);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    attach(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, s, 0);
    gl.ReadBuffer(GL_COLOR_ATTACHMENT0);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, d.is_default ? 0 : draw_fbo_);
    if (!d.is_default) attach(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, d, 0);
    gl.BlitFramebuffer(0, 0, s.width, s.height, 0, flip_vertical ? d.height : 0, d.width, flip_vertical ? 0 : d.height, GL_COLOR_BUFFER_BIT, filter == Filter::linear ? GL_LINEAR : GL_NEAREST);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  }
  Texture default_target() override { return reinterpret_cast<Texture>(&default_); }
  void set_default_target_size(int width, int height) override { default_.width = width, default_.height = height; }

  bool read_rgba8(Texture texture, std::vector<std::uint8_t>& out, bool row0_is_bottom) override {
    const GlTexture& t = *of<GlTexture>(texture);
    if (t.format != Format::rgba8 || t.is_default) {
      say(nullptr, "read_rgba8: only an rgba8 texture");
      return false;
    }
    const auto row = static_cast<std::size_t>(t.width) * 4;
    std::vector<std::uint8_t> raw(row * static_cast<std::size_t>(t.height));
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    attach(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, 0);
    gl.ReadBuffer(GL_COLOR_ATTACHMENT0);
    gl.ReadPixels(0, 0, t.width, t.height, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    out.resize(raw.size());
    for (int y = 0; y < t.height; y++) std::memcpy(out.data() + row * static_cast<std::size_t>(row0_is_bottom ? t.height - 1 - y : y), raw.data() + row * static_cast<std::size_t>(y), row);
    return true;
  }

  TextureRead begin_read(Texture texture, const TextureRegion& r, std::string* error) override {
    const GlTexture& t = *of<GlTexture>(texture);
    const int w = r.width ? r.width : t.width, h = r.width ? r.height : t.height;
    TexelFormat f;
    if (t.is_default || !texel_format(t.format, f)) return say(error, "begin_read: not default_target or bgra8"), nullptr;
    if (w < 1 || h < 1 || r.x < 0 || r.y < 0 || r.x + w > t.width || r.y + h > t.height || r.layer < 0 || r.layer >= t.layers)
      return say(error, "begin_read: the rectangle isn't inside the texture"), nullptr;
    const bool depth = t.format == Format::depth32f;
#ifdef __EMSCRIPTEN__
    if (depth) return say(error, "begin_read: WebGL can't read depth"), nullptr;
#endif
    // (RGBA_INTEGER with INT is the one signed read ES promises; SHORT is only the driver's to offer.)
    const bool narrow = t.format == Format::rgba16i;
    if (narrow) f.type = GL_INT;
    const std::size_t texels = static_cast<std::size_t>(w) * h, bytes = texels * format_bytes(t.format), raw = narrow ? bytes * 2 : bytes;
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
    if (depth) gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    attach(GL_READ_FRAMEBUFFER, depth ? GLenum(GL_DEPTH_ATTACHMENT) : GLenum(GL_COLOR_ATTACHMENT0), t, r.layer);
    gl.ReadBuffer(depth ? GLenum(GL_NONE) : GLenum(GL_COLOR_ATTACHMENT0));
#ifdef __EMSCRIPTEN__
    // (ES promises RGBA with UNSIGNED_BYTE or FLOAT; these two read as themselves only where the browser says so.)
    if (t.format == Format::r8 || t.format == Format::rgba16f) {
      GLint format = 0, type = 0;
      gl.GetIntegerv(GL_IMPLEMENTATION_COLOR_READ_FORMAT, &format);
      gl.GetIntegerv(GL_IMPLEMENTATION_COLOR_READ_TYPE, &type);
      if (static_cast<GLenum>(format) != f.format || static_cast<GLenum>(type) != f.type) {
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        return say(error, "begin_read: this browser doesn't read this format as itself"), nullptr;
      }
    }
#endif
    auto* read = new GlRead{0, nullptr, bytes, narrow};
    gl.GenBuffers(1, &read->buffer);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, read->buffer);
    gl.BufferData(GL_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(raw), nullptr, GL_STREAM_READ);
    gl.ReadPixels(r.x, r.y, w, h, f.format, f.type, nullptr);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    if (depth) gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    read->fence = gl.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    gl.Flush();  // (Without it the fence may never reach the GPU.)
    reads_.push_back(read);
    return reinterpret_cast<TextureRead>(read);
  }
  ReadStatus poll_read(TextureRead handle, std::vector<std::uint8_t>& out) override {
    GlRead* r = of<GlRead>(handle);
    const GLenum state = gl.ClientWaitSync(r->fence, 0, 0);
    if (state == GL_TIMEOUT_EXPIRED) return ReadStatus::pending;
    const bool ok = state != GL_WAIT_FAILED;
    if (ok) {
      out.resize(r->narrow ? r->bytes * 2 : r->bytes);
      gl.BindBuffer(GL_PIXEL_PACK_BUFFER, r->buffer);
      gl.GetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(out.size()), out.data());
      gl.BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
      if (r->narrow) {
        for (std::size_t i = 0; i < r->bytes / 2; i++) {
          std::int32_t wide;
          std::memcpy(&wide, out.data() + i * 4, 4);
          const auto value = static_cast<std::int16_t>(wide);
          std::memcpy(out.data() + i * 2, &value, 2);
        }
        out.resize(r->bytes);
      }
    }
    forget(r);
    return ok ? ReadStatus::ready : ReadStatus::failed;
  }
  void cancel_read(TextureRead handle) override {
    if (handle) forget(of<GlRead>(handle));
  }

  int take_errors() {
    int count = 0;
    for (GLenum e = gl.GetError(); e != GL_NO_ERROR && count < 64; e = gl.GetError())
      if (count++ < 4) std::fprintf(stderr, "keel gfx (gl): error 0x%x\n", e);
    return count;
  }

 private:

  void forget(GlRead* read) {
    reads_.erase(std::find(reads_.begin(), reads_.end(), read));
    gl.DeleteSync(read->fence);
    gl.DeleteBuffers(1, &read->buffer);
    delete read;
  }
  void bind_for_update(const GlBuffer& b) {
    // (An index buffer binds into the vertex array that's bound: none, here, so a pipeline's isn't disturbed.)
    if (b.target == GL_ELEMENT_ARRAY_BUFFER) gl.BindVertexArray(0), pipeline_ = nullptr;
    gl.BindBuffer(b.target, b.id);
  }
  void attach(GLenum target, GLenum point, const GlTexture& t, int layer) {
    if (t.target == GL_TEXTURE_2D_ARRAY) gl.FramebufferTextureLayer(target, point, t.id, 0, layer);
    else gl.FramebufferTexture2D(target, point, GL_TEXTURE_2D, t.id, 0);
  }
  void clear_colour(GLint index, const GlTexture& t, const std::array<float, 4>& c) {
    if (t.format == Format::rgba16i) {
      const GLint v[4] = {static_cast<GLint>(c[0]), static_cast<GLint>(c[1]), static_cast<GLint>(c[2]), static_cast<GLint>(c[3])};
      gl.ClearBufferiv(GL_COLOR, index, v);
    } else if (t.format == Format::rgba32ui) {
      const GLuint v[4] = {static_cast<GLuint>(c[0]), static_cast<GLuint>(c[1]), static_cast<GLuint>(c[2]), static_cast<GLuint>(c[3])};
      gl.ClearBufferuiv(GL_COLOR, index, v);
    } else {
      gl.ClearBufferfv(GL_COLOR, index, c.data());
    }
  }
  GLuint compile(GLenum stage, std::string_view text, std::string* error) {
    const std::string source = adapt_shader(text);
    const GLchar* lines[1] = {source.c_str()};
    const GLint lengths[1] = {static_cast<GLint>(source.size())};
    const GLuint shader = gl.CreateShader(stage);
    gl.ShaderSource(shader, 1, lines, lengths);
    gl.CompileShader(shader);
    GLint ok = 0, length = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    gl.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
    gl.GetShaderInfoLog(shader, length, nullptr, log.data());
    gl.DeleteShader(shader);
    say(error, std::string(stage == GL_VERTEX_SHADER ? "vertex" : "fragment") + " shader: " + log.c_str());
    return 0;
  }
  void bind_unit(int unit, Texture texture, Sampler sampler) {
    const GlTexture& t = *of<GlTexture>(texture);
    gl.ActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    gl.BindTexture(t.target, t.id);
    gl.BindSampler(static_cast<GLuint>(unit), of<GlSampler>(sampler)->id);
  }
  template <typename F>
  void forget_vaos(F matches) {
    for (auto it = vaos_.begin(); it != vaos_.end();) {
      if (matches(it->first)) {
        gl.DeleteVertexArrays(1, &it->second);
        it = vaos_.erase(it);
      } else {
        ++it;
      }
    }
  }
  GLenum mode() const { return pipeline_->desc.topology == Topology::triangle_strip ? GL_TRIANGLE_STRIP : GL_TRIANGLES; }

  GlTable gl;
  GLuint fbo_ = 0, read_fbo_ = 0, draw_fbo_ = 0, ubos_[2] = {0, 0};
  using VaoKey = std::tuple<const GlPipeline*, GLuint, std::size_t>;
  std::map<VaoKey, GLuint> vaos_;
  GLuint index_id_ = 0;
  int attached_colours_ = 0;
  GlTexture default_{};
  const GlPipeline* pipeline_ = nullptr;
  GLenum index_type_ = GL_UNSIGNED_INT;
  std::size_t index_size_ = 4, index_offset_ = 0;
  std::vector<GlRead*> reads_;
};

}  // namespace

std::unique_ptr<Gfx> make_gl_gfx(GlGetProc get_proc, std::string* error) {
  GlTable table;
#ifdef __EMSCRIPTEN__
  (void)get_proc;
#define X(ret, name, args) table.name = gl##name;
  KEEL_GL_FUNCS(X)
#undef X
#else
  if (!get_proc) return say(error, "make_gl_gfx needs a get_proc"), nullptr;
#define X(ret, name, args)                                         \
  table.name = reinterpret_cast<decltype(table.name)>(get_proc("gl" #name)); \
  if (!table.name) return say(error, "no gl" #name " in this context"), nullptr;
  KEEL_GL_FUNCS(X)
#undef X
  GLint major = 0, minor = 0;
  table.GetIntegerv(GL_MAJOR_VERSION, &major);
  table.GetIntegerv(GL_MINOR_VERSION, &minor);
  if (major * 10 + minor < 41) return say(error, "this GL is " + std::to_string(major) + "." + std::to_string(minor) + ": the backend needs 4.1 core"), nullptr;
#endif
  return std::make_unique<GfxGl>(table);
}

std::string gl_shader_text(const Gfx&, std::string_view name) {
  const std::string text = detail::gles_shader_text(name);
  return text.empty() ? text : adapt_shader(text);
}

int gl_take_errors(Gfx& gfx) { return static_cast<GfxGl&>(gfx).take_errors(); }

}  // namespace keel::gpu
