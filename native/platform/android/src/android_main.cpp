// A Molten game as an Android app: Vulkan through keel_gpu's SDL backend, keel-save@1 in app storage, touch and controllers, suspend and resume.
//   no arguments              plays: the packed replay runs until the player touches anything
//   --replay                  plays the replay at full speed, then writes report.json. --shots 900,1500 keeps PNGs. --frames N stops early
//   --bench N                 N frames of the replay, drawn and shown, then their times in report.json
//   --replay-file NAME        reads the replay from the app's external files folder, not the APK
//   --self-test               saves and a virtual controller, then report.json
//   --keep-after              with --replay: hands the game to a player at the end, and writes the save
//   --free N                  no replay: N empty ticks from whatever the save holds, then a picture and report.json
//   --hold-at N               when playing, the replay waits at frame N for a touch
//   --log-input               logs what touch and controllers hold, and each press
// Everything it writes lands in the app's external files folder, where adb can read it.
#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "keel/exact/raster.hpp"
#include "keel/gpu/gfx_sdl.hpp"
#include "keel/platform/android.hpp"
#include "keel/platform/android_game.hpp"
#include "keel/platform/save.hpp"
#ifdef KEEL_MOBILE_CAPTURE
#include "keel/platform/mobile_capture.hpp"
#endif
// Keep the ordinary build's debug locations and linked build ID stable.
#ifndef KEEL_MOBILE_CAPTURE
#line 32
#endif

namespace {
#include KEEL_TEXT_SHADERS
using namespace keel;

std::unique_ptr<platform::AndroidPlatform> the_platform;
std::string outbox;

std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}
void write_file(const std::string& name, const std::string& text) { std::ofstream(outbox + "/" + name, std::ios::binary) << text; }
void write_png(const std::string& name, gpu::Gfx& gfx, gpu::Texture picture, int w, int h) {
  std::vector<std::uint8_t> rgba;
  gfx.finish();
  gfx.read_rgba8(picture, rgba, true);
  const std::vector<std::uint8_t> png = exact::png_of(rgba, w, h);
  std::ofstream(outbox + "/" + name, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

double now_ms() { return SDL_GetTicksNS() / 1e6; }

// Whether Android still gives the window a surface. Java takes it away (surfaceDestroyed) before the engine's thread hears the app is
// going, and without waiting for it.
bool has_surface(SDL_Window* window) { return SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr) != nullptr; }

/** Whether the window has a swapchain now, and what the game wants kept when the app goes away. */
struct Shown {
  bool away = false;
  long suspends = 0, resumes = 0;
  platform::Game* keep = nullptr;
};

// Shows a picture. False when there's nowhere to show it: the app is going down or away.
// Never asks SDL for a swapchain picture while the surface is gone. SDL 3.4.18 then tries to remake the Vulkan surface: it destroys the old
// one, fails to make a new one, and keeps the dead handle, which the next release of the window destroys again. That aborted the release
// APK with "FORTIFY: pthread_mutex_lock called on a destroyed mutex" when the activity went away in its first seconds.
bool present(SDL_GPUDevice* device, SDL_Window* window, gpu::Gfx& gfx, gpu::Texture picture, SDL_GPUTextureFormat format) {
  if (!has_surface(window)) return false;
  SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
  SDL_GPUTexture* swap = nullptr;
  Uint32 w = 0, h = 0;
  if (cmd == nullptr || !SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &swap, &w, &h)) {
    if (cmd != nullptr) SDL_CancelGPUCommandBuffer(cmd);
    return false;
  }
  if (swap != nullptr) {
    gpu::Texture target = gpu::sdl_wrap_texture(gfx, swap, format, static_cast<int>(w), static_cast<int>(h));
    gpu::sdl_use_command_buffer(gfx, cmd);
    gfx.blit(picture, target, true, gpu::Filter::linear);
    gpu::sdl_use_command_buffer(gfx, nullptr);
    gfx.destroy(target);
  }
  SDL_SubmitGPUCommandBuffer(cmd);
  return swap != nullptr;
}

/** What a controller and touch say, one tick at a time. */
class Inputs {
 public:
  explicit Inputs(int width, int height, bool log = false) : width_(width), height_(height), log_(log) {}
  bool touched() const { return touched_; }

  // Left half: drag to steer, from where the thumb landed. Right half, top to bottom along the edge: faster, slower; below that fire.
  // Along the top: dock, gate, pick. A tap on the game's own buttons goes to the game instead.
  void take(const SDL_Event& e, platform::Game& game) {
    if (e.type != SDL_EVENT_FINGER_DOWN && e.type != SDL_EVENT_FINGER_MOTION && e.type != SDL_EVENT_FINGER_UP && e.type != SDL_EVENT_FINGER_CANCELED) return;
    const int x = static_cast<int>(e.tfinger.x * width_), y = static_cast<int>(e.tfinger.y * height_);
    if (e.type == SDL_EVENT_FINGER_DOWN) {
      touched_ = true;
      if (game.press(x, y)) {
        if (log_) SDL_Log("keel press %d %d frame %lld digest %s", x, y, game.frame(), game.digest().c_str());
        return;
      }
      Touch t;
      t.x0 = e.tfinger.x, t.y0 = e.tfinger.y, t.x = t.x0, t.y = t.y0;
      t.zone = zone_of(e.tfinger.x, e.tfinger.y);
      touches_.push_back({e.tfinger.fingerID, t});
    } else {
      for (std::size_t i = 0; i < touches_.size(); i += 1) {
        if (touches_[i].first != e.tfinger.fingerID) continue;
        if (e.type == SDL_EVENT_FINGER_MOTION) touches_[i].second.x = e.tfinger.x, touches_[i].second.y = e.tfinger.y;
        else touches_.erase(touches_.begin() + static_cast<std::ptrdiff_t>(i));
        break;
      }
    }
  }
  platform::GameInput read(platform::Controllers& pads) {
    platform::GameInput in;
    for (const auto& [id, t] : touches_) {
      constexpr float kDead = 0.03f;
      switch (t.zone) {
        case Zone::steer:
          in.yaw_left = in.yaw_left || t.x - t.x0 < -kDead, in.yaw_right = in.yaw_right || t.x - t.x0 > kDead;
          in.pitch_down = in.pitch_down || t.y - t.y0 < -kDead, in.pitch_up = in.pitch_up || t.y - t.y0 > kDead;
          break;
        case Zone::faster: in.faster = true; break;
        case Zone::slower: in.slower = true; break;
        case Zone::fire: in.fire = true; break;
        case Zone::dock: in.dock = true; break;
        case Zone::gate: in.gate = true; break;
        case Zone::pick: in.pick = true; break;
      }
    }
    platform::Pad pad;
    for (int i = 0; i < pads.count(); i += 1) {
      if (!pads.read(i, pad)) continue;
      constexpr float kDead = 0.25f;
      const auto held = [&](SDL_GamepadButton b) { return (pad.buttons >> b & 1u) != 0; };
      touched_ = touched_ || pad.buttons != 0;
      in.yaw_left = in.yaw_left || pad.left_x < -kDead, in.yaw_right = in.yaw_right || pad.left_x > kDead;
      in.pitch_down = in.pitch_down || pad.left_y < -kDead, in.pitch_up = in.pitch_up || pad.left_y > kDead;
      in.faster = in.faster || pad.right_y < -kDead, in.slower = in.slower || pad.right_y > kDead;
      in.roll_left = in.roll_left || held(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), in.roll_right = in.roll_right || held(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
      in.fire = in.fire || held(SDL_GAMEPAD_BUTTON_SOUTH), in.dock = in.dock || held(SDL_GAMEPAD_BUTTON_EAST);
      in.gate = in.gate || held(SDL_GAMEPAD_BUTTON_WEST), in.pick = in.pick || held(SDL_GAMEPAD_BUTTON_NORTH);
      in.assist_off = in.assist_off || held(SDL_GAMEPAD_BUTTON_LEFT_STICK), in.cruise = in.cruise || held(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    }
    if (log_) {
      const std::string now = words_of(in);
      if (now != said_) SDL_Log("keel input [%s]", now.c_str()), said_ = now;
    }
    return in;
  }

 private:
  enum class Zone { steer, faster, slower, fire, dock, gate, pick };
  struct Touch {
    float x0 = 0, y0 = 0, x = 0, y = 0;
    Zone zone = Zone::steer;
  };
  static Zone zone_of(float x, float y) {
    if (y < 0.15f) return x < 0.33f ? Zone::dock : x < 0.66f ? Zone::gate : Zone::pick;
    if (x < 0.5f) return Zone::steer;
    if (x > 0.85f) return y < 0.5f ? Zone::faster : Zone::slower;
    return Zone::fire;
  }
  static std::string words_of(const platform::GameInput& in) {
    std::string out;
    const auto word = [&](bool on, const char* name) { if (on) out += std::string(out.empty() ? "" : " ") + name; };
    word(in.pitch_up, "pitch_up"), word(in.pitch_down, "pitch_down"), word(in.yaw_left, "yaw_left"), word(in.yaw_right, "yaw_right"), word(in.roll_left, "roll_left"), word(in.roll_right, "roll_right");
    word(in.faster, "faster"), word(in.slower, "slower"), word(in.fire, "fire"), word(in.dock, "dock"), word(in.gate, "gate"), word(in.pick, "pick");
    return out;
  }
  int width_, height_;
  bool log_;
  std::string said_;
  bool touched_ = false;
  std::vector<std::pair<SDL_FingerID, Touch>> touches_;
};

// Every event: the platform layer first, then the game's touches. `on` goes false when the app is told to quit.
void pump(bool& on, platform::Game* game, Inputs* inputs) {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    the_platform->take_event(e);
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_TERMINATING) on = false;
    if (game != nullptr && inputs != nullptr) inputs->take(e, *game);
  }
}

int run_free(gpu::Gfx& gfx, platform::Game& game, long frames, int w, int h) {
  for (long i = 0; i < frames; i += 1) game.step({});
  game.draw(w, h, true);
  write_png("free.png", gfx, game.picture(), w, h);
  write_file("report.json", "{\"type\":\"free\",\"frames\":" + std::to_string(game.frame()) + ",\"digest\":" + quoted(game.digest()) + ",\"stats\":" + quoted(game.stats()) + "}\n");
  return 0;
}

int run_replay(gpu::Gfx& gfx, platform::Game& game, const std::set<long>& shots, long stop, bool keep_after, int w, int h) {
  std::string checkpoints;
  std::string lines;
  bool on = true;
  const auto keep = [&] {
    game.draw(w, h, true);
    write_png("frame-" + std::to_string(game.frame()) + ".png", gfx, game.picture(), w, h);
    lines += (lines.empty() ? "" : ",") + quoted(game.stats());
  };
  if (shots.count(0)) keep();
  const double t0 = now_ms();
  while (on && !game.replay_done() && (stop == 0 || game.frame() < stop)) {
    game.step_replay();
    const long f = static_cast<long>(game.frame());
    if (f % 60 == 0) {
      checkpoints += (checkpoints.empty() ? "\"" : ",\"") + std::to_string(f) + "\":\"" + game.digest() + "\"";
      pump(on, nullptr, nullptr);
    }
    if (shots.count(f)) keep();
  }
  if (keep_after) game.step({}), game.keep();
  std::ostringstream report;
  report << "{\"type\":\"done\",\"frames\":" << game.frame() << ",\"tick\":" << game.tick() << ",\"digest\":" << quoted(game.digest()) << ",\"failures\":" << game.failures() << ",\"bad\":" << quoted(game.bad());
  report << ",\"checkpoints\":{" << checkpoints << "},\"shots\":[" << lines << "],\"ms\":" << now_ms() - t0 << "}\n";
  write_file("report.json", report.str());
  return 0;
}

int run_bench(SDL_GPUDevice* device, SDL_Window* window, gpu::Gfx& gfx, platform::Game& game, SDL_GPUTextureFormat format, long frames, long from, int w, int h) {
  while (game.frame() < from && !game.replay_done()) game.step_replay();
  std::vector<double> whole, draw_only;
  bool on = true;
  double then = now_ms();
  for (long i = 0; on && i < frames && !game.replay_done(); i += 1) {
    pump(on, nullptr, nullptr);
    game.step_replay();
    const double a = now_ms();
    game.draw(w, h, false);
    gfx.finish();
    const double b = now_ms();
    present(device, window, gfx, game.picture(), format);
    const double c = now_ms();
    draw_only.push_back(b - a);
    whole.push_back(c - then);
    then = c;
  }
  const auto stats = [](std::vector<double> v) {
    std::sort(v.begin(), v.end());
    std::ostringstream o;
    const auto at = [&](double q) { return v[static_cast<std::size_t>(q * static_cast<double>(v.size() - 1))]; };
    o << "{\"frames\":" << v.size() << ",\"p50\":" << at(0.5) << ",\"p95\":" << at(0.95) << ",\"worst\":" << v.back() << "}";
    return o.str();
  };
  std::ostringstream report;
  report << "{\"type\":\"bench\",\"size\":\"" << w << "x" << h << "\",\"from\":" << from << ",\"whole_ms\":" << stats(whole) << ",\"draw_finish_ms\":" << stats(draw_only) << ",\"last\":" << quoted(game.stats()) << "}\n";
  write_file("report.json", report.str());
  return 0;
}

// Saves on the real store and a controller through SDL's virtual joystick. Lines of what held.
int run_self_test() {
  std::string lines;
  bool good = true;
  const auto check = [&](const std::string& what, bool held) {
    lines += (lines.empty() ? "" : ",") + quoted((held ? "ok " : "FAILED ") + what);
    good = good && held;
  };
  platform::SaveStore& store = the_platform->saves();
  store.remove("selftest.0"), store.remove("selftest.1");
  platform::SaveSlots slots(store, "selftest");
  platform::Save save;
  save.name = "selftest", save.version = 3;
  save.set_integer("credits", 12500);
  save.set_text("ship", "fighter");
  check("first write", slots.write(save));
  save.fields.clear();
  save.set_integer("credits", 9000);
  save.set_text("ship", "fighter");
  check("second write", slots.write(save));
  platform::LoadResult got = slots.load();
  check("newest loads", got.save && got.save->find("credits") && got.save->find("credits")->integer == 9000 && !got.fell_back);
  // A pulled battery: the newest slot is cut short. Sequence is at byte 8, and write 2 is the one that landed last.
  std::vector<std::uint8_t> first, second;
  store.read("selftest.0", first), store.read("selftest.1", second);
  const bool first_newer = first.size() > 8 && second.size() > 8 && first[8] > second[8];
  std::vector<std::uint8_t> half = first_newer ? first : second;
  half.resize(half.size() / 2);
  store.write(first_newer ? "selftest.0" : "selftest.1", half);
  got = slots.load();
  check("a torn slot falls back to the older save", got.save && got.fell_back && got.save->find("credits")->integer == 12500);
  store.remove("selftest.0"), store.remove("selftest.1");

  platform::Controllers& pads = the_platform->controllers();
  bool on = true;
  const auto settle = [&] {  // A pad's events take a few updates to come through.
    for (int i = 0; i < 10; i += 1) SDL_UpdateJoysticks(), pump(on, nullptr, nullptr), SDL_Delay(5);
  };
  settle();
  const int before = pads.count();  // An emulator can bring pads of its own.
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD, desc.naxes = SDL_GAMEPAD_AXIS_COUNT, desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT, desc.name = "KEEL test pad";
  const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
  settle();
  check("a controller arrives", id != 0 && pads.count() == before + 1);
  SDL_Joystick* stick = SDL_GetJoystickFromID(id);
  platform::Pad pad;
  if (stick != nullptr) {
    SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    settle();
    Inputs inputs(1280, 720);
    const platform::GameInput in = inputs.read(pads);
    bool read = false;
    for (int i = 0; i < pads.count(); i += 1) read = read || (pads.read(i, pad) && (pad.buttons >> SDL_GAMEPAD_BUTTON_SOUTH & 1u) != 0 && pad.left_x > 0.9f);
    check("a button and a stick read", read);
    check("they reach the game's input", in.fire && in.yaw_right);
  }
  SDL_DetachVirtualJoystick(id);
  settle();
  check("a controller leaves", pads.count() == before);
  write_file("report.json", "{\"type\":\"self-test\",\"good\":" + std::string(good ? "true" : "false") + ",\"lines\":[" + lines + "]}\n");
  return good ? 0 : 1;
}

int run_play(SDL_GPUDevice* device, SDL_Window* window, gpu::Gfx& gfx, platform::Game& game, SDL_GPUTextureFormat format, long hold_at, bool log_input, Shown& shown) {
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  // Tall phones get a picture of at most 720 rows, scaled up to fit.
  const int rows = std::min(h, 720), cols = (w * rows / std::max(h, 1)) & ~1;
  Inputs inputs(cols, rows & ~1, log_input);
  bool on = true;
  double debt = 0;
  Uint64 then = SDL_GetTicksNS();
  long resumes = shown.resumes;
  shown.keep = &game;
  while (on) {
    pump(on, &game, &inputs);
    const Uint64 now = SDL_GetTicksNS();
    if (shown.resumes != resumes) then = now, resumes = shown.resumes;
    debt = std::min(debt + (now - then) / 1e9 * 60, 12.0);
    then = now;
    if (shown.away) {
      SDL_Delay(16);
      continue;
    }
    for (; debt >= 1; debt -= 1) {
      if (game.by_replay() && !inputs.touched() && !game.replay_done()) {
        if (hold_at == 0 || game.frame() < hold_at) game.step_replay();
      } else {
        game.step(inputs.read(the_platform->controllers()));
      }
    }
    game.draw(cols, rows & ~1, false);
    present(device, window, gfx, game.picture(), format);
  }
  game.keep();
  shown.keep = nullptr;
  return 0;
}

const char* vk_result_name(VkResult r) {
  switch (r) {
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    default: return "another VkResult";
  }
}

// Why SDL's GPU found no Vulkan device, asked of Vulkan itself, for a message a person can act on. SDL only says the driver is unsupported.
std::string vulkan_why(const std::string& sdl_said) {
  const auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
  if (gipa == nullptr) return "This device has no Vulkan, and the game needs Vulkan 1.1. (" + sdl_said + ")";
  const auto create = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
  if (create == nullptr) return "This device's Vulkan library can't make an instance. (" + sdl_said + ")";
  Uint32 count = 0;
  const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.apiVersion = VK_API_VERSION_1_0;
  VkInstanceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  info.pApplicationInfo = &app;
  info.enabledExtensionCount = count;
  info.ppEnabledExtensionNames = extensions;
  VkInstance instance = VK_NULL_HANDLE;
  const VkResult made = create(&info, nullptr, &instance);
  if (made == VK_ERROR_LAYER_NOT_PRESENT) {
    return "Vulkan won't start: Android was told to load a Vulkan layer this APK doesn't carry. A release APK has no validation layer; clear "
           "the gpu_debug_layers settings (adb shell settings delete global gpu_debug_layers), or build with KEEL_APK_DEBUG=1. (" + sdl_said + ")";
  }
  if (made != VK_SUCCESS) return std::string("Vulkan won't start here: vkCreateInstance gave ") + vk_result_name(made) + " (" + std::to_string(made) + "). (" + sdl_said + ")";
  const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
  const auto devices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(instance, "vkEnumeratePhysicalDevices"));
  const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(gipa(instance, "vkGetPhysicalDeviceProperties"));
  Uint32 found = 0;
  if (devices != nullptr) devices(instance, &found, nullptr);
  std::string why = "Vulkan starts, but has no GPU to give the game.";
  if (found > 0 && properties != nullptr) {
    std::vector<VkPhysicalDevice> list(found);
    devices(instance, &found, list.data());
    VkPhysicalDeviceProperties p{};
    properties(list[0], &p);
    why = std::string("Vulkan has ") + p.deviceName + " at Vulkan " + std::to_string(VK_API_VERSION_MAJOR(p.apiVersion)) + "." + std::to_string(VK_API_VERSION_MINOR(p.apiVersion)) +
          ", but it lacks what SDL's GPU needs.";
  }
  if (destroy != nullptr) destroy(instance, nullptr);
  return why + " (" + sdl_said + ")";
}

}  // namespace

/** Where a Molten save lands here: the generated HostStore calls it. */
platform::SaveStore& keel_android_save_store() { return the_platform->saves(); }

int main(int argc, char** argv) {
  std::set<long> shots;
  long stop = 0, bench = 0, from = 0, free_frames = 0, hold_at = 0;
  bool replay_run = false, self_test = false, keep_after = false, log_input = false;
  int w = 1280, h = 720;
  std::string replay_file;
#ifdef KEEL_MOBILE_CAPTURE
  bool capturing = false;
  for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--keel-capture") capturing = true;
  platform::mobile_capture::Receipt capture;
  capture.target = "android";
  std::string capture_ticks, capture_width, capture_height, capture_error;
  bool replay_named = false;
  if (capturing) {
    for (int i = 1; i < argc; ++i) {
      const std::string a = argv[i];
      if (a == "--keel-capture") continue;
      if (a == "--keel-ticks" || a == "--keel-width" || a == "--keel-height" || a == "--replay-file") {
        if (++i >= argc) { capture_error = "missing value for " + a; break; }
        if (a == "--keel-ticks") capture_ticks = argv[i];
        else if (a == "--keel-width") capture_width = argv[i];
        else if (a == "--keel-height") capture_height = argv[i];
        else replay_file = argv[i], replay_named = true;
      } else { capture_error = "unsupported mobile capture option: " + a; break; }
    }
    if (capture_error.empty()) platform::mobile_capture::parse(capture_ticks, capture_width, capture_height, capture.request, capture_error);
    if (capture_error.empty() && replay_named && !platform::mobile_capture::basename(replay_file)) capture_error = "input replay must be a basename in app files";
  } else
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 431
#endif
  for (int i = 1; i < argc; i += 1) {
    const std::string a = argv[i];
    const auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--replay") replay_run = true;
    else if (a == "--self-test") self_test = true;
    else if (a == "--keep-after") keep_after = true;
    else if (a == "--log-input") log_input = true;
    else if (a == "--free") free_frames = std::stol(next());
    else if (a == "--hold-at") hold_at = std::stol(next());
    else if (a == "--replay-file") replay_file = next();
    else if (a == "--frames") stop = std::stol(next());
    else if (a == "--bench") bench = std::stol(next());
    else if (a == "--from") from = std::stol(next());
    else if (a == "--width") w = std::stoi(next());
    else if (a == "--height") h = std::stoi(next());
    else if (a == "--shots") {
      std::stringstream s(next());
      for (std::string n; std::getline(s, n, ',');) shots.insert(std::stol(n));
    }
  }
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return 1;
  const char* external = SDL_GetAndroidExternalStoragePath();
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing) {
    const char* internal = SDL_GetAndroidInternalStoragePath();
    if (internal == nullptr) { SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "keel capture: app files are unavailable"); SDL_Quit(); return 1; }
    outbox = internal;
  } else
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 454
#endif
  outbox = external != nullptr ? external : SDL_GetAndroidInternalStoragePath();
  the_platform = platform::make_android_platform();
#ifdef KEEL_MOBILE_CAPTURE
  const bool playing = !replay_run && bench == 0 && free_frames == 0 && !self_test && !capturing
#ifdef KEEL_ANDROID_PLAIN_CAPTURE
      && false
#endif
      ;
#else
#line 457
  const bool playing = !replay_run && bench == 0 && free_frames == 0 && !self_test;
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 457
#endif
  SDL_Window* window = nullptr;
  SDL_GPUDevice* device = nullptr;
  bool claimed = false;
  Shown shown;
  std::unique_ptr<gpu::Gfx> gfx;
  std::unique_ptr<platform::Game> game;
  // Ends the run. The GPU lets go of the window only while Android still gives it a surface: once the activity is gone, its surface is too,
  // and SDL's Vulkan path through a dead surface can abort. The process is ending, so what isn't let go goes with it.
  const auto end_run = [&] {
    the_platform->on_lifecycle({});
    game.reset();
    gfx.reset();
    if (device != nullptr && (window == nullptr || has_surface(window) || !claimed || shown.away)) {
      if (claimed && !shown.away) SDL_ReleaseWindowFromGPUDevice(device, window);
      SDL_DestroyGPUDevice(device);
    } else if (device != nullptr) {
      SDL_Log("keel: the window's surface is gone, so the GPU device is left to the process's end");
    }
    if (window != nullptr) SDL_DestroyWindow(window);
    the_platform.reset();
    SDL_Quit();
  };
  // A run that can't start says why: in report.json and the log always, and to a player in a box, not by vanishing.
  const auto fail = [&](const std::string& why) {
#ifdef KEEL_MOBILE_CAPTURE
    if (capturing) {
      capture.error = why;
      std::string write_error;
      if (!capture.write(outbox, write_error)) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "keel capture receipt: %s", write_error.c_str());
      SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "keel capture: %s", why.c_str());
      end_run();
      return 1;
    }
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 481
#endif
    write_file("report.json", "{\"type\":\"failed\",\"why\":" + quoted(why) + "}\n");
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "keel: %s", why.c_str());
    if (playing) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "This game can't start", why.c_str(), nullptr);
    end_run();
    return 1;
  };
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing && !capture_error.empty()) return fail(capture_error);
#ifdef KEEL_ANDROID_PLAIN_CAPTURE
  if (!capturing) return fail("this plain App adapter supports mobile capture only");
#endif
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 487
#endif
  if (self_test) {
    const int code = run_self_test();
    end_run();
    return code;
  }

  window = SDL_CreateWindow("KEEL", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_VULKAN);
  if (window == nullptr) return fail(std::string("No window: ") + SDL_GetError());
  // Not SDL's debug mode: it refuses to make a sampled integer texture, and keel_gpu samples them with nearest, which Vulkan allows. A debug
  // APK gets the validation layer through Android's gpu_debug_layers settings instead, as the tester does.
  device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, "vulkan");
  if (device == nullptr) return fail(vulkan_why(SDL_GetError()));
  if (!SDL_ClaimWindowForGPUDevice(device, window)) return fail(std::string("Vulkan can't draw to the window: ") + SDL_GetError());
  claimed = true;
  // The window's surface goes while the app is away, so the swapchain goes first: SDL's own path through a lost surface breaks a Vulkan rule.
  // Set before the game is made, so an app sent away while it loads still lets go in time.
  the_platform->on_lifecycle([&](platform::Lifecycle state) {
    if (state == platform::Lifecycle::suspending && !shown.away) {
      if (shown.keep != nullptr) shown.keep->keep();
      SDL_WaitForGPUIdle(device);
      SDL_ReleaseWindowFromGPUDevice(device, window);
      shown.away = true, shown.suspends += 1;
      SDL_Log("keel suspended %ld", shown.suspends);
    }
    if (state == platform::Lifecycle::quitting && shown.keep != nullptr) shown.keep->keep();
    if (state == platform::Lifecycle::resumed && shown.away) {
      if (!SDL_ClaimWindowForGPUDevice(device, window)) SDL_Log("keel: %s", SDL_GetError());
      shown.away = false, shown.resumes += 1;
      SDL_Log("keel resumed %ld", shown.resumes);
    }
  });
  if (bench > 0) SDL_SetGPUSwapchainParameters(device, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_WindowSupportsGPUPresentMode(device, window, SDL_GPU_PRESENTMODE_MAILBOX) ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPU_PRESENTMODE_VSYNC);
  const SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(device, window);
  gfx = gpu::make_sdl_gfx(device);
  gpu::sdl_use_text_shaders(*gfx, kTextShaders);
  SDL_Log("keel: %s", gfx->renderer().c_str());

  std::string replay;
  std::size_t size = 0;
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing && replay_named) {
    std::string why;
    if (!platform::mobile_capture::read_input(std::filesystem::path(outbox) / replay_file, replay, why)) return fail(why);
  } else
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 526
#endif
  if (void* text = SDL_LoadFile(replay_file.empty() ? "replay.json" : (outbox + "/" + replay_file).c_str(), &size)) {
    replay.assign(static_cast<const char*>(text), size);
    SDL_free(text);
  }
  if ((replay_run || bench > 0) && replay.empty()) return fail("this APK has no replay in it");
  if (free_frames > 0) replay.clear();
  game = keel_make_game(*gfx, replay);
  if (!game->ok()) return fail(game->error());
  int code = 0;
#ifdef KEEL_MOBILE_CAPTURE
  if (capturing) {
    capture.renderer = gfx->renderer();
    if (game->frame() != 0) capture.error = "the game did not start at tick 0";
    else if (!replay.empty() && (!game->by_replay() || game->replay_done())) capture.error = "the replay cannot start or has no frames";
    bool on = true;
    for (long long tick : capture.request.ticks) {
      while (capture.error.empty() && game->frame() < tick) {
        if ((game->frame() % 60) == 0) {
          pump(on, nullptr, nullptr);
          if (!on || shown.away) { capture.error = "the app was interrupted during capture"; break; }
        }
        if (!replay.empty() && game->replay_done()) { capture.error = "the replay ends before tick " + std::to_string(tick); break; }
        const long long before = game->frame();
        if (replay.empty()) game->step({}); else game->step_replay();
        if (!game->ok()) capture.error = game->error();
        else if (game->frame() != before + 1) capture.error = "the game did not advance one tick";
      }
      if (!capture.error.empty()) break;
      game->draw(capture.request.width, capture.request.height, true);
      if (!game->ok()) { capture.error = game->error(); break; }
      if (!platform::mobile_capture::save_frame(*gfx, game->picture(), outbox, capture, tick)) break;
    }
    std::string why;
    const bool wrote = capture.write(outbox, why);
    if (!wrote) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "keel capture receipt: %s", why.c_str());
    code = capture.error.empty() && wrote ? 0 : 1;
    end_run();
    return code;
  }
#endif
#ifndef KEEL_MOBILE_CAPTURE
#line 535
#endif
  if (free_frames > 0) code = run_free(*gfx, *game, free_frames, w, h);
  else if (replay_run) code = run_replay(*gfx, *game, shots, stop, keep_after, w, h);
  else if (bench > 0) code = run_bench(device, window, *gfx, *game, format, bench, from, w, h);
  else code = run_play(device, window, *gfx, *game, format, hold_at, log_input, shown);
  end_run();
  return code;
}
