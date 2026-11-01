// The names program.hpp's enumerations go by: the schema's spelling, in the schema's order (the wire index).
#include "keel/program.hpp"

namespace keel {

namespace {
template <std::size_t N>
std::string_view pick(const std::string_view (&names)[N], std::uint8_t i) {
  return i < N ? names[i] : std::string_view{};
}
}  // namespace

std::string_view name_of(PartKind v) {
  static constexpr std::string_view n[] = {"box", "wedge", "capsule"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(RepeatKind v) {
  static constexpr std::string_view n[] = {"mirror", "line", "ring"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(Finish v) {
  static constexpr std::string_view n[] = {"matte", "wood", "leaf", "water", "glass", "metal", "glow", "vapor"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(Screen v) {
  static constexpr std::string_view n[] = {"bayer2", "bayer4", "hatch", "auto", "stipple", "bayer8", "lines", "diagonal", "halftone", "checker", "weave"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(SurfacePattern v) {
  static constexpr std::string_view n[] = {"none", "grain", "vein", "crack"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(Easing v) {
  static constexpr std::string_view n[] = {"linear", "smooth"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(EmitterKind v) {
  static constexpr std::string_view n[] = {"ember", "smoke", "rain", "splash", "spark", "dust", "bubble"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(DynamicKind v) {
  static constexpr std::string_view n[] = {"liquid", "combustion", "vapor"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(Flow v) {
  static constexpr std::string_view n[] = {"fall", "viscous", "molten", "wave", "pour", "jet"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(ColorValue v) {
  static constexpr std::string_view n[] = {"pale", "light", "mid", "deep"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(ColorChroma v) {
  static constexpr std::string_view n[] = {"gray", "muted", "rich", "vivid"};
  return pick(n, static_cast<std::uint8_t>(v));
}
std::string_view name_of(Animation v) {
  static constexpr std::string_view n[] = {"still", "fire", "flow", "float", "sway", "spark"};
  return pick(n, static_cast<std::uint8_t>(v));
}

}  // namespace keel
