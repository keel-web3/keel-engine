// A population stored as what makes it: hybrid.ts's record, as a plain document. A record is the JSON view of HYBRID_POPULATION
// (json::Value), so it saves and reloads as bytes without this library knowing the units. What turns a record back into units
// (populationOf, unitOf, generators and part readers) needs the runtime and rigs, which are out of scope here.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "keel/json.hpp"
#include "keel/schema.hpp"

namespace keel {

/** HYBRID_POPULATION, as this build embeds it. */
const schema::Type& hybrid_schema();
/** A record as stored: its codec document. */
std::vector<std::uint8_t> record_bytes(const json::Value& record);
/** A stored record back. */
json::Value read_record(std::span<const std::uint8_t> bytes);
/** The record of a population's first `count` units: a smaller population is the larger one's first units exactly. */
json::Value record_prefix(const json::Value& record, double count);

}  // namespace keel
