// The ops behind keel_generate: vectors/tools/generate-ops.ts, op for op. A generated plant goes through a real engine, in each mode, in a
// real cache folder or pack, and has to come out as the bytes flora's own op gives: that op is what's held to the TypeScript.
#include <filesystem>
#include <optional>
#include <random>

#include "keel/flora.hpp"
#include "keel/generate/envelope.hpp"
#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/generate/sources.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"
#include "vectors.hpp"

namespace keel::vectors {
namespace {

namespace g = keel::generate;

g::Bytes from_hex(std::string_view text) {
  g::Bytes out;
  const auto one = [](char c) { return static_cast<std::uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(static_cast<std::uint8_t>(one(text[i]) << 4 | one(text[i + 1])));
  return out;
}

std::string profile(std::string_view mode) { return R"({"format":"keel-target@1","id":"vector","route":"offchain","generate":")" + std::string(mode) + R"(","forms":["wasm"]})"; }

/** The bytes for a path in all three modes, or nothing if they differ. first_run runs twice, and the second must read the cache. */
std::optional<g::Bytes> all_modes(const std::string& path) {
  const auto dir = std::filesystem::temp_directory_path() / ("keel-generate-vec-" + std::to_string(std::random_device{}()));
  g::FolderStore store(dir);
  const auto engine = [&](std::string_view mode, g::Store* cache, const g::Pack* pack) {
    g::Config c;
    c.target = g::parse_target(profile(mode));
    c.cache = cache;
    c.pack = pack;
    auto e = std::make_unique<g::Engine>(std::move(c));
    g::add_flora_sources(*e);
    return e;
  };
  auto live = engine("live", nullptr, nullptr);
  const g::Blob want = live->get(path).bytes;
  const g::Blob first = engine("first_run", &store, nullptr)->get(path).bytes;
  const g::Got second = engine("first_run", &store, nullptr)->get(path);
  auto reader = engine("build", nullptr, nullptr);
  const g::Pack pack(g::write_pack({{reader->resolve(path).key, *want}}));
  const g::Got shipped = engine("build", nullptr, &pack)->get(path);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  if (*first != *want || *second.bytes != *want || second.from != g::From::cache || *shipped.bytes != *want || shipped.from != g::From::pack) return std::nullopt;
  return *want;
}

}  // namespace

void add_generate_ops(Table& t) {
  t["generate.key"] = [](const Tokens& in) -> Tokens {
    const json::Value args = json::parse(s_of(in.at(1)));
    std::map<std::string, std::string> list;
    for (const auto& [name, value] : args.as_object()) list[name] = value.as_string();
    return {s(g::cache_key(g::parse_path(s_of(in.at(0))), list, s_of(in.at(2))))};
  };
  t["generate.plant"] = [&t](const Tokens& in) -> Tokens {
    const std::string kind = s_of(in.at(0));
    const double seed = d(in.at(1)), detail = d(in.at(2));
    const std::string path = "plant(type: " + kind + ", seed: " + json::number_text(seed) + ", detail: " + json::number_text(detail) + ")";
    const std::optional<g::Bytes> bytes = all_modes(path);
    if (!bytes || *bytes != flora::save_plant(flora::plant_shape(kind, seed, detail))) return {s("the modes differ")};
    return t.at("flora.plant")(in);
  };
  t["generate.atlas"] = [&t](const Tokens& in) -> Tokens {
    const json::Value o = json::parse(s_of(in.at(0)));
    const std::string path = "foliage(seed: " + json::number_text(o["seed"].as_number()) + ", variants: " + json::number_text(o["variants"].as_number()) + ").art.texture";
    const std::optional<g::Bytes> bytes = all_modes(path);
    flora::AtlasOptions options;
    options.seed = o["seed"].as_number();
    options.variants = o["variants"].as_number();
    if (!bytes || *bytes != flora::save_foliage_atlas(flora::paint_foliage_atlas(options))) return {s("the modes differ")};
    return t.at("flora.atlas")(in);
  };
  t["envelope.read"] = [](const Tokens& in) -> Tokens {
    try {
      const g::Envelope e = g::read_envelope(from_hex(in.at(0).substr(2)));
      std::string parts;
      for (const g::EnvelopePart& p : e.parts) parts += (parts.empty() ? "" : ";") + p.form + "/" + p.name + ":" + p.digest;
      return {s("ok"), s(e.id), s(g::envelope_digest(e.manifest)), s(parts)};
    } catch (const g::Error& e) {
      return {s(e.code())};
    }
  };
  t["levels.glb"] = [](const Tokens& in) -> Tokens {
    const std::vector<g::MeshPart> parts = g::read_glb(from_hex(in.at(0).substr(2)));
    Tokens out{u(parts.size())};
    for (const g::MeshPart& p : parts) {
      out.push_back(s(p.name));
      out.push_back(s("0x" + sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(p.positions.data()), p.positions.size() * 4))));
      out.push_back(s("0x" + sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(p.indices.data()), p.indices.size() * 4))));
    }
    return out;
  };
}

}  // namespace keel::vectors
