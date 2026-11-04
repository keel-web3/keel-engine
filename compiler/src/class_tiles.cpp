// The 8-bit tiles class: a target's real build and real fit. The cut as C, its sheets from the real recipes, a builder,
// and what that cost. The palette packing below follows packLosslessPalettes in keel-engine/packages/targets/src/cgb,
// and tile dedupe follows packages/capture/src/gameboy.ts.
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "check.hpp"
#include "early3d.hpp"
#include "format.hpp"
#include "lower_c.hpp"
#include "machine_art.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "lower_ts.hpp"
#include "tools.hpp"
#include "weights.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

struct Sheet {
  std::string name;
  int views = 1;
  std::vector<std::array<uint8_t, 32>> tiles;  // 8x16 halves.
  std::vector<std::array<uint8_t, 4>> map;     // Per view: tile, attr, tile, attr.
  std::array<uint16_t, 4> palette{};
  int palette_index = 0;
  bool coded = false;  // The palette is in the machine's own codes already, from its art rules.
  art::Design design;
  int seed = 0;
  std::vector<std::vector<uint8_t>> pictures;  // Each view's 16x16 indices, as baked, for `molten art`.
};

uint16_t rgb555(double r, double g, double b) {
  auto level = [](double v) { return uint16_t(std::clamp(int(v * 31.0 + 0.5), 0, 31)); };
  return uint16_t(level(r) | (level(g) << 5) | (level(b) << 10));
}

int view_count(const std::string& view) {
  if (view == "four") return 4;
  if (view == "eight") return 8;
  if (view == "sixteen") return 16;
  return 1;
}

// One look from above. Index 0 is clear: a pixel is covered if enough of it is, and takes the paint seen most.
std::vector<uint8_t> top_view(const std::vector<float>& art, int size, int view, int views) {
  const int fine = 4;
  const int side = size * fine;
  std::vector<uint8_t> paint(size_t(side) * size_t(side), 0);
  std::vector<int64_t> depth(paint.size(), INT64_MIN);
  size_t count = art.size() / 8;
  double reach = 1;
  for (size_t i = 0; i < count; i += 1) reach = std::max(reach, std::hypot(double(art[i * 8]), double(art[i * 8 + 2])));
  double scale = (double(side) / 2.0 - double(fine)) / reach;
  double turn = 2.0 * M_PI * double(view) / double(views);
  double c = std::cos(turn), s = std::sin(turn);
  for (size_t i = 0; i + 2 < count; i += 3) {
    double sx[3], sy[3];
    int64_t h[3];
    for (int k = 0; k < 3; k += 1) {
      const float* f = art.data() + (i + size_t(k)) * 8;
      double x = f[0], y = f[1], z = f[2];
      // Body axes are the flight's: +x right, -z forward. View 0 flies toward +x on screen, as heading 0 does.
      sx[k] = (-z * c - x * s) * scale + double(side) / 2.0;
      sy[k] = (-z * s + x * c) * scale + double(side) / 2.0;
      h[k] = int64_t(y * 4096.0);
    }
    double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0) continue;
    int x0 = std::max(int(std::floor(std::min({sx[0], sx[1], sx[2]}))), 0), x1 = std::min(int(std::ceil(std::max({sx[0], sx[1], sx[2]}))), side - 1);
    int y0 = std::max(int(std::floor(std::min({sy[0], sy[1], sy[2]}))), 0), y1 = std::min(int(std::ceil(std::max({sy[0], sy[1], sy[2]}))), side - 1);
    int code = int(art[i * 8 + 7]);
    uint8_t colour = code == 0 ? 1 : code == 1 || code == 4 ? 2 : 3;
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        double px = x + 0.5, py = y + 0.5;
        double a0 = ((sx[2] - sx[1]) * (py - sy[1]) - (sy[2] - sy[1]) * (px - sx[1])) / area;
        double a1 = ((sx[0] - sx[2]) * (py - sy[2]) - (sy[0] - sy[2]) * (px - sx[2])) / area;
        double a2 = 1.0 - a0 - a1;
        if (a0 < 0 || a1 < 0 || a2 < 0) continue;
        int64_t z = int64_t(a0 * double(h[0]) + a1 * double(h[1]) + a2 * double(h[2]));
        size_t at = size_t(y) * size_t(side) + size_t(x);
        if (z < depth[at]) continue;
        depth[at] = z;
        paint[at] = colour;
      }
    }
  }
  std::vector<uint8_t> out(size_t(size) * size_t(size), 0);
  for (int y = 0; y < size; y += 1) {
    for (int x = 0; x < size; x += 1) {
      int tally[4] = {0, 0, 0, 0};
      for (int j = 0; j < fine; j += 1) {
        for (int i = 0; i < fine; i += 1) tally[paint[size_t(y * fine + j) * size_t(side) + size_t(x * fine + i)]] += 1;
      }
      int covered = tally[1] + tally[2] + tally[3];
      if (covered * 4 < fine * fine) continue;
      out[size_t(y) * size_t(size) + size_t(x)] = uint8_t(tally[3] >= tally[2] && tally[3] >= tally[1] ? 3 : tally[2] >= tally[1] ? 2 : 1);
    }
  }
  return out;
}

// What a pixel artist works from, at the sprite's own size: how much of each pixel the model covers, the paint seen
// most there, and how much that surface faces a light at the screen's upper left. The view turns as top_view's does.
art::SpriteSamples top_samples(const std::vector<float>& art, int size, int view, int views) {
  const int fine = 4;
  const int side = size * fine;
  std::vector<int> paint(size_t(side) * size_t(side), -1), light(paint.size(), 0);
  std::vector<int64_t> depth(paint.size(), INT64_MIN);
  size_t count = art.size() / 8;
  double reach = 1;
  for (size_t i = 0; i < count; i += 1) reach = std::max(reach, std::hypot(double(art[i * 8]), double(art[i * 8 + 2])));
  double scale = (double(side) / 2.0 - double(fine)) / reach;
  double turn = 2.0 * M_PI * double(view) / double(views);
  double c = std::cos(turn), s = std::sin(turn);
  const double lx = -0.45, ly = -0.45, lz = 0.77;
  for (size_t i = 0; i + 2 < count; i += 3) {
    double sx[3], sy[3], n[3] = {0, 0, 0};
    int64_t h[3];
    for (int k = 0; k < 3; k += 1) {
      const float* f = art.data() + (i + size_t(k)) * 8;
      sx[k] = (-f[2] * c - f[0] * s) * scale + double(side) / 2.0;
      sy[k] = (-f[2] * s + f[0] * c) * scale + double(side) / 2.0;
      h[k] = int64_t(f[1] * 4096.0);
      n[0] += -f[5] * c - f[3] * s;
      n[1] += -f[5] * s + f[3] * c;
      n[2] += f[4];
    }
    double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    int lit = len == 0 ? 128 : std::clamp(int((n[0] * lx + n[1] * ly + n[2] * lz) / len * 255.0), 0, 255);
    double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0) continue;
    int x0 = std::max(int(std::floor(std::min({sx[0], sx[1], sx[2]}))), 0), x1 = std::min(int(std::ceil(std::max({sx[0], sx[1], sx[2]}))), side - 1);
    int y0 = std::max(int(std::floor(std::min({sy[0], sy[1], sy[2]}))), 0), y1 = std::min(int(std::ceil(std::max({sy[0], sy[1], sy[2]}))), side - 1);
    int code = int(art[i * 8 + 7]);
    for (int y = y0; y <= y1; y += 1) {
      for (int x = x0; x <= x1; x += 1) {
        double px = x + 0.5, py = y + 0.5;
        double a0 = ((sx[2] - sx[1]) * (py - sy[1]) - (sy[2] - sy[1]) * (px - sx[1])) / area;
        double a1 = ((sx[0] - sx[2]) * (py - sy[2]) - (sy[0] - sy[2]) * (px - sx[2])) / area;
        double a2 = 1.0 - a0 - a1;
        if (a0 < 0 || a1 < 0 || a2 < 0) continue;
        int64_t z = int64_t(a0 * double(h[0]) + a1 * double(h[1]) + a2 * double(h[2]));
        size_t at = size_t(y) * size_t(side) + size_t(x);
        if (z < depth[at]) continue;
        depth[at] = z;
        paint[at] = std::clamp(code, 0, 4);
        light[at] = lit;
      }
    }
  }
  art::SpriteSamples out;
  out.size = size;
  out.full = fine * fine;
  for (int y = 0; y < size; y += 1) {
    for (int x = 0; x < size; x += 1) {
      int tally[5] = {0, 0, 0, 0, 0}, covered = 0, sum = 0;
      for (int j = 0; j < fine; j += 1) {
        for (int i = 0; i < fine; i += 1) {
          size_t at = size_t(y * fine + j) * size_t(side) + size_t(x * fine + i);
          if (paint[at] < 0) continue;
          covered += 1;
          tally[paint[at]] += 1;
          sum += light[at];
        }
      }
      int most = 0;
      for (int k = 1; k < 5; k += 1) most = tally[k] > tally[most] ? k : most;
      out.cover.push_back(covered);
      out.paint.push_back(most);
      out.light.push_back(covered == 0 ? 0 : sum / covered);
    }
  }
  return out;
}

art::Design design_of(const std::vector<double>& colours) {
  auto one = [&](size_t i) { return colours.size() > i ? std::clamp(int(colours[i] * 255.0 + 0.5), 0, 255) : 128; };
  art::Design d;
  d.hull = {one(0), one(1), one(2)};
  d.trim = {one(3), one(4), one(5)};
  d.glow = {one(6), one(7), one(8)};
  return d;
}

std::array<uint8_t, 32> half_of(const std::vector<uint8_t>& px, int size, int left) {
  std::array<uint8_t, 32> out{};
  for (int y = 0; y < 16 && y < size; y += 1) {
    uint8_t low = 0, high = 0;
    for (int x = 0; x < 8; x += 1) {
      uint8_t v = px[size_t(y) * size_t(size) + size_t(left + x)];
      low = uint8_t(low | ((v & 1) << (7 - x)));
      high = uint8_t(high | (((v >> 1) & 1) << (7 - x)));
    }
    out[size_t(y) * 2] = low;
    out[size_t(y) * 2 + 1] = high;
  }
  return out;
}

std::array<uint8_t, 32> flipped(const std::array<uint8_t, 32>& t, bool x, bool y) {
  std::array<uint8_t, 32> out{};
  for (size_t row = 0; row < 16; row += 1) {
    size_t to = y ? 15 - row : row;
    for (size_t b = 0; b < 2; b += 1) {
      uint8_t v = t[row * 2 + b];
      if (x) {
        uint8_t r = 0;
        for (int i = 0; i < 8; i += 1) r = uint8_t(r | (((v >> i) & 1) << (7 - i)));
        v = r;
      }
      out[to * 2 + b] = v;
    }
  }
  return out;
}

// What a machine does with a sheet. flip_x 0 means no flips at all, as on Sega's sprites.
struct Look {
  int flip_x = 0x20, flip_y = 0x40;
  std::string colour = "rgb555";
  bool runs = false;  // Tiles load a sheet at a time, each with its palette.
};

// Nearest of the NES's 64 colours, from the common 2C02 table.
int nes_colour(int r, int g, int b) {
  static const uint8_t table[64][3] = {
      {84, 84, 84}, {0, 30, 116}, {8, 16, 144}, {48, 0, 136}, {68, 0, 100}, {92, 0, 48}, {84, 4, 0}, {60, 24, 0}, {32, 42, 0}, {8, 58, 0}, {0, 64, 0}, {0, 60, 0}, {0, 50, 60}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
      {152, 150, 152}, {8, 76, 196}, {48, 50, 236}, {92, 30, 228}, {136, 20, 176}, {160, 20, 100}, {152, 34, 32}, {120, 60, 0}, {84, 90, 0}, {40, 114, 0}, {8, 124, 0}, {0, 118, 40}, {0, 102, 120}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0},
      {236, 238, 236}, {76, 154, 236}, {120, 124, 236}, {176, 98, 236}, {228, 84, 236}, {236, 88, 180}, {236, 106, 100}, {212, 136, 32}, {160, 170, 0}, {116, 196, 0}, {76, 208, 32}, {56, 204, 108}, {56, 180, 204}, {60, 60, 60}, {0, 0, 0}, {0, 0, 0},
      {236, 238, 236}, {168, 204, 236}, {188, 188, 236}, {212, 178, 236}, {236, 174, 236}, {236, 174, 212}, {236, 180, 176}, {228, 196, 144}, {204, 210, 120}, {180, 222, 120}, {168, 226, 144}, {152, 226, 180}, {160, 214, 228}, {160, 162, 160}, {0, 0, 0}, {0, 0, 0}};
  int best = 0x0F;
  long best_far = 1L << 40;
  for (int i = 0; i < 64; i += 1) {
    if ((i & 15) >= 13 && i != 0x0D) continue;
    if (i == 0x0D) continue;  // The colour that upsets a TV.
    long dr = r - table[i][0], dg = g - table[i][1], db = b - table[i][2];
    long far = dr * dr + dg * dg + db * db;
    if (far < best_far) {
      best_far = far;
      best = i;
    }
  }
  return best;
}

// A machine's colour from RGB555.
unsigned machine_colour(uint16_t c, const Look& look) {
  int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
  if (look.colour == "sms") return unsigned((r >> 3) | ((g >> 3) << 2) | ((b >> 3) << 4));
  if (look.colour == "gg") return unsigned((r >> 1) | ((g >> 1) << 4) | ((b >> 1) << 8));
  if (look.colour == "nes") return unsigned(nes_colour(r * 255 / 31, g * 255 / 31, b * 255 / 31));
  return c;
}

// The same half, or its mirror, shares a tile. Attr bits are the machine's.
int place_half(Sheet& sheet, const std::array<uint8_t, 32>& half, uint8_t& attr, const Look& look) {
  for (size_t i = 0; i < sheet.tiles.size(); i += 1) {
    for (int mirror = 0; mirror < (look.flip_x == 0 ? 1 : 4); mirror += 1) {
      if (flipped(half, (mirror & 1) != 0, (mirror & 2) != 0) == sheet.tiles[i]) {
        attr = uint8_t(((mirror & 1) != 0 ? look.flip_x : 0) | ((mirror & 2) != 0 ? look.flip_y : 0));
        return int(i);
      }
    }
  }
  sheet.tiles.push_back(half);
  attr = 0;
  return int(sheet.tiles.size()) - 1;
}

int bake(const std::string& entry, const SpriteFix& fix, const Args& a, Sheet& sheet, const Look& look, const JsonValue& rules) {
  std::vector<float> art;
  std::vector<double> colours;
  std::string saved = active_target();
  set_active_target("");
  int code = recipe_mesh(entry, fix.recipe, fix.args, a, art, colours);
  set_active_target(saved);
  if (code != 0) return code;
  sheet.name = fix.name;
  sheet.views = view_count(fix.view);
  if (colours.size() >= 9) {
    sheet.palette = {uint16_t(0), rgb555(colours[0], colours[1], colours[2]), rgb555(colours[3], colours[4], colours[5]), rgb555(colours[6], colours[7], colours[8])};
  } else {
    sheet.palette = {uint16_t(0), rgb555(0.5, 0.5, 0.55), rgb555(0.25, 0.25, 0.3), rgb555(1, 1, 0.8)};
  }
  const JsonValue* sprite = rules.find("sprite");
  sheet.design = design_of(colours);
  for (const auto& [name, value] : fix.args) {
    if (name == "seed") sheet.seed = std::atoi(value.c_str());
  }
  if (sprite != nullptr) {
    std::vector<int> ramp = art::sprite_ramp(rules.str("colour"), sheet.design, art::sprite_rules(sprite).accent);
    for (size_t i = 0; i < 4; i += 1) sheet.palette[i] = uint16_t(ramp[i]);
    sheet.coded = true;
  }
  for (int v = 0; v < sheet.views; v += 1) {
    std::vector<uint8_t> px;
    if (sprite != nullptr) {
      for (int p : art::pixel_sprite(top_samples(art, 16, v, sheet.views), art::sprite_rules(sprite))) px.push_back(uint8_t(p));
    } else {
      px = top_view(art, 16, v, sheet.views);
    }
    sheet.pictures.push_back(px);
    std::array<uint8_t, 4> line{};
    for (int side = 0; side < 2; side += 1) {
      uint8_t attr = 0;
      int tile = place_half(sheet, half_of(px, 16, side * 8), attr, look);
      line[size_t(side) * 2] = uint8_t(tile * 2);
      line[size_t(side) * 2 + 1] = attr;
    }
    sheet.map.push_back(line);
  }
  return -1;
}

std::string bytes_text(const uint8_t* data, size_t size) {
  std::string out;
  char buffer[8];
  for (size_t i = 0; i < size; i += 1) {
    std::snprintf(buffer, sizeof(buffer), "%u,", unsigned(data[i]));
    out += buffer;
    if (i % 32 == 31) out += "\n";
  }
  return out;
}

std::string sheets_header(std::vector<Sheet>& sheets, long long& tile_count, long long& palette_count, const Look& look) {
  std::vector<std::array<uint16_t, 4>> palettes;
  std::string tiles, map, at, views, runs;
  int tile_base = 0, map_base = 0;
  for (Sheet& s : sheets) {
    if (look.colour != "rgb555" && !s.coded) {
      for (uint16_t& c : s.palette) c = uint16_t(machine_colour(c, look));
    }
    if (look.colour == "mono") s.palette = {};
    auto hit = std::find(palettes.begin(), palettes.end(), s.palette);
    s.palette_index = int(hit - palettes.begin());
    if (hit == palettes.end()) palettes.push_back(s.palette);
    for (const auto& t : s.tiles) tiles += bytes_text(t.data(), t.size());
    runs += "{" + std::to_string(tile_base) + "," + std::to_string(s.tiles.size() * 2) + "," + std::to_string(s.palette_index) + "},\n";
    at += std::to_string(map_base) + ",";
    views += std::to_string(s.views) + ",";
    for (const auto& m : s.map) {
      map += std::to_string(tile_base + m[0]) + "," + std::to_string(look.runs ? 0 : m[1] | s.palette_index) + "," + std::to_string(tile_base + m[2]) + "," + std::to_string(look.runs ? 0 : m[3] | s.palette_index) + ",\n";
      map_base += 4;
    }
    tile_base += int(s.tiles.size()) * 2;
  }
  tile_count = tile_base;
  palette_count = (long long)palettes.size();
  std::string pal;
  for (const auto& p : palettes) pal += "{" + std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," + std::to_string(p[3]) + "},\n";
  std::string out = "// Generated by molten: each `fix ... view:` sheet, from the real recipe.\n";
  out += "#define SHEET_TILES " + std::to_string(tile_base) + "\n#define SHEET_PALETTES " + std::to_string(palettes.size()) + "\n";
  out += "static const uint8_t sheet_tiles[] = {\n" + (tiles.empty() ? std::string("0") : tiles) + "};\n";
  out += "static const uint8_t sheet_map[] = {\n" + (map.empty() ? std::string("0") : map) + "};\n";
  out += "static const uint16_t sheet_at[] = {" + (at.empty() ? std::string("0") : at) + "};\nstatic const uint8_t sheet_views[] = {" + (views.empty() ? std::string("1") : views) + "};\n";
  out += std::string(look.colour == "rgb555" || look.colour == "mono" || look.colour == "gg" ? "static const uint16_t" : "static const uint8_t") + " sheet_pal[][4] = {\n" + (pal.empty() ? std::string("{0,0,0,0}") : pal) + "};\n";
  if (look.runs) out += "#define SHEET_RUNS " + std::to_string(sheets.size()) + "\nstatic const uint8_t sheet_runs[][3] = {\n" + runs + "};\n";
  return out;
}

// The backdrop as an 8-bit artist builds it, from machine_art: tiles, a map, attributes and palettes, for the two
// machines whose runtime can show one. The GBC keeps its tiles in VRAM bank 1 with a palette a tile; the NES takes a
// palette a 16x16 block, and its map repeats every eight rows, as its scroll does.
std::string backdrop_header(const std::vector<Sheet>& sheets, const JsonValue& rules, const std::string& plat, long long& count, std::string& problem) {
  const JsonValue* block = rules.find("backdrop");
  if (block == nullptr || sheets.empty()) return "";
  bool nes = plat == "NES";
  if (!nes && plat != "GBC") {
    problem = "a backdrop is drawn only on the GBC and the NES so far";
    return "";
  }
  art::BackdropRules r = art::backdrop_rules(block);
  if (r.width != 32 || (nes ? r.height != 8 || r.attr != 16 : r.height != 32 || r.attr != 8)) {
    problem = nes ? "an NES backdrop is 32 by 8 tiles with 16-pixel attributes" : "a GBC backdrop is 32 by 32 tiles with 8-pixel attributes";
    return "";
  }
  const Sheet* from = &sheets.back();
  for (const Sheet& s : sheets) {
    if (s.name == "station") from = &s;
  }
  art::Backdrop b = art::backdrop(r, from->seed);
  std::vector<std::vector<int>> pals = art::backdrop_ramps(rules.str("colour"), from->design, r.nebulae);
  count = (long long)b.tiles.size();
  std::string tiles, map, attr, pal;
  for (const auto& t : b.tiles) {
    std::vector<uint8_t> bytes;
    for (int y = 0; y < 8; y += 1) {
      uint8_t low = 0, high = 0;
      for (int x = 0; x < 8; x += 1) {
        int v = t[size_t(y * 8 + x)];
        low = uint8_t(low | ((v & 1) << (7 - x)));
        high = uint8_t(high | (((v >> 1) & 1) << (7 - x)));
      }
      bytes.push_back(low);
      bytes.push_back(high);
    }
    tiles += bytes_text(bytes.data(), bytes.size());
  }
  for (size_t i = 0; i < b.map.size(); i += 1) map += std::to_string(b.map[i]) + (i % 32 == 31 ? ",\n" : ",");
  if (nes) {
    // As the PPU holds them: a byte a 32x32 block, its four 16x16 quarters in two bits each, eight blocks a row.
    auto cell = [&](int col, int row) { return row >= 15 ? 0 : b.attrs[size_t((row % 4) * 16 + col)]; };
    for (int by = 0; by < 8; by += 1) {
      for (int bx = 0; bx < 8; bx += 1) {
        int v = cell(bx * 2, by * 2) | (cell(bx * 2 + 1, by * 2) << 2) | (cell(bx * 2, by * 2 + 1) << 4) | (cell(bx * 2 + 1, by * 2 + 1) << 6);
        attr += std::to_string(v) + ",";
      }
      attr += "\n";
    }
  } else {
    for (size_t i = 0; i < b.attrs.size(); i += 1) attr += std::to_string((b.attrs[i] == 0 ? 0 : b.attrs[i] + 1) | 0x08) + (i % 32 == 31 ? ",\n" : ",");
  }
  for (const auto& p : pals) pal += "{" + std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," + std::to_string(p[3]) + "},\n";
  std::string out = "// The backdrop, from machine_art with this target's `art.backdrop` rules.\n#define RT_BACKDROP 1\n";
  out += "#define BACK_TILES " + std::to_string(b.tiles.size()) + "\n#define BACK_PALETTES " + std::to_string(pals.size()) + "\n#define BACK_H " + std::to_string(r.height) + "\n";
  out += "static const uint8_t back_tiles[] = {\n" + tiles + "};\nstatic const uint8_t back_map[] = {\n" + map + "};\nstatic const uint8_t back_attr[] = {\n" + attr + "};\n";
  out += std::string(nes ? "static const uint8_t" : "static const uint16_t") + " back_pal[][4] = {\n" + pal + "};\n";
  return out;
}

struct Built {
  LoweredC lowered;
  long long tiles = 0, palettes = 0, backdrop = 0;
  Compiled machine;
};

std::string replay_header(const JsonValue* replay, int frames, int stride) {
  if (replay == nullptr) return "// No replay: the pad plays.\n";
  std::string fs_text, vs;
  int count = 0;
  if (const JsonValue* inputs = replay->find("inputs")) {
    for (const JsonValue& j : inputs->items) {
      fs_text += std::to_string(j.num("frame")) + ",";
      vs += j.find("value")->text + ",";
      count += 1;
    }
  }
  std::string out = "#define MOLTEN_FRAMES " + std::to_string(frames) + "\n#define MOLTEN_STRIDE " + std::to_string(stride) + "\n#define MOLTEN_INPUTS " + std::to_string(count) + "\n";
  out += "static const uint16_t replay_frames[] = {" + (count == 0 ? std::string("0") : fs_text) + "};\nstatic const uint8_t replay_values[] = {" + (count == 0 ? std::string("0") : vs) + "};\n";
  return out;
}

struct Job {
  const TargetProfile& target;
  const Pack* pack;
  const Builder& builder;
};

Look look_of(const TargetProfile& t) {
  Look look;
  auto word = [&](const char* name) { auto at = t.machine.find(name); return at == t.machine.end() ? std::string() : at->second; };
  if (!word("flipx").empty()) look.flip_x = std::atoi(word("flipx").c_str());
  if (!word("flipy").empty()) look.flip_y = std::atoi(word("flipy").c_str());
  if (!word("colour").empty()) look.colour = word("colour");
  look.runs = word("runs") == "1";
  return look;
}

int build_cut(const Job& job, const std::string& entry, const fs::path& dir, Project& project, const std::map<const Decl*, Fitted>& plan, const JsonValue* replay, const Args& a, Built& b) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  b.lowered = lower_c(project, plan);
  if (!b.lowered.problems.empty()) {
    Items items;
    Diagnostics found;
    for (const CProblem& p : b.lowered.problems) found.add(p.code, p.span, p.message);
    return report(all_errors(project, found), a.json, "error", false);
  }
  std::vector<Sheet> sheets(project.sprites.size());
  for (size_t i = 0; i < sheets.size(); i += 1) {
    int code = bake(entry, project.sprites[i], a, sheets[i], look_of(job.target), job.target.art);
    if (code != -1) return code;
  }
  std::string seed = replay != nullptr ? std::to_string(replay->num("seed")) : "7";
  int frames = replay != nullptr ? int(replay->num("frames")) : 0;
  if (!a.opt("frames").empty()) frames = std::atoi(a.opt("frames").c_str());
  int stride = std::atoi(a.opt("stride", "8").c_str());
  std::ofstream(dir / "game.c", std::ios::binary) << "#define MOLTEN_SEED " << seed << "UL\n" << b.lowered.text;
  std::ofstream(dir / "rt.h", std::ios::binary) << kTilesHeader;
  std::ofstream(dir / "rt.c", std::ios::binary) << kTilesRuntime;
  auto plat = job.target.machine.find("plat");
  std::string problem;
  std::string back = backdrop_header(sheets, job.target.art, plat == job.target.machine.end() ? "" : plat->second, b.backdrop, problem);
  if (!problem.empty()) return tool_error(Code::MOL0517, entry, problem, a.json);
  std::ofstream(dir / "sheets.h", std::ios::binary) << sheets_header(sheets, b.tiles, b.palettes, look_of(job.target)) << back;
  std::ofstream(dir / "machine.h", std::ios::binary) << "#define RT_" << (plat == job.target.machine.end() ? std::string("HOST") : plat->second) << " 1\n" << (b.lowered.text.find("rt_wrap32(") != std::string::npos || b.lowered.text.find("rt_div32(") != std::string::npos || b.lowered.text.find("rt_rem32(") != std::string::npos || b.lowered.text.find("rt_udiv32(") != std::string::npos || b.lowered.text.find("rt_urem32(") != std::string::npos || b.lowered.text.find("rt_clz32(") != std::string::npos || b.lowered.text.find("rt_rotl32(") != std::string::npos || b.lowered.text.find("rt_wrap_range(") != std::string::npos ? "#define RT_WRAP32 1\n" : "") << (b.lowered.text.find("rt_clamp") != std::string::npos || b.lowered.text.find("rt_step_down(") != std::string::npos || b.lowered.text.find("rt_step32(") != std::string::npos || b.lowered.text.find("rt_min32(") != std::string::npos || b.lowered.text.find("rt_max32(") != std::string::npos || b.lowered.text.find("rt_rdiv32(") != std::string::npos ? "#define RT_NUMBERS 1\n" : "");
  std::ofstream(dir / "replay.h", std::ios::binary) << replay_header(replay, frames, stride);
  JsonValue manifest;
  manifest.set("schema") = json_text("molten-cut@1");
  manifest.set("entry") = json_text(base_name(entry));
  manifest.set("frames") = json_number(frames);
  manifest.set("stride") = json_number(stride);
  auto word = [&](const char* name) { auto at = job.target.machine.find(name); return at == job.target.machine.end() ? 0LL : std::atoll(at->second.c_str()); };
  if (word("costAt") != 0) manifest.set("costAt") = json_number(word("costAt"));
  if (word("idle") != 0) manifest.set("idle").kind = JsonValue::Bool, manifest.set("idle").yes = true;
  auto lines = job.target.budgets.find("lines");
  if (lines != job.target.budgets.end()) manifest.set("lines") = json_number(lines->second);
  JsonValue& tables = manifest.set("tables");
  tables.kind = JsonValue::Arr;
  for (const CTable& t : b.lowered.tables) {
    JsonValue v;
    v.set("name") = json_text(t.name);
    v.set("keep") = json_number(t.keep);
    v.set("state").kind = JsonValue::Bool;
    v.set("state").yes = t.state;
    JsonValue& columns = v.set("columns");
    columns.kind = JsonValue::Arr;
    for (const CColumn& c : t.columns) {
      JsonValue col;
      col.set("name") = json_text(c.name);
      col.set("type") = json_text(c.type);
      col.set("size") = json_number(c.size);
      columns.items.push_back(col);
    }
    tables.items.push_back(v);
  }
  JsonValue& sheet_list = manifest.set("sheets");
  sheet_list.kind = JsonValue::Arr;
  for (const Sheet& s : sheets) {
    JsonValue v;
    v.set("name") = json_text(s.name);
    v.set("views") = json_number(s.views);
    v.set("tiles") = json_number((long long)s.tiles.size() * 2);
    v.set("before") = json_number((long long)s.views * 4);
    sheet_list.items.push_back(v);
  }
  std::ofstream(dir / "cut.json", std::ios::binary) << write_json(manifest, true) << "\n";
  if (a.c_only) return -1;
  return job.builder.compile(dir.string(), entry, job.target, job.pack, b.machine, a);
}

// One limit of a profile as a fit reports it.
struct Limit {
  std::string name;
  long long used = 0, budget = 0;
  std::string how;
};

struct Planned {
  std::map<const Decl*, Fitted> plan;
  std::vector<CPiece> pieces;
  std::vector<Limit> limits;
  std::map<const Decl*, long long> bytes;
  std::string tie, stuck;
};

long long keeps_of(const LoweredC& c, const std::string& path) {
  std::string kind = path.substr(0, path.find(':'));
  for (const CTable& t : c.tables) {
    if (t.name == kind) return t.keep;
  }
  return 1;
}

int plan_fit(const Job& job, const std::string& entry, Project& project, const std::map<std::string, long long>& budget_of, const Args& a, Planned& out) {
  fs::path dir = fs::temp_directory_path() / ("molten-fit-" + std::to_string(::getpid()));
  std::error_code ec;
  fs::remove_all(dir, ec);
  Built all;
  int code = build_cut(job, entry, dir, project, {}, nullptr, a, all);
  if (code != -1) {
    fs::remove_all(dir, ec);
    return code;
  }
  fs::remove_all(dir, ec);
  out.pieces = all.lowered.pieces;
  long long sprites = 0;
  for (const CPiece& p : out.pieces) {
    sprites += keeps_of(all.lowered, p.path) * p.sprites;
    auto hit = all.machine.symbol_bytes.find(p.symbol);
    out.bytes[p.line] = hit == all.machine.symbol_bytes.end() ? 0 : hit->second;
  }
  auto limit = [&](const char* name) { auto at = budget_of.find(name); return at == budget_of.end() ? 0LL : at->second; };
  long long budget = a.opt("budget").empty() ? limit("sprites") : std::strtoll(a.opt("budget").c_str(), nullptr, 10);
  // Lowest rank of detail first, then feature, as every target does. A tie at the line is the author's to settle.
  std::vector<CPiece*> queue;
  for (int weight : {4, 3, 2, 1}) {
    std::vector<CPiece*> these;
    for (CPiece& p : out.pieces) {
      if (p.weight == weight) these.push_back(&p);
    }
    std::stable_sort(these.begin(), these.end(), [](const CPiece* x, const CPiece* y) { return x->rank < y->rank; });
    queue.insert(queue.end(), these.begin(), these.end());
  }
  // What the class's runtime draws for itself: meters, where a machine has no window for them.
  auto hud = job.target.machine.find("hud");
  long long used = sprites + (hud == job.target.machine.end() ? 0 : std::atoll(hud->second.c_str()));
  for (size_t i = 0; i < queue.size() && used > budget; i += 1) {
    CPiece& p = *queue[i];
    long long keep = keeps_of(all.lowered, p.path);
    bool lowered = !p.lowers_to.empty();
    long long saves = keep * (p.sprites - (lowered ? p.else_sprites : 0));
    if (saves <= 0) continue;
    if (i + 1 < queue.size() && queue[i + 1]->weight == p.weight && queue[i + 1]->rank == p.rank && used - saves <= budget) out.tie = p.path + " and " + queue[i + 1]->path;
    used -= saves;
    out.plan[p.line] = lowered ? Fitted::Lowered : Fitted::Dropped;
  }
  out.limits = {
      {"rom", all.machine.rom, limit("rom"), "bytes, from the link map"},
      {"wram", all.machine.ram, limit("ram"), "bytes of data and bss, from the link map"},
      {"tiles", all.tiles + 56, limit("tiles"), "tiles, with font and marks"},
      {"sprites", used, budget, "hardware sprites, keep times what each row draws"},
      {"palettes", all.palettes, limit("palettes"), "sprite palettes"},
  };
  if (const JsonValue* back = job.target.art.find("backdrop")) out.limits.push_back({"backdrop", all.backdrop, back->num("tiles"), "backdrop tiles, as the art rules allow"});
  return -1;
}

}  // namespace

int run_build_target(const Args& a) {
  const TargetList& list = target_list();
  const TargetProfile* target = list.find(a.target);
  if (target == nullptr) return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` isn't a build target", a.json);
  // The replay first, since it needs no toolchain: one of another class is refused before anything installs.
  const bool console = target->cls == "early-3d" || target->cls == "fixed-gpu" || target->cls == "early-shaders";
  int code = needs_section(*target) ? check_build_replay(*target, a, console ? "console" : "cartridge") : -1;
  if (code != -1) return code;
  code = target_gate(*target, list, a);
  if (code != -1) return code;
  if (target->builder == "browser") return run_build_browser(a);
  if (target->cls == "early-3d" || target->cls == "fixed-gpu" || target->cls == "early-shaders") return run_build_early3d(*target, list.pack_of(*target), *builder_for(*target, list.pack_of(*target)), a);
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  std::string entry = a.plain[0];
  const std::string cut = find_class(target->cls)->cut;
  const Pack* pack = list.pack_of(*target);
  // A class with no cut of its own builds the whole game: nothing to fit, so its builder has it all.
  if (cut.empty()) return build_app(*target, pack, entry, a);
  Job job{*target, pack, *builder_for(*target, pack)};
  Project project;
  if (!load_target_cut(entry, *target, "", project, a, code)) return code;
  JsonValue replay;
  bool has_replay = !a.opt("replay").empty();
  if (has_replay) {
    // check_build_replay held it to this build already.
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
  }
  Planned planned;
  code = plan_fit(job, entry, project, target->budgets, a, planned);
  if (code != -1) return code;
  if (!planned.tie.empty()) return tool_error(Code::MOL0513, entry, planned.tie + " tie at the line for " + a.target, a.json);
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  Built built;
  code = build_cut(job, entry, a.out, project, planned.plan, has_replay ? &replay : nullptr, a, built);
  if (code != -1) return code;
  if (a.c_only) return 0;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(built.machine.artifact);
  out.set("romBytes") = json_number((long long)fs::file_size(built.machine.artifact));
  out.set("usedBytes") = json_number(built.machine.rom);
  out.set("wram") = json_number(built.machine.ram);
  if (a.json) std::puts(with_notices(write_json(out)).c_str());
  else std::printf("%s: %lld bytes used, %lld of WRAM\n", built.machine.artifact.c_str(), built.machine.rom, built.machine.ram);
  return 0;
}

int run_fit_target(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("fit takes an entry .mol, --target and an optional --budget", a.json);
  std::string entry = a.plain[0];
  const TargetList& list = target_list();
  const TargetProfile* target = list.find(a.target);
  if (target == nullptr) return tool_error(Code::MOL0504, "<command line>", "`" + a.target + "` isn't a target", a.json);
  if ((target->cls == "early-3d" || target->cls == "fixed-gpu" || target->cls == "early-shaders") && a.opt("cut").empty()) {
    int gate = target_gate(*target, list, a);
    return gate != -1 ? gate : run_fit_early3d(*target, list.pack_of(*target), *builder_for(*target, list.pack_of(*target)), a);
  }
  // A target with budgets and no builder of its own measures on the one it names, and says so.
  const TargetProfile* measures = target->borrow.empty() ? target : list.find(target->borrow);
  int code = target_gate(*measures, list, a);
  if (code != -1) return code;
  JsonValue out;
  out.set("target") = json_text(a.target);
  Project project;
  // A target can borrow another's cut until it has its own: `fit --target n64 --cut gbc`.
  const std::string class_cut = find_class(target->cls)->cut;
  std::string cut = a.opt("cut", class_cut.empty() ? a.target : class_cut);
  if (!load_target_cut(entry, *target, a.opt("cut", class_cut.empty() ? a.target : ""), project, a, code)) return code;
  bool stand_in = measures != target;
  const Pack* pack = list.pack_of(*measures);
  Job job{*measures, pack, *builder_for(*measures, pack)};
  Planned planned;
  code = plan_fit(job, entry, project, target->budgets, a, planned);
  if (code != -1) return code;
  if (!planned.tie.empty()) return tool_error(Code::MOL0513, entry, planned.tie + " tie at the line for " + a.target, a.json);
  bool over = false;
  std::string first;
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget && first.empty()) {
      over = true;
      first = l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how;
    }
  }
  if (over) {
    bool core = first.rfind("sprites", 0) == 0;
    return tool_error(core ? Code::MOL0512 : Code::MOL0517, entry, first, a.json);
  }
  out.set("cut") = json_text(cut);
  if (stand_in) out.set("rom").kind = JsonValue::Null;
  out.set("unit") = json_text(stand_in ? "a stand-in: bytes of the " + measures->label + " build, because this target has no builder yet; budgets are its own" : "measured on the build: bytes from " + job.builder.name + "'s map, the rest as named");
  JsonValue& limits = out.set("limits");
  limits.kind = JsonValue::Arr;
  for (const Limit& l : planned.limits) {
    JsonValue v;
    v.set("name") = json_text(l.name);
    v.set("used") = json_number(l.used);
    v.set("budget") = json_number(l.budget);
    v.set("room") = json_number(l.budget - l.used);
    v.set("how") = json_text(l.how);
    limits.items.push_back(v);
  }
  JsonValue cycles;
  cycles.set("name") = json_text("lines");
  const long long lines = target->budgets.count("lines") != 0 ? target->budgets.at("lines") : 0;
  cycles.set("budget") = json_number(lines);
  cycles.set("how") = json_text("scanlines a tick and draw take, the worst of an emulator replay");
  if (!a.opt("measured").empty()) {
    JsonValue measured;
    if (!parse_json(read_file(a.opt("measured")), measured)) return tool_error(Code::MOL0602, a.opt("measured"), "this isn't JSON", a.json);
    cycles.set("used") = json_number(measured.num("mostLines"));
    cycles.set("room") = json_number(lines - measured.num("mostLines"));
  } else {
    cycles.set("used");
    cycles.set("note") = json_text("unmeasured: pass --measured with a replay's report");
  }
  if (!stand_in) limits.items.push_back(cycles);
  for (const char* state : {"kept", "lowered", "dropped"}) {
    JsonValue& list = out.set(state);
    list.kind = JsonValue::Arr;
    for (const CPiece& p : planned.pieces) {
      auto hit = planned.plan.find(p.line);
      std::string now = hit == planned.plan.end() ? "kept" : hit->second == Fitted::Lowered ? "lowered" : "dropped";
      if (now != state) continue;
      JsonValue v;
      v.set("path") = json_text(p.path);
      v.set("tier") = json_text(p.tier);
      v.set("level") = json_text(weight_word(p.weight));
      v.set("weight") = json_number(p.weight);
      v.set("rank") = json_number(p.rank);
      v.set("bytes") = json_number(planned.bytes[p.line]);
      v.set("sprites") = json_number(p.sprites);
      if (!p.lowers_to.empty()) v.set("else") = json_text(p.lowers_to);
      list.items.push_back(v);
    }
  }
  std::vector<CBetween> sums = lower_c(project, planned.plan).between;
  JsonValue& between = out.set("between");
  between.kind = JsonValue::Arr;
  for (const CBetween& c : sums) {
    JsonValue v;
    v.set("bits") = json_number(c.bits);
    v.set("count") = json_number(c.count);
    between.items.push_back(v);
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    // Sums wider than the word, when there are any: `numbers` says so either way.
    if (!sums.empty()) std::printf("in between: %s\n", between_text(sums).c_str());
    for (const JsonValue& l : out.find("limits")->items) std::printf("%-9s %s of %s %s\n", l.str("name").c_str(), l.find("used") != nullptr && l.find("used")->kind == JsonValue::Num ? l.find("used")->text.c_str() : "?", l.find("budget")->text.c_str(), l.str("how").c_str());
    std::printf("kept %zu, lowered %zu, dropped %zu\n", out.find("kept")->items.size(), out.find("lowered")->items.size(), out.find("dropped")->items.size());
    for (const char* state : {"lowered", "dropped"}) {
      for (const JsonValue& p : out.find(state)->items) std::printf("  %s %s\n", state, p.str("path").c_str());
    }
  }
  return 0;
}

namespace {

// What a sprite sheet looks like on the machine: its views in a row, index 0 clear.
JsonValue sheet_picture(const Sheet& s, const Look& look, const std::string& model) {
  std::vector<Rgba> px(size_t(s.views) * 256);
  for (int v = 0; v < s.views; v += 1) {
    for (int i = 0; i < 256; i += 1) {
      int k = s.pictures[size_t(v)][size_t(i)] & 3;
      art::Rgb c = s.coded ? art::machine_rgb(model, s.palette[size_t(k)]) : art::machine_rgb(look.colour, int(machine_colour(s.palette[size_t(k)], look)));
      px[size_t((i / 16) * s.views * 16 + v * 16 + i % 16)] = {c[0], c[1], c[2], k == 0 ? 0 : 255};
    }
  }
  return art_picture(s.name, s.views * 16, 16, px);
}

// The backdrop as the machine shows it: each tile in the palette its colour block names.
JsonValue backdrop_picture(const std::vector<Sheet>& sheets, const JsonValue& rules) {
  art::BackdropRules r = art::backdrop_rules(rules.find("backdrop"));
  const Sheet* from = &sheets.back();
  for (const Sheet& s : sheets) {
    if (s.name == "station") from = &s;
  }
  art::Backdrop b = art::backdrop(r, from->seed);
  std::vector<std::vector<int>> pals = art::backdrop_ramps(rules.str("colour"), from->design, r.nebulae);
  int w = r.width * 8, h = r.height * 8, cols = std::max(1, w / r.attr);
  std::vector<Rgba> px(size_t(w) * size_t(h));
  for (int y = 0; y < h; y += 1) {
    for (int x = 0; x < w; x += 1) {
      int tile = b.map[size_t((y / 8) * r.width + x / 8)];
      size_t cell = size_t((y / r.attr) * cols + x / r.attr);
      int pal = cell < b.attrs.size() ? b.attrs[cell] : 0;
      if (pal < 0 || size_t(pal) >= pals.size()) pal = 0;
      art::Rgb c = art::machine_rgb(rules.str("colour"), pals[size_t(pal)][size_t(b.tiles[size_t(tile)][size_t((y % 8) * 8 + x % 8)] & 3)]);
      px[size_t(y * w + x)] = {c[0], c[1], c[2], 255};
    }
  }
  JsonValue out = art_picture("backdrop", w, h, px);
  out.set("tiles") = json_number((long long)b.tiles.size());
  return out;
}

}  // namespace

int art_of_tiles(const TargetProfile& t, const std::string& entry, const Args& a, JsonValue& out) {
  Project project;
  int code = 0;
  if (!load_target_cut(entry, t, "", project, a, code)) return code;
  report_sections(project, out);
  const Look look = look_of(t);
  auto plat = t.machine.find("plat");
  bool backdrop = t.art.find("backdrop") != nullptr && (plat != t.machine.end() && (plat->second == "GBC" || plat->second == "NES"));
  for (int after = 0; after < 2; after += 1) {
    const JsonValue none;
    const JsonValue& rules = after != 0 ? t.art : none;
    std::vector<Sheet> sheets(project.sprites.size());
    for (size_t i = 0; i < sheets.size(); i += 1) {
      code = bake(entry, project.sprites[i], a, sheets[i], look, rules);
      if (code != -1) return code;
    }
    JsonValue& side = out.set(after != 0 ? "after" : "before");
    JsonValue& list = side.set("sprites");
    list.kind = JsonValue::Arr;
    long long tiles = 0, bake = 0;
    for (const Sheet& s : sheets) {
      list.items.push_back(sheet_picture(s, look, t.art.str("colour")));
      list.items.back().set("views") = json_number(s.views);
      list.items.back().set("tiles") = json_number((long long)s.tiles.size() * 2);
      // What it adds to the cartridge: 32 bytes an 8x16 half, a view's map, and its palette.
      list.items.back().set("bytes") = json_number((long long)s.tiles.size() * 32 + (long long)s.map.size() * 4 + 8);
      tiles += (long long)s.tiles.size() * 2;
      bake += (long long)s.tiles.size() * 32 + (long long)s.map.size() * 4 + 8;
    }
    side.set("spriteTiles") = json_number(tiles);
    side.set("bakeBytes") = json_number(bake);
    if (after != 0 && backdrop && !sheets.empty()) side.set("backdrop") = backdrop_picture(sheets, rules);
  }
  return -1;
}

}  // namespace molten
