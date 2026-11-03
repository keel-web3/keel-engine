// Scopes wider than one class: `target all`, the named groups and `target where FILTER`, read from each profile's facts.
// A filter is small: compare facts, `and`, `or`, `not`, `in [..]`. `bits <= 8`, `height <= 240 and draws == tiles`.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace molten {

struct TargetProfile;

// `all`, `3d`, `2d`, `retro`, `handheld`.
bool is_group(const std::string& name);
// The filter a named group stands for. `all` has none: it reaches every target.
std::string group_filter(const std::string& name);
const std::vector<std::string>& group_names();

// Why a filter doesn't read, or empty when it does.
std::string filter_problem(const std::string& text);
// Whether a target's facts pass. `read` gets each fact the filter looked at, with this target's value.
bool filter_matches(const std::string& text, const TargetProfile& t, std::map<std::string, std::string>* read = nullptr);

// A section's scope: `all`, a group, or `where FILTER`. Empty for a class or machine section.
// `reaches` says whether it reaches a target, and fills `read` as filter_matches does.
bool scope_reaches(const std::string& name, const std::string& filter, const TargetProfile& t, std::map<std::string, std::string>* read = nullptr);
// The fact as text: "160", "tiles", "true", "any".
std::string fact_text(const TargetProfile& t, const std::string& fact);
const std::vector<std::string>& fact_names();

}  // namespace molten
