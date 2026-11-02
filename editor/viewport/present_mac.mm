// Mac: finished pictures go into three global IOSurfaces, and the shell's native view shows them. [private]
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#include <string>
#include "viewport.hpp"

namespace {
class MacPresent : public Present {
 public:
  void show(uint8_t* rgba, int w, int h, uint64_t frame) override {
    if (w != w_ || h != h_) make(w, h);
    IOSurfaceRef s = surfaces_[at_];
    IOSurfaceLock(s, 0, nullptr);
    auto* base = (uint8_t*)IOSurfaceGetBaseAddress(s);
    const size_t stride = IOSurfaceGetBytesPerRow(s);
    for (int y = 0; y < h; y++) {
      auto* from = (const uint32_t*)(rgba + (size_t)y * w * 4);
      auto* to = (uint32_t*)(base + (size_t)y * stride);
      for (int x = 0; x < w; x++) {
        const uint32_t p = from[x];
        to[x] = (p & 0xff00ff00u) | ((p & 0xffu) << 16) | ((p >> 16) & 0xffu);
      }
    }
    IOSurfaceUnlock(s, 0, nullptr);
    notifyPresent(at_, frame);
    at_ = (at_ + 1) % 3;
  }
 private:
  void make(int w, int h) {
    std::string ids;
    for (int i = 0; i < 3; i++) {
      if (surfaces_[i]) CFRelease(surfaces_[i]);
      NSDictionary* p = @{(id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA'), @"IOSurfaceIsGlobal": @YES};
      surfaces_[i] = IOSurfaceCreate((__bridge CFDictionaryRef)p);
      ids += (i ? "," : "") + std::to_string(IOSurfaceGetID(surfaces_[i]));
    }
    w_ = w; h_ = h; at_ = 0;
    sendEvent("{\"evt\":\"hello\",\"mode\":\"surface\",\"surfaces\":[" + ids + "],\"width\":" + std::to_string(w) + ",\"height\":" + std::to_string(h) + "}");
  }
  IOSurfaceRef surfaces_[3] = {nullptr, nullptr, nullptr};
  int w_ = 0, h_ = 0, at_ = 0;
};
}  // namespace

std::unique_ptr<Present> makePresent() { return std::make_unique<MacPresent>(); }
