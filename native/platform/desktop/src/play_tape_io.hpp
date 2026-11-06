#pragma once
#include "play_tape.hpp"
#include "keel/platform/atomic_file.hpp"

namespace keel_tape {
inline std::string save(const std::filesystem::path& file, const std::string& text) {
  Tape checked;
  std::istringstream input(text);
  if (const std::string why = read(input, checked); !why.empty()) return why;
  std::string why;
  return keel::platform::write_atomic(file, text, why) ? "" : "it couldn't be written there: " + why;
}
}  // namespace keel_tape
