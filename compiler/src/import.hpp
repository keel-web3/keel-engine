// `molten import`: a PNG, GLB/glTF, TTF/OTF, WAV or OGG made ready for every class, with its settings in a sidecar,
// X.import.json (molten-import@1), and its outputs cached by digest. See import.cpp.
#pragma once
#include <cstdint>
#include <string>

#include "tools.hpp"

namespace molten {

int run_import(const Args& a);

// A file's sidecar: PATH.import.json.
std::string import_sidecar(const std::string& path);
bool is_import_sidecar(const std::string& path);

// For a build: a file part's size and fnv-1a 64 from its sidecar, for the class being built (modern when none is).
// False when the file has no sidecar or it's stale, and the build weighs the raw file as it always has.
bool import_facts(const std::string& path, uint64_t& size, uint64_t& digest);

// For `molten assets`: what the editor shows of an imported file.
struct ImportView {
  bool found = false;      // It has a sidecar that reads.
  bool fresh = false;      // Its source and settings are what made its outputs.
  std::string json;        // {"kind",...,"settings","classes","outcomes","fresh"} for the asset's "import" field.
  std::string thumbnail;   // Its thumbnail's path in the cache, or empty.
  std::string why;         // Why it isn't fresh, or has no thumbnail.
};
ImportView import_view(const std::string& path);
// Makes the thumbnail if it isn't in the cache, from a fresh sidecar. False with why when it can't.
bool import_thumbnail(const std::string& path, std::string& png, bool& made, std::string& why);

}  // namespace molten
