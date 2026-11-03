// Windows: a child window owned by this process, inside the shell's window. Finished pictures go up to its swap chain. [private]
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <cstdio>
#include <algorithm>
#include "viewport.hpp"

namespace {

HCURSOR cursor;
template <class T> void rel(T*& p) { if (p) { p->Release(); p = nullptr; } }

void input(HWND h, int kind, LPARAM l) {
  RECT r;
  GetClientRect(h, &r);
  std::lock_guard<std::mutex> lock(g.lock);
  g.inputs.push_back({kind, (float)GET_X_LPARAM(l) / std::max<LONG>(1, r.right), (float)GET_Y_LPARAM(l) / std::max<LONG>(1, r.bottom)});
}

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  switch (m) {
    case WM_LBUTTONDOWN: SetCapture(h); input(h, 1, l); return 0;
    case WM_MOUSEMOVE: if (w & MK_LBUTTON) input(h, 2, l); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); input(h, 3, l); return 0;
    case WM_MOUSEWHEEL: {
      std::lock_guard<std::mutex> lock(g.lock);
      g.inputs.push_back({4, 0, -(float)GET_WHEEL_DELTA_WPARAM(w)});
      return 0;
    }
    case WM_SETCURSOR: if (cursor) { SetCursor(cursor); return TRUE; } break;
    case WM_DESTROY: g.stop = true; PostQuitMessage(0); return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

class WinPresent : public Present {
 public:
  WinPresent() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"KeelViewport"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    if (!opt.cursor.empty()) {
      const int size = MulDiv(32, GetDpiForSystem(), 96);
      cursor = (HCURSOR)LoadImageA(nullptr, opt.cursor.c_str(), IMAGE_CURSOR, size, size, LR_LOADFROMFILE);
    }
    win_ = CreateWindowExW(0, wc.lpszClassName, L"KEEL viewport", opt.parent ? WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS : WS_POPUP | WS_VISIBLE, 0, 0, opt.parent ? 16 : opt.width, opt.parent ? 16 : opt.height, (HWND)opt.parent, nullptr, wc.hInstance, nullptr);
    if (!win_) fprintf(stderr, "viewport: no window, error %lu\n", GetLastError());
    D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
    IDXGIDevice* dx = nullptr; IDXGIAdapter* ad = nullptr;
    dev_->QueryInterface(&dx); dx->GetAdapter(&ad); ad->GetParent(IID_PPV_ARGS(&factory_));
    rel(ad); rel(dx);
  }
  void show(uint8_t* rgba, int w, int h, uint64_t) override {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (uint64_t p = g.newParent.exchange(0)) SetParent(win_, (HWND)p);
    if (g.rectStamp != rectSeen_) {
      rectSeen_ = g.rectStamp;
      std::array<float, 4> r;
      { std::lock_guard<std::mutex> l(g.lock); r = g.rect; }
      SetWindowPos(win_, HWND_TOP, (int)r[0], (int)r[1], (int)r[2], (int)r[3], SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    if (!chain_ || w != w_ || h != h_) size(w, h);
    if (!chain_) return;
    ID3D11Texture2D* back = nullptr;
    chain_->GetBuffer(0, IID_PPV_ARGS(&back));
    ctx_->UpdateSubresource(back, 0, nullptr, rgba, w * 4, 0);
    rel(back);
    chain_->Present(1, 0);
  }
 private:
  void size(int w, int h) {
    w_ = w; h_ = h;
    if (chain_) { chain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0); return; }
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = w; sd.Height = h; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; sd.Scaling = DXGI_SCALING_STRETCH;
    factory_->CreateSwapChainForHwnd(dev_, win_, &sd, nullptr, nullptr, &chain_);
  }
  HWND win_ = nullptr;
  ID3D11Device* dev_ = nullptr;
  ID3D11DeviceContext* ctx_ = nullptr;
  IDXGIFactory2* factory_ = nullptr;
  IDXGISwapChain1* chain_ = nullptr;
  int w_ = 0, h_ = 0;
  uint32_t rectSeen_ = 0;
};

}  // namespace

std::unique_ptr<Present> makePresent() { return std::make_unique<WinPresent>(); }
