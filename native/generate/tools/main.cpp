// keel_generate_tool: the generation engine from a shell, for the build tools and for agents. Every answer is one line of JSON, and every
// failure is one line of JSON on stderr with exit 1.
//
//   keel_generate_tool shape-id <node.json>      use --shape <node.json> on key/get/pack/check-pack (repeatable)
//   keel_generate_tool key  --target <profile.json> <path>
//   keel_generate_tool get  --target <profile.json> [--cache <dir>] [--pack <file>] [--out <file>] <path>...
//   keel_generate_tool pack --target <profile.json> --out <file>
//   keel_generate_tool envelope <file.kenv>                                      reads one, hashing every part
//   keel_generate_tool engine                                                    this build's digest
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "keel/generate/envelope.hpp"
#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/generate/sources.hpp"
#include "keel/generate/shape_bake.hpp"
#include "keel/sha256.hpp"

using namespace keel;
using namespace keel::generate;

namespace {

Bytes read_all(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) fail("TGT301", path);
  return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string take(std::vector<std::string>& args, const std::string& flag) {
  for (std::size_t i = 0; i + 1 < args.size(); i += 1) {
    if (args[i] != flag) continue;
    std::string value = args[i + 1];
    args.erase(args.begin() + static_cast<long>(i), args.begin() + static_cast<long>(i) + 2);
    return value;
  }
  return "";
}

void write_all(const std::string& path, std::span<const std::uint8_t> bytes) {
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!out) fail("GEN206", path);
}

int run(std::vector<std::string> args) {
  if (args.empty()) fail("GEN201", "keel_generate_tool key|get|pack|envelope|engine");
  const std::string command = args[0];
  args.erase(args.begin());
  if (command == "engine") {
    std::cout << json::canonical(json::Object{{"engine", std::string(Engine::built_digest())}}) << "\n";
    return 0;
  }
  if (command == "envelope") {
    const Bytes file = read_all(args.at(0));
    const Envelope e = read_envelope(file);
    json::Array parts;
    for (const EnvelopePart& p : e.parts) parts.emplace_back(json::Object{{"form", p.form}, {"name", p.name}, {"digest", p.digest}, {"bytes", p.bytes}});
    std::cout << json::canonical(json::Object{{"id", e.id}, {"version", e.version}, {"digest", envelope_digest(e.manifest)}, {"parts", std::move(parts)}}) << "\n";
    return 0;
  }
  if (command == "shape-id") {
    if (args.size() != 1) throw std::invalid_argument("shape-id needs one JSON file");
    const Bytes bytes = read_all(args[0]);
    Engine engine(Config{});
    std::cout << json::canonical(json::Object{{"id", add_shape_source(engine, json::parse(std::string(bytes.begin(), bytes.end())))}}) << "\n";
    return 0;
  }
  const std::string profile = take(args, "--target"), cache = take(args, "--cache"), pack_file = take(args, "--pack"), out = take(args, "--out");
  if (profile.empty()) fail("TGT302", "--target");
  const Bytes text = read_all(profile);
  Config config;
  config.target = parse_target(std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
  std::unique_ptr<FolderStore> store;
  if (!cache.empty()) { store = std::make_unique<FolderStore>(cache); config.cache = store.get(); }
  std::unique_ptr<Pack> pack;
  if (!pack_file.empty()) { pack = std::make_unique<Pack>(read_all(pack_file)); config.pack = pack.get(); }
  Engine engine(std::move(config));
  add_flora_sources(engine);
  add_elevation_sources(engine);

  while (std::find(args.begin(), args.end(), "--shape") != args.end()) {
    const std::string path = take(args, "--shape");
    if (path.empty()) throw std::invalid_argument("--shape needs a JSON file");
    const auto bytes = read_all(path);
    add_shape_source(engine, json::parse(std::string(bytes.begin(), bytes.end())));
  }

  if (command == "key") {
    const Resolved r = engine.resolve(args.at(0));
    std::cout << json::canonical(json::Object{{"key", r.key}, {"mode", std::string(mode_name(r.mode))}, {"pool", r.pool}, {"source", r.source}}) << "\n";
    return 0;
  }
  if (command == "get") {
    json::Array results;
    for (const std::string& path : args) {
      const Got got = engine.get(path);
      results.emplace_back(json::Object{{"path", path}, {"from", std::string(from_name(got.from))}, {"key", got.resolved.key}, {"bytes", static_cast<double>(got.bytes->size())}, {"sha256", sha256_hex(std::span<const std::uint8_t>(*got.bytes))}});
      if (!out.empty()) write_all(out, *got.bytes);
    }
    std::cout << json::canonical(json::Object{{"results", std::move(results)}, {"report", engine.report()}}) << "\n";
    return 0;
  }
  if (command == "check-pack") {
    if (!pack) fail("TGT305", "--pack");
    const std::vector<std::string> missing = engine.missing_from_pack(*pack);
    if (!missing.empty()) {
      std::string all;
      for (const std::string& path : missing) all += (all.empty() ? "" : ", ") + path;
      fail("TGT305", all);
    }
    std::cout << json::canonical(json::Object{{"missing", 0.0}}) << "\n";
    return 0;
  }
  if (command == "pack") {
    if (out.empty()) fail("GEN206", "--out");
    std::map<std::string, Bytes> entries;
    json::Array listed;
    for (const std::string& path : engine.ahead(Mode::build)) {
      Resolved r = engine.resolve(path);
      Job job = engine.begin(path);
      // Live, so nothing in a pack came from anywhere but the source.
      const Got got = job.finish();
      entries.insert_or_assign(r.key, *got.bytes);
      listed.emplace_back(json::Object{{"path", path}, {"key", r.key}, {"bytes", static_cast<double>(got.bytes->size())}});
    }
    const Bytes file = write_pack(entries);
    write_all(out, file);
    std::cout << json::canonical(json::Object{{"entries", std::move(listed)}, {"bytes", static_cast<double>(file.size())}, {"sha256", sha256_hex(std::span<const std::uint8_t>(file))}, {"engine", std::string(Engine::built_digest())}}) << "\n";
    return 0;
  }
  fail("GEN201", command);
}

}  // namespace

int main(int argc, char** argv) {
  try {
    return run(std::vector<std::string>(argv + 1, argv + argc));
  } catch (const Error& e) {
    std::cerr << e.json() << "\n";
  } catch (const std::exception& e) {
    std::cerr << json::canonical(json::Object{{"code", "GEN201"}, {"why", e.what()}, {"fix", ""}, {"detail", ""}}) << "\n";
  }
  return 1;
}
