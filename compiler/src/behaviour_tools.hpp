// Behaviour edit routing and schema CLI; declaration/runtime contracts stay in behaviours.hpp.
#pragma once
#include "behaviours.hpp"
#include "tools.hpp"

namespace molten {
bool is_behaviour_op(const LJ& op);
std::string apply_behaviour_op(const Project& project, Level& level, LJ& op);
int route_behaviour_edit(Args args);
int run_behaviours(const Args& args);
}
