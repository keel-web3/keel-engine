// The molten command line.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "format.hpp"
#include "json.hpp"
#include "lower_cpp.hpp"
#include "outline.hpp"
#include "parser.hpp"
#include "project.hpp"

using namespace molten;

namespace {

const char* const kHelp =
    "molten check PATH... [--json]              names, types and the model\n"
    "molten fmt FILE [--write | --check]        one canonical format\n"
    "molten outline NAME [PATH] [--json]        declarations only\n"
    "molten build --target cpp|wasm FILE -o DIR [--partial] [--emcc PATH] [--json]\n"
    "                                           C++ output, or WASM through emcc with a thin loader;\n"
    "                                           --partial keeps going past pieces with no lowering\n"
    "molten codes [--json]                      the diagnostics catalog\n";

struct Args {
  std::vector<std::string> plain;
  std::string target;
  std::string out;
  std::string emcc = "emcc";
  bool json = false;
  bool write = false;
  bool check = false;
  bool partial = false;
  std::string bad;
};

Args parse_args(int argc, char** argv) {
  Args a;
  for (int i = 2; i < argc; i += 1) {
    std::string s = argv[i];
    if (s == "--json") a.json = true;
    else if (s == "--write") a.write = true;
    else if (s == "--check") a.check = true;
    else if (s == "--partial") a.partial = true;
    else if (s == "--target" && i + 1 < argc) a.target = argv[++i];
    else if (s == "--emcc" && i + 1 < argc) a.emcc = argv[++i];
    else if (s == "-o" && i + 1 < argc) a.out = argv[++i];
    else if (s.rfind("-", 0) == 0) a.bad = s;
    else a.plain.push_back(s);
  }
  return a;
}

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity) {
  const CatalogEntry& c = catalog_entry(d.code);
  std::string out = "{\"code\":" + json_string(c.name) + ",\"severity\":" + json_string(severity) + ",\"file\":" + json_string(file);
  out += ",\"span\":{\"line\":" + std::to_string(d.span.line) + ",\"col\":" + std::to_string(d.span.col) + ",\"endLine\":" + std::to_string(d.span.end_line) +
         ",\"endCol\":" + std::to_string(d.span.end_col) + "}";
  out += ",\"title\":" + json_string(c.title) + ",\"message\":" + json_string(d.message) + ",\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix);
  out += std::string(",\"safe\":") + (c.safe ? "true" : "false") + "}";
  return out;
}

void print_diagnostic(const Diagnostic& d, const std::string& file) {
  const CatalogEntry& c = catalog_entry(d.code);
  std::printf("%s:%d:%d: %s: %s\n  why: %s\n  fix: %s\n", file.c_str(), d.span.line, d.span.col, c.name, d.message.c_str(), c.why, c.fix);
}

int report(const std::vector<std::pair<Diagnostic, std::string>>& items, bool json, const char* severity, bool ok) {
  if (json) {
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"diagnostics\":[";
    for (size_t i = 0; i < items.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(items[i].first, items[i].second, severity);
    out += "]}\n";
    std::fputs(out.c_str(), stdout);
  } else {
    for (const auto& item : items) print_diagnostic(item.first, item.second);
    if (items.empty() && ok) std::puts("no problems");
  }
  return ok ? 0 : 1;
}

// One diagnostic with no source position, for problems with the command itself.
int tool_error(Code code, const std::string& where, const std::string& message, bool json) {
  Diagnostics diags;
  diags.add(code, Span{}, message);
  std::vector<std::pair<Diagnostic, std::string>> items;
  for (const Diagnostic& d : diags.all()) items.emplace_back(d, where);
  return report(items, json, "error", false);
}

int usage(const std::string& message, bool json) { return tool_error(Code::MOL0604, "<command line>", message, json); }

std::vector<std::pair<Diagnostic, std::string>> visible(const Project& project, Diagnostics& diags) {
  diags.sort();
  std::vector<std::pair<Diagnostic, std::string>> out;
  for (const Diagnostic& d : diags.all()) {
    size_t file = static_cast<size_t>(d.span.file);
    if (file < project.files.size() && project.files[file].requested) out.emplace_back(d, project.files[file].path);
    if (project.files.empty()) out.emplace_back(d, "<none>");
  }
  return out;
}

int run_check(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.empty()) return usage("check needs a file or folder", a.json);
  Project project;
  Diagnostics diags;
  if (load_project(a.plain, project, diags)) check_project(project, diags);
  auto items = visible(project, diags);
  return report(items, a.json, "error", items.empty());
}

int run_fmt(const Args& a) {
  if (!a.bad.empty() || a.plain.size() != 1) return usage("fmt takes one file", a.json);
  std::ifstream in(a.plain[0], std::ios::binary);
  Project project;
  SourceFile source;
  source.path = a.plain[0];
  source.requested = true;
  project.files.push_back(source);
  Diagnostics diags;
  if (!in) {
    diags.add(Code::MOL0603, Span{}, "can't open " + a.plain[0]);
    return report(visible(project, diags), a.json, "error", false);
  }
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();
  in.close();
  auto module = parse_module(text, 0, diags);
  if (!module) return report(visible(project, diags), a.json, "error", false);
  std::string out = format_module(*module);
  if (a.check) {
    if (out != text) {
      std::printf("%s isn't formatted\n", a.plain[0].c_str());
      return 1;
    }
    return 0;
  }
  if (a.write) {
    std::ofstream(a.plain[0], std::ios::binary) << out;
    return 0;
  }
  std::fputs(out.c_str(), stdout);
  return 0;
}

int run_outline(const Args& a) {
  if (!a.bad.empty() || a.plain.empty() || a.plain.size() > 2) return usage("outline takes a name and an optional path", a.json);
  std::string path = a.plain.size() == 2 ? a.plain[1] : ".";
  Project project;
  Diagnostics diags;
  if (!load_project({path}, project, diags)) return report(visible(project, diags), a.json, "error", false);
  check_project(project, diags);  // Fills in inferred types. An outline still works on a file with errors.
  std::string file;
  const Decl* d = find_declaration(project, a.plain[0], file);
  if (d == nullptr) {
    return tool_error(Code::MOL0605, path, "nothing here is named `" + a.plain[0] + "`", a.json);
  }
  std::fputs((a.json ? outline_json(*d, file) : outline_text(*d)).c_str(), stdout);
  return 0;
}

std::string shell_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out += c;
  }
  return out + "'";
}

// Runs emcc from the output folder with relative names, so the wasm holds no absolute path.
int run_emcc(const std::string& emcc, const std::string& dir, const std::string& name, std::string& output) {
  std::string command = "cd " + shell_quote(dir) + " && " + shell_quote(emcc) + " -std=c++20 -O2 -ffp-contract=off -fno-exceptions --no-entry -sSTANDALONE_WASM -sFILESYSTEM=0 -sSTACK_SIZE=1048576 " +
                        shell_quote(name + ".wasm.cpp") + " -o " + shell_quote(name + ".wasm") + " 2>&1";
  FILE* pipe = popen(command.c_str(), "r");
  if (pipe == nullptr) return -1;
  char buffer[512];
  while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
  return pclose(pipe);
}

int run_build(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.target != "cpp" && a.target != "wasm") return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` isn't a build target", a.json);
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  Project project;
  Diagnostics diags;
  if (load_project(a.plain, project, diags)) check_project(project, diags);
  auto items = visible(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[m->file].requested) module = m.get();
  }

  // The requested module, then every real module it reaches.
  std::vector<Module*> order = {module};
  std::map<Module*, LoweredCpp> lowered;
  for (size_t i = 0; i < order.size(); i += 1) {
    lowered[order[i]] = lower_cpp(project, *order[i]);
    for (Module* used : lowered[order[i]].uses) {
      if (std::find(order.begin(), order.end(), used) == order.end()) order.push_back(used);
    }
  }
  std::vector<std::pair<Diagnostic, std::string>> problems;
  std::vector<std::pair<Diagnostic, std::string>> skipped;
  for (Module* m : order) {
    Diagnostics found;
    for (const LowerProblem& p : lowered[m].problems) found.add(p.code, p.span, p.message);
    for (const Diagnostic& d : found.all()) problems.emplace_back(d, project.files[m->file].path);
    Diagnostics not_lowered;
    for (const NotLowered& n : lowered[m].skipped) not_lowered.add(Code::MOL0601, n.span, n.piece + ": " + n.reason);
    for (const Diagnostic& d : not_lowered.all()) skipped.emplace_back(d, project.files[m->file].path);
  }
  if (!problems.empty()) return report(problems, a.json, "error", false);
  if (!skipped.empty() && !a.partial) return report(skipped, a.json, "error", false);

  std::error_code ec;
  std::filesystem::create_directories(a.out, ec);
  std::filesystem::path dir(a.out);
  std::ofstream(dir / "molten.hpp", std::ios::binary) << kRuntimeHeader;
  for (Module* m : order) {
    std::string header = lowered[m].header;
    if (!lowered[m].skipped.empty()) {
      std::string note = "// Partial build. These pieces have no C++ yet:\n";
      for (const NotLowered& n : lowered[m].skipped) note += "//   line " + std::to_string(n.span.line) + ", " + n.piece + ": " + n.reason + "\n";
      header.insert(header.find("#pragma once"), note);
    }
    std::ofstream(dir / (m->short_name + ".hpp"), std::ios::binary) << header;
    if (!lowered[m].check.empty()) std::ofstream(dir / (m->short_name + ".check.cpp"), std::ios::binary) << lowered[m].check;
  }
  if (a.target == "wasm") {
    LoweredWasm wasm = lower_wasm(project, *module, !lowered[module].check.empty());
    {
      std::ofstream(dir / (module->short_name + ".wasm.cpp"), std::ios::binary) << wasm.exports_cpp;
      std::ofstream(dir / (module->short_name + ".mjs"), std::ios::binary) << wasm.loader;
    }
    std::string output;
    int status = run_emcc(a.emcc, a.out, module->short_name, output);
    if (status != 0) {
      if (output.size() > 2000) output = output.substr(output.size() - 2000);
      return tool_error(Code::MOL0607, "<command line>", a.emcc + " failed: " + output, a.json);
    }
  }
  return report(skipped, a.json, "warning", true);
}

int run_codes(const Args& a) {
  if (a.json) {
    std::string out = "[";
    bool first = true;
    for (const CatalogEntry& c : catalog()) {
      out += std::string(first ? "\n" : ",\n") + "{\"code\":" + json_string(c.name) + ",\"title\":" + json_string(c.title) + ",\"why\":" + json_string(c.why) +
             ",\"fix\":" + json_string(c.fix) + ",\"safe\":" + (c.safe ? "true" : "false") + "}";
      first = false;
    }
    std::fputs((out + "]\n").c_str(), stdout);
  } else {
    for (const CatalogEntry& c : catalog()) std::printf("%s  %s\n", c.name, c.title);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2 || std::strcmp(argv[1], "help") == 0) {
    std::fputs(kHelp, stdout);
    return argc < 2 ? 1 : 0;
  }
  std::string command = argv[1];
  Args args = parse_args(argc, argv);
  if (command == "check") return run_check(args);
  if (command == "fmt") return run_fmt(args);
  if (command == "outline") return run_outline(args);
  if (command == "build") return run_build(args);
  if (command == "codes") return run_codes(args);
  return usage("unknown command " + command, args.json);
}
