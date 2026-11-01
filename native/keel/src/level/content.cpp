// What packages/level/src/content.ts holds that doesn't need `object`: CONTENT_IDS and the resolvers' lists.
#include <algorithm>

#include "keel/level.hpp"

namespace keel::level {

const std::vector<std::string>& content_houses() {
  static const std::vector<std::string> list{"house", "cottage", "tower", "barn", "shrine", "hut"};
  return list;
}

ContentResolver placeholder_content() {
  return {[](const std::string& pack) -> std::vector<std::string> {
    if (pack == FOLIAGE_PACK) return {"tree", "pine", "palm", "dead-tree", "bush", "flowers", "reeds", "cactus", "tuft", "rock", "boulder", "crystal"};
    if (pack == BUILDINGS_PACK) {
      std::vector<std::string> out = content_houses();
      out.emplace_back(BRIDGE_OBJECT);
      return out;
    }
    if (pack == "keel/object") return {"pillar", "wall", "pad", "ramp", "stairs", "rail", "arch", "tunnel", "crate", "bench", "sign", "lampPost"};
    return {};
  }};
}

ContentResolver chain_content(std::vector<ContentResolver> list) {
  return {[list = std::move(list)](const std::string& pack) {
    std::vector<std::string> out;
    for (const ContentResolver& r : list) {
      if (!r.list) continue;
      for (std::string& name : r.list(pack))
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(std::move(name));
    }
    return out;
  }};
}

std::vector<std::string> biome_names() {
  std::vector<std::string> out;
  for (const auto& kv : biomes().as_object()) out.push_back(kv.first);
  return out;
}

}  // namespace keel::level
