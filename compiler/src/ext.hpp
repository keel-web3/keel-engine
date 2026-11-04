// M19: the game side of the editor's extensions, keel-editor-ext@1. An extension's keel-extension.json is the editor's
// (keel-editor@1); its `engine` object is molten's. This file checks that object against a game, strictly (an unknown field
// is refused with its path), and turns one or more checked extensions into what a play build carries: molten_ext_link.hpp,
// which reads the game's tables through the walker and nothing else, and extensions.json, the plan the host plays it by.
// The host's half is native/platform/desktop/src/editor_ext.hpp: feeds, views on their own layer, and `engine.*` commands,
// each a fixed op. Nothing of an extension runs in the game. `molten ext check|list|inspect` are the tools.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace molten {

struct Args;

inline constexpr const char* kExtApi = "keel-editor-ext@1";

// What a play build carries for its extensions (`molten build --play --ext DIR`): the header, extensions.json, and errors.
struct ExtBuild {
  std::string header, plan;
  bool failed = false;
};
// Checks each extension (a folder or its keel-extension.json) against the game at `entry` and joins them. On a problem it
// reports it (as `molten ext check` would) and sets `failed`. No extensions gives nothing, so a play build without
// `--ext` is what it was.
ExtBuild ext_build(const std::string& entry, const std::vector<std::string>& exts, bool json);

// `molten ext check DIR|MANIFEST`, `molten ext list ENTRY`, `molten ext inspect ENTRY KIND --ext DIR`, `molten ext lines`.
int run_ext(const Args& a);

}  // namespace molten
