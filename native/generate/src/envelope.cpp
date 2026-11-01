#include "keel/generate/envelope.hpp"

#include <algorithm>

#include "keel/generate/error.hpp"
#include "keel/sha256.hpp"

namespace keel::generate {
namespace {

std::uint32_t read_u32(const std::uint8_t* p) { return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24; }

void read_form(const json::Value& parts, std::string_view form, Envelope& out) {
  const json::Value* list = parts.find(form);
  if (list == nullptr) return;
  for (const json::Value& p : list->as_array()) {
    EnvelopePart part;
    part.form = std::string(form);
    part.name = p["name"].as_string();
    part.digest = p["digest"].as_string();
    part.bytes = p["bytes"].as_number();
    out.parts.push_back(std::move(part));
  }
}

}  // namespace

Envelope parse_envelope_manifest(std::string_view text) {
  Envelope out;
  try {
    out.manifest = json::parse(text);
  } catch (const json::Error& e) {
    fail("ENV105", e.what());
  }
  const json::Value& m = out.manifest;
  const json::Value* schema = m.find("schema");
  if (schema == nullptr || !schema->is_string() || schema->as_string() != "keel-envelope@1") fail("ENV101");
  try {
    out.id = m["id"].as_string();
    out.version = m["version"].as_string();
    for (const std::string_view form : {"js", "wasm", "native", "assets"}) read_form(m["parts"], form, out);
    if (out.parts.empty()) fail("ENV102", out.id);
    for (const EnvelopePart& part : out.parts) {
      const json::Value* bound = m["sources"].find(part.digest);
      if (bound == nullptr) fail("ENV108", part.form + "/" + part.name);
    }
    // A kernels part runs over the module's JavaScript, joined by its glue.
    const auto has = [&](std::string_view form, std::string_view name) {
      for (const EnvelopePart& part : out.parts) if (part.form == form && part.name == name) return true;
      return false;
    };
    if (has("wasm", "kernels") && !(has("js", "main") && has("js", "wasm-glue"))) fail("ENV109", out.id);
  } catch (const json::Error& e) {
    fail("ENV105", e.what());
  }
  return out;
}

Envelope read_envelope(std::span<const std::uint8_t> file) {
  if (file.size() < 8 || !std::equal(file.begin(), file.begin() + 4, "KENV")) fail("ENV105", "mark");
  const std::size_t length = read_u32(file.data() + 4);
  if (length > file.size() - 8) fail("ENV105", "manifest length");
  const std::string_view text(reinterpret_cast<const char*>(file.data() + 8), length);
  Envelope out = parse_envelope_manifest(text);
  std::size_t at = 8 + length;
  std::map<std::string, bool> seen;
  // A part shared by two forms sits in the file once, in manifest order.
  for (const EnvelopePart& part : out.parts) {
    if (seen[part.digest]) continue;
    seen[part.digest] = true;
    const std::size_t bytes = static_cast<std::size_t>(part.bytes);
    if (bytes > file.size() - at) fail("ENV105", part.name);
    const auto body = file.subspan(at, bytes);
    at += bytes;
    if ("0x" + sha256_hex(body) != part.digest) fail("ENV103", out.id + " " + part.form + "/" + part.name);
    out.blobs.emplace(part.digest, Bytes(body.begin(), body.end()));
  }
  if (at != file.size()) fail("ENV105", "trailing bytes");
  return out;
}

const EnvelopePart& pick_part(const Envelope& envelope, std::span<const std::string> forms) {
  for (const std::string& form : forms) {
    for (const EnvelopePart& part : envelope.parts) {
      if (part.form == form) return part;
    }
  }
  fail("ENV104", envelope.id);
}

std::string envelope_digest(const json::Value& manifest) { return "0x" + sha256_hex(json::canonical(manifest)); }

}  // namespace keel::generate
