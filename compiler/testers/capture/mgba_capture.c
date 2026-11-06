/* Opt-in frame capture on the pinned mGBA core. Tick 0 is the first completed video frame. */
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frame.h"

static void quiet(struct mLogger *logger, int category, enum mLogLevel level, const char *format, va_list args) {
  (void)logger; (void)category; (void)level; (void)format; (void)args;
}
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "--keel-capture-version")) { puts("keel-mgba-capture@2"); return 0; }
  if (argc < 5) return fprintf(stderr, "usage: mgba_capture ROM DIR PADS|- TICK...\n"), 2;
  static struct mLogger logger = {.log = quiet};
  mLogSetDefaultLogger(&logger);
  struct mCore *core = mCoreFind(argv[1]);
  if (!core || !core->init(core)) return fprintf(stderr, "mGBA could not initialize ROM\n"), 2;
  mCoreInitConfig(core, NULL);
  unsigned w, h; core->desiredVideoDimensions(core, &w, &h);
  color_t *video = calloc((size_t)w * h, sizeof *video);
  unsigned char *rgb = malloc((size_t)w * h * 3);
  if (!video || !rgb || !mCoreLoadFile(core, argv[1])) return fprintf(stderr, "mGBA could not load ROM\n"), 2;
  core->setVideoBuffer(core, video, w);
  core->reset(core);
  FILE *pads = strcmp(argv[3], "-") ? fopen(argv[3], "rb") : NULL;
  if (strcmp(argv[3], "-") && !pads) return fprintf(stderr, "could not open controller tape\n"), 2;
  unsigned frame = 0;
  for (int i = 4; i < argc; ++i) {
    unsigned wanted = (unsigned)strtoul(argv[i], NULL, 10);
    while (frame <= wanted) {
      if (pads) {
        int lo = fgetc(pads), hi = fgetc(pads);
        if (lo == EOF || hi == EOF) return fprintf(stderr, "controller tape ended before requested frame\n"), 2;
        core->setKeys(core, (unsigned)lo | (unsigned)hi << 8);
      }
      core->runFrame(core); ++frame;
    }
    for (unsigned p = 0; p < w * h; ++p) { unsigned c = video[p]; rgb[p*3] = c; rgb[p*3+1] = c >> 8; rgb[p*3+2] = c >> 16; }
    if (!write_frame(argv[2], wanted, w, h, rgb)) return fprintf(stderr, "mGBA could not write frame\n"), 2;
  }
  if (pads) fclose(pads);
  core->deinit(core); free(video); free(rgb);
  return 0;
}
