// gfx_smoke's MeshPass frame in an app: SDL's Vulkan needs a real Android process to find its window system, so this can't be a bare binary.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <string>

#undef main
#define main keel_smoke_main
#include "../../../gpu/test/gfx_smoke.cpp"
#undef main
#define main SDL_main

int main(int, char**) {
  const std::string dir = SDL_GetAndroidInternalStoragePath();
  // Its report goes to a file adb can read.
  std::freopen((dir + "/smoke.txt").c_str(), "w", stdout);
  std::string out = dir, flag = "--out", backend = "--backend", sdl = "sdl";
  char* argv[] = {out.data(), flag.data(), out.data(), backend.data(), sdl.data()};
  const int code = keel_smoke_main(5, argv);
  std::printf("exit %d\n", code);
  std::fflush(stdout);
  return code;
}
