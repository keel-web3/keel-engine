// Metal path. `surface` renders into three global IOSurfaces and tells the shell which one to show. `bare` draws to its
// own window, which is the control for the latency gate. `readback` renders on the CPU into a file both shells can map.
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include "viewport.hpp"

static NSString* const kShader = @R"(
#include <metal_stdlib>
using namespace metal;
struct O { float4 xywh; float4 cs; float4 rgba; };
struct U { float2 res; float time; float count; float flash; float overlay; float stamp; float pad; O o[32]; };
struct V { float4 p [[position]]; float2 uv; };
vertex V vs(uint i [[vertex_id]]) {
  float2 q = float2((i << 1) & 2, i & 2);
  V v; v.p = float4(q * 2 - 1, 0, 1); v.uv = float2(q.x, 1 - q.y); return v;
}
fragment float4 fs(V in [[stage_in]], constant U& u [[buffer(0)]]) {
  float2 uv = in.uv; float aspect = u.res.x / u.res.y; float2 px = uv * u.res;
  float3 c = float3(0.02 + uv.y * 0.04, 0.03 + uv.y * 0.05, 0.05 + uv.y * 0.09);
  if (fmod(px.x, 48.0) < 1.0 || fmod(px.y, 48.0) < 1.0) c += float3(0.05, 0.06, 0.08);
  float sw = fract(u.time * 0.2);
  if (abs(uv.x - sw) < 0.002) c = float3(0.55, 0.6, 1);
  for (int i = 0; i < int(u.count); i++) {
    O o = u.o[i];
    float d0 = (uv.x - o.xywh.x) * aspect, d1 = uv.y - o.xywh.y;
    float lx = (d0 * o.cs.x + d1 * o.cs.y) / aspect, ly = -d0 * o.cs.y + d1 * o.cs.x;
    if (abs(lx) < o.xywh.z * 0.5 && abs(ly) < o.xywh.w * 0.5) c = o.rgba.xyz;
  }
  if (abs(uv.x - 0.5) < 0.03 && uv.y < 0.04) c = float3(u.flash);
  if (u.overlay > 0.5 && (abs(uv.x - 0.5) < 0.001 || abs(uv.y - 0.5) < 0.001)) c = float3(1, 0.83, 0.47);
  return float4(c, 1);
}
)";

// The frame loop asks for real-time scheduling, as a game's render thread does.
static void realtime() {
  mach_timebase_info_data_t t;
  mach_timebase_info(&t);
  auto ticks = [&](double ms) { return (uint32_t)(ms * 1e6 * t.denom / t.numer); };
  thread_time_constraint_policy_data_t p;
  p.period = ticks(16.67); p.computation = ticks(4); p.constraint = ticks(12); p.preemptible = 1;
  thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&p, THREAD_TIME_CONSTRAINT_POLICY_COUNT);
}

// Gate 4 only. A click through the app's own event queue, because macOS drops clicks sent to a window from outside.
// SIGUSR2 is the starter pistol. The first hop from the mouse to this queue is the same for every arm.
static void installClickProbe(NSView* (^target)()) {
  if (!getenv("KEEL_E0_PROBE")) return;
  signal(SIGUSR2, SIG_IGN);
  dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR2, 0, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
  dispatch_source_set_event_handler(s, ^{
    dispatch_async(dispatch_get_main_queue(), ^{});
    NSView* v = target();
    NSPoint at = [v convertPoint:NSMakePoint(v.bounds.size.width / 2, 4) toView:nil];
    for (NSEventType t : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
      NSEvent* e = [NSEvent mouseEventWithType:t location:at modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:v.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
      [NSApp postEvent:e atStart:NO];
    }
  });
  dispatch_resume(s);
  static dispatch_source_t keep = s;
  (void)keep;
}

static double ticksToSec() { mach_timebase_info_data_t t; mach_timebase_info(&t); return (double)t.numer / t.denom * 1e-9; }

// Frame-paced by the clock, not by a display, because a separate process has none in surface mode.
static void pace(double& next, double step) {
  static const double unit = ticksToSec();
  double now = mach_absolute_time() * unit;
  next = std::max(next + step, now);
  mach_wait_until((uint64_t)(next / unit));
}
static void record(double& last) {
  double t = nowSeconds();
  std::lock_guard<std::mutex> l(g.lock);
  if (last > 0) { g.frameMs.push_back((float)((t - last) * 1000)); if (g.frameMs.size() > 4096) g.frameMs.erase(g.frameMs.begin()); }
  last = t;
  g.frame++;
}
static void takeCapture(const uint8_t* bgra, int w, int h, int stride) {
  std::string to;
  { std::lock_guard<std::mutex> l(g.lock); to.swap(g.captureTo); }
  if (to.empty()) return;
  writePng(to, bgra, w, h, stride);
  sendEvent("{\"evt\":\"capture\",\"path\":\"" + to + "\"}");
}

static int runReadback() {
  int w = opt.width, h = opt.height;
  size_t bytes = (size_t)w * h * 4 + 64;
  int fd = open(opt.shm.c_str(), O_RDWR | O_CREAT, 0600);
  if (fd < 0 || ftruncate(fd, bytes) != 0) { perror("shm"); return 3; }
  auto* mem = (uint8_t*)mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  auto* head = (volatile uint32_t*)mem; head[1] = w; head[2] = h;
  std::vector<uint8_t> pixels((size_t)w * h * 4);
  double start = nowSeconds(), next = 0, last = 0;
  while (!g.stop) {
    static Uniforms u; fillUniforms(u, (float)(nowSeconds() - start));
    renderCpu(pixels.data(), w, h, u);
    memcpy(mem + 64, pixels.data(), pixels.size());
    head[0] = head[0] + 1;
    takeCapture(pixels.data(), w, h, w * 4);
    record(last);
    pace(next, 1.0 / 60);
  }
  return 0;
}

int runGpu() {
  realtime();
  if (opt.mode == "readback") return runReadback();
  @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    NSError* err = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:kShader options:nil error:&err];
    if (!lib) { NSLog(@"%@", err); return 4; }
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"];
    pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    id<MTLRenderPipelineState> pso = [dev newRenderPipelineStateWithDescriptor:pd error:&err];
    id<MTLCommandQueue> q = [dev newCommandQueue];
    static Uniforms u;
    double start = nowSeconds(), next = 0, last = 0;
    auto encode = [&](id<MTLCommandBuffer> cb, id<MTLTexture> tex) {
      fillUniforms(u, (float)(nowSeconds() - start));
      MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor new];
      rp.colorAttachments[0].texture = tex;
      rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
      [e setRenderPipelineState:pso];
      [e setFragmentBytes:&u length:sizeof u atIndex:0];
      [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
      [e endEncoding];
    };

    if (opt.mode == "bare") {
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, opt.width / 2, opt.height / 2) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
      w.title = @"KEEL E0 bare viewport";
      CAMetalLayer* layer = [CAMetalLayer layer];
      layer.device = dev; layer.pixelFormat = MTLPixelFormatBGRA8Unorm; layer.framebufferOnly = NO;
      layer.drawableSize = CGSizeMake(opt.width, opt.height);
      w.contentView.wantsLayer = YES; w.contentView.layer = layer;
      [w orderFront:nil];
      installClickProbe(^{ return w.contentView; });
      [NSApp finishLaunching];
      while (!g.stop) @autoreleasepool {
        NSEvent* ev;
        while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])) {
          if (ev.type == NSEventTypeLeftMouseDown) { g.flash++; }
          [NSApp sendEvent:ev];
        }
        id<CAMetalDrawable> d = [layer nextDrawable]; // blocks on vsync through the swap chain
        if (!d) continue;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        encode(cb, d.texture);
        [cb presentDrawable:d];
        [cb commit];
        record(last);
      }
      return 0;
    }

    IOSurfaceRef surfaces[3];
    id<MTLTexture> tex[3];
    std::string ids;
    for (int i = 0; i < 3; i++) {
      NSDictionary* p = @{(id)kIOSurfaceWidth: @(opt.width), (id)kIOSurfaceHeight: @(opt.height), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA'), @"IOSurfaceIsGlobal": @YES};
      surfaces[i] = IOSurfaceCreate((__bridge CFDictionaryRef)p);
      MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:opt.width height:opt.height mipmapped:NO];
      td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      td.storageMode = MTLStorageModeShared;
      tex[i] = [dev newTextureWithDescriptor:td iosurface:surfaces[i] plane:0];
      ids += (i ? "," : "") + std::to_string(IOSurfaceGetID(surfaces[i]));
    }
    sendEvent("{\"evt\":\"hello\",\"mode\":\"surface\",\"surfaces\":[" + ids + "],\"width\":" + std::to_string(opt.width) + ",\"height\":" + std::to_string(opt.height) + "}");
    int i = 0;
    while (!g.stop) @autoreleasepool {
      id<MTLCommandBuffer> cb = [q commandBuffer];
      encode(cb, tex[i]);
      [cb commit];
      [cb waitUntilCompleted];
      std::string pending;
      { std::lock_guard<std::mutex> l(g.lock); pending = g.captureTo; }
      if (!pending.empty()) {
        IOSurfaceLock(surfaces[i], kIOSurfaceLockReadOnly, nullptr);
        takeCapture((const uint8_t*)IOSurfaceGetBaseAddress(surfaces[i]), opt.width, opt.height, (int)IOSurfaceGetBytesPerRow(surfaces[i]));
        IOSurfaceUnlock(surfaces[i], kIOSurfaceLockReadOnly, nullptr);
      }
      notifyPresent(i, g.frame.load());
      record(last);
      i = (i + 1) % 3;
      pace(next, 1.0 / 60);
    }
  }
  return 0;
}
