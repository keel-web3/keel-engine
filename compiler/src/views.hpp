// A play build's class views: inside the editor the desktop host can draw the game as one device class draws it, at that
// class's size and colours and with the lines its pipeline drops left out, while the game plays the same rules, the same
// tape and the same ticks as the modern view, so the digest is the same in every view. MOLTEN.md, "Class views (EW)".
// A shipping build never asks for any of this, so its bytes are what they were.
#pragma once
#include <string>

#include "lower_cpp.hpp"

namespace molten {

struct Project;

// The lowerer's spelling of a stored member, for play-view access.
std::string view_cpp_member(const std::string& name);

// What a play build writes for its views, from the lines its lowering gated (Reached::views):
//   molten_view.hpp       each module's header reads it: mol_view::on, the gate every draw, show and screen asks first
//   molten_view_link.hpp  game.cpp includes it after the game: the C calls the desktop host makes (keel_view_*)
//   views.json            molten-views@1, beside tunables.json: each line, and each class and machine the build can draw as
// A class's rules come from `molten support` for one machine of it: the first molten.json enables, else gbc, snes, n64,
// ps2, ps3 and steam-mac. Each machine molten.json enables can be drawn as too, by its own id.
void view_files(const ViewLines& views, const Project& project, const std::string& entry, std::string& header, std::string& link, std::string& json);

// `molten places ENTRY [--json]`: where the editor can put the game, as molten-places@1. The play build's own: `start`, each
// screen (a menu) and each value of a state's enum var (a scene), each reached with `P NAME` on the link; and what's kept
// beside it: molten-state@1 files (`L FILE`), the editor's moments (tapes/moments.json: `l TAPE`, then `g TICK`), and levels.
struct Args;
int run_places(const Args& a);

}  // namespace molten
