// The E3 lag gate's native window on Mac: the same viewport process in a plain window, no shell. [private]
//   bare-mac <viewport exe> <asset list> <key>
// Shows pictures with the shell's own present code, so the only thing that differs from the shell is the shell.
#import <AppKit/AppKit.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#include <string>
#include <thread>
#include <vector>
#include "../../e0/shared/native/present.h"

static const int kPort = 47391;

static int listenOn(int port) {
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(s, (sockaddr*)&a, sizeof a) != 0 || listen(s, 1) != 0) { perror("bare"); exit(2); }
  return s;
}

static void say(int s, const std::string& line) { (void)!write(s, (line + "\n").data(), line.size() + 1); }

static void talk(int ls, std::string list, std::string key) {
  int s = accept(ls, nullptr, nullptr), one = 1;
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  say(s, "{\"rid\":1,\"cmd\":\"asset.load\",\"file\":\"" + list + "\"}");
  for (int i = 0; i < 4; i++) say(s, "{\"rid\":2,\"cmd\":\"object.set\",\"id\":\"o" + std::to_string(i) + "\",\"key\":\"" + key + "\",\"x\":" + std::to_string(i * 6) + ",\"y\":0,\"z\":0,\"yaw\":0,\"scale\":1}");
  std::string line;
  char b[4096];
  for (;;) {
    ssize_t n = read(s, b, sizeof b);
    if (n <= 0) exit(0);
    line.append(b, n);
    size_t at;
    while ((at = line.find('\n')) != std::string::npos) {
      std::string m = line.substr(0, at);
      line.erase(0, at + 1);
      if (m.find("\"evt\":\"hello\"") == std::string::npos) continue;
      size_t open = m.find('[');
      if (open == std::string::npos) continue;
      std::vector<unsigned> ids(3);
      const char* p = m.c_str() + open + 1;
      for (int i = 0; i < 3; i++) { ids[i] = (unsigned)strtoul(p, (char**)&p, 10); p++; }
      dispatch_async(dispatch_get_main_queue(), ^{ e0_present_bind(ids.data(), 3, 0, 0); });
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 4) return 1;
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(120, 120, 1100, 720) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    w.title = @"KEEL bare window";
    e0_present_start((__bridge void*)w.contentView, kPort + 1);
    e0_present_rect(0, 0, 1100, 720);
    [w makeKeyAndOrderFront:nil];
    int ls = listenOn(kPort);
    std::thread(talk, ls, std::string(argv[2]), std::string(argv[3])).detach();
    NSTask* vp = [NSTask new];
    vp.launchPath = [NSString stringWithUTF8String:argv[1]];
    vp.arguments = @[@"--port", [NSString stringWithFormat:@"%d", kPort], @"--mode", @"surface", @"--size", @"2200x1440"];
    [vp launch];
    [NSApp run];
  }
  return 0;
}
