// What bake's shapes.ts and entity-design.ts can say without a model or a rig: body slots, content hashes, baked clips, how
// a clip plays, the screen axes of a direction, socket classes, a rigid attribute's shape from its pieces, and the default
// palette round an entity's colours. bodyShape and entityDesign themselves need keel/entity's skins and clips, which stay out.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keel/bake_indexed.hpp"
#include "keel/colour.hpp"
#include "keel/sprite_store.hpp"

namespace keel {

/** A body's slots: its parts by region (28), then four for what's baked into it. */
inline constexpr std::array<std::string_view, 32> body_slots{
    "head", "snout", "nose", "eye", "ear", "innerEar", "hair", "neck", "chest", "hips", "upperArm", "forearm", "hand", "thigh", "shin", "foot",
    "tail", "tailTip", "hood", "pack", "accessory", "antler", "brow", "body", "legUpper", "legLower", "paw", "collar",
    "worn.primary", "worn.secondary", "worn.trim", "worn.dark"};
int body_slot(std::string_view name);
inline constexpr int worn_slot = 28;
inline constexpr std::array<std::string_view, 4> worn_roles{"primary", "secondary", "trim", "dark"};
int slot_of_part(std::string_view part);
int worn_slot_of(std::string_view role);
int slot_of_role(std::string_view role);

/** FNV-1a, two lanes, over UTF-16 units: a content hash for keys, as hex. */
std::string content_hash(std::string_view text);

std::vector<ClipSpec> humanoid_bake_clips();
std::vector<ClipSpec> quadruped_bake_clips();
std::vector<ClipSpec> action_bake_clips(bool quadruped);
/** The material number each role wears. */
const std::map<std::string, int, std::less<>>& entity_materials();

struct ClipInfo {
  std::string name;
  int frames = 1;
  bool loop = true;
  double cycle = 0, speed = 0, period = 0;
};
/** Which frame a clip shows: by distance (a moving clip) or by time (on the spot). */
int frame_of(const ClipInfo& info, double dist, double time);

struct DirectionAxes {
  V3d right, up, forward;
};
DirectionAxes direction_axes(int direction, int directions, double pitch);

inline constexpr double size_step = 1.2;
struct SocketShape {
  std::string name;
  V3d size, at, out;
};
struct SocketClass {
  std::string key;
  V3d pos, size, at, out;
};
SocketClass socket_class(const SocketShape& socket, std::string_view plan);

/** One piece of a rigid attribute, by its look role. */
struct AttributeCapsule {
  V3d a, b;
  double r = 0;
  std::optional<std::string> role;
};
struct AttributeBox {
  V3d c, h;
  std::optional<double> yaw;
  std::optional<std::string> role;
};
struct AttributePieces {
  std::vector<AttributeCapsule> capsules;
  std::vector<AttributeBox> boxes;
};
struct AttributeShapeDesign {
  DesignSpec spec;
  std::string attribute, socket;
  double lift = 0;
  std::vector<std::string> roles;
  V3d split;
  std::shared_ptr<const BakeWorld> world;
};
/** A rigid attribute, posed at rest round its socket, lifted clear of the ground anchor, keyed by its geometry. */
AttributeShapeDesign attribute_shape(std::string_view id, std::string_view slot, const AttributePieces& design);

struct BakeMaterial {
  std::string ramp;
  std::optional<double> light;
};
struct BakePalette {
  std::vector<RGB> colours;
  std::vector<std::pair<std::string, std::array<int, 2>>> ramps;  // in the TS's insertion order
};
struct EntityPalette {
  BakePalette palette;
  std::vector<BakeMaterial> materials;
};
using Oklch = std::array<double, 3>;
struct EntityColours {
  Oklch dark, fur, fur_alt, cloth, cloth_alt, accent, blush, hair;
};
/** The default look: a ramp round each of an entity's colour roles. */
EntityPalette entity_palette(const EntityColours& colours, int ramp_length = 5);

}  // namespace keel
