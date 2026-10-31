// KEEL schemas as data (packages/codec/src/schema.ts and canonical.ts): the typed description of a document that the generic
// codec (keel/codec.hpp) reads and writes, built either with the DSL below or -- the point of it -- decoded from a schema's
// canonical bytes. A target ships its program schema as `schema.kbin` (encodeSchema(SPECIMEN_PROGRAM)), so a schema change in
// the engine reaches every native build as data, with no C++ edits.
//
//   decode_schema(bytes) -> Type        the schema-schema's record, rebuilt through the DSL (every rule checked again)
//   encode_schema(type)  -> bytes       the same bytes the TypeScript encodeSchema writes (docs included unless asked)
//   schema_id(type)      -> 64 hex      sha256 of encode_schema(type, docs = false): what a document header names
//
// A Type is an immutable node tree (shared_ptr<const Node>); nodes may be shared. Recursion is a rec node whose body refers
// back with self(depth): depth counts rec nodes outward from the self, as in the TypeScript. SchemaError is a definition error.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "keel/json.hpp"

namespace keel::schema {

class SchemaError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/** Every kind of node, in the order the schema-schema tags them (KINDS in schema.ts; append only). */
enum class Kind : std::uint8_t {
  uint_, int_, bool_, fixed, float_, enum_, varuint, varint, string, ref, bytes, hex, biguint,
  array, optional, nullable, default_, struct_, tuple, union_, alt, map, delta, runs, planes,
  dyn, num, const_, named, rec, self, lz, grow,
};
inline constexpr int kKindCount = 33;
/** The kind's TypeScript name ("uint", "default", ...). */
std::string_view kind_name(Kind);

/** What fixed() does off its grid: round to the nearest step, throw, or keep the value whole as a float64 behind a flag bit. */
enum class OffGrid : std::uint8_t { round, strict, exact };
/** What a value is at run time (alt() branches on it). */
enum class Category : std::uint8_t { number, string, boolean, bigint, null, array, bytes, object, any };
std::string_view category_name(Category);

struct Node;
using Type = std::shared_ptr<const Node>;
struct Field {
  std::string name;
  Type type;
};

/** fixed()'s grid (gridOf): value k / den when 1/step is whole (den), else k * step; k in lo..hi. */
struct Grid {
  double lo = 0, hi = 0, den = 0, step = 0;
  int bits = 0;
  int places = -1;
  double value(double k) const { return den != 0 ? k / den : k * step; }
  double units(double v) const;
};

/** One schema node. Which members mean something depends on `kind` (the comments say which). */
struct Node {
  Kind kind = Kind::bool_;
  int bits = 0;                                  // uint int biguint planes, float (16 32 64)
  double min = 0, max = 0, step = 0;             // fixed
  OffGrid off = OffGrid::round;                  // fixed
  int k = -1;                                    // fixed (-1: fixed width), varuint varint delta (order)
  bool delta = false;                            // fixed
  int group = 0;                                 // varuint varint
  json::Array values;                            // enum: strings, numbers, booleans
  std::uint64_t capacity = 0;                    // enum union
  bool open = false;                             // enum struct
  bool other = false;                            // enum
  std::uint64_t limit = 0;                       // string max, array max
  std::uint64_t length = 0;                      // array length, bytes length, hex bytes
  bool pack_hex = false;                         // string ref
  std::string table;                             // ref
  Type of;                                       // array optional nullable default delta runs named rec lz grow (what it became)
  Type base;                                     // grow: the array as it was
  json::Value value;                             // default (its value), const
  std::vector<Field> fields;                     // struct
  std::vector<std::vector<Field>> ext;           // struct: extension groups
  std::vector<Type> items;                       // tuple alt
  std::string tag;                               // union
  std::vector<Field> variants;                   // union
  Type key, map_value;                           // map
  bool sorted = true;                            // map: "sorted" or "kept"
  std::string name;                              // named
  std::uint64_t version = 1;                     // named
  std::string doc;                               // named
  std::uint64_t depth = 0;                       // self
  int lz_min = 3;                                // lz
  Grid grid;                                     // fixed (derived)
};

// ---------------------------------------------------------------- the DSL (schema.ts), with its checks

Type uint_(int bits);
Type int_(int bits);
Type boolean();
Type fixed(double min, double max, double step, OffGrid off = OffGrid::round, int k = -1, bool delta = false);
Type float16();
Type float32();
Type float64();
Type varuint(int k = 0, int group = 0);
Type varint(int k = 0, int group = 0);
Type num();
Type biguint(int bits);
Type enum_of(json::Array values, std::uint64_t capacity = 0, bool open = false, bool other = false);
Type string(std::uint64_t max = 0, bool pack_hex = false);
Type ref(std::string table = "str", bool pack_hex = false);
Type bytes(std::uint64_t length = 0);
Type hex(std::uint64_t bytes = 0);
Type constant(json::Value value);
Type dyn();
Type array(Type of, std::uint64_t length = 0, std::uint64_t max = 0);
Type optional(Type of);
Type nullable(Type of);
Type with_default(Type of, json::Value value);
Type struct_(std::vector<Field> fields, bool open = false);
Type extend(const Type& base, std::vector<Field> fields);
Type tuple(std::vector<Type> items);
Type union_(std::string tag, std::vector<Field> variants, std::uint64_t capacity = 0);
Type alt(std::vector<Type> of);
Type map(Type key, Type value, bool sorted = true);
Type delta(Type of, int k = 0);
Type runs(Type of);
Type lz(Type of, int min = 3);
/** grow(base, of): a capped array that outgrew its layout. What `base` holds (holds()) is written exactly as `base` writes it;
 *  anything else is base's spare length code (all ones, above its max), then the value as `of`. */
Type grow(Type base, Type of);
Type planes(int bits);
Type named(std::string name, Type of, std::uint64_t version = 1, std::string doc = "");
/** recursive()'s parts: a rec node and the self(depth) nodes inside it. */
Type rec(Type of);
Type self(std::uint64_t depth);

/** categoryOf(): what kind of value a node holds. */
Category category_of(const Node& n);

// ---------------------------------------------------------------- schemas as data (canonical.ts)

/** SCHEMA_SCHEMA: the schema of schemas (`keel/codec/schema`). */
const Type& schema_schema();
/** A schema as the schema-schema's value (toRecord). `docs = false` blanks named() docs, as the id does. */
json::Value to_record(const Type& type, bool docs = true);
/** A record back to a schema, through the DSL (fromRecord). Throws SchemaError. */
Type from_record(const json::Value& record);
/** encodeSchema: the schema's canonical bytes. */
std::vector<std::uint8_t> encode_schema(const Type& type, bool docs = true);
/** decodeSchema: a schema back from its bytes (a schema.kbin file). Throws keel::CodecError or SchemaError. */
Type decode_schema(std::span<const std::uint8_t> bytes);
/** schemaId: sha256 hex of the schema's bytes, docs left out. */
std::string schema_id(const Type& type);
/** shortId: the id's first 8 hex digits (a document header carries these 4 bytes). */
std::string short_id(const Type& type);

// ---------------------------------------------------------------- evolution (evolve.ts)

struct Compatibility {
  /** Data written with `writer` decodes with `reader`. */
  bool ok = true;
  std::vector<std::string> problems, warnings;
};
/** Can data written with `writer` be read with `reader`? */
Compatibility compatibility(const Type& writer, const Type& reader);

}  // namespace keel::schema
