// keel/world: what a world can do without a world: seeds, its named streams and lock text. createWorld holds live objects, entities and systems in JavaScript, so it stays there.
#include "keel/world_settings.hpp"
#include "kp.hpp"

#include <cmath>
#include <memory>
#include <string>

namespace w = keel::world;

namespace {
std::unique_ptr<w::NamedStream> held_stream;
std::string held_seed, held_locks;
}

KP_EXPORT w::NamedStream* kp_stream_new(const char* seed, std::size_t seed_len, const char* name, std::size_t name_len) { return new w::NamedStream(kp::text(seed, seed_len), std::string(name, name_len), 0); }
KP_EXPORT void kp_stream_free(w::NamedStream* s) { delete s; }
/** One draw at the cursor JavaScript holds: the cursor moves on there. */
KP_EXPORT double kp_stream_f(w::NamedStream* s, double cursor) { s->cursor = cursor; return s->f(); }
KP_EXPORT void kp_stream_prepare(const char* seed, std::size_t seed_len, const char* name, std::size_t name_len) { held_stream = std::make_unique<w::NamedStream>(kp::text(seed, seed_len), std::string(name, name_len), 0); }
KP_EXPORT double kp_stream_repeat(int n) {
  double sum = 0;
  for (int i = 0; i < n; i += 1) sum += held_stream->f();
  return sum;
}

KP_EXPORT int kp_world_seed(const char* at, std::size_t bytes) { KP_GUARD(kp::out(std::string_view(w::world_seed(kp::text(at, bytes))));) }
KP_EXPORT void kp_seed_prepare(const char* at, std::size_t bytes) { held_seed.assign(at, bytes); }
KP_EXPORT double kp_seed_repeat(int n) {
  double sum = 0;
  std::string text = held_seed;
  for (int i = 0; i < n; i += 1) {
    // A new last letter each turn, or the compiler lifts the call out of the loop.
    text.back() = static_cast<char>('a' + i % 26);
    sum += static_cast<unsigned char>(w::world_seed(text)[2]);
  }
  return sum;
}

namespace {
namespace json = keel::json;
// world::stringify, keeping a -0: it prints as 0, and the TypeScript's JSON.parse keeps the sign.
void put(std::string& s, const json::Value& v) {
  switch (v.type()) {
    case json::Type::number: if (v.as_number() == 0 && std::signbit(v.as_number())) s += "-0"; else s += json::number_text(v.as_number()); break;
    case json::Type::array: {
      s += '[';
      bool first = true;
      for (const json::Value& x : v.as_array()) { if (!first) s += ','; first = false; put(s, x); }
      s += ']';
      break;
    }
    case json::Type::object: {
      s += '{';
      bool first = true;
      for (const auto& [k, x] : v.as_object()) { if (!first) s += ','; first = false; json::write_quoted(s, k); s += ':'; put(s, x); }
      s += '}';
      break;
    }
    default: s += w::stringify(v);
  }
}
std::string locks_json(std::string_view text) {
  std::string out = "[";
  bool first = true;
  for (const w::LockText& l : w::parse_locks(text)) {
    if (!first) out += ',';
    first = false;
    out += "{\"scope\":"; keel::json::write_quoted(out, l.scope);
    out += ",\"key\":"; keel::json::write_quoted(out, l.key);
    out += ",\"value\":"; put(out, l.value);
    out += l.lock ? ",\"lock\":true}" : ",\"lock\":false}";
  }
  return out + "]";
}
}  // namespace
KP_EXPORT int kp_parse_locks(const char* at, std::size_t bytes) { KP_GUARD(kp::out(std::string_view(locks_json(kp::text(at, bytes))));) }
KP_EXPORT void kp_locks_prepare(const char* at, std::size_t bytes) { held_locks.assign(at, bytes); }
KP_EXPORT double kp_locks_repeat(int n) {
  double sum = 0;
  std::string text = held_locks;
  for (int i = 0; i < n; i += 1) {
    text[0] = static_cast<char>('a' + i % 26);
    sum += static_cast<double>(w::parse_locks(std::string_view(text)).size());
  }
  return sum;
}
