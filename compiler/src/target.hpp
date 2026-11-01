// Which target a build is for, and what that does to the source.
#pragma once
#include <string>
#include <vector>

#include "project.hpp"

namespace molten {

// Set once a command knows it. load_project applies it, so every tool sees the same game.
void set_active_target(const std::string& name);
const std::string& active_target();

void apply_target(Project& project, const std::string& target, Diagnostics& diags);
std::vector<std::string> targets_in(const Project& project);

}  // namespace molten
