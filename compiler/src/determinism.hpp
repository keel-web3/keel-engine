// `"deterministic"` in molten.json: whether a game's rules may read real-world input, the wall clock (`now`) and real
// randomness (`entropy()`). It's true unless molten.json says false, and a `targets` entry may say otherwise for what it
// names. The maths never changes with it: dmath, no fused multiply-add, the fixed tick and send order hold either way.
// Generation never reads either, whatever it says (MOL0430), so art stays the same for every key.
#pragma once
#include <string>
#include <vector>

#include "project_file.hpp"

namespace molten {

struct TargetProfile;

// What "deterministic" is for one build.
struct Determinism {
  bool value = true;
  std::string from = "project default";  // "project default", "target override" or "forced by target".
  std::string why;                        // What said so, in words.
  std::string machine, label;             // The machine it was worked out for, or empty for the project as written.
  bool clock = true, entropy = true;      // That machine's runtime has a wall clock, and real randomness. True with none.
  std::string refused;                    // molten.json asks false of a machine that's always deterministic: MOL0522's message.
};

// A profile's facts. `deterministic_only`: it proves a run by playing it again, as a KEEL Inline work on chain is, so it
// never takes false. `clock` and `entropy`: its runtime can read them. A profile that doesn't say takes its class's: a
// class whose cut lowers to C has neither, and the C++ and browser classes have both.
bool always_deterministic(const TargetProfile& t);
bool has_clock(const TargetProfile& t);
bool has_entropy(const TargetProfile& t);

// "deterministic" for this machine, or for the project as written when `t` is null. An entry naming the machine beats
// one naming its class, which beats one naming its lane, which beats the project's own.
Determinism determinism_for(const ProjectFile& p, const TargetProfile* t);

// The `targets` entry that names this machine most specifically among those `says` accepts: the machine, then its class,
// then its lane. Null when none does. "deterministic" and "weight" both resolve through it.
const ProjectTarget* most_specific(const ProjectFile& p, const TargetProfile& t, bool (*says)(const ProjectTarget&));

// "weight" for this machine, or for the project as written when `t` is null: the level of a piece with no word of its
// own and no parent or group that sets one. core (0) unless molten.json says. See weights.hpp.
struct WeightDefault {
  int value = 0;
  std::string from = "project default";  // "project default" or "target override".
  std::string why;
};
WeightDefault weight_default_for(const ProjectFile& p, const TargetProfile* t);

// The machines a name in molten.json's `targets` stands for: a target, every target of a class, or every target in a lane.
std::vector<const TargetProfile*> machines_named(const std::string& name);

// Every machine molten.json names by id that it asks false of, though it's always deterministic: MOL0522, one each.
std::vector<std::string> determinism_refusals(const ProjectFile& p);

// "true" or "false".
inline const char* truth(bool b) { return b ? "true" : "false"; }

}  // namespace molten
