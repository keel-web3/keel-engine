#include "keel/platform/platform.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "keel/gpu/gfx.hpp"

namespace fs = std::filesystem;

namespace keel::platform {

namespace {

std::map<std::string, PlatformFactory, std::less<>>& platforms() {
  static std::map<std::string, PlatformFactory, std::less<>> all;
  return all;
}
std::map<std::string, GfxFactory, std::less<>>& backends() {
  static std::map<std::string, GfxFactory, std::less<>> all;
  return all;
}

class FolderStore : public SaveStore {
 public:
  explicit FolderStore(std::string folder) : folder_(std::move(folder)) {}
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override {
    std::ifstream in(fs::path(folder_) / name, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
  }
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override {
    std::error_code ec;
    fs::create_directories(folder_, ec);
    std::ofstream out(fs::path(folder_) / name, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    out.flush();
    return bool(out);
  }
  bool remove(const std::string& name) override {
    std::error_code ec;
    return fs::remove(fs::path(folder_) / name, ec);
  }

 private:
  std::string folder_;
};

// A desktop with nothing behind it: saves in a folder, one local player, no store and no network.
class FolderPlatform : public Platform, Users, Controllers, Achievements, Online {
 public:
  FolderPlatform() : store_(make_folder_store("keel-saves")) {}
  std::string name() const override { return "folder"; }
  SaveStore& saves() override { return *store_; }
  Users& users() override { return *this; }
  Controllers& controllers() override { return *this; }
  Achievements& achievements() override { return *this; }
  Online& online() override { return *this; }
  void on_lifecycle(std::function<void(Lifecycle)>) override {}
  std::vector<User> signed_in() override { return {{"local", "Player"}}; }
  int count() override { return 0; }
  bool read(int, Pad&) override { return false; }
  bool unlock(const std::string&) override { return false; }
  bool unlocked(const std::string&) override { return false; }
  bool available() override { return false; }

 private:
  std::unique_ptr<SaveStore> store_;
};

std::unique_ptr<Platform> make_folder() { return std::make_unique<FolderPlatform>(); }

}  // namespace

bool register_platform(std::string_view name, PlatformFactory factory) {
  platforms().insert_or_assign(std::string(name), factory);
  return true;
}
bool register_gfx_backend(std::string_view name, GfxFactory factory) {
  backends().insert_or_assign(std::string(name), factory);
  return true;
}
std::unique_ptr<Platform> make_platform(std::string_view name) {
  if (name == "folder") return make_folder();
  auto hit = platforms().find(name);
  return hit == platforms().end() ? nullptr : hit->second();
}
std::unique_ptr<gpu::Gfx> make_gfx_backend(std::string_view name) {
  auto hit = backends().find(name);
  return hit == backends().end() ? nullptr : hit->second();
}
std::vector<std::string> platform_names() {
  std::vector<std::string> out{"folder"};
  for (const auto& [name, factory] : platforms()) out.push_back(name);
  return out;
}
std::vector<std::string> gfx_backend_names() {
  std::vector<std::string> out;
  for (const auto& [name, factory] : backends()) out.push_back(name);
  return out;
}
std::unique_ptr<SaveStore> make_folder_store(std::string folder) { return std::make_unique<FolderStore>(std::move(folder)); }

}  // namespace keel::platform
