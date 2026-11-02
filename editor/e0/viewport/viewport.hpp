// Stand-in viewport for the E0 look test. [private]
// Runs as its own process, the way keel_gpu will in E3. It holds no state worth keeping: the shell owns the scene and
// replays it on every connect, so killing this process can't lose an edit.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct Obj {
  std::string id;
  float x = 0.5f, y = 0.5f, w = 0.1f, h = 0.1f, rot = 0; // unit view space, degrees
  float r = 1, g = 1, b = 1;
  bool visible = true;
};

struct Options {
  int port = 47100;      // command socket, JSON lines. Present socket is port + 1
  int width = 1280, height = 720;
  std::string mode = "surface"; // surface | bare | readback
  std::string shm;       // readback: file the frames land in
  uintptr_t parent = 0;  // Windows: shell HWND
  std::string cursor;    // Windows: .cur shown over the viewport
  bool plantBug = false; // gate 12
};

struct Shared {
  std::mutex lock;
  std::vector<Obj> objs;
  bool overlay = false;
  int width = 0, height = 0;
  std::atomic<uint32_t> flash{0};
  std::atomic<uint64_t> frame{0};
  std::atomic<bool> stop{false};
  float rect[4] = {0, 0, 0, 0}; // Windows: where the child window goes, in device pixels
  std::atomic<uint32_t> rectStamp{0};
  std::atomic<uint64_t> newParent{0}; // Windows: the viewport moved to another window
  std::string captureTo;     // set by capture.frame, cleared when written
  // Frame-to-frame times in ms, newest last, for stats.get
  std::vector<float> frameMs;
};

extern Shared g;
extern Options opt;

constexpr int kMaxObjs = 32;
struct alignas(16) Uniforms {
  float res[2], time, count;
  float flash, overlay, stamp, pad;
  struct { float xywh[4]; float cs[4]; float rgba[4]; } o[kMaxObjs];
};
void fillUniforms(Uniforms& u, float time);

// main.cpp
double nowSeconds();
void notifyPresent(int surface, uint64_t frame); // writes to the shell's present socket
void sendEvent(const std::string& line);          // one JSON line to the shell
void writePng(const std::string& path, const uint8_t* bgra, int w, int h, int stride);
void renderCpu(uint8_t* bgra, int w, int h, const Uniforms& u);

// gpu_*: runs the frame loop on the main thread until g.stop
int runGpu();
