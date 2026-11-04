// The suite's stand-in for the desktop host with a level's shapes: it plays a `molten build --target cpp --play` build as
// desktop_main.cpp does, with no window, and answers the Scene's lines through the play build's own calls and the host's
// editor_scene.hpp and editor_view.hpp. Its picture is a 160 x 160 canvas, the level's 16 x 16 from above, 10 pixels a unit,
// where each shape the game hands over (molten_world::draw_shapes) is a 10-pixel square at its spot. The desktop app meshes
// and draws them for real (keel/platform/level_shapes.hpp); this proves the ids, the gate, the outline and the live level.
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> shape_host.cpp
// Lines:
//   d             `tick N` and the digest
//   n N           N ticks on
//   draw          each shape handed over: `shape KEY at X Y Z`, then `drawn N`
//   objects       the objects line, as the host says it
//   find ID       keel_object_find's answer: `found KIND ROW JSON` or `missing WHY`
//   ? X Y         what's at that pixel, as the host answers it (pick_call over the census)
//   sel ID        the outline's size: `sel ID outlined N`
//   level FILE    `level FILE` as the host takes it: the line it says, and a fresh start from tick 0 when it's taken
//   px X Y        the canvas's colour there, as RRGGBB
//   world         from now, the app lays the level elsewhere, as App::level_to_world says: (1000 + 2x, 7, 3y - 500)
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "editor_scene.hpp"
#include "editor_view.hpp"

namespace {
constexpr int kSize = 160;
std::vector<uint8_t> canvas;
void square(double x, double z, uint32_t colour) {
  const int x0 = int(x * 10) - 5, y0 = int(z * 10) - 5;
  for (int y = std::max(0, y0); y < std::min(kSize, y0 + 10); y += 1) {
    for (int px = std::max(0, x0); px < std::min(kSize, x0 + 10); px += 1) {
      uint8_t* p = &canvas[(std::size_t(y) * kSize + std::size_t(px)) * 4];
      p[0] = uint8_t(colour >> 16), p[1] = uint8_t(colour >> 8), p[2] = uint8_t(colour);
    }
  }
}
std::vector<std::string> handed;
}  // namespace

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0;
  const auto restart = [&] {
    game = Game{};
    new_game(game, 1);
    at = 0;
  };
  restart();
  molten_world::level_draw_shape = [](const std::string& key, const mol::Vec3& p, const std::string&) {
    const uint32_t colour = 0x406080u + uint32_t(std::hash<std::string>{}(key) % 0x3f3f3fu);
    square(p.x, p.z, colour);
    handed.push_back("shape " + key + " at " + mol::real_text(p.x) + " " + mol::real_text(p.y) + " " + mol::real_text(p.z));
  };
  // One draw, as App::draw is one: with keel_view_begin's census and skip.
  const auto raw = [&](int census, long long from, long long to) {
    keel_view_begin(census, from, to);
    canvas.assign(std::size_t(kSize) * kSize * 4, 0);
    for (std::size_t i = 3; i < canvas.size(); i += 4) canvas[i] = 255;
    handed.clear();
    molten_world::draw(game.w);
    return canvas;
  };
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "n") {
      long long n = 0;
      words >> n;
      for (long long i = 0; i < n; i += 1) one_frame(game, {}), at += 1;
    } else if (kind == "draw") {
      raw(0, 0, 0);
      for (const std::string& h : handed) std::printf("%s\n", h.c_str());
      std::printf("drawn %zu\n", handed.size());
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
      const long long call = keel_editor::pick_call(calls, keel_editor::pixel_at(rgba, kSize, x, y), [&](long long from, long long to) { return keel_editor::pixel_at(raw(0, from, to), kSize, x, y); });
      const std::string thing = keel_view_thing(call);
      std::printf("at %d %d %s\n", x, y, keel_editor::picked(1, at, kSize, kSize, thing, "nothing the game draws is there").c_str());
    } else if (kind == "sel") {
      std::string id;
      words >> id;
      int k = -1;
      long long row = 0;
      const char* said = "";
      if (keel_object_find(id.c_str(), &k, &row, &said) == 0) {
        std::printf("Refused sel %s: %s\n", id.c_str(), said);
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
      const int ringed = keel_editor::mask_alone(full, without, alone, bare, kSize, kSize, mask, box) ? keel_editor::paint_ring(rgba, keel_editor::ring_of(mask, kSize, kSize, box)) : 0;
      std::printf("sel %s outlined %d box %d %d %d %d\n", id.c_str(), ringed, box[0], box[1], box[2], box[3]);
    } else if (kind == "level") {
      std::string file;
      std::getline(words >> std::ws, file);
      std::ifstream in(file, std::ios::binary);
      std::stringstream text;
      text << in.rdbuf();
      const char* said = "Refused the level: can't read it";
      const bool taken = in && keel_level(text.str().c_str(), &said) != 0;
      std::printf("%s\n", said);
      if (taken) restart();
    } else if (kind == "world") {
      // desktop_main.cpp hands over App::level_to_world this way, after make_app.
      keel_level_to_world([](void*, double x, double y, double out[3]) { out[0] = 1000 + 2 * x, out[1] = 7, out[2] = 3 * y - 500; }, nullptr);
      std::printf("world\n");
    } else if (kind == "px") {
      int x = 0, y = 0;
      words >> x >> y;
      raw(0, 0, 0);
      const uint8_t* p = &canvas[(std::size_t(y) * kSize + std::size_t(x)) * 4];
      std::printf("px %d %d %02x%02x%02x\n", x, y, p[0], p[1], p[2]);
    }
    std::fflush(stdout);
  }
  return 0;
}
