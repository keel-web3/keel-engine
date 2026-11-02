// Windows path, as DESIGN.md's Viewport table says: a child window owned by this process, inside the shell's window.
// Direct3D 11 here because this is the stand-in. keel_gpu stays on Vulkan until DXIL lands.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <cstdio>
#include <cstdlib>
#include "viewport.hpp"

static const char kShader[] = R"(
struct O { float4 xywh; float4 cs; float4 rgba; };
cbuffer U : register(b0) { float2 res; float time; float count; float flash; float overlay; float stamp; float pad; O o[32]; };
struct V { float4 p : SV_Position; float2 uv : UV; };
V vs(uint i : SV_VertexID) {
  float2 q = float2((i << 1) & 2, i & 2);
  V v; v.p = float4(q * 2 - 1, 0, 1); v.uv = float2(q.x, 1 - q.y); return v;
}
float4 fs(V v) : SV_Target {
  float2 uv = v.uv; float aspect = res.x / res.y; float2 px = uv * res;
  float3 c = float3(0.02 + uv.y * 0.04, 0.03 + uv.y * 0.05, 0.05 + uv.y * 0.09);
  if (fmod(px.x, 48.0) < 1.0 || fmod(px.y, 48.0) < 1.0) c += float3(0.05, 0.06, 0.08);
  float sw = frac(time * 0.2);
  if (abs(uv.x - sw) < 0.002) c = float3(0.55, 0.6, 1);
  for (int i = 0; i < int(count); i++) {
    float d0 = (uv.x - o[i].xywh.x) * aspect, d1 = uv.y - o[i].xywh.y;
    float lx = (d0 * o[i].cs.x + d1 * o[i].cs.y) / aspect, ly = -d0 * o[i].cs.y + d1 * o[i].cs.x;
    if (abs(lx) < o[i].xywh.z * 0.5 && abs(ly) < o[i].xywh.w * 0.5) c = o[i].rgba.xyz;
  }
  if (abs(uv.x - 0.5) < 0.03 && uv.y < 0.04) c = flash.xxx;
  if (overlay > 0.5 && (abs(uv.x - 0.5) < 0.001 || abs(uv.y - 0.5) < 0.001)) c = float3(1, 0.83, 0.47);
  return float4(c, 1);
}
)";

static long long clickSent; // gate 4: send time from gates/win-latency.cpp
static HCURSOR cursor;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_LBUTTONDOWN) { g.flash++; if (w > 1000) clickSent = (long long)w; return 0; }
  if (m == WM_SETCURSOR && cursor) { SetCursor(cursor); return TRUE; }
  if (m == WM_DESTROY) { g.stop = true; PostQuitMessage(0); return 0; }
  return DefWindowProcW(h, m, w, l);
}

template <class T> static void rel(T*& p) { if (p) { p->Release(); p = nullptr; } }

int runGpu() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  WNDCLASSW wc{};
  wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"KeelE0Viewport"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  RegisterClassW(&wc);
  if (!opt.cursor.empty()) {
    int size = MulDiv(32, GetDpiForSystem(), 96);
    cursor = (HCURSOR)LoadImageA(nullptr, opt.cursor.c_str(), IMAGE_CURSOR, size, size, LR_LOADFROMFILE);
  }
  bool child = opt.parent != 0 && opt.mode == "child";
  DWORD style = child ? WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS : WS_OVERLAPPEDWINDOW | WS_VISIBLE;
  HWND win = CreateWindowExW(0, wc.lpszClassName, L"KEEL E0 bare viewport", style, 40, 40, opt.width / 2, opt.height / 2, child ? (HWND)opt.parent : nullptr, nullptr, wc.hInstance, nullptr);
  if (!win) { fprintf(stderr, "viewport: no window, error %lu\n", GetLastError()); return 5; }

  ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
  D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
  IDXGIDevice* dx = nullptr; IDXGIAdapter* ad = nullptr; IDXGIFactory2* fac = nullptr;
  dev->QueryInterface(&dx); dx->GetAdapter(&ad); ad->GetParent(IID_PPV_ARGS(&fac));
  DXGI_SWAP_CHAIN_DESC1 sd{};
  sd.Width = opt.width; sd.Height = opt.height; sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; sd.Scaling = DXGI_SCALING_STRETCH;
  IDXGISwapChain1* chain = nullptr;
  fac->CreateSwapChainForHwnd(dev, win, &sd, nullptr, nullptr, &chain);

  ID3DBlob* vsb = nullptr, *psb = nullptr, *err = nullptr;
  if (FAILED(D3DCompile(kShader, sizeof kShader - 1, "e0", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vsb, &err)) || FAILED(D3DCompile(kShader, sizeof kShader - 1, "e0", nullptr, nullptr, "fs", "ps_5_0", 0, 0, &psb, &err))) {
    fprintf(stderr, "%s\n", err ? (const char*)err->GetBufferPointer() : "shader failed");
    return 4;
  }
  ID3D11VertexShader* vs = nullptr; ID3D11PixelShader* ps = nullptr;
  dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs);
  dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps);
  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = sizeof(Uniforms); bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  ID3D11Buffer* cb = nullptr;
  dev->CreateBuffer(&bd, nullptr, &cb);
  ID3D11Texture2D* back = nullptr; ID3D11RenderTargetView* rtv = nullptr;
  chain->GetBuffer(0, IID_PPV_ARGS(&back));
  dev->CreateRenderTargetView(back, nullptr, &rtv);
  D3D11_TEXTURE2D_DESC td{};
  back->GetDesc(&td);
  td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ID3D11Texture2D* staging = nullptr;
  dev->CreateTexture2D(&td, nullptr, &staging);

  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE;
  ID3D11RasterizerState* raster = nullptr;
  dev->CreateRasterizerState(&rd, &raster);

  static Uniforms u;
  double start = nowSeconds(), last = 0;
  uint32_t rectSeen = 0;
  while (!g.stop) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (uint64_t p = g.newParent.exchange(0)) SetParent(win, (HWND)p);
    if (g.rectStamp != rectSeen) {
      rectSeen = g.rectStamp;
      float r[4];
      { std::lock_guard<std::mutex> l(g.lock); memcpy(r, g.rect, sizeof r); }
      SetWindowPos(win, HWND_TOP, (int)r[0], (int)r[1], (int)r[2], (int)r[3], SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    fillUniforms(u, (float)(nowSeconds() - start));
    D3D11_MAPPED_SUBRESOURCE map;
    ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map);
    memcpy(map.pData, &u, sizeof u);
    ctx->Unmap(cb, 0);
    chain->GetBuffer(0, IID_PPV_ARGS(&back));
    rel(rtv);
    dev->CreateRenderTargetView(back, nullptr, &rtv);
    D3D11_VIEWPORT vp{0, 0, (float)opt.width, (float)opt.height, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(raster);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, &cb);
    ctx->Draw(3, 0);
    std::string to;
    { std::lock_guard<std::mutex> l(g.lock); to.swap(g.captureTo); }
    if (!to.empty()) {
      ctx->CopyResource(staging, back);
      ctx->Map(staging, 0, D3D11_MAP_READ, 0, &map);
      writePng(to, (const uint8_t*)map.pData, opt.width, opt.height, (int)map.RowPitch);
      ctx->Unmap(staging, 0);
      sendEvent("{\"evt\":\"capture\"}");
    }
    back->Release(); back = nullptr;
    bool timed = clickSent != 0; // this frame carries the click
    long long sent = clickSent;
    chain->Present(1, 0);
    if (timed && getenv("KEEL_E0_CLICKLOG")) {
      LARGE_INTEGER now, hz;
      QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
      if (FILE* f = fopen(getenv("KEEL_E0_CLICKLOG"), "a")) { fprintf(f, "%.3f\n", (now.QuadPart - sent) * 1000.0 / hz.QuadPart); fclose(f); }
      clickSent = 0;
    }
    double t = nowSeconds();
    {
      std::lock_guard<std::mutex> l(g.lock);
      if (last > 0) { g.frameMs.push_back((float)((t - last) * 1000)); if (g.frameMs.size() > 4096) g.frameMs.erase(g.frameMs.begin()); }
    }
    last = t;
    g.frame++;
  }
  return 0;
}
