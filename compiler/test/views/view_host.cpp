// The suite's stand-in for the desktop host's class views: it plays a `molten build --target cpp --play` build of the views
// game as native/platform/desktop/src/desktop_main.cpp does, with no window, and draws each frame the way the app does for a
// class, through the play build's keel_view_* calls and the host's own editor_view.hpp. Its picture is game.host.hpp's
// canvas, where the app's is the GPU's. Build it in the play build's folder:
//   clang++ -std=c++20 -ffp-contract=off -I. -I<native/platform/desktop/src> view_host.cpp
// KEEL_EDITOR_CLASS (or --class C) draws as that class from the start, and KEEL_EDITOR_FRAMES is the frame file. Lines:
//   g N        to tick N, from a fresh start when it's behind
//   d          `tick N` and the digest
//   C NAME     draw as NAME, with the host's line; `C` alone says the class again
//   s W H      the editor's size, for a view drawn at it
//   ? X Y      what's at that pixel of the next frame, as the host answers it, with the host's own pick_call; then that frame
//   P NAME     to a place, as the host goes: start is tick 0, a menu or scene the first tick played so far where it shows
//   edit on|off, cam ..., objects, sel ID   the Scene, as editor_scene.hpp has them; objects, sel and cam frame are said
//              with the next frame (f). The stand-in's editor camera looks at the field face on, +y up as a 3D camera has it
//              (so its edit view is the game's upside down): yaw and pitch don't turn it
//   f          (stand-in only) draw a frame and write it to the frame file, as the host does each frame. Frames are 1/60 s
//              apart on the outline's clock (keel_editor::OutlinePace), whatever the real time
//   o          (stand-in only) `outlines {"whole": W, "quick": Q, "trace": T, "ringed": N}`: how often the selection's ring
//              was drawn again, whole, quick and from its triangles, and how many pixels of ring the last frame painted
// Built against chase/ (a game whose camera is its player's `show eye`, game.host.hpp's VIEWS_CANVAS_DEFERRED), a frame's
// other draws hold the camera its picture was drawn from, as the host does with App::game_camera and view_from.
#define main molten_run_main
#include "game.cpp"
#undef main

#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>
#include <utility>
#include <string>

#include "editor_scene.hpp"
#include "editor_view.hpp"

int main(int argc, char** argv) {
  using namespace molten_game;
  static Game game;
  the_game = &game;
  long long at = 0, frame = 0;
  int editor_w = 1280, editor_h = 720;
  std::string class_said;
  const auto draw_as = [&](const std::string& name) {
    const char* said = "";
    if (keel_view_class(name.c_str(), &said) != 0) class_said = said, std::printf("class %s\n", said);
    else std::printf("Refused the class %s: %s\n", name.c_str(), said);
  };
  std::string first;
  for (int i = 1; i + 1 < argc; i += 1) {
    if (std::strcmp(argv[i], "--class") == 0) first = argv[i + 1];
  }
  if (first.empty() && std::getenv("KEEL_EDITOR_CLASS") != nullptr) first = std::getenv("KEEL_EDITOR_CLASS");
  if (!first.empty()) draw_as(first);
  std::fflush(stdout);
  const char* frames = std::getenv("KEEL_EDITOR_FRAMES");
  const auto restart = [&] {
    game = Game{};
    new_game(game, 1);
    at = 0;
  };
  long long played = 0;  // The stand-in's tape: every tick played so far, with no inputs.
  const auto go_to = [&](long long to) {
    if (to < at) restart();
    while (at < to) one_frame(game, {}), at += 1;
    played = std::max(played, at);
  };
  // One draw of the game into the canvas, as App::draw is one into its texture: with keel_view_begin's census and skip.
  const auto raw = [&](int w, int h, int census, long long from, long long to) {
    keel_view_begin(census, from, to);
    views_canvas::clear(w, h);
    molten_world::draw(game.w);
#ifdef VIEWS_CANVAS_DEFERRED
    views_canvas::flush();
#endif
    return views_canvas::rgba;
  };
  // App::drawn_screen's: where the draw's triangles land, worked out with no picture. Only a deferred canvas can say.
  const auto drawn_screen = [&](int w, int h, std::vector<float>& xy) {
#ifdef VIEWS_CANVAS_DEFERRED
    views_canvas::clear(w, h);
    molten_world::draw(game.w);
    views_canvas::trace(xy);
    return true;
#else
    (void)w, (void)h, (void)xy;
    return false;
#endif
  };
  std::vector<std::pair<int, int>> picks;
  // The Scene: held at tick 0 while editing, drawn from the editor camera; the stand-in's game camera is the whole field.
  bool editing = false;
  keel_editor::SceneCamera scam;
  scam.target[0] = 500, scam.target[1] = 500, scam.pitch = 0, scam.distance = 500 / std::tan(M_PI / 6);
  int sel_kind = -1;
  long long sel_row = 0, sel_at = -1;
  std::string sel_said, sel_id;
  // The ring, drawn again as the host draws it (OutlinePace), on the frames' clock.
  keel_editor::Ring sel_ring;
  keel_editor::OutlinePace pace;
  int wholes = 0, quicks = 0, traces = 0, sel_waiting = 0, last_ringed = 0;
  bool traced_ok = false;
  std::string traced_for;
  std::vector<float> xy;
  struct Ask {
    std::string what, line;
    int kind;
    long long row;
    std::string said;  // A frame's reply, worked out when the line came, as the host does.
  };
  std::vector<Ask> asks;
  const auto aim = [&] { views_canvas::cx = scam.target[0], views_canvas::cy = scam.target[1], views_canvas::half = scam.distance * std::tan(scam.fov * M_PI / 360); };
  const auto draw = [&](int& w, int& h) {
    int depth = 24, colours = 0;
    keel_view_size(&w, &h, &depth, &colours);
    if (w <= 0 || h <= 0) w = editor_w, h = editor_h;
    std::vector<uint8_t> rgba = raw(w, h, picks.empty() ? 0 : 1, 0, 0);
    std::vector<uint8_t> without, alone, bare, mask;
    int box[4] = {0, 0, 0, 0};
    const auto outline_of = [&](int kind, long long row, bool quick) {  // As the host does: the object alone against nothing at all.
      if (!quick) keel_view_hide(kind, row), without = raw(w, h, 0, 0, 0);
      keel_view_only(kind, row);
      alone = raw(w, h, 0, 0, 0);
      keel_view_only(-2, 0);
      bare = raw(w, h, 0, 0, 0);
      keel_view_only(-1, 0);
      static const std::vector<uint8_t> none;
      return keel_editor::mask_alone(quick ? none : rgba, quick ? none : without, alone, bare, w, h, mask, box);
    };
    // The frame's own camera, held for its other draws, as the host does (App::game_camera, then view_from).
    std::string pin_key;
#ifdef VIEWS_CANVAS_DEFERRED
    const bool pinned = !editing;
    if (pinned) {
      views_canvas::held = true, views_canvas::hx = views_canvas::last_x, views_canvas::hy = views_canvas::last_y;
      pin_key = std::to_string(views_canvas::hx) + ' ' + std::to_string(views_canvas::hy);
    }
#endif
    std::vector<std::string> said;
    for (const Ask& a : std::exchange(asks, {})) {
      if (a.what == "objects") said.push_back("objects {\"frame\": " + std::to_string(frame + 1) + ", " + std::string(keel_objects()).substr(1));
      if (a.what == "frame") said.push_back("cam " + scam.json().insert(1, "\"frame\": " + std::to_string(frame + 1) + ", " + a.said));
      if (a.what == "sel") said.push_back("sel ");
    }
    const long long calls = keel_view_calls();
    for (const auto& [x, y] : picks) {
      std::string thing, why = "nothing the game draws is there";
      if (x < 0 || y < 0 || x >= w || y >= h) {
        why = "it's outside the " + std::to_string(w) + "x" + std::to_string(h) + " picture";
      } else {
        const long long call = keel_editor::pick_call(calls, keel_editor::pixel_at(rgba, w, x, y), [&](long long from, long long to) { return keel_editor::pixel_at(raw(w, h, 0, from, to), w, x, y); });
        thing = keel_view_thing(call);
      }
      std::printf("at %d %d %s\n", x, y, keel_editor::picked(frame + 1, at, w, h, thing, why).c_str());
    }
    picks.clear();
    // The ring, as the host keys and paces it: whole for a new selection and once still for 100 ms, quick every 250 ms
    // while the camera or the tick moves, the last one painted between.
    std::string key, ident;
    if (!sel_id.empty()) {
      key = (pin_key.empty() ? scam.json() : pin_key) + std::to_string(editing) + ' ' + sel_id + ' ' + std::to_string(at) + ' ' + std::to_string(w) + 'x' + std::to_string(h) + ' ' + std::to_string(depth) + ' ' + std::to_string(colours);
      ident = sel_id + ' ' + std::to_string(w) + 'x' + std::to_string(h) + ' ' + std::to_string(depth) + ' ' + std::to_string(colours);
    }
    const double now = double(frame) * 1000.0 / 60.0;
    if (const auto how = pace.due(key, ident, now, traced_ok && traced_for == ident); how != keel_editor::OutlinePace::keep) {
      if (at != sel_at) {
        const char* text = "";
        int k = -1;
        long long r = 0;
        sel_kind = keel_object_find(sel_id.c_str(), &k, &r, &text) != 0 ? k : -1;
        sel_row = r, sel_at = at;
        if (sel_kind >= 0) sel_said = text;
      }
      // As the host: the object's triangles where the app says they land (1, 0 with none in the picture, -1 it can't say).
      int tr = -1;
      if (sel_kind >= 0 && (how == keel_editor::OutlinePace::trace || how == keel_editor::OutlinePace::whole)) {
        keel_view_only(sel_kind, sel_row);
        traced_ok = drawn_screen(w, h, xy), traced_for = ident;
        keel_view_only(-1, 0);
        if (traced_ok) tr = keel_editor::mask_triangles(xy, w, h, mask, box) ? 1 : 0;
      }
      bool ring = false;
      if (tr >= 0 && how == keel_editor::OutlinePace::whole) {
        ring = tr == 1;
        if (ring) keel_view_hide(sel_kind, sel_row), without = raw(w, h, 0, 0, 0), keel_view_only(-1, 0), ring = keel_editor::mark_covered(rgba, without, w, h, mask, box);
      } else if (tr >= 0) {
        ring = tr == 1;
      } else {
        ring = sel_kind >= 0 && outline_of(sel_kind, sel_row, how == keel_editor::OutlinePace::quick);
      }
      if (ring) sel_ring = keel_editor::ring_of(mask, w, h, box);
      pace.drawn(how, key, ident, now, ring);
      (how == keel_editor::OutlinePace::quick ? quicks : how == keel_editor::OutlinePace::trace ? traces : wholes) += 1;
    }
#ifdef VIEWS_CANVAS_DEFERRED
    views_canvas::held = false;
#endif
    keel_editor::cut_colours(rgba, depth, colours);
    int faint = 0;
    const int ringed = pace.ready(ident) && pace.has ? keel_editor::paint_ring(rgba, sel_ring, &faint) : 0;
    last_ringed = ringed;
    sel_waiting += int(std::erase(said, std::string("sel ")));
    if (sel_waiting > 0 && (key.empty() || pace.ready(ident))) said.insert(said.end(), std::size_t(std::exchange(sel_waiting, 0)), std::string("sel "));
    for (std::string& l : said) {
      if (l == "sel ") l = "sel {\"frame\": " + std::to_string(frame + 1) + ", \"outlined\": " + std::to_string(ringed) + ", \"behind\": " + std::to_string(faint) + ", \"object\": " + sel_said + "}";
      std::printf("%s\n", l.c_str());
    }
    return rgba;
  };
  restart();
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "edit" || kind == "cam" || kind == "objects" || kind == "sel") {
      std::string how;
      words >> how;
      const auto find = [&](const std::string& id, int& k, long long& r, std::string& out) {
        const char* text = "";
        const int found = keel_object_find(id.c_str(), &k, &r, &text);
        out = text;
        return found != 0;
      };
      if (kind == "edit" && how == "on") {
        editing = true, go_to(0), views_canvas::cam = true, aim();
        std::printf("edit {\"on\": true, \"tick\": %lld, \"camera\": \"editor\", \"cam\": %s}\n", at, scam.json().c_str());
      } else if (kind == "edit" && how == "off") {
        editing = false, views_canvas::cam = false;
        std::printf("edit {\"on\": false, \"tick\": %lld}\n", at);
      } else if (kind == "cam" && how == "frame") {
        std::string id, out;
        words >> id;
        int k = -1;
        long long r = 0;
        double p[3];
        if (!find(id, k, r, out)) std::printf("Refused %s: %s\n", line.c_str(), out.c_str());
        else {
          // The stand-in's drawn_box: one draw with only the object's lines, its boxes' triangles gathered, nothing painted.
          int w = 0, h = 0, depth = 24, colours = 0;
          keel_view_size(&w, &h, &depth, &colours);
          if (w <= 0 || h <= 0) w = editor_w, h = editor_h;
          static const double world[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
          double axes[9], lo[3], hi[3], at[3], to[3];
          keel_editor::view_axes(scam, axes);
          const auto gather = [&](const double* along, double* l, double* h) {
            for (int i = 0; i < 9; i += 1) views_canvas::axes[i] = along[i];
            keel_view_begin(0, 0, 0);
            keel_view_only(k, r);
            views_canvas::boxing = true, views_canvas::boxed = 0;
            molten_world::draw(game.w);
            views_canvas::boxing = false;
            keel_view_only(-1, 0);
            for (int i = 0; i < 3; i += 1) l[i] = views_canvas::lo[i], h[i] = views_canvas::hi[i];
          };
          gather(axes, lo, hi);
          gather(world, at, to);
          std::string from = "triangles", why;
          if (views_canvas::boxed == 0 || !keel_editor::fit_box(scam, lo, hi, w, h)) {
            const std::size_t pos = out.find("\"pos\": ");
            const double rad = keel_editor::radius_of(out);
            if (pos == std::string::npos || !keel_editor::three_of(out.substr(pos + 7), p)) {
              std::printf("Refused %s: %s draws no triangles and has no pos to frame\n", line.c_str(), id.c_str());
              std::fflush(stdout);
              continue;
            }
            for (int q = 0; q < 3; q += 1) {
              const double along = axes[q * 3] * p[0] + axes[q * 3 + 1] * p[1] + axes[q * 3 + 2] * p[2];
              lo[q] = along - rad, hi[q] = along + rad, at[q] = p[q] - rad, to[q] = p[q] + rad;
            }
            keel_editor::fit_box(scam, lo, hi, w, h);
            from = "pos", why = id + " draws no triangles here: its pos with a radius of its scale, else 1";
          }
          if (editing) aim();
          std::ostringstream o;
          o.precision(9);
          o << "\"framed\": \"" << id << "\", \"from\": \"" << from << "\", \"box\": {\"min\": [" << at[0] << ", " << at[1] << ", " << at[2] << "], \"max\": [" << to[0] << ", " << to[1] << ", " << to[2] << "]}, ";
          if (!why.empty()) o << "\"why\": \"" << why << "\", ";
          asks.push_back({"frame", line, k, r, o.str()});
        }
      } else if (kind == "cam") {
        std::vector<double> n;
        for (double x; words >> x;) n.push_back(x);
        const std::string why = how.empty() ? "" : keel_editor::move_camera(scam, how, n);
        if (!why.empty()) std::printf("Refused %s: %s\n", line.c_str(), why.c_str());
        else std::printf("cam %s\n", scam.json().c_str());
        if (editing) aim();
      } else if (kind == "objects") {
        asks.push_back({"objects", line, -1, 0});
      } else if (kind == "sel" && how.empty()) {
        sel_kind = -1, sel_id.clear();
        std::printf("sel null\n");
      } else if (kind == "sel") {
        int k = -1;
        long long r = 0;
        if (!find(how, k, r, sel_said)) std::printf("Refused %s: %s\n", line.c_str(), sel_said.c_str()), sel_kind = -1, sel_id.clear();
        else sel_kind = k, sel_row = r, sel_id = how, sel_at = at, asks.push_back({"sel", line, k, r});
      } else {
        std::printf("Refused %s: edit takes on or off\n", line.c_str());
      }
    } else if (kind == "g" && editing) {
      std::printf("Refused %s: edit mode holds tick 0: edit off first\n", line.c_str());
    } else if (kind == "g") {
      long long to = 0;
      words >> to;
      go_to(to);
    } else if (kind == "d") {
      std::printf("tick %lld %s\n", at, digest_of(game).c_str());
    } else if (kind == "C") {
      std::string name;
      words >> name;
      if (!name.empty()) draw_as(name);
      else std::printf("class %s\n", class_said.c_str());
    } else if (kind == "?") {
      int x = 0, y = 0;
      words >> x >> y;
      picks.emplace_back(x, y);
    } else if (kind == "P") {
      std::string name, why;
      std::getline(words >> std::ws, name);
      int place = -1;
      std::string names = "start";
      for (int i = 0; i < keel_place_count(); i += 1) {
        names += std::string(", ") + keel_place_name(i);
        if (name == keel_place_name(i)) place = i;
      }
      if (name != "start" && place < 0) why = "no place called " + name + " is in this build: its places are " + names;
      if (why.empty()) {
        const long long was = at;
        go_to(0);
        if (place >= 0) {
          while (!keel_place_shows(place) && at < played) one_frame(game, {}), at += 1;
          if (!keel_place_shows(place)) why = "it doesn't show in the tape's " + std::to_string(played) + " ticks: play on to it, or open a tape that gets there", go_to(was);
        }
      }
      std::printf("%s\n", why.empty() ? ("Went to the place " + name + " at tick " + std::to_string(at) + ", paused").c_str() : ("Couldn't go to the place " + name + ": " + why).c_str());
    } else if (kind == "o") {
      std::printf("outlines {\"whole\": %d, \"quick\": %d, \"trace\": %d, \"ringed\": %d}\n", wholes, quicks, traces, last_ringed);
    } else if (kind == "s") {
      words >> editor_w >> editor_h;
    } else if (kind == "f" && frames != nullptr) {
      // The frame file as editor_link.hpp writes it: 16 words (frame, width, height, tick, tape length), then BGRA rows.
      int w = 0, h = 0;
      std::vector<uint8_t> rgba = draw(w, h);
      std::vector<uint8_t> out(64 + rgba.size());
      uint32_t head[16] = {uint32_t(++frame), uint32_t(w), uint32_t(h), uint32_t(at), uint32_t(at)};
      std::memcpy(out.data(), head, 64);
      for (std::size_t i = 0; i < rgba.size(); i += 4) out[64 + i] = rgba[i + 2], out[65 + i] = rgba[i + 1], out[66 + i] = rgba[i], out[67 + i] = 255;
      if (FILE* f = std::fopen(frames, "wb")) std::fwrite(out.data(), 1, out.size(), f), std::fclose(f);
    }
    std::fflush(stdout);
  }
  return 0;
}
