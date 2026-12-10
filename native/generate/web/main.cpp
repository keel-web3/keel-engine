// The WebAssembly face of keel_generate: plain C calls, so a thin loader drives it with no glue and no Asyncify. Browser storage is
// asynchronous and C++ isn't, so web/keel-loader.mjs reads storage first and offers what it finds, and writes back what's new after.
#include <emscripten/emscripten.h>

#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>

#include "keel/generate/error.hpp"
#include "keel/generate/levels.hpp"
#include "keel/generate/sources.hpp"
#include "keel/generate/shape_bake.hpp"
#include "keel/sha256.hpp"

using namespace keel::generate;

namespace {

struct Session {
  std::unique_ptr<MemoryStore> cache;
  std::unique_ptr<Pack> pack;
  std::unique_ptr<Engine> engine;
  std::map<int, Job> jobs;
  std::map<int, Got> got;
  int next = 1;
  std::string text, error;
  Bytes bytes;
};
Session* s = nullptr;

/** A call that can fail returns this, and kg_error says why. */
template <class Work>
int guarded(Work&& work) {
  try {
    return work();
  } catch (const Error& e) {
    s->error = e.json();
  } catch (const std::exception& e) {
    s->error = keel::json::canonical(keel::json::Object{{"code", "GEN202"}, {"why", e.what()}, {"fix", ""}, {"detail", ""}});
  }
  return -1;
}

}  // namespace

extern "C" {

/** Opens a session from a target profile. `pack` may be null. Returns 0, or -1 with kg_error. */
EMSCRIPTEN_KEEPALIVE int kg_open(const char* profile, const std::uint8_t* pack, int pack_bytes, const char* engine_digest) {
  delete s;
  s = new Session();
  return guarded([&] {
    s->cache = std::make_unique<MemoryStore>();
    if (pack != nullptr) s->pack = std::make_unique<Pack>(std::span<const std::uint8_t>(pack, static_cast<std::size_t>(pack_bytes)));
    Config config;
    config.target = parse_target(profile);
    config.cache = s->cache.get();
    config.pack = s->pack.get();
    if (engine_digest != nullptr) config.engine_digest = engine_digest;
    s->engine = std::make_unique<Engine>(std::move(config));
    add_flora_sources(*s->engine);
    add_elevation_sources(*s->engine);
    return 0;
  });
}

EMSCRIPTEN_KEEPALIVE const char* kg_error() { return s->error.c_str(); }
EMSCRIPTEN_KEEPALIVE const char* kg_engine() { return s->engine->engine_digest().c_str(); }

/** Accept a live definition after opening the session. The immutable id selects this exact authored input. */
EMSCRIPTEN_KEEPALIVE const char* kg_add_shape(const char* node_json) {
  const int ok = guarded([&] {
    s->text = add_shape_source(*s->engine, keel::json::parse(node_json));
    return 0;
  });
  return ok == 0 ? s->text.c_str() : nullptr;
}

/** The prepared paths for a mode, as a JSON list. */
EMSCRIPTEN_KEEPALIVE const char* kg_ahead(const char* mode) {
  const int ok = guarded([&] {
    keel::json::Array list;
    for (const std::string& path : s->engine->ahead(parse_mode(mode))) list.emplace_back(path);
    s->text = keel::json::canonical(std::move(list));
    return 0;
  });
  return ok == 0 ? s->text.c_str() : nullptr;
}

/** {"key","mode"} for a path, with nothing generated. */
EMSCRIPTEN_KEEPALIVE const char* kg_resolve(const char* path) {
  const int ok = guarded([&] {
    const Resolved r = s->engine->resolve(path);
    s->text = keel::json::canonical(keel::json::Object{{"key", r.key}, {"mode", std::string(mode_name(r.mode))}});
    return 0;
  });
  return ok == 0 ? s->text.c_str() : nullptr;
}

/** Gives the engine an entry from browser storage. It's checked when used. */
EMSCRIPTEN_KEEPALIVE void kg_offer(const char* key, const std::uint8_t* entry, int bytes) {
  s->cache->offer(key, Bytes(entry, entry + bytes));
}

/** Starts a path. A handle, or -1. */
EMSCRIPTEN_KEEPALIVE int kg_begin(const char* path) {
  return guarded([&] {
    const int id = s->next++;
    s->jobs.emplace(id, s->engine->begin(path));
    return id;
  });
}

/** Runs up to `slices` steps. 1 while there's more, 0 when done, -1 on an error. */
EMSCRIPTEN_KEEPALIVE int kg_step(int job, int slices) {
  return guarded([&] {
    Job& j = s->jobs.at(job);
    for (int i = 0; i < slices && !j.done(); i += 1) j.step();
    return j.done() ? 0 : 1;
  });
}

EMSCRIPTEN_KEEPALIVE double kg_progress(int job) { return s->jobs.at(job).progress(); }

/** Commits a done job. Returns its bytes' length, or -1. Read with kg_bytes and kg_from. */
EMSCRIPTEN_KEEPALIVE int kg_finish(int job) {
  return guarded([&] {
    Got got = s->jobs.at(job).finish();
    s->jobs.erase(job);
    const int size = static_cast<int>(got.bytes->size());
    s->got.insert_or_assign(job, std::move(got));
    return size;
  });
}
EMSCRIPTEN_KEEPALIVE const std::uint8_t* kg_bytes(int job) { return s->got.at(job).bytes->data(); }
EMSCRIPTEN_KEEPALIVE const char* kg_from(int job) {
  s->text = std::string(from_name(s->got.at(job).from));
  return s->text.c_str();
}
EMSCRIPTEN_KEEPALIVE const char* kg_digest(int job) {
  s->text = keel::sha256_hex(std::span<const std::uint8_t>(*s->got.at(job).bytes));
  return s->text.c_str();
}
EMSCRIPTEN_KEEPALIVE void kg_release(int job) { s->jobs.erase(job); s->got.erase(job); }

/** Everything new since the last call, as a blob the loader walks: 64 key characters, a u32 length, the entry, repeated. */
EMSCRIPTEN_KEEPALIVE int kg_drain() {
  s->bytes.clear();
  for (const auto& [key, entry] : s->cache->drain()) {
    s->bytes.insert(s->bytes.end(), key.begin(), key.end());
    const std::uint32_t n = static_cast<std::uint32_t>(entry.size());
    for (int i = 0; i < 4; i += 1) s->bytes.push_back(static_cast<std::uint8_t>(n >> (8 * i)));
    s->bytes.insert(s->bytes.end(), entry.begin(), entry.end());
  }
  return static_cast<int>(s->bytes.size());
}
EMSCRIPTEN_KEEPALIVE const std::uint8_t* kg_drained() { return s->bytes.data(); }

EMSCRIPTEN_KEEPALIVE const char* kg_report() {
  s->text = keel::json::canonical(s->engine->report());
  return s->text.c_str();
}
EMSCRIPTEN_KEEPALIVE void kg_begin_load() { s->engine->begin_load(); }
}
