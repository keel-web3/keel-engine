// Which target a build is for, and what that does to the source.
#pragma once
#include <string>
#include <vector>

#include "project.hpp"

namespace molten {

// An `anim` is two consts, NAME_frames and NAME_views, so a rule, a draw and a target's fix all reach one value.
void expand_anims(Module& module, Diagnostics& diags);

// Set once a command knows it. load_project applies it, so every tool sees the same game.
void set_active_target(const std::string& name);
const std::string& active_target();
// The machine a build is for, by profile id, once set_active_build or set_active_section named one. Empty otherwise.
const std::string& active_machine();
// A console inside a class: load_project applies its `target` block on top of the class's cut. Empty for none.
void set_active_fix(const std::string& name);
const std::string& active_fix();

// A build for one machine of a class with a shared cut: the class's section, then the machine's own on top, which wins.
// The active target becomes the class's cut name, so `keep n64 N` and the rest read as they always have.
void set_active_build(const std::string& cls, const std::string& machine);
// One name as a build would read it: a machine of a class with a cut plays its class's section under its own, a class
// name plays its class, and any other name plays that section alone. `check` and a replay's `target` go through this.
void set_active_section(const std::string& name);
// The section a game writes for a class: its id with no hyphen, since a section name is one word. Empty with no cut.
std::string class_section(const std::string& cls);
// The class a section name stands for, by its class spelling, or empty.
std::string class_of_section(const std::string& name);

// `fmt --sections`: in a file that names no class, each old cut name becomes its class's section, one copy per class that
// shares the cut (`target n64` is early3d, fixedgpu and earlyshaders), so every build takes what it took. Returns how many.
int rename_sections(const std::string& text, Module& module);

// While on, a build takes no section at all: the shared game as this machine would run it. `molten support` reads it.
void set_bare_build(bool on);

// What's active now, put back when it goes: for a tool that plays other targets in between, as a play build's class views do.
class KeepActive {
 public:
  KeepActive();
  ~KeepActive();
  KeepActive(const KeepActive&) = delete;
  KeepActive& operator=(const KeepActive&) = delete;

 private:
  std::string target_, cls_, machine_, fix_;
  bool bare_ = false;
};

void apply_target(Project& project, const std::string& target, Diagnostics& diags);
std::vector<std::string> targets_in(const Project& project);

}  // namespace molten
