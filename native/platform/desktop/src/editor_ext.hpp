// The editor's extensions on the link (M19, keel-editor-ext@1): what a play build built with `molten build --play --ext DIR`
// carries in its molten_ext_link.hpp, played by the host. Any other build has the host's weak keel_ext_* and no extension.
// Lines (each said in the frame that shows it, "frame" first, except a sample, which says its name first):
//   feed                  every feed the build's extensions declare: name, extension, title, every, source, on
//   feed on NAME          sample it every `every` frames from this one: `feed {"name", "frame", "tick", "value"}` for a value
//                         or a count, `feed {"name", "frame", "tick", "rows"}` for a column, each value as the snapshot
//                         writes it. `feed off NAME` stops it. M28's profiler will be one more source; the lines stay
//   view                  every view: name, extension, title, shapes, on
//   view on NAME          draw it on the debug layer: over the world, under the editor's selection ring, through the camera
//                         the picture is drawn from. `view off NAME` stops it. Off, no pixel is touched
//   engine {"command": "engine.x", "run": N, "args": {...}}   an extension's engine.* command, as Core hands it over after
//                         its gates (status "allowed"). Its args are JSON and stay JSON: no op builds a line from their text.
//                         The ops are the extension's, checked by molten: tune, seed, select, frame, feed, view, pause, play,
//                         step, edit. Says `engine {"frame", "run", "command", "ok": true, "result": {"ran": [...]}}`, or
//                         `"ok": false, "error", "code", "field"`, for the shell's command.finish
//   ext                   the extensions in the app: name, load (baked with --ext, or live), feeds, views, commands, inspectors
//   ext load PATH         a keel-extension.json (or its folder) loaded live, no rebuild: checked by ext_check.hpp, the
//                         checker molten uses, against the game's facts the build carries, so it's refused with the same
//                         code and field. Says `ext {"frame", "loaded": true, "name", "feeds", "views", "commands",
//                         "inspectors"}`, or `Refused ext load PATH: CODE at FIELD, line N: why`
//   ext unload NAME       lets it go: its feeds stop and its views are no longer drawn. `ext {"frame", "unloaded": true, ...}`
// Anything else of these words is `Refused LINE: why`. No SDL here: the suite's stand-in host (compiler/test/ext/ext_host.cpp)
// runs the same lines and draws the same layer.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <list>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ext_check.hpp"

extern "C" const char* keel_ext_facts();
extern "C" const char* keel_ext_plan();
extern "C" void keel_ext_want(int want, int on);
extern "C" void keel_ext_read();
extern "C" long long keel_ext_tick();
extern "C" long long keel_ext_rows(int table);
extern "C" const char* keel_ext_cell(int want, long long row);
extern "C" int keel_ext_num(int want, long long row, double* out);

namespace keel_editor {

/** JSON in, for the plan and an `engine` line: strict, small, and never anything but data. */
struct ExtJson {
  enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
  bool yes = false;
  double num = 0;
  std::string text;  // A string, or a number as spelled.
  std::vector<ExtJson> items;
  std::vector<std::pair<std::string, ExtJson>> fields;
  const ExtJson* get(const std::string& name) const {
    for (const auto& [k, v] : fields) {
      if (k == name) return &v;
    }
    return nullptr;
  }
  const ExtJson& at(const std::string& name) const {
    static const ExtJson none;
    const ExtJson* v = get(name);
    return v != nullptr ? *v : none;
  }
  int whole() const { return int(num); }

  static bool parse(const std::string& s, ExtJson& out) {
    size_t i = 0;
    if (!value(s, i, out, 0)) return false;
    skip(s, i);
    return i == s.size();
  }
  /** Compact JSON again, as a reply carries a value it was given. */
  std::string write() const {
    switch (kind) {
      case Null: return "null";
      case Bool: return yes ? "true" : "false";
      case Num: return text;
      case Str: return quote(text);
      case Arr: {
        std::string o;
        for (const ExtJson& x : items) o += (o.empty() ? "" : ",") + x.write();
        return "[" + o + "]";
      }
      case Obj: {
        std::string o;
        for (const auto& [k, x] : fields) o += (o.empty() ? "" : ",") + quote(k) + ":" + x.write();
        return "{" + o + "}";
      }
    }
    return "null";
  }
  static std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
      if (c == '"' || c == '\\') o += '\\', o += char(c);
      else if (c == '\n') o += "\\n";
      else if (c == '\r') o += "\\r";
      else if (c == '\t') o += "\\t";
      else if (c < 0x20) {
        char b[8];
        std::snprintf(b, sizeof b, "\\u%04x", c);
        o += b;
      } else o += char(c);
    }
    return o + "\"";
  }

 private:
  static void skip(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i += 1;
  }
  static bool str(const std::string& s, size_t& i, std::string& out) {
    i += 1;
    while (i < s.size() && s[i] != '"') {
      const char c = s[i++];
      if (static_cast<unsigned char>(c) < 0x20) return false;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i >= s.size()) return false;
      const char e = s[i++];
      if (e == '"' || e == '\\' || e == '/') out += e;
      else if (e == 'n') out += '\n';
      else if (e == 't') out += '\t';
      else if (e == 'r') out += '\r';
      else if (e == 'b') out += '\b';
      else if (e == 'f') out += '\f';
      else if (e == 'u' && i + 4 <= s.size()) {
        const unsigned v = unsigned(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
        i += 4;
        if (v < 0x80) out += char(v);
        else if (v < 0x800) out += char(0xc0 | (v >> 6)), out += char(0x80 | (v & 63));
        else out += char(0xe0 | (v >> 12)), out += char(0x80 | ((v >> 6) & 63)), out += char(0x80 | (v & 63));
      } else return false;
    }
    if (i >= s.size()) return false;
    i += 1;
    return true;
  }
  static bool value(const std::string& s, size_t& i, ExtJson& out, int depth) {
    skip(s, i);
    if (i >= s.size() || depth > 48) return false;
    const char c = s[i];
    if (c == '{' || c == '[') {
      const bool obj = c == '{';
      out.kind = obj ? Obj : Arr;
      i += 1;
      skip(s, i);
      if (i < s.size() && s[i] == (obj ? '}' : ']')) return i += 1, true;
      for (;;) {
        skip(s, i);
        if (obj) {
          std::string name;
          if (i >= s.size() || s[i] != '"' || !str(s, i, name)) return false;
          for (const auto& f : out.fields) {
            if (f.first == name) return false;  // A name given twice: which one meant?
          }
          skip(s, i);
          if (i >= s.size() || s[i] != ':') return false;
          i += 1;
          ExtJson v;
          if (!value(s, i, v, depth + 1)) return false;
          out.fields.emplace_back(name, std::move(v));
        } else {
          ExtJson v;
          if (!value(s, i, v, depth + 1)) return false;
          out.items.push_back(std::move(v));
        }
        skip(s, i);
        if (i < s.size() && s[i] == ',') {
          i += 1;
          continue;
        }
        if (i < s.size() && s[i] == (obj ? '}' : ']')) return i += 1, true;
        return false;
      }
    }
    if (c == '"') return out.kind = Str, str(s, i, out.text);
    for (const char* w : {"true", "false", "null"}) {
      if (s.compare(i, std::strlen(w), w) == 0) {
        out.kind = w[0] == 'n' ? Null : Bool, out.yes = w[0] == 't';
        i += std::strlen(w);
        return true;
      }
    }
    const size_t from = i;
    if (s[i] == '-') i += 1;
    const size_t digits = i;
    while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || ((s[i] == '+' || s[i] == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E')))) i += 1;
    if (i == digits || !std::isdigit(static_cast<unsigned char>(s[digits]))) return false;
    out.kind = Num, out.text = s.substr(from, i - from);
    char* end = nullptr;
    out.num = std::strtod(out.text.c_str(), &end);
    return end != nullptr && *end == 0 && std::isfinite(out.num);
  }
};

/** What the host carries out for an `engine` command's ops. Each gives what it said, and false when it refused. */
struct ExtOps {
  std::function<bool(const std::string& key, const std::string& value, std::string& said)> tune;  // value "": the source's
  std::function<bool(const std::string& word, std::string& said)> seed;                           // N, reroll or random
  std::function<bool(const std::string& id, std::string& said)> select;                          // id "": clear it
  std::function<bool(const std::string& id, std::string& said)> frame;
  std::function<bool(bool paused, std::string& said)> pause;
  std::function<bool(long long ticks, std::string& said)> step;
  std::function<bool(bool on, std::string& said)> edit;
};

/** A picture to draw the debug layer on: rgba8, rows top first, and where a world point lands in it. */
struct ExtPicture {
  std::vector<std::uint8_t>* rgba = nullptr;
  int width = 0, height = 0;
  std::function<bool(const double world[3], double out[2])> project;
  std::function<void(double x, double y, double out[3])> level;  // Where the app puts a spot on the level (App::level_to_world).
  std::string through;  // The camera it's drawn through: editor, game, or none.
};

/** A 3x5 font, rows top first, 3 bits a row (left is 4): digits, capitals and a few marks. Lower case draws as capitals. */
inline unsigned ext_glyph(char c) {
  static const char* const kChars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-.:#_/\",+[]@ ";
  static const unsigned kBits[] = {
      0x7b6f, 0x2c97, 0x73e7, 0x73cf, 0x5bc9, 0x79cf, 0x79ef, 0x7249, 0x7bef, 0x7bcf,  // 0-9
      0x2bed, 0x6bae, 0x3923, 0x6b6e, 0x79a7, 0x79a4, 0x396b, 0x5bed, 0x7497, 0x126a,  // A-J
      0x5bad, 0x4927, 0x5fed, 0x6b6d, 0x2b6a, 0x6ba4, 0x2b73, 0x6bad, 0x388e, 0x7492,  // K-T
      0x5b6f, 0x5b6a, 0x5bfd, 0x5aad, 0x5a92, 0x72a7,                                  // U-Z
      0x01c0, 0x0002, 0x0410, 0x5f7d, 0x0007, 0x12a4, 0x5a00, 0x0014, 0x05d0, 0x6926, 0x324b, 0x2be3, 0x0000};
  if (c >= 'a' && c <= 'z') c = char(c - 32);
  const char* at = std::strchr(kChars, c);
  return at != nullptr && c != 0 ? kBits[at - kChars] : 0x7282;  // ?: what it can't draw
}

class Ext {
 public:
  Ext() {
    const char* facts = keel_ext_facts();
    const char* plan = keel_ext_plan();
    if (facts == nullptr || *facts == 0 || !keel_ext::facts_from_json(facts, facts_)) return;
    if (plan == nullptr || *plan == 0 || !ExtJson::parse(plan, plan_)) return;
    for (const ExtJson& e : plan_.at("extensions").items) add(e, false);
  }

  /** True when this build can carry an extension: a play build (`--play`) has the game's facts and its reader. */
  bool any() const { return plan_.kind == ExtJson::Obj; }
  bool drawing() const {
    return std::any_of(views_.begin(), views_.end(), [](const View& v) { return v.on; });
  }

  /** One of `feed`, `view` or `engine`: true when it was, its reply kept for the frame. Ops run now, through `ops`. */
  bool line(const std::string& line, const ExtOps& ops) {
    std::istringstream words(line);
    std::string verb, how, name, more;
    words >> verb;
    if (verb == "engine") {
      engine(line.substr(std::min(line.size(), std::size_t(6))), ops);
      return true;
    }
    if (verb != "feed" && verb != "view" && verb != "ext") return false;
    words >> how;
    const auto refuse = [&](const std::string& why) { said_.push_back({"", "Refused " + line + ": " + why}); };
    if (!any()) return refuse(kNoReader), true;
    if (verb == "ext") {
      if (how.empty()) return list_extensions(), true;
      std::string rest;
      std::getline(words >> std::ws, rest);
      if (how == "load" && !rest.empty()) return load(rest, line), true;
      if (how == "unload" && !rest.empty() && rest.find(' ') == std::string::npos) return unload(rest, line), true;
      return refuse("ext takes load PATH, unload NAME, or nothing to list them"), true;
    }
    words >> name >> more;
    if (how.empty()) {
      std::string list;
      if (verb == "feed") {
        for (const Feed& f : feeds_) list += std::string(list.empty() ? "" : ", ") + "{\"name\": " + ExtJson::quote(f.spec->at("name").text) + ", \"extension\": " + ExtJson::quote(f.ext) + ", \"title\": " + ExtJson::quote(f.spec->at("title").text) + ", \"every\": " + f.spec->at("every").text + ", \"source\": " + ExtJson::quote(f.spec->at("source").text) + ", \"on\": " + (f.on ? "true" : "false") + "}";
        said_.push_back({"feed", "\"feeds\": [" + list + "]}"});
      } else {
        for (const View& v : views_) list += std::string(list.empty() ? "" : ", ") + "{\"name\": " + ExtJson::quote(v.spec->at("name").text) + ", \"extension\": " + ExtJson::quote(v.ext) + ", \"title\": " + ExtJson::quote(v.spec->at("title").text) + ", \"shapes\": " + std::to_string(v.spec->at("shapes").items.size()) + ", \"on\": " + (v.on ? "true" : "false") + "}";
        said_.push_back({"view", "\"views\": [" + list + "]}"});
      }
      return true;
    }
    if ((how != "on" && how != "off") || name.empty() || !more.empty()) return refuse(verb + " takes on NAME or off NAME, or nothing to list them"), true;
    std::string why;
    if (!toggle(verb, name, how == "on", why)) refuse(why);
    return true;
  }

  static constexpr const char* kNoReader = "this build has no extension layer: build it with --play";

  /** The views that are on, drawn into the picture. Gives how many pixels it painted. */
  int draw(const ExtPicture& p) {
    int painted = 0;
    for (View& v : views_) {
      if (!v.on) continue;
      read();
      Drawn d;
      if (p.rgba != nullptr && p.rgba->size() == std::size_t(p.width) * std::size_t(p.height) * 4) draw_view(v, p, d);
      painted += d.pixels;
      if (v.tell) {
        v.tell = false;
        said_.push_back({"view", "\"name\": " + ExtJson::quote(v.spec->at("name").text) + ", \"on\": true, \"through\": " + ExtJson::quote(p.through) + ", \"drawn\": {\"shapes\": " + std::to_string(d.shapes) +
                                     ", \"lines\": " + std::to_string(d.lines) + ", \"labels\": " + std::to_string(d.labels) + ", \"pixels\": " + std::to_string(d.pixels) + "}}"});
      }
    }
    return painted;
  }

  /** What to say in frame `frame`: the replies kept since the last call, then each feed sample due now. */
  void said(long long frame, std::vector<std::string>& out) {
    for (const auto& [word, body] : std::exchange(said_, {})) out.push_back(word.empty() ? body : word + " {\"frame\": " + std::to_string(frame) + ", " + body);
    for (Feed& f : feeds_) {
      if (!f.on) continue;
      const long long every = std::max(1, f.spec->at("every").whole());
      if (f.from < 0) f.from = frame;
      if ((frame - f.from) % every != 0) continue;
      read();
      out.push_back("feed {\"name\": " + ExtJson::quote(f.spec->at("name").text) + ", \"frame\": " + std::to_string(frame) + ", \"tick\": " + std::to_string(keel_ext_tick()) + ", " + sample(*f.spec) + "}");
    }
    fresh_ = false;
  }

  /** The tables are read again at most once a frame, when something needs them: call when the game may have moved. */
  void moved() { fresh_ = false; }

  /** The plain projection through a camera (eye, target, up, vertical fov in degrees), for an app that can't say its own. */
  static bool project_through(const double eye[3], const double target[3], const double up[3], double fov, int w, int h, const double p[3], double out[2]) {
    double f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    const double fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (!(fl > 0) || w <= 0 || h <= 0) return false;
    for (double& x : f) x /= fl;
    double r[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
    const double rl = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (!(rl > 1e-12)) return false;
    for (double& x : r) x /= rl;
    const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    const double d[3] = {p[0] - eye[0], p[1] - eye[1], p[2] - eye[2]};
    const double z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (z <= 1e-4) return false;
    const double t = std::tan(fov * M_PI / 360), aspect = double(w) / double(h);
    out[0] = w / 2.0 + (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / (z * t * aspect) * (w / 2.0);
    out[1] = h / 2.0 - (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / (z * t) * (h / 2.0);
    return std::isfinite(out[0]) && std::isfinite(out[1]);
  }

 private:
  struct Feed {
    const ExtJson* spec;
    std::string ext;
    bool on = false;
    long long from = -1;
  };
  struct View {
    const ExtJson* spec;
    std::string ext;
    bool on = false, tell = false;
  };
  struct Command {
    const ExtJson* spec;
    std::string ext;
  };
  struct Drawn {
    int shapes = 0, lines = 0, labels = 0, pixels = 0;
  };
  /** An extension in the app: built in (--ext) or loaded live, and its resolved plan, which its parts point into. */
  struct Loaded {
    std::string id;
    bool live = false;
    ExtJson spec;
  };

  void add(const ExtJson& resolved, bool live) {
    exts_.push_back({resolved.at("id").text, live, resolved});
    const ExtJson& e = exts_.back().spec;
    for (const ExtJson& f : e.at("feeds").items) feeds_.push_back({&f, e.at("id").text});
    for (const ExtJson& v : e.at("views").items) views_.push_back({&v, e.at("id").text});
    for (const ExtJson& c : e.at("commands").items) commands_.push_back({&c, e.at("id").text});
  }
  static std::string names(const ExtJson& list, const char* key) {
    std::string out;
    for (const ExtJson& x : list.items) out += (out.empty() ? "" : ", ") + ExtJson::quote(key != nullptr ? x.at(key).text : x.text);
    return "[" + out + "]";
  }
  static std::string parts_of(const ExtJson& e) {
    return "\"feeds\": " + names(e.at("feeds"), "name") + ", \"views\": " + names(e.at("views"), "name") + ", \"commands\": " + names(e.at("commands"), "id") + ", \"inspectors\": " + names(e.at("inspectors"), nullptr);
  }
  void list_extensions() {
    std::string list;
    for (const Loaded& l : exts_) list += std::string(list.empty() ? "" : ", ") + "{\"name\": " + ExtJson::quote(l.id) + ", \"load\": " + (l.live ? "\"live\"" : "\"baked\"") + ", " + parts_of(l.spec) + "}";
    said_.push_back({"ext", "\"extensions\": [" + list + "]}"});
  }
  // `ext load PATH`: the manifest, checked here as molten checks it, against the facts the build carries.
  void load(const std::string& path, const std::string& line) {
    std::string file = path;
    if (std::ifstream probe(file + "/keel-extension.json"); probe.good()) file += "/keel-extension.json";
    std::ifstream in(file, std::ios::binary);
    if (!in.good()) return said_.push_back({"", "Refused " + line + ": can't read " + file + ": an extension is a folder with a keel-extension.json"});
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    keel_ext::Manifest m;
    std::vector<keel_ext::Problem> problems;
    std::string resolved;
    keel_ext::Plan plan{facts_, {}, {}, {}, {}};
    for (const Loaded& l : exts_) {
      plan.ids.insert(l.id);
      for (const ExtJson& f : l.spec.at("feeds").items) plan.feeds[f.at("name").text] = l.id;
      for (const ExtJson& v : l.spec.at("views").items) plan.views[v.at("name").text] = l.id;
      for (const ExtJson& c : l.spec.at("commands").items) plan.commands[c.at("id").text.substr(7)] = l.id;
    }
    if (keel_ext::read_manifest(text, m, problems)) resolved = keel_ext::check_engine(m, facts_, plan, problems);
    ExtJson j;
    if (!problems.empty() || resolved.empty() || !ExtJson::parse(resolved, j)) {
      const keel_ext::Problem p = problems.empty() ? keel_ext::Problem{"MOL1101", 1, "", "the manifest doesn't check"} : problems.front();
      return said_.push_back({"", "Refused " + line + ": " + p.code + " at " + (p.field.empty() ? std::string("the manifest") : p.field) + ", line " + std::to_string(p.line) + ": " + p.message});
    }
    std::string why;
    if (keel_ext::load_kind(m, why) != "live") return said_.push_back({"", "Refused " + line + ": " + why + ": build it in with --ext DIR"});
    add(j, true);
    said_.push_back({"ext", "\"loaded\": true, \"name\": " + ExtJson::quote(m.id) + ", " + parts_of(exts_.back().spec) + "}"});
    wants();
  }
  void unload(const std::string& name, const std::string& line) {
    auto it = std::find_if(exts_.begin(), exts_.end(), [&](const Loaded& l) { return l.id == name; });
    if (it == exts_.end()) {
      std::string have;
      for (const Loaded& l : exts_) have += (have.empty() ? "" : ", ") + l.id;
      return said_.push_back({"", "Refused " + line + ": no extension called " + name + " is in the app" + (have.empty() ? std::string(": it has none") : ": it has " + have)});
    }
    const std::string parts = parts_of(it->spec);
    feeds_.erase(std::remove_if(feeds_.begin(), feeds_.end(), [&](const Feed& f) { return f.ext == name; }), feeds_.end());
    views_.erase(std::remove_if(views_.begin(), views_.end(), [&](const View& v) { return v.ext == name; }), views_.end());
    commands_.erase(std::remove_if(commands_.begin(), commands_.end(), [&](const Command& c) { return c.ext == name; }), commands_.end());
    exts_.erase(it);
    said_.push_back({"ext", "\"unloaded\": true, \"name\": " + ExtJson::quote(name) + ", " + parts + "}"});
    wants();
  }
  // The columns a feed or view that's on reads, and each one's table's key, for ids: only those are read.
  void wants() {
    std::set<int> on;
    const std::function<void(const ExtJson&)> walk = [&](const ExtJson& x) {
      for (const auto& [k, v] : x.fields) {
        if (k == "want" && v.kind == ExtJson::Num) on.insert(v.whole());
        else if (k == "wants") for (const ExtJson& w : v.items) on.insert(w.whole());
        else if (k == "table" && v.kind == ExtJson::Num && v.whole() >= 0 && std::size_t(v.whole()) < plan_.at("tables").items.size()) on.insert(plan_.at("tables").items[std::size_t(v.whole())].at("key").whole());
        else walk(v);
      }
      for (const ExtJson& i : x.items) walk(i);
    };
    for (const Feed& f : feeds_) {
      if (f.on) walk(*f.spec);
    }
    for (const View& v : views_) {
      if (v.on) walk(*v.spec);
    }
    const int all = int(plan_.at("wants").items.size());
    for (int i = 0; i < all; i += 1) keel_ext_want(i, on.count(i) != 0 ? 1 : 0);
    fresh_ = false;
  }

  void read() {
    if (fresh_) return;
    keel_ext_read();
    fresh_ = true;
  }

  bool toggle(const std::string& verb, const std::string& name, bool on, std::string& why) {
    if (verb == "feed") {
      for (Feed& f : feeds_) {
        if (f.spec->at("name").text != name) continue;
        f.on = on, f.from = -1;
        wants();
        said_.push_back({"feed", "\"name\": " + ExtJson::quote(name) + ", \"on\": " + (on ? "true, \"every\": " + f.spec->at("every").text + ", \"source\": " + ExtJson::quote(f.spec->at("source").text) : std::string("false")) + "}"});
        return true;
      }
    } else {
      for (View& v : views_) {
        if (v.spec->at("name").text != name) continue;
        v.on = on, v.tell = on;
        wants();
        if (!on) said_.push_back({"view", "\"name\": " + ExtJson::quote(name) + ", \"on\": false, \"through\": null, \"drawn\": null}"});
        return true;
      }
    }
    std::string names;
    if (verb == "feed") for (const Feed& f : feeds_) names += (names.empty() ? "" : ", ") + f.spec->at("name").text;
    else for (const View& v : views_) names += (names.empty() ? "" : ", ") + v.spec->at("name").text;
    why = "no " + verb + " called " + name + " is in this build" + (names.empty() ? std::string(": it has none") : ": it has " + names);
    return false;
  }

  // A row's object id: Kind#key, Kind@row, or a state's name.
  std::string id_of(int table, long long row) const {
    const ExtJson& t = plan_.at("tables").items[std::size_t(table)];
    if (t.at("state").yes) return t.at("kind").text;
    const int key = t.at("key").whole();
    if (key < 0) return t.at("kind").text + "@" + std::to_string(row);
    std::string k = keel_ext_cell(key, row);
    if (k.size() >= 2 && k.front() == '"') k = k.substr(1, k.size() - 2);
    return t.at("kind").text + "#" + k;
  }
  static std::string cell(int want, long long row) {
    const char* c = keel_ext_cell(want, row);
    return c != nullptr && *c != 0 ? c : "null";
  }

  std::string sample(const ExtJson& f) const {
    const std::string source = f.at("source").text;
    const int table = f.at("table").whole();
    const long long rows = keel_ext_rows(table);
    if (source == "count") return "\"value\": " + std::to_string(rows);
    if (source == "value") {
      const int want = f.at("want").whole(), key = plan_.at("tables").items[std::size_t(table)].at("key").whole();
      if (f.at("key").kind == ExtJson::Null) return "\"value\": " + (rows > 0 ? cell(want, 0) : "null");
      for (long long r = 0; r < rows; r += 1) {
        std::string k = keel_ext_cell(key, r);
        if (k.size() >= 2 && k.front() == '"') k = k.substr(1, k.size() - 2);
        if (k == f.at("key").text) return "\"value\": " + cell(want, r);
      }
      return "\"value\": null";
    }
    std::string out;
    const auto& fields = f.at("fields").items;
    const auto& wants = f.at("wants").items;
    for (long long r = 0; r < rows; r += 1) {
      std::string row = "{\"id\": " + ExtJson::quote(id_of(table, r));
      for (std::size_t i = 0; i < fields.size() && i < wants.size(); i += 1) row += ", " + ExtJson::quote(fields[i].text) + ": " + cell(wants[i].whole(), r);
      out += (out.empty() ? "" : ", ") + row + "}";
    }
    return "\"rows\": [" + out + "]";
  }

  // ---- the debug layer
  static bool part(const ExtJson& p, long long row, double& out) {
    if (const ExtJson* n = p.get("num")) return out = n->num, true;
    double v[3] = {0, 0, 0};
    if (keel_ext_num(p.at("want").whole(), row, v) < 1) return false;
    out = v[0];
    return true;
  }
  // Two or three parts on a plane: xy is (a, b, c), ground is (a, c, b). In level space, (a, b) is a spot on the level,
  // put in the world where the app puts the level's things (App::level_to_world), and c is the height above it.
  static void place(const ExtPicture& p, const std::string& plane, const std::string& space, const double v[3], double out[3]) {
    if (space == "level" && p.level) {
      p.level(v[0], v[1], out);
      out[1] += v[2];
    } else if (plane == "ground") out[0] = v[0], out[1] = v[2], out[2] = v[1];
    else out[0] = v[0], out[1] = v[1], out[2] = v[2];
  }
  static bool point(const ExtPicture& p, const ExtJson& parts, const ExtJson& shape, long long row, double out[3]) {
    double v[3] = {0, 0, 0};
    for (std::size_t i = 0; i < parts.items.size() && i < 3; i += 1) {
      if (!part(parts.items[i], row, v[i])) return false;
    }
    place(p, shape.at("plane").text, shape.at("space").text, v, out);
    return true;
  }
  static bool put(const ExtPicture& p, int x, int y, int colour, Drawn& d) {
    if (x < 0 || y < 0 || x >= p.width || y >= p.height) return false;
    std::uint8_t* px = &(*p.rgba)[(std::size_t(y) * std::size_t(p.width) + std::size_t(x)) * 4];
    const std::uint8_t r = std::uint8_t(colour >> 16), g = std::uint8_t(colour >> 8), b = std::uint8_t(colour);
    if (px[0] == r && px[1] == g && px[2] == b) return true;
    px[0] = r, px[1] = g, px[2] = b, px[3] = 255;
    d.pixels += 1;
    return true;
  }
  // A segment in picture pixels, cut to the picture first so a far end costs nothing.
  static void segment(const ExtPicture& p, double x0, double y0, double x1, double y1, int colour, Drawn& d) {
    double t0 = 0, t1 = 1;
    const double dx = x1 - x0, dy = y1 - y0;
    const double lo[2] = {0, 0}, hi[2] = {double(p.width - 1), double(p.height - 1)};
    const double q0[2] = {x0, y0}, dq[2] = {dx, dy};
    for (int k = 0; k < 2; k += 1) {
      for (int side = 0; side < 2; side += 1) {
        const double pp = side == 0 ? -dq[k] : dq[k], qq = side == 0 ? q0[k] - lo[k] : hi[k] - q0[k];
        if (pp == 0) {
          if (qq < 0) return;
          continue;
        }
        const double r = qq / pp;
        if (pp < 0) t0 = std::max(t0, r);
        else t1 = std::min(t1, r);
      }
    }
    if (t0 > t1) return;
    int ax = int(std::lround(x0 + dx * t0)), ay = int(std::lround(y0 + dy * t0));
    const int bx = int(std::lround(x0 + dx * t1)), by = int(std::lround(y0 + dy * t1));
    const int sx = ax < bx ? 1 : -1, sy = ay < by ? 1 : -1, ex = std::abs(bx - ax), ey = -std::abs(by - ay);
    int err = ex + ey;
    for (int n = 0; n < 8192; n += 1) {
      put(p, ax, ay, colour, d);
      if (ax == bx && ay == by) break;
      const int e2 = 2 * err;
      if (e2 >= ey) err += ey, ax += sx;
      if (e2 <= ex) err += ex, ay += sy;
    }
  }
  static bool line3(const ExtPicture& p, const double a[3], const double b[3], int colour, Drawn& d) {
    double pa[2], pb[2];
    if (!p.project(a, pa) || !p.project(b, pb)) return false;
    segment(p, pa[0], pa[1], pb[0], pb[1], colour, d);
    d.lines += 1;
    return true;
  }
  static void text(const ExtPicture& p, int x, int y, const std::string& s, int colour, Drawn& d) {
    for (std::size_t i = 0; i < s.size() && i < 24; i += 1) {
      const unsigned g = ext_glyph(s[i]);
      for (int row = 0; row < 5; row += 1) {
        for (int col = 0; col < 3; col += 1) {
          if (((g >> ((4 - row) * 3 + (2 - col))) & 1) == 0) continue;
          for (int k = 0; k < 4; k += 1) put(p, x + int(i) * 8 + col * 2 + (k & 1) + 1, y + row * 2 + (k >> 1) + 1, 0x101010, d);  // A shadow, so it reads on anything.
          for (int k = 0; k < 4; k += 1) put(p, x + int(i) * 8 + col * 2 + (k & 1), y + row * 2 + (k >> 1), colour, d);
        }
      }
    }
  }

  void draw_view(const View& v, const ExtPicture& p, Drawn& d) const {
    for (const ExtJson& s : v.spec->at("shapes").items) {
      const std::string kind = s.at("shape").text, plane = s.at("plane").text;
      const int colour = s.at("colour").whole();
      d.shapes += 1;
      if (kind == "grid") {
        const double cell = s.at("cell").num;
        const double a0 = s.at("from").items[0].num, b0 = s.at("from").items[1].num, a1 = s.at("to").items[0].num, b1 = s.at("to").items[1].num;
        const auto at = [&](double a, double b, double out[3]) {
          const double v[3] = {a, b, 0};
          place(p, plane, s.at("space").text, v, out);
        };
        for (int k = 0; k <= 256 && a0 + k * cell <= a1 + 1e-9; k += 1) {
          double e[3], f[3];
          at(a0 + k * cell, b0, e), at(a0 + k * cell, b1, f);
          line3(p, e, f, colour, d);
        }
        for (int k = 0; k <= 256 && b0 + k * cell <= b1 + 1e-9; k += 1) {
          double e[3], f[3];
          at(a0, b0 + k * cell, e), at(a1, b0 + k * cell, f);
          line3(p, e, f, colour, d);
        }
        continue;
      }
      const int table = s.at("table").whole();
      const long long rows = std::min(keel_ext_rows(table), 4096LL);
      for (long long r = 0; r < rows; r += 1) {
        double at[3];
        if (!point(p, s.at("at"), s, r, at)) continue;
        if (kind == "box") {
          double h[3] = {s.at("size").items[0].num / 2, s.at("size").items[1].num / 2, s.at("size").items[2].num / 2};
          if (plane == "ground") std::swap(h[1], h[2]);
          double c[8][3];
          for (int k = 0; k < 8; k += 1) {
            for (int i = 0; i < 3; i += 1) c[k][i] = at[i] + (((k >> i) & 1) != 0 ? h[i] : -h[i]);
          }
          static const int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
          for (const auto& e : kEdges) line3(p, c[e[0]], c[e[1]], colour, d);
        } else if (kind == "line") {
          // `by` is a direction in the world's axes on the plane, so it's never moved by level_to_world's offset.
          double v[3] = {0, 0, 0}, by[3];
          bool got = true;
          for (std::size_t i = 0; i < s.at("by").items.size() && i < 3; i += 1) got = got && part(s.at("by").items[i], r, v[i]);
          if (!got) continue;
          if (plane == "ground") by[0] = v[0], by[1] = v[2], by[2] = v[1];
          else by[0] = v[0], by[1] = v[1], by[2] = v[2];
          const double to[3] = {at[0] + by[0], at[1] + by[1], at[2] + by[2]};
          line3(p, at, to, colour, d);
        } else if (kind == "label") {
          double px[2];
          if (!p.project(at, px)) continue;
          std::string t = cell(s.at("want").whole(), r);
          if (t.size() >= 2 && t.front() == '"') t = t.substr(1, t.size() - 2);
          text(p, int(std::lround(px[0])) + 4, int(std::lround(px[1])) - 12, t, colour, d);
          d.labels += 1;
        }
      }
    }
  }

  // ---- engine.* commands
  void engine(const std::string& text, const ExtOps& ops) {
    ExtJson j;
    std::string run = "null", command = "null";
    const auto fail = [&](const std::string& code, const std::string& why, const std::string& field) {
      said_.push_back({"engine", "\"run\": " + run + ", \"command\": " + command + ", \"ok\": false, \"error\": " + ExtJson::quote(why) + ", \"code\": " + ExtJson::quote(code) + ", \"field\": " + (field.empty() ? "null" : ExtJson::quote(field)) + "}"});
    };
    if (!ExtJson::parse(text, j) || j.kind != ExtJson::Obj) return fail("bad_line", "an engine line is one JSON object: {\"command\": \"engine.NAME\", \"run\": N, \"args\": {...}}", "");
    const ExtJson* r = j.get("run");
    if (r != nullptr && r->kind == ExtJson::Num && r->text.find_first_of(".eE-") == std::string::npos && r->text.size() <= 15) run = r->text;
    const ExtJson* c = j.get("command");
    if (c != nullptr && c->kind == ExtJson::Str) command = ExtJson::quote(c->text);
    for (const auto& [k, v] : j.fields) {
      if (k != "command" && k != "run" && k != "args") return fail("bad_line", "an engine line takes command, run and args: " + k + " isn't one", k);
    }
    if (run == "null") return fail("bad_line", "run is the whole number Core gave the run, for command.finish", "run");
    if (c == nullptr || c->kind != ExtJson::Str) return fail("bad_line", "command is the engine.* command's id", "command");
    const ExtJson* args = j.get("args");
    static const ExtJson empty_args = [] {
      ExtJson e;
      e.kind = ExtJson::Obj;
      return e;
    }();
    if (args == nullptr) args = &empty_args;
    if (args->kind != ExtJson::Obj) return fail("bad_args", "args is an object", "args");
    if (!any()) return fail("no_command", kNoReader, "command");
    const Command* cmd = nullptr;
    for (const Command& x : commands_) {
      if (x.spec->at("id").text == c->text) cmd = &x;
    }
    if (cmd == nullptr) return fail("no_command", "no extension in this build has " + c->text, "command");
    // Every arg is one the command names, of its type, inside its range.
    const ExtJson& spec = cmd->spec->at("args");
    for (const auto& [k, v] : args->fields) {
      if (spec.get(k) == nullptr) return fail("bad_args", c->text + " takes no arg " + k, "args." + k);
    }
    for (const auto& [k, s] : spec.fields) {
      const ExtJson* v = args->get(k);
      const std::string field = "args." + k, type = s.at("type").text;
      if (v == nullptr) {
        if (!s.at("optional").yes) return fail("bad_args", k + " is needed", field);
        continue;
      }
      if (type == "boolean" && v->kind != ExtJson::Bool) return fail("bad_args", k + " is true or false", field);
      if ((type == "number" || type == "integer") && v->kind != ExtJson::Num) return fail("bad_args", k + " is a number", field);
      if (type == "integer" && (v->text.find_first_of(".eE") != std::string::npos || std::fabs(v->num) > 9007199254740992.0)) return fail("bad_args", k + " is a whole number", field);
      if (const ExtJson* lo = s.get("min"); lo != nullptr && v->num < lo->num) return fail("bad_args", k + " is at least " + lo->text, field);
      if (const ExtJson* hi = s.get("max"); hi != nullptr && v->num > hi->num) return fail("bad_args", k + " is at most " + hi->text, field);
      if (type == "id" && (v->kind != ExtJson::Str || !id_form(v->text))) return fail("bad_args", k + " is an object id: Kind#key, Kind@row, a state, camera:NAME or gen:ID", field);
      if (type == "string") {
        bool known = false;
        for (const ExtJson& w : s.at("enum").items) known = known || (v->kind == ExtJson::Str && w.text == v->text);
        if (!known) return fail("bad_args", k + " is one of " + s.at("enum").write(), field);
      }
    }
    // The ops, in order. The first one refused stops the rest, and says why.
    std::string ran;
    for (const ExtJson& op : cmd->spec->at("run").items) {
      const std::string name = op.at("op").text;
      bool skipped = false;
      const auto val = [&](const char* key) -> const ExtJson* {
        const ExtJson& x = op.at(key);
        if (const ExtJson* a = x.get("arg")) {
          const ExtJson* given = args->get(a->text);
          if (given == nullptr) skipped = true;
          return given;
        }
        return x.get("value");
      };
      std::string line, said;
      bool ok = true;
      if (name == "tune") {
        const ExtJson* v = val("value");
        if (!skipped) {
          const std::string key = op.at("tunable").text, value = v == nullptr || v->kind == ExtJson::Null ? "" : v->text;
          line = "v " + key + (value.empty() ? "" : " " + value);
          ok = ops.tune && ops.tune(key, value, said);
        }
      } else if (name == "seed") {
        const ExtJson* v = val("value");
        if (!skipped && v != nullptr) {
          line = "seed " + v->text;
          ok = ops.seed && ops.seed(v->text, said);
        }
      } else if (name == "select" || name == "frame") {
        const ExtJson* v = val("id");
        if (!skipped) {
          const std::string id = v == nullptr || v->kind != ExtJson::Str ? "" : v->text;
          line = name == "select" ? (id.empty() ? "sel" : "sel " + id) : "cam frame " + id;
          ok = id_form(id) || (name == "select" && id.empty());
          if (!ok) said = "Refused " + line + ": not an object id";
          else ok = name == "select" ? ops.select && ops.select(id, said) : ops.frame && ops.frame(id, said);
        }
      } else if (name == "feed" || name == "view") {
        const ExtJson* n = val("name");
        const ExtJson* on = val("on");
        if (!skipped && n != nullptr && on != nullptr) {
          line = name + (on->yes ? " on " : " off ") + n->text;
          std::string why;
          ok = toggle(name, n->text, on->yes, why);
          said = ok ? name + " " + n->text + (on->yes ? " on" : " off") : "Refused " + line + ": " + why;
        }
      } else if (name == "pause" || name == "play") {
        line = name == "pause" ? "p 1" : "p 0";
        ok = ops.pause && ops.pause(name == "pause", said);
      } else if (name == "step") {
        const ExtJson* t = val("ticks");
        if (!skipped && t != nullptr) {
          line = "n x" + t->text;
          ok = ops.step && ops.step((long long)t->num, said);
        }
      } else if (name == "edit") {
        const ExtJson* on = val("on");
        if (!skipped && on != nullptr) {
          line = on->yes ? "edit on" : "edit off";
          ok = ops.edit && ops.edit(on->yes, said);
        }
      } else {
        ok = false, said = "this host doesn't know the op " + name;
      }
      if (skipped) {
        ran += std::string(ran.empty() ? "" : ", ") + "{\"op\": " + ExtJson::quote(name) + ", \"line\": null, \"said\": \"skipped: an optional arg it reads wasn't given\"}";
        continue;
      }
      if (said.empty() && !ok) said = "this host can't " + name;
      ran += std::string(ran.empty() ? "" : ", ") + "{\"op\": " + ExtJson::quote(name) + ", \"line\": " + ExtJson::quote(line) + ", \"said\": " + ExtJson::quote(said) + "}";
      if (!ok) {
        said_.push_back({"engine", "\"run\": " + run + ", \"command\": " + command + ", \"ok\": false, \"error\": " + ExtJson::quote(said) + ", \"code\": \"refused\", \"field\": null}"});
        return;
      }
    }
    said_.push_back({"engine", "\"run\": " + run + ", \"command\": " + command + ", \"ok\": true, \"result\": {\"ran\": [" + ran + "]}}"});
  }

  /** An object id's form: what a value from an engine line may hold before a host looks it up. No space, no new line. */
  static bool id_form(const std::string& id) {
    if (id.empty() || id.size() > 128) return false;
    for (char c : id) {
      if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':' || c == '#' || c == '@' || c == '.' || c == '/' || c == '-')) return false;
    }
    return true;
  }

  ExtJson plan_;
  keel_ext::Facts facts_;
  std::list<Loaded> exts_;
  std::vector<Feed> feeds_;
  std::vector<View> views_;
  std::vector<Command> commands_;
  std::vector<std::pair<std::string, std::string>> said_;  // A reply's word and its body after "frame", or "" and a whole line.
  bool fresh_ = false;
};

}  // namespace keel_editor
