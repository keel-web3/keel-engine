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
// A console inside a class: load_project applies its `target` block on top of the class's cut. Empty for none.
void set_active_fix(const std::string& name);
const std::string& active_fix();

void apply_target(Project& project, const std::string& target, Diagnostics& diags);
std::vector<std::string> targets_in(const Project& project);

}  // namespace molten
