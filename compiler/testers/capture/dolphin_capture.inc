// Opt-in Dolphin software XFB capture; included only in the isolated capture binary.
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>
#include "Core/HW/Memmap.h"
#include "VideoCommon/AsyncRequests.h"

static unsigned keel_dolphin_field = 0;
u16 KeelDolphinButtons()
{
  static FILE* pads = nullptr;
  static bool opened = false;
  if (!opened) { opened = true; const char* name = std::getenv("KEEL_DOLPHIN_PADS"); if (name) pads = std::fopen(name, "rb"); }
  if (!pads) return 0;
  unsigned char b[2];
  if (std::fseek(pads, long(keel_dolphin_field) * 2, SEEK_SET) || std::fread(b, 1, 2, pads) != 2) std::_Exit(2);
  return u16(b[0]) | (u16(b[1]) << 8);
}

static void KeelCaptureXfb(Core::System& system, u32 addr, u32 width, u32 stride, u32 height)
{
  static unsigned field = 0;
  static size_t next = 0;
  static std::vector<unsigned> wanted;
  static bool initialized = false;
  if (!initialized) {
    initialized = true;
    const char* model = std::getenv("KEEL_DOLPHIN_MODEL");
    if (!model || (std::string(model) != "wii" && std::string(model) != "gamecube") ||
        (std::string(model) == "wii") != system.IsWii()) {
      std::fprintf(stderr, "dolphin target does not match detected ROM system\n"); std::_Exit(2);
    }
    const char* s = std::getenv("KEEL_DOLPHIN_FRAMES");
    if (!s || !std::getenv("KEEL_DOLPHIN_OUT")) std::_Exit(2);
    std::istringstream in(s); std::string part;
    while (std::getline(in, part, ',')) {
      char* end; unsigned long n = std::strtoul(part.c_str(), &end, 10);
      if (part.empty() || *end || n > 1000000 || (!wanted.empty() && n <= wanted.back())) std::_Exit(2);
      wanted.push_back(static_cast<unsigned>(n));
    }
    if (wanted.empty() || wanted.size() > 1000) std::_Exit(2);
  }
  if (!addr || !width || (width & 1) || width > 2048 || !height || height > 2048 || stride < width * 2 || stride > 8192) return;
  auto* data = system.GetMemory().GetPointerForRange(addr, size_t(stride) * height);
  if (!data) return;
  if (field == wanted[next]) {
    AsyncRequests::GetInstance()->WaitForEmptyQueue();
    std::string name = std::string(std::getenv("KEEL_DOLPHIN_OUT")) + "/frame-" + std::to_string(field) + ".ppm";
    FILE* f = std::fopen(name.c_str(), "wb");
    if (!f || std::fprintf(f, "P6\n%u %u\n255\n", width, height) < 0) std::_Exit(2);
    auto clip = [](int n) -> unsigned char { return n < 0 ? 0 : n > 255 ? 255 : n; };
    for (u32 y = 0; y < height; y++) for (u32 x = 0; x < width; x += 2) {
      const u8* p = data + size_t(y) * stride + 2 * x;
      int cb = int(p[1]) - 128, cr = int(p[3]) - 128;
      for (int l : {int(p[0]), int(p[2])}) {
        int c = l - 16; unsigned char rgb[] = {clip((298*c+409*cr+128)>>8), clip((298*c-100*cb-208*cr+128)>>8), clip((298*c+516*cb+128)>>8)};
        if (std::fwrite(rgb, 1, 3, f) != 3) std::_Exit(2);
      }
    }
    if (std::fclose(f)) std::_Exit(2);
    if (++next == wanted.size()) std::_Exit(0);
  }
  ++field;
  keel_dolphin_field = field;
}
