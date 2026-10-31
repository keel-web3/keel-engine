// A specimen program: KEEL's bounded, seeded construction recipe for one object (the TypeScript SpecimenProgram in
// packages/bake/src/specimen-types.ts, encoded by codec/src/schemas/specimen.ts as `keel/bake/specimen`).
//
// This struct is the shared contract between the codec (keel/codec.hpp: bytes <-> Program, through whatever schema the bytes
// were written with), the validator (read_specimen), and the compiler (meshes, rig, matter, particles). Optional fields keep
// "absent" apart from "present and empty", because the canonical JSON of a decoded program (and so an item's hash) depends on
// which keys exist.
//
// Schema enumerations that may grow (a material's finish, screen and pattern, emitter and matter kinds, flows, colour bands,
// the legacy animation) are held as Choice<E>: the schema's own spelling plus, when this build knows it, which E it is. A value
// the schema gained after this build still decodes, re-encodes and hashes; read_specimen refuses it exactly where the
// TypeScript reader would. The program's shape tags (part and repeat kinds) and easing stay plain enums: a new one of those is
// new geometry or timing the compiler would have to learn. E's numbering is this build's (names are the contract: the wire
// index comes from the schema in use).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace keel {

using V3 = std::array<double, 3>;

/**
 * Detail tiers. A part, pattern, track, emitter or dynamic may carry `detail` (absent is 0); joints, materials and the rest
 * belong to every tier. A rendition draws its program at a level: the entries of tier <= that level. 0 is the cartridge's
 * object (and must stand alone), 1 adds what phones, the browser and handhelds draw, 2 what desktops do; kMaxDetail is the
 * whole program. See program_at_detail (keel/specimen.hpp).
 */
inline constexpr int kMaxDetail = 2;

enum class PartKind : std::uint8_t { box, wedge, capsule };
enum class RepeatKind : std::uint8_t { mirror, line, ring };
enum class Finish : std::uint8_t { matte, wood, leaf, water, glass, metal, glow, vapor };
/** auto_ is the schema's 'auto': the screen SPRITE_LOOK.finishes gives the material's finish (look.json `finishes`). */
enum class Screen : std::uint8_t { bayer2, bayer4, hatch, auto_, stipple, bayer8, lines, diagonal, halftone, checker, weave };
enum class SurfacePattern : std::uint8_t { none, grain, vein, crack };
enum class Easing : std::uint8_t { linear, smooth };
enum class EmitterKind : std::uint8_t { ember, smoke, rain, splash, spark, dust, bubble };
enum class DynamicKind : std::uint8_t { liquid, combustion, vapor };
enum class Flow : std::uint8_t { fall, viscous, molten, wave, pour, jet };
enum class ColorValue : std::uint8_t { pale, light, mid, deep };
enum class ColorChroma : std::uint8_t { gray, muted, rich, vivid };
enum class Animation : std::uint8_t { still, fire, flow, float_, sway, spark };

// Names as the schema spells them (the JSON view and canonical JSON use these); "" past the last value.
std::string_view name_of(PartKind);
std::string_view name_of(RepeatKind);
std::string_view name_of(Finish);
std::string_view name_of(Screen);
std::string_view name_of(SurfacePattern);
std::string_view name_of(Easing);
std::string_view name_of(EmitterKind);
std::string_view name_of(DynamicKind);
std::string_view name_of(Flow);
std::string_view name_of(ColorValue);
std::string_view name_of(ColorChroma);
std::string_view name_of(Animation);

/** E's value spelled `name`, if this build knows one. */
template <class E>
std::optional<E> enum_named(std::string_view name) {
  for (int k = 0; k < 0xFF; ++k) {
    const std::string_view n = name_of(static_cast<E>(k));
    if (n.empty()) break;
    if (n == name) return static_cast<E>(k);
  }
  return std::nullopt;
}

/**
 * A schema enumeration's value, by name. `name` is the schema's spelling; `id` is which E it is, or Choice::unknown when this
 * build doesn't know the name. It converts to E and compares with E (so code written against the plain enum keeps working),
 * and static_cast<float>(c) / static_cast<int>(c) give E's number. Making one from an E is explicit: Choice<Finish>(Finish::wood).
 */
template <class E>
struct Choice {
  static constexpr E unknown = static_cast<E>(0xFF);

  E id = E{};
  std::string name = std::string(name_of(E{}));

  Choice() = default;
  explicit Choice(E e) : id(e), name(name_of(e)) {}
  /** The value spelled `s` (unknown to this build or not). */
  static Choice named(std::string_view s) {
    Choice c;
    c.id = enum_named<E>(s).value_or(unknown);
    c.name = std::string(s);
    return c;
  }
  Choice& operator=(E e) {
    id = e;
    name = std::string(name_of(e));
    return *this;
  }

  bool known() const { return id != unknown; }
  constexpr operator E() const noexcept { return id; }
  template <class T>
    requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
  explicit constexpr operator T() const noexcept {
    return static_cast<T>(id);
  }
  friend bool operator==(const Choice& a, E b) { return a.id == b; }
  friend bool operator==(const Choice& a, const Choice& b) { return a.name == b.name; }
};

/** A Choice's spelling (an unknown value's too). */
template <class E>
std::string_view name_of(const Choice<E>& c) {
  return c.name;
}

/** One primitive. Boxes and wedges use c/h/yaw/lo; capsules use a/b/r. */
struct Part {
  PartKind kind = PartKind::box;
  V3 c{}, h{};
  double yaw = 0, lo = 0;
  V3 a{}, b{};
  double r = 0;
  std::optional<int> tone;      // 0..2
  std::optional<int> material;  // 0..3
  std::optional<std::string> joint;
  std::optional<int> detail;    // 0..2 (absent: 0)
};

struct Pattern {
  Part part;
  RepeatKind kind = RepeatKind::mirror;
  int axis = 0;   // mirror: 0 or 2
  int count = 0;  // line, ring: 1..12
  V3 step{};      // line
  V3 center{};    // ring
  std::optional<int> detail;  // 0..2 (absent: 0); its part's own detail counts too
};

struct Material {
  Choice<Finish> finish{Finish::matte};
  Choice<Screen> screen{Screen::bayer4};  // (bayer4: the TypeScript sprite baker's fallback material)
  Choice<SurfacePattern> pattern{SurfacePattern::none};
};

struct Joint {
  std::string name, parent;
  V3 pivot{};  // the absolute rest position
};

struct PoseKey {
  double at = 0;
  V3 rot{}, off{};
};

struct Track {
  std::string joint;
  std::vector<PoseKey> keys;
  std::optional<Easing> easing;
  std::optional<int> detail;  // 0..2 (absent: 0)
};

struct Motion {
  std::string action;
  double period = 1.6;  // 0.8 | 1.6 | 2.4 | 3.2 seconds
  std::vector<Track> tracks;
};

struct Emitter {
  Choice<EmitterKind> kind{EmitterKind::ember};
  std::string joint;
  V3 at{}, velocity{};
  int count = 0;  // 0..3
  double spread = 0;
  std::optional<int> detail;  // 0..2 (absent: 0)
};

struct Dynamic {
  Choice<DynamicKind> kind{DynamicKind::liquid};
  std::string joint;
  V3 at{};
  double size = 0.15;
  int material = 0;
  std::optional<Choice<Flow>> flow;
  std::optional<std::vector<V3>> path;
  std::optional<int> detail;  // 0..2 (absent: 0)
};

struct Color {
  Choice<ColorValue> value{ColorValue::mid};
  Choice<ColorChroma> chroma{ColorChroma::rich};
};

struct Program {
  int version = 2;  // 1 | 2
  double hue = 0;
  double variation = 0;
  std::optional<double> displayScale;
  std::optional<double> displayLift;
  std::optional<Color> color;
  std::optional<Choice<Animation>> animation;  // legacy, ignored by the compiler
  std::vector<Part> parts;
  std::optional<std::vector<Pattern>> patterns;
  std::optional<std::vector<Material>> materials;
  std::optional<std::vector<Joint>> joints;
  std::optional<Motion> motion;
  std::optional<std::vector<Emitter>> emitters;
  std::optional<std::vector<Dynamic>> dynamics;
};

/** Frames in one motion loop the TypeScript baker samples (SPECIMEN_MOTION_FRAMES); live rendering samples any time. */
inline constexpr int kMotionFrames = 16;

}  // namespace keel
