// molten-save@1 text from C++: `text.cpp N` plays N frames and prints the save; `text.cpp load FILE` loads FILE into a new game
// and prints the save it makes again, or `refused`. Compile beside what MOLTEN_RUN_SOURCE writes.
#define main run_main
#include "game.cpp"
#undef main

using namespace molten_game;
static Game g;

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  the_game = &g;
  new_game(g, 1);
  if (std::string(argv[1]) == "load" && argc == 3) {
    std::ifstream in(argv[2], std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    if (!load_text(g, buffer.str())) { std::puts("refused"); return 0; }
  } else {
    for (int i = 0, n = std::atoi(argv[1]); i < n; i += 1) one_frame(g, {});
  }
  std::fwrite(save_text(g).data(), 1, save_text(g).size(), stdout);
  std::puts("");
  return 0;
}
