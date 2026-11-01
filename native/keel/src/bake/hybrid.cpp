// keel/bake's hybrid.ts: the record as stored, and its prefix.
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include "keel/bake_hybrid.hpp"
#include "keel/codec.hpp"

namespace keel {
namespace {

#include "hybrid_schema.inc"

json::Value with(const json::Value& record, const std::string& key, json::Value value) {
  json::Object out = record.as_object();
  for (auto& field : out) if (field.first == key) {
    field.second = std::move(value);
    return out;
  }
  out.emplace_back(key, std::move(value));
  return out;
}
const json::Array& list(const json::Value& record, const char* key) {
  static const json::Array none;
  const json::Value* v = record.find(key);
  return v ? v->as_array() : none;
}

}  // namespace

const schema::Type& hybrid_schema() {
  static const schema::Type s = schema::decode_schema(std::span<const std::uint8_t>(kHybridSchema, sizeof kHybridSchema));
  return s;
}
std::vector<std::uint8_t> record_bytes(const json::Value& record) { return codec::encode(hybrid_schema(), record); }
json::Value read_record(std::span<const std::uint8_t> bytes) { return codec::decode(hybrid_schema(), bytes); }

json::Value record_prefix(const json::Value& record, double count) {
  const json::Value& recipe = record["recipe"];
  const double total = recipe["count"].as_number();
  if (!(std::floor(count) == count && count >= 0 && count <= total)) throw std::range_error("A record of " + json::number_text(total) + " units has no first " + json::number_text(count) + ".");
  if (count == total) return record;
  const auto below = [&](const char* key) {
    json::Array out;
    for (const json::Value& e : list(record, key)) if (e["unit"].as_number() < count) out.push_back(e);
    return out;
  };
  const json::Array explicit_parts = below("explicit");
  std::vector<double> used;
  for (const json::Value& e : explicit_parts) used.push_back(e["part"].as_number());
  std::sort(used.begin(), used.end());
  used.erase(std::unique(used.begin(), used.end()), used.end());
  const json::Array& parts = list(record, "parts");
  json::Array kept, renumbered;
  for (const double p : used) kept.push_back(parts[static_cast<std::size_t>(p)]);
  for (const json::Value& e : explicit_parts) {
    const double index = static_cast<double>(std::lower_bound(used.begin(), used.end(), e["part"].as_number()) - used.begin());
    renumbered.push_back(with(e, "part", index));
  }
  json::Value out = with(record, "recipe", with(recipe, "count", count));
  out = with(out, "exceptions", below("exceptions"));
  out = with(out, "pins", below("pins"));
  out = with(out, "parts", std::move(kept));
  return with(out, "explicit", std::move(renumbered));
}

}  // namespace keel
