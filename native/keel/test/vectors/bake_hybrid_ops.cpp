// The ops behind bake's hybrid records: vectors/tools/bake-hybrid-ops.ts, op for op.
#include <exception>
#include <span>
#include <string>
#include <vector>

#include "keel/bake_hybrid.hpp"
#include "keel/json.hpp"
#include "keel/schema.hpp"
#include "keel/sha256.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

std::string sha(const std::vector<std::uint8_t>& a) { return s(sha256_hex(std::span<const std::uint8_t>(a.data(), a.size()))); }

}  // namespace

void add_bake_hybrid_ops(Table& t) {
  t["bake.hybrid.schema"] = [](const Tokens&) -> Tokens { return {s(schema::schema_id(hybrid_schema()))}; };
  t["bake.hybrid.record"] = [](const Tokens& in) -> Tokens {
    const json::Value record = json::parse(s_of(in[0]));
    const std::vector<std::uint8_t> bytes = record_bytes(record), back = record_bytes(read_record(bytes)), cut = record_bytes(record_prefix(record, static_cast<double>(u(in[1])))), none = record_bytes(record_prefix(record, 0));
    return {sha(bytes), u(bytes.size()), sha(back), sha(cut), sha(none)};
  };
  t["bake.hybrid.refuses"] = [](const Tokens& in) -> Tokens {
    std::string thrown = "none";
    try {
      const json::Value record = json::parse(s_of(in[0]));
      record_prefix(record, static_cast<double>(u(in[1])));
    } catch (const std::exception& e) {
      thrown = e.what();
    }
    return {s(thrown)};
  };
}

}  // namespace keel::vectors
