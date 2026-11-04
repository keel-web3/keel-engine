// M16: plays a play build's game N ticks from seed 1 and prints keel_cam_bits at each tick, 0 to N, a line each: what
// bits.mjs prints from the TS build, so the two can be held to the same bits. `bits_host N`.
#define main molten_run_main
#include "game.cpp"
#undef main

int main(int argc, char** argv) {
  using namespace molten_game;
  const long n = argc > 1 ? std::atol(argv[1]) : 600;
  static Game game;
  the_game = &game;
  new_game(game, 1);
  std::printf("0 %s\n", keel_cam_bits());
  for (long t = 1; t <= n; t += 1) {
    one_frame(game, {});
    std::printf("%ld %s\n", t, keel_cam_bits());
  }
  return 0;
}
