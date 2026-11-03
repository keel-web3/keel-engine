// The E3 tear gate on Windows: reads the desktop as the display gets it, looking for a torn picture or a hole beside it. [private]
//   win-tear <pid, unused> <title, unused> <seconds>
// The viewport draws a green edge in probe mode. In one frame that edge must sit at one x on every row.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>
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
  SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
  mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
  mouse_event(MOUSEEVENTF_MOVE, (DWORD)-1, 0, 0, 0);
  Sleep(1500);
  EnumWindows(look, 0);
  if (!found) { puts("{\"error\":\"no viewport window\"}"); return 2; }
  HWND top = GetAncestor(found, GA_ROOT);
  HMONITOR mon = MonitorFromWindow(top, MONITOR_DEFAULTTONEAREST);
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
  const int W = od.DesktopCoordinates.right - od.DesktopCoordinates.left, H = od.DesktopCoordinates.bottom - od.DesktopCoordinates.top;
  D3D11_TEXTURE2D_DESC td{};
  td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ID3D11Texture2D* copy; dev->CreateTexture2D(&td, nullptr, &copy);
  puts("recording"); fflush(stdout);
  int frames = 0, read = 0, torn = 0, holes = 0, worst = 0;
  std::set<int> edges;
  const auto end = clk::now() + std::chrono::milliseconds((int)(atof(argv[3]) * 1000));
  while (clk::now() < end) {
    DXGI_OUTDUPL_FRAME_INFO fi; IDXGIResource* res = nullptr;
    if (dup->AcquireNextFrame(20, &fi, &res) != S_OK) continue;
    frames++;
    RECT r; GetWindowRect(top, &r);
    const int x0 = std::max(0L, r.left - od.DesktopCoordinates.left), x1 = std::min((long)W, r.right - od.DesktopCoordinates.left);
    const int y0 = std::max(0L, r.top - od.DesktopCoordinates.top), y1 = std::min((long)H, r.bottom - od.DesktopCoordinates.top);
    ID3D11Texture2D* tex; res->QueryInterface(IID_PPV_ARGS(&tex));
    D3D11_BOX b{(UINT)x0, (UINT)y0, 0, (UINT)x1, (UINT)y1, 1};
    ctx->CopySubresourceRegion(copy, 0, x0, y0, 0, tex, 0, &b);
    tex->Release(); res->Release(); dup->ReleaseFrame();
    D3D11_MAPPED_SUBRESOURCE m;
    if (ctx->Map(copy, 0, D3D11_MAP_READ, 0, &m) != S_OK) continue;
    std::vector<int> rights;
    bool hole = false;
    for (int y = y0; y < y1; y += 12) {
      auto* row = (const unsigned char*)m.pData + (size_t)y * m.RowPitch;
      int left = -1, right = -1;
      for (int x = x0; x < x1; x++) {
        const unsigned char* c = row + x * 4;
        if (c[0] < 70 && c[1] > 190 && c[2] < 70) { if (left < 0) left = x; right = x; }
      }
      if (left < 0 || right - left < 40) continue;
      rights.push_back(right);
      if (right + 3 < x1) {
        const unsigned char* c = row + (right + 3) * 4;
        if ((c[0] == 16 && c[1] == 13 && c[2] == 12) || (c[0] == 0 && c[1] == 0 && c[2] == 0)) hole = true;
      }
    }
    ctx->Unmap(copy, 0);
    if (rights.size() < 4) continue;
    read++;
    const int spread = *std::max_element(rights.begin(), rights.end()) - *std::min_element(rights.begin(), rights.end());
    worst = std::max(worst, spread);
    if (spread > 2) torn++;
    if (hole) holes++;
    edges.insert(*std::max_element(rights.begin(), rights.end()));
  }
  printf("{\"frames\":%d,\"read\":%d,\"torn\":%d,\"holes\":%d,\"worstSpread\":%d,\"widths\":%zu}\n", frames, read, torn, holes, worst, edges.size());
  return 0;
}
