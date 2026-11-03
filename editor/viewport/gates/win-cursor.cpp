// The E3 cursor gate on Windows: sweeps the real pointer across the panel and viewport join, and lists every cursor image shown and where. [private]
//   win-cursor <x0> <x1> <y>   (screen pixels)
// Chromium makes a new handle for the same image, so images are compared, not handles. The system arrow here would be a flicker.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <vector>
struct Seen { int samples = 0, width = 0, lo = 1 << 30, hi = -(1 << 30); bool arrow = false; };
static unsigned long long imageOf(HCURSOR h, int* width) {
  ICONINFO ii{};
  if (!GetIconInfo(h, &ii)) return 0;
  unsigned long long sum = 14695981039346656037ull;
  for (HBITMAP b : {ii.hbmColor, ii.hbmMask}) {
    BITMAP bm{};
    if (!b || !GetObject(b, sizeof bm, &bm)) continue;
    *width = bm.bmWidth;
    std::vector<unsigned char> px((size_t)bm.bmWidthBytes * bm.bmHeight);
    GetBitmapBits(b, (LONG)px.size(), px.data());
    for (auto c : px) sum = (sum ^ c) * 1099511628211ull;
    DeleteObject(b);
  }
  return sum;
}
int main(int, char** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const int x0 = atoi(argv[1]), x1 = atoi(argv[2]), y = atoi(argv[3]);
  POINT back; GetCursorPos(&back);
  int w = 0;
  const unsigned long long arrow = imageOf(LoadCursor(nullptr, IDC_ARROW), &w);
  std::map<unsigned long long, Seen> seen;
  int changes = 0;
  unsigned long long last = 0;
  for (int pass = 0; pass < 40; pass++) for (int i = 0; i <= 60; i++) {
    const int at = x0 + (x1 - x0) * (pass % 2 ? i : 60 - i) / 60;
    SetCursorPos(at, y);
    Sleep(4);
    CURSORINFO c{sizeof c};
    GetCursorInfo(&c);
    int width = 0;
    const unsigned long long id = imageOf(c.hCursor, &width);
    Seen& s = seen[id];
    s.samples++; s.width = width; s.lo = std::min(s.lo, at); s.hi = std::max(s.hi, at); s.arrow = id == arrow;
    if (last && id != last) changes++;
    last = id;
  }
  SetCursorPos(back.x, back.y);
  printf("{\"changes\":%d,\"cursors\":[", changes);
  int n = 0;
  for (auto& [id, s] : seen) printf("%s{\"samples\":%d,\"width\":%d,\"from\":%d,\"to\":%d,\"arrow\":%s}", n++ ? "," : "", s.samples, s.width, s.lo - x0, s.hi - x0, s.arrow ? "true" : "false");
  puts("]}");
  return 0;
}
