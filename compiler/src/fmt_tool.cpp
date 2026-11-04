// molten fmt over a buffer on stdin, and over folders and projects. One file with no flags is run_fmt in main.cpp.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "format.hpp"
#include "activity.hpp"
#include "json.hpp"
#include "parser.hpp"
#include "project_file.hpp"
#include "tools.hpp"
#include "weights.hpp"

namespace molten {

int run_fmt(const Args& a);
std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity);

namespace {

namespace fs = std::filesystem;

struct Formatted {
  bool parsed = false;
  std::string out;
  Diagnostics diags;
};

bool g_weights = false;  // --weights: old tiers become leading words.

Formatted format_text(const std::string& text) {
  Formatted f;
  auto module = parse_module(text, 0, f.diags);
  if (!module) return f;
  f.parsed = true;
  if (g_weights) rewrite_weights(*module);
  f.out = format_module(*module);
  return f;
}

// A parse error, as check prints it, on stderr: stdout carries only formatted text.
void report_to_stderr(const Diagnostics& diags, const std::string& file, bool json) {
  std::string out = json ? std::string("{\"ok\":false,\"diagnostics\":[") : "";
  bool first = true;
  for (const Diagnostic& d : diags.all()) {
    if (json) {
      out += (first ? "\n" : ",\n") + diagnostic_json(d, file, "error");
    } else {
      const CatalogEntry& c = catalog_entry(d.code);
      out += file + ":" + std::to_string(d.span.line) + ":" + std::to_string(d.span.col) + ": " + c.name + ": " + d.message + "\n  why: " + c.why + "\n  fix: " + c.fix + "\n";
    }
    first = false;
  }
  if (json) out += "]}\n";
  std::fputs(out.c_str(), stderr);
}

// `molten fmt -`: the buffer on stdin, formatted on stdout. A parse error prints nothing on stdout and exits 1.
int fmt_stdin(const Args& a) {
  std::string text((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
  std::string name = a.opt("path", "<stdin>");
  Formatted f = format_text(text);
  if (!f.parsed) {
    report_to_stderr(f.diags, name, a.json);
    return 1;
  }
  if (a.check) return f.out == text ? 0 : 1;
  std::fwrite(f.out.data(), 1, f.out.size(), stdout);
  return 0;
}

}  // namespace

int run_fmt_paths(const Args& a) {
  g_weights = a.weights;
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.size() == 1 && a.plain[0] == "-") {
    if (a.write || a.numbers) return usage("fmt - reads stdin and prints; it has nothing to write", a.json);
    return fmt_stdin(a);
  }
  std::error_code ec;
  // One file, as before: printed, written or checked, and --numbers.
  if (a.plain.size() == 1 && !fs::is_directory(a.plain[0], ec) && !a.json) return run_fmt(a);
  if (a.numbers) return usage("fmt --numbers takes one file", a.json);
  std::vector<std::string> paths = a.plain;
  if (paths.empty()) {
    ProjectFile project = find_project_file(".");
    paths.push_back(project.found && project.error.empty() ? project.root : ".");
  }
  std::vector<std::string> files;
  for (const std::string& p : paths) {
    if (fs::is_directory(p, ec)) {
      // Inside a project, a folder above its root means the root.
      // A module path inside the folder is another project's, so fmt leaves it alone.
      ProjectFile project = find_project_file(p);
      for (const std::string& f : mol_files_under(p)) {
        if (!from_module_path(project, f)) files.push_back(f);
      }
    } else {
      files.push_back(p);
    }
  }
  if (!a.write && !a.check && files.size() != 1) return usage("fmt on several files takes --check or --write", a.json);
  bool ok = true;
  std::string json = "[";
  for (size_t i = 0; i < files.size(); i += 1) {
    const std::string& file = files[i];
    std::ifstream in(file, std::ios::binary);
    if (!in) {
      Diagnostics diags;
      diags.add(Code::MOL0603, Span{}, "can't open " + file);
      report_to_stderr(diags, file, a.json);
      ok = false;
      continue;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    Formatted f = format_text(text);
    if (!f.parsed) {
      report_to_stderr(f.diags, file, a.json);
      ok = false;
      json += std::string(i > 0 ? "," : "") + "{\"file\":" + json_string(file) + ",\"parsed\":false}";
      continue;
    }
    bool same = f.out == text;
    json += std::string(i > 0 ? "," : "") + "{\"file\":" + json_string(file) + ",\"formatted\":" + (same ? "true" : "false") + "}";
    if (a.check) {
      if (!same) {
        ok = false;
        if (!a.json) std::printf("%s isn't formatted\n", file.c_str());
      }
      continue;
    }
    if (a.write && !same) {
      std::ofstream(file, std::ios::binary) << f.out;
      activity_touch(file);
    }
    if (!a.write && !a.json) std::fputs(f.out.c_str(), stdout);
  }
  if (a.json) std::printf("{\"ok\":%s,\"files\":%s]}\n", ok ? "true" : "false", json.c_str());
  return ok ? 0 : 1;
}

}  // namespace molten
