// A play build's saved states: the editor keeps a copy of the game every few hundred ticks, so `g` goes back by putting the
// nearest one back and stepping on, and `S FILE` / `L FILE` save and load one as molten-state@1. MOLTEN.md, "Saved states
// (M13)". A shipping build never asks for any of this, so its bytes are what they were.
#pragma once
#include <string>
#include <vector>

#include "lower_cpp.hpp"

namespace molten {

// molten_state.hpp, which a play build's game.cpp includes last: molten_game::hold and put, a copy of everything a tick
// reads, held_text and held_read (the same as text, for a state saved with no tape), and the C calls that write and read a
// state file. `inputs` are the host's input slots, `entry` the entry's file name, `walk` each World member's fields.
std::string state_header_cpp(const std::vector<WorldInput>& inputs, const std::string& entry, const std::vector<std::pair<std::string, std::vector<std::string>>>& walk);

// The same hold and put for game.ts and game.js, after their `tune`.
std::string state_ts();

// What a play build starts from: start.json, molten-start@1, the inputs a replay of the game gives at frame 0, which the desktop
// host plays in at tick 0 so a game opens in the editor as its replay does (ship.mol with its ships flying). The replay is the
// project's `replay` in molten.json; else, in the entry's replays folder, ENTRY.replay.json, ENTRY.run.json, then the first
// .replay.json or .run.json by name whose "entry" is this one. Empty when there's none: the game starts with no inputs.
std::string start_json(const std::string& entry);

}  // namespace molten
