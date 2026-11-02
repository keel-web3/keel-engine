// The desktop platform layer: Mac, Windows and Linux, plain or on Steam. Saves land in the player's own folder, keys and pads are
// the controllers, and closing the window is the one lifecycle event that matters.
//
// Steam here is a stub: no Steamworks SDK, no app id, no account. Saves land in the same folder and the cloud answers "off".
// A Steam build that wants Steam Cloud puts the folder under Steam's Auto-Cloud, or replaces SteamCloud with ISteamRemoteStorage.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "keel/platform/platform.hpp"

namespace keel::platform {

/** Where Steam Cloud would carry a save. Every call answers "not here" until a build links Steamworks. */
class SteamCloud {
 public:
  virtual ~SteamCloud() = default;
  virtual bool available() { return false; }
  /** Why not, in words, for a log line. */
  virtual std::string why() { return "Steam Cloud is off: this build has no Steamworks SDK and no app id"; }
  virtual bool put(const std::string&, const std::vector<std::uint8_t>&) { return false; }
  virtual bool get(const std::string&, std::vector<std::uint8_t>&) { return false; }
};

/** The player's own folder for this game's saves: Application Support on a Mac, AppData\Roaming on Windows, ~/.local/share on
    Linux. Empty if the system won't give one. `org` and `app` name it. */
std::string desktop_save_folder(const std::string& org, const std::string& app);

class DesktopPlatform final : public Platform, Users, Controllers, Achievements, Online {
 public:
  /** `name` is "desktop" or "steam". */
  DesktopPlatform(std::string name, std::string folder);
  std::string name() const override { return name_; }
  SaveStore& saves() override { return *store_; }
  Users& users() override { return *this; }
  Controllers& controllers() override { return *this; }
  Achievements& achievements() override { return *this; }
  Online& online() override { return *this; }
  void on_lifecycle(std::function<void(Lifecycle)> handler) override { handler_ = std::move(handler); }
  std::vector<User> signed_in() override { return {{"local", "Player"}}; }
  int count() override { return int(pads_.size()); }
  bool read(int index, Pad& out) override;
  bool unlock(const std::string&) override { return false; }
  bool unlocked(const std::string&) override { return false; }
  bool available() override { return false; }

  const std::string& folder() const { return folder_; }
  /** Entries read whole and written whole since start, for the run's log. */
  int reads() const { return reads_; }
  int writes() const { return writes_; }
  SteamCloud* cloud() { return cloud_.get(); }
  /** The shell's pads, the keyboard first. */
  void set_pads(std::vector<Pad> pads) { pads_ = std::move(pads); }
  void tell(Lifecycle state) {
    if (handler_) handler_(state);
  }

 private:
  std::string name_, folder_;
  class Counted;
  std::unique_ptr<SaveStore> store_;
  std::unique_ptr<SteamCloud> cloud_;
  int reads_ = 0, writes_ = 0;
  std::vector<Pad> pads_;
  std::function<void(Lifecycle)> handler_;
};

}  // namespace keel::platform
