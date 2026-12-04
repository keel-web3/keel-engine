#include "keel/generate/plan.hpp"

#include <set>

#include <algorithm>
#include <charconv>

#include "keel/generate/error.hpp"

namespace keel::generate {
namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

/** Where the path ends: the first space outside its parentheses. */
std::size_t path_end(std::string_view line) {
  int depth = 0;
  for (std::size_t i = 0; i < line.size(); i += 1) {
    if (line[i] == '(') depth += 1;
    if (line[i] == ')') depth -= 1;
    if (line[i] == ' ' && depth == 0) return i;
  }
  return line.size();
}

/** key: value pairs, and bare words as key: "". */
std::vector<std::pair<std::string, std::string>> words_of(std::string_view rest, std::string_view code, std::string_view line) {
  std::vector<std::pair<std::string, std::string>> out;
  rest = trim(rest);
  while (!rest.empty()) {
    const std::size_t end = rest.find_first_of(" \t,");
    std::string_view word = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : trim(rest.substr(end + 1));
    if (word.empty()) continue;
    if (word.back() != ':') { out.emplace_back(word, ""); continue; }
    word.remove_suffix(1);
    const std::size_t next = rest.find_first_of(" \t,");
    const std::string_view value = rest.substr(0, next);
    if (value.empty()) fail(code, std::string(line));
    out.emplace_back(word, value);
    rest = next == std::string_view::npos ? std::string_view() : trim(rest.substr(next + 1));
  }
  return out;
}

}  // namespace

Mode parse_mode(std::string_view t) {
  if (t == "live") return Mode::live;
  if (t == "on_load") return Mode::on_load;
  if (t == "first_run") return Mode::first_run;
  if (t == "build") return Mode::build;
  fail("GEN207", std::string(t));
}

std::string_view mode_name(Mode mode) {
  switch (mode) {
    case Mode::live: return "live";
    case Mode::on_load: return "on_load";
    case Mode::first_run: return "first_run";
    case Mode::build: return "build";
  }
  return "live";
}

PrepareLine parse_prepare_line(std::string_view text) {
  const std::string_view line = trim(text);
  const std::size_t end = path_end(line);
  PrepareLine out;
  out.selector = parse_path(line.substr(0, end));
  bool any = false;
  for (const auto& [key, value] : words_of(line.substr(end), "GEN203", line)) {
    any = true;
    if (key == "generate") out.mode = parse_mode(value);
    else if (key == "pool" && value.empty()) out.pool = true;
    else if (key == "pool") {
      out.pool = true;
      const auto r = std::from_chars(value.data(), value.data() + value.size(), out.pool_bytes);
      if (r.ec != std::errc() || r.ptr != value.data() + value.size() || out.pool_bytes <= 0) fail("GEN203", std::string(line));
    } else if (key == "texture" && (value == "exact" || value == "live")) out.texture = value;
    else fail("GEN203", std::string(line));
  }
  if (!any) fail("GEN203", std::string(line));
  return out;
}

Plan::Plan(std::vector<PrepareLine> lines) : lines_(std::move(lines)) {
  for (std::size_t i = 0; i < lines_.size(); i += 1) {
    for (std::size_t j = i + 1; j < lines_.size(); j += 1) {
      if (lines_[i].selector == lines_[j].selector) fail("GEN204", path_text(lines_[i].selector));
    }
  }
}

const PrepareLine* Plan::find(const Path& path) const {
  const PrepareLine* best = nullptr;
  long long score = -1;
  for (const PrepareLine& line : lines_) {
    if (!selects(line.selector, path)) continue;
    const long long s = specificity(line.selector);
    if (s > score) { best = &line; score = s; }
  }
  return best;
}

FixLine parse_fix_line(std::string_view text) {
  const std::string_view line = trim(text);
  const std::size_t end = path_end(line);
  FixLine out;
  try {
    out.selector = parse_path(line.substr(0, end));
  } catch (const Error&) {
    fail("GEN209", std::string(line));
  }
  bool motion = false, camera = false;
  for (const Segment& s : out.selector.segments) {
    if (s.name == "rule" || s.name == "sound") fail("GEN208", std::string(line));
    motion = motion || s.name == "anim";
    camera = camera || s.name == "camera";
  }
  // `game` is behaviour, so only its camera can be reached from here.
  if (out.selector.thing == "game" && !camera) fail("GEN208", std::string(line));
  std::string_view rest = trim(line.substr(end));
  if (rest.empty()) fail("GEN209", std::string(line));
  if (rest.front() == '=') {
    rest = trim(rest.substr(1));
    const std::size_t open = rest.find('(');
    if (rest.empty() || (open != std::string_view::npos && rest.back() != ')')) fail("GEN209", std::string(line));
    out.replace = std::string(rest.substr(0, open));
    if (open != std::string_view::npos) {
      std::string_view inner = rest.substr(open + 1, rest.size() - open - 2);
      // Molten writes the identity first. It's implied here: a source always reads the thing's own arguments.
      if (inner.starts_with("identity")) { inner.remove_prefix(8); inner = trim(inner); if (inner.starts_with(',')) inner.remove_prefix(1); }
      for (auto& [key, value] : words_of(inner, "GEN209", line)) {
        if (value.empty()) fail("GEN209", std::string(line));
        out.args[key] = value;
      }
    }
    return out;
  }
  for (auto& [key, value] : words_of(rest, "GEN209", line)) {
    if (value.empty()) fail("GEN209", std::string(line));
    out.args[key] = value;
  }
  // What animation and cameras can be told. The same words as Molten's, so a line means one thing in both.
  if (motion || camera) {
    for (const auto& [key, value] : out.args) {
      static const std::set<std::string> views = {"one", "four", "eight", "sixteen", "top", "side"};
      const bool frames = motion && key == "frames" && !value.empty() && value.find_first_not_of("0123456789") == std::string::npos && value != "0" && value.size() < 6;
      if (!frames && !(key == "view" && views.count(value))) fail("GEN209", std::string(line));
    }
  }
  return out;
}

}  // namespace keel::generate
