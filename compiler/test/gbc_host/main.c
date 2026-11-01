// Plays a cut's replay on the host. Usage: run OUT.sav
#include "game.c"
#include "replay.h"

int main(int argc, char** argv) {
  (void)argc;
  uint16_t frame = 0, count = 0, i = 0;
  molten_begin();
  while (frame < MOLTEN_FRAMES) {
    while (i < MOLTEN_INPUTS && replay_frames[i] == frame) {
      input_pad = replay_values[i];
      i += 1;
    }
    molten_step();
    molten_draw();
    frame += 1;
    if ((frame & (MOLTEN_STRIDE - 1)) == 0) {
      molten_checkpoint();
      count += 1;
    }
  }
  uint16_t size = count == 0 ? 0 : (uint16_t)((saved_at - 32) / count);
  memcpy(saved, "MOLT", 4);
  memcpy(saved + 4, &frame, 2);
  memcpy(saved + 6, &size, 2);
  memcpy(saved + 8, &count, 2);
  saved[14] = overflowed;
  FILE* f = fopen(argv[1], "wb");
  fwrite(saved, 1, sizeof(saved), f);
  fclose(f);
  return 0;
}
