// Runs egress/src/core/eg_stamina.c beside the C Molten lowers from examples/stamina.mol, on the host and on the SM83.
// Nothing of Egress is copied: the original is compiled from its own read-only path. Prints or saves a count of differences.
#include "game.c"
#include "eg_stamina.h"

static uint32_t wrong, checked;
static uint16_t lfsr = 0xACE1u;

static uint8_t next_word(void) {
  uint8_t i;
  for (i = 0; i < 8; i += 1) {
    uint8_t bit = (uint8_t)((lfsr ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u);
    lfsr = (uint16_t)((lfsr >> 1) | ((uint16_t)bit << 15));
  }
  return (uint8_t)lfsr;
}

static void sweep(uint16_t steps, uint8_t top_move, uint8_t level_step) {
  uint16_t move, evade, level, weapon, n;
  eg_stamina s;
  for (move = 0; move < top_move; move += 1) {
    for (evade = 0; evade < 4; evade += 1) {
      for (level = 0; level < 256; level += level_step) {
        for (weapon = 0; weapon < 8; weapon += 1) {
          checked += 1;
          if (eg_stamina_cost((uint8_t)move, (uint8_t)evade, (uint8_t)level, (uint8_t)weapon) != stamina_cost((uint8_t)move, (uint8_t)evade, (uint8_t)level, (uint8_t)weapon)) wrong += 1;
        }
      }
    }
  }
  eg_stamina_begin(&s, 3);
  molten_begin();
  for (n = 0; n < steps; n += 1) {
    uint8_t pad = next_word();
    if (n & 16) pad = (uint8_t)(pad & 0x3F);  // Stretches with no spending, so the wait runs out and it refills.
    input_pad = pad;
    molten_step();
    if (pad & 0x40) eg_stamina_spend(&s, eg_stamina_cost((uint8_t)(pad & 15), (uint8_t)((pad >> 4) & 3), (uint8_t)((pad >> 1) & 3), (uint8_t)((pad >> 3) & 7)));
    eg_stamina_tick(&s, (uint8_t)(pad >> 7));
    checked += 1;
    if (s.value != t_Stamina[0].value || s.cap != t_Stamina[0].cap || s.wait != t_Stamina[0].wait || s.pulse != t_Stamina[0].pulse) wrong += 1;
  }
}

#ifdef __SDCC
void main(void) {
  volatile uint8_t* h = (volatile uint8_t*)0xA000;
  cpu_fast();
  ENABLE_RAM;
  SWITCH_RAM(0);
  sweep(6000, 16, 85);
  h[4] = (uint8_t)wrong;
  h[5] = (uint8_t)(wrong >> 8);
  h[6] = (uint8_t)checked;
  h[7] = (uint8_t)(checked >> 8);
  h[8] = (uint8_t)(checked >> 16);
  h[0] = 'D';
  h[1] = 'O';
  h[2] = 'N';
  h[3] = 'E';
  for (;;) {}
}
#else
#include <stdio.h>
int main(void) {
  sweep(60000, 40, 1);
  printf("{\"checked\":%u,\"wrong\":%u}\n", (unsigned)checked, (unsigned)wrong);
  return wrong == 0 ? 0 : 1;
}
#endif
