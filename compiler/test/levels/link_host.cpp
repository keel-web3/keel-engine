// The suite's stand-in for the desktop host with a level: it plays a `molten build --target cpp --play` build of a game
// with a `level` line as native/platform/desktop/src/desktop_main.cpp does, with no window, and takes its lines on stdin.
// Build it in the play build's folder: clang++ -std=c++20 -ffp-contract=off -I. link_host.cpp
//   level FILE  keel_level with the file's text, and its line, as the host prints it
//   g N         to tick N: a fresh start first when a level is waiting or N is behind, as the host's go_to does
//   d           `tick N` and the game's digest there
// Every tick is one with no input, as a fresh Play is until a key goes down.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <fstream>
#include <iostream>
#include <sstream>

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0;
  bool retune = false;
  new_game(game, 1);
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "level") {
      std::string path;
      std::getline(words >> std::ws, path);
      std::ifstream in(path, std::ios::binary);
      std::stringstream text;
      text << in.rdbuf();
      const char* said = "";
      if (!in) {
        std::printf("Refused the level: couldn't read %s\n", path.c_str());
      } else {
        if (keel_level(text.str().c_str(), &said) != 0) retune = true;
        std::printf("%s\n", said);
      }
    } else if (kind == "g") {
      long long to = 0;
      words >> to;
      if (to < at || retune) {
        retune = false;
        game = Game{};
        new_game(game, 1);
        at = 0;
      }
      for (; at < to; at += 1) one_frame(game, {});
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    }
    std::fflush(stdout);
  }
  return 0;
}
