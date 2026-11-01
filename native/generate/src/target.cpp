#include "keel/generate/target.hpp"

#include "keel/generate/error.hpp"
#include "keel/json.hpp"

namespace keel::generate {

TargetProfile parse_target(std::string_view text) {
  json::Value v;
  try {
    v = json::parse(text);
  } catch (const json::Error& e) {
    fail("TGT302", e.what());
  }
  const json::Value* format = v.find("format");
  if (format == nullptr || !format->is_string() || format->as_string() != "keel-target@1") fail("TGT302", "format");
  try {
    TargetProfile t;
    t.id = v["id"].as_string();
    t.route = v["route"].as_string();
    if (t.route != "onchain" && t.route != "offchain") fail("TGT302", "route " + t.route);
    t.generate = parse_mode(v["generate"].as_string());
    for (const json::Value& f : v["forms"].as_array()) t.forms.push_back(f.as_string());
    if (const json::Value* pool = v.find("poolBytes")) t.pool_bytes = static_cast<long long>(pool->as_number());
    std::vector<PrepareLine> lines;
    if (const json::Value* prepare = v.find("prepare")) {
      for (const json::Value& line : prepare->as_array()) lines.push_back(parse_prepare_line(line.as_string()));
    }
    t.prepare = Plan(std::move(lines));
    if (const json::Value* fix = v.find("fix")) {
      for (const json::Value& line : fix->as_array()) t.fix.push_back(parse_fix_line(line.as_string()));
    }
    return t;
  } catch (const json::Error& e) {
    fail("TGT302", e.what());
  }
}

}  // namespace keel::generate
