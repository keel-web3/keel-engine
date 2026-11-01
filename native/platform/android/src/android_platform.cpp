#include "keel/platform/android.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <map>

namespace fs = std::filesystem;

namespace keel::platform {

namespace {

class AppStore : public SaveStore {
 public:
  explicit AppStore(std::string folder) : folder_(std::move(folder)) {}
  bool read(const std::string& name, std::vector<std::uint8_t>& out) override {
    const int fd = ::open(path(name).c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.clear();
    std::uint8_t chunk[16384];
    ssize_t got = 0;
    while ((got = read_some(fd, chunk, sizeof chunk)) > 0) out.insert(out.end(), chunk, chunk + got);
    ::close(fd);
    return got == 0;
  }
  // A bad write only ever touches this one slot: SaveSlots keeps the other.
  bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) override {
    std::error_code ec;
    fs::create_directories(folder_, ec);
    const int fd = ::open(path(name).c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    std::size_t done = 0;
    while (done < bytes.size()) {
      const ssize_t put = ::write(fd, bytes.data() + done, bytes.size() - done);
      if (put < 0 && errno == EINTR) continue;
      if (put <= 0) break;
      done += static_cast<std::size_t>(put);
    }
    const bool landed = done == bytes.size() && ::fsync(fd) == 0;
    return ::close(fd) == 0 && landed;
  }
  bool remove(const std::string& name) override {
    std::error_code ec;
    return fs::remove(path(name), ec);
  }

 private:
  static ssize_t read_some(int fd, std::uint8_t* to, std::size_t size) {
    for (;;) {
      const ssize_t got = ::read(fd, to, size);
      if (got >= 0 || errno != EINTR) return got;
    }
  }
  std::string path(const std::string& name) const { return folder_ + "/" + name; }
  std::string folder_;
};

// Pad.buttons has one bit a button, in SDL's order: the one layout every target gives it.
class Android final : public AndroidPlatform, Users, Controllers, Achievements, Online {
 public:
  Android() {
    const char* base = SDL_GetAndroidInternalStoragePath();
    store_ = make_app_store(std::string(base != nullptr ? base : ".") + "/saves");
    engine_thread_ = SDL_GetCurrentThreadID();
    SDL_AddEventWatch(watch, this);
  }
  ~Android() override {
    SDL_RemoveEventWatch(watch, this);
    for (const auto& [id, pad] : pads_) SDL_CloseGamepad(pad);
  }
  std::string name() const override { return "android"; }
  SaveStore& saves() override { return *store_; }
  Users& users() override { return *this; }
  Controllers& controllers() override { return *this; }
  Achievements& achievements() override { return *this; }
  Online& online() override { return *this; }
  void on_lifecycle(std::function<void(Lifecycle)> handler) override { lifecycle_ = std::move(handler); }

  void take_event(const SDL_Event& e) override {
    switch (e.type) {
      case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_Gamepad* pad = SDL_OpenGamepad(e.gdevice.which)) pads_[e.gdevice.which] = pad;
        break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        if (const auto at = pads_.find(e.gdevice.which); at != pads_.end()) SDL_CloseGamepad(at->second), pads_.erase(at);
        break;
      // Java's thread sends this one, so it waits for the engine's next look at the queue.
      case SDL_EVENT_TERMINATING: tell(Lifecycle::quitting); break;
      default: break;
    }
  }

  std::vector<User> signed_in() override { return {{"local", "Player"}}; }
  int count() override { return static_cast<int>(pads_.size()); }
  bool read(int index, Pad& out) override {
    if (index < 0 || index >= count()) return false;
    SDL_Gamepad* pad = std::next(pads_.begin(), index)->second;
    out = Pad{};
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && b < 32; b += 1) {
      if (SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(b))) out.buttons |= 1u << b;
    }
    const auto axis = [&](SDL_GamepadAxis a) { return static_cast<float>(SDL_GetGamepadAxis(pad, a)) / 32767.0f; };
    out.left_x = axis(SDL_GAMEPAD_AXIS_LEFTX), out.left_y = axis(SDL_GAMEPAD_AXIS_LEFTY);
    out.right_x = axis(SDL_GAMEPAD_AXIS_RIGHTX), out.right_y = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    return true;
  }
  // No store account yet: Play Games achievements come with the owner's.
  bool unlock(const std::string&) override { return false; }
  bool unlocked(const std::string&) override { return false; }
  bool available() override { return false; }

 private:
  // The engine's thread sleeps inside SDL's event pump while the app is away, so a queued event would only come out after resume, too late
  // to save. A watch runs as the event is sent, on that thread, before it sleeps.
  static bool SDLCALL watch(void* self, SDL_Event* e) {
    auto* me = static_cast<Android*>(self);
    if (SDL_GetCurrentThreadID() != me->engine_thread_) return true;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) me->tell(Lifecycle::suspending);
    if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) me->tell(Lifecycle::resumed);
    return true;
  }
  void tell(Lifecycle state) {
    if (lifecycle_) lifecycle_(state);
  }
  std::unique_ptr<SaveStore> store_;
  std::function<void(Lifecycle)> lifecycle_;
  SDL_ThreadID engine_thread_ = 0;
  std::map<SDL_JoystickID, SDL_Gamepad*> pads_;
};

}  // namespace

std::unique_ptr<SaveStore> make_app_store(std::string folder) { return std::make_unique<AppStore>(std::move(folder)); }
std::unique_ptr<AndroidPlatform> make_android_platform() { return std::make_unique<Android>(); }

}  // namespace keel::platform
