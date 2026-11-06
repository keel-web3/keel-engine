// M16: the suite's stand-in for the desktop host's camera lines. It plays a `molten build --target cpp --play` build as
// native/platform/desktop/src/desktop_main.cpp does, with no window, and answers the same lines through the host's own
// editor_cameras.hpp, a frame for each. Build it in the play build's folder:
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> cam_host.cpp
// Lines (each answered in a frame, as the host answers them, with the frame's number where the host puts it):
//   g N           to tick N, from a fresh start when it's behind
//   edit on|off   edit mode, as the host has it: on goes to tick 0
//   cams, cam use|set|blend, objects   as the host answers them (editor_cameras.hpp)
//   f             (stand-in only) a frame: says what the view draws from, `view editor` or `view game EYE LOOK UP FOV`
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

#include "editor_cameras.hpp"

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0, frame = 0;
  bool editing = false;
  keel_editor::GameCams cams;
  const auto restart = [&] {
    game = Game{};
    new_game(game, 1);
    at = 0;
  };
  const auto go_to = [&](long long to) {
    if (to < at) restart();
    while (at < to) one_frame(game, {}), at += 1;
  };
  restart();
  const auto view = [&] {
    frame += 1;
    double f[11];
    if (!cams.view(editing, f)) return std::string(cams.editor_view(editing) ? "view editor" : "view app");
    char b[256];
    std::snprintf(b, sizeof b, "view game %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g", f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9]);
    return std::string(b);
  };
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string verb, how;
    words >> verb >> how;
    if (verb == "g") {
      go_to(std::atoll(how.c_str()));
      continue;
    }
    if (verb == "edit") {
      editing = how == "on";
      cams.editing(editing);
      if (editing) go_to(0), restart();
      std::printf("edit {\"on\": %s, \"tick\": %lld}\n", editing ? "true" : "false", at);
      continue;
    }
    if (verb == "f") {
      std::printf("%s\n", view().c_str());
      continue;
    }
    const std::string no = std::to_string(frame + 1);
    if (verb == "objects") {
      std::printf("%s\n", ("objects {\"frame\": " + no + ", " + keel_editor::GameCams::with_cameras(keel_objects()).substr(1)).c_str());
      view();
      continue;
    }
    std::string said;
    if (verb == "cams") {
      cams.line(line, editing, said);
      std::printf("cams {\"frame\": %s, %s\n", no.c_str(), said.substr(6).c_str());
    } else if (cams.line(line, editing, said)) {
      std::printf("%s\n", said.rfind("cam {", 0) == 0 ? ("cam {\"frame\": " + no + ", " + said.substr(5)).c_str() : said.c_str());
    } else {
      std::printf("Refused %s: the stand-in takes g, edit, cams, cam use|set|blend, objects and f\n", line.c_str());
    }
    std::printf("%s\n", view().c_str());
    std::fflush(stdout);
  }
  return 0;
}
