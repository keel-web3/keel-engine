// The stand-in pack's native half: a keel_gpu backend that draws nothing, and a platform layer that keeps saves in memory.
// It proves a pack joins with no change to public code. A real pack calls a console's SDK here.
#include <map>

#include "keel/gpu/gfx.hpp"
#include "keel/platform/platform.hpp"

using namespace keel;
using namespace keel::gpu;

namespace {

class StandinGfx : public Gfx {
 public:
  Backend backend() const override { return Backend::pack; }
  bool bottom_up() const override { return false; }
  std::string renderer() const override { return "stand-in"; }
  Buffer create_buffer(BufferUse, std::size_t, std::string*) override { return nullptr; }
  void update_buffer(Buffer, const void*, std::size_t, std::size_t) override {}
  void destroy(Buffer) override {}
  Texture create_texture(const TextureDesc&, std::string*) override { return nullptr; }
  void update_texture(Texture, const TextureRegion&, const void*) override {}
  void destroy(Texture) override {}
  Sampler create_sampler(const SamplerDesc&, std::string*) override { return nullptr; }
  void destroy(Sampler) override {}
  Program create_program(std::string_view, std::string_view, std::string*) override { return nullptr; }
  Program embedded_program(std::string_view, std::string_view, std::string*) override { return nullptr; }
  void destroy(Program) override {}
  Pipeline create_pipeline(const PipelineDesc&, std::string*) override { return nullptr; }
  void destroy(Pipeline) override {}
  void begin_frame() override {}
  void end_frame() override {}
  void finish() override {}
  void begin_pass(const PassDesc&) override {}
  void end_pass() override {}
  void bind_pipeline(Pipeline) override {}
  void set_uniforms(Stage, const void*, std::size_t) override {}
  bool bind_texture(std::string_view, Texture, Sampler) override { return false; }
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
};

class StandinPlatform : public platform::Platform, platform::SaveStore, platform::Users, platform::Controllers, platform::Achievements, platform::Online {
 public:
  std::string name() const override { return "standin"; }
  platform::SaveStore& saves() override { return *this; }
  platform::Users& users() override { return *this; }
  platform::Controllers& controllers() override { return *this; }
  platform::Achievements& achievements() override { return *this; }
  platform::Online& online() override { return *this; }
  void on_lifecycle(std::function<void(platform::Lifecycle)>) override {}
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override {
    auto hit = files_.find(name);
    if (hit == files_.end()) return false;
    out = hit->second;
    return true;
  }
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override {
    files_[name] = bytes;
    return true;
  }
  bool remove(const std::string& name) override { return files_.erase(name) != 0; }
  std::vector<platform::User> signed_in() override { return {{"1", "Stand-in"}}; }
  int count() override { return 1; }
  bool read(int, platform::Pad&) override { return true; }
  bool unlock(const std::string& id) override {
    won_[id] = true;
    return true;
  }
  bool unlocked(const std::string& id) override { return won_.count(id) != 0; }
  bool available() override { return true; }

 private:
  std::map<std::string, std::vector<std::uint8_t>> files_;
  std::map<std::string, bool> won_;
};

const bool joined_gfx = platform::register_gfx_backend("standin", []() -> std::unique_ptr<Gfx> { return std::make_unique<StandinGfx>(); });
const bool joined_platform = platform::register_platform("standin", []() -> std::unique_ptr<platform::Platform> { return std::make_unique<StandinPlatform>(); });

}  // namespace
