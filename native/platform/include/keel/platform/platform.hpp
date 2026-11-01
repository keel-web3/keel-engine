// keel::platform: the one interface a target's platform layer gives the engine. Saves, users, controllers, achievements
// and trophies, online, suspend and resume. A console's pack adds its own, so nothing here names a console's API.
//
//   auto platform = keel::platform::make_platform("folder");
//   keel::platform::SaveSlots slots(platform->saves(), "ledger");
//
// Console rules: the C++ engine generates no code at run time and runs no WASM or JS on a console, and generation results
// are written only through saves() here.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace keel::gpu {
class Gfx;
}

namespace keel::platform {

/** Where a save lands: a folder, a console's save API, browser storage, battery RAM. Each entry is whole bytes by name. */
class SaveStore {
 public:
  virtual ~SaveStore() = default;
  /** False if it isn't there or can't be read. */
  virtual bool read(const std::string& name, std::vector<std::uint8_t>& out) = 0;
  /** False if it didn't land. A false here may have left a torn entry, which is why saves go to a second slot first. */
  virtual bool write(const std::string& name, const std::vector<std::uint8_t>& bytes) = 0;
  virtual bool remove(const std::string& name) = 0;
};

struct User {
  std::string id, name;
};
class Users {
 public:
  virtual ~Users() = default;
  virtual std::vector<User> signed_in() = 0;
};

/** One pad's state. Buttons and sticks are in one layout on every target; a pack maps its console's onto it. */
struct Pad {
  std::uint32_t buttons = 0;
  float left_x = 0, left_y = 0, right_x = 0, right_y = 0;
};
class Controllers {
 public:
  virtual ~Controllers() = default;
  virtual int count() = 0;
  /** False if there's no pad at that place. */
  virtual bool read(int index, Pad& out) = 0;
};

/** Achievements on Steam and Xbox, trophies on PlayStation. */
class Achievements {
 public:
  virtual ~Achievements() = default;
  /** False if this target has none, or the id isn't one. */
  virtual bool unlock(const std::string& id) = 0;
  virtual bool unlocked(const std::string& id) = 0;
};

class Online {
 public:
  virtual ~Online() = default;
  virtual bool available() = 0;
};

enum class Lifecycle : std::uint8_t { running, suspending, resumed, quitting };

class Platform {
 public:
  virtual ~Platform() = default;
  virtual std::string name() const = 0;
  virtual SaveStore& saves() = 0;
  virtual Users& users() = 0;
  virtual Controllers& controllers() = 0;
  virtual Achievements& achievements() = 0;
  virtual Online& online() = 0;
  /** Called on the engine's thread, before suspend's deadline. A save must land inside it. */
  virtual void on_lifecycle(std::function<void(Lifecycle)> handler) = 0;
};

using PlatformFactory = std::unique_ptr<Platform> (*)();
using GfxFactory = std::unique_ptr<gpu::Gfx> (*)();

/** A pack's platform layer and keel_gpu backend join here, at start-up, by name. The answer lets it run from a static. */
bool register_platform(std::string_view name, PlatformFactory factory);
bool register_gfx_backend(std::string_view name, GfxFactory factory);
/** Null if nothing has that name. "folder" is always there. */
std::unique_ptr<Platform> make_platform(std::string_view name);
std::unique_ptr<gpu::Gfx> make_gfx_backend(std::string_view name);
std::vector<std::string> platform_names();
std::vector<std::string> gfx_backend_names();

/** A SaveStore over one folder, for desktops and tests. */
std::unique_ptr<SaveStore> make_folder_store(std::string folder);

}  // namespace keel::platform
