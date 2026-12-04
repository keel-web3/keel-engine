// Gate tests for keel_generate. Each prints one named line. The same executable runs natively and as WebAssembly under Node.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

#include "check.hpp"
#include "keel/flora.hpp"
#include "keel/elevation.hpp"
#include "keel/generate/envelope.hpp"
#include "keel/generate/sources.hpp"
#include "keel/sha256.hpp"

namespace fs = std::filesystem;
using namespace keel;
using namespace keel::generate;

namespace {

const char* kProfile = R"({"format":"keel-target@1","id":"test","route":"offchain","generate":"%MODE%","forms":["wasm","js"]%MORE%})";

std::string profile(std::string_view mode, std::string more = "") {
  std::string out = kProfile;
  out.replace(out.find("%MODE%"), 6, mode);
  out.replace(out.find("%MORE%"), 6, more.empty() ? "" : "," + more);
  return out;
}

struct Scratch {
  fs::path dir;
  Scratch() {
    std::random_device r;
    dir = fs::temp_directory_path() / ("keel-generate-test-" + std::to_string(r()));
    fs::create_directories(dir);
  }
  ~Scratch() { std::error_code ec; fs::remove_all(dir, ec); }
};

std::unique_ptr<Engine> engine_of(const std::string& text, Store* cache = nullptr, const Pack* pack = nullptr, std::string digest = "") {
  Config c;
  c.target = parse_target(text);
  c.cache = cache;
  c.pack = pack;
  c.engine_digest = std::move(digest);
  auto e = std::make_unique<Engine>(std::move(c));
  add_flora_sources(*e);
  add_elevation_sources(*e);
  return e;
}

const std::vector<std::string> kPaths{
    "plant(type: boxwood, seed: 3)",                     // a whole thing
    "plant(type: boxwood, seed: 3).art.level[low]",      // an LOD level
    "plant(type: boxwood, seed: 3).leaf[2]",             // a part
    "plant(type: boxwood, seed: 3).leaf[2].art.level[low]",  // a part at a level
    "foliage(seed: 7).art.texture",                      // a texture
    "foliage(seed: 7).daisy[1].art.texture",             // one sprite
    "plant.art.shader",                                  // a shader
    "hills(seed: 7)",                                    // a stepped job
};

/** The pack `build` mode reads, made the way the tool makes it. */
Bytes pack_of(const std::string& text) {
  auto maker = engine_of(profile("live"));
  std::map<std::string, Bytes> entries;
  auto reader = engine_of(text);
  for (const std::string& path : kPaths) entries[reader->resolve(path).key] = *maker->get(path).bytes;
  return write_pack(entries);
}

CASE("gen.modes.all_paths_same_bits") {
  Scratch s;
  FolderStore store(s.dir);
  auto live = engine_of(profile("live"));
  auto first = engine_of(profile("first_run"), &store);
  const std::string built = profile("build");
  const Pack pack(pack_of(built));
  auto ship = engine_of(built, nullptr, &pack);
  for (const std::string& path : kPaths) {
    const Blob a = live->get(path).bytes;
    const Got b = first->get(path), c = ship->get(path);
    REQUIRE(b.from == From::generated);
    REQUIRE(c.from == From::pack);
    REQUIRE(*a == *b.bytes);
    REQUIRE(*a == *c.bytes);
  }
});

CASE("gen.modes.same_bits_as_the_module") {
  auto e = engine_of(profile("live"));
  REQUIRE(*e->get("plant(type: boxwood, seed: 3)").bytes == flora::save_plant(flora::plant_shape("boxwood", 3, 1)));
  REQUIRE(*e->get("plant(type: boxwood, seed: 3).art.level[low]").bytes == flora::save_plant(flora::plant_shape("boxwood", 3, 0.25)));
  REQUIRE(*e->get("foliage(seed: 7).art.texture").bytes == flora::save_foliage_atlas(flora::paint_foliage_atlas({.seed = 7})));
  HeightGrid g = create_grid(0, 0, 2, 64, 64);
  HillOptions h;
  h.amplitude = 12;
  add_hills(g, seed_int("7"), h);
  REQUIRE(*e->get("hills(seed: 7)").bytes == save_grid(g));
});

CASE("gen.first_run.second_run_reads_cache") {
  Scratch s;
  {
    FolderStore store(s.dir);
    auto e = engine_of(profile("first_run"), &store);
    for (const std::string& path : kPaths) REQUIRE(e->get(path).from == From::generated);
    REQUIRE(e->stats().generated == static_cast<long long>(kPaths.size()));
  }
  FolderStore store(s.dir);
  auto e = engine_of(profile("first_run"), &store);
  for (const std::string& path : kPaths) REQUIRE(e->get(path).from == From::cache);
  REQUIRE(e->stats().generated == 0);
  REQUIRE(e->stats().cache == static_cast<long long>(kPaths.size()));
});

CASE("gen.cache.key_is_path_args_engine") {
  auto a = engine_of(profile("live"), nullptr, nullptr, "a"), b = engine_of(profile("live"), nullptr, nullptr, "b");
  const std::string k = a->resolve("plant(type: boxwood, seed: 3)").key;
  REQUIRE(k == a->resolve("plant(seed: 3, type: boxwood)").key);
  REQUIRE(k == a->resolve("plant(seed: 3, type: boxwood, detail: 1)").key);
  REQUIRE(k != a->resolve("plant(type: boxwood, seed: 4)").key);
  REQUIRE(k != a->resolve("plant(type: boxwood, seed: 3).leaf[0]").key);
  REQUIRE(k != b->resolve("plant(type: boxwood, seed: 3)").key);
});

CASE("gen.cache.changed_engine_regenerates") {
  Scratch s;
  FolderStore store(s.dir);
  auto a = engine_of(profile("first_run"), &store, nullptr, "engine-a");
  a->get("hills(seed: 7)");
  auto b = engine_of(profile("first_run"), &store, nullptr, "engine-b");
  REQUIRE(b->get("hills(seed: 7)").from == From::generated);
});

CASE("gen.cache.bad_entry_regenerates") {
  Scratch s;
  FolderStore store(s.dir);
  auto a = engine_of(profile("first_run"), &store);
  const Got first = a->get("hills(seed: 7)");
  const fs::path file = store.file_of(first.resolved.key);
  Bytes bytes = *store.get(first.resolved.key);
  bytes[bytes.size() / 2] ^= 1;
  { std::ofstream out(file, std::ios::binary); out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); }
  auto b = engine_of(profile("first_run"), &store);
  const Got again = b->get("hills(seed: 7)");
  REQUIRE(again.from == From::generated);
  REQUIRE(*again.bytes == *first.bytes);
  REQUIRE(b->stats().cache_bad == 1);
  auto c = engine_of(profile("first_run"), &store);
  REQUIRE(c->get("hills(seed: 7)").from == From::cache);
});

class Blocked final : public Store {
 public:
  std::optional<Bytes> get(std::string_view) override { throw std::runtime_error("blocked"); }
  bool put(std::string_view, std::span<const std::uint8_t>) override { throw std::runtime_error("blocked"); }
};
class Full final : public Store {
 public:
  std::optional<Bytes> get(std::string_view) override { return std::nullopt; }
  bool put(std::string_view, std::span<const std::uint8_t>) override { return false; }
};

CASE("gen.cache.empty_blocked_or_full_falls_back_to_live") {
  auto live = engine_of(profile("live"));
  const Bytes want = *live->get("hills(seed: 7)").bytes;
  Blocked blocked;
  Full full;
  for (Store* store : std::initializer_list<Store*>{nullptr, &blocked, &full}) {
    auto e = engine_of(profile("first_run"), store);
    const Got got = e->get("hills(seed: 7)");
    REQUIRE(got.from == From::generated);
    REQUIRE(*got.bytes == want);
  }
});

CASE("gen.pool.same_key_same_pointer") {
  auto e = engine_of(profile("live"));
  const Got a = e->get("plant(type: boxwood, seed: 3)"), b = e->get("plant(seed: 3, type: boxwood)");
  REQUIRE(a.bytes.get() == b.bytes.get());
  REQUIRE(b.from == From::pool);
  REQUIRE(e->stats().generated == 1);
});

CASE("gen.pool.same_pointer_in_every_mode") {
  Scratch s;
  FolderStore store(s.dir);
  const std::string built = profile("build");
  const Pack pack(pack_of(built));
  auto first = engine_of(profile("first_run"), &store);
  auto ship = engine_of(built, nullptr, &pack);
  for (Engine* e : {first.get(), ship.get()}) {
    const Blob a = e->get("hills(seed: 7)").bytes, b = e->get("hills(seed: 7)").bytes;
    REQUIRE(a.get() == b.get());
  }
});

CASE("gen.live.again_each_scene_and_pool_keeps") {
  auto e = engine_of(profile("live", R"("prepare":["hills(seed: 8) generate: live pool"])"));
  e->get("hills(seed: 7)");
  e->get("hills(seed: 8)");
  e->begin_scene();
  REQUIRE(e->get("hills(seed: 8)").from == From::pool);
  REQUIRE(e->get("hills(seed: 7)").from == From::generated);
});

CASE("gen.on_load.once_a_load") {
  auto e = engine_of(profile("live", R"("prepare":["hills generate: on_load"])"));
  REQUIRE(e->get("hills(seed: 7)").from == From::generated);
  e->begin_scene();
  REQUIRE(e->get("hills(seed: 7)").from == From::pool);
  e->begin_load();
  REQUIRE(e->get("hills(seed: 7)").from == From::generated);
});

CASE("gen.pool.budget_evicts_oldest_unpinned") {
  auto e = engine_of(profile("live", R"("poolBytes":30000)"));
  e->get("hills(seed: 1, w: 64, h: 64)");
  e->get("hills(seed: 2, w: 64, h: 64)");
  REQUIRE(e->stats().evicted >= 1);
  REQUIRE(e->pool_bytes() <= 30000);
});

CASE("gen.pool.line_budget") {
  auto e = engine_of(profile("live", R"("prepare":["hills generate: live pool: 30000"])"));
  e->get("hills(seed: 1, w: 64, h: 64)");
  e->get("hills(seed: 2, w: 64, h: 64)");
  REQUIRE(e->stats().evicted == 1);
});

CASE("prepare.selects_a_part") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: boxwood).leaf[2] generate: first_run"])"));
  REQUIRE(e->resolve("plant(type: boxwood, seed: 3).leaf[2]").mode == Mode::first_run);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 3).leaf[2].art.level[low]").mode == Mode::first_run);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 3).leaf[1]").mode == Mode::live);
});

CASE("prepare.selects_an_lod_level") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: each).art.level[low] generate: first_run pool"])"));
  const Resolved r = e->resolve("plant(type: fern, seed: 9).art.level[low]");
  REQUIRE(r.mode == Mode::first_run);
  REQUIRE(r.pool);
  REQUIRE(e->resolve("plant(type: fern, seed: 9).art.level[full]").mode == Mode::live);
});

CASE("prepare.selects_a_texture") {
  auto e = engine_of(profile("live", R"("prepare":["foliage.art.texture generate: first_run texture: exact"])"));
  const Resolved r = e->resolve("foliage(seed: 7).art.texture");
  REQUIRE(r.mode == Mode::first_run);
  REQUIRE(r.texture == "exact");
});

CASE("prepare.a_live_texture_never_rests") {
  Scratch s;
  FolderStore store(s.dir);
  auto e = engine_of(profile("first_run", R"("prepare":["foliage.art.texture texture: live"])"), &store);
  const Got got = e->get("foliage(seed: 7).art.texture");
  REQUIRE(got.resolved.mode == Mode::live);
  REQUIRE(!store.get(got.resolved.key).has_value());
});

CASE("prepare.selects_a_shader") {
  auto e = engine_of(profile("live", R"("prepare":["plant.art.shader generate: on_load"])"));
  REQUIRE(e->resolve("plant.art.shader").mode == Mode::on_load);
  REQUIRE(e->resolve("plant(type: fern, seed: 2).art.shader").mode == Mode::on_load);
  REQUIRE(e->resolve("plant(type: fern, seed: 2)").mode == Mode::live);
  const std::string text(flora::flora_motion_head());
  const Blob b = e->get("plant.art.shader").bytes;
  REQUIRE(std::string(b->begin(), b->end()) == text);
});

CASE("prepare.selects_a_seed_range") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: boxwood, seed: 1..100) generate: on_load pool"])"));
  REQUIRE(e->resolve("plant(type: boxwood, seed: 1)").mode == Mode::on_load);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 100)").mode == Mode::on_load);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 101)").mode == Mode::live);
  REQUIRE(e->resolve("plant(type: fern, seed: 5)").mode == Mode::live);
});

CASE("prepare.selects_a_type") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: boxwood) generate: first_run"])"));
  REQUIRE(e->resolve("plant(type: boxwood, seed: 3)").mode == Mode::first_run);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 4).leaf[0]").mode == Mode::first_run);
  REQUIRE(e->resolve("plant(type: fern, seed: 3)").mode == Mode::live);
});

CASE("prepare.most_specific_line_wins") {
  auto e = engine_of(profile("live", R"("prepare":["plant generate: on_load","plant(type: boxwood) generate: first_run","plant(type: boxwood, seed: 3) generate: build"])"));
  REQUIRE(e->resolve("plant(type: fern, seed: 3)").mode == Mode::on_load);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 4)").mode == Mode::first_run);
  REQUIRE(e->resolve("plant(type: boxwood, seed: 3)").mode == Mode::build);
});

CASE("prepare.never_changes_bits") {
  auto bare = engine_of(profile("live"));
  auto hinted = engine_of(profile("live", R"("prepare":["plant generate: on_load pool","foliage generate: on_load","hills generate: on_load pool: 99999999"])"));
  for (const std::string& path : kPaths) REQUIRE(*bare->get(path).bytes == *hinted->get(path).bytes);
  REQUIRE(bare->resolve(kPaths[0]).key == hinted->resolve(kPaths[0]).key);
});

CASE("pack.a_build_path_it_lacks_warns_once_and_a_release_can_list_it") {
  std::vector<std::string> said;
  auto text = profile("live", R"("prepare":["foliage(seed: 7) generate: build"])");
  Config config;
  config.target = parse_target(text);
  const Pack empty(write_pack({}));
  config.pack = &empty;
  config.warn = [&](const std::string& line) { said.push_back(line); };
  Engine e(std::move(config));
  add_flora_sources(e);
  const Got first = e.get("foliage(seed: 7)");
  e.begin_load();
  const Got second = e.get("foliage(seed: 7)");
  REQUIRE(first.from == From::generated);
  REQUIRE(second.from == From::generated);
  REQUIRE(said.size() == 1);
  REQUIRE(said[0].find("foliage(") != std::string::npos);
  REQUIRE(e.missing_from_pack(empty).size() == 1);
  const Pack full(write_pack({{e.resolve("foliage(seed: 7)").key, *first.bytes}}));
  REQUIRE(e.missing_from_pack(full).empty());
});

CASE("prepare.an_unprepared_piece_is_live") {
  auto e = engine_of(profile("build"));
  REQUIRE(e->get("hills(seed: 7)").from == From::generated);
  REQUIRE(e->stats().unprepared == 1);
});

CASE("prepare.lists_each_and_ranges_never_open_seeds") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: each, seed: 1) generate: first_run","plant(type: boxwood, seed: 1..3).art.level[low] generate: first_run","plant(type: each).art.level[low] generate: first_run"])"));
  const std::vector<std::string> list = e->ahead(Mode::first_run);
  REQUIRE(list.size() == flora::plant_kinds().size() + 3);
  REQUIRE(std::count(list.begin(), list.end(), "plant(seed:2,type:boxwood).art.level[low]") == 1);
});

CASE("prepare.refuses_open_seed_for_build") {
  auto e = engine_of(profile("live", R"("prepare":["plant(type: boxwood) generate: build"])"));
  test::refuses("GEN205", [&] { e->ahead(Mode::build); });
});

CASE("prepare.refuses_bad_lines") {
  test::refuses("GEN203", [] { parse_prepare_line("plant(type: x)"); });
  test::refuses("GEN207", [] { parse_prepare_line("plant generate: soon"); });
  test::refuses("GEN203", [] { parse_prepare_line("plant generate: live texture: blue"); });
  test::refuses("GEN204", [] { parse_target(profile("live", R"("prepare":["plant generate: live","plant generate: build"])")); });
  test::refuses("GEN201", [] { parse_path("plant(type: "); });
  auto e = engine_of(profile("live"));
  test::refuses("GEN201", [&] { e->resolve("plant(type: each, seed: 1)"); });
  test::refuses("GEN202", [&] { e->resolve("nothing(seed: 1)"); });
  test::refuses("GEN202", [&] { e->get("plant(type: not-a-plant, seed: 1)"); });
});

CASE("gen.pack.is_byte_identical_on_repeat") {
  REQUIRE(pack_of(profile("build")) == pack_of(profile("build")));
});

CASE("gen.pack.tampered_entry_refused") {
  Bytes file = pack_of(profile("build"));
  file[file.size() - 1] ^= 1;
  test::refuses("GEN206", [&] { Pack pack(file); });
  test::refuses("GEN206", [] { Pack pack(Bytes{1, 2, 3}); });
});

CASE("gen.loader.real_progress_a_slice_at_a_time") {
  Scratch s;
  FolderStore store(s.dir);
  auto e = engine_of(profile("first_run"), &store);
  Loader loader(*e, {"hills(seed: 7, w: 128, h: 128)", "foliage(seed: 7).art.texture"});
  double last = 0;
  int calls = 0;
  while (loader.step(1)) {
    REQUIRE(loader.progress() >= last);
    REQUIRE(loader.progress() <= 1);
    last = loader.progress();
    calls += 1;
  }
  REQUIRE(calls > 5);
  REQUIRE(loader.progress() == 1);
  REQUIRE(*e->get("hills(seed: 7, w: 128, h: 128)").bytes == *engine_of(profile("live"))->get("hills(seed: 7, w: 128, h: 128)").bytes);
});

CASE("gen.report.is_json_with_real_names") {
  auto e = engine_of(profile("live"));
  e->get("hills(seed: 7)");
  const json::Value r = e->report();
  REQUIRE(r["target"].as_string() == "test");
  REQUIRE(r["generated"].as_number() == 1);
  REQUIRE(r["pool"][std::size_t{0}]["path"].as_string() == "hills(seed:7)");
});

CASE("gen.engine_digest_is_built_in") {
  REQUIRE(Engine::built_digest().size() == 64);
  REQUIRE(engine_of(profile("live"))->engine_digest() == Engine::built_digest());
});

// ---- fix

CASE("fix.sets_an_argument_on_one_target") {
  auto bare = engine_of(profile("live"));
  auto small = engine_of(profile("live", R"("fix":["foliage.art.texture size: 8"])"));
  const Blob a = bare->get("foliage(seed: 7).art.texture").bytes, b = small->get("foliage(seed: 7).art.texture").bytes;
  REQUIRE(*a != *b);
  REQUIRE(flora::load_foliage_atlas(*b).cell[0] == 8);
  // Only the path it names.
  REQUIRE(*bare->get("hills(seed: 7)").bytes == *small->get("hills(seed: 7)").bytes);
});

CASE("fix.keys_differ_so_caches_never_mix") {
  Scratch s;
  FolderStore store(s.dir);
  auto big = engine_of(profile("first_run"), &store);
  auto small = engine_of(profile("first_run", R"("fix":["foliage.art.texture size: 8"])"), &store);
  const Got a = big->get("foliage(seed: 7).art.texture");
  const Got b = small->get("foliage(seed: 7).art.texture");
  REQUIRE(a.resolved.key != b.resolved.key);
  REQUIRE(b.from == From::generated);
});

CASE("fix.replaces_a_source_by_name") {
  Config c;
  c.target = parse_target(profile("live", R"X("fix":["foliage.art.texture = my.flat(identity, colour: 9)"])X"));
  Engine e(std::move(c));
  add_flora_sources(e);
  Source flat;
  flat.start = [](const Request& r) { return once([r] { return Bytes{static_cast<std::uint8_t>(r.number("colour"))}; }); };
  e.add("my.flat", std::move(flat));
  REQUIRE(*e.get("foliage(seed: 7).art.texture").bytes == Bytes{9});
});

CASE("fix.targets_inherit_from_nothing") {
  auto one = engine_of(profile("live", R"("fix":["foliage.art.texture size: 8"])"));
  auto other = engine_of(profile("live"));
  REQUIRE(one->resolve("foliage(seed: 7).art.texture").request.arg("size") == "8");
  REQUIRE(other->resolve("foliage(seed: 7).art.texture").request.arg("size") == "16");
});

CASE("fix.most_specific_wins") {
  auto e = engine_of(profile("live", R"("fix":["foliage size: 8","foliage(seed: 7) size: 12"])"));
  REQUIRE(e->resolve("foliage(seed: 7).art.texture").request.arg("size") == "12");
  REQUIRE(e->resolve("foliage(seed: 6).art.texture").request.arg("size") == "8");
});

CASE("fix.anim_and_camera_reach_the_engine") {
  REQUIRE(parse_fix_line("sedan.anim.drive frames: 4 view: eight").args.at("frames") == "4");
  REQUIRE(parse_fix_line("sedan.anim.drive view: top").args.at("view") == "top");
  REQUIRE(parse_fix_line("sedan.camera view: side").args.at("view") == "side");
  REQUIRE(parse_fix_line("game.camera = top_down").replace == "top_down");
  test::refuses("GEN209", [] { parse_fix_line("sedan.anim.drive frames: 0"); });
  test::refuses("GEN209", [] { parse_fix_line("sedan.anim.drive frames: lots"); });
  test::refuses("GEN209", [] { parse_fix_line("sedan.anim.drive view: sideways"); });
  test::refuses("GEN209", [] { parse_fix_line("sedan.camera frames: 4"); });
  // A frame count changes the key, so a baked animation never answers for another.
  auto plain = engine_of(profile("live"));
  auto fixed = engine_of(profile("live", R"("fix":["foliage.anim.sway frames: 4"])"));
  const Resolved a = plain->resolve("foliage(seed: 7).anim.sway"), b = fixed->resolve("foliage(seed: 7).anim.sway");
  REQUIRE(b.request.arg("frames") == "4");
  REQUIRE(a.key != b.key);
});

CASE("fix.refuses_what_needs_molten") {
  test::refuses("GEN208", [] { parse_fix_line("sedan.rule.steer = my.steer_grid"); });
  test::refuses("GEN208", [] { parse_fix_line("sedan.sound.engine frames: 4"); });
  test::refuses("GEN208", [] { parse_fix_line("game.rule.waves = my.waves"); });
  test::refuses("GEN208", [] { parse_fix_line("game.art size: 8"); });
  test::refuses("GEN209", [] { parse_fix_line("sedan.art"); });
  test::refuses("GEN209", [] { parse_fix_line("sedan.art size"); });
});

// ---- envelopes, as a native host reads them

Bytes kenv(const std::string& manifest, const Bytes& body) {
  Bytes out{'K', 'E', 'N', 'V'};
  const std::uint32_t n = static_cast<std::uint32_t>(manifest.size());
  for (int i = 0; i < 4; i += 1) out.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
  out.insert(out.end(), manifest.begin(), manifest.end());
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

std::string manifest_for(const Bytes& body) {
  const std::string digest = "0x" + sha256_hex(std::span<const std::uint8_t>(body));
  return R"({"schema":"keel-envelope@1","id":"keel/x","version":"1.0.0","contract":{"exports":[],"vectors":null},"parts":{"wasm":[{"name":"main","digest":")" + digest + R"(","bytes":)" + std::to_string(body.size()) + R"(}]},"sources":{")" + digest + R"(":"0xabc"}})";
}

CASE("env.native_host_reads_and_hashes") {
  const Bytes body{0, 'a', 's', 'm', 1, 0, 0, 0};
  const Envelope e = read_envelope(kenv(manifest_for(body), body));
  REQUIRE(e.id == "keel/x");
  REQUIRE(e.blobs.begin()->second == body);
  const std::vector<std::string> web{"wasm", "js"}, gbc{"native"};
  REQUIRE(pick_part(e, web).form == "wasm");
  test::refuses("ENV104", [&] { pick_part(e, gbc); });
});

CASE("env.native_host_refuses_a_tampered_part") {
  const Bytes body{0, 'a', 's', 'm', 1, 0, 0, 0};
  Bytes file = kenv(manifest_for(body), body);
  file.back() ^= 1;
  test::refuses("ENV103", [&] { read_envelope(file); });
});

CASE("env.native_host_refuses_a_malformed_file") {
  test::refuses("ENV105", [] { read_envelope(Bytes{1, 2}); });
  test::refuses("ENV101", [] { parse_envelope_manifest(R"({"schema":"other"})"); });
  test::refuses("ENV102", [] { parse_envelope_manifest(R"({"schema":"keel-envelope@1","id":"a","version":"1","parts":{},"sources":{}})"); });
  test::refuses("ENV108", [] { parse_envelope_manifest(R"({"schema":"keel-envelope@1","id":"a","version":"1","parts":{"js":[{"name":"m","digest":"0x1","bytes":0}]},"sources":{}})"); });
});

}  // namespace

int main(int argc, char** argv) {
  int passed = 0, failed = 0;
  for (const test::Case& c : test::cases()) {
    if (argc > 1 && c.name.find(argv[1]) == std::string::npos) continue;
    try {
      c.run();
      std::printf("ok %s\n", c.name.c_str());
      passed += 1;
    } catch (const std::exception& e) {
      std::printf("FAIL %s: %s\n", c.name.c_str(), e.what());
      failed += 1;
    }
  }
  std::printf("%d passed, %d failed\n", passed, failed);
  return failed == 0 ? 0 : 1;
}
