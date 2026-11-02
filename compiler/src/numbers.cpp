#include "numbers.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

#include "check.hpp"
#include "parser.hpp"
#include "project.hpp"
#include "target.hpp"
#include "tools.hpp"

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

int run_numbers(const Args& a) {
  if (!a.bad.empty() || a.plain.size() != 1) return usage("numbers takes one entry file", a.json);
  Project project;
  Diagnostics diags;
  set_active_target(a.target);
  std::vector<std::string> paths = a.plain;
  if (load_project(paths, project, diags)) check_project(project, diags);
  auto items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  // A fn with several returns reaches everything any of them does.
  std::map<std::string, Bounds> reach;
  std::vector<std::string> order;
  for (const ReturnRange& r : project.return_ranges) {
    auto it = reach.find(r.fn);
    if (it == reach.end()) {
      order.push_back(r.fn);
      reach[r.fn] = {r.lo, r.hi};
    } else {
      it->second = {std::min(it->second.lo, r.lo), std::max(it->second.hi, r.hi)};
    }
  }
  JsonValue out;
  JsonValue& fns = out.set("fns");
  fns.kind = JsonValue::Arr;
  for (const std::string& fn : order) {
    JsonValue v;
    v.set("fn") = json_text(fn);
    v.set("low") = json_text(exact_text(reach[fn].lo));
    v.set("high") = json_text(exact_text(reach[fn].hi));
    fns.items.push_back(v);
    if (!a.json) std::printf("%s %s %s\n", fn.c_str(), exact_text(reach[fn].lo).c_str(), exact_text(reach[fn].hi).c_str());
  }
  if (a.json) std::puts(write_json(out).c_str());
  return 0;
}

}  // namespace molten
