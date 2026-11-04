// M19: the suite's stand-in for the desktop host's extension lines. It plays a `molten build --target cpp --play` build
// (with or without --ext) as native/platform/desktop/src/desktop_main.cpp does, with no window, through the host's own
// editor_ext.hpp. Build it in the play build's folder:
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> ext_host.cpp
// Lines:
//   feed ..., view ..., engine {...}   as the host takes them (editor_ext.hpp), answered in the next frame
//   ext ...        load, unload and list extensions, live
//   f [N]          (stand-in only) N frames (default 1): a tick each unless paused, then what each frame says
//   draw W H       (stand-in only) a W x H picture of the stand-in's own (a fixed pattern), the views drawn on it through a
//                  top-down camera over the ground plane (x right, z down, 4 pixels a unit): `picture {"painted", "digest",
//                  "box"}`, box the pixels it changed, [x0, y0, x1, y1] or null. The stand-in's level_to_world halves a
//                  level spot and moves it 2 along x, (x / 2 + 2, 0, y / 2), so a shape in level space shows that it went
//                  through it.
// The ops say what they did: tune goes to the build's keel_tune; seed starts again; select, frame and edit are said as
// `op LINE` (the host hands them to its own scene lines); pause and step hold and step the stand-in's clock.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#if !__has_include("molten_ext_link.hpp")
extern "C" const char* keel_ext_facts() { return ""; }
extern "C" const char* keel_ext_plan() { return ""; }
extern "C" void keel_ext_want(int, int) {}
extern "C" void keel_ext_read() {}
extern "C" long long keel_ext_tick() { return 0; }
extern "C" long long keel_ext_rows(int) { return 0; }
extern "C" const char* keel_ext_cell(int, long long) { return ""; }
extern "C" int keel_ext_num(int, long long, double*) { return 0; }
#endif

#include "editor_ext.hpp"

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long frame = 0, seed = 1;
  bool paused = false;
  std::vector<std::string> said;
  keel_editor::Ext ext;
  const auto restart = [&] {
    game = Game{};
    new_game(game, std::uint32_t(seed));
  };
  restart();
  keel_editor::ExtOps ops;
  ops.tune = [&](const std::string& key, const std::string& value, std::string& out) {
    const char* text = "";
    const int took = keel_tune(key.c_str(), value.c_str(), &text);
    out = text;
    if (took != 0) keel_tune_apply();
    return took != 0;
  };
  ops.seed = [&](const std::string& word, std::string& out) {
    if (word.empty() || word.find_first_not_of("0123456789") != std::string::npos) return out = "Refused seed " + word, false;
    seed = std::stoll(word);
    restart();
    out = "Seeded " + word;
    return true;
  };
  const auto scene = [&](const std::string& line, std::string& out) {
    said.push_back("op " + line);
    out = "done";
    return true;
  };
  ops.select = [&](const std::string& id, std::string& out) { return scene(id.empty() ? "sel" : "sel " + id, out); };
  ops.frame = [&](const std::string& id, std::string& out) { return scene("cam frame " + id, out); };
  ops.edit = [&](bool on, std::string& out) { return scene(on ? "edit on" : "edit off", out); };
  ops.pause = [&](bool p, std::string& out) {
    paused = p;
    out = p ? "paused" : "playing";
    return true;
  };
  ops.step = [&](long long ticks, std::string& out) {
    paused = true;
    for (long long t = 0; t < ticks; t += 1) one_frame(game, {});
    ext.moved();
    out = "stepped";
    return true;
  };
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string verb;
    words >> verb;
    if (verb == "f") {
      long long n = 1;
      words >> n;
      for (long long i = 0; i < n; i += 1) {
        if (!paused) one_frame(game, {});
        ext.moved();
        frame += 1;
        std::vector<std::string> out = std::exchange(said, {});
        ext.said(frame, out);
        for (const std::string& s : out) std::printf("%s\n", s.c_str());
      }
      continue;
    }
    if (verb == "draw") {
      int w = 0, h = 0;
      words >> w >> h;
      std::vector<std::uint8_t> rgba(std::size_t(w) * std::size_t(h) * 4);
      for (std::size_t i = 0; i < rgba.size(); i += 1) rgba[i] = std::uint8_t((i * 7 + i / 4096) & 0xff);
      const std::vector<std::uint8_t> before = rgba;
      keel_editor::ExtPicture p;
      p.rgba = &rgba, p.width = w, p.height = h, p.through = "game";
      p.project = [&](const double world[3], double out[2]) {
        out[0] = world[0] * 4.0, out[1] = world[2] * 4.0;
        return true;
      };
      p.level = [](double x, double y, double out[3]) { out[0] = x / 2 + 2, out[1] = 0, out[2] = y / 2; };
      const int painted = ext.draw(p);
      std::uint64_t digest = 1469598103934665603ULL;
      for (const std::uint8_t b : rgba) digest = (digest ^ b) * 1099511628211ULL;
      int x0 = w, y0 = h, x1 = -1, y1 = -1;
      for (int y = 0; y < h; y += 1) {
        for (int x = 0; x < w; x += 1) {
          const std::size_t i = (std::size_t(y) * std::size_t(w) + std::size_t(x)) * 4;
          if (std::equal(&rgba[i], &rgba[i] + 4, &before[i])) continue;
          x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        }
      }
      char box[96] = "null";
      if (x1 >= 0) std::snprintf(box, sizeof box, "[%d, %d, %d, %d]", x0, y0, x1, y1);
      std::printf("picture {\"painted\": %d, \"digest\": \"%016llx\", \"box\": %s}\n", painted, (unsigned long long)digest, box);
      std::vector<std::string> out = std::exchange(said, {});
      ext.said(frame, out);
      for (const std::string& s : out) std::printf("%s\n", s.c_str());
      continue;
    }
    if (!ext.line(line, ops)) said.push_back("Refused " + line + ": the stand-in takes feed, view, engine, ext, f and draw");
  }
  return 0;
}
