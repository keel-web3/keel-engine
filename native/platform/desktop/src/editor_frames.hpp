// The frame file of the editor's Play (KEEL_EDITOR_FRAMES): 16 words of header (frame number, width, height, tick shown,
// ticks on the tape), then BGRA rows, top first. The app maps it and writes each frame into the map, header word 0 last.
// The file is the editor's: it may delete it, or cut it back (a new Play writing its own 64 zero bytes over the same name),
// before this app has stopped. Writing into a map whose file was cut short is a bus error (SIGBUS, "FS pagein error") and
// a crash report, so before each frame the file is checked: deleted, or shorter than the frame, and it's `lost`, nothing
// more is written, and the host stops as it does when the editor closes the link. A cut that lands between the check and
// the copy is caught too: the copy runs under a SIGBUS handler that jumps out of it, and the frame counts as lost.
// No SDL here: the suite's frames check (compiler/test/views/frames_check.cpp) runs this same writer.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace keel_editor {

#if !defined(_WIN32)
namespace frames_detail {
// The copy in flight: a SIGBUS inside it jumps back to show(). Only the thread that writes frames sets it.
inline thread_local sigjmp_buf* copying = nullptr;
inline struct sigaction before {};
inline void on_bus(int sig, siginfo_t* info, void* context) {
  if (sigjmp_buf* to = copying) {
    copying = nullptr;
    siglongjmp(*to, 1);
  }
  // Not ours: whatever handled it before (the default, a crash report) does, as if we'd never been here.
  sigaction(SIGBUS, &before, nullptr);
  (void)sig, (void)info, (void)context;
}
inline void take_bus() {
  static const bool taken = [] {
    struct sigaction a {};
    a.sa_sigaction = on_bus;
    a.sa_flags = SA_SIGINFO;
    sigemptyset(&a.sa_mask);
    return sigaction(SIGBUS, &a, &before) == 0;
  }();
  (void)taken;
}
}  // namespace frames_detail
#endif

class FrameFile {
 public:
  explicit FrameFile(std::string file) : file_(std::move(file)) {}
  FrameFile(const FrameFile&) = delete;
  FrameFile& operator=(const FrameFile&) = delete;
  ~FrameFile() {
#if !defined(_WIN32)
    if (mem_ != nullptr) munmap(mem_, size_);
    if (fd_ >= 0) close(fd_);
#endif
  }

  /** Why the file can't be written any more ("" while it can): it was deleted, or cut short, under this app. */
  const std::string& lost() const { return lost_; }
  const std::string& file() const { return file_; }
  std::uint32_t frames() const { return frame_; }
  bool unchecked = false;  // The suite's only: skip the check before the copy, so the copy's own guard is what's tried.

  /** One frame, rows top first in RGBA. False when it isn't written: the file is lost (lost() says why), or can't be made. */
  bool show(const std::vector<std::uint8_t>& rgba, int w, int h, long long tick, long long length) {
#if !defined(_WIN32)
    if (!lost_.empty()) return false;
    const std::size_t bytes = std::size_t(w) * std::size_t(h) * 4 + 64;
    if (rgba.size() + 64 < bytes) return false;
    if (bytes != size_) {
      if (mem_ != nullptr) munmap(mem_, size_);
      mem_ = nullptr, size_ = 0;
      // The first frame makes the file if the editor hasn't. After that it's the same file or none: a file of that name
      // that isn't the one this app has been writing is another run's.
      const int fd = open(file_.c_str(), fd_ < 0 ? O_RDWR | O_CREAT : O_RDWR, 0600);
      struct stat now {};
      if (fd < 0 || fstat(fd, &now) != 0) {
        if (fd >= 0) close(fd);
        if (fd_ >= 0) lose("the frame file " + file_ + " is gone");
        return false;
      }
      if (fd_ >= 0 && (now.st_dev != dev_ || now.st_ino != ino_)) {
        close(fd);
        lose("the frame file " + file_ + " was made again by another run");
        return false;
      }
      if (fd_ >= 0) close(fd_);
      fd_ = fd, dev_ = now.st_dev, ino_ = now.st_ino;
      if (ftruncate(fd_, off_t(bytes)) != 0) return false;
      void* m = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
      if (m == MAP_FAILED) return false;
      mem_ = static_cast<std::uint8_t*>(m), size_ = bytes;
    }
    // Still there and still long enough: else the copy below would fault on pages the file no longer has. (`unchecked`
    // is the suite's, to cut the file between this check and the copy.)
    struct stat now {};
    if (!unchecked && (fstat(fd_, &now) != 0 || now.st_nlink == 0)) return lose("the frame file " + file_ + " was deleted");
    if (!unchecked && std::size_t(now.st_size) < bytes) return lose("the frame file " + file_ + " was cut to " + std::to_string((long long)now.st_size) + " bytes, short of a frame's " + std::to_string(bytes));
    frames_detail::take_bus();
    sigjmp_buf back;
    if (sigsetjmp(back, 1) != 0) return lose("the frame file " + file_ + " was cut short while a frame was written");
    frames_detail::copying = &back;
    std::uint8_t* out = mem_ + 64;
    for (std::size_t i = 0, n = std::size_t(w) * std::size_t(h) * 4; i < n; i += 4) out[i] = rgba[i + 2], out[i + 1] = rgba[i + 1], out[i + 2] = rgba[i], out[i + 3] = 255;
    auto* head = reinterpret_cast<volatile std::uint32_t*>(mem_);
    head[1] = std::uint32_t(w), head[2] = std::uint32_t(h), head[3] = std::uint32_t(tick), head[4] = std::uint32_t(length), head[0] = ++frame_;
    frames_detail::copying = nullptr;
    return true;
#else
    (void)rgba, (void)w, (void)h, (void)tick, (void)length;
    return false;
#endif
  }

 private:
  bool lose(const std::string& why) {
#if !defined(_WIN32)
    frames_detail::copying = nullptr;
    // The map goes: nothing is written to it again. The pages are the old file's, so unmapping them can't fault.
    if (mem_ != nullptr) munmap(mem_, size_);
    mem_ = nullptr, size_ = 0;
#endif
    lost_ = why;
    return false;
  }

  std::string file_, lost_;
  int fd_ = -1;
#if !defined(_WIN32)
  dev_t dev_ = 0;
  ino_t ino_ = 0;
#endif
  std::uint8_t* mem_ = nullptr;
  std::size_t size_ = 0;
  std::uint32_t frame_ = 0;
};

}  // namespace keel_editor
