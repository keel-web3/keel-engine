// Portraits: a unit's or a building's own design, close up, as an animated pixel-art avatar. keel/bake's portrait.ts.
// A subject's sprites are baked once, its sheet is painted once per (design, look), a frame is a composite of those.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/bake_indexed.hpp"
#include "keel/look_table.hpp"
#include "keel/sprite_store.hpp"

namespace keel {

inline constexpr int portrait_w = 60, portrait_h = 56;
inline constexpr double head_share = 0.36;
std::span<const int> head_slots();

enum class PortraitKind : std::uint8_t { unit, building, prop };
struct PortraitHead {
  V3d c;
  double r = 0;
};
struct PortraitSubject {
  DesignSpec spec;
  PortraitKind kind = PortraitKind::unit;
  std::optional<PortraitHead> head;
  std::optional<std::string> style, clip, stage;
  bool hero = false, quadruped = false;
};
/** A body's head at its idle pose, from its posed capsules (mat: the slot). */
std::optional<PortraitHead> head_of(std::span<const BakeCapsule> capsules);

struct PortraitPlan {
  double k = 0, pitch = 0;
  int dirs = 1;
  std::vector<int> views;
  std::string clip;
  std::vector<int> frames;
  std::vector<SpriteJob> jobs;
};
PortraitPlan portrait_plan(const PortraitSubject& subject, int w = portrait_w, int h = portrait_h);

struct PortraitSprite {
  int w = 0, h = 0;
  std::vector<std::uint8_t> rgba;
};
struct PortraitView {
  std::vector<std::vector<std::uint32_t>> frames, closed;
  std::vector<std::int32_t> eyes, mouth, lights, metal, visor, vents, body;
};
struct PortraitSheet {
  std::string key;
  PortraitKind kind = PortraitKind::unit;
  bool hero = false;
  int w = 0, h = 0;
  std::vector<PortraitView> views;
  std::vector<std::vector<std::uint32_t>> stages;
  std::uint32_t dark = 0, light = 0, mean = 0, seed = 0;
};
struct PortraitState {
  double t = 0;
  double seed = 0;
  std::optional<double> talk, talk_for, hp01, flash, stage;
  std::array<double, 3> team{120, 160, 200};
  bool working = false;
};

/** The look table's textures as a portrait paints from them. */
struct PortraitTextures {
  std::vector<std::uint32_t> looks, paints;
  int look_w = 0;
  std::vector<std::uint8_t> palette;
};
PortraitTextures textures_of(const LookTable& table);

struct PaintOptions {
  int outline = 1;
  double dither = 0.9;
  int ox = 0, oy = 0;
  std::span<std::uint8_t> finishes;
};
/** An indexed sprite through a look, the layer shader's rules on the CPU: RGBA words, 0 where nothing is. look < 0: plain. */
std::vector<std::uint32_t> paint_indexed(const PortraitSprite& sprite, int look, const PortraitTextures& t, const PaintOptions& options = {});

class Portraits {
 public:
  explicit Portraits(std::function<PortraitTextures()> textures, int w = portrait_w, int h = portrait_h);
  std::vector<SpriteJob> need(const PortraitSubject& s);
  bool offer(std::string_view key, const PortraitSprite& sprite);
  bool ready(const PortraitSubject& s);
  /** Painted once per (design, look): the same pointer after. Null until ready. */
  std::shared_ptr<const PortraitSheet> sheet(const PortraitSubject& s, int look);
  void forget(const PortraitSubject& s);
  int sprites() const { return static_cast<int>(sprites_.size()); }
  int sheets() const { return static_cast<int>(sheets_.size()); }

 private:
  const PortraitPlan& plan_of(const PortraitSubject& s);
  std::shared_ptr<const PortraitSheet> make_sheet(const PortraitSubject& s, int look, const PortraitPlan& plan);
  std::function<PortraitTextures()> textures_;
  int w_, h_;
  std::map<std::string, PortraitSprite, std::less<>> sprites_;
  std::set<std::string> asked_;
  std::map<std::string, PortraitPlan> plans_;
  std::map<std::string, std::shared_ptr<const PortraitSheet>> sheets_;
};

/** One frame into `out` (sheet.w x sheet.h 0xAABBGGRR words). Deterministic in (sheet, state). */
void draw_portrait(const PortraitSheet& sheet, const PortraitState& state, std::span<std::uint32_t> out);

struct PortraitMasks {
  std::span<const std::uint8_t> a, b;
};
double portrait_distance(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b, const std::optional<PortraitMasks>& masks = std::nullopt, int shift = 0, int w = portrait_w);
std::vector<std::uint8_t> portrait_mask(const PortraitSheet& sheet, int view = 0);

}  // namespace keel
