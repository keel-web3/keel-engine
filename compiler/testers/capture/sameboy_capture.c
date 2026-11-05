/* Opt-in frame capture on the pinned SameBoy core. Tick 0 is the first completed video frame. */
#define GB_INTERNAL
#include <Core/gb.h>
#include <Core/random.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frame.h"

static GB_gameboy_t gb;
static uint32_t pixels[160 * 144];
static unsigned char rgb[160 * 144 * 3];
static unsigned frame, next, count;
static unsigned *wanted;
static const char *dir;
static int failed, pending, deselected = 1;
static unsigned char *pads;
static size_t pad_count, pad_at;
static uint32_t color(GB_gameboy_t *g, uint8_t r, uint8_t b, uint8_t c) { (void)g; return 0xff000000u | (uint32_t)r << 16 | (uint32_t)b << 8 | c; }
static void quiet(GB_gameboy_t *g, const char *s, GB_log_attributes_t a) { (void)g; (void)s; (void)a; }
static bool joyp_written(GB_gameboy_t *g, uint16_t addr, uint8_t data) {
  if (addr != 0xff00) return true;
  int selects = (data & 0x30) != 0x30;
  if (selects && deselected && g->boot_rom_finished) pending = 1;
  deselected = !selects;
  return true;
}
static void vblank(GB_gameboy_t *g, GB_vblank_type_t type) {
  (void)g; (void)type;
  if (next < count && frame == wanted[next]) {
    for (unsigned p = 0; p < 160 * 144; ++p) { uint32_t c = pixels[p]; rgb[p*3] = c >> 16; rgb[p*3+1] = c >> 8; rgb[p*3+2] = c; }
    if (!write_frame(dir, frame, 160, 144, rgb)) failed = 1;
    ++next;
  }
  ++frame;
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--keel-capture-version")) { puts("keel-sameboy-capture@1"); return 0; }
  if (argc < 7) return fprintf(stderr, "usage: sameboy_capture gb|gbc ROM BOOT DIR PADS|- TICK...\n"), 2;
  int cgb = !strcmp(argv[1], "gbc");
  if (!cgb && strcmp(argv[1], "gb")) return fprintf(stderr, "unknown model\n"), 2;
  dir = argv[4]; count = (unsigned)argc - 6; wanted = calloc(count, sizeof *wanted);
  if (!wanted) return 2;
  for (unsigned i = 0; i < count; ++i) wanted[i] = (unsigned)strtoul(argv[6+i], NULL, 10);
  if (strcmp(argv[5], "-")) {
    FILE *file = fopen(argv[5], "rb");
    if (!file || fseek(file, 0, SEEK_END) || (pad_count = (size_t)ftell(file)) > 1000000 || fseek(file, 0, SEEK_SET)) return fprintf(stderr, "invalid pad tape\n"), 2;
    pads = malloc(pad_count ? pad_count : 1);
    if (!pads || fread(pads, 1, pad_count, file) != pad_count || fclose(file)) return fprintf(stderr, "could not read pad tape\n"), 2;
  }
  GB_random_set_enabled(false);
  GB_init(&gb, cgb ? GB_MODEL_CGB_E : GB_MODEL_DMG_B);
  GB_set_pixels_output(&gb, pixels); GB_set_rgb_encode_callback(&gb, color); GB_set_vblank_callback(&gb, vblank); GB_set_log_callback(&gb, quiet);
  GB_set_write_memory_callback(&gb, joyp_written);
  GB_set_color_correction_mode(&gb, GB_COLOR_CORRECTION_MODERN_BALANCED); GB_set_rtc_mode(&gb, GB_RTC_MODE_ACCURATE); GB_set_emulate_joypad_bouncing(&gb, false);
  if (GB_load_boot_rom(&gb, argv[3]) || GB_load_rom(&gb, argv[2])) return fprintf(stderr, "SameBoy could not load ROM or boot ROM\n"), 2;
  while (next < count && !failed) {
    if (pending) {
      if (pads && pad_at >= pad_count) { fprintf(stderr, "pad tape ended before requested video frame\n"); failed = 1; break; }
      unsigned char pad = pads ? pads[pad_at++] : 0;
      for (int b = 0; b < GB_KEY_MAX; ++b) GB_set_key_state(&gb, (GB_key_t)b, (pad >> b) & 1);
      pending = 0;
    }
    GB_run(&gb);
  }
  GB_free(&gb); free(wanted); free(pads);
  return failed ? 2 : 0;
}
