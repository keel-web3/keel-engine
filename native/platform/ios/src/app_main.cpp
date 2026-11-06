// The app shell: SDL's window on Metal through keel_gpu, touch, suspend and resume, and a built-in replay when there is one.
//   KEEL_SHOTS=900,1500   PNGs of those frames, 1280 by 720, in Documents, as the desktop game keeps them
//   KEEL_SNAPS=600,1200   molten snapshots of those frames, in Documents
//   KEEL_PACE=live        a replay plays at 60 frames a second and draws each one, rather than as fast as it can
//   KEEL_QUIT=1           leaves when the replay is done
//   KEEL_NO_REPLAY=1      plays by hand, from the save, though a replay is in the bundle
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>

#include "keel/exact/raster.hpp"
#include "keel/platform/ios.hpp"
#ifdef KEEL_MOBILE_CAPTURE
#include "keel/platform/mobile_capture.hpp"
#endif

using namespace keel::platform;
namespace gpu = keel::gpu;
namespace fs = std::filesystem;

extern "C" void keel_simulator_metal(void);

namespace {

std::set<long long> frames_in(const char* name) {
  std::set<long long> out;
  if (const char* text = std::getenv(name)) {
    std::stringstream list(text);
    for (std::string one; std::getline(list, one, ',');) out.insert(std::atoll(one.c_str()));
  }
  return out;
}

void write_text(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

// Suspend's deadline is the OS's, so this runs inside its call, not on the next trip around the loop.
struct Shell {
  App* app = nullptr;
  IosPlatform* platform = nullptr;
  bool away = false;
  int suspends = 0, resumes = 0;
};

bool SDLCALL watch(void* data, SDL_Event* e) {
  Shell& s = *static_cast<Shell*>(data);
  if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_TERMINATING) {
    s.platform->tell(e->type == SDL_EVENT_TERMINATING ? Lifecycle::quitting : Lifecycle::suspending);
    if (s.app != nullptr) s.app->keep();
    s.away = true;
    s.suspends += 1;
  } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
    s.away = false;
    s.resumes += 1;
    s.platform->tell(Lifecycle::resumed);
  }
  return true;
}

}  // namespace

int main(int, char**) {
  const std::string base = SDL_GetBasePath() != nullptr ? SDL_GetBasePath() : "";
  const char* home = std::getenv("HOME");
  const fs::path documents = fs::path(home != nullptr ? home : ".") / "Documents";
  const fs::path saves = fs::path(home != nullptr ? home : ".") / "Library" / "Application Support" / "keel-saves";
  std::error_code ec;
  fs::create_directories(documents, ec);
#ifdef KEEL_MOBILE_CAPTURE
  const bool capturing = std::getenv("KEEL_MOBILE_CAPTURE") != nullptr && std::string(std::getenv("KEEL_MOBILE_CAPTURE")) == "1";
  mobile_capture::Receipt capture;
  capture.target = "ios";
  const auto env = [](const char* name) -> std::string { const char* v = std::getenv(name); return v != nullptr ? v : ""; };
#endif
  const auto fail = [&](const std::string& why) {
#ifdef KEEL_MOBILE_CAPTURE
    if (capturing) {
      capture.error = why;
      std::string write_error;
      if (!capture.write(documents, write_error)) std::fprintf(stderr, "keel capture receipt: %s\n", write_error.c_str());
      std::fprintf(stderr, "keel capture: %s\n", why.c_str());
      return 1;
    }
#endif
    std::fprintf(stderr, "keel app: %s\n", why.c_str());
    write_text(documents / "report.json", "{\"type\":\"done\",\"bad\":\"" + why + "\"}\n");
    return 1;
  };

#ifdef KEEL_MOBILE_CAPTURE
  if (capturing) {
    std::string why;
    if (!mobile_capture::parse(env("KEEL_MOBILE_TICKS"), env("KEEL_MOBILE_WIDTH"), env("KEEL_MOBILE_HEIGHT"), capture.request, why)) return fail(why);
    for (const char* name : {"KEEL_MOBILE_TAPE", "KEEL_MOBILE_EXACT", "KEEL_MOBILE_CAMERA", "KEEL_MOBILE_OBJECT", "KEEL_MOBILE_SEED"})
      if (std::getenv(name) != nullptr) return fail(std::string(name) + " is not supported by mobile capture");
  }
#endif
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
  if (!SDL_Init(SDL_INIT_VIDEO)) return fail(SDL_GetError());
  SDL_Window* window = SDL_CreateWindow("KEEL", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_METAL);
  if (window == nullptr) return fail(SDL_GetError());
  keel_simulator_metal();
  SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL, false, "metal");
  if (device == nullptr) return fail(SDL_GetError());
  if (!SDL_ClaimWindowForGPUDevice(device, window)) return fail(SDL_GetError());
  auto gfx = gpu::make_sdl_gfx(device);
  gpu::sdl_use_ahead_shaders(*gfx, ahead_finder());

  std::string replay;
  if (std::getenv("KEEL_NO_REPLAY") == nullptr) {
    std::ifstream in(base + "replay.json", std::ios::binary);
    replay.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing && std::getenv("KEEL_MOBILE_INPUT") != nullptr) {
    const std::string name = env("KEEL_MOBILE_INPUT");
    if (!mobile_capture::basename(name)) return fail("input replay must be a basename in Documents");
    std::string why;
    if (!mobile_capture::read_input(documents / name, replay, why)) return fail(why);
  }
#endif
  TouchPad touch;
  IosPlatform platform(saves.string(), touch);
  Shell shell;
  shell.platform = &platform;
  SDL_AddEventWatch(watch, &shell);
  std::unique_ptr<App> app = make_app(*gfx, platform, replay);
  if (!app->error().empty()) return fail(app->error());
#ifdef KEEL_MOBILE_CAPTURE
  if (!capturing) shell.app = app.get();
#else
  shell.app = app.get();
#endif
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing) {
    capture.renderer = gfx->renderer();
    if (app->frame() != 0) capture.error = "the app did not start at tick 0";
    else if (!replay.empty() && !app->scripted()) capture.error = "the replay cannot start or has no frames";
    bool running = true;
    for (long long tick : capture.request.ticks) {
      while (capture.error.empty() && app->frame() < tick) {
        if ((app->frame() % 60) == 0) {
          SDL_Event event;
          while (SDL_PollEvent(&event)) if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_TERMINATING) running = false;
          if (!running || shell.away) { capture.error = "the app was interrupted during capture"; break; }
        }
        if (!replay.empty() && !app->scripted()) { capture.error = "the replay ends before tick " + std::to_string(tick); break; }
        const long long before = app->frame();
        if (replay.empty()) app->step_player(Pad{}); else app->step_script();
        if (app->frame() != before + 1) capture.error = "the app did not advance one tick";
      }
      if (!capture.error.empty()) break;
      const gpu::Texture picture = app->draw(capture.request.width, capture.request.height, true);
      if (!app->error().empty()) { capture.error = app->error(); break; }
      if (!mobile_capture::save_frame(*gfx, picture, documents, capture, tick)) break;
    }
    std::string why;
    const bool wrote = capture.write(documents, why);
    if (!wrote) std::fprintf(stderr, "keel capture receipt: %s\n", why.c_str());
    const int code = capture.error.empty() && wrote ? 0 : 1;
    shell.app = nullptr;
    SDL_RemoveEventWatch(watch, &shell);
    app.reset();
    gfx.reset();
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyGPUDevice(device);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return code;
  }
#endif
  touch.set_buttons(app->buttons());
  auto overlay = std::make_unique<TouchOverlay>(*gfx);
  if (!overlay->error.empty()) return fail(overlay->error);

  const std::set<long long> shots = frames_in("KEEL_SHOTS"), snaps = frames_in("KEEL_SNAPS");
  const bool live = std::getenv("KEEL_PACE") != nullptr && std::string(std::getenv("KEEL_PACE")) == "live";
  const bool quit = std::getenv("KEEL_QUIT") != nullptr;
  const auto stops = [&] {
    const long long f = app->frame();
    if (snaps.count(f) != 0) write_text(documents / ("snap-" + std::to_string(f) + ".json"), app->snapshot());
    if (shots.count(f) != 0) {
      const gpu::Texture picture = app->draw(1280, 720, true);
      gfx->finish();
      std::vector<std::uint8_t> rgba;
      if (gfx->read_rgba8(picture, rgba, true)) {
        const std::vector<std::uint8_t> png = keel::exact::png_of(rgba, 1280, 720);
        std::ofstream(documents / ("game-" + std::to_string(f) + ".png"), std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
      }
    }
  };

  using Clock = std::chrono::steady_clock;
  const bool has_script = app->scripted();
  bool reported = !has_script, running = true;
  double debt = 0, worst_ms = 0, total_ms = 0;
  long long frames_drawn = 0, over_16 = 0, over_33 = 0;
  auto then = Clock::now();
  const auto report = [&] {
    reported = true;
    write_text(documents / "report.json", app->done_line() + "\n");
    std::ostringstream stats;
    stats << "{\"renderer\":\"" << gfx->renderer() << "\",\"framesDrawn\":" << frames_drawn << ",\"meanMs\":" << (frames_drawn != 0 ? total_ms / double(frames_drawn) : 0) << ",\"worstMs\":" << worst_ms << ",\"over16ms\":" << over_16 << ",\"over33ms\":" << over_33 << ",\"suspends\":" << shell.suspends << ",\"resumes\":" << shell.resumes << "}\n";
    write_text(documents / "stats.json", stats.str());
  };
  if (has_script) stops();
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT) running = false;
      float x = 0, y = 0;
      if (touch.feed(e, x, y)) {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        app->tap(int(x * float(w & ~1)), int(y * float(h & ~1)));
      }
    }
    if (shell.away) {
      SDL_WaitEventTimeout(nullptr, 100);
      then = Clock::now();
      continue;
    }
    if (app->scripted() && !touch.touched() && !live) {
      // As fast as it can, and a picture now and then so the screen shows it's alive.
      const auto until = Clock::now() + std::chrono::milliseconds(30);
      while (app->scripted() && Clock::now() < until) {
        app->step_script();
        stops();
      }
    } else {
      const auto now = Clock::now();
      debt = std::min(debt + std::chrono::duration<double>(now - then).count() * 60.0, 12.0);
      then = now;
      for (; debt >= 1; debt -= 1) {
        if (app->scripted() && !touch.touched()) {
          app->step_script();
          stops();
        } else {
          app->step_player(touch.pad());
        }
      }
    }
    if (!reported && !app->scripted()) {
      report();
      if (quit) break;
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    w &= ~1, h &= ~1;
    if (w <= 0 || h <= 0) continue;
    const auto start = Clock::now();
    const gpu::Texture picture = app->draw(w, h, false);
    overlay->draw(picture, w, h, touch.buttons(), touch.pad().buttons);
    SDL_GPUCommandBuffer* frame = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUTexture* chain = nullptr;
    Uint32 cw = 0, ch = 0;
    if (frame != nullptr && SDL_WaitAndAcquireGPUSwapchainTexture(frame, window, &chain, &cw, &ch) && chain != nullptr) {
      gpu::sdl_use_command_buffer(*gfx, frame);
      gpu::Texture target = gpu::sdl_wrap_texture(*gfx, chain, SDL_GetGPUSwapchainTextureFormat(device, window), int(cw), int(ch));
      gfx->blit(picture, target, true, gpu::Filter::nearest);  // Row 0 is the picture's bottom, and the first row of a swapchain is its top.
      gfx->destroy(target);
      gpu::sdl_use_command_buffer(*gfx, nullptr);
    }
    if (frame != nullptr) SDL_SubmitGPUCommandBuffer(frame);
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    frames_drawn += 1, total_ms += ms, worst_ms = std::max(worst_ms, ms);
    over_16 += ms > 16.7, over_33 += ms > 33.3;
  }
  app->keep();
  // Everything that holds a GPU object goes before the Gfx, and the Gfx before its device.
  overlay.reset();
  shell.app = nullptr;
  app.reset();
  gfx.reset();
  SDL_ReleaseWindowFromGPUDevice(device, window);
  SDL_DestroyGPUDevice(device);
  SDL_Quit();
  return 0;
}
