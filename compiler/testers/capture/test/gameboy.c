#include <gb/gb.h>
#include <stdint.h>
#include <gb/cgb.h>
static const uint16_t palette[] = {RGB8(255,255,255), RGB8(160,160,160), RGB8(80,80,80), RGB8(0,0,0)};
static const unsigned char tiles[] = {0,0,0,0,0,0,0,0,255,255,255,255,255,255,255,255};
void main(void) {
  if (_cpu == CGB_TYPE) set_bkg_palette(0, 1, palette);
  set_bkg_data(0, 1, tiles);
  for (uint8_t y = 0; y < 18; y++) for (uint8_t x = 0; x < 20; x++) set_bkg_tile_xy(x, y, 0);
  SHOW_BKG; DISPLAY_ON;
  while (1) { wait_vbl_done(); SCX_REG++; if (joypad() & J_A) SCY_REG++; }
}
