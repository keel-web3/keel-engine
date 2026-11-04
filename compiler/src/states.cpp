#include "states.hpp"

#include <algorithm>
#include <filesystem>

#include "json.hpp"
#include "json_read.hpp"
#include "project_file.hpp"
#include "tools.hpp"

namespace molten {

namespace {

// The C calls the desktop host makes for `S FILE` and `L FILE`. They read the build's source digest from molten_tune.hpp.
const char* const kStateLink = R"STATE(
// A state file, molten-state@1: the entry and the sha256 of the sources it was played from, the tick, the tape that plays
// to that tick, the tunings it was played with, the game's tables there, as game_snapshot gives them, and the held game
// itself. It's a starting point, never a proof: only a tape from tick 0 proves.
//   tape      keel-tape 1 text: the ticks before `tick` and the taps up to it, or null when nothing was recorded. Its
//             tunings are `tunables`, not v lines
//   tunings   KEY VALUE lines, as keel_tunings gives them
//   snapshot  game_snapshot at `tick`
//   held      held_text: everything a tick reads, as bits, so a state saved with recording off loads with no tape. Null
//             when the app can't write its own
//   seed      the scene seed it was played with, or null for the host's own
extern "C" const char* keel_state_save(const char* tape, const char* tunings, long long tick, const char* snapshot, const char* held, long long seed) {
  static std::string text;
  const std::string shot = snapshot;
  mol::JsonReader reader(shot);
  const mol::Json read = reader.value();
  std::string tuned;
  std::istringstream lines(tunings);
  for (std::string key, value; lines >> key >> value;) tuned += (tuned.empty() ? "" : ",") + mol::text_json(key) + ":" + mol::text_json(value);
  text = "{\"schema\":\"molten-state@1\",\"entry\":" + mol::text_json(molten_game::entry) + ",\"source\":" + mol::text_json(mol_tune::source) + ",\"tick\":" + std::to_string(tick) +
         ",\"proof\":false,\"tunables\":{" + tuned + "},\"tape\":" + (tape != nullptr ? mol::text_json(tape) : std::string("null")) + ",\"digest\":" + mol::text_json(read.at("digest").text) +
         ",\"seed\":" + (seed >= 0 ? std::to_string(seed) : std::string("null")) + ",\"held\":" + (held != nullptr ? mol::text_json(held) : std::string("null")) + ",\"snapshot\":" + shot + "}\n";
  return text.c_str();
}

// Reads a state file. 1 when this build can load it: `tape` is its tape with its tunings as v lines, as the host's tape
// reader takes it, or null when it has none; `held` is its held game, or null; `tunings` its KEY VALUE lines; `tick` is
// where it stands, `seed` its scene seed (-1 for none) and `digest` the game's digest there. 0, with `said` saying why.
extern "C" int keel_state_load(const char* text, const char** tape, const char** held, const char** tunings, long long* tick, long long* seed, const char** digest, const char** said) {
  static std::string whole, played, tuned, kept, sum, why;
  whole = text;
  mol::JsonReader reader(whole);
  const mol::Json j = reader.value();
  const mol::Json& source = j.at("source");
  const mol::Json::Kind tape_kind = j.at("tape").kind, held_kind = j.at("held").kind;
  if (reader.bad || j.at("schema").text != "molten-state@1" || j.at("tick").kind != mol::Json::Num || j.at("tick").whole() < 0 || (tape_kind != mol::Json::Str && tape_kind != mol::Json::Null) ||
      (held_kind != mol::Json::Str && held_kind != mol::Json::Null) || (tape_kind != mol::Json::Str && held_kind != mol::Json::Str) || source.kind != mol::Json::Str) {
    why = "it isn't a molten-state@1 file";
  } else if (source.text != mol_tune::source) {
    why = "it was saved from sources whose sha256 is " + source.text + ", and this build's is " + mol_tune::source + ": a state loads only into the build it was saved from";
  } else {
    tuned.clear();
    for (const auto& [key, value] : j.at("tunables").fields) tuned += key + " " + value.text + "\n";
    played.clear();
    if (tape_kind == mol::Json::Str) {
      played = j.at("tape").text;
      std::istringstream lines(tuned);
      for (std::string line; std::getline(lines, line);) played += "v " + line + "\n";
    }
    kept = held_kind == mol::Json::Str ? j.at("held").text : "";
    sum = j.at("digest").text;
    *tape = tape_kind == mol::Json::Str ? played.c_str() : nullptr;
    *held = held_kind == mol::Json::Str ? kept.c_str() : nullptr;
    *tunings = tuned.c_str();
    *tick = j.at("tick").whole();
    *seed = j.at("seed").kind == mol::Json::Num ? j.at("seed").whole() : -1;
    *digest = sum.c_str();
    return 1;
  }
  *said = why.c_str();
  return 0;
}
)STATE";

// Bits, for held_text: each value as digest() walks it, so a held game written out and read back is the same to the bit.
const char* const kHeldBits = R"STATE(
// A held game as text: each value a tick reads, as digest() walks it, in hex. Reals go as their bits and rows as where their
// face sits in the game, so it reads back exact into this same build's game.
namespace mol_held {

template <class T> struct is_pair : std::false_type {};
template <class A, class B> struct is_pair<std::pair<A, B>> : std::true_type {};

struct Out {
  const char* base;  // The game: a row's face is kept as where it sits in it.
  std::string hex;
  void byte(uint8_t b) {
    static const char* const digits = "0123456789abcdef";
    hex += digits[b >> 4];
    hex += digits[b & 15];
  }
  void word(uint64_t w) {
    for (int i = 0; i < 64; i += 8) byte(uint8_t(w >> i));
  }
};

struct In {
  char* base;
  const std::string& hex;
  size_t at = 0;
  bool bad = false;
  uint8_t byte() {
    const auto digit = [&](char c) -> int { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    if (at + 2 > hex.size() || digit(hex[at]) < 0 || digit(hex[at + 1]) < 0) {
      bad = true;
      return 0;
    }
    const int v = digit(hex[at]) * 16 + digit(hex[at + 1]);
    at += 2;
    return uint8_t(v);
  }
  uint64_t word() {
    uint64_t w = 0;
    for (int i = 0; i < 64; i += 8) w |= uint64_t(byte()) << i;
    return w;
  }
  // A count, which can't be more than what's left to read.
  size_t count() {
    const uint64_t n = word();
    if (n > hex.size()) bad = true;
    return bad ? 0 : size_t(n);
  }
};

template <class T> void put(Out& o, const T& x);
template <class T> void get(In& in, T& x);

struct PutFields {
  Out& o;
  void handle(uint64_t h) { o.word(h); }
  template <class T> void field(const char*, const T& x) { put(o, x); }
};

struct GetFields {
  In& in;
  void handle(uint64_t& h) { h = in.word(); }
  template <class T> void field(const char*, T& x) { get(in, x); }
};

template <class T> void put(Out& o, const T& x) {
  if constexpr (std::is_same_v<T, bool>) o.byte(x ? 1 : 0);
  else if constexpr (std::is_integral_v<T>) o.word(uint64_t(x));
  else if constexpr (std::is_floating_point_v<T>) o.word(std::bit_cast<uint64_t>(double(x)));
  else if constexpr (std::is_same_v<T, std::string>) {
    o.word(x.size());
    for (unsigned char c : x) o.byte(c);
  } else if constexpr (std::is_same_v<T, mol::Vec3>) {
    put(o, x.x), put(o, x.y), put(o, x.z);
  } else if constexpr (std::is_enum_v<T>) o.word(uint64_t(x));
  else if constexpr (mol::is_row<T>::value) {
    o.word(x.face == nullptr ? ~uint64_t(0) : uint64_t(reinterpret_cast<const char*>(x.face) - o.base));
    o.word(x.i);
  } else if constexpr (mol::is_opt<T>::value) {
    o.byte(x ? 1 : 0);
    if (x) put(o, *x);
  } else if constexpr (mol::is_list<T>::value || mol::is_arr<T>::value) {
    if constexpr (mol::is_list<T>::value) o.word(x.size());
    for (size_t i = 0; i < x.size(); i += 1) {
      typename T::value_type item = x[i];
      put(o, item);
    }
  } else if constexpr (is_pair<T>::value) {
    put(o, x.first), put(o, x.second);
  } else {
    PutFields f{o};
    mol_fields(const_cast<T&>(x), f);
  }
}

template <class T> void get(In& in, T& x) {
  if constexpr (std::is_same_v<T, bool>) x = in.byte() != 0;
  else if constexpr (std::is_integral_v<T>) x = T(in.word());
  else if constexpr (std::is_floating_point_v<T>) x = T(std::bit_cast<double>(in.word()));
  else if constexpr (std::is_same_v<T, std::string>) {
    x.clear();
    for (size_t i = 0, n = in.count(); i < n && !in.bad; i += 1) x += char(in.byte());
  } else if constexpr (std::is_same_v<T, mol::Vec3>) {
    get(in, x.x), get(in, x.y), get(in, x.z);
  } else if constexpr (std::is_enum_v<T>) x = T(in.word());
  else if constexpr (mol::is_row<T>::value) {
    const uint64_t face = in.word();
    x.face = face == ~uint64_t(0) ? nullptr : reinterpret_cast<decltype(x.face)>(in.base + face);
    x.i = size_t(in.word());
  } else if constexpr (mol::is_opt<T>::value) {
    if (in.byte() == 0) {
      x = std::nullopt;
      return;
    }
    typename T::value_type v{};
    get(in, v);
    x = v;
  } else if constexpr (mol::is_list<T>::value) {
    x.clear();
    for (size_t i = 0, n = in.count(); i < n && !in.bad; i += 1) {
      typename T::value_type v{};
      get(in, v);
      x.push_back(v);
    }
  } else if constexpr (mol::is_arr<T>::value) {
    for (size_t i = 0; i < x.size(); i += 1) {
      typename T::value_type v{};
      get(in, v);
      x[i] = v;
    }
  } else if constexpr (is_pair<T>::value) {
    get(in, x.first), get(in, x.second);
  } else {
    GetFields f{in};
    mol_fields(x, f);
  }
}

}  // namespace mol_held
)STATE";

// The same for TS. `structuredClone` copies what a tick reads; the report is made again, bound to the new game.
const char* const kStateTs = R"STATE(
// This play build's held states, for a host's fast `g`: hold(g) copies everything a tick reads, the game with what's in
// flight between ticks and each input the host sets, with the game's digest; put(held) gives that game back as it was.
import { digest_of as digest_of$ } from './molten.js'

export function hold(g) {
  const slots = {}
  for (const name in inputs) slots[name] = structuredClone(host[name])
  return { w: structuredClone(g.w), seed: g.seed, frame: g.frame, failed: structuredClone(g.failed), bad: g.bad, failures: g.failures, inputs: slots, digest: digest_of$(g) }
}

export function put(held) {
  for (const name in held.inputs) host[name] = structuredClone(held.inputs[name])
  const g = { G: game, seed: held.seed, frame: held.frame, failed: structuredClone(held.failed), bad: held.bad, failures: held.failures, w: structuredClone(held.w), report: new M.Report() }
  // As new_game binds it: a failed `always` counts on this game.
  g.report.on_fail = (report, what, which) => {
    g.failures += 1
    if (g.failed.length < 64) g.failed.push({ table: report.table, what, row: which })
  }
  return g
}
)STATE";

}  // namespace

std::string state_header_cpp(const std::vector<WorldInput>& inputs, const std::string& entry, const std::vector<std::pair<std::string, std::vector<std::string>>>& walk) {
  std::string fields, held, put, each;
  for (size_t i = 0; i < inputs.size(); i += 1) {
    const std::string slot = "input_" + std::to_string(i), at = inputs[i].space + "::" + inputs[i].field;
    fields += "  " + inputs[i].type + " " + slot + "{};  // " + inputs[i].name + "\n";
    held += "  h." + slot + " = " + at + ";\n";
    put += "  " + at + " = h." + slot + ";\n";
    each += "  v(h." + slot + ");\n";
  }
  for (const auto& [member, names] : walk) {
    for (const std::string& f : names) each += "  v(h.game.w." + member + "." + f + ");\n";
  }
  return "// molten_state.hpp: a play build's saved states. Written by the molten tools. Do not edit.\n"
         "// The editor holds a copy of the game every few hundred ticks, so `g` puts the nearest back and steps on, rather than\n"
         "// playing from tick 0. MOLTEN.md, \"Saved states (M13)\".\n"
         "#pragma once\n#define MOLTEN_STATES 1\n#include <bit>\n\nnamespace molten_game {\n\n"
         "inline const char* const entry = " + json_string(entry) + ";\n\n"
         "// Everything a tick reads that the source doesn't fix: the game, with its tables and what's in flight between ticks, and\n"
         "// each input the host sets. game_snapshot's tables leave out what's in flight, so a held state is a copy, with its digest.\n"
         "struct Held {\n  Game game;\n  std::string digest;\n" + fields + "};\n\n"
         "inline Held hold(Game& g) {\n  Held h{g, digest_of(g)};\n" + held + "  return h;\n}\n\n"
         "// Puts a held state back: the next tick plays as it did from there.\n"
         "inline void put(Game& g, const Held& h) {\n  g = h.game;\n" + put + "}\n\n}  // namespace molten_game\n" + kHeldBits +
         "\nnamespace molten_game {\n\n"
         "// Each value of a held state, in one fixed order: the game's own, the host's inputs, then every member of the world.\n"
         "template <class H, class V> inline void each_held(H& h, V&& v) {\n  v(h.game.seed);\n  v(h.game.frame);\n  v(h.game.bad);\n  v(h.game.failures);\n  v(h.game.w.tick);\n" + each + "}\n\n"
         "// A held state as text, for a state file saved with no tape. `g` is the game it was held from, where its rows point.\n"
         "inline std::string held_text(const Held& h, const Game& g) {\n  mol_held::Out o{reinterpret_cast<const char*>(&g), {}};\n"
         "  each_held(h, [&](const auto& x) { mol_held::put(o, x); });\n  mol_held::put(o, h.game.failed.size());\n"
         "  for (const Failure& f : h.game.failed) mol_held::put(o, f.table), mol_held::put(o, f.what), mol_held::put(o, f.row);\n  return o.hex;\n}\n\n"
         "// Reads held_text back into `h`, for game `g`. False when it isn't what this build writes, and `h` is then no state.\n"
         "inline bool held_read(const std::string& text, Held& h, Game& g) {\n  mol_held::In in{reinterpret_cast<char*>(&g), text};\n"
         "  each_held(h, [&](auto& x) { mol_held::get(in, x); });\n  h.game.failed.clear();\n"
         "  for (size_t i = 0, n = in.count(); i < n && !in.bad; i += 1) {\n    Failure f;\n    mol_held::get(in, f.table), mol_held::get(in, f.what), mol_held::get(in, f.row);\n    h.game.failed.push_back(f);\n  }\n"
         "  if (in.bad || in.at != text.size()) return false;\n  h.digest = digest_of(h.game);\n  return true;\n}\n\n}  // namespace molten_game\n" + kStateLink;
}

std::string state_ts() { return kStateTs; }

std::string start_json(const std::string& entry) {
  namespace fs = std::filesystem;
  const std::string name = fs::path(entry).filename().string(), stem = fs::path(entry).stem().string();
  // The project's own replay, or one named for the entry, is the entry's; any other must say it is.
  std::vector<std::pair<std::string, bool>> tries;
  const ProjectFile p = find_project_file(entry);
  if (p.found && p.error.empty() && !p.replay.empty()) tries.emplace_back(p.replay, true);
  const fs::path folder = replays_folder(entry);
  tries.emplace_back((folder / (stem + ".replay.json")).string(), true);
  tries.emplace_back((folder / (stem + ".run.json")).string(), true);
  std::vector<std::string> others;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(folder, ec)) {
    const std::string file = e.path().filename().string();
    const auto ends = [&](const std::string& end) { return file.size() > end.size() && file.compare(file.size() - end.size(), end.size(), end) == 0; };
    if (ends(".replay.json") || ends(".run.json")) others.push_back(e.path().string());
  }
  std::sort(others.begin(), others.end());
  for (const std::string& file : others) tries.emplace_back(file, false);
  for (const auto& [file, ours] : tries) {
    JsonValue replay;
    bool ok = false;
    const std::string text = read_file(file, &ok);
    if (!ok || !parse_json(text, replay) || replay.kind != JsonValue::Obj) continue;
    if (!ours && fs::path(replay.str("entry")).filename().string() != name) continue;
    JsonValue start;
    start.kind = JsonValue::Obj;
    start.set("schema") = json_text("molten-start@1");
    start.set("from") = json_text(fs::path(file).filename().string());
    JsonValue& now = start.set("inputs");
    now.kind = JsonValue::Arr;
    if (const JsonValue* inputs = replay.find("inputs")) {
      for (const JsonValue& j : inputs->items) {
        if (j.num("frame", -1) == 0) now.items.push_back(j);
      }
    }
    return write_json(start) + "\n";
  }
  return "";
}

}  // namespace molten
