// keel_app_capture: runs a game's picture on a Gfx that draws nothing, on the build machine, and writes out every shader text it asks
// for, for tools/ahead-shaders.mjs. Usage: keel_app_capture REPLAY.json OUT.json [EVERY_N_FRAMES]
// A shader asked for only on a path this replay never takes isn't here: the app then stops and names it.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

#include "gles_text.hpp"
#include "keel/gpu/gfx.hpp"
#include "keel/platform/app.hpp"
#include "keel/platform/overlay.hpp"

using namespace keel::gpu;

namespace {

std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') out += '\\', out += char(c);
    else if (c == '\n') out += "\\n";
    else if (c < 32) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
    else out += char(c);
  }
  return out + "\"";
}

class NullGfx final : public Gfx {
 public:
  std::set<std::pair<std::string, std::string>> programs;
  Backend backend() const override { return Backend::gl; }
  bool bottom_up() const override { return true; }
  std::string renderer() const override { return "capture"; }
  Buffer create_buffer(BufferUse, std::size_t, std::string*) override { return Buffer(handle()); }
  void update_buffer(Buffer, const void*, std::size_t, std::size_t) override {}
  void destroy(Buffer) override {}
  Texture create_texture(const TextureDesc&, std::string*) override { return Texture(handle()); }
  void update_texture(Texture, const TextureRegion&, const void*) override {}
  void destroy(Texture) override {}
  Sampler create_sampler(const SamplerDesc&, std::string*) override { return Sampler(handle()); }
  void destroy(Sampler) override {}
  Program create_program(std::string_view v, std::string_view f, std::string*) override {
    programs.emplace(std::string(v), std::string(f));
    return Program(handle());
  }
  Program embedded_program(std::string_view v, std::string_view f, std::string* e) override { return create_program(detail::gles_shader_text(v), detail::gles_shader_text(f), e); }
  void destroy(Program) override {}
  Pipeline create_pipeline(const PipelineDesc&, std::string*) override { return Pipeline(handle()); }
  void destroy(Pipeline) override {}
  void begin_frame() override {}
  void end_frame() override {}
  void finish() override {}
  void begin_pass(const PassDesc&) override {}
  void end_pass() override {}
  void bind_pipeline(Pipeline) override {}
  void set_uniforms(Stage, const void*, std::size_t) override {}
  bool bind_texture(std::string_view, Texture, Sampler) override { return true; }
  void bind_texture(Stage, int, Texture, Sampler) override {}
  void bind_vertex_buffer(int, Buffer, std::size_t) override {}
  void bind_index_buffer(Buffer, IndexType, std::size_t) override {}
  void set_scissor(int, int, int, int) override {}
  void draw(int, int, int) override {}
  void draw_indexed(int, int, int) override {}
  void blit(Texture, Texture, bool, Filter) override {}
  Texture default_target() override { return nullptr; }
  void set_default_target_size(int, int) override {}
  bool read_rgba8(Texture, std::vector<std::uint8_t>&, bool) override { return false; }
  TextureRead begin_read(Texture, const TextureRegion&, std::string*) override { return nullptr; }
  ReadStatus poll_read(TextureRead, std::vector<std::uint8_t>&) override { return ReadStatus::failed; }
  void cancel_read(TextureRead) override {}

 private:
  void* handle() { return &next_; }
  char next_ = 0;
};


}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  std::ifstream in(argv[1], std::ios::binary);
  const std::string replay((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const long every = argc > 3 ? std::atol(argv[3]) : 120;
  NullGfx gfx;
  auto platform = keel::platform::make_platform("folder");
  auto app = keel::platform::make_app(gfx, *platform, replay);
  if (!app->error().empty()) { std::fprintf(stderr, "%s\n", app->error().c_str()); return 1; }
  keel::platform::TouchOverlay overlay(gfx);
  // Every mesh shader is here whether this replay reaches it or not: its path can hang on what a player does.
  for (const std::string_view name : detail::gles_shader_names()) {
    if (!name.ends_with("_frag")) continue;
    const std::string stem(name.substr(0, name.size() - 5));
    std::string vertex = stem + "_vert";
    if (detail::gles_shader_text(vertex).empty()) vertex = stem == "keelmesh_gbuffer" || stem == "keelmesh_shadow" ? "keelmesh_mesh_vert" : "keelmesh_fullscreen_vert";
    gfx.programs.emplace(detail::gles_shader_text(vertex), detail::gles_shader_text(name));
    if (!detail::gles_shader_text(vertex.substr(0, vertex.size() - 5) + "_gl_vert").empty()) gfx.programs.emplace(detail::gles_shader_text(vertex.substr(0, vertex.size() - 5) + "_gl_vert"), detail::gles_shader_text(name));
  }
  app->draw(1280, 720, true);
  for (long f = 0; app->scripted(); f += 1) {
    app->step_script();
    if (f % every == 0) app->draw(1280, 720, false);
  }
  std::ofstream out(argv[2], std::ios::binary);
  out << "[";
  bool first = true;
  for (const auto& [v, f] : gfx.programs) {
    out << (first ? "" : ",") << "{\"vertex\":" << quoted(v) << ",\"fragment\":" << quoted(f) << "}";
    first = false;
  }
  out << "]\n";
  std::printf("%zu programs\n", gfx.programs.size());
  return 0;
}
