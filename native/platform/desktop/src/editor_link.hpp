// The editor's Play: with KEEL_EDITOR_FRAMES set, the game draws for the KEEL editor instead of its own window. [private]
// Frames go into that file: 16 words of header (frame number, width, height), then BGRA rows, top first, as the editor's
// viewport writes them on Linux. Keys, clicks and size come in on stdin, a line each:
//   k 1 Left     a key down by SDL scancode name (k 0 for up)
//   c 0.5 0.25   a click, as a fraction of the picture
//   s 1280 720   the size the editor shows it at
//   p 1          pause (p 0 runs again)
//   n            one tick, while paused
//   g 600        go to that tick of what's been played: back means a fresh start and the tape played again, fast
//   d            print the game's state, with its digest, as a line on stdout
//   w /a/b.tape  save the tape there; l /a/b.tape opens one and goes to its start, paused (the rest of the line is the path)
//   v NAME VALUE a play build's tunable, from tunables.json, takes VALUE from tick 0: the next g plays from a fresh start with it.
//                It prints "Tuned KEY to VALUE: ..." or "Refused v NAME VALUE: why". `v NAME` alone puts the source's back
//   level /a/b.level.json  a play build's level (molten-level@1) is read, and the next g plays it from tick 0, as after a v.
//                It prints "Took the level: ..." or "Refused the level: why" (the rest of the line is the path)
//   S /a/b.state save the state here: a play build's tick, its tape and tunings up to it, and its tables, as molten-state@1
//   L /a/b.state load one, paused at its tick. A state saved from other sources is refused, with a line saying why
//                A state is a starting point, never a proof: only a tape from tick 0 proves. (editor_states.hpp: a play build's
//                `g` puts back a state held every 300 ticks and steps on from it, the same tick for tick as playing from 0.)
//   record on    keep a tape from here: the ticks played, their held states, and the taps. `record off` lets it go, and keeps
//                none. Off is how a play build starts unless its molten.json says "record": true (or --record). It prints
//                "Recording on: ..." or "Recording off: ...". With it off, `g` reaches only tick 0 and where it is, and `w`
//                and `l` are refused; S and L still work, since a state holds the game itself
//   seed 42      the scene seed: the world starts again from tick 0, with every generator of the level drawing from 42 and
//                `event begin` given 42, as a build of the level with "seed": 42 would. `seed random` and `seed reroll` (a
//                new one, never the one it has) pick it. It prints "Seeded N: the world starts again from tick 0", then
//                "; nothing fits KIND KEY: why" for each thing with no valid spot at N, or "Refused seed X: why"
//   C tiles-8    draw as that class (or a machine molten.json enables): its size, colours and lines, from views.json. The game
//                plays on as it was, so its digest doesn't change. It prints "class {JSON}" (the same as views.json's) or
//                "Refused the class NAME: why". `C` alone says the class it draws as now. KEEL_EDITOR_CLASS or --class C at the
//                start does the same (editor_view.hpp)
//   ? 80 72      what's at that pixel of the picture, in its own size (a class view's is its machine's): it prints
//                `at 80 72 {"frame":F,"tick":T,"width":W,"height":H,"id":..,"what":"draw","table":"Ship","module":..,"file":..,
//                "line":..,"path":..,"row":2}`, or `"table": null` and why, answered in frame F, the one written with it
//   P Rest       go to a place (`molten places`): `start` is tick 0; a screen (a menu) or a scene (`P play.mode == rest`) is the
//                first tick of the tape where it shows, the tape played on from where it is if it hasn't shown yet. It prints
//                "Went to the place NAME at tick T, paused" in the frame showing it, or "Couldn't go to the place NAME: why".
//                A level place (NAME.level.json beside the entry) is taken as `level FILE` takes it, and goes to its tick 0
//   ui off       the UI layer (M17) not drawn, `ui on` drawn again, `ui` alone says which: "ui {"on": false}". It routes and
//                holds focus either way, and is never the game's state. A game with no layer refuses it
//   kit          the UI kit (M18) the layer draws from: `kit seed N`, `kit family F` and `kit reroll` preview another, `kit
//                game` goes back to the theme's; each says "kit {"family", "seed", "digest", ..}". A game with no kit refuses it
//   edit on, cam ..., objects, sel ID   the Scene: the game held at tick 0 and drawn from an editor camera, its objects and
//                a selection's outline (editor_scene.hpp has each line and its reply). A game on the UI layer adds its screen
//                layer's elements: `? X Y` over one says its {"id": "ui:SCREEN.PART", "layer": "ui", "rect": ..}, `objects`
//                lists them with the game's ("what": "ui"), and `sel ui:ID` outlines its rect
//   cams, cam use|set|blend   the game's own cameras (M16): list them, look through one, tune one, preview a blend
//                (editor_cameras.hpp has each line and its reply)
//   feed, view, engine {...}, ext   the editor's extensions (M19, keel-editor-ext@1): a play build's feeds of game data,
//                debug views on their own layer, engine.* commands as JSON, and extensions loaded live (editor_ext.hpp has
//                each line and its reply)
//   trace on|poll|off   the Flow trace (E5, keel-flow-trace@1): a play build's rules run, the values on its graph's edges
//                and the events fired, a sample a tick, while it plays. It never pauses or changes the game
//                (editor_trace.hpp has each line and its reply; compiler/docs/flow-trace.md the contract)
// The frame file is the editor's (editor_frames.hpp): deleted or cut short before the app stops, the app writes no more and
// stops as it does when stdin closes, with quitBy "frame file gone", never a bus error or a crash report.
// Header words 3 and 4 are the tick shown and how many ticks the tape holds. Words 1 and 2 are the picture's own size: a
// class view's is its machine's screen, whatever `s` says.
// POSIX only for now: Windows keeps its own window.
#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <csignal>
#include <cstdio>

#include "editor_frames.hpp"

namespace keel_editor {

class Link {
 public:
  static Link* from_env() {
#if defined(_WIN32)
    return nullptr;
#else
    const char* file = std::getenv("KEEL_EDITOR_FRAMES");
    return file != nullptr && *file != 0 ? new Link(file) : nullptr;
#endif
  }

  /** What the game reads instead of SDL's own keyboard state. */
  const bool* keys() const { return keys_; }
  int width() const { return width_.load(); }
  int height() const { return height_.load(); }
  /** True once since the last call if a key went down, so a replay hands over as it does for real keys. */
  bool pressed() { return pressed_.exchange(false); }
  /** Clicks since the last call, as fractions of the picture. */
  std::vector<std::pair<float, float>> clicks() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(clicks_, {});
  }
  /** The editor is done with us: it closed the link (stdin), or its frame file went (lost). */
  bool gone() const { return gone_.load() || lost_.load(); }
  bool paused() const { return paused_.load(); }
  /** Ticks asked for one at a time while paused. */
  int steps() { return steps_.exchange(0); }
  /** The tick asked for since the last call, or -1. */
  long long seek() { return seek_.exchange(-1); }
  /** A tape to save to, or to open, since the last call: empty if none. */
  std::string save_to() { std::lock_guard<std::mutex> l(lock_); return std::exchange(save_to_, {}); }
  std::string open_from() { std::lock_guard<std::mutex> l(lock_); return std::exchange(open_from_, {}); }
  /** A state to save to, or to load, since the last call: empty if none. */
  std::string state_to() { std::lock_guard<std::mutex> l(lock_); return std::exchange(state_to_, {}); }
  std::string state_from() { std::lock_guard<std::mutex> l(lock_); return std::exchange(state_from_, {}); }
  /** Pauses as `p 1` does: a state loads paused. */
  void pause() { paused_ = true; }
  /** True once if the editor asked for the game's state. */
  bool asked() { return asked_.exchange(false); }
  /** Tunings asked for since the last call, in order: a name and a value, empty to put the source's back. */
  std::vector<std::pair<std::string, std::string>> tunings() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(tunings_, {});
  }
  /** Pixels asked about since the last call, in the picture's own pixels. */
  std::vector<std::pair<int, int>> picks() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(picks_, {});
  }
  /** Places asked for since the last call, in order, by name. */
  std::vector<std::string> places() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(places_, {});
  }
  /** The Scene's lines since the last call (editor_scene.hpp), whole: edit, cam, cams, objects and sel. */
  std::vector<std::string> scene() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(scene_, {});
  }
  /** Runs again, as `p 0` does: `edit off` plays. */
  void run() { paused_ = false; }
  /** Ticks to take one at a time while paused, as `n` asks: an extension's step op. */
  void step(int n) { steps_ += n; }
  /** The extensions' lines since the last call (editor_ext.hpp), whole: feed, view, engine and ext. */
  std::vector<std::string> ext() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(ext_, {});
  }
  /** The Flow trace's lines since the last call (editor_trace.hpp), each the rest after `trace`. */
  std::vector<std::string> traces() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(traces_, {});
  }
  /** The frames written so far: the last one's number. */
  std::uint32_t frames() const { return out_.frames(); }
  /** Classes asked for since the last call, in order: a name, or empty to ask which. */
  std::vector<std::string> classes() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(classes_, {});
  }

  /** `record on` and `record off` since the last call, in order: true for on. */
  std::vector<bool> records() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(records_, {});
  }
  /** `seed` lines since the last call, in order: the rest of the line, such as "42", "random" or "reroll". */
  std::vector<std::string> seeds() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(seeds_, {});
  }

  /** Level files sent since the last call, in order. */
  std::vector<std::string> levels() {
    std::lock_guard<std::mutex> l(lock_);
    return std::exchange(levels_, {});
  }

  /** One frame, rows top first in RGBA, into the frame file (editor_frames.hpp). Once the file is deleted or cut short
      under the app, nothing more is written and gone() is true: the app stops as when the editor closes the link. */
  void show(const std::vector<std::uint8_t>& rgba, int w, int h, long long tick, long long length) {
    if (!out_.show(rgba, w, h, tick, length) && !out_.lost().empty() && !lost_.exchange(true)) {
      std::fprintf(stderr, "keel: %s: the editor is done with this run, so it stops\n", out_.lost().c_str());
    }
  }
  /** Why the app stopped on its own, when the frame file went: "" if it didn't. */
  std::string lost() const { return lost_.load() ? out_.lost() : std::string(); }

 private:
  explicit Link(std::string file) : out_(std::move(file)) {
#if !defined(_WIN32)
    // The editor can close our stdout before we stop: a reply written then fails, and doesn't kill the app.
    signal(SIGPIPE, SIG_IGN);
#endif
    std::thread([this] {
      std::string kind;
      while (std::cin >> kind) {
        if (kind == "k") {
          int down = 0;
          std::string name;
          std::cin >> down >> name;
          const SDL_Scancode code = SDL_GetScancodeFromName(name.c_str());
          if (code != SDL_SCANCODE_UNKNOWN) keys_[code] = down != 0;
          if (down) pressed_ = true;
        } else if (kind == "c") {
          float x = 0, y = 0;
          std::cin >> x >> y;
          std::lock_guard<std::mutex> l(lock_);
          clicks_.emplace_back(x, y);
        } else if (kind == "p") {
          int on = 0;
          std::cin >> on;
          paused_ = on != 0;
        } else if (kind == "n") {
          steps_ += 1;
        } else if (kind == "w" || kind == "l") {
          std::string file;
          std::getline(std::cin >> std::ws, file);
          std::lock_guard<std::mutex> l(lock_);
          (kind == "w" ? save_to_ : open_from_) = file;
        } else if (kind == "level") {
          std::string file;
          std::getline(std::cin >> std::ws, file);
          std::lock_guard<std::mutex> l(lock_);
          levels_.push_back(file);
        } else if (kind == "record" || kind == "seed") {
          std::string rest, word;
          std::getline(std::cin, rest);
          std::istringstream(rest) >> word;
          std::lock_guard<std::mutex> l(lock_);
          if (kind == "seed") seeds_.push_back(word);
          else if (word == "on" || word == "off") records_.push_back(word == "on");
        } else if (kind == "S" || kind == "L") {
          std::string file;
          std::getline(std::cin >> std::ws, file);
          std::lock_guard<std::mutex> l(lock_);
          (kind == "S" ? state_to_ : state_from_) = file;
        } else if (kind == "v") {
          std::string rest, name, value;
          std::getline(std::cin, rest);
          std::istringstream words(rest);
          words >> name >> value;
          std::lock_guard<std::mutex> l(lock_);
          tunings_.emplace_back(name, value);
        } else if (kind == "?") {
          int x = 0, y = 0;
          std::cin >> x >> y;
          std::lock_guard<std::mutex> l(lock_);
          picks_.emplace_back(x, y);
        } else if (kind == "C") {
          std::string rest, name;
          std::getline(std::cin, rest);
          std::istringstream(rest) >> name;
          std::lock_guard<std::mutex> l(lock_);
          classes_.push_back(name);
        } else if (kind == "P") {
          std::string name;
          std::getline(std::cin >> std::ws, name);
          while (!name.empty() && (name.back() == ' ' || name.back() == '\r')) name.pop_back();
          std::lock_guard<std::mutex> l(lock_);
          places_.push_back(name);
        } else if (kind == "edit" || kind == "cam" || kind == "cams" || kind == "objects" || kind == "sel" || kind == "ui" || kind == "kit") {
          // The Scene's lines (EU, editor_scene.hpp), whole, in order: the host answers each in a frame.
          std::string rest;
          std::getline(std::cin, rest);
          std::lock_guard<std::mutex> l(lock_);
          scene_.push_back(kind + rest);
        } else if (kind == "feed" || kind == "view" || kind == "engine" || kind == "ext") {
          // The extensions' lines (M19, editor_ext.hpp), whole: an engine line's JSON is read there, never split here.
          std::string rest;
          std::getline(std::cin, rest);
          std::lock_guard<std::mutex> l(lock_);
          ext_.push_back(kind + rest);
        } else if (kind == "trace") {
          std::string rest;
          std::getline(std::cin, rest);
          std::lock_guard<std::mutex> l(lock_);
          traces_.push_back(rest);
        } else if (kind == "d") {
          asked_ = true;
        } else if (kind == "g") {
          long long to = 0;
          std::cin >> to;
          seek_ = std::max(0LL, to);
        } else if (kind == "s") {
          int w = 0, h = 0;
          std::cin >> w >> h;
          if (w > 0 && h > 0) width_ = w & ~1, height_ = h & ~1;
        }
      }
      gone_ = true;  // The editor closed the pipe: it's done with us.
    }).detach();
  }

  FrameFile out_;
  bool keys_[SDL_SCANCODE_COUNT] = {};
  std::atomic<int> width_{1280}, height_{720};
  std::atomic<bool> pressed_{false}, gone_{false}, paused_{false}, asked_{false};
  std::atomic<int> steps_{0};
  std::atomic<long long> seek_{-1};
  std::mutex lock_;
  std::vector<std::pair<float, float>> clicks_;
  std::vector<std::pair<std::string, std::string>> tunings_;
  std::vector<std::string> classes_, places_, scene_, ext_, traces_;
  std::vector<std::pair<int, int>> picks_;
  std::vector<std::string> levels_;
  std::vector<bool> records_;
  std::vector<std::string> seeds_;
  std::string save_to_, open_from_, state_to_, state_from_;
  std::atomic<bool> lost_{false};
};

}  // namespace keel_editor
