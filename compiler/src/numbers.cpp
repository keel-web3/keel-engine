#include "numbers.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <tuple>

#include "check.hpp"
#include "parser.hpp"
#include "project.hpp"
#include "target.hpp"

namespace molten {

namespace {

using Key = std::tuple<int, int, int, int, std::string>;

std::string read_all(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

void gather(const std::string& path, std::set<Key>& fixes) {
  Project project;
  Diagnostics diags;
  if (!load_project({path}, project, diags)) return;
  check_project(project, diags);
  for (const NumberFix& f : project.number_fixes) {
    if (project.files[size_t(f.span.file)].path == path) fixes.insert({f.span.line, f.span.col, f.span.end_line, f.span.end_col, f.text});
  }
}

std::vector<size_t> line_starts(const std::string& text) {
  std::vector<size_t> starts = {0, 0};
  for (size_t i = 0; i < text.size(); i += 1) {
    if (text[i] == '\n') starts.push_back(i + 1);
  }
  return starts;
}

}  // namespace

int rewrite_numbers(const std::string& path) {
  int done = 0;
  for (int round = 0; round < 32; round += 1) {
    std::set<Key> fixes;
    set_active_target("");
    gather(path, fixes);
    std::vector<std::string> targets;
    {
      Project project;
      Diagnostics diags;
      if (load_project({path}, project, diags)) {
        check_project(project, diags);
        targets = targets_in(project);
      }
    }
    for (const std::string& t : targets) {
      set_active_target(t);
      gather(path, fixes);
    }
    set_active_target("");
    if (fixes.empty()) break;
    std::string text = read_all(path);
    std::vector<size_t> starts = line_starts(text);
    // Last first, so earlier spans still point at the right place.
    for (auto it = fixes.rbegin(); it != fixes.rend(); ++it) {
      auto [line, col, end_line, end_col, with] = *it;
      size_t from = starts[size_t(line)] + size_t(col) - 1;
      size_t to = starts[size_t(end_line)] + size_t(end_col) - 1;
      text.replace(from, to - from, with);
      done += 1;
    }
    std::ofstream(path, std::ios::binary) << text;
  }
  return done;
}

}  // namespace molten
