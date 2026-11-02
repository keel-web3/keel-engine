#include "keel/platform/desktop.hpp"

#include <SDL3/SDL.h>

namespace keel::platform {

namespace {

// A save lands in the folder first. On Steam it would then go to the cloud too; the stub says no, and the folder copy stands.
class SteamStore final : public SaveStore {
 public:
  SteamStore(std::unique_ptr<SaveStore> local, SteamCloud& cloud) : local_(std::move(local)), cloud_(cloud) {}
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override { return local_->read(name, out) || cloud_.get(name, out); }
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override {
    if (!local_->write(name, bytes)) return false;
    cloud_.put(name, bytes);
    return true;
  }
  bool remove(const std::string& name) override { return local_->remove(name); }

 private:
  std::unique_ptr<SaveStore> local_;
  SteamCloud& cloud_;
};

}  // namespace

class DesktopPlatform::Counted final : public SaveStore {
 public:
  Counted(std::unique_ptr<SaveStore> inner, DesktopPlatform& p) : inner_(std::move(inner)), p_(p) {}
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override { return inner_->read(name, out) && ++p_.reads_; }
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override { return inner_->write(name, bytes) && ++p_.writes_; }
  bool remove(const std::string& name) override { return inner_->remove(name); }

 private:
  std::unique_ptr<SaveStore> inner_;
  DesktopPlatform& p_;
};

std::string desktop_save_folder(const std::string& org, const std::string& app) {
  char* path = SDL_GetPrefPath(org.c_str(), app.c_str());
  if (path == nullptr) return "";
  std::string out = std::string(path) + "saves";
  SDL_free(path);
  return out;
}

DesktopPlatform::DesktopPlatform(std::string name, std::string folder) : name_(std::move(name)), folder_(std::move(folder)) {
  std::unique_ptr<SaveStore> local = make_folder_store(folder_);
  if (name_ == "steam") {
    cloud_ = std::make_unique<SteamCloud>();
    local = std::make_unique<SteamStore>(std::move(local), *cloud_);
  }
  store_ = std::make_unique<Counted>(std::move(local), *this);
}

bool DesktopPlatform::read(int index, Pad& out) {
  if (index < 0 || index >= int(pads_.size())) return false;
  out = pads_[std::size_t(index)];
  return true;
}

}  // namespace keel::platform
