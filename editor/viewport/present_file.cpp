// Linux, and anything else with no shared surface: frames land in a file the shell maps. Header of 16 words, BGRA after it. [private]
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "viewport.hpp"

namespace {
class FilePresent : public Present {
 public:
  void show(uint8_t* rgba, int w, int h, uint64_t frame) override {
    const size_t bytes = (size_t)w * h * 4 + 64;
    if (bytes != size_) {
      if (mem_) munmap(mem_, size_);
      int fd = open(opt.shm.c_str(), O_RDWR | O_CREAT, 0600);
      if (fd < 0 || ftruncate(fd, bytes) != 0) { perror("shm"); mem_ = nullptr; size_ = 0; return; }
      mem_ = (uint8_t*)mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
      close(fd);
      size_ = bytes;
    }
    uint8_t* out = mem_ + 64;
    for (size_t i = 0, n = (size_t)w * h * 4; i < n; i += 4) { out[i] = rgba[i + 2]; out[i + 1] = rgba[i + 1]; out[i + 2] = rgba[i]; out[i + 3] = 255; }
    auto* head = (volatile uint32_t*)mem_;
    head[1] = w; head[2] = h; head[0] = (uint32_t)frame + 1;
  }
 private:
  uint8_t* mem_ = nullptr;
  size_t size_ = 0;
};
}  // namespace

std::unique_ptr<Present> makePresent() { return std::make_unique<FilePresent>(); }
