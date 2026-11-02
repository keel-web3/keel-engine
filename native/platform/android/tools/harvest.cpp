// Collects the GLSL ES texts a game's passes hand create_program, on the build machine, by making the game on a Gfx that draws nothing.
//   keel_harvest DIR     writes DIR/DIGEST.vert, DIR/DIGEST.frag and DIR/pairs.txt for text_shaders.mjs
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <string>

#include "keel/gpu/gfx.hpp"
#include "keel/gpu/text_shader.hpp"
#include "keel/platform/android_game.hpp"
#include "keel/platform/platform.hpp"

using namespace keel::gpu;

namespace {

class Stub final : public keel::platform::SaveStore {
 public:
  bool read(const std::string&, std::vector<std::uint8_t>&) override { return false; }
  bool write(const std::string&, const std::vector<std::uint8_t>&) override { return true; }
  bool remove(const std::string&) override { return true; }
};

std::string hex(std::string_view text) {
  std::ostringstream out;
  out << std::hex << std::setfill('0') << std::setw(16) << text_digest(text);
  return out.str();
}

template <typename H>
H fake() {
  static long next = 16;
  next += 16;
  return reinterpret_cast<H>(next);
}

class Harvest final : public Gfx {
 public:
  explicit Harvest(std::string dir) : dir_(std::move(dir)), pairs_(dir_ + "/pairs.txt") {}
  Backend backend() const override { return Backend::sdl; }
  bool bottom_up() const override { return false; }
  std::string renderer() const override { return "harvest"; }
  Buffer create_buffer(BufferUse, std::size_t, std::string*) override { return fake<Buffer>(); }
  void update_buffer(Buffer, const void*, std::size_t, std::size_t) override {}
  void destroy(Buffer) override {}
  Texture create_texture(const TextureDesc&, std::string*) override { return fake<Texture>(); }
  void update_texture(Texture, const TextureRegion&, const void*) override {}
  void destroy(Texture) override {}
  Sampler create_sampler(const SamplerDesc&, std::string*) override { return fake<Sampler>(); }
  void destroy(Sampler) override {}
  Program create_program(std::string_view vertex, std::string_view fragment, std::string*) override {
    const std::string v = hex(vertex), f = hex(fragment);
    std::ofstream(dir_ + "/" + v + ".vert", std::ios::binary) << vertex;
    std::ofstream(dir_ + "/" + f + ".frag", std::ios::binary) << fragment;
    if (seen_.insert(v + " " + f).second) pairs_ << v << " " << f << "\n";
    return fake<Program>();
  }
  Program embedded_program(std::string_view, std::string_view, std::string*) override { return fake<Program>(); }
  void destroy(Program) override {}
  Pipeline create_pipeline(const PipelineDesc&, std::string*) override { return fake<Pipeline>(); }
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
  std::string dir_;
  std::ofstream pairs_;
  std::set<std::string> seen_;
};

}  // namespace

keel::platform::SaveStore& keel_android_save_store() {
  static Stub stub;
  return stub;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Harvest gfx(argv[1]);
  auto game = keel_make_game(gfx, "");
  if (!game->ok()) {
    std::fprintf(stderr, "%s\n", game->error().c_str());
    return 1;
  }
  return 0;
}
