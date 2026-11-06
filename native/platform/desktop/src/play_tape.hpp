// The native play tape, shared by the desktop and capture hosts. Parsing never changes the running app.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include "keel/platform/platform.hpp"
#include "keel/json.hpp"
#include "keel/sha256.hpp"

#ifndef KEEL_CAPTURE_RENDER_IDENTITY
#define KEEL_CAPTURE_RENDER_IDENTITY ""
#endif

namespace keel_tape {
using keel::platform::Pad;
constexpr std::size_t max_ticks = 1000000, max_bytes = 8 * 1024 * 1024, max_taps = 100000;
struct Tap { int x = 0, y = 0, width = 0, height = 0; };
struct Tape {
  std::uint32_t seed = 0;
  std::vector<Pad> pads;
  std::map<long long, std::vector<Tap>> taps;
  std::vector<std::pair<std::string, std::string>> tunes;
  std::string source, render, start, level;
  bool has_start = false, has_level = false, proof = true;
};
inline std::string hex(const std::string& s) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out; out.reserve(s.size() * 2);
  for (unsigned char c : s) { out += digits[c >> 4]; out += digits[c & 15]; }
  return out;
}
inline bool unhex(const std::string& s, std::string& out) {
  if (s.size() % 2 || s.size() > max_bytes * 2) return false;
  auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
  out.clear(); out.reserve(s.size() / 2);
  for (std::size_t i = 0; i < s.size(); i += 2) {
    int a = digit(s[i]), b = digit(s[i + 1]); if (a < 0 || b < 0) return false;
    out += char(a * 16 + b);
  }
  return true;
}
inline bool digest(const std::string& s) {
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
inline bool same(const Pad& a, const Pad& b) {
  return a.buttons == b.buttons && a.left_x == b.left_x && a.left_y == b.left_y && a.right_x == b.right_x && a.right_y == b.right_y;
}
inline std::string check_start(const std::string& text) {
  try {
    const auto input = keel::json::parse(text);
    const auto& rows = input.as_array();
    if (rows.size() > max_taps) return "too many frame-zero inputs";
    for (const auto& row : rows) {
      if (!row.is_object()) return "frame-zero input is not an object";
      const auto* frame = row.find("frame");
      if (!frame || !frame->is_number() || frame->as_number() != 0) return "frame-zero input has another frame";
      int operations = 0;
      for (const char* name : {"set", "send", "spawn", "action", "ui"}) {
        if (const auto* operation = row.find(name)) {
          if (!operation->is_string() || operation->as_string().empty()) return "frame-zero input has an invalid operation";
          ++operations;
        }
      }
      if (operations != 1) return "frame-zero input must have one operation";
    }
  } catch (const keel::json::Error&) { return "frame-zero inputs are not a JSON array"; }
  return {};
}
// `require_source` is false only for the tape inside an already source-checked state file.
inline std::string read(std::istream& in, Tape& out, bool require_source = true) {
  Tape got; std::string line, kind, extra; std::size_t bytes = 0, tap_count = 0; bool header = false, seen_source = false, seen_render = false, seen_start = false, seen_level = false, seen_proof = false;
  std::set<std::string> keys;
  auto bad = [](const std::string& why) { return "invalid KEEL tape: " + why; };
  while (std::getline(in, line)) {
    bytes += line.size() + 1; if (bytes > max_bytes * 3) return bad("file exceeds the size limit");
    std::istringstream words(line); words.imbue(std::locale::classic());
    if (!(words >> kind)) return bad("empty line");
    if (!header) {
      unsigned long long seed = 0; int version = 0;
      if (kind != "keel-tape" || !(words >> version >> seed) || version != 1 || seed > UINT32_MAX || (words >> extra)) return bad("expected keel-tape 1 and a 32-bit seed");
      got.seed = std::uint32_t(seed); header = true; continue;
    }
    if (kind == "r") {
      unsigned long long n = 0, buttons = 0; Pad p;
      if (!(words >> n >> buttons >> p.left_x >> p.left_y >> p.right_x >> p.right_y) || (words >> extra) || !n || n > max_ticks - got.pads.size() || buttons > UINT32_MAX ||
          !std::isfinite(p.left_x) || !std::isfinite(p.left_y) || !std::isfinite(p.right_x) || !std::isfinite(p.right_y) ||
          std::fabs(p.left_x) > 1 || std::fabs(p.left_y) > 1 || std::fabs(p.right_x) > 1 || std::fabs(p.right_y) > 1) return bad("bad or excessive pad run");
      p.buttons = std::uint32_t(buttons); got.pads.insert(got.pads.end(), std::size_t(n), p);
    } else if (kind == "c") {
      long long t = -1, x = 0, y = 0, w = 0, h = 0;
      if (!(words >> t >> x >> y) || t < 0 || t > static_cast<long long>(max_ticks) || x < 0 || y < 0 || x > 32768 || y > 32768) return bad("bad tap");
      words >> std::ws;
      if (!words.eof() && (!(words >> w >> h) || w < 1 || h < 1 || w > 32768 || h > 32768 || x >= w || y >= h || (words >> extra))) return bad("bad tap size");
      if (++tap_count > max_taps) return bad("too many taps");
      got.taps[t].push_back({int(x), int(y), int(w), int(h)});
    } else if (kind == "v") {
      std::string key, value;
      if (!(words >> key >> value) || (words >> extra) || !keys.insert(key).second || keys.size() > 4096) return bad("bad or duplicate tuning");
      got.tunes.emplace_back(key, value);
    } else if (kind == "source") {
      if (seen_source || !(words >> got.source) || (words >> extra) || !digest(got.source)) return bad("bad source digest"); seen_source = true;
    } else if (kind == "render") {
      if (seen_render || !(words >> got.render) || (words >> extra) || !digest(got.render)) return bad("bad render source digest"); seen_render = true;
    } else if (kind == "proof") {
      std::string value; if (seen_proof || !(words >> value) || (words >> extra) || value != "false") return bad("bad proof flag"); seen_proof = true; got.proof = false;
    } else if (kind == "start" || kind == "level") {
      std::string hash, encoded, decoded;
      if (!(words >> hash >> encoded) || (words >> extra) || !digest(hash) || !unhex(encoded, decoded) || keel::sha256_hex(decoded) != hash) return bad("bad " + kind + " bytes or digest");
      if (kind == "start") {
        if (seen_start) return bad("duplicate start");
        if (const std::string why = check_start(decoded); !why.empty()) return bad(why);
        seen_start = got.has_start = true; got.start = std::move(decoded);
      }
      else { if (seen_level) return bad("duplicate level"); seen_level = got.has_level = true; got.level = std::move(decoded); }
    } else return bad("unknown record " + kind);
  }
  if (!in.eof()) return bad("could not read file");
  if (!header) return bad("missing header");
  if (require_source && !seen_source) return bad("source digest is missing");
  if (!got.taps.empty() && got.taps.rbegin()->first > static_cast<long long>(got.pads.size())) return bad("tap is beyond the last tick");
  out = std::move(got); return {};
}
inline std::string write(const Tape& tape, bool metadata = true) {
  std::ostringstream o; o.imbue(std::locale::classic()); o << "keel-tape 1 " << tape.seed << "\n" << std::setprecision(std::numeric_limits<float>::max_digits10);
  for (std::size_t i = 0; i < tape.pads.size();) {
    std::size_t n = 1; while (i + n < tape.pads.size() && same(tape.pads[i], tape.pads[i + n])) ++n;
    const Pad& p = tape.pads[i]; o << "r " << n << ' ' << p.buttons << ' ' << p.left_x << ' ' << p.left_y << ' ' << p.right_x << ' ' << p.right_y << "\n"; i += n;
  }
  for (const auto& [t, taps] : tape.taps) for (const Tap& tap : taps) {
    o << "c " << t << ' ' << tap.x << ' ' << tap.y; if (tap.width && tap.height) o << ' ' << tap.width << ' ' << tap.height; o << "\n";
  }
  if (metadata || !tape.proof) {
    for (const auto& [key, value] : tape.tunes) o << "v " << key << ' ' << value << "\n";
  }
  if (metadata) {
    if (!tape.source.empty()) o << "source " << tape.source << "\n";
    if (!tape.render.empty()) o << "render " << tape.render << "\n";
  }
  if (tape.has_start) o << "start " << keel::sha256_hex(tape.start) << ' ' << hex(tape.start) << "\n";
  if (tape.has_level) o << "level " << keel::sha256_hex(tape.level) << ' ' << hex(tape.level) << "\n";
  if (!tape.proof || (metadata && (!tape.tunes.empty() || tape.has_level))) o << "proof false\n";
  return o.str();
}
}  // namespace keel_tape
