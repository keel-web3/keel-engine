// The suite's stand-in for the desktop host with a level's catalog generators: it plays a `molten build --target cpp --play`
// build as desktop_main.cpp does, with no window, and answers the Scene's lines through the play build's own calls and the
// host's editor_scene.hpp and editor_view.hpp. Each generator the game hands over (molten_world::draw_gens) runs its real C++
// port through keel/platform/gen_mesh.hpp, as the desktop app's LevelGens does, and its triangles are drawn from above
// into a canvas of the level, 8 pixels a cell, the highest one winning: ground green by height, water blue, plants dark
// green, bridges brown, a stand-in box violet. The desktop app draws the same pieces through MeshPass.
//   clang++ -std=c++20 -I. -I<native/platform/desktop/src> -I<native/platform/ios/include> -I<native/keel/include> gen_host.cpp OBJECTS
// Lines:
//   d             `tick N` and the digest
//   n N           N ticks on
//   draw          each generator handed over: `gen ID row R pieces N seed S origin O`, then `drawn N`
//   why           each generator's why (a stand-in, or nothing made): `why ID: WHY`, then `whys N`
//   makes         how many times a generator has been made (a cache miss): `makes N`
//   objects       the objects line, as the host says it
//   find ID       keel_object_find's answer: `found KIND ROW JSON` or `missing WHY`
//   ? X Y         what's at that pixel, as the host answers it (pick_call over the census)
//   sel ID        the outline's size and box: `sel ID outlined N box X0 Y0 X1 Y1`
//   frame ID      `cam frame`'s box of its triangles (keel_view_only): `frame ID box X0 Y0 Z0 X1 Y1 Z1` or `frame ID none`
//   level FILE    `level FILE` as the host takes it: the line it says, and a fresh start from tick 0 when it's taken
//   seed N|reroll the seed as the host sets it (keel_seed, then a fresh start): `seeded N`
//   spot ID N     the pixel under the middle of generator ID's Nth piece (a plant, a span): `spot ID N X Y`
//   px X Y        the canvas's colour there, as RRGGBB
//   pixels        the whole canvas's FNV-1a, and how many pixels anything drew: `pixels HASH drawn N`
//   png FILE      the canvas as a PNG (for the eye)
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>

#include "editor_scene.hpp"
#include "editor_view.hpp"
#include "keel/platform/gen_mesh.hpp"

namespace {
constexpr double kScale = 8;
int W = 0, H = 0;
std::vector<uint8_t> canvas;
std::vector<float> top;
std::vector<keel::platform::GenPlace> all;
std::map<std::string, keel::platform::GenMade> cache;
long long makes = 0;
std::vector<std::string> handed, whys;

keel::platform::GenPlace place_of(const molten_world::LevelGen& g) {
  keel::platform::GenPlace p;
  p.id = g.id, p.gen = g.gen, p.version = g.version, p.entry = g.entry, p.why = g.why, p.seed = g.seed;
  p.params = g.params, p.place = g.place, p.area = g.area, p.polygon = g.polygon, p.density = g.density, p.origin = g.origin;
  return p;
}
const keel::platform::GenMade& made(const keel::platform::GenPlace& g) {
  const std::string key = keel::platform::gen_key(g, all);
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  makes += 1;
  return cache[key] = keel::platform::make_gen(g, all);
}
std::array<double, 3> at(const std::array<float, 16>& m, const float* v) {
  return {m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12], m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13], m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14]};
}
// A triangle from above: x across, z down the canvas, the highest y kept.
void triangle(const std::array<double, 3>& a, const std::array<double, 3>& b, const std::array<double, 3>& c, keel::platform::GenLook look) {
  const double ax = a[0] * kScale, ay = a[2] * kScale, bx = b[0] * kScale, by = b[2] * kScale, cx = c[0] * kScale, cy = c[2] * kScale;
  const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
  if (std::fabs(area) < 1e-12) return;
  const int x0 = std::max(0, int(std::floor(std::min({ax, bx, cx})))), x1 = std::min(W - 1, int(std::ceil(std::max({ax, bx, cx}))));
  const int y0 = std::max(0, int(std::floor(std::min({ay, by, cy})))), y1 = std::min(H - 1, int(std::ceil(std::max({ay, by, cy}))));
  // Lit by the face's slope, so a ground's shape shows.
  const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
  const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx, nl = std::max(1e-12, std::sqrt(nx * nx + ny * ny + nz * nz));
  const double lit = 0.55 + 0.45 * std::fabs(ny / nl) - 0.25 * (nx + nz) / nl;
  for (int y = y0; y <= y1; y += 1) {
    for (int x = x0; x <= x1; x += 1) {
      const double px = x + 0.5, py = y + 0.5;
      const double w0 = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / area, w1 = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / area, w2 = 1 - w0 - w1;
      if (w0 < 0 || w1 < 0 || w2 < 0) continue;
      const double h = w0 * a[1] + w1 * b[1] + w2 * c[1];
      float& t = top[std::size_t(y) * W + x];
      if (h <= t) continue;
      t = float(h);
      double r = 0, g = 0, bl = 0;
      switch (look) {
        case keel::platform::GenLook::ground: r = 0.35 + h * 0.06, g = 0.55 + h * 0.05, bl = 0.25; break;
        case keel::platform::GenLook::water: r = 0.15, g = 0.3, bl = 0.75; break;
        case keel::platform::GenLook::plant: r = 0.1, g = 0.4, bl = 0.15; break;
        case keel::platform::GenLook::bridge: r = 0.55, g = 0.38, bl = 0.2; break;
        case keel::platform::GenLook::box: r = 0.7, g = 0.4, bl = 0.8; break;
      }
      uint8_t* p = &canvas[(std::size_t(y) * W + x) * 4];
      p[0] = uint8_t(std::clamp(r * lit, 0.0, 1.0) * 255), p[1] = uint8_t(std::clamp(g * lit, 0.0, 1.0) * 255), p[2] = uint8_t(std::clamp(bl * lit, 0.0, 1.0) * 255);
    }
  }
}
// What a frame boxes, for `frame`: each piece drawn's triangles.
bool boxing = false;
double box_lo[3], box_hi[3];
bool boxed = false;
void piece(const keel::platform::GenMade& m, const keel::platform::GenPiece& p) {
  if (p.mesh < 0) return;
  const keel::platform::GenMesh& mesh = m.meshes[std::size_t(p.mesh)];
  if (boxing) {
    for (std::size_t i = 0; i + 2 < mesh.positions.size(); i += 3) {
      const auto w = at(p.matrix, &mesh.positions[i]);
      for (int k = 0; k < 3; k += 1) box_lo[k] = std::min(box_lo[k], w[k]), box_hi[k] = std::max(box_hi[k], w[k]);
      boxed = true;
    }
    return;
  }
  for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
    triangle(at(p.matrix, &mesh.positions[mesh.indices[t] * 3]), at(p.matrix, &mesh.positions[mesh.indices[t + 1] * 3]), at(p.matrix, &mesh.positions[mesh.indices[t + 2] * 3]), p.look);
  }
}
void png(const std::string& file) {
  std::vector<uint8_t> raw;
  for (int y = 0; y < H; y += 1) {
    raw.push_back(0);
    for (int x = 0; x < W; x += 1) raw.insert(raw.end(), &canvas[(std::size_t(y) * W + x) * 4], &canvas[(std::size_t(y) * W + x) * 4] + 3);
  }
  uLongf size = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(size);
  compress(z.data(), &size, raw.data(), uLong(raw.size()));
  z.resize(size);
  std::ofstream out(file, std::ios::binary);
  const auto u32 = [&](uint32_t v) { const uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; out.write((const char*)b, 4); };
  const auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
    u32(uint32_t(data.size()));
    std::vector<uint8_t> td(type, type + 4);
    td.insert(td.end(), data.begin(), data.end());
    out.write((const char*)td.data(), std::streamsize(td.size()));
    u32(uint32_t(crc32(0, td.data(), uInt(td.size()))));
  };
  out.write("\x89PNG\r\n\x1a\n", 8);
  std::vector<uint8_t> head = {uint8_t(W >> 24), uint8_t(W >> 16), uint8_t(W >> 8), uint8_t(W), uint8_t(H >> 24), uint8_t(H >> 16), uint8_t(H >> 8), uint8_t(H), 8, 2, 0, 0, 0};
  chunk("IHDR", head);
  chunk("IDAT", z);
  chunk("IEND", {});
}
}  // namespace

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long tick = 0;
  const auto restart = [&] {
    game = Game{};
    new_game(game, 1);
    tick = 0;
  };
  restart();
  molten_world::level_draw_gen = [](const molten_world::LevelGen& g, size_t row, bool (*on)(size_t)) {
    const keel::platform::GenPlace p = place_of(g);
    const keel::platform::GenMade& m = made(p);
    size_t drawn = 0;
    for (const keel::platform::GenPiece& piece_at : m.pieces) {
      if (on(row)) piece(m, piece_at), drawn += 1;
    }
    handed.push_back("gen " + g.id + " row " + std::to_string(row) + " pieces " + std::to_string(drawn) + " seed " + std::to_string(g.seed) + " origin " + g.origin);
    if (!m.why.empty()) whys.push_back("why " + g.id + ": " + m.why);
  };
  // One draw, as App::draw is one: with keel_view_begin's census and skip.
  const auto raw = [&](int census, long long from, long long to) {
    mol::JsonReader reader(level_started().empty() ? level_text() : level_started());
    const mol::Json level = reader.value();
    W = int(level.at("size").items[0].number() * kScale), H = int(level.at("size").items[1].number() * kScale);
    keel_view_begin(census, from, to);
    canvas.assign(std::size_t(W) * H * 4, 0);
    for (std::size_t i = 3; i < canvas.size(); i += 4) canvas[i] = 255;
    top.assign(std::size_t(W) * H, -1e9f);
    handed.clear(), whys.clear();
    all.clear();
    for (const molten_world::LevelGen& g : molten_world::level_gens()) all.push_back(place_of(g));
    molten_world::draw(game.w);
    return canvas;
  };
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "d") {
      std::printf("tick %lld %s\n", tick, digest_of(game).c_str());
    } else if (kind == "n") {
      long long n = 0;
      words >> n;
      for (long long i = 0; i < n; i += 1) one_frame(game, {}), tick += 1;
    } else if (kind == "draw" || kind == "why") {
      raw(0, 0, 0);
      const std::vector<std::string>& list = kind == "draw" ? handed : whys;
      for (const std::string& h : list) std::printf("%s\n", h.c_str());
      std::printf("%s %zu\n", kind == "draw" ? "drawn" : "whys", list.size());
    } else if (kind == "makes") {
      std::printf("makes %lld\n", makes);
    } else if (kind == "objects") {
      std::printf("objects %s\n", keel_objects());
    } else if (kind == "find") {
      std::string id;
      words >> id;
      int k = -1;
      long long row = 0;
      const char* said = "";
      if (keel_object_find(id.c_str(), &k, &row, &said) != 0) std::printf("found %d %lld %s\n", k, row, said);
      else std::printf("missing %s\n", said);
    } else if (kind == "?") {
      int x = 0, y = 0;
      words >> x >> y;
      const std::vector<uint8_t> rgba = raw(1, 0, 0);
      const long long calls = keel_view_calls();
      const long long call = keel_editor::pick_call(calls, keel_editor::pixel_at(rgba, W, x, y), [&](long long from, long long to) { return keel_editor::pixel_at(raw(0, from, to), W, x, y); });
      const std::string thing = keel_view_thing(call);
      std::printf("at %d %d %s\n", x, y, keel_editor::picked(1, tick, W, H, thing, "nothing the game draws is there").c_str());
    } else if (kind == "sel" || kind == "frame") {
      std::string id;
      words >> id;
      int k = -1;
      long long row = 0;
      const char* said = "";
      if (keel_object_find(id.c_str(), &k, &row, &said) == 0) {
        std::printf("Refused %s %s: %s\n", kind.c_str(), id.c_str(), said);
        continue;
      }
      if (kind == "frame") {
        keel_view_only(k, row);
        for (int i = 0; i < 3; i += 1) box_lo[i] = INFINITY, box_hi[i] = -INFINITY;
        boxing = true, boxed = false;
        raw(0, 0, 0);
        boxing = false;
        keel_view_only(-1, 0);
        if (boxed) std::printf("frame %s box %.2f %.2f %.2f %.2f %.2f %.2f\n", id.c_str(), box_lo[0], box_lo[1], box_lo[2], box_hi[0], box_hi[1], box_hi[2]);
        else std::printf("frame %s none\n", id.c_str());
        continue;
      }
      const std::vector<uint8_t> full = raw(0, 0, 0);
      keel_view_hide(k, row);
      const std::vector<uint8_t> without = raw(0, 0, 0);
      keel_view_hide(-1, 0);
      keel_view_only(k, row);
      const std::vector<uint8_t> alone = raw(0, 0, 0);
      keel_view_only(-2, 0);
      const std::vector<uint8_t> bare = raw(0, 0, 0);
      keel_view_only(-1, 0);
      std::vector<uint8_t> mask;
      int box[4] = {0, 0, 0, 0};
      std::vector<uint8_t> rgba = full;
      const int ringed = keel_editor::mask_alone(full, without, alone, bare, W, H, mask, box) ? keel_editor::paint_ring(rgba, keel_editor::ring_of(mask, W, H, box)) : 0;
      std::printf("sel %s outlined %d box %d %d %d %d\n", id.c_str(), ringed, box[0], box[1], box[2], box[3]);
    } else if (kind == "level") {
      std::string file;
      std::getline(words >> std::ws, file);
      std::ifstream in(file, std::ios::binary);
      std::stringstream text;
      text << in.rdbuf();
      const char* said = "Refused the level: can't read it";
      keel_level_file(file.c_str());
      const bool taken = in && keel_level(text.str().c_str(), &said) != 0;
      std::printf("%s\n", said);
      if (taken) restart();
    } else if (kind == "seed") {
      std::string v;
      words >> v;
      long long s = v == "reroll" ? (long long)(level_gen_fnv(std::to_string(level_seed_given()) + "reroll") % 4294967296ULL) : std::atoll(v.c_str());
      keel_seed(s);
      restart();
      std::printf("seeded %lld\n", s);
    } else if (kind == "spot") {
      std::string id;
      std::size_t nth = 0;
      words >> id >> nth;
      raw(0, 0, 0);
      bool said = false;
      for (const keel::platform::GenPlace& g : all) {
        const keel::platform::GenMade& m = made(g);
        if (g.id != id || nth >= m.pieces.size()) continue;
        const std::array<float, 16>& mx = m.pieces[nth].matrix;
        std::printf("spot %s %zu %d %d\n", id.c_str(), nth, int(mx[12] * kScale), int(mx[14] * kScale));
        said = true;
      }
      if (!said) std::printf("spot %s %zu none\n", id.c_str(), nth);
    } else if (kind == "px") {
      int x = 0, y = 0;
      words >> x >> y;
      raw(0, 0, 0);
      const uint8_t* p = &canvas[(std::size_t(y) * W + x) * 4];
      std::printf("px %d %d %02x%02x%02x\n", x, y, p[0], p[1], p[2]);
    } else if (kind == "pixels") {
      raw(0, 0, 0);
      uint32_t h = 2166136261u;
      long long drawn = 0;
      for (std::size_t i = 0; i < canvas.size(); i += 1) h = (h ^ canvas[i]) * 16777619u;
      for (float t : top) drawn += t > -1e8f;
      std::printf("pixels %08x drawn %lld\n", h, drawn);
    } else if (kind == "png") {
      std::string file;
      std::getline(words >> std::ws, file);
      raw(0, 0, 0);
      png(file);
      std::printf("png %s\n", file.c_str());
    }
    std::fflush(stdout);
  }
  return 0;
}
