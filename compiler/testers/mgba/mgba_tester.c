/* A headless mGBA: the emulator's own core, with no window, no pad and no BIOS file. It plays a ROM for N frames, then
 * writes the cartridge's save memory and the last picture, as sameboy_tester does for the Game Boy.
 * Usage: mgba_tester ROM OUT_BASE FRAMES. Writes OUT_BASE.sav and OUT_BASE.ppm. */
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba-util/vfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void quiet(struct mLogger* logger, int category, enum mLogLevel level, const char* format, va_list args) {
  (void) logger, (void) category, (void) level, (void) format, (void) args;
}

int main(int argc, char** argv) {
  if (argc != 4) {
    fprintf(stderr, "usage: mgba_tester ROM OUT_BASE FRAMES\n");
    return 2;
  }
  static struct mLogger logger = {.log = quiet};
  mLogSetDefaultLogger(&logger);
  struct mCore* core = mCoreFind(argv[1]);
  if (!core || !core->init(core)) {
    fprintf(stderr, "no core takes %s\n", argv[1]);
    return 2;
  }
  mCoreInitConfig(core, NULL);
  unsigned width, height;
  core->desiredVideoDimensions(core, &width, &height);
  color_t* video = malloc(sizeof(color_t) * width * height);
  core->setVideoBuffer(core, video, width);
  if (!mCoreLoadFile(core, argv[1])) {
    fprintf(stderr, "couldn't load %s\n", argv[1]);
    return 2;
  }
  char path[1024];
  snprintf(path, sizeof(path), "%s.work", argv[2]);
  struct VFile* save = VFileOpen(path, O_CREAT | O_RDWR | O_TRUNC);
  core->loadSave(core, save);
  core->reset(core);
  int frames = atoi(argv[3]);
  for (int i = 0; i < frames; ++i) core->runFrame(core);
  snprintf(path, sizeof(path), "%s.ppm", argv[2]);
  FILE* picture = fopen(path, "wb");
  fprintf(picture, "P6\n%u %u\n255\n", width, height);
  for (unsigned i = 0; i < width * height; ++i) {
    uint32_t c = video[i];
    unsigned char rgb[3] = {c, c >> 8, c >> 16};
    fwrite(rgb, 1, 3, picture);
  }
  fclose(picture);
  void* data = NULL;
  size_t size = core->savedataClone(core, &data);
  snprintf(path, sizeof(path), "%s.sav", argv[2]);
  FILE* out = fopen(path, "wb");
  fwrite(data, 1, size, out);
  fclose(out);
  snprintf(path, sizeof(path), "%s.work", argv[2]);
  remove(path);
  return 0;
}
