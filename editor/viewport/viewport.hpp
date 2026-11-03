// The viewport process. It holds nothing worth keeping: the shell owns the scene and replays it on every connect, so killing
// this process can't lose an edit. [private]
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct Options {
  int port = 47100;       // command socket, JSON lines. Present socket is port + 1
  int width = 1280, height = 720;
  std::string mode = "surface"; // surface | child | readback
  std::string shm;        // readback: file the frames land in
  uintptr_t parent = 0;   // Windows: shell HWND
  std::string cursor;     // Windows: .cur shown over the viewport
};

/** One part: its number, and its path under the asset's prefix. */
struct Part { int number = 0; std::string path; };
/** One Molten recipe at one set of arguments. */
struct Asset {
  std::string key, prefix; // prefix: ship(seed: 7, role: fighter)
  std::vector<float> art;  // x y z nx ny nz part paint, whole triangles
  std::vector<Part> parts;
  std::array<float, 9> colours{0.5f, 0.5f, 0.55f, 0.3f, 0.3f, 0.35f, 0.5f, 0.8f, 1.f}; // hull, trim, glow
  std::array<float, 6> bounds{0, 0, 0, 0, 0, 0};
  bool matte = false; // hull and trim as plain matte, for shapes and the floor; a recipe's are metal
};
/** A thing placed in the scene. */
struct Placed {
  std::string id, key, name;
  std::array<double, 3> pos{0, 0, 0};
  double yaw = 0, scale = 1;
};
/** An input from the shell's native view, or from a test. x and y are fractions of the picture. */
struct Input { int kind = 0; float x = 0, y = 0; }; // 1 down, 2 drag, 3 up, 4 wheel (y is the amount)
/** A pick asked for over the command socket: answered on `rid`. */
struct PickAsk { std::string rid; float x = 0, y = 0; };

struct Shared {
  std::mutex lock;
  std::vector<std::shared_ptr<Asset>> newAssets;
  std::vector<Placed> placed;
  uint32_t placedStamp = 0;
  std::string selected; // "" for none
  std::string held;     // the thing a press is sliding, "" for none
  int selectedPart = -1;
  std::string view = "lit"; // lit, wire or parts
  std::string light = "editor"; // editor: the floor and a steady work light; game: the engine's own light alone
  std::vector<Input> inputs;
  std::vector<PickAsk> picks;
  std::vector<PickAsk> floors; // where the floor is under a point, answered like a pick
  bool overlay = false;
  float handles[3][2] = {{0, 0}, {0, 0}, {0, 0}}; // the selected thing's handle tips, fractions of the picture
  float handleMid[2] = {0, 0};                      // and where they meet
  std::string captureTo;
  std::vector<float> frameMs;
  std::vector<float> workMs; // start of a frame to the picture handed over
  std::array<float, 2> size{1280, 720}; // device pixels
  std::atomic<uint32_t> sizeStamp{0};
  std::atomic<uint64_t> newParent{0};   // Windows: the viewport moved to another window
  std::array<float, 4> rect{0, 0, 0, 0}; // Windows: where the child window goes, in device pixels
  std::atomic<uint32_t> rectStamp{0};
  std::atomic<uint64_t> frame{0}, pickFrames{0}, picksDone{0};
  std::atomic<bool> stop{false};
};
extern Shared g;
extern Options opt;

/** Reads an asset the shell prepared. Empty on failure, with `error` set. */
std::shared_ptr<Asset> loadAsset(const std::string& manifest, std::string& error);
/** Meshes the shape node in an `asset.shape` request (its whole JSON line). Empty on failure, with `error` set. */
std::shared_ptr<Asset> shapeAsset(const std::string& line, std::string& error);

/** Shows finished pictures: RGBA, top row first. One per system. */
class Present {
 public:
  virtual ~Present() = default;
  virtual void show(uint8_t* rgba, int w, int h, uint64_t frame) = 0;
};
std::unique_ptr<Present> makePresent();

// main.cpp
double nowSeconds();
void notifyPresent(int surface, uint64_t frame);
void sendEvent(const std::string& line);
void writePng(const std::string& path, const uint8_t* rgba, int w, int h);
// render.cpp: runs the frame loop until g.stop
int runRender();
