// Art the way artists for each old machine made it: the C++ twin of keel-modules' `machine-art` generator. Same inputs,
// same bits; `molten art-check` holds this file to that module's own cases. A class reads a target's `art` rules and
// hands these functions what it saw of a recipe; what comes back is what the cartridge or disc ships.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "json_read.hpp"

namespace molten::art {

using Rgb = std::array<int, 3>;

// Paint codes a recipe gives each triangle.
enum Paint { kHull = 0, kTrim = 1, kGlass = 2, kGlow = 3, kDark = 4 };

struct Design {
  Rgb hull{}, trim{}, glow{};
};

uint32_t hash3(int x, int y, int seed);
int bayer(int x, int y);
std::string digest(const std::vector<int>& values);

// "rgb555", "nes", "sms", "gg", "dmg" or "rgb888".
int machine_code(const std::string& model, const Rgb& c);
Rgb machine_rgb(const std::string& model, int code);
int nes_nearest(const Rgb& c, const std::vector<int>& rows);
int nes_column(const Rgb& c);  // The hue column, 1..12, nearest a colour: greys never win.
Rgb shade(const Rgb& c, int num, int den, const Rgb& tint, int t);
std::vector<int> sprite_ramp(const std::string& model, const Design& d, const std::string& from = "glow");

struct SpriteSamples {
  int size = 16, full = 16;
  std::vector<int> cover, paint, light;
};
struct SpriteRules {
  int cover = 4;
  std::string outline = "outside";
  int shadow = 70, rim = 150;
  std::string accent = "glow";  // Or "trim", which then paints the trim in it.
};
std::vector<int> pixel_sprite(const SpriteSamples& s, const SpriteRules& r);

struct BackdropRules {
  int width = 32, height = 32, attr = 8, tiles = 40, nebulae = 2, floor = 150, stars = 61;
};
struct Backdrop {
  std::vector<std::vector<int>> tiles;  // 64 indices, 0..3, each.
  std::vector<int> map, attrs;
};
Backdrop backdrop(const BackdropRules& r, int seed);
std::vector<std::vector<int>> backdrop_ramps(const std::string& model, const Design& d, int nebulae);

struct TextureRules {
  int panel = 8, colours = 16, dither = 0, grime = 0;
};
struct TexturePage {
  std::vector<int> pixels;
  std::vector<Rgb> palette;
};
TexturePage texture_page(const std::vector<int>& paint, int width, const Design& d, int seed, const TextureRules& r);

// Rules as a target's `art` block writes them. A missing field keeps the default above.
SpriteRules sprite_rules(const JsonValue* v);
BackdropRules backdrop_rules(const JsonValue* v);
TextureRules texture_rules(const JsonValue* v);

}  // namespace molten::art
