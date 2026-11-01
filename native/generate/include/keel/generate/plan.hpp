// `prepare`: the mode and pooling for chosen paths, and `fix`: a change for one target. Both are read as lines, the words a Molten block uses:
//
//   flora.plant(type: each).art.level[low]   generate: first_run  pool
//   flora.plant(type: boxwood, seed: 1..100) generate: on_load    pool: 1048576
//   flora.atlas(seed: 7)                     generate: build      texture: exact
//
//   flora.atlas.art.texture size: 256
//   flora.plant.art.level[tiles] = my.tiles(size: 16, colours: 4)
//
// Everything not named stays at the target's mode. Prepare is a hint on speed and never changes bits. A fix does change bits, for that one target.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "keel/generate/path.hpp"

namespace keel::generate {

enum class Mode { live, on_load, first_run, build };
Mode parse_mode(std::string_view text);
std::string_view mode_name(Mode mode);

struct PrepareLine {
  Path selector;
  std::optional<Mode> mode;
  bool pool = false;
  /** Bytes this line may hold in the pool. 0 is the engine's budget. */
  long long pool_bytes = 0;
  /** "", "exact" or "live". A live texture is made per card, so it never reaches a cache. */
  std::string texture;
};
PrepareLine parse_prepare_line(std::string_view line);

/** The most specific line wins. Lines with one selector are refused, and of two lines that tie, the first listed wins. */
class Plan {
 public:
  Plan() = default;
  explicit Plan(std::vector<PrepareLine> lines);
  const PrepareLine* find(const Path& path) const;
  const std::vector<PrepareLine>& lines() const { return lines_; }

 private:
  std::vector<PrepareLine> lines_;
};

struct FixLine {
  Path selector;
  /** Set by `size: 256`, `view: top`, and the arguments of `= name(...)`. */
  std::map<std::string, std::string> args;
  /** The source that replaces this path, or "". */
  std::string replace;
};
FixLine parse_fix_line(std::string_view line);

}  // namespace keel::generate
