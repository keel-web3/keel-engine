// The suite's stand-in for the desktop host inside the editor: it plays a `molten build --target cpp --play` build as
// native/platform/desktop/src/desktop_main.cpp does, with no window, and takes the same lines on stdin. Build it in the
// play build's folder: clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> link_host.cpp
//   v NAME VALUE  keel_tune, and its line, as the host prints it
//   g N           to tick N, as the host's go_to does. With recording on: from the nearest held state at or before N when
//                 that's back or ahead, else a fresh start when a tuning is waiting or N is behind. Ahead of the tape, it plays
//                 on to N, as a Play does. With recording off: only a fresh start (g 0) or where it is; else the host's line
//   n K           (stand-in only) K ticks played on, as a Play does: kept on the tape only with recording on
//   d             `tick N` and the game's digest there
//   w             the lines a tape saved now ends with: v, source and proof; or the host's refusal with recording off
//   S FILE        the state here, as molten-state@1, and the host's line
//   L FILE        a state loaded, or refused, and the host's line
//   record on|off recording, and the host's line. Off unless the build's molten.json says "record": true, or --record
//   seed N        the scene seed (or random, reroll), and the host's line: a fresh start from tick 0 with it
//   level FILE    keel_level, for a build with a level, and its line; the next g plays it from tick 0
//   P NAME        start, or a level place (NAME.level.json in KEEL_LEVEL_FOLDER, keel_level_place): taken as `level FILE` is,
//                 then tick 0 of it, and the host's line. The host says it with the frame that shows it
//   objects       the Scene's objects (keel_objects), as the host's `objects {...}` line, with no frame
//   draw          (stand-in only) one frame's draw: `shape KEY at X Y Z NODE` for each level shape, then `drawn N`
//   h             (stand-in only) `held COUNT every K bytes B at T,T,...`: the states held now
//   trace ...     the Flow trace (editor_trace.hpp), as the host answers it: a fresh start, a state loaded or a held state put
//                 back ends a subscription with the host's `trace {"reply": "ended"}` line
//   act NAME JSON (stand-in only) a state's action, as a button's press lands between ticks
//   edit on|off   the Scene's edit mode, as the host has it (editor_scene.hpp), with no camera: held at tick 0, where g, n and L
//                 are refused or do nothing; a seed, a level or a tuning starts again from tick 0 and stays in it
// Every tick is one with no input, as a fresh Play is until a key goes down. A start.json beside the build gives tick 0's
// inputs, as the host's start.json does.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>

#include "editor_states.hpp"
#include "editor_trace.hpp"

#ifndef MOLTEN_RECORD
extern "C" int keel_record() { return 0; }
#endif
#ifndef MOLTEN_SCENE_SEED
extern "C" long long keel_level_seed() { return -1; }
extern "C" const char* keel_seed(long long) { return ""; }
#endif
#if !__has_include("molten_level_link.hpp")
extern "C" int keel_level(const char*, const char** said) {
  *said = "Refused the level: this build takes no level: build a game with a `level` line with --play";
  return 0;
}
extern "C" void keel_level_file(const char*) {}
extern "C" int keel_level_place(const char*, const char*, const char**) { return -1; }
#endif

int main(int argc, char** argv) {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  bool recording = keel_record() != 0;
  for (int i = 1; i < argc; i += 1) recording = recording || std::strcmp(argv[i], "--record") == 0;
  long long at = 0, length = 0, tape_from = 0;  // The tape: no-input ticks from tape_from to length, while recording.
  std::unique_ptr<Held> base;
  bool retune = false;
  std::string played;
  bool editing = false;
  long long scene_seed = keel_level_seed();
  const auto run_seed = [&] { return uint32_t(scene_seed >= 0 ? scene_seed : 1); };
  std::ifstream start_file("start.json", std::ios::binary);
  const std::string start_text((std::istreambuf_iterator<char>(start_file)), std::istreambuf_iterator<char>());
  mol::JsonReader start_reader(start_text);
  const mol::Json start = start_text.empty() ? mol::Json{} : start_reader.value();
  std::vector<const mol::Json*> first;
  for (const mol::Json& j : start.at("inputs").items) first.push_back(&j);
  keel_editor::States<Held> states;
  // As the host: each new world stops the trace, and its subscription ends with an `ended` line.
  keel_editor::Trace trace;
  long long world_serial = 0, trace_serial = 0;
  std::string world_why;
  const auto new_world = [&](const char* why) {
    world_serial += 1, world_why = why;
    keel_trace_stop();
  };
  const auto hold_state = [&] {
    if (recording && states.due(at)) states.hold(at, [&] { return std::make_unique<Held>(hold(game)); });
  };
  const auto step = [&] {
    one_frame(game, at == 0 ? first : std::vector<const mol::Json*>{});
    at += 1;
    if (recording) length = std::max(length, at);
    hold_state();
  };
  const auto drop_tape = [&] {
    length = at, tape_from = at;
    base.reset();
    states.clear();
  };
  const auto restart = [&] {
    new_world("a fresh start from tick 0");
    keel_tune_apply();
    played = keel_tunings();
    retune = false;
    game = Game{};  // A fresh app's game, as plain.app.cpp makes one.
    new_game(game, run_seed());
    at = 0;
    if (tape_from > 0) drop_tape();
    if (!recording) length = 0;
    states.clear();
    hold_state();
  };
  // As the host's go_to: empty when it's there, else why not.
  const auto go_to = [&](long long to) -> std::string {
    if (!recording) {
      if (to == at && !retune) return "";
      if (to == 0 || retune) restart();
      if (to == at) return "";
      return "recording is off, so there's no tape to play to it, and it's at tick " + std::to_string(at) + ": `record on` keeps one from here";
    }
    if (to == 0 && tape_from > 0) {
      restart();
      return "";
    }
    if (to < tape_from) return "the tape starts at tick " + std::to_string(tape_from) + ", where recording came on: nothing before it was kept";
    long long from = 0;
    const Held* held = retune ? nullptr : states.nearest(to, from);
    if (held != nullptr && from < tape_from) held = nullptr;
    if (held != nullptr && (to < at || from > at)) put(game, *held), at = from, new_world("a held state put back to go to a tick");
    else if (retune) restart();
    else if (to < at && tape_from > 0) put(game, *base), at = tape_from, new_world("the tape's start put back to go to a tick");
    else if (to < at) restart();
    while (at < to) step();
    return "";
  };
  new_game(game, run_seed());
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
    } else if (kind == "level") {
      std::string path;
      std::getline(words >> std::ws, path);
      std::ifstream in(path, std::ios::binary);
      std::stringstream text;
      text << in.rdbuf();
      const char* said = "";
      if (!in) {
        std::printf("Refused the level: couldn't read %s\n", path.c_str());
      } else {
        keel_level_file(path.c_str());
        if (keel_level(text.str().c_str(), &said) != 0) retune = true;
        std::printf("%s\n", said);
      }
    } else if (kind == "P") {
      // As the host's `P`, for start and a level place; a menu or a scene is the views stand-in's (view_host.cpp).
      std::string name;
      std::getline(words >> std::ws, name);
      const char* said = "";
      const char* folder = std::getenv("KEEL_LEVEL_FOLDER") != nullptr ? std::getenv("KEEL_LEVEL_FOLDER") : "";
      const int level = name == "start" ? -1 : keel_level_place(folder, name.c_str(), &said);
      if (level == 1) retune = true;
      if (name == "start" || level == 1) {
        go_to(0);
        std::printf("Went to the place %s at tick %lld, paused\n", name.c_str(), at);
      } else if (level == 0) {
        std::printf("Couldn't go to the place %s: its level was refused: %s\n", name.c_str(), said);
      } else {
        std::printf("Couldn't go to the place %s: no place called %s is in this build: its places are start\n", name.c_str(), name.c_str());
      }
    } else if (kind == "trace") {
      std::string rest;
      std::getline(words, rest);
      std::printf("%s\n", trace.line(rest, at, game.w.tick, true).c_str());
    } else if (kind == "act") {
      std::string name, value;
      words >> name;
      std::getline(words >> std::ws, value);
      mol::JsonReader reader(value.empty() ? std::string("{}") : value);
      const mol::Json j = reader.value();
      const bool known = do_action(game.w, name, j);
      settle(game.w);
      std::printf("acted %s %s\n", name.c_str(), known ? "true" : "false");
    } else if (kind == "objects") {
      std::printf("objects {\"frame\": 0, %s\n", keel_objects() + 1);
    } else if (kind == "edit") {
      std::string how;
      words >> how;
      if (how == "on") editing = true, go_to(0);
      else if (how == "off") editing = false;
      if (how == "on" || how == "off") std::printf("edit {\"on\": %s, \"tick\": %lld}\n", editing ? "true" : "false", at);
      else std::printf("Refused %s: edit takes on or off\n", line.c_str());
    } else if (kind == "g" && editing) {
      std::printf("Refused %s: edit mode holds tick 0: edit off first\n", line.c_str());
    } else if (kind == "n" && editing) {
      // Held: the host's steps do nothing in edit mode.
    } else if (kind == "L" && editing) {
      std::string file;
      std::getline(words >> std::ws, file);
      std::printf("Refused the state %s: edit mode holds tick 0: edit off first\n", file.c_str());
    } else if (kind == "g") {
      long long to = 0;
      words >> to;
      if (const std::string why = go_to(to); !why.empty()) std::printf("Couldn't go to tick %lld: %s\n", to, why.c_str());
    } else if (kind == "n") {
      long long count = 1;
      words >> count;
      for (long long i = 0; i < count; i += 1) {
        if (recording && at < length) states.drop_after(at), length = at;  // Playing on from back here cuts the tape.
        step();
      }
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "record") {
      std::string word;
      words >> word;
      if (word == "on" && recording) {
        std::printf("Recording on already: the tape holds ticks %lld to %lld\n", tape_from, length);
      } else if (word == "on") {
        recording = true;
        drop_tape();
        if (at > 0) base = std::make_unique<Held>(hold(game));
        hold_state();
        std::printf("Recording on: the tape starts at tick %lld\n", at);
      } else if (recording) {
        const long long had = length - tape_from;
        recording = false;
        drop_tape();
        std::printf("Recording off: the tape of %lld ticks is let go, and nothing is kept until record on\n", had);
      } else {
        std::printf("Recording off already: nothing is kept\n");
      }
    } else if (kind == "seed") {
      std::string word;
      words >> word;
      long long seed = -1;
      std::mt19937 random(std::random_device{}());
      if (word == "random") seed = (long long)random();
      else if (word == "reroll") {
        seed = (long long)random();
        while (seed == (long long)run_seed()) seed = (long long)random();
      } else if (!word.empty() && word.size() <= 10 && word.find_first_not_of("0123456789") == std::string::npos && std::stoll(word) <= 4294967295LL) {
        seed = std::stoll(word);
      }
      if (seed < 0) {
        std::printf("Refused seed %s: a seed is a whole number from 0 to 4294967295, random or reroll\n", word.c_str());
      } else {
        const std::string notes = keel_seed(seed);
        scene_seed = seed;
        drop_tape();
        restart();
        std::printf("Seeded %lld: the world starts again from tick 0%s\n", seed, notes.c_str());
      }
    } else if (kind == "w") {
      if (!recording) {
        std::printf("Couldn't save the tape: recording is off, so there's no tape: `record on` keeps one\n");
      } else {
        std::istringstream tunings(played);
        for (std::string t; std::getline(tunings, t);) std::printf("v %s\n", t.c_str());
        std::printf("source %s\n", keel_tune_source());
        if (!played.empty()) std::printf("proof false\n");
      }
    } else if (kind == "draw") {
      // (stand-in only) a frame's draw, and each level shape it hands the app: `shape KEY at X Y Z NODE`, then `drawn N`.
#ifdef MOLTEN_LEVEL_SHAPES
      static int drawn = 0;
      drawn = 0;
      molten_world::level_draw_shape = [](const std::string& key, const mol::Vec3& p, const std::string& node) {
        std::printf("shape %s at %g %g %g %s\n", key.c_str(), p.x, p.y, p.z, node.c_str());
        drawn += 1;
      };
      molten_world::draw(game.w);
      std::printf("drawn %d\n", drawn);
#else
      molten_world::draw(game.w);
      std::printf("drawn 0\n");
#endif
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
      const bool taped = recording && tape_from == 0;
      const std::string tape = "keel-tape 1 " + std::to_string(run_seed()) + "\n" + (at > 0 ? "r " + std::to_string(at) + " 0 0 0 0 0\n" : std::string());
      const Held now = hold(game);
      const std::string held = held_text(now, game);
      std::ofstream(file, std::ios::binary) << keel_state_save(taped ? tape.c_str() : nullptr, played.c_str(), at, game_snapshot(game).c_str(), held.c_str(), scene_seed);
      std::printf("Saved the state at tick %lld to %s\n", at, file.c_str());
    } else if (kind == "L") {
      std::string file;
      std::getline(words >> std::ws, file);
      std::ifstream in(file, std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      const char *tape = nullptr, *held = nullptr, *tunings = "", *digest = "", *said = "";
      long long tick = 0, seed = -1;
      if (keel_state_load(text.c_str(), &tape, &held, &tunings, &tick, &seed, &digest, &said) == 0) {
        std::printf("Refused the state %s: %s\n", file.c_str(), said);
      } else {
        // As the host: its held game, unless recording is on and it has a tape, which is then played to its tick.
        const Held before = hold(game);
        const long long kept_at = at, kept_length = length, kept_from = tape_from, kept_seed = scene_seed;
        const std::string kept_played = played;
        std::string why;
        keel_tune_clear();
        const bool by_tape = tape != nullptr && (recording || held == nullptr);
        std::istringstream lines(by_tape ? std::string(tape) : std::string(tunings));
        if (by_tape) {
          // The host's tape reader: its length, and its tunings, the only ones it plays with.
          std::string rest;
          std::getline(lines, rest);
          long long ticks = 0;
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
            if (seed >= 0) keel_seed(seed), scene_seed = seed;
            const bool was = recording;
            recording = true;
            tape_from = 0, base.reset();
            restart();
            length = ticks;
            go_to(tick);
            if (digest_of(game) != digest) why = "its tables aren't what its tape plays to: the file says digest " + std::string(digest) + ", and its tape gives " + digest_of(game);
            recording = was;
            if (!recording) drop_tape();
          }
        } else if (held == nullptr) {
          why = "it has neither a tape nor a held game";
        } else {
          for (std::string k, v; lines >> k >> v;) {
            const char* line_said = "";
            if (keel_tune(k.c_str(), v.c_str(), &line_said) == 0 && why.empty()) why = std::string(line_said).substr(8);
          }
          Held h;
          if (why.empty() && !held_read(held, h, game)) why = "its held game isn't one this build reads";
          if (why.empty()) {
            keel_tune_apply();
            played = keel_tunings();
            retune = false;
            if (seed >= 0) keel_seed(seed), scene_seed = seed;
            put(game, h);
            new_world("a state loaded");
            at = tick;
            drop_tape();
            if (recording) base = std::make_unique<Held>(hold(game)), hold_state();
            if (digest_of(game) != digest) why = "its held game isn't what it says: the file says digest " + std::string(digest) + ", and its game gives " + digest_of(game);
          }
        }
        if (why.empty()) {
          std::printf("Loaded the state %s at tick %lld, paused: a starting point, not a proof\n", file.c_str(), at);
        } else {
          keel_tune_clear();
          std::istringstream again(kept_played);
          for (std::string k, v; again >> k >> v;) keel_tune(k.c_str(), v.c_str(), &said);
          if (kept_seed >= 0 && kept_seed != scene_seed) keel_seed(kept_seed);
          keel_tune_apply();
          played = kept_played, scene_seed = kept_seed;
          put(game, before);
          new_world("the game put back after a state was refused");
          at = kept_at, length = kept_length, tape_from = kept_from;
          states.clear();
          std::printf("Refused the state %s: %s\n", file.c_str(), why.c_str());
        }
      }
    }
    if (editing && retune) go_to(0);  // As the host: held at tick 0, a tuning or a level plays it again with its value.
    if (world_serial != trace_serial) {
      trace_serial = world_serial;
      if (const std::string ended = trace.replaced(world_why, at, game.w.tick, true); !ended.empty()) std::printf("%s\n", ended.c_str());
    }
    std::fflush(stdout);
  }
  if (const std::string ended = trace.exit(at, game.w.tick, true); !ended.empty()) std::printf("%s\n", ended.c_str());
  return 0;
}
