// keel_vectors --vectors <dir> [--vectors <dir>...] [--report <file>]
//
// Runs every suite a directory's manifest.json lists: refuses a file whose sha256 isn't the manifest's, runs each case through
// its op, and prints one line a suite. A case that fails, or an op this build doesn't have, fails the run. Exit 0 only when every
// case in every suite passed and at least one suite ran. --report writes the same numbers as JSON.
//
// keel_vectors --answer <file> prints each `op in...` line of <file> with this build's answer: how a plug-in pins a suite that has
// no TypeScript twin.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace {

using keel::json::Value;
using keel::vectors::Table;
using keel::vectors::Tokens;

constexpr int kMaxPrinted = 20;

std::string slurp(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("can't read " + path);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

struct Result {
  std::string name, sha256;
  long long cases = 0, passed = 0, failed = 0;
};

Tokens split(const std::string& line, std::size_t from, std::size_t to) {
  Tokens out;
  std::istringstream ls(line.substr(from, to - from));
  for (std::string t; ls >> t;) out.push_back(t);
  return out;
}

void run_case(const Table& table, const std::string& suite, const std::string& line, Result& r) {
  const auto eq = line.find(" = ");
  const Tokens left = split(line, 0, eq == std::string::npos ? line.size() : eq);
  r.cases += 1;
  std::string got, want = eq == std::string::npos ? "" : line.substr(eq + 3);
  bool ok = false;
  try {
    if (left.empty() || eq == std::string::npos) throw std::runtime_error("malformed case");
    const auto op = table.find(left[0]);
    if (op == table.end()) throw std::runtime_error("this build has no op " + left[0]);
    for (const std::string& t : op->second(Tokens(left.begin() + 1, left.end()))) got += (got.empty() ? "" : " ") + t;
    ok = got == want;
  } catch (const std::exception& e) {
    got = std::string("threw: ") + e.what();
  }
  if (ok) {
    r.passed += 1;
  } else if (++r.failed <= kMaxPrinted) {
    std::fprintf(stderr, "%s: %s\n  got  %s\n  want %s\n", suite.c_str(), line.substr(0, eq).c_str(), got.c_str(), want.c_str());
  }
}

std::vector<Result> run_directory(const Table& table, const std::string& dir) {
  std::vector<Result> results;
  const Value manifest = keel::json::parse(slurp(dir + "/manifest.json"));
  if (manifest["format"].as_string() != "keel-vectors@1") throw std::runtime_error(dir + ": not keel-vectors@1");
  for (const Value& entry : manifest["suites"].as_array()) {
    Result r;
    r.name = entry["name"].as_string();
    const std::string text = slurp(dir + "/" + entry["file"].as_string());
    r.sha256 = keel::sha256_hex(text);
    if (r.sha256 != entry["sha256"].as_string()) throw std::runtime_error(r.name + ": file sha256 " + r.sha256 + " isn't the manifest's");
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
      if (!line.empty() && line[0] != '#') run_case(table, r.name, line, r);
    }
    if (r.cases != static_cast<long long>(entry["cases"].as_number())) {
      r.failed += 1;
      std::fprintf(stderr, "%s: %lld cases, the manifest says %.0f\n", r.name.c_str(), r.cases, entry["cases"].as_number());
    }
    std::printf("%-16s %8lld cases %8lld pass %6lld fail\n", r.name.c_str(), r.cases, r.passed, r.failed);
    results.push_back(r);
  }
  return results;
}

const char* compiler() {
#if defined(__EMSCRIPTEN__)
  return "emscripten " __VERSION__;
#elif defined(__clang__)
  return "clang " __VERSION__;
#elif defined(_MSC_VER)
  return "msvc";
#else
  return "gcc " __VERSION__;
#endif
}

const char* target() {
#if defined(__wasm__)
  return "wasm32";
#elif defined(__aarch64__) || defined(_M_ARM64)
  return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
  return "x86_64";
#else
  return "other";
#endif
}

int answer(const Table& table, const std::string& path) {
  std::istringstream in(slurp(path));
  for (std::string line; std::getline(in, line);) {
    if (line.empty()) continue;
    const Tokens tokens = split(line, 0, line.size());
    std::string out;
    for (const std::string& t : table.at(tokens[0])(Tokens(tokens.begin() + 1, tokens.end()))) out += " " + t;
    std::printf("%s =%s\n", line.c_str(), out.c_str());
  }
  return 0;
}

void write_report(const std::string& path, const std::vector<Result>& results) {
  keel::json::Array suites;
  for (const Result& r : results) {
    Value v = keel::json::Object{};
    v.set("name", r.name);
    v.set("sha256", r.sha256);
    v.set("cases", static_cast<double>(r.cases));
    v.set("passed", static_cast<double>(r.passed));
    v.set("failed", static_cast<double>(r.failed));
    suites.push_back(v);
  }
  Value report = keel::json::Object{};
  report.set("format", "keel-vectors-report@1");
  report.set("target", target());
  report.set("compiler", compiler());
  report.set("suites", suites);
  std::ofstream(path, std::ios::binary) << keel::json::canonical(report) << "\n";
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> dirs;
  std::string report, answers;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string flag = argv[i];
    if (flag == "--vectors") dirs.emplace_back(argv[i + 1]);
    else if (flag == "--report") report = argv[i + 1];
    else if (flag == "--answer") answers = argv[i + 1];
  }
  if (dirs.empty() && answers.empty()) {
    std::fprintf(stderr, "usage: keel_vectors --vectors <dir> [--vectors <dir>...] [--report <file>]\n");
    return 2;
  }
  Table table;
  keel::vectors::add_core_ops(table);
  keel::vectors::add_specimen_ops(table);
  keel::vectors::add_look_ops(table);
  keel::vectors::add_elevation_ops(table);
  keel::vectors::add_maths_ops(table);
  keel::vectors::add_screen_ops(table);
  keel::vectors::add_retro_ops(table);
  keel::vectors::add_physics_ops(table);
  keel::vectors::add_road_ops(table);
  keel::vectors::add_terrain_ops(table);
  keel::vectors::add_bake_store_ops(table);
  keel::vectors::add_bake_view_ops(table);
  keel::vectors::add_bake_indexed_ops(table);
  keel::vectors::add_bake_stream_ops(table);
  keel::vectors::add_bake_portrait_ops(table);
  keel::vectors::add_bake_art_ops(table);
  keel::vectors::add_bake_mesh_ops(table);
  keel::vectors::add_bake_draw_ops(table);
  keel::vectors::add_bake_shaders_ops(table);
  keel::vectors::add_bake_hybrid_ops(table);
  keel::vectors::add_city_ops(table);
  keel::vectors::add_architecture_ops(table);
  keel::vectors::add_tree_ops(table);
  keel::vectors::add_tree_growth_ops(table);
  keel::vectors::add_tree_render_ops(table);
  keel::vectors::add_lit_ops(table);
  keel::vectors::add_lit_geo_ops(table);
  keel::vectors::add_lit_scene_ops(table);
  keel::vectors::add_lit_shader_ops(table);
  keel::vectors::add_materials_ops(table);
  keel::vectors::add_lod_ops(table);
  keel::vectors::add_shapes_ops(table);
  keel::vectors::add_tiles_ops(table);
  keel::vectors::add_flora_ops(table);
  keel::vectors::add_biome_ops(table);
  keel::vectors::add_input_ops(table);
  keel::vectors::add_camera_ops(table);
  keel::vectors::add_world_ops(table);
  keel::vectors::add_level_ops(table);
  keel::vectors::add_worldgen_ops(table);
  keel::vectors::add_generate_ops(table);
#ifdef KEEL_HAS_PLUGIN_OPS
  keel_plugin_ops(table);
#endif
  std::vector<Result> results;
  try {
    if (!answers.empty()) return answer(table, answers);
    for (const std::string& dir : dirs) {
      for (Result& r : run_directory(table, dir)) results.push_back(std::move(r));
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "keel_vectors: %s\n", e.what());
    return 2;
  }
  long long cases = 0, failed = 0;
  for (const Result& r : results) {
    cases += r.cases;
    failed += r.failed;
  }
  std::printf("%s %s: %zu suites, %lld cases, %lld failed\n", target(), compiler(), results.size(), cases, failed);
  if (!report.empty()) write_report(report, results);
  return failed == 0 && cases > 0 ? 0 : 1;
}
