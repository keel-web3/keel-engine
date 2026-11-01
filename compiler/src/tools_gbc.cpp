// A target's real build and real fit: the cut as C, its sheets from the real recipes, GBDK's lcc, and what that cost.
// Link flags, cart type and the 16 KB bank rule follow crucible.exe and egress. The palette packing below follows
// packLosslessPalettes in keel-engine/packages/targets/src/cgb, and tile dedupe follows packages/capture/src/gameboy.ts.
#include <sys/wait.h>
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
#include "format.hpp"
#include "lower_c.hpp"
#include "target.hpp"
#include "tools.hpp"

namespace fs = std::filesystem;

namespace molten {

namespace {

// What the hardware holds. Numbers come from what crucible.exe and egress really do; see each line.
struct Profile {
  long long rom = 1900000;   // egress's ROM gate: MBC5 2 MiB, trimmed.
  long long wram = 8192;     // GBDK's flat WRAM, banks 0 and 1. Both games keep the stack in it.
  long long tiles = 256;     // One VRAM bank's worth, shared by window and sprites here; the second bank stays free.
  long long sprites = 40;    // OAM. Ten on a line is the hardware's other limit.
  long long palettes = 7;    // Eight sprite palettes, less the one for marks.
  long long lines = 154;     // One frame of scanlines per tick, at double speed, as both games run.
};

// An N64 cart and console, from the hardware. Its C has no toolchain here yet, so its bytes are the GBC build's.
Profile n64_profile() {
  Profile p;
  p.rom = 32 * 1024 * 1024;
  p.wram = 4 * 1024 * 1024;
  p.tiles = 4096 / 32;     // TMEM: 4 KB, so a 16 x 16 tile at 4 bits, 128 of them loaded at once.
  p.sprites = 1000;        // A rectangle count that holds 60 Hz on the RDP; a planning figure, not measured here.
  p.palettes = 16;         // TMEM's palette half.
  p.lines = 0;
  return p;
}

struct Sheet {
  std::string name;
  int views = 1;
  std::vector<std::array<uint8_t, 32>> tiles;  // 8x16 halves.
  std::vector<std::array<uint8_t, 4>> map;     // Per view: tile, attr, tile, attr.
  std::array<uint16_t, 4> palette{};
  int palette_index = 0;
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

// The same half, or its mirror, shares a tile. Attr bits are the hardware's: 0x20 x, 0x40 y.
int place_half(Sheet& sheet, const std::array<uint8_t, 32>& half, uint8_t& attr) {
  for (size_t i = 0; i < sheet.tiles.size(); i += 1) {
    for (int mirror = 0; mirror < 4; mirror += 1) {
      if (flipped(half, (mirror & 1) != 0, (mirror & 2) != 0) == sheet.tiles[i]) {
        attr = uint8_t(((mirror & 1) != 0 ? 0x20 : 0) | ((mirror & 2) != 0 ? 0x40 : 0));
        return int(i);
      }
    }
  }
  sheet.tiles.push_back(half);
  attr = 0;
  return int(sheet.tiles.size()) - 1;
}

int bake(const std::string& entry, const SpriteFix& fix, const Args& a, Sheet& sheet) {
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
  for (int v = 0; v < sheet.views; v += 1) {
    std::vector<uint8_t> px = top_view(art, 16, v, sheet.views);
    std::array<uint8_t, 4> line{};
    for (int side = 0; side < 2; side += 1) {
      uint8_t attr = 0;
      int tile = place_half(sheet, half_of(px, 16, side * 8), attr);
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

std::string sheets_header(std::vector<Sheet>& sheets, long long& tile_count, long long& palette_count) {
  std::vector<std::array<uint16_t, 4>> palettes;
  std::string tiles, map, at, views;
  int tile_base = 0, map_base = 0;
  for (Sheet& s : sheets) {
    auto hit = std::find(palettes.begin(), palettes.end(), s.palette);
    s.palette_index = int(hit - palettes.begin());
    if (hit == palettes.end()) palettes.push_back(s.palette);
    for (const auto& t : s.tiles) tiles += bytes_text(t.data(), t.size());
    at += std::to_string(map_base) + ",";
    views += std::to_string(s.views) + ",";
    for (const auto& m : s.map) {
      map += std::to_string(tile_base + m[0]) + "," + std::to_string(m[1] | s.palette_index) + "," + std::to_string(tile_base + m[2]) + "," + std::to_string(m[3] | s.palette_index) + ",\n";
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
  out += "static const uint16_t sheet_pal[][4] = {\n" + (pal.empty() ? std::string("{0,0,0,0}") : pal) + "};\n";
  return out;
}

std::string gbdk_home() {
  if (const char* env = std::getenv("GBDK_HOME")) return env;
  const char* home = std::getenv("HOME");
  return std::string(home != nullptr ? home : "") + "/.cache/gbdk-4.5.0";
}

struct Built {
  LoweredC lowered;
  long long tiles = 0, palettes = 0, rom = 0, wram = 0;
  std::map<std::string, long long> symbol_bytes;
  std::string rom_path;
  bool compiled = false;
};

std::string run_shell(const std::string& command, int& status) {
  std::string out;
  FILE* pipe = popen(command.c_str(), "r");
  char buffer[4096];
  while (pipe != nullptr && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) out += buffer;
  status = pipe != nullptr ? pclose(pipe) : -1;
  return out;
}

// Bytes per symbol from the .noi GBDK writes beside a ROM, each one up to the next symbol in its bank.
void read_symbols(const std::string& noi, std::map<std::string, long long>& out) {
  std::vector<std::pair<long long, std::string>> all;
  std::ifstream in(noi);
  std::string word, name, value;
  while (in >> word >> name >> value) {
    if (word != "DEF") continue;
    long long at = std::strtoll(value.c_str(), nullptr, 16);
    if (at >= 0x8000 && at < 0x10000) continue;
    if (name.rfind("_", 0) == 0) all.emplace_back(at, name.substr(1));
    else if (name.rfind("s__", 0) == 0 || name.rfind("l__", 0) == 0) all.emplace_back(at, "");
  }
  std::sort(all.begin(), all.end());
  for (size_t i = 0; i + 1 < all.size(); i += 1) {
    if (!all[i].second.empty()) out[all[i].second] = all[i + 1].first - all[i].first;
  }
}

long long area_size(const std::string& map, const std::string& area) {
  // The map's summary: _NAME then a base and a length, in hex.
  size_t at = 0;
  long long total = 0;
  while ((at = map.find("\n" + area, at)) != std::string::npos) {
    size_t line = at + 1;
    size_t end = map.find('\n', line);
    std::string text = map.substr(line, end - line);
    at = end;
    char name[64];
    unsigned base = 0, size = 0;
    if (std::sscanf(text.c_str(), "%63s %x %x", name, &base, &size) == 3 && area == name) total += size;
  }
  return total;
}

int compile(const fs::path& dir, const std::string& entry, Built& b, const Args& a) {
  std::string lcc = gbdk_home() + "/bin/lcc";
  if (!fs::exists(lcc)) return tool_error(Code::MOL0601, entry, "GBDK-2020 4.5.0 isn't at " + gbdk_home() + ": set GBDK_HOME", a.json);
  std::string flags = "-c -Wa-l -Wf--disable-warning -Wf110 -Wf--disable-warning -Wf126";
  std::string q = shell_quote(lcc);
  std::string command = "cd " + shell_quote(dir.string()) + " && " + q + " " + flags + " -o game.o game.c 2>&1 && " + q + " " + flags + " -o rt.o rt.c 2>&1 && " + q + " -Wb-ext=.rel -Wm-yt0x1B -Wm-yoA -Wm-ya16 -Wm-yC -Wm-yS -Wm-ynMOLTEN -Wl-j -Wl-m -Wl-g.STACK=0xE000 -o game.gbc game.o rt.o 2>&1";
  int status = 0;
  std::string output = run_shell(command, status);
  if (status != 0) return tool_error(Code::MOL0601, entry, "GBDK couldn't build this: " + output.substr(0, 1800), a.json);
  b.rom_path = (dir / "game.gbc").string();
  read_symbols((dir / "game.noi").string(), b.symbol_bytes);
  std::string map = read_file((dir / "game.map").string());
  b.rom = area_size(map, "_CODE") + area_size(map, "_HOME") + area_size(map, "_BASE") + area_size(map, "_INITIALIZER") + area_size(map, "_LIT") + area_size(map, "_GSINIT") + area_size(map, "_GSFINAL");
  b.wram = area_size(map, "_DATA") + area_size(map, "_BSS") + area_size(map, "_INITIALIZED");
  b.compiled = true;
  return -1;
}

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

int build_cut(const std::string& entry, const fs::path& dir, Project& project, const std::map<const Decl*, Fitted>& plan, const JsonValue* replay, const Args& a, Built& b) {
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
    int code = bake(entry, project.sprites[i], a, sheets[i]);
    if (code != -1) return code;
  }
  std::string seed = replay != nullptr ? std::to_string(replay->num("seed")) : "7";
  int frames = replay != nullptr ? int(replay->num("frames")) : 0;
  if (!a.opt("frames").empty()) frames = std::atoi(a.opt("frames").c_str());
  int stride = std::atoi(a.opt("stride", "8").c_str());
  std::ofstream(dir / "game.c", std::ios::binary) << "#define MOLTEN_SEED " << seed << "UL\n" << b.lowered.text;
  std::ofstream(dir / "rt.h", std::ios::binary) << kGbcHeader;
  std::ofstream(dir / "rt.c", std::ios::binary) << kGbcRuntime;
  std::ofstream(dir / "sheets.h", std::ios::binary) << sheets_header(sheets, b.tiles, b.palettes);
  std::ofstream(dir / "replay.h", std::ios::binary) << replay_header(replay, frames, stride);
  JsonValue manifest;
  manifest.set("schema") = json_text("molten-cut@1");
  manifest.set("entry") = json_text(base_name(entry));
  manifest.set("frames") = json_number(frames);
  manifest.set("stride") = json_number(stride);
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
  return compile(dir, entry, b, a);
}

bool load_cut(const std::string& entry, const std::string& target, Project& project, const Args& a, int& code) {
  set_active_target(target);
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) {
    code = report(items, a.json, "error", false);
    return false;
  }
  if (!project.cut) {
    code = tool_error(Code::MOL0516, entry, "this game has no `target " + target + "` block yet, so nothing of it reaches " + target, a.json);
    return false;
  }
  return true;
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

int plan_fit(const std::string& entry, Project& project, const Profile& profile, const Args& a, Planned& out) {
  fs::path dir = fs::temp_directory_path() / ("molten-fit-" + std::to_string(::getpid()));
  std::error_code ec;
  fs::remove_all(dir, ec);
  Built all;
  int code = build_cut(entry, dir, project, {}, nullptr, a, all);
  if (code != -1) {
    fs::remove_all(dir, ec);
    return code;
  }
  fs::remove_all(dir, ec);
  out.pieces = all.lowered.pieces;
  long long sprites = 0;
  for (const CPiece& p : out.pieces) {
    sprites += keeps_of(all.lowered, p.path) * p.sprites;
    auto hit = all.symbol_bytes.find(p.symbol);
    out.bytes[p.line] = hit == all.symbol_bytes.end() ? 0 : hit->second;
  }
  long long budget = a.opt("budget").empty() ? profile.sprites : std::strtoll(a.opt("budget").c_str(), nullptr, 10);
  // Lowest rank of detail first, then feature, as every target does. A tie at the line is the author's to settle.
  std::vector<CPiece*> queue;
  for (const char* tier : {"detail", "feature"}) {
    std::vector<CPiece*> these;
    for (CPiece& p : out.pieces) {
      if (p.tier == tier) these.push_back(&p);
    }
    std::stable_sort(these.begin(), these.end(), [](const CPiece* x, const CPiece* y) { return x->rank < y->rank; });
    queue.insert(queue.end(), these.begin(), these.end());
  }
  long long used = sprites;
  for (size_t i = 0; i < queue.size() && used > budget; i += 1) {
    CPiece& p = *queue[i];
    long long keep = keeps_of(all.lowered, p.path);
    bool lowered = !p.lowers_to.empty();
    long long saves = keep * (p.sprites - (lowered ? p.else_sprites : 0));
    if (saves <= 0) continue;
    if (i + 1 < queue.size() && queue[i + 1]->tier == p.tier && queue[i + 1]->rank == p.rank && used - saves <= budget) out.tie = p.path + " and " + queue[i + 1]->path;
    used -= saves;
    out.plan[p.line] = lowered ? Fitted::Lowered : Fitted::Dropped;
  }
  out.limits = {
      {"rom", all.rom, profile.rom, "bytes, from the link map"},
      {"wram", all.wram, profile.wram, "bytes of data and bss, from the link map"},
      {"tiles", all.tiles + 56, profile.tiles, "tiles, with font and marks"},
      {"sprites", used, budget, "hardware sprites, keep times what each row draws"},
      {"palettes", all.palettes, profile.palettes, "sprite palettes"},
  };
  return -1;
}

}  // namespace

int run_build_target(const Args& a) {
  if (a.target != "gbc") return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` has a fit, and no build here yet", a.json);
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  std::string entry = a.plain[0];
  Project project;
  int code = 0;
  if (!load_cut(entry, a.target, project, a, code)) return code;
  JsonValue replay;
  bool has_replay = !a.opt("replay").empty();
  if (has_replay) {
    if (!parse_json(read_file(a.opt("replay")), replay)) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't JSON", a.json);
    if (replay.str("target") != a.target) return tool_error(Code::MOL0602, a.opt("replay"), "this replay isn't a replay of the " + a.target + " cut", a.json);
    if (const JsonValue* inputs = replay.find("inputs")) {
      for (const JsonValue& j : inputs->items) {
        if (j.str("set") != "input.pad") return tool_error(Code::MOL0602, a.opt("replay"), "a cartridge's replay holds only input.pad", a.json);
      }
    }
  }
  Planned planned;
  code = plan_fit(entry, project, Profile{}, a, planned);
  if (code != -1) return code;
  if (!planned.tie.empty()) return tool_error(Code::MOL0513, entry, planned.tie + " tie at the line for gbc", a.json);
  for (const Limit& l : planned.limits) {
    if (l.used > l.budget) return tool_error(Code::MOL0517, entry, l.name + " is " + std::to_string(l.used) + " of " + std::to_string(l.budget) + " " + l.how, a.json);
  }
  Built built;
  code = build_cut(entry, a.out, project, planned.plan, has_replay ? &replay : nullptr, a, built);
  if (code != -1) return code;
  JsonValue out;
  out.set("ok").kind = JsonValue::Bool;
  out.set("ok").yes = true;
  out.set("rom") = json_text(built.rom_path);
  out.set("romBytes") = json_number((long long)fs::file_size(built.rom_path));
  out.set("usedBytes") = json_number(built.rom);
  out.set("wram") = json_number(built.wram);
  if (a.json) std::puts(write_json(out).c_str());
  else std::printf("%s: %lld bytes used, %lld of WRAM\n", built.rom_path.c_str(), built.rom, built.wram);
  return 0;
}

int run_fit_target(const Args& a) {
  if (!a.bad.empty() || a.plain.empty()) return usage("fit takes an entry .mol, --target and an optional --budget", a.json);
  std::string entry = a.plain[0];
  JsonValue out;
  out.set("target") = json_text(a.target);
  Project project;
  int code = 0;
  // A target can borrow another's cut until it has its own: `fit --target n64 --cut gbc`.
  std::string cut = a.opt("cut", a.target);
  if (!load_cut(entry, cut, project, a, code)) return code;
  bool n64 = a.target == "n64";
  Profile profile = n64 ? n64_profile() : Profile{};
  Planned planned;
  code = plan_fit(entry, project, profile, a, planned);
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
  if (n64) out.set("rom").kind = JsonValue::Null;
  out.set("unit") = json_text(n64 ? "a stand-in: bytes of the SM83 build, because no MIPS toolchain is set up; budgets are the N64's own" : "measured on the build: bytes from GBDK's map, the rest as named");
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
  cycles.set("budget") = json_number(profile.lines);
  cycles.set("how") = json_text("scanlines a tick and draw take, the worst of an emulator replay");
  if (!a.opt("measured").empty()) {
    JsonValue measured;
    if (!parse_json(read_file(a.opt("measured")), measured)) return tool_error(Code::MOL0602, a.opt("measured"), "this isn't JSON", a.json);
    cycles.set("used") = json_number(measured.num("mostLines"));
    cycles.set("room") = json_number(profile.lines - measured.num("mostLines"));
  } else {
    cycles.set("used");
    cycles.set("note") = json_text("unmeasured: pass --measured with a replay's report");
  }
  if (!n64) limits.items.push_back(cycles);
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
      v.set("rank") = json_number(p.rank);
      v.set("bytes") = json_number(planned.bytes[p.line]);
      v.set("sprites") = json_number(p.sprites);
      if (!p.lowers_to.empty()) v.set("else") = json_text(p.lowers_to);
      list.items.push_back(v);
    }
  }
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    for (const JsonValue& l : out.find("limits")->items) std::printf("%-9s %s of %s %s\n", l.str("name").c_str(), l.find("used") != nullptr && l.find("used")->kind == JsonValue::Num ? l.find("used")->text.c_str() : "?", l.find("budget")->text.c_str(), l.str("how").c_str());
    std::printf("kept %zu, lowered %zu, dropped %zu\n", out.find("kept")->items.size(), out.find("lowered")->items.size(), out.find("dropped")->items.size());
    for (const char* state : {"lowered", "dropped"}) {
      for (const JsonValue& p : out.find(state)->items) std::printf("  %s %s\n", state, p.str("path").c_str());
    }
  }
  return 0;
}

}  // namespace molten
