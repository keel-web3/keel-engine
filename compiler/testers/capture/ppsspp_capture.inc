// Capture hook for PPSSPP v1.20.4's headless software renderer.
// This file is compiled only into the opt-in tester, never the installed player.
#include <fstream>
#include <sstream>
#include "Core/HLE/sceCtrl.h"
#include "GPU/Common/GPUDebugInterface.h"

struct KeelPspCapture {
  std::string dir;
  std::vector<unsigned> frames;
  size_t next = 0;
  unsigned frame = 0;
  FILE *pads = nullptr;
  bool enabled = false;

  bool start() {
    const char *output = getenv("KEEL_PSP_OUT"), *ticks = getenv("KEEL_PSP_FRAMES");
    if (!output || !ticks) return false;
    enabled = true; dir = output;
    std::istringstream stream(ticks); std::string part;
    while (std::getline(stream, part, ',')) {
      char *end = nullptr; unsigned long value = strtoul(part.c_str(), &end, 10);
      if (part.empty() || !end || *end || value > 1000000 || (!frames.empty() && value <= frames.back())) return false;
      frames.push_back((unsigned)value);
    }
    if (frames.empty() || frames.size() > 1000) return false;
    const char *padFile = getenv("KEEL_PSP_PADS");
    if (padFile && *padFile) { pads = fopen(padFile, "rb"); if (!pads) return false; }
    return setPad();
  }
  bool setPad() {
    if (!pads) return true;
    unsigned char b[4];
    if (fread(b, 1, 4, pads) != 4) return false;
    u32 mask = u32(b[0]) | u32(b[1]) << 8 | u32(b[2]) << 16 | u32(b[3]) << 24;
    __CtrlUpdateButtons(mask, ~mask);
    return true;
  }
  bool ready() {
    GPUDebugBuffer buffer;
    return gpuDebug && gpuDebug->GetCurrentFramebuffer(buffer, GPU_DBG_FRAMEBUF_DISPLAY);
  }
  bool capture() {
    if (next >= frames.size() || frame != frames[next]) return true;
    GPUDebugBuffer buffer;
    if (!gpuDebug || !gpuDebug->GetCurrentFramebuffer(buffer, GPU_DBG_FRAMEBUF_DISPLAY)) {
      fprintf(stderr, "keel-psp: display framebuffer unavailable at frame %u\n", frame); return false;
    }
    // The existing comparer supplies bottom-first BGRA rows; write top-first RGB.
    auto pixels = TranslateDebugBufferToCompare(&buffer, 480, 272);
    if (pixels.size() != 480 * 272) return false;
    std::string path = dir + "/frame-" + std::to_string(frame) + ".ppm";
    FILE *f = fopen(path.c_str(), "wb"); if (!f) return false;
    bool ok = fprintf(f, "P6\n480 272\n255\n") > 0;
    for (int y = 271; y >= 0; --y) for (int x = 0; x < 480; ++x) {
      u32 c = pixels[size_t(y) * 480 + x]; unsigned char rgb[3] = {u8(c >> 16), u8(c >> 8), u8(c)};
      if (fwrite(rgb, 1, 3, f) != 3) ok = false;
    }
    if (fclose(f)) ok = false;
    ++next;
    return ok;
  }
  ~KeelPspCapture() { if (pads) fclose(pads); }
};
