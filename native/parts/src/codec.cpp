// keel/codec: sha256, document decoding through the JSON view, and a retro clip. A schema crosses once, as its own canonical bytes.
#include <cmath>
#include <string>
#include <vector>

#include "keel/codec.hpp"
#include "keel/retro.hpp"
#include "keel/sha256.hpp"
#include "kp.hpp"

namespace {
using keel::json::Value;

std::vector<keel::schema::Type> schemas;
std::vector<std::uint8_t> held_bytes;
int held_schema = 0;
std::vector<keel::Bytes> held_frames;
int held_views = 1, held_anchors = 4;

/** Order kept and -0 kept, which canonical JSON drops. The JSON view has no plain word for NaN or an infinity, so those refuse and the glue runs the TypeScript. */
void write(std::string& out, const Value& v) {
  switch (v.type()) {
    case keel::json::Type::null: out += "null"; return;
    case keel::json::Type::boolean: out += v.as_bool() ? "true" : "false"; return;
    case keel::json::Type::number: {
      const double d = v.as_number();
      if (d == 0 && std::signbit(d)) out += "-0";
      else out += keel::json::number_text(d);
      return;
    }
    case keel::json::Type::string: keel::json::write_quoted(out, v.as_string()); return;
    case keel::json::Type::array: {
      out += '[';
      bool first = true;
      for (const Value& x : v.as_array()) { if (!first) out += ','; first = false; write(out, x); }
      out += ']';
      return;
    }
    case keel::json::Type::object: {
      out += '{';
      bool first = true;
      for (const auto& [k, x] : v.as_object()) { if (!first) out += ','; first = false; keel::json::write_quoted(out, k); out += ':'; write(out, x); }
      out += '}';
      return;
    }
  }
}
std::vector<keel::Bytes> split(const std::uint8_t* at, int count, int each) {
  std::vector<keel::Bytes> list;
  for (int i = 0; i < count; i += 1) list.emplace_back(at + i * each, at + (i + 1) * each);
  return list;
}
void put_clip(const keel::RetroClip& c) {
  std::vector<std::uint8_t> all;
  const std::uint32_t head[3] = {static_cast<std::uint32_t>(c.data.size()), static_cast<std::uint32_t>(c.offsets.size()), static_cast<std::uint32_t>(c.bases.size())};
  const auto add = [&](const void* p, std::size_t n) { const auto* b = static_cast<const std::uint8_t*>(p); all.insert(all.end(), b, b + n); };
  add(head, sizeof head);
  add(c.offsets.data(), c.offsets.size() * 2);
  add(c.bases.data(), c.bases.size() * 2);
  add(c.data.data(), c.data.size());
  kp::out(all);
}
}  // namespace

KP_EXPORT int kp_sha256(const std::uint8_t* at, std::size_t bytes) {
  KP_GUARD(const keel::Digest d = keel::sha256(std::span<const std::uint8_t>(at, bytes)); kp::out(d.data(), d.size());)
}
KP_EXPORT void kp_sha_prepare(const std::uint8_t* at, std::size_t bytes) { held_bytes.assign(at, at + bytes); }
KP_EXPORT int kp_sha_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    // A changed byte each turn, or the digest is one value.
    held_bytes[0] = static_cast<std::uint8_t>(i);
    sum += keel::sha256(std::span<const std::uint8_t>(held_bytes))[0];
  }
  return sum;
}

/** A schema from its own bytes: its handle, or -1 for one this build can't hold. */
KP_EXPORT int kp_schema_add(const std::uint8_t* at, std::size_t bytes) {
  try {
    schemas.push_back(keel::schema::decode_schema({at, bytes}));
    return static_cast<int>(schemas.size()) - 1;
  } catch (...) {
    return -1;
  }
}
KP_EXPORT int kp_decode(int schema, const std::uint8_t* at, std::size_t bytes) {
  KP_GUARD(std::string text; write(text, keel::codec::decode(schemas[static_cast<std::size_t>(schema)], {at, bytes})); kp::out(text);)
}
KP_EXPORT void kp_decode_prepare(const std::uint8_t* at, std::size_t bytes) { held_schema = static_cast<int>(schemas.size()) - 1; held_bytes.assign(at, at + bytes); }
KP_EXPORT int kp_decode_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) {
    std::string text;
    write(text, keel::codec::decode(schemas[static_cast<std::size_t>(held_schema)], held_bytes));
    sum += static_cast<int>(text.size());
  }
  return sum;
}

/** frames: `count` frames of `each` bytes end to end. Out: three lengths, then offsets, bases and data. */
KP_EXPORT int kp_retro_clip(const std::uint8_t* frames, int count, int each, int views, int anchors) {
  KP_GUARD(const auto list = split(frames, count, each); put_clip(keel::encode_retro_clip(list, views, anchors));)
}
KP_EXPORT void kp_retro_prepare(const std::uint8_t* frames, int count, int each, int views, int anchors) {
  held_frames = split(frames, count, each);
  held_views = views; held_anchors = anchors;
}
KP_EXPORT int kp_retro_repeat(int n) {
  int sum = 0;
  for (int i = 0; i < n; i += 1) sum += static_cast<int>(keel::encode_retro_clip(held_frames, held_views, held_anchors).data.size());
  return sum;
}
