// M19: the suite's stand-in for the desktop host's extension lines. It plays a `molten build --target cpp --play` build
// (with or without --ext) as native/platform/desktop/src/desktop_main.cpp does, with no window, through the host's own
// editor_ext.hpp. Build it in the play build's folder:
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> ext_host.cpp
// Lines:
//   feed ..., view ..., engine {...}   as the host takes them (editor_ext.hpp), answered in the next frame
//   f [N]          (stand-in only) N frames (default 1): a tick each unless paused, then what each frame says
//   draw W H       (stand-in only) a W x H picture of the stand-in's own (a fixed pattern), the views drawn on it through a
//                  top-down camera over the ground plane (x right, z down, 4 pixels a unit): `picture {"painted", "digest"}`
// The ops say what they did: tune goes to the build's keel_tune; seed starts again; select, frame and edit are said as
// `op LINE` (the host hands them to its own scene lines); pause and step hold and step the stand-in's clock.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdint>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#if !__has_include("molten_ext_link.hpp")
extern "C" const char* keel_ext_plan() { return ""; }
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
      keel_editor::ExtPicture p;
      p.rgba = &rgba, p.width = w, p.height = h, p.through = "game";
      p.project = [&](const double world[3], double out[2]) {
        out[0] = world[0] * 4.0, out[1] = world[2] * 4.0;
        return true;
      };
      const int painted = ext.draw(p);
      std::uint64_t digest = 1469598103934665603ULL;
      for (const std::uint8_t b : rgba) digest = (digest ^ b) * 1099511628211ULL;
      std::printf("picture {\"painted\": %d, \"digest\": \"%016llx\"}\n", painted, (unsigned long long)digest);
      std::vector<std::string> out = std::exchange(said, {});
      ext.said(frame, out);
      for (const std::string& s : out) std::printf("%s\n", s.c_str());
      continue;
    }
    if (!ext.line(line, ops)) said.push_back("Refused " + line + ": the stand-in takes feed, view, engine, f and draw");
  }
  return 0;
}
