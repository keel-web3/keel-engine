#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int write_frame(const char *dir, unsigned frame, unsigned w, unsigned h, const unsigned char *rgb) {
  size_t n = strlen(dir) + 64;
  char *name = malloc(n);
  if (!name) return 0;
  snprintf(name, n, "%s/frame-%u.ppm", dir, frame);
  FILE *f = fopen(name, "wb");
  free(name);
  if (!f) return 0;
  int ok = fprintf(f, "P6\n%u %u\n255\n", w, h) > 0 && fwrite(rgb, 3, (size_t)w * h, f) == (size_t)w * h;
  if (fclose(f)) ok = 0;
  return ok;
}
