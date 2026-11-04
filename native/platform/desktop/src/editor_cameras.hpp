// The game's cameras on the editor link (M16): a play build of a game with `camera` lines defines keel_cam_* in its
// molten_camera_link.hpp; any other build has the host's weak ones, with no cameras. Lines:
//   cams                  every camera the game declares: its id, kind, target, when, transition, params (tuned or not),
//                         path, frame and whether it's live; which one is live, a blend under way, and what the view uses
//   cam use ID            draw through that camera (ID is its name or camera:NAME), at the tick the game is at: its own
//                         frame, not the live one's. Play and edit mode each keep their own: Play starts on `game` (the live
//                         camera, blends and all) and `cam use game` goes back to it; edit mode starts on the editor camera
//                         each time, which stays apart (cam orbit|pan|... move it), and `cam use editor` goes back to it
//   cam set ID FIELD VALUE  tune one param live, from this frame, as `v` does a const: `cam set ID FIELD` puts the
//                         source's back. A camera the game reads (`read`) is refused: it's part of the replay
//   cam blend A B TICKS [EASE]  preview a blend from A's frame to B's over TICKS frames of the editor (linear, ease_in,
//                         ease_out or smooth, the default), then stay on B; the game's own blends are its `blend` words
// Each says one line back in the frame that shows it: `cams {...}`, `cam {...}`, `Tuned camera ...` or `Refused LINE: why`.
// `cam orbit|pan|fly|zoom|look|frame` stay the editor camera's (editor_scene.hpp). `objects` lists the cameras too, as
// `camera:NAME` with "what": "camera", their eye as pos, what they look at and their target.
// No SDL here: the suite's stand-in host (compiler/test/cameras/cam_host.cpp) runs the same lines.
// keel-editor-ext@1 (compiler/README.md) is where these lines and their JSON are written down for the editor's extensions.
#pragma once
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

extern "C" int keel_cam_count();
extern "C" const char* keel_cams();
extern "C" int keel_cam_frame(const char* id, double out[11], const char** said);
extern "C" void keel_cam_mix(const double a[11], const double b[11], double u, const char* ease, double out[11]);
extern "C" int keel_cam_set(const char* id, const char* field, const char* value, const char** said);
extern "C" const char* keel_cam_objects();

namespace keel_editor {

/** What the view draws from: the editor camera, the game's live camera, one camera, or a blend preview. */
class GameCams {
 public:
  /** One of `cams` or `cam use|set|blend`: true when it was, with what to say in `reply` (the host adds the frame to a
      `cams` or `cam` reply as its first field). */
  bool line(const std::string& line, bool editing, std::string& reply) {
    std::istringstream words(line);
    std::string verb, how;
    words >> verb >> how;
    if (verb == "cams") {
      reply = "cams " + with_using(keel_cams(), editing);
      return true;
    }
    if (verb != "cam" || (how != "use" && how != "set" && how != "blend")) return false;
    const auto refuse = [&](const std::string& why) { reply = "Refused " + line + ": " + why; };
    if (keel_cam_count() == 0) {
      refuse("this game declares no cameras: a `camera` line adds one (and a play build carries them)");
      return true;
    }
    if (how == "use") {
      std::string id, more;
      words >> id >> more;
      if (id.empty() || !more.empty()) return refuse("cam use takes a camera's name, game or editor"), true;
      if (id.rfind("camera:", 0) == 0) id = id.substr(7);
      double f[11];
      const char* said = "";
      if (id != "game" && id != "editor" && keel_cam_frame(id.c_str(), f, &said) == 0) return refuse(said), true;
      if (id == "game" && editing) return refuse("in edit mode the view is the editor camera's or one camera's: cam use editor, or cam use NAME"), true;
      if (id == "editor" && !editing) id = "game";  // Play has no editor camera: its view is the game's.
      use(editing) = id;
      reply = "cam {\"using\": \"" + id + "\", \"editing\": " + (editing ? "true" : "false") + (id == "editor" ? std::string() : ", \"camera\": " + frame_json(id == "game" ? "live" : id)) + "}";
      return true;
    }
    if (how == "set") {
      std::string id, field, value, more;
      words >> id >> field >> value >> more;
      if (id.rfind("camera:", 0) == 0) id = id.substr(7);
      if (id.empty() || field.empty() || !more.empty()) return refuse("cam set takes a camera, a param and a value: cam set chase lag 4"), true;
      const char* said = "";
      keel_cam_set(id.c_str(), field.c_str(), value.c_str(), &said);
      reply = said;
      return true;
    }
    std::string a, b, ease = "smooth", more;
    long ticks = 0;
    words >> a >> b >> ticks;
    if (!(words >> ease)) ease = "smooth";
    words >> more;
    if (a.empty() || b.empty() || ticks < 1 || !more.empty()) return refuse("cam blend takes two cameras and a number of frames: cam blend chase spin 60"), true;
    if (ease != "linear" && ease != "ease_in" && ease != "ease_out" && ease != "smooth") return refuse("`" + ease + "` isn't an ease: linear, ease_in, ease_out or smooth"), true;
    double f[11];
    const char* said = "";
    for (std::string* id : {&a, &b}) {
      if (id->rfind("camera:", 0) == 0) *id = id->substr(7);
      if (keel_cam_frame(id->c_str(), f, &said) == 0) return refuse(said), true;
    }
    blend_ = {a, b, ease, ticks, 0};
    use(editing) = "blend";
    reply = "cam {\"using\": \"blend\", \"blend\": {\"from\": \"" + a + "\", \"to\": \"" + b + "\", \"frames\": " + std::to_string(ticks) + ", \"ease\": \"" + ease + "\"}, \"camera\": " + frame_json(a) + "}";
    return true;
  }

  /** The camera this frame draws from: eye 3, look 3, up 3, fov, size. False for the editor camera in edit mode and the
      app's own outside it (a game with no cameras, or `cam use editor`). Once a frame: it moves a blend preview on. */
  bool view(bool editing, double out[11]) {
    if (keel_cam_count() == 0) return false;
    std::string& now = use(editing);
    const char* said = "";
    if (now == "blend") {
      double a[11], b[11];
      if (keel_cam_frame(blend_.from.c_str(), a, &said) == 0 || keel_cam_frame(blend_.to.c_str(), b, &said) == 0) return false;
      keel_cam_mix(a, b, double(blend_.at) / double(blend_.frames), blend_.ease.c_str(), out);
      if (blend_.at >= blend_.frames) now = blend_.to;
      else blend_.at += 1;
      return true;
    }
    if (now == "editor") return false;
    return keel_cam_frame(now == "game" ? "live" : now.c_str(), out, &said) != 0;
  }

  /** Edit mode starts on the editor camera, each time; Play keeps what it had. */
  void editing(bool on) {
    if (on) edit_ = "editor";
  }

  /** `objects`' JSON with the cameras added to its list and count. */
  static std::string with_cameras(const std::string& objects) {
    const std::string cams = keel_cam_objects();
    if (cams.empty()) return objects;
    std::string out = objects;
    const std::size_t list = out.find("\"objects\": [");
    if (list == std::string::npos) return out;
    const std::size_t end = out.rfind(']');
    if (end == std::string::npos || end < list) return out;
    const bool empty = end == list + 12;
    out.insert(end, (empty ? "" : ", ") + cams);
    const std::size_t count = out.find("\"count\": ");
    if (count != std::string::npos && count < list) {
      std::size_t n = 0, at = count + 9;
      while (at < out.size() && out[at] >= '0' && out[at] <= '9') n = n * 10 + std::size_t(out[at] - '0'), at += 1;
      out.replace(count + 9, at - count - 9, std::to_string(n + std::size_t(keel_cam_count())));
    }
    return out;
  }

 private:
  struct Blend {
    std::string from, to, ease;
    long frames = 0, at = 0;
  };
  // What each mode's view draws from: Play's is `game` (the live camera), a camera, or `blend`; edit's is `editor`, a
  // camera or `blend`.
  std::string& use(bool editing) { return editing ? edit_ : play_; }
  std::string with_using(const std::string& cams, bool editing) {
    if (cams.size() < 2) return cams;
    return "{\"using\": \"" + use(editing) + "\", \"editing\": " + (editing ? "true" : "false") + ", " + cams.substr(1);
  }
  static std::string frame_json(const std::string& id) {
    double f[11];
    const char* said = "";
    if (keel_cam_frame(id.c_str(), f, &said) == 0) return "null";
    const auto n = [](double v) {
      char b[40];
      std::snprintf(b, sizeof b, "%.9g", v + 0.0);
      return std::string(b);
    };
    const auto three = [&](const double* v) { return "[" + n(v[0]) + ", " + n(v[1]) + ", " + n(v[2]) + "]"; };
    return "{\"id\": \"" + id + "\", \"eye\": " + three(f) + ", \"look\": " + three(f + 3) + ", \"up\": " + three(f + 6) + ", \"fov\": " + n(f[9]) + ", \"size\": " + n(f[10]) + "}";
  }

  std::string play_ = "game", edit_ = "editor";
  Blend blend_;
};

}  // namespace keel_editor
