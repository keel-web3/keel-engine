// A path names one thing, or a set of things, at any depth: tree(type: oak, seed: 7, age: 40).branch[2].art.level[low].
// The thing's name, then its arguments, then a chain of parts with optional indexes. A selector may leave arguments open, and write
// `each` or a range a..b. A key can't: every argument it has is pinned.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace keel::generate {

struct Segment {
  std::string name;
  /** "" for none. */
  std::string index;
  bool operator==(const Segment&) const = default;
};

struct Path {
  std::string thing;
  /** Sorted by name, so the same arguments in any order are one path. */
  std::map<std::string, std::string> args;
  std::vector<Segment> segments;
  bool operator==(const Path&) const = default;
};

Path parse_path(std::string_view text);
/** thing(a:1,b:2).part[3], one spelling for one path. */
std::string path_text(const Path& path);
/** The part after the arguments: part[3].art.level[low]. */
std::string segments_text(const Path& path);

/** A range argument, "1..100", read as whole numbers. False when `value` isn't one. */
bool parse_range(std::string_view value, long long& lo, long long& hi);
/** A selector's argument against a pinned value: same text, `each`, or a range holding it. */
bool arg_matches(std::string_view wanted, std::string_view value);
/** Does the selector take in this path? Open arguments take anything, and a selector's segments must be a prefix of the path's, in order. */
bool selects(const Path& selector, const Path& path);
/** More pinned arguments and a deeper part make a selector more specific. Compare with >. */
long long specificity(const Path& selector);

/** sha256 of canonical JSON {"args":...,"engine":...,"path":...}, as hex. `packages/keel/src/generate-key.ts` is its twin. */
std::string cache_key(const Path& path, const std::map<std::string, std::string>& args, std::string_view engine_digest);

}  // namespace keel::generate
