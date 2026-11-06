#include <gba.h>
int main(void) {
  REG_DISPCNT = MODE_3 | BG2_ON;
  volatile unsigned short *pixels = (volatile unsigned short *)0x06000000;
  for (int y = 0; y < 160; ++y) for (int x = 0; x < 240; ++x) pixels[y * 240 + x] = RGB5(x / 8, y / 6, (x + y) / 13);
  while (1) { while (REG_VCOUNT >= 160) {} while (REG_VCOUNT < 160) {} pixels[80 * 240 + 120] = (REG_KEYINPUT & 1) ? RGB5(31,0,0) : RGB5(0,31,0); }
}
