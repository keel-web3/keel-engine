// Save and load through a real host: `run` plays and keeps, `load` starts again from what's kept. Compile beside what MOLTEN_RUN_SOURCE writes.
#define main run_main
#include "game.cpp"
#undef main
#ifdef __EMSCRIPTEN__
#include <emscripten/bind.h>
#endif

using namespace molten_game;
static Game g;

// Prints coins, ticks, then whether a store gave a good save.
static int play(const char* mode, const std::string& where) {
  the_game = &g;
  new_game(g, 1);
  HostStore store(where);
  Keeper keeper{&store};
  bool loaded = keeper.restore(g);
  if (std::string(mode) == "run") for (int i = 0; i < 25; i += 1) one_frame(g, {});
  else one_frame(g, {});
  keeper.keep(g);
  const auto& t = g.w.test_keep_games;
  std::printf("%d %d %d\n", t.purse[0].coins, t.ticks[0], loaded ? 1 : 0);
  return 0;
}

#ifdef __EMSCRIPTEN__
int main() { return play("run", "t/"); }
#else
int main(int argc, char** argv) { return argc == 3 ? play(argv[1], argv[2]) : 2; }
#endif
