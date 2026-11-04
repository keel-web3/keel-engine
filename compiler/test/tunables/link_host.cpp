// The suite's stand-in for the desktop host inside the editor: it plays a `molten build --target cpp --play` build as
// native/platform/desktop/src/desktop_main.cpp does, with no window, and takes the same lines on stdin. Build it in the
// play build's folder: clang++ -std=c++20 -ffp-contract=off -I. link_host.cpp
//   v NAME VALUE  keel_tune, and its line, as the host prints it
//   g N           to tick N: a fresh start first when a tuning is waiting or N is behind, as the host's go_to does
//   d             `tick N` and the game's digest there
//   w             the lines a tape saved now ends with: v, source and proof
// Every tick is one with no input, as a fresh Play is until a key goes down.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <iostream>
#include <sstream>

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0;
  bool retune = false;
  std::string played;
  const auto restart = [&] {
    keel_tune_apply();
    played = keel_tunings();
    retune = false;
    game = Game{};  // A fresh app's game, as plain.app.cpp makes one.
    new_game(game, 1);
    at = 0;
  };
  new_game(game, 1);
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "v") {
      std::string name, value;
      words >> name >> value;
      const char* said = "";
      if (keel_tune(name.c_str(), value.c_str(), &said) != 0) retune = true;
      std::printf("%s\n", said);
    } else if (kind == "g") {
      long long to = 0;
      words >> to;
      if (to < at || retune) restart();
      for (; at < to; at += 1) one_frame(game, {});
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "w") {
      std::istringstream tunings(played);
      for (std::string t; std::getline(tunings, t);) std::printf("v %s\n", t.c_str());
      std::printf("source %s\n", keel_tune_source());
      if (!played.empty()) std::printf("proof false\n");
    }
    std::fflush(stdout);
  }
  return 0;
}
