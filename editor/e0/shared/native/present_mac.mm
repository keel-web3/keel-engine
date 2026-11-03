#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#include <arpa/inet.h>
#include <dispatch/dispatch.h>
#include <signal.h>
#include <stdlib.h>
#include <mach/mach_time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cstring>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
#include "present.h"

static NSView* host;
static CALayer* picture;
static IOSurfaceRef surfaces[3];
static std::mutex lock, surfaceLock;
static std::vector<float> intervals;
static std::atomic<int> client{-1};
static NSCursor* cursor;

@interface E0ViewportView : NSView
@end
static E0ViewportView* viewView;
@implementation E0ViewportView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
- (void)resetCursorRects { if (cursor) [self addCursorRect:self.bounds cursor:cursor]; }
// 12 bytes to the viewport, so input skips the panels' JS: kind, then x and y as fractions of the picture.
- (void)sendKind:(int)kind x:(float)x y:(float)y {
  uint8_t m[12] = {(uint8_t)kind};
  std::memcpy(m + 4, &x, 4);
  std::memcpy(m + 8, &y, 4);
  int s = client.load();
  if (s >= 0) (void)!write(s, m, 12);
}
- (void)sendMouse:(int)kind event:(NSEvent*)e {
  NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
  [self sendKind:kind x:p.x / self.bounds.size.width y:p.y / self.bounds.size.height];
}
- (void)mouseDown:(NSEvent*)e { [self sendMouse:1 event:e]; }
- (void)mouseDragged:(NSEvent*)e { [self sendMouse:2 event:e]; }
- (void)mouseUp:(NSEvent*)e { [self sendMouse:3 event:e]; }
- (void)scrollWheel:(NSEvent*)e { [self sendKind:4 x:0 y:(float)(e.hasPreciseScrollingDeltas ? -e.scrollingDeltaY : -e.scrollingDeltaY * 12)]; }
@end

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

static double seconds() {
  static mach_timebase_info_data_t t;
  if (!t.denom) mach_timebase_info(&t);
  return mach_absolute_time() * (double)t.numer / t.denom * 1e-9;
}

static void show(int i) {
  std::lock_guard<std::mutex> l(surfaceLock); // a resize swaps the surfaces on the main thread
  if (i < 0 || i > 2 || !surfaces[i]) return;
  // Runs off the main thread on purpose: a busy UI thread can't hold up a frame.
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  picture.contents = (__bridge id)surfaces[i];
  [CATransaction commit];
  [CATransaction flush];
}

static void serve(int port) {
  pthread_setname_np("e0-present");
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
  int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(ls, (sockaddr*)&a, sizeof a) != 0 || listen(ls, 2) != 0) { perror("e0-present"); return; }
  for (;;) {
    int s = accept(ls, nullptr, nullptr);
    if (s < 0) continue;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    client = s;
    uint8_t msg[9];
    double last = 0;
    while (true) {
      size_t got = 0;
      while (got < 9) { ssize_t n = read(s, msg + got, 9 - got); if (n <= 0) goto gone; got += n; }
      @autoreleasepool { show(msg[0]); }
      double t = seconds();
      if (last > 0) {
        std::lock_guard<std::mutex> l(lock);
        intervals.push_back((float)((t - last) * 1000));
        if (intervals.size() > 20000) intervals.erase(intervals.begin(), intervals.begin() + 10000);
      }
      last = t;
    }
  gone:
    client = -1;
    close(s);
  }
}

int e0_present_start(void* parent, int port) {
  host = (__bridge NSView*)parent;
  E0ViewportView* view = viewView = [[E0ViewportView alloc] initWithFrame:NSZeroRect];
  view.wantsLayer = YES;
  view.layer.backgroundColor = CGColorCreateSRGB(0.02, 0.03, 0.04, 1);
  picture = [CALayer layer];
  picture.contentsGravity = kCAGravityResizeAspectFill;
  picture.frame = view.bounds;
  picture.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
  view.layer.masksToBounds = YES;
  [view.layer addSublayer:picture];
  [host addSubview:view positioned:NSWindowAbove relativeTo:nil];
  installClickProbe(^{ return (NSView*)view; });
  std::thread(serve, port).detach();
  return 0;
}

void e0_present_bind(const unsigned* ids, int count, int, int) {
  std::lock_guard<std::mutex> l(surfaceLock);
  for (int i = 0; i < 3 && i < count; i++) {
    if (surfaces[i]) CFRelease(surfaces[i]);
    surfaces[i] = IOSurfaceLookup(ids[i]);
  }
}

void e0_present_rect(double x, double y, double w, double h) {
  NSView* v = viewView;
  CGFloat top = host.isFlipped ? y : host.bounds.size.height - y - h;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  v.frame = NSMakeRect(x, top, w, h);
  picture.frame = CGRectMake(0, 0, w, h);
  [CATransaction commit];
}

void e0_present_visible(int on) {
  viewView.hidden = !on;
}

void e0_present_host(void* parent) {
  host = (__bridge NSView*)parent;
  [viewView removeFromSuperview];
  [host addSubview:viewView positioned:NSWindowAbove relativeTo:nil];
}

void e0_present_cursor(const char* path, double x, double y) {
  NSImage* image = *path ? [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:path]] : nil;
  image.size = NSMakeSize(32, 32);
  cursor = image ? [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(x, y)] : nil; // empty path: the system's own
  [viewView.window invalidateCursorRectsForView:viewView];
}

int e0_present_drain(float* out, int max) {
  std::lock_guard<std::mutex> l(lock);
  int n = (int)std::min<size_t>(intervals.size(), max);
  std::copy(intervals.end() - n, intervals.end(), out);
  intervals.clear();
  return n;
}
