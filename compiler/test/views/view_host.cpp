// The suite's stand-in for the desktop host's class views: it plays a `molten build --target cpp --play` build of the views
// game as native/platform/desktop/src/desktop_main.cpp does, with no window, and draws each frame the way the app does for a
// class, through the play build's keel_view_* calls and the host's own editor_view.hpp. Its picture is game.host.hpp's
// canvas, where the app's is the GPU's. Build it in the play build's folder:
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> view_host.cpp
// KEEL_EDITOR_CLASS (or --class C) draws as that class from the start, and KEEL_EDITOR_FRAMES is the frame file. Lines:
//   g N        to tick N, from a fresh start when it's behind
//   d          `tick N` and the digest
//   C NAME     draw as NAME, with the host's line; `C` alone says the class again
//   s W H      the editor's size, for a view drawn at it
//   ? X Y      what's at that pixel of the next frame, as the host answers it, with the host's own pick_call; then that frame
//   P NAME     to a place, as the host goes: start is tick 0, a menu or scene the first tick played so far where it shows
//   f          (stand-in only) draw a frame and write it to the frame file, as the host does each frame
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdio>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

#include "editor_view.hpp"

int main(int argc, char** argv) {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0, frame = 0;
  int editor_w = 1280, editor_h = 720;
  std::string class_said;
  const auto draw_as = [&](const std::string& name) {
    const char* said = "";
    if (keel_view_class(name.c_str(), &said) != 0) class_said = said, std::printf("class %s\n", said);
    else std::printf("Refused the class %s: %s\n", name.c_str(), said);
  };
  std::string first;
  for (int i = 1; i + 1 < argc; i += 1) {
    if (std::strcmp(argv[i], "--class") == 0) first = argv[i + 1];
  }
  if (first.empty() && std::getenv("KEEL_EDITOR_CLASS") != nullptr) first = std::getenv("KEEL_EDITOR_CLASS");
  if (!first.empty()) draw_as(first);
  std::fflush(stdout);
  const char* frames = std::getenv("KEEL_EDITOR_FRAMES");
  const auto restart = [&] {
    game = Game{};
    new_game(game, 1);
    at = 0;
  };
  long long played = 0;  // The stand-in's tape: every tick played so far, with no inputs.
  const auto go_to = [&](long long to) {
    if (to < at) restart();
    while (at < to) one_frame(game, {}), at += 1;
    played = std::max(played, at);
  };
  // One draw of the game into the canvas, as App::draw is one into its texture: with keel_view_begin's census and skip.
  const auto raw = [&](int w, int h, int census, long long from, long long to) {
    keel_view_begin(census, from, to);
    views_canvas::clear(w, h);
    molten_world::draw(game.w);
    return views_canvas::rgba;
  };
  std::vector<std::pair<int, int>> picks;
  const auto draw = [&](int& w, int& h) {
    int depth = 24, colours = 0;
    keel_view_size(&w, &h, &depth, &colours);
    if (w <= 0 || h <= 0) w = editor_w, h = editor_h;
    std::vector<uint8_t> rgba = raw(w, h, picks.empty() ? 0 : 1, 0, 0);
    const long long calls = keel_view_calls();
    for (const auto& [x, y] : picks) {
      std::string thing, why = "nothing the game draws is there";
      if (x < 0 || y < 0 || x >= w || y >= h) {
        why = "it's outside the " + std::to_string(w) + "x" + std::to_string(h) + " picture";
      } else {
        const long long call = keel_editor::pick_call(calls, keel_editor::pixel_at(rgba, w, x, y), [&](long long from, long long to) { return keel_editor::pixel_at(raw(w, h, 0, from, to), w, x, y); });
        thing = keel_view_thing(call);
      }
      std::printf("at %d %d %s\n", x, y, keel_editor::picked(frame + 1, at, w, h, thing, why).c_str());
    }
    picks.clear();
    keel_editor::cut_colours(rgba, depth, colours);
    return rgba;
  };
  restart();
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "g") {
      long long to = 0;
      words >> to;
      go_to(to);
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "C") {
      std::string name;
      words >> name;
      if (!name.empty()) draw_as(name);
      else std::printf("class %s\n", class_said.c_str());
    } else if (kind == "?") {
      int x = 0, y = 0;
      words >> x >> y;
      picks.emplace_back(x, y);
    } else if (kind == "P") {
      std::string name, why;
      std::getline(words >> std::ws, name);
      int place = -1;
      std::string names = "start";
      for (int i = 0; i < keel_place_count(); i += 1) {
        names += std::string(", ") + keel_place_name(i);
        if (name == keel_place_name(i)) place = i;
      }
      if (name != "start" && place < 0) why = "no place called " + name + " is in this build: its places are " + names;
      if (why.empty()) {
        const long long was = at;
        go_to(0);
        if (place >= 0) {
          while (!keel_place_shows(place) && at < played) one_frame(game, {}), at += 1;
          if (!keel_place_shows(place)) why = "it doesn't show in the tape's " + std::to_string(played) + " ticks: play on to it, or open a tape that gets there", go_to(was);
        }
      }
      std::printf("%s\n", why.empty() ? ("Went to the place " + name + " at tick " + std::to_string(at) + ", paused").c_str() : ("Couldn't go to the place " + name + ": " + why).c_str());
    } else if (kind == "s") {
      words >> editor_w >> editor_h;
    } else if (kind == "f" && frames != nullptr) {
      // The frame file as editor_link.hpp writes it: 16 words (frame, width, height, tick, tape length), then BGRA rows.
      int w = 0, h = 0;
      std::vector<uint8_t> rgba = draw(w, h);
      std::vector<uint8_t> out(64 + rgba.size());
      uint32_t head[16] = {uint32_t(++frame), uint32_t(w), uint32_t(h), uint32_t(at), uint32_t(at)};
      std::memcpy(out.data(), head, 64);
      for (std::size_t i = 0; i < rgba.size(); i += 4) out[64 + i] = rgba[i + 2], out[65 + i] = rgba[i + 1], out[66 + i] = rgba[i], out[67 + i] = 255;
      if (FILE* f = std::fopen(frames, "wb")) std::fwrite(out.data(), 1, out.size(), f), std::fclose(f);
    }
    std::fflush(stdout);
  }
  return 0;
}
