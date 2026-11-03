// Gate 4 on Windows: posts a click to the viewport window, reads the desktop as the display gets it. [private]
//   win-latency <clicks>
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>
static HWND found;
static BOOL CALLBACK look(HWND h, LPARAM) {
  wchar_t c[64];
  GetClassNameW(h, c, 64);
  if (!wcscmp(c, L"KeelViewport")) { found = h; return FALSE; }
  EnumChildWindows(h, look, 0);
  return !found;
}
using clk = std::chrono::steady_clock;
int main(int, char** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED); // a sleeping display gives no frames to read
  mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
  mouse_event(MOUSEEVENTF_MOVE, (DWORD)-1, 0, 0, 0);
  Sleep(1500);
  EnumWindows(look, 0);
  if (!found) { puts("{\"error\":\"no viewport window\"}"); return 2; }
  HWND top = GetAncestor(found, GA_ROOT);
  SetWindowPos(top, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  Sleep(300);
  RECT r; GetClientRect(found, &r);
  POINT p{r.right / 2, 6};
  ClientToScreen(found, &p);
  HMONITOR mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);

  IDXGIFactory1* fac; CreateDXGIFactory1(IID_PPV_ARGS(&fac));
  IDXGIAdapter1* ad; IDXGIOutput* out = nullptr; IDXGIAdapter1* useAd = nullptr; IDXGIOutput* useOut = nullptr;
  DXGI_OUTPUT_DESC od{};
  for (UINT a = 0; fac->EnumAdapters1(a, &ad) == S_OK && !useOut; a++)
    for (UINT o = 0; ad->EnumOutputs(o, &out) == S_OK; o++) {
      out->GetDesc(&od);
      if (od.Monitor == mon) { useAd = ad; useOut = out; break; }
    }
  if (!useOut) { puts("{\"error\":\"no output\"}"); return 3; }
  ID3D11Device* dev; ID3D11DeviceContext* ctx;
  D3D11CreateDevice(useAd, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
  IDXGIOutput1* o1; useOut->QueryInterface(IID_PPV_ARGS(&o1));
  IDXGIOutputDuplication* dup = nullptr;
  HRESULT hr = o1->DuplicateOutput(dev, &dup);
  if (FAILED(hr)) { printf("{\"error\":\"duplicate %08lx\"}\n", (unsigned long)hr); return 4; }
  D3D11_TEXTURE2D_DESC td{};
  td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ID3D11Texture2D* one; dev->CreateTexture2D(&td, nullptr, &one);
  int px = p.x - od.DesktopCoordinates.left, py = p.y - od.DesktopCoordinates.top;

  std::atomic<int> changes{0}, frames{0}, lastRgb{0};
  std::atomic<long long> at{0};
  std::atomic<bool> stop{false};
  std::atomic<long> lastHr{0};
  std::thread reader([&] {
    int last = -1;
    while (!stop) {
      DXGI_OUTDUPL_FRAME_INFO fi; IDXGIResource* res = nullptr;
      HRESULT got = dup->AcquireNextFrame(20, &fi, &res);
      lastHr = (long)got;
      if (got != S_OK) continue;
      auto now = clk::now();
      ID3D11Texture2D* tex; res->QueryInterface(IID_PPV_ARGS(&tex));
      D3D11_BOX b{(UINT)px, (UINT)py, 0, (UINT)px + 1, (UINT)py + 1, 1};
      ctx->CopySubresourceRegion(one, 0, 0, 0, 0, tex, 0, &b);
      D3D11_MAPPED_SUBRESOURCE m;
      ctx->Map(one, 0, D3D11_MAP_READ, 0, &m);
      auto* c = (const unsigned char*)m.pData;
      int bright = c[0] + c[1] + c[2] > 382;
      lastRgb = c[0] << 16 | c[1] << 8 | c[2]; frames++;
      ctx->Unmap(one, 0);
      tex->Release(); res->Release(); dup->ReleaseFrame();
      if (last >= 0 && bright != last) { at = now.time_since_epoch().count(); changes++; }
      last = bright;
    }
  });
  Sleep(300);
  std::vector<double> ms;
  int n = atoi(argv[1]);
  for (int i = 0; i < n; i++) {
    int before = changes;
    auto t0 = clk::now();
    // wParam carries the send time, so the viewport can time click to Present when nothing can read the screen.
    LARGE_INTEGER qpc; QueryPerformanceCounter(&qpc);
    PostMessageW(found, WM_LBUTTONDOWN, (WPARAM)qpc.QuadPart, MAKELPARAM(r.right / 2, 6));
    while (changes == before && clk::now() - t0 < std::chrono::milliseconds(300)) Sleep(1);
    if (changes != before) ms.push_back(std::chrono::duration<double, std::milli>(clk::duration(at.load()) - t0.time_since_epoch()).count());
    Sleep(120 + rand() % 100);
  }
  stop = true; reader.join();
  SetWindowPos(top, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  std::sort(ms.begin(), ms.end());
  auto q = [&](double f) { return ms.empty() ? 0 : ms[std::min(ms.size() - 1, size_t(ms.size() * f))]; };
  printf("{\"clicks\":%d,\"seen\":%zu,\"frames\":%d,\"last_rgb\":%d,\"hr\":\"%08lx\",\"px\":[%d,%d],\"out\":[%ld,%ld,%ld,%ld],\"p50\":%.2f,\"p95\":%.2f,\"max\":%.2f}\n", n, ms.size(), frames.load(), lastRgb.load(), (unsigned long)lastHr.load(), px, py, od.DesktopCoordinates.left, od.DesktopCoordinates.top, od.DesktopCoordinates.right, od.DesktopCoordinates.bottom, q(.5), q(.95), ms.empty() ? 0 : ms.back());
}
