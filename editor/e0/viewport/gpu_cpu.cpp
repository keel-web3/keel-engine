// Linux fallback: the readback path only, as E0 asks. Same file format as gpu_mac.mm's runReadback.
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include "viewport.hpp"

int runGpu() {
  int w = opt.width, h = opt.height;
  size_t bytes = (size_t)w * h * 4 + 64;
  int fd = open(opt.shm.c_str(), O_RDWR | O_CREAT, 0600);
  if (fd < 0 || ftruncate(fd, bytes) != 0) { perror("shm"); return 3; }
  auto* mem = (uint8_t*)mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  auto* head = (volatile uint32_t*)mem;
  head[1] = w; head[2] = h;
  std::vector<uint8_t> pixels((size_t)w * h * 4);
  static Uniforms u;
  double start = nowSeconds(), last = 0;
  auto next = std::chrono::steady_clock::now();
  while (!g.stop) {
    fillUniforms(u, (float)(nowSeconds() - start));
    renderCpu(pixels.data(), w, h, u);
    memcpy(mem + 64, pixels.data(), pixels.size());
    head[0] = head[0] + 1;
    std::string to;
    { std::lock_guard<std::mutex> l(g.lock); to.swap(g.captureTo); }
    if (!to.empty()) { writePng(to, pixels.data(), w, h, w * 4); sendEvent("{\"evt\":\"capture\",\"path\":\"" + to + "\"}"); }
    double t = nowSeconds();
    {
      std::lock_guard<std::mutex> l(g.lock);
      if (last > 0) { g.frameMs.push_back((float)((t - last) * 1000)); if (g.frameMs.size() > 4096) g.frameMs.erase(g.frameMs.begin()); }
    }
    last = t;
    g.frame++;
    next = std::max(next + std::chrono::microseconds(16667), std::chrono::steady_clock::now());
    std::this_thread::sleep_until(next);
  }
  return 0;
}
