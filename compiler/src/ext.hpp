// M19: the game side of the editor's extensions, keel-editor-ext@1. An extension's keel-extension.json is the editor's
// (keel-editor@1); its `engine` object is molten's. This file checks that object against a game, strictly (an unknown field
// is refused with its path), and turns one or more checked extensions into what a play build carries: molten_ext_link.hpp,
// which reads the game's tables through the walker and nothing else, and extensions.json, the plan the host plays it by.
// The checker is native/platform/desktop/src/ext_check.hpp, shared with the host, which loads an extension live with it;
// the host's half is editor_ext.hpp: feeds, views on their own layer, and `engine.*` commands, each a fixed op. Nothing
// of an extension runs in the game. `molten ext check|list|inspect` are the tools.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace molten {

struct Args;
struct Project;

// What a play build carries (M19): molten_ext_link.hpp, in every play build, with the game's facts and a reader over
// every column, so the host can load an extension live (`ext load PATH`); and the plan of the extensions built in with
// `--ext DIR`, if any, for extensions.json. On a problem with one, it reports it (as `molten ext check` would) and sets
// `failed`. A shipping build never calls this.
struct ExtBuild {
  std::string header, plan;
  bool failed = false;
};
ExtBuild ext_build(const Project& project, const std::string& entry, const std::string& tunables, const std::vector<std::string>& exts, bool json);

// `molten ext check DIR|MANIFEST`, `molten ext list ENTRY`, `molten ext inspect ENTRY KIND --ext DIR`.
int run_ext(const Args& a);

}  // namespace molten
