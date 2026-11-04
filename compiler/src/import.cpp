// `molten import FILE [--set K=V]... [--target T] [--check] [--json]` and `molten import --watch DIR [--json]`. [M20]
//
// A file a game uses (a PNG, a GLB or glTF, a TTF or OTF, a WAV or OGG) gets a sidecar beside it, FILE.import.json, as
// molten-import@1: its kind, its digest, every setting (defaults filled), per-class overrides, what the source is, and
// each output it made, by digest. Outputs are made for each class (tiles-8 to modern), fitted to that class's limits the
// way `molten art --target T` fits art, and each says exact, hybrid, dropped or failed, as `molten support` does.
//
// Import is deterministic: the same file and settings give the same outputs and the same sidecar, byte for byte. Outputs
// live in a cache by key, KEEL_IMPORT_DIR or ~/.keel/imports, at KEY[0:2]/KEY.EXT with KEY.about.json beside it (outcome, why,
// size and digests). The key is sha256 of the importer, the kind, the source's digest, the output, its class and the
// settings it was made with, so a key that's there is never made again, and a missing one is made again the same.
//
// The decoders are native/media's (keel_media, built into molten by import_media.cpp). Models go through
// packages/import's pipeline, run by node: packages/import/tools/molten-model.ts.
#include "import.hpp"

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>

#include "../../native/media/include/keel/media.hpp"
#include "activity.hpp"
#include "json.hpp"
#include "json_read.hpp"
#include "machine_art.hpp"
#include "target.hpp"
#include "targets.hpp"

namespace molten {

namespace fs = std::filesystem;
namespace media = keel::media;

namespace {

const int kImporter = 1;  // Bump when the same input and settings would make different outputs.

enum class Kind { None, Image, Model, Font, Audio };

const char* a_kind(Kind k) { return k == Kind::Image ? "an image" : k == Kind::Model ? "a model" : k == Kind::Font ? "a font" : k == Kind::Audio ? "an audio" : "a"; }

const char* kind_name(Kind k) { return k == Kind::Image ? "image" : k == Kind::Model ? "model" : k == Kind::Font ? "font" : k == Kind::Audio ? "audio" : "none"; }

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

Kind kind_of(const std::string& path) {
  std::string ext = lower(fs::path(path).extension().string());
  if (ext == ".png") return Kind::Image;
  if (ext == ".glb" || ext == ".gltf" || ext == ".obj" || ext == ".stl" || ext == ".vox") return Kind::Model;
  if (ext == ".ttf" || ext == ".otf") return Kind::Font;
  if (ext == ".wav" || ext == ".ogg") return Kind::Audio;
  return Kind::None;
}

// --- Classes and their limits. ---

struct Limits {
  const char* id;
  int image_max;       // Longest side, pixels.
  bool pow2;           // Sides resampled to powers of two (textures on early 3D).
  int tile;            // Sides padded to a multiple of this (tiles), or 0.
  const char* palette; // Colour model: machine_art's rgb555, nes, dmg, sms, gg, or rgba.
  int colours;         // Colours an image keeps, or 0 for all.
  int rate;            // Highest sample rate.
  int bits;            // PCM bits: 8 or 16.
  int channels;        // Most channels.
  double seconds;      // Longest sound held, or 0 for any.
  bool stream;         // Can stream from storage.
  const char* font;    // Glyph mode: bitmap, alpha or sdf.
  int font_px;         // Largest glyph size.
  int voxels;          // A model's cells along its longest side.
  bool mesh;           // Keeps a model's mesh.
};

const Limits kClasses[] = {
    {"tiles-8", 256, false, 8, "rgb555", 4, 8000, 8, 1, 2.0, false, "bitmap", 8, 12, false},
    {"tiles-16", 512, false, 8, "rgb555", 16, 16000, 8, 1, 8.0, false, "bitmap", 16, 16, false},
    {"early-3d", 256, true, 0, "rgb555", 0, 22050, 16, 1, 0, true, "alpha", 32, 24, true},
    {"fixed-gpu", 1024, true, 0, "rgba", 0, 32000, 16, 2, 0, true, "alpha", 64, 32, true},
    {"early-shaders", 2048, false, 0, "rgba", 0, 44100, 16, 2, 0, true, "sdf", 64, 48, true},
    {"modern", 4096, false, 0, "rgba", 0, 48000, 16, 2, 0, true, "sdf", 128, 64, true},
};

const Limits* limits_of(const std::string& cls) {
  for (const Limits& l : kClasses)
    if (cls == l.id) return &l;
  return nullptr;
}

// The class the build in hand is for: its machine's, its target's, else modern (cpp, ts, wasm and the browser).
std::string build_class() {
  for (const std::string* name : {&active_machine(), &active_target()}) {
    if (name->empty()) continue;
    if (const TargetProfile* t = target_list().find(*name)) return t->cls;
    if (limits_of(*name) != nullptr) return *name;
  }
  return "modern";
}

// --- Settings. ---

struct Def {
  const char* key;
  char type;  // b bool, i whole, n number, e one of choices, s text
  const char* fallback;
  const char* choices;
  long long lo, hi;
};

const std::vector<Def>& defs(Kind k) {
  static const std::vector<Def> image = {
      {"weight", 'e', "core", "core|faithful|close|loose|extra", 0, 0}, {"filter", 'e', "nearest", "nearest|linear", 0, 0},
      {"mips", 'b', "false", "", 0, 0}, {"colour", 'e', "auto", "auto|rgba|indexed", 0, 0}, {"colours", 'i', "0", "", 0, 256},
      {"palette", 'e', "auto", "auto|rgba|rgb555|nes|dmg|mono|sms|gg", 0, 0}, {"atlas", 's', "", "", 0, 0}};
  static const std::vector<Def> model = {
      {"weight", 'e', "core", "core|faithful|close|loose|extra", 0, 0}, {"scale", 'n', "1", "", 0, 0}, {"up", 'e', "y", "y|z", 0, 0},
      {"keep.mesh", 'b', "true", "", 0, 0}, {"keep.skin", 'b', "true", "", 0, 0}, {"keep.animations", 'b', "true", "", 0, 0},
      {"as", 'e', "voxels", "voxels|parts", 0, 0}, {"voxels", 'i', "0", "", 0, 128}};
  static const std::vector<Def> font = {
      {"weight", 'e', "core", "core|faithful|close|loose|extra", 0, 0}, {"ranges", 's', "32-126", "", 0, 0}, {"size", 'i', "16", "", 4, 256},
      {"mode", 'e', "auto", "auto|bitmap|alpha|sdf", 0, 0}, {"spread", 'i', "4", "", 1, 32}, {"fallback", 's', "", "", 0, 0}};
  static const std::vector<Def> audio = {
      {"weight", 'e', "core", "core|faithful|close|loose|extra", 0, 0}, {"rate", 'i', "0", "", 0, 192000},
      {"channels", 'e', "source", "source|mono|stereo", 0, 0}, {"loop", 's', "none", "", 0, 0}, {"stream", 'b', "false", "", 0, 0}};
  static const std::vector<Def> none;
  return k == Kind::Image ? image : k == Kind::Model ? model : k == Kind::Font ? font : k == Kind::Audio ? audio : none;
}

const Def* def_of(Kind k, const std::string& key) {
  for (const Def& d : defs(k))
    if (key == d.key) return &d;
  return nullptr;
}

JsonValue jbool(bool b) {
  JsonValue v;
  v.kind = JsonValue::Bool;
  v.yes = b;
  return v;
}

JsonValue jnum(const std::string& text) {
  JsonValue v;
  v.kind = JsonValue::Num;
  v.text = text;
  return v;
}

JsonValue jobj() {
  JsonValue v;
  v.kind = JsonValue::Obj;
  return v;
}

JsonValue jarr() {
  JsonValue v;
  v.kind = JsonValue::Arr;
  return v;
}

std::string num_text(double v) {
  if (v == std::floor(v) && std::fabs(v) < 1e15) return std::to_string((long long)v);
  char b[32];
  std::snprintf(b, sizeof b, "%.6f", v);
  std::string s = b;
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

bool ranges_of(const std::string& text, std::vector<int>& codes, std::string& why) {
  std::stringstream in(text);
  std::string part;
  while (std::getline(in, part, ',')) {
    size_t dash = part.find('-', 1);
    char* end = nullptr;
    long a = std::strtol(part.c_str(), &end, 0);
    long b = a;
    if (dash != std::string::npos) b = std::strtol(part.c_str() + dash + 1, &end, 0);
    if (part.empty() || end == nullptr || *end != 0 || a < 0 || b < a || b > 0x10ffff || b - a > 65535) {
      why = "`" + part + "` isn't a range: write 32-126,160-255 (decimal or 0x hex)";
      return false;
    }
    for (long c = a; c <= b; c += 1) codes.push_back(int(c));
  }
  if (codes.empty()) {
    why = "no codes";
    return false;
  }
  if (codes.size() > 65536) {
    why = "more than 65536 codes";
    return false;
  }
  return true;
}

bool loop_of(const std::string& text, long long& a, long long& b) {
  if (text == "none") return a = b = -1, true;
  size_t dots = text.find("..");
  if (dots == std::string::npos) return false;
  char* e1 = nullptr;
  char* e2 = nullptr;
  std::string l = text.substr(0, dots), r = text.substr(dots + 2);
  a = std::strtoll(l.c_str(), &e1, 10), b = std::strtoll(r.c_str(), &e2, 10);
  return !l.empty() && !r.empty() && *e1 == 0 && *e2 == 0 && a >= 0 && b > a;
}

// One value for a setting, from the command line. Empty why on success.
std::string parse_setting(const Def& d, const std::string& text, JsonValue& out) {
  std::string key = d.key;
  if (d.type == 'b') {
    if (text != "true" && text != "false") return key + " is true or false";
    out = jbool(text == "true");
  } else if (d.type == 'i') {
    char* end = nullptr;
    long long v = std::strtoll(text.c_str(), &end, 10);
    if (text.empty() || *end != 0 || v < d.lo || v > d.hi) return key + " is a whole number from " + std::to_string(d.lo) + " to " + std::to_string(d.hi);
    out = jnum(std::to_string(v));
  } else if (d.type == 'n') {
    char* end = nullptr;
    double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != 0 || !(v > 0.0009) || v > 1000 || text.find_first_of("eExXnN") != std::string::npos) return key + " is a number above 0 and up to 1000, like 0.5";
    out = jnum(num_text(v));
  } else if (d.type == 'e') {
    std::string all = std::string("|") + d.choices + "|";
    if (all.find("|" + text + "|") == std::string::npos) return key + " is one of " + std::string(d.choices);
    out = json_text(text);
  } else {
    if (key == "ranges") {
      std::vector<int> codes;
      std::string why;
      if (!ranges_of(text, codes, why)) return "ranges: " + why;
    }
    if (key == "loop") {
      long long a = 0, b = 0;
      if (!loop_of(text, a, b)) return "loop is none or START..END in frames, END after START: 0..44100";
    }
    if (key == "fallback" && (text.find("..") != std::string::npos || (!text.empty() && text[0] == '/'))) return "fallback is a font file beside this one, or below it";
    if (key == "atlas" && text.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) return "atlas is a group name: a-z, 0-9, - and _";
    out = json_text(text);
  }
  return "";
}

JsonValue default_settings(Kind k) {
  JsonValue s = jobj();
  for (const Def& d : defs(k)) {
    JsonValue v;
    parse_setting(d, d.fallback, v);
    s.fields.emplace_back(d.key, v);
  }
  return s;
}

std::string str_of(const JsonValue& o, const std::string& key) {
  const JsonValue* v = o.find(key);
  return v == nullptr ? "" : v->kind == JsonValue::Bool ? (v->yes ? "true" : "false") : v->text;
}
long long int_of(const JsonValue& o, const std::string& key) { return std::atoll(str_of(o, key).c_str()); }
bool bool_of(const JsonValue& o, const std::string& key) { return str_of(o, key) == "true"; }

// --- Files, digests and the cache. ---

bool read_bytes(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::stringstream b;
  b << in.rdbuf();
  out = b.str();
  return true;
}

bool write_bytes(const std::string& path, const std::string& bytes) {
  std::error_code ec;
  fs::create_directories(fs::path(path).parent_path(), ec);
  // A write lands whole or not at all: a temp file beside it, then a rename.
  std::string temp = path + ".part" + std::to_string(::getpid());
  {
    std::ofstream out(temp, std::ios::binary);
    if (!(out << bytes)) return false;
  }
  fs::rename(temp, path, ec);
  if (ec) fs::remove(temp, ec);
  return !ec;
}

std::string fnv64(const std::string& bytes) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : bytes) h = (h ^ c) * 0x100000001b3ull;
  char b[17];
  std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
  return b;
}

std::string cache_dir() {
  const char* env = std::getenv("KEEL_IMPORT_DIR");
  if (env != nullptr && *env != 0) return env;
  const char* home = std::getenv("HOME");
  return (fs::path(home != nullptr ? home : ".") / ".keel" / "imports").string();
}

std::string cache_path(const std::string& key, const std::string& ext) { return (fs::path(cache_dir()) / key.substr(0, 2) / (key + ext)).string(); }

std::string engine_root() {
  const std::string& folder = target_list().folder;
  return folder.empty() ? "" : fs::path(folder).parent_path().parent_path().string();
}

// --- What a source is, and what each class uses. ---

struct Source {
  std::string path, bytes, digest;
  Kind kind = Kind::None;
  std::string fallback_bytes, fallback_digest;  // A font's fallback.
  JsonValue facts = jobj();
  bool decoded = false;
  media::Image image;
  media::Sound sound;
  media::FontFacts font;
};

// The facts a class's settings resolve against: read without the full decode where that's cheap.
bool read_facts(Source& s, std::string& why) {
  const auto* d = reinterpret_cast<const uint8_t*>(s.bytes.data());
  const size_t n = s.bytes.size();
  s.facts = jobj();
  if (s.kind == Kind::Image) {
    if (!media::decode_png(d, n, s.image, why)) return false;
    std::set<uint32_t> colours;
    bool alpha = false;
    for (size_t i = 0; i < s.image.rgba.size(); i += 4) {
      if (s.image.rgba[i + 3] != 255) alpha = true;
      if (s.image.rgba[i + 3] != 0) colours.insert(uint32_t(s.image.rgba[i]) | uint32_t(s.image.rgba[i + 1]) << 8 | uint32_t(s.image.rgba[i + 2]) << 16);
    }
    s.facts.set("width") = json_number(s.image.width);
    s.facts.set("height") = json_number(s.image.height);
    s.facts.set("alpha") = jbool(alpha);
    s.facts.set("colours") = json_number((long long)colours.size());
    s.decoded = true;
  } else if (s.kind == Kind::Audio) {
    if (!media::decode_audio(d, n, s.sound, why)) return false;
    s.facts.set("format") = json_text(s.sound.format);
    s.facts.set("rate") = json_number(s.sound.rate);
    s.facts.set("channels") = json_number(s.sound.channels);
    s.facts.set("bits") = json_number(s.sound.bits);
    s.facts.set("float") = jbool(s.sound.floating);
    s.facts.set("frames") = json_number((long long)s.sound.frames());
    s.facts.set("seconds") = jnum(num_text(std::round(double(s.sound.frames()) / s.sound.rate * 1000) / 1000));
    s.decoded = true;
  } else if (s.kind == Kind::Font) {
    std::vector<uint8_t> bytes(s.bytes.begin(), s.bytes.end());
    if (!media::font_facts(bytes, s.font, why)) return false;
    s.facts.set("format") = json_text(s.font.format);
    s.facts.set("family") = json_text(s.font.family);
    s.facts.set("glyphs") = json_number(s.font.glyphs);
    s.facts.set("unitsPerEm") = json_number(s.font.units_per_em);
    s.decoded = true;
  }
  // A model's facts come from the pipeline (read_model_facts), the first time it runs.
  return true;
}

// The settings a class makes from: the import's, its class overrides, then each `auto` and 0 made the class's own.
JsonValue use_for(Kind k, const Limits& c, const JsonValue& settings, const JsonValue& classes, const JsonValue& facts) {
  JsonValue u = settings;
  if (const JsonValue* over = classes.find(c.id))
    for (const auto& [key, v] : over->fields) u.set(key) = v;
  if (k == Kind::Image) {
    if (str_of(u, "palette") == "auto") u.set("palette") = json_text(str_of(u, "colour") == "rgba" && c.tile == 0 ? "rgba" : c.palette);
    long long colours = int_of(u, "colours");
    if (colours == 0) colours = str_of(u, "colour") == "indexed" && c.colours == 0 ? 256 : c.colours;
    if (c.colours > 0 && colours > c.colours) colours = c.colours;
    u.set("colours") = json_number(colours);
    if (c.tile > 0) u.set("mips") = jbool(false);
  } else if (k == Kind::Audio) {
    long long source = int_of(facts, "rate");
    long long rate = int_of(u, "rate") == 0 ? source : int_of(u, "rate");
    u.set("rate") = json_number(std::min<long long>(rate, c.rate));
    long long want = str_of(u, "channels") == "mono" ? 1 : str_of(u, "channels") == "stereo" ? 2 : int_of(facts, "channels");
    u.set("channels") = json_text(std::min<long long>(want, c.channels) == 1 ? "mono" : "stereo");
    u.set("bits") = json_number(c.bits);
    if (!c.stream) u.set("stream") = jbool(false);
  } else if (k == Kind::Font) {
    std::string mode = str_of(u, "mode") == "auto" ? c.font : str_of(u, "mode");
    if (c.tile > 0 && mode != "bitmap") mode = "bitmap";
    u.set("mode") = json_text(mode);
    u.set("size") = json_number(std::min<long long>(int_of(u, "size"), c.font_px));
  } else if (k == Kind::Model) {
    long long v = int_of(u, "voxels") == 0 ? c.voxels : std::min<long long>(int_of(u, "voxels"), c.voxels);
    u.set("voxels") = json_number(v);
    if (!c.mesh) u.set("keep.mesh") = jbool(false);
  }
  return u;
}

// What a class was asked for before its limits: the import's settings with that class's overrides.
JsonValue asked_for(const std::string& cls, const JsonValue& settings, const JsonValue& classes) {
  JsonValue u = settings;
  if (const JsonValue* over = classes.find(cls))
    for (const auto& [key, v] : over->fields) u.set(key) = v;
  return u;
}

// --- Outputs. ---

struct Output {
  std::string cls, name, ext;
  JsonValue use = jobj();
  std::string key;
  std::string outcome, why;
  std::string bytes;  // When made here.
  bool dropped = false;
  // From the bytes, or the cache's record.
  std::string digest, fnv;
  long long size = 0;
  bool cached = false;
};

std::string output_key(const Source& s, const Output& o) {
  return sha256("molten-import@1|" + std::to_string(kImporter) + "|" + kind_name(s.kind) + "|" + s.digest + "|" + s.fallback_digest + "|" + o.cls + "|" + o.name + "|" + write_json(o.use));
}

// The outputs a source makes, before any is made: names, classes, settings and keys.
std::vector<Output> plan_outputs(const Source& s, const JsonValue& settings, const JsonValue& classes) {
  std::vector<Output> out;
  for (const Limits& c : kClasses) {
    JsonValue u = use_for(s.kind, c, settings, classes, s.facts);
    auto add = [&](const std::string& name, const std::string& ext) {
      Output o;
      o.cls = c.id, o.name = name, o.ext = ext, o.use = u;
      out.push_back(o);
    };
    if (s.kind == Kind::Image) {
      add("image", ".png");
      if (bool_of(u, "mips")) {
        int w = int(int_of(s.facts, "width")), h = int(int_of(s.facts, "height"));
        for (int level = 1; (w > 1 || h > 1) && level <= 12; level += 1) {
          w = std::max(1, w / 2), h = std::max(1, h / 2);
          add("mip" + std::to_string(level), ".png");
        }
      }
    } else if (s.kind == Kind::Audio) {
      add("sound", ".wav");
    } else if (s.kind == Kind::Font) {
      add("atlas", ".png");
      add("metrics", ".json");
    } else if (s.kind == Kind::Model) {
      add("voxels", ".json");
      if (str_of(u, "as") == "parts") add("parts", ".json");
      if (bool_of(u, "keep.skin") && bool_of(s.facts, "skinned")) add("rig", ".json");
      add("mesh", lower(fs::path(s.path).extension().string()));
      if (int_of(s.facts, "animations") > 0) add("animations", ".json");
    }
  }
  Output thumb;
  thumb.cls = "*", thumb.name = "thumbnail", thumb.ext = ".png";
  out.push_back(thumb);
  for (Output& o : out) o.key = output_key(s, o);
  return out;
}

// --- Making outputs. ---

media::Image resize(const media::Image& in, int w, int h, bool linear) {
  media::Image out;
  out.width = w, out.height = h;
  out.rgba.assign(size_t(w) * size_t(h) * 4, 0);
  for (int y = 0; y < h; y += 1)
    for (int x = 0; x < w; x += 1) {
      uint8_t* px = &out.rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
      if (!linear) {
        int sx = int((long long)x * in.width / w), sy = int((long long)y * in.height / h);
        std::memcpy(px, &in.rgba[(size_t(sy) * size_t(in.width) + size_t(sx)) * 4], 4);
        continue;
      }
      // A box: every source pixel this one covers, in whole numbers.
      int x0 = int((long long)x * in.width / w), x1 = std::max(x0 + 1, int((long long)(x + 1) * in.width / w));
      int y0 = int((long long)y * in.height / h), y1 = std::max(y0 + 1, int((long long)(y + 1) * in.height / h));
      long long sum[4] = {0, 0, 0, 0}, n = 0;
      for (int yy = y0; yy < y1 && yy < in.height; yy += 1)
        for (int xx = x0; xx < x1 && xx < in.width; xx += 1, n += 1)
          for (int c = 0; c < 4; c += 1) sum[c] += in.rgba[(size_t(yy) * size_t(in.width) + size_t(xx)) * 4 + size_t(c)];
      for (int c = 0; c < 4; c += 1) px[c] = uint8_t(n > 0 ? (sum[c] + n / 2) / n : 0);
    }
  return out;
}

int pow2_below(int v) {
  int p = 1;
  while (p * 2 <= v) p *= 2;
  return p;
}

std::string as_string(const std::vector<uint8_t>& v) { return std::string(v.begin(), v.end()); }

void make_image(const Source& s, Output& o) {
  const media::Image& src = s.image;
  const Limits& c = *limits_of(o.cls);
  const JsonValue& u = o.use;
  const bool linear = str_of(u, "filter") == "linear";
  std::vector<std::string> why;
  media::Image im = src;
  int w = im.width, h = im.height;
  if (std::max(w, h) > c.image_max) {
    double k = double(c.image_max) / std::max(w, h);
    w = std::max(1, int(w * k)), h = std::max(1, int(h * k));
  }
  if (c.pow2) w = pow2_below(w), h = pow2_below(h);
  if (w != im.width || h != im.height) {
    why.push_back("resized " + std::to_string(im.width) + "x" + std::to_string(im.height) + " to " + std::to_string(w) + "x" + std::to_string(h) + (c.pow2 ? " (powers of two)" : "") + " for " + o.cls + "'s " + std::to_string(c.image_max) + " px");
    im = resize(im, w, h, linear);
  }
  // Mip levels: each half the last, from the class's image.
  if (o.name.rfind("mip", 0) == 0) {
    int level = std::atoi(o.name.c_str() + 3);
    for (int i = 0; i < level; i += 1) im = resize(im, std::max(1, im.width / 2), std::max(1, im.height / 2), true);
    why.clear();
    why.push_back("mip level " + std::to_string(level));
  }
  const std::string palette = str_of(u, "palette");
  const long long keep = int_of(u, "colours");
  if (c.tile > 0) {
    // Tiles: one bit of alpha.
    bool cut = false;
    for (size_t i = 3; i < im.rgba.size(); i += 4)
      if (im.rgba[i] != 0 && im.rgba[i] != 255) im.rgba[i] = im.rgba[i] >= 128 ? 255 : 0, cut = true;
    if (cut) why.push_back("alpha to on or off");
  }
  if (palette != "rgba") {
    bool moved = false;
    for (size_t i = 0; i < im.rgba.size(); i += 4) {
      art::Rgb from{im.rgba[i], im.rgba[i + 1], im.rgba[i + 2]};
      const std::string model = palette == "mono" ? "dmg" : palette;  // A target's `mono` is the DMG's four greens.
      art::Rgb to = art::machine_rgb(model, art::machine_code(model, from));
      if (to != from) moved = true;
      for (int k = 0; k < 3; k += 1) im.rgba[i + size_t(k)] = uint8_t(to[size_t(k)]);
    }
    if (moved) why.push_back(palette + " colour");
  }
  if (keep > 0) {
    // The most used colours stay (ties by value), and every other moves to its nearest.
    std::map<uint32_t, long long> count;
    for (size_t i = 0; i < im.rgba.size(); i += 4)
      if (im.rgba[i + 3] != 0) count[uint32_t(im.rgba[i]) | uint32_t(im.rgba[i + 1]) << 8 | uint32_t(im.rgba[i + 2]) << 16] += 1;
    if ((long long)count.size() > keep) {
      std::vector<std::pair<long long, uint32_t>> order;
      for (const auto& [rgb, n] : count) order.emplace_back(-n, rgb);
      std::sort(order.begin(), order.end());
      order.resize(size_t(keep));
      std::map<uint32_t, uint32_t> to;
      for (const auto& [rgb, n] : count) {
        (void)n;
        long long best = -1;
        uint32_t pick = rgb;
        for (const auto& [m, k] : order) {
          (void)m;
          long long dr = long(rgb & 255) - long(k & 255), dg = long((rgb >> 8) & 255) - long((k >> 8) & 255), db = long((rgb >> 16) & 255) - long((k >> 16) & 255);
          long long dist = dr * dr * 2 + dg * dg * 4 + db * db * 3;
          if (best < 0 || dist < best) best = dist, pick = k;
        }
        to[rgb] = pick;
      }
      for (size_t i = 0; i < im.rgba.size(); i += 4) {
        if (im.rgba[i + 3] == 0) continue;
        uint32_t k = to[uint32_t(im.rgba[i]) | uint32_t(im.rgba[i + 1]) << 8 | uint32_t(im.rgba[i + 2]) << 16];
        im.rgba[i] = uint8_t(k & 255), im.rgba[i + 1] = uint8_t((k >> 8) & 255), im.rgba[i + 2] = uint8_t((k >> 16) & 255);
      }
      why.push_back(std::to_string(count.size()) + " colours to " + std::to_string(keep));
    }
  }
  if (c.tile > 0 && (im.width % c.tile != 0 || im.height % c.tile != 0)) {
    media::Image padded;
    padded.width = (im.width + c.tile - 1) / c.tile * c.tile, padded.height = (im.height + c.tile - 1) / c.tile * c.tile;
    padded.rgba.assign(size_t(padded.width) * size_t(padded.height) * 4, 0);
    for (int y = 0; y < im.height; y += 1) std::memcpy(&padded.rgba[size_t(y) * size_t(padded.width) * 4], &im.rgba[size_t(y) * size_t(im.width) * 4], size_t(im.width) * 4);
    why.push_back("padded to " + std::to_string(padded.width) + "x" + std::to_string(padded.height) + ", whole " + std::to_string(c.tile) + " px tiles");
    im = padded;
  }
  o.bytes = as_string(media::encode_png(im));
  o.outcome = im.width == src.width && im.height == src.height && im.rgba == src.rgba ? "exact" : "hybrid";
  std::string text;
  for (const std::string& w2 : why) text += (text.empty() ? "" : "; ") + w2;
  o.why = o.outcome == "exact" ? "as drawn" : text;
}

void make_audio(const Source& s, Output& o, const JsonValue& asked) {
  const Limits& c = *limits_of(o.cls);
  const JsonValue& u = o.use;
  const media::Sound& in = s.sound;
  const double seconds = double(in.frames()) / in.rate;
  if (c.seconds > 0 && seconds > c.seconds) {
    o.dropped = true, o.outcome = "dropped";
    o.why = num_text(std::round(seconds * 100) / 100) + " s is longer than " + o.cls + " holds (" + num_text(c.seconds) + " s): cut it, or play it with the class's own sound";
    return;
  }
  const int rate = int(int_of(u, "rate")), channels = str_of(u, "channels") == "mono" ? 1 : 2, bits = int(int_of(u, "bits"));
  std::vector<float> samples = media::rechannel(in.samples, in.channels, channels);
  samples = media::resample(samples, channels, in.rate, rate);
  o.bytes = as_string(media::encode_wav(rate, channels, bits, samples));
  std::vector<std::string> why;
  if (rate != in.rate) why.push_back(std::to_string(in.rate) + " Hz to " + std::to_string(rate));
  if (channels != in.channels) why.push_back(std::to_string(in.channels) + " channels to " + std::to_string(channels));
  if (bits != in.bits || in.floating) why.push_back(std::string(in.floating ? "float" : std::to_string(in.bits) + "-bit") + " to " + std::to_string(bits) + "-bit");
  long long la = -1, lb = -1;
  loop_of(str_of(u, "loop"), la, lb);
  if (la >= 0 && lb > (long long)in.frames()) why.push_back("the loop ends past the sound's " + std::to_string(in.frames()) + " frames, so it ends there");
  if (bool_of(asked, "stream") && !bool_of(o.use, "stream")) why.push_back("held in memory: " + o.cls + " doesn't stream");
  o.outcome = why.empty() ? "exact" : "hybrid";
  std::string text;
  for (const std::string& w : why) text += (text.empty() ? "" : "; ") + w;
  o.why = why.empty() ? "as recorded" : text;
}

void make_font(const Source& s, Output& atlas_out, Output& metrics_out, const JsonValue& settings) {  // settings: as asked, for this class
  const JsonValue& u = atlas_out.use;
  std::vector<int> codes;
  std::string why;
  ranges_of(str_of(u, "ranges"), codes, why);
  std::vector<std::vector<uint8_t>> fonts{std::vector<uint8_t>(s.bytes.begin(), s.bytes.end())};
  if (!s.fallback_bytes.empty()) fonts.emplace_back(s.fallback_bytes.begin(), s.fallback_bytes.end());
  media::Atlas atlas;
  for (Output* o : {&atlas_out, &metrics_out}) o->outcome = "failed";
  if (!media::font_atlas(fonts, codes, int(int_of(u, "size")), str_of(u, "mode"), int(int_of(u, "spread")), atlas, why)) {
    atlas_out.why = metrics_out.why = why;
    atlas_out.dropped = metrics_out.dropped = true;
    return;
  }
  atlas_out.bytes = as_string(media::encode_png(atlas.image));
  metrics_out.bytes = media::font_json(atlas, s.font);
  std::vector<std::string> notes;
  std::string asked_mode = str_of(settings, "mode");
  if (asked_mode != "auto" && asked_mode != str_of(u, "mode")) notes.push_back(asked_mode + " glyphs as " + str_of(u, "mode") + " on " + atlas_out.cls);
  if (int_of(settings, "size") != int_of(u, "size")) notes.push_back(std::to_string(int_of(settings, "size")) + " px to " + std::to_string(int_of(u, "size")));
  int missing = 0, fallback = 0;
  for (const media::Glyph& g : atlas.glyphs) missing += g.font < 0 ? 1 : 0, fallback += g.font > 0 ? 1 : 0;
  if (missing > 0) notes.push_back(std::to_string(missing) + " of " + std::to_string(atlas.glyphs.size()) + " codes are in no font");
  if (fallback > 0) notes.push_back(std::to_string(fallback) + " from the fallback");
  std::string text;
  for (const std::string& n : notes) text += (text.empty() ? "" : "; ") + n;
  for (Output* o : {&atlas_out, &metrics_out}) o->outcome = notes.empty() || (notes.size() == 1 && fallback > 0) ? "exact" : "hybrid", o->why = text.empty() ? str_of(u, "mode") + " glyphs at " + str_of(u, "size") + " px" : text;
}

media::Image waveform(const media::Sound& snd) {
  media::Image im;
  im.width = 128, im.height = 32;
  im.rgba.assign(size_t(128 * 32 * 4), 0);
  const size_t frames = snd.frames();
  for (int x = 0; x < 128 && frames > 0; x += 1) {
    size_t a = frames * size_t(x) / 128, b = std::max(a + 1, frames * size_t(x + 1) / 128);
    float lo = 0, hi = 0;
    for (size_t f = a; f < b && f < frames; f += 1)
      for (int c = 0; c < snd.channels; c += 1) lo = std::min(lo, snd.samples[f * size_t(snd.channels) + size_t(c)]), hi = std::max(hi, snd.samples[f * size_t(snd.channels) + size_t(c)]);
    int y0 = 16 - int(std::lround(hi * 15)), y1 = 16 - int(std::lround(lo * 15));
    for (int y = std::max(0, y0); y <= std::min(31, y1); y += 1) {
      uint8_t* p = &im.rgba[(size_t(y) * 128 + size_t(x)) * 4];
      p[0] = 64, p[1] = 160, p[2] = 224, p[3] = 255;
    }
  }
  return im;
}

// Runs packages/import's pipeline once for every resolution the outputs want. Fills the model's facts too.
bool run_model(Source& s, const std::vector<int>& voxels, const JsonValue& u, const std::string& dir, std::string& why) {
  const std::string root = engine_root();
  const fs::path tool = fs::path(root) / "packages/import/tools/molten-model.ts";
  const fs::path hook = fs::path(root) / "packages/recipes/tools/engine-resolve.mjs";
  std::error_code ec;
  if (root.empty() || !fs::is_regular_file(tool, ec)) {
    why = "packages/import isn't beside this molten, so a model can't import: run the molten in a keel-engine checkout";
    return false;
  }
  std::string list;
  for (int v : voxels) list += (list.empty() ? "" : ",") + std::to_string(v);
  std::string stem = lower(fs::path(s.path).stem().string());
  std::string name;
  for (char c : stem) name += std::isalnum(static_cast<unsigned char>(c)) ? c : '-';
  std::string args = "{\"voxels\":[" + list + "],\"scale\":" + str_of(u, "scale") + ",\"up\":\"" + str_of(u, "up") + "\",\"as\":\"" + str_of(u, "as") + "\",\"skin\":" + str_of(u, "keep.skin") + ",\"name\":" + json_string(name.empty() ? "model" : name) + "}";
  const char* node = std::getenv("KEEL_NODE");
  std::string command = shell_quote(node != nullptr && *node != 0 ? node : "node") + " --no-use-std-math-pow --no-deprecation --import " + shell_quote(hook.string()) + " " + shell_quote(tool.string()) + " " +
                        shell_quote(fs::absolute(s.path, ec).string()) + " " + shell_quote(dir) + " " + shell_quote(args) + " 2>&1";
  FILE* pipe = popen(command.c_str(), "r");
  if (pipe == nullptr) {
    why = "couldn't start node";
    return false;
  }
  std::string said;
  char buf[4096];
  size_t got = 0;
  while ((got = std::fread(buf, 1, sizeof buf, pipe)) > 0) said.append(buf, got);
  int status = pclose(pipe);
  if (status != 0) {
    while (!said.empty() && (said.back() == '\n' || said.back() == ' ')) said.pop_back();
    size_t cut = said.rfind('\n', said.size() > 600 ? said.size() - 600 : 0);
    why = "the import pipeline stopped: " + (said.size() > 600 && cut != std::string::npos ? said.substr(cut + 1) : said);
    return false;
  }
  std::string text;
  JsonValue facts;
  if (!read_bytes((fs::path(dir) / "facts.json").string(), text) || !parse_json(text, facts)) {
    why = "the import pipeline wrote no facts.json";
    return false;
  }
  s.facts = facts;
  return true;
}

// Reads the model's facts from the pipeline at the coarsest resolution when the sidecar doesn't have them.
bool model_facts(Source& s, const JsonValue& settings, const std::string& work, std::string& why) {
  JsonValue u = settings;
  u.set("as") = json_text("voxels");
  return run_model(s, {8}, u, work, why);
}

std::string temp_dir(const std::string& tag) {
  std::error_code ec;
  fs::path base = fs::temp_directory_path(ec);
  fs::path dir = base / ("molten-import-" + std::to_string(::getpid()) + "-" + tag);
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  return dir.string();
}

// Each output's bytes, from the cache where its key is, else made. Fills digests and sizes.
bool make_outputs(Source& s, std::vector<Output>& outs, const JsonValue& settings, const JsonValue& classes, int& made, int& cached, std::string& why) {
  made = cached = 0;
  std::vector<Output*> missing;
  for (Output& o : outs) {
    std::string meta;
    JsonValue m;
    if (read_bytes(cache_path(o.key, ".about.json"), meta) && parse_json(meta, m) && m.str("key") == o.key) {
      o.outcome = m.str("outcome"), o.why = m.str("why"), o.digest = m.str("digest"), o.fnv = m.str("fnv64"), o.size = m.num("bytes");
      o.dropped = o.outcome == "dropped" || o.outcome == "failed";
      std::error_code ec;
      if (o.dropped || fs::is_regular_file(cache_path(o.key, o.ext), ec)) {
        o.cached = true;
        cached += 1;
        continue;
      }
    }
    missing.push_back(&o);
  }
  if (missing.empty()) return true;
  if (s.kind == Kind::Font) {
    // An atlas and its metrics are made together: when one is missing, both are.
    for (Output& o : outs) {
      if (o.cls == "*" || std::find(missing.begin(), missing.end(), &o) != missing.end()) continue;
      for (Output* m : std::vector<Output*>(missing))
        if (m->cls == o.cls && m->name != o.name && m->cls != "*") {
          o.cached = false, cached -= 1;
          missing.push_back(&o);
          break;
        }
    }
  }
  if (s.kind != Kind::Model && !s.decoded) {
    if (!read_facts(s, why)) return false;
  }
  if (s.kind == Kind::Model) {
    int finest = 0;  // The thumbnail draws the finest.
    for (const Output& o : outs)
      if (o.cls != "*") finest = std::max(finest, int(int_of(o.use, "voxels")));
    // Every class's settings agree on scale, up, as and skin unless a class overrides them: run per distinct set.
    std::map<std::string, std::vector<Output*>> by;
    for (Output* o : missing) {
      JsonValue u = o->cls == "*" ? JsonValue() : o->use;
      std::string group = o->cls == "*" ? "" : str_of(u, "scale") + "|" + str_of(u, "up") + "|" + str_of(u, "as") + "|" + str_of(u, "keep.skin");
      by[group].push_back(o);
    }
    for (auto& [group, list] : by) {
      JsonValue u = list[0]->cls == "*" ? settings : list[0]->use;
      std::vector<int> want;
      for (Output* o : list) {
        if (o->cls == "*") want.push_back(finest);
        else if (int_of(o->use, "voxels") > 0) want.push_back(int(int_of(o->use, "voxels")));
      }
      if (want.empty()) want.push_back(finest);
      std::sort(want.begin(), want.end());
      want.erase(std::unique(want.begin(), want.end()), want.end());
      // The thumbnail is drawn at the finest resolution asked in this run: ask for the finest of all.
      if (std::find(want.begin(), want.end(), finest) == want.end()) want.push_back(finest);
      std::string dir = temp_dir(group.empty() ? "thumb" : sha256(group).substr(0, 8));
      if (!run_model(s, want, u, dir, why)) return false;
      for (Output* o : list) {
        std::string v = o->cls == "*" ? "" : std::to_string(int_of(o->use, "voxels"));
        if (o->name == "thumbnail") {
          read_bytes((fs::path(dir) / "thumbnail.png").string(), o->bytes);
          o->outcome = "exact", o->why = "the model's voxels, iso";
        } else if (o->name == "voxels" || o->name == "parts" || o->name == "rig") {
          if (!read_bytes((fs::path(dir) / (o->name + "-" + v + ".json")).string(), o->bytes)) {
            o->dropped = true, o->outcome = "dropped", o->why = o->name == "rig" ? "it doesn't read as a creature, so there's no rig" : "the pipeline made no " + o->name;
            continue;
          }
          int asked = int_of(settings, "voxels") == 0 ? 64 : int(int_of(settings, "voxels"));
          bool lowered = int_of(o->use, "voxels") < asked;
          o->outcome = lowered ? "hybrid" : "exact";
          o->why = o->name + " at " + v + " cells along its longest side" + (lowered ? " (" + o->cls + " holds " + v + ")" : "");
        } else if (o->name == "mesh") {
          if (!bool_of(o->use, "keep.mesh")) {
            o->dropped = true, o->outcome = "dropped";
            o->why = limits_of(o->cls)->mesh ? "keep.mesh is false" : o->cls + " draws no meshes: its voxels stand in";
          } else {
            o->bytes = s.bytes;
            o->outcome = "exact", o->why = "the source, as it is";
          }
        } else if (o->name == "animations") {
          o->dropped = true, o->outcome = "dropped";
          o->why = std::to_string(int_of(s.facts, "animations")) + " animation(s) counted, not imported: animation channels are M25";
        }
      }
      std::error_code ec;
      fs::remove_all(dir, ec);
    }
  } else {
    for (size_t i = 0; i < missing.size(); i += 1) {
      Output& o = *missing[i];
      if (o.name == "thumbnail") {
        if (s.kind == Kind::Image) {
          media::Image t = s.image;
          if (std::max(t.width, t.height) > 128) {
            double k = 128.0 / std::max(t.width, t.height);
            t = resize(t, std::max(1, int(t.width * k)), std::max(1, int(t.height * k)), true);
          }
          o.bytes = as_string(media::encode_png(t));
          o.why = "the image, at most 128 px";
        } else if (s.kind == Kind::Audio) {
          o.bytes = as_string(media::encode_png(waveform(s.sound)));
          o.why = "its waveform";
        } else {
          std::vector<int> codes;
          for (int c = 32; c < 127; c += 1) codes.push_back(c);
          media::Atlas a;
          std::vector<std::vector<uint8_t>> fonts{std::vector<uint8_t>(s.bytes.begin(), s.bytes.end())};
          if (media::font_atlas(fonts, codes, 16, "alpha", 0, a, why)) {
            for (size_t p = 0; p < a.image.rgba.size(); p += 4) a.image.rgba[p] = a.image.rgba[p + 1] = a.image.rgba[p + 2] = 24;
            o.bytes = as_string(media::encode_png(a.image));
          }
          o.why = "its printable ASCII at 16 px";
        }
        o.outcome = o.bytes.empty() ? "failed" : "exact";
        o.dropped = o.bytes.empty();
      } else if (s.kind == Kind::Image) {
        make_image(s, o);
      } else if (s.kind == Kind::Audio) {
        make_audio(s, o, asked_for(o.cls, settings, classes));
      } else if (s.kind == Kind::Font && o.name == "atlas") {
        Output* metrics = nullptr;
        for (Output& m : outs)
          if (m.cls == o.cls && m.name == "metrics") metrics = &m;
        make_font(s, o, *metrics, asked_for(o.cls, settings, classes));
      }
    }
  }
  for (Output* o : missing) {
    if (!o->dropped) {
      o->digest = "sha256:" + sha256(o->bytes), o->fnv = fnv64(o->bytes), o->size = (long long)o->bytes.size();
      if (!write_bytes(cache_path(o->key, o->ext), o->bytes)) {
        why = "couldn't write the cache at " + cache_dir() + ": set KEEL_IMPORT_DIR";
        return false;
      }
    } else {
      o->digest.clear(), o->fnv.clear(), o->size = 0;
    }
    std::string meta = "{\"key\":" + json_string(o->key) + ",\"outcome\":" + json_string(o->outcome) + ",\"why\":" + json_string(o->why) + ",\"digest\":" + json_string(o->digest) + ",\"fnv64\":" + json_string(o->fnv) +
                       ",\"bytes\":" + std::to_string(o->size) + "}\n";
    if (!write_bytes(cache_path(o->key, ".about.json"), meta)) {
      why = "couldn't write the cache at " + cache_dir() + ": set KEEL_IMPORT_DIR";
      return false;
    }
    made += 1;
  }
  return true;
}

// --- The sidecar. ---

JsonValue sidecar_json(const Source& s, const JsonValue& settings, const JsonValue& classes, const std::vector<Output>& outs) {
  JsonValue j = jobj();
  j.set("schema") = json_text("molten-import@1");
  j.set("source") = json_text(fs::path(s.path).filename().string());
  j.set("kind") = json_text(kind_name(s.kind));
  j.set("digest") = json_text(s.digest);
  j.set("bytes") = json_number((long long)s.bytes.size());
  j.set("importer") = json_number(kImporter);
  j.set("settings") = settings;
  j.set("classes") = classes;
  j.set("facts") = s.facts;
  if (!s.fallback_digest.empty()) j.set("fallback") = json_text(s.fallback_digest);
  JsonValue list = jarr();
  for (const Output& o : outs) {
    JsonValue x = jobj();
    x.set("class") = json_text(o.cls);
    x.set("name") = json_text(o.name);
    if (o.dropped) x.set("file") = JsonValue();
    else x.set("file") = json_text(o.key.substr(0, 2) + "/" + o.key + o.ext);
    x.set("key") = json_text(o.key);
    if (o.dropped) x.set("digest") = JsonValue(), x.set("fnv64") = JsonValue();
    else x.set("digest") = json_text(o.digest), x.set("fnv64") = json_text(o.fnv);
    x.set("bytes") = json_number(o.size);
    x.set("outcome") = json_text(o.outcome);
    x.set("why") = json_text(o.why);
    if (o.cls != "*") x.set("use") = o.use;
    list.items.push_back(x);
  }
  j.set("outputs") = list;
  return j;
}

std::string sidecar_text(const JsonValue& j) { return write_json(j, true) + "\n"; }

// Settings in their defined order, each checked: what a sidecar holds (from a person or the editor) is checked as
// --set is. Unknown keys and bad values are named.
bool clean_settings(Kind k, const JsonValue* given, JsonValue& out, std::string& why) {
  out = default_settings(k);
  if (given == nullptr) return true;
  for (const auto& [key, v] : given->fields) {
    const Def* d = def_of(k, key);
    if (d == nullptr) {
      why = "`" + key + "` isn't " + std::string(a_kind(k)) + " setting";
      return false;
    }
    JsonValue parsed;
    std::string text = v.kind == JsonValue::Bool ? (v.yes ? "true" : "false") : v.text;
    std::string bad = parse_setting(*d, text, parsed);
    if (!bad.empty()) {
      why = bad;
      return false;
    }
    out.set(key) = parsed;
  }
  return true;
}

bool clean_classes(Kind k, const JsonValue* given, JsonValue& out, std::string& why) {
  out = jobj();
  if (given == nullptr) return true;
  for (const Limits& c : kClasses) {
    const JsonValue* over = given->find(c.id);
    if (over == nullptr || over->fields.empty()) continue;
    JsonValue clean = jobj();
    for (const Def& d : defs(k)) {
      const JsonValue* v = over->find(d.key);
      if (v == nullptr) continue;
      JsonValue parsed;
      std::string bad = parse_setting(d, v->kind == JsonValue::Bool ? (v->yes ? "true" : "false") : v->text, parsed);
      if (!bad.empty()) {
        why = std::string(c.id) + ": " + bad;
        return false;
      }
      clean.set(d.key) = parsed;
    }
    for (const auto& [key, v] : over->fields) {
      (void)v;
      if (def_of(k, key) == nullptr) {
        why = std::string(c.id) + ": `" + key + "` isn't " + std::string(a_kind(k)) + " setting";
        return false;
      }
    }
    out.set(c.id) = clean;
  }
  for (const auto& [cls, v] : given->fields) {
    (void)v;
    if (limits_of(cls) == nullptr) {
      why = "`" + cls + "` isn't a class: tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders or modern";
      return false;
    }
  }
  return true;
}

// --set K=V, or class.CLASS.K=V. `default` takes the setting back to its default (or off the class).
bool apply_set(Kind k, const std::string& text, JsonValue& settings, JsonValue& classes, std::string& why) {
  size_t eq = text.find('=');
  if (eq == std::string::npos) {
    why = "--set takes KEY=VALUE: `" + text + "`";
    return false;
  }
  std::string key = text.substr(0, eq), value = text.substr(eq + 1);
  std::string cls;
  if (key.rfind("class.", 0) == 0) {
    size_t dot = key.find('.', 6);
    cls = dot == std::string::npos ? "" : key.substr(6, dot - 6);
    if (limits_of(cls) == nullptr) {
      why = "`" + key + "`: name a class, class.tiles-8.KEY (tiles-8, tiles-16, early-3d, fixed-gpu, early-shaders, modern)";
      return false;
    }
    key = key.substr(dot + 1);
  }
  const Def* d = def_of(k, key);
  if (d == nullptr) {
    std::string keys;
    for (const Def& x : defs(k)) keys += (keys.empty() ? "" : ", ") + std::string(x.key);
    why = "`" + key + "` isn't " + std::string(a_kind(k)) + " setting: " + keys;
    return false;
  }
  if (value == "default") {
    if (cls.empty()) {
      JsonValue v;
      parse_setting(*d, d->fallback, v);
      settings.set(key) = v;
    } else if (JsonValue* over = const_cast<JsonValue*>(classes.find(cls))) {
      over->fields.erase(std::remove_if(over->fields.begin(), over->fields.end(), [&](const auto& f) { return f.first == key; }), over->fields.end());
      if (over->fields.empty()) classes.fields.erase(std::remove_if(classes.fields.begin(), classes.fields.end(), [&](const auto& f) { return f.first == cls; }), classes.fields.end());
    }
    return true;
  }
  JsonValue v;
  why = parse_setting(*d, value, v);
  if (!why.empty()) return false;
  if (cls.empty()) {
    settings.set(key) = v;
  } else {
    JsonValue all = classes;
    all.set(cls).kind = JsonValue::Obj;
    all.set(cls).set(key) = v;
    return clean_classes(k, &all, classes, why);  // Back in class order and key order.
  }
  return true;
}

struct Result {
  bool ok = false;
  std::string error;
  Code code = Code::MOL0603;
  JsonValue sidecar;
  JsonValue before;  // The old sidecar, or Null.
  bool had = false, fresh_before = false, wrote = false;
  int made = 0, cached = 0;
  std::vector<Output> outs;
};

bool load_source(const std::string& path, Source& s, std::string& why) {
  s.path = path;
  s.kind = kind_of(path);
  if (s.kind == Kind::None) {
    why = "molten imports .png, .glb, .gltf, .obj, .stl, .vox, .ttf, .otf, .wav and .ogg: " + fs::path(path).filename().string() + " isn't one";
    return false;
  }
  if (!read_bytes(path, s.bytes)) {
    why = "can't read " + path;
    return false;
  }
  s.digest = "sha256:" + sha256(s.bytes);
  return true;
}

// The one way in: read the file and its sidecar, apply sets, make what's missing, write the sidecar unless only checking.
Result import_one(const std::string& path, const std::vector<std::string>& sets, bool write, bool check = false) {
  Result r;
  Source s;
  if (!load_source(path, s, r.error)) return r;
  const std::string side = import_sidecar(path);
  std::string old_text;
  JsonValue old;
  r.had = read_bytes(side, old_text) && parse_json(old_text, old) && old.kind == JsonValue::Obj && old.str("schema") == "molten-import@1";
  if (r.had) r.before = old;
  JsonValue settings, classes;
  if (r.had && old.str("kind") != kind_name(s.kind)) {
    r.error = side + " says " + old.str("kind") + ", and " + fs::path(path).filename().string() + " is " + kind_name(s.kind) + ": delete the sidecar to start again";
    return r;
  }
  if (!clean_settings(s.kind, r.had ? old.find("settings") : nullptr, settings, r.error) || !clean_classes(s.kind, r.had ? old.find("classes") : nullptr, classes, r.error)) {
    r.error = side + ": " + r.error;
    r.code = Code::MOL0604;
    return r;
  }
  for (const std::string& set : sets) {
    if (!apply_set(s.kind, set, settings, classes, r.error)) {
      r.code = Code::MOL0604;
      return r;
    }
  }
  if (s.kind == Kind::Font && !str_of(settings, "fallback").empty()) {
    fs::path fb = fs::path(path).parent_path() / str_of(settings, "fallback");
    if (!read_bytes(fb.string(), s.fallback_bytes)) {
      r.error = "the fallback " + str_of(settings, "fallback") + " isn't beside " + fs::path(path).filename().string();
      return r;
    }
    s.fallback_digest = "sha256:" + sha256(s.fallback_bytes);
  }
  // Facts: a fresh read for images, sounds and fonts (cheap), the sidecar's for a model with the same digest.
  if (s.kind == Kind::Model) {
    const JsonValue* f = r.had && old.str("digest") == s.digest ? old.find("facts") : nullptr;
    if (f != nullptr && f->kind == JsonValue::Obj && !f->fields.empty()) {
      s.facts = *f;
    } else {
      std::string dir = temp_dir("facts");
      bool ok = model_facts(s, settings, dir, r.error);
      std::error_code ec;
      fs::remove_all(dir, ec);
      if (!ok) return r;
    }
  } else if (!read_facts(s, r.error)) {
    r.error = "can't import " + fs::path(path).filename().string() + ": " + r.error;
    return r;
  }
  r.outs = plan_outputs(s, settings, classes);
  if (r.had) {
    // Fresh: the same source and every output key the same as what's recorded.
    const JsonValue* list = old.find("outputs");
    bool same = list != nullptr && list->items.size() == r.outs.size() && old.str("digest") == s.digest && old.num("importer") == kImporter;
    for (size_t i = 0; same && i < r.outs.size(); i += 1) same = list->items[i].str("key") == r.outs[i].key;
    r.fresh_before = same;
  }
    if (check) {
    r.sidecar = r.had ? old : JsonValue();
    r.ok = true;
    return r;
  }
  if (!make_outputs(s, r.outs, settings, classes, r.made, r.cached, r.error)) return r;
  r.sidecar = sidecar_json(s, settings, classes, r.outs);
  const std::string text = sidecar_text(r.sidecar);
  if (write && text != old_text) {
    if (!write_bytes(side, text)) {
      r.error = "couldn't write " + side;
      return r;
    }
    r.wrote = true;
    activity_touch(side);
  }
  r.ok = true;
  return r;
}

// What changed from the old sidecar: the source, each setting, each output's digest.
JsonValue changes(const Result& r) {
  JsonValue c = jobj();
  const JsonValue& now = r.sidecar;
  const JsonValue& old = r.before;
  c.set("new") = jbool(!r.had);
  c.set("source") = jbool(r.had && old.str("digest") != now.str("digest"));
  JsonValue settings = jarr();
  auto compare = [&](const std::string& prefix, const JsonValue* a, const JsonValue* b) {
    std::vector<std::string> keys;
    for (const JsonValue* v : {a, b})
      if (v != nullptr)
        for (const auto& [key, x] : v->fields) {
          (void)x;
          if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
        }
    for (const std::string& key : keys) {
      const JsonValue* x = a == nullptr ? nullptr : a->find(key);
      const JsonValue* y = b == nullptr ? nullptr : b->find(key);
      std::string xs = x == nullptr ? "" : write_json(*x), ys = y == nullptr ? "" : write_json(*y);
      if (xs == ys) continue;
      JsonValue e = jobj();
      e.set("key") = json_text(prefix + key);
      e.set("old") = x == nullptr ? JsonValue() : *x;
      e.set("new") = y == nullptr ? JsonValue() : *y;
      settings.items.push_back(e);
    }
  };
  if (r.had) {
    compare("", old.find("settings"), now.find("settings"));
    for (const Limits& l : kClasses) {
      const JsonValue* a = old.find("classes") == nullptr ? nullptr : old.find("classes")->find(l.id);
      const JsonValue* b = now.find("classes")->find(l.id);
      compare(std::string("class.") + l.id + ".", a, b);
    }
  }
  c.set("settings") = settings;
  JsonValue outputs = jarr();
  const JsonValue* before = r.had ? old.find("outputs") : nullptr;
  for (const JsonValue& o : now.find("outputs")->items) {
    const JsonValue* was = nullptr;
    if (before != nullptr)
      for (const JsonValue& b : before->items)
        if (b.str("class") == o.str("class") && b.str("name") == o.str("name")) was = &b;
    std::string a = was == nullptr ? "" : was->str("digest") + was->str("outcome"), b = o.str("digest") + o.str("outcome");
    if (r.had && a == b) continue;
    JsonValue e = jobj();
    e.set("class") = json_text(o.str("class"));
    e.set("name") = json_text(o.str("name"));
    e.set("old") = was == nullptr || was->find("digest") == nullptr ? JsonValue() : *was->find("digest");
    e.set("new") = *o.find("digest");
    e.set("outcome") = json_text(o.str("outcome"));
    if (r.had) outputs.items.push_back(e);
  }
  c.set("outputs") = outputs;
  return c;
}

std::string weight_of(const JsonValue& sidecar) { return str_of(*sidecar.find("settings"), "weight"); }

// Per class: the worst outcome of its outputs (failed, dropped, hybrid, exact), with the import's weight, as support does.
JsonValue outcomes(const JsonValue& sidecar) {
  static const std::vector<std::string> rank = {"exact", "hybrid", "dropped", "failed"};
  JsonValue list = jarr();
  for (const Limits& l : kClasses) {
    std::string worst = "exact", why;
    long long bytes = 0;
    for (const JsonValue& o : sidecar.find("outputs")->items) {
      if (o.str("class") != l.id) continue;
      bytes += o.num("bytes");
      // A model's mesh and animations dropped on a class is what the class is; the import holds if its voxels do.
      if (sidecar.str("kind") == "model" && (o.str("name") == "mesh" || o.str("name") == "animations" || o.str("name") == "rig") && o.str("outcome") == "dropped") continue;
      if (std::find(rank.begin(), rank.end(), o.str("outcome")) > std::find(rank.begin(), rank.end(), worst)) worst = o.str("outcome"), why = o.str("why");
      else if (o.str("outcome") == worst && why.empty() && worst != "exact") why = o.str("why");
    }
    JsonValue e = jobj();
    e.set("class") = json_text(l.id);
    e.set("outcome") = json_text(worst);
    e.set("weight") = json_text(weight_of(sidecar));
    e.set("bytes") = json_number(bytes);
    e.set("why") = json_text(worst == "exact" ? "" : why);
    list.items.push_back(e);
  }
  return list;
}

JsonValue target_view(const JsonValue& sidecar, const TargetProfile& t) {
  JsonValue v = jobj();
  v.set("id") = json_text(t.id);
  v.set("class") = json_text(t.cls);
  JsonValue outs = jarr();
  for (const JsonValue& o : sidecar.find("outputs")->items)
    if (o.str("class") == t.cls) outs.items.push_back(o);
  v.set("outputs") = outs;
  std::string machine = t.art.kind == JsonValue::Obj ? t.art.str("colour") : "";
  v.set("machinePalette") = machine.empty() ? JsonValue() : json_text(machine);
  if (sidecar.str("kind") == "image" && !machine.empty()) {
    std::string used;
    for (const JsonValue& o : outs.items)
      if (const JsonValue* u = o.find("use")) used = u->str("palette");
    if (!used.empty() && used != machine) v.set("note") = json_text(t.label + " draws in " + machine + ", and this class's image is " + used + ": set class." + t.cls + ".palette=" + machine + " to make it for this machine");
  }
  return v;
}

void print_result(const std::string& path, const Result& r, const Args& a) {
  const JsonValue c = changes(r);
  if (a.json) {
    JsonValue j = jobj();
    j.set("schema") = json_text("molten-import@1");
    j.set("ok") = jbool(true);
    j.set("file") = json_text(path);
    j.set("sidecar") = json_text(import_sidecar(path));
    j.set("cache") = json_text(cache_dir());
    j.set("kind") = json_text(r.sidecar.str("kind"));
    j.set("fresh") = jbool(r.fresh_before);
    j.set("wrote") = jbool(r.wrote);
    j.set("made") = json_number(r.made);
    j.set("cached") = json_number(r.cached);
    j.set("changed") = c;
    j.set("outcomes") = outcomes(r.sidecar);
    if (!a.target.empty())
      if (const TargetProfile* t = target_list().find(a.target)) j.set("target") = target_view(r.sidecar, *t);
    j.set("import") = r.sidecar;
    std::puts(write_json(j).c_str());
    return;
  }
  std::printf("%s: %s, %s%s; %d made, %d from the cache\n", path.c_str(), r.sidecar.str("kind").c_str(), !r.had ? "imported" : r.fresh_before ? "fresh" : "reimported",
              r.wrote ? " (sidecar written)" : " (sidecar as it was)", r.made, r.cached);
  for (const JsonValue& e : c.find("settings")->items) std::printf("  set %s: %s -> %s\n", e.str("key").c_str(), write_json(*e.find("old")).c_str(), write_json(*e.find("new")).c_str());
  for (const JsonValue& e : c.find("outputs")->items) std::printf("  %s %s: %s\n", e.str("class").c_str(), e.str("name").c_str(), e.str("outcome").c_str());
  for (const JsonValue& o : outcomes(r.sidecar).items) std::printf("  %-14s %-8s %s\n", o.str("class").c_str(), o.str("outcome").c_str(), o.str("why").c_str());
  if (!a.target.empty())
    if (const TargetProfile* t = target_list().find(a.target)) {
      JsonValue v = target_view(r.sidecar, *t);
      std::printf("  %s builds with %s's outputs%s%s\n", t->id.c_str(), t->cls.c_str(), v.find("note") ? ": " : "", v.find("note") ? v.str("note").c_str() : "");
    }
}

// --- Watch. ---

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

struct Seen {
  long long size = -1;
  long long mtime = 0;
  long long side_mtime = -1;
  std::string sidecar;  // What it last wrote or read there: an edit is reported against this, not against itself.
};

long long mtime_of(const fs::path& p) {
  std::error_code ec;
  auto t = fs::last_write_time(p, ec);
  return ec ? -1 : (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

void emit(const JsonValue& e) {
  std::puts(write_json(e).c_str());
  std::fflush(stdout);
}

JsonValue event(const std::string& name) {
  JsonValue e = jobj();
  e.set("schema") = json_text("keel-import@1");
  e.set("event") = json_text(name);
  return e;
}

std::map<std::string, fs::path> importable(const fs::path& dir) {
  std::map<std::string, fs::path> out;
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) break;
    const std::string name = it->path().filename().string();
    if (it->is_directory(ec) && (name.rfind('.', 0) == 0 || name == "node_modules" || name == "build")) {
      it.disable_recursion_pending();
      continue;
    }
    if (name.rfind('.', 0) == 0 || !it->is_regular_file(ec) || kind_of(name) == Kind::None) continue;
    out[fs::relative(it->path(), dir, ec).generic_string()] = it->path();
  }
  return out;
}

int run_watch(const Args& a) {
  const std::string dir = a.opt("watch");
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) return tool_error(Code::MOL0603, dir, "--watch takes a folder, and " + dir + " isn't one", a.json);
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  int every = a.opt("every").empty() ? 250 : std::max(20, std::atoi(a.opt("every").c_str()));
  std::map<std::string, Seen> seen;
  bool first = true;
  {
    JsonValue e = event("watch");
    e.set("dir") = json_text(dir);
    e.set("cache") = json_text(cache_dir());
    e.set("every") = json_number(every);
    emit(e);
  }
  while (!g_stop) {
    auto files = importable(dir);
    for (const auto& [rel, path] : files) {
      Seen now;
      now.size = (long long)fs::file_size(path, ec);
      now.mtime = mtime_of(path);
      now.side_mtime = mtime_of(import_sidecar(path.string()));
      auto it = seen.find(rel);
      bool changed = it == seen.end() || it->second.size != now.size || it->second.mtime != now.mtime || it->second.side_mtime != now.side_mtime;
      if (!changed) continue;
      std::string why = it == seen.end() ? (now.side_mtime < 0 ? "new" : "found") : it->second.size != now.size || it->second.mtime != now.mtime ? "changed" : "settings";
      // A file that's still being written: wait for a quiet poll.
      if (it != seen.end() && why == "changed") {
        std::this_thread::sleep_for(std::chrono::milliseconds(every / 2));
        if ((long long)fs::file_size(path, ec) != now.size) continue;
      }
      Result r = import_one(path.string(), {}, true);
      if (r.ok && it != seen.end() && !it->second.sidecar.empty()) {
        JsonValue prior;
        if (parse_json(it->second.sidecar, prior)) r.before = prior, r.had = true;
      }
      if (!r.ok) {
        JsonValue e = event("failed");
        e.set("file") = json_text(rel);
        e.set("why") = json_text(why);
        e.set("message") = json_text(r.error);
        emit(e);
      } else if (!r.fresh_before || r.wrote) {
        JsonValue e = event("imported");
        e.set("file") = json_text(rel);
        e.set("why") = json_text(why);
        e.set("kind") = json_text(r.sidecar.str("kind"));
        e.set("sidecar") = json_text(fs::relative(import_sidecar(path.string()), dir, ec).generic_string());
        e.set("digest") = json_text(r.sidecar.str("digest"));
        e.set("made") = json_number(r.made);
        e.set("cached") = json_number(r.cached);
        e.set("changed") = changes(r);
        e.set("outcomes") = outcomes(r.sidecar);
        e.set("thumbnail") = json_text("");
        for (const JsonValue& o : r.sidecar.find("outputs")->items)
          if (o.str("name") == "thumbnail" && !o.str("file").empty()) e.set("thumbnail") = json_text((fs::path(cache_dir()) / o.str("file")).string());
        emit(e);
      }
      now.side_mtime = mtime_of(import_sidecar(path.string()));  // Its own write doesn't count as a settings change.
      read_bytes(import_sidecar(path.string()), now.sidecar);
      seen[rel] = now;
    }
    for (auto it = seen.begin(); it != seen.end();) {
      if (files.count(it->first) != 0) {
        ++it;
        continue;
      }
      JsonValue e = event("removed");
      e.set("file") = json_text(it->first);
      emit(e);
      it = seen.erase(it);
    }
    if (first) {
      JsonValue e = event("ready");
      e.set("files") = json_number((long long)files.size());
      emit(e);
      first = false;
    }
    for (int waited = 0; waited < every && !g_stop; waited += 10) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  emit(event("stopped"));
  return 0;
}

// A sidecar is fresh when importing now would make the outputs it records: the same source (and fallback), the same
// importer, and every output's key the same for its settings, which the editor may have changed since.
bool sidecar_fresh(const std::string& path, const JsonValue& j, std::string& why) {
  Source s;
  if (!load_source(path, s, why)) return false;
  if (j.str("kind") != kind_name(s.kind)) return why = "its sidecar is for " + j.str("kind") + ", and the file is " + kind_name(s.kind), false;
  if (j.str("digest") != s.digest) return why = "the file changed since it was imported", false;
  if (j.num("importer") != kImporter) return why = "it was imported by another importer version", false;
  JsonValue settings, classes;
  if (!clean_settings(s.kind, j.find("settings"), settings, why) || !clean_classes(s.kind, j.find("classes"), classes, why)) return why = "its settings don't read: " + why, false;
  if (const JsonValue* f = j.find("facts")) s.facts = *f;
  if (s.kind == Kind::Font && !str_of(settings, "fallback").empty()) {
    if (!read_bytes((fs::path(path).parent_path() / str_of(settings, "fallback")).string(), s.fallback_bytes)) return why = "its fallback font isn't there", false;
    s.fallback_digest = "sha256:" + sha256(s.fallback_bytes);
  }
  const std::vector<Output> outs = plan_outputs(s, settings, classes);
  const JsonValue* list = j.find("outputs");
  bool same = list != nullptr && list->items.size() == outs.size();
  for (size_t i = 0; same && i < outs.size(); i += 1) same = list->items[i].str("key") == outs[i].key;
  if (!same) return why = "its settings changed since its outputs were made", false;
  return true;
}

}  // namespace

std::string import_sidecar(const std::string& path) { return path + ".import.json"; }

bool is_import_sidecar(const std::string& path) {
  const std::string tail = ".import.json";
  return path.size() > tail.size() && path.compare(path.size() - tail.size(), tail.size(), tail) == 0;
}

bool import_facts(const std::string& path, uint64_t& size, uint64_t& digest) {
  std::string text;
  JsonValue j;
  if (!read_bytes(import_sidecar(path), text) || !parse_json(text, j) || j.str("schema") != "molten-import@1") return false;
  std::string why;
  if (!sidecar_fresh(path, j, why)) return false;
  const std::string cls = build_class();
  const JsonValue* list = j.find("outputs");
  if (list == nullptr) return false;
  size = 0;
  uint64_t h = 0xcbf29ce484222325ull;
  bool any = false;
  for (const JsonValue& o : list->items) {
    if (o.str("class") != cls) continue;
    any = true;
    size += uint64_t(o.num("bytes"));
    for (unsigned char c : o.str("digest")) h = (h ^ c) * 0x100000001b3ull;
  }
  digest = h;
  return any;
}

ImportView import_view(const std::string& path) {
  ImportView v;
  std::string text;
  JsonValue j;
  if (!read_bytes(import_sidecar(path), text) || !parse_json(text, j) || j.str("schema") != "molten-import@1") return v;
  v.found = true;
  v.fresh = sidecar_fresh(path, j, v.why);
  if (!v.fresh) v.why = "its sidecar is stale (" + v.why + "): `molten import " + path + "` makes it again";
  if (const JsonValue* list = j.find("outputs"))
    for (const JsonValue& o : list->items)
      if (o.str("name") == "thumbnail" && !o.str("file").empty()) v.thumbnail = (fs::path(cache_dir()) / o.str("file")).string();
  if (v.thumbnail.empty() && v.why.empty()) v.why = "its import made no thumbnail";
  JsonValue view = jobj();
  view.set("kind") = json_text(j.str("kind"));
  view.set("sidecar") = json_text(fs::path(import_sidecar(path)).filename().string());
  view.set("digest") = json_text(j.str("digest"));
  view.set("fresh") = jbool(v.fresh);
  if (!v.fresh) view.set("why") = json_text(v.why);
  if (const JsonValue* s = j.find("settings")) view.set("settings") = *s;
  if (const JsonValue* c = j.find("classes")) view.set("classes") = *c;
  if (const JsonValue* f = j.find("facts")) view.set("facts") = *f;
  if (j.find("outputs") != nullptr && j.find("settings") != nullptr) view.set("outcomes") = outcomes(j);
  v.json = write_json(view);
  return v;
}

bool import_thumbnail(const std::string& path, std::string& png, bool& made, std::string& why) {
  ImportView v = import_view(path);
  made = false;
  if (!v.found) return why = "it has no sidecar: `molten import " + path + "`", false;
  if (!v.fresh) return why = v.why, false;
  std::error_code ec;
  if (!v.thumbnail.empty() && fs::is_regular_file(v.thumbnail, ec)) return png = v.thumbnail, true;
  // Not in this cache: import again without touching the sidecar, the same bytes.
  Result r = import_one(path, {}, false);
  if (!r.ok) return why = r.error, false;
  made = r.made > 0;
  v = import_view(path);
  if (v.thumbnail.empty() || !fs::is_regular_file(v.thumbnail, ec)) return why = "its import made no thumbnail", false;
  png = v.thumbnail;
  return true;
}

int run_import(const Args& a) {
  if (!a.opt("watch").empty()) {
    if (!a.plain.empty() || !a.sets.empty()) return usage("import --watch DIR takes no file and no --set: it imports what's under DIR with each sidecar's settings", a.json);
    return run_watch(a);
  }
  if (!a.bad.empty() || a.plain.size() != 1) return usage("import takes one FILE, --set KEY=VALUE (or class.CLASS.KEY=VALUE), --target T, --check and --json; or --watch DIR", a.json);
  const std::string path = a.plain[0];
  if (is_import_sidecar(path)) return usage("name the file, not its sidecar: molten import " + path.substr(0, path.size() - 12), a.json);
  if (!a.target.empty() && target_list().find(a.target) == nullptr) return tool_error(Code::MOL0602, "<command line>", "`" + a.target + "` isn't a target: `molten targets` lists them", a.json);
  Result r = import_one(path, a.sets, !a.check, a.check);
  if (!r.ok) return tool_error(r.code, path, r.error, a.json);
  if (a.check) {
    // Fresh: the sidecar there is what importing now would write, with the same outputs.
    std::string why = !r.had ? "it has no sidecar" : !r.fresh_before ? "its source, settings or importer changed since its outputs were made" : "";
    if (a.json) std::printf("{\"schema\":\"molten-import@1\",\"file\":%s,\"sidecar\":%s,\"fresh\":%s,\"why\":%s}\n", json_string(path).c_str(), json_string(import_sidecar(path)).c_str(), why.empty() ? "true" : "false", json_string(why).c_str());
    else std::printf("%s: %s\n", path.c_str(), why.empty() ? "fresh" : ("stale: " + why).c_str());
    return why.empty() ? 0 : 1;
  }
  print_result(path, r, a);
  return 0;
}

}  // namespace molten
