// The suite's stand-in for the desktop host inside the editor: it plays a `molten build --target cpp --play` build as
// native/platform/desktop/src/desktop_main.cpp does, with no window, and takes the same lines on stdin. Build it in the
// play build's folder: clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> link_host.cpp
//   v NAME VALUE  keel_tune, and its line, as the host prints it
//   g N           to tick N: from the nearest held state at or before N when that's back or ahead, else a fresh start when
//                 a tuning is waiting or N is behind, as the host's go_to does. States are held with the host's own code
//   d             `tick N` and the game's digest there
//   w             the lines a tape saved now ends with: v, source and proof
//   S FILE        the state here, as molten-state@1, and the host's line
//   L FILE        a state loaded, or refused, and the host's line
//   h             (stand-in only) `held COUNT every K bytes B at T,T,...`: the states held now
// Every tick is one with no input, as a fresh Play is until a key goes down. A start.json beside the build gives tick 0's
// inputs, as the host's start.json does.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>

#include "editor_states.hpp"

int main() {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0, length = 0;
  bool retune = false;
  std::string played;
  std::ifstream start_file("start.json", std::ios::binary);
  const std::string start_text((std::istreambuf_iterator<char>(start_file)), std::istreambuf_iterator<char>());
  mol::JsonReader start_reader(start_text);
  const mol::Json start = start_text.empty() ? mol::Json{} : start_reader.value();
  std::vector<const mol::Json*> first;
  for (const mol::Json& j : start.at("inputs").items) first.push_back(&j);
  keel_editor::States<Held> states;
  const auto hold_state = [&] {
    if (states.due(at)) states.hold(at, [&] { return std::make_unique<Held>(hold(game)); });
  };
  const auto step = [&] {
    one_frame(game, at == 0 ? first : std::vector<const mol::Json*>{});
    at += 1;
    length = std::max(length, at);
    hold_state();
  };
  const auto restart = [&] {
    keel_tune_apply();
    played = keel_tunings();
    retune = false;
    game = Game{};  // A fresh app's game, as plain.app.cpp makes one.
    new_game(game, 1);
    at = 0;
    states.clear();
    hold_state();
  };
  const auto go_to = [&](long long to) {
    long long from = 0;
    const Held* held = retune ? nullptr : states.nearest(to, from);
    if (held != nullptr && (to < at || from > at)) put(game, *held), at = from;
    else if (to < at || retune) restart();
    while (at < to) step();
  };
  new_game(game, 1);
  hold_state();
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "v") {
      std::string name, value;
      words >> name >> value;
      const char* said = "";
      if (keel_tune(name.c_str(), value.c_str(), &said) != 0) retune = true;
      std::printf("%s\n", said);
    } else if (kind == "g") {
      long long to = 0;
      words >> to;
      go_to(to);
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "w") {
      std::istringstream tunings(played);
      for (std::string t; std::getline(tunings, t);) std::printf("v %s\n", t.c_str());
      std::printf("source %s\n", keel_tune_source());
      if (!played.empty()) std::printf("proof false\n");
    } else if (kind == "h") {
      std::string ticks;
      for (long long t = 0; t <= length; t += 1) {
        long long found = -1;
        if (states.nearest(t, found) != nullptr && found == t) ticks += (ticks.empty() ? "" : ",") + std::to_string(t);
      }
      std::printf("held %zu every %lld bytes %zu at %s\n", states.count(), states.every(), states.bytes(), ticks.c_str());
    } else if (kind == "S") {
      std::string file;
      std::getline(words >> std::ws, file);
      const std::string tape = "keel-tape 1 1\n" + (at > 0 ? "r " + std::to_string(at) + " 0 0 0 0 0\n" : std::string());
      std::ofstream(file, std::ios::binary) << keel_state_save(tape.c_str(), played.c_str(), at, game_snapshot(game).c_str());
      std::printf("Saved the state at tick %lld to %s\n", at, file.c_str());
    } else if (kind == "L") {
      std::string file;
      std::getline(words >> std::ws, file);
      std::ifstream in(file, std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      const char *tape = "", *digest = "", *said = "";
      long long tick = 0;
      if (keel_state_load(text.c_str(), &tape, &tick, &digest, &said) == 0) {
        std::printf("Refused the state %s: %s\n", file.c_str(), said);
      } else {
        // The host's tape reader: its length, and its tunings, the only ones it plays with.
        std::istringstream lines(tape);
        std::string magic, rest;
        std::getline(lines, rest);
        long long ticks = 0;
        keel_tune_clear();
        std::string why;
        for (std::string k; lines >> k;) {
          if (k == "r") {
            long long n = 0;
            lines >> n;
            std::getline(lines, rest);
            ticks += n;
          } else if (k == "v") {
            std::string key, value;
            lines >> key >> value;
            const char* line_said = "";
            if (keel_tune(key.c_str(), value.c_str(), &line_said) == 0 && why.empty()) why = std::string(line_said).substr(8);
          }
        }
        if (why.empty()) {
          length = ticks;
          restart();
          go_to(tick);
          if (digest_of(game) != digest) why = "its tables aren't what its tape plays to: the file says digest " + std::string(digest) + ", and its tape gives " + digest_of(game);
        }
        if (why.empty()) std::printf("Loaded the state %s at tick %lld, paused: a starting point, not a proof\n", file.c_str(), at);
        else std::printf("Refused the state %s: %s\n", file.c_str(), why.c_str());
      }
    }
    std::fflush(stdout);
  }
  return 0;
}
