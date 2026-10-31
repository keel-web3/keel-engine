// KEEL's bit codec, generic over any schema (packages/codec/src/codec.ts, codec-primitives.ts, document.ts), and the specimen
// program layer on top of it.
//
// Values are keel::json::Value, in the shape TypeScript's decode() returns -- so canonical JSON (and item hashes) match --
// with the few things JSON has no word for spelled as the TypeScript JSON view spells them: bytes and biguint as "0x" hex
// (a biguint padded to its width), and an optional left out anywhere but a struct field as {"$none": true}. A struct's
// absent optional is an absent key. Numbers are doubles, -0, NaN and the infinities included (canonical JSON refuses the
// last three, as canonicalJson does).
//
// A document is a header then a body. Header "id": 0xB1 and the schema id's first 4 bytes; "self": 0xB2, a LEB128 length and
// the schema's own canonical bytes; "none": the body alone. A body is LEB128 of its text section's length, the value's bits
// (fields in schema order, most significant bit first), zero padding to a byte, then the text section (each string's UTF-8).
// Decoding refuses exactly what the TypeScript refuses, with its messages (keel::CodecError: "path: why (at bit N)").
#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "keel/bits.hpp"
#include "keel/json.hpp"
#include "keel/program.hpp"
#include "keel/schema.hpp"

namespace keel {

namespace codec {

/** The string tables ref() fields write through (one per table name, first-use order), and dyn()'s number and shape tables.
 *  Documents encoded (or decoded) with one Tables share them; by default each document starts empty. */
class Tables {
 public:
  struct Strings {
    std::vector<std::string> list;
    std::unordered_map<std::string, std::size_t> index;
  };
  struct Numbers {
    std::vector<double> list;
    std::unordered_map<std::uint64_t, std::size_t> index;  // (keyed as a JavaScript Map keys numbers: -0 is 0, NaN is NaN)
  };
  struct Shapes {
    std::vector<std::vector<std::string>> list;
    std::unordered_map<std::string, std::size_t> index;
  };
  Strings& strings(const std::string& table) { return strings_[table]; }
  Numbers& numbers(const std::string& table) { return numbers_[table]; }
  Shapes& shapes(const std::string& table) { return shapes_[table]; }
  /** Add a string to a table (as createTables({name: [...]}) does); its index. */
  std::size_t add(const std::string& table, const std::string& s);

 private:
  std::map<std::string, Strings> strings_;
  std::map<std::string, Numbers> numbers_;
  std::map<std::string, Shapes> shapes_;
};

/** A value's body alone (encodeRaw / decodeRaw). */
std::vector<std::uint8_t> encode_raw(const schema::Type& schema, const json::Value& value, Tables* tables = nullptr, bool strict = true);
json::Value decode_raw(const schema::Type& schema, std::span<const std::uint8_t> bytes, Tables* tables = nullptr);

enum class HeaderMode { id, self, none };
struct Header {
  HeaderMode mode = HeaderMode::none;
  std::string id;          // "id": the 8-hex short id; "self": the carried schema's full id
  schema::Type schema;     // "self": the carried schema
  std::size_t body_byte = 0;
};
/** readHeader: what a document's first bytes say (anything else is a bare body). */
Header read_header(std::span<const std::uint8_t> bytes);

/** Schemas by id (64 hex), short id (8 hex) and name@version: where a document's "id" header is looked up. */
class Registry {
 public:
  /** Register a schema; its id. */
  std::string add(const schema::Type& schema);
  /** By id, short id or name@version; null when unknown. */
  schema::Type find(const std::string& key) const;

 private:
  std::map<std::string, schema::Type> by_key_;
};

/** encode(schema, value, {header}): a document. */
std::vector<std::uint8_t> encode(const schema::Type& schema, const json::Value& value, HeaderMode header = HeaderMode::id, Tables* tables = nullptr,
                                 bool strict = true);
/**
 * decode(schema, bytes): a document read with `schema`. Its header must name this schema (an "id" header with its short id, or
 * a "self" header carrying it) or be absent. KEEL native has no schema evolution yet: a document written with another schema
 * is refused (the TypeScript would read it if the evolution rules allow).
 */
json::Value decode(const schema::Type& schema, std::span<const std::uint8_t> bytes, const Registry* registry = nullptr, Tables* tables = nullptr);

struct Document {
  schema::Type schema;
  std::string id;
  Header header;
  json::Value value;
};
/** readDocument: any document, read with the schema its header carries or the registry knows. */
Document read_document(std::span<const std::uint8_t> bytes, const Registry* registry = nullptr);

}  // namespace codec

// ---------------------------------------------------------------- specimen programs

/** The SPECIMEN_PROGRAM this build embeds (src/codec/specimen_schema.inc, written by native/tools/specimen-schema.ts from the
 *  engine). A target ships its own as schema.kbin; load that with schema::decode_schema and pass it below. */
const schema::Type& specimen_schema();
/** schemaId(specimen_schema()). */
const std::string& specimen_schema_id();
/** The codec label a catalogue names its programs with: `keel/bake/specimen@1:<schema id>`. */
std::string specimen_codec(const schema::Type& schema = specimen_schema());

/** decode(schema, bytes) as a Program. Unknown enumeration values decode (as unknown Choices); fields this build has no
 *  member for are left out, and a part or repeat kind it can't represent is a CodecError. */
Program decode_program(std::span<const std::uint8_t> bytes, const schema::Type& schema = specimen_schema());
/** encode(schema, program): the bytes the server stores (with the schema's id header). */
std::vector<std::uint8_t> encode_program(const Program& program, const schema::Type& schema = specimen_schema());

/** The program as the JSON object the TypeScript holds (optional fields absent when absent). */
json::Value program_to_json(const Program& program);
/** canonicalJson of that object. */
std::string program_canonical(const Program& program);
/** One part as JSON (box and wedge: c, h, yaw, lo; capsule: a, b, r; then what is present of tone, material, joint, detail). */
json::Value part_to_json(const Part& part);
/**
 * A program from its JSON object (a decoded value). Lenient where the schema may have grown: an enumeration name this build
 * doesn't know becomes an unknown Choice, and fields it has no member for are ignored. Strict about types (CodecError).
 */
Program program_from_json(const json::Value& value);

/** An item's hash: sha256 hex of canonicalJson({concept, name, text, category, tags, program}), from the decoded value. This
 *  is the one to verify a bundle with: it needs no knowledge of the program's fields. */
std::string item_hash(std::string_view concept_, std::string_view name, std::string_view text, std::string_view category,
                      std::span<const std::string> tags, const json::Value& program);
/** The same from a Program (exact while the schema has no fields Program lacks). */
std::string item_hash(std::string_view concept_, std::string_view name, std::string_view text, std::string_view category,
                      std::span<const std::string> tags, const Program& program);

/** Whether `s` is UTF-8 a JavaScript string could have come from (no malformed bytes, no surrogate code points). */
bool well_formed_utf8(std::string_view s);

/** toBase64: the URL-safe alphabet, no padding. */
std::string to_base64(std::span<const std::uint8_t> bytes);
/** fromBase64. Throws CodecError on a letter outside the alphabet. */
std::vector<std::uint8_t> from_base64(std::string_view text);

}  // namespace keel
