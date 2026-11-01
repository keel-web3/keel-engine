// One addressed object per module or work: docs/ENVELOPE.md. `packages/keel/src/envelope.ts` writes them; this is what a native host reads.
// A host hashes what it runs. Parts may be shared between envelopes, so a part is found by digest.
#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/generate/store.hpp"
#include "keel/json.hpp"

namespace keel::generate {

struct EnvelopePart {
  /** js, wasm, native, assets. */
  std::string form;
  std::string name;
  /** 0x and 64 hex digits. */
  std::string digest;
  double bytes = 0;
};

struct Envelope {
  std::string id, version;
  json::Value manifest;
  std::vector<EnvelopePart> parts;
  /** Every member but digests of bytes held in `blobs`: the file's parts by digest. */
  std::map<std::string, Bytes> blobs;
};

/** Reads a manifest: its schema, its parts, and that every part has a source. */
Envelope parse_envelope_manifest(std::string_view json_text);
/** Reads a .kenv file and hashes every part. Refuses a part that doesn't hash to its digest (ENV103). */
Envelope read_envelope(std::span<const std::uint8_t> file);
/** The form to run, the first in `forms` the envelope has. Refuses (ENV104) when it has none of them. */
const EnvelopePart& pick_part(const Envelope& envelope, std::span<const std::string> forms);
/** sha256 of the manifest's canonical JSON, as 0x hex. */
std::string envelope_digest(const json::Value& manifest);

}  // namespace keel::generate
