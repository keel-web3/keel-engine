// The suite's check of the desktop app's frame file writer (native/platform/desktop/src/editor_frames.hpp), with no app: the
// editor deletes the file, or cuts it back to 64 bytes as a new Play does, before the app has stopped. Each time the writer
// must stop writing and say why, never fault. Prints one JSON line of what happened; exits 0 when the process got there.
//   clang++ -std=c++20 -I<native/platform/desktop/src> frames_check.cpp -o frames_check && ./frames_check DIR
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include "editor_frames.hpp"

namespace fs = std::filesystem;

static std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (char c : s) out += (c == '"' || c == '\\') ? std::string("\\") + c : std::string(1, c);
  return out + "\"";
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const fs::path dir = argv[1];
  const int w = 320, h = 180;
  const std::vector<std::uint8_t> rgba(std::size_t(w) * h * 4, 0x80);
  const auto cut = [](const fs::path& f) {  // As the editor's `fs.writeFileSync(frames, Buffer.alloc(64))` does: the same file, 64 bytes.
    const int fd = open(f.c_str(), O_WRONLY | O_TRUNC);
    if (fd >= 0) {
      const char zero[64] = {};
      (void)!write(fd, zero, 64);
      close(fd);
    }
  };
  std::string out = "{";
  const auto said = [&](const std::string& name, bool first, bool after, const keel_editor::FrameFile& f) {
    out += (out.size() > 1 ? ", " : "") + quoted(name) + ": {\"first\": " + (first ? "true" : "false") + ", \"after\": " + (after ? "true" : "false") + ", \"frames\": " + std::to_string(f.frames()) + ", \"lost\": " + quoted(f.lost()) + "}";
  };
  {  // Deleted between two frames.
    const fs::path file = dir / "deleted.bin";
    keel_editor::FrameFile f(file.string());
    const bool first = f.show(rgba, w, h, 1, 1);
    fs::remove(file);
    const bool after = f.show(rgba, w, h, 2, 2);
    const bool again = f.show(rgba, w, h, 3, 3);
    said("deleted", first, after || again || fs::exists(file), f);
  }
  {  // Cut back to 64 bytes between two frames.
    const fs::path file = dir / "cut.bin";
    keel_editor::FrameFile f(file.string());
    const bool first = f.show(rgba, w, h, 1, 1);
    cut(file);
    said("cut", first, f.show(rgba, w, h, 2, 2), f);
  }
  {  // Cut after the check, as the copy runs: the copy's SIGBUS guard. (unchecked skips the check, so the copy faults.)
    const fs::path file = dir / "raced.bin";
    keel_editor::FrameFile f(file.string());
    const bool first = f.show(rgba, w, h, 1, 1);
    cut(file);
    f.unchecked = true;
    said("raced", first, f.show(rgba, w, h, 2, 2), f);
  }
  {  // Deleted, then made again under the same name by another run, and the size changes: it's not this app's file.
    const fs::path file = dir / "remade.bin";
    keel_editor::FrameFile f(file.string());
    const bool first = f.show(rgba, w, h, 1, 1);
    fs::remove(file);
    cut(file);
    if (FILE* again = std::fopen(file.c_str(), "wb")) std::fwrite("again", 1, 5, again), std::fclose(again);
    const std::vector<std::uint8_t> bigger(std::size_t(w * 2) * h * 2 * 4, 0x40);
    said("remade", first, f.show(bigger, w * 2, h * 2, 2, 2) || fs::file_size(file) != 5, f);
  }
  {  // Left alone, it keeps writing, and a new size remaps the same file.
    const fs::path file = dir / "kept.bin";
    keel_editor::FrameFile f(file.string());
    bool all = true;
    for (int i = 0; i < 3; i += 1) all = f.show(rgba, w, h, i, i) && all;
    const std::vector<std::uint8_t> bigger(std::size_t(w * 2) * h * 2 * 4, 0x40);
    all = f.show(bigger, w * 2, h * 2, 3, 3) && all;
    said("kept", all, fs::file_size(file) == std::uintmax_t(w * 2) * h * 2 * 4 + 64, f);
  }
  std::printf("%s}\n", out.c_str());
  return 0;
}
