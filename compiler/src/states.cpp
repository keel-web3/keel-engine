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
// to that tick, the tunings it was played with, and the game's tables there, as game_snapshot gives them. It's a starting
// point, never a proof: only a tape from tick 0 proves.
//   tape      keel-tape 1 text: the ticks before `tick` and the taps up to it. Its tunings are `tunables`, not v lines
//   tunings   KEY VALUE lines, as keel_tunings gives them
//   snapshot  game_snapshot at `tick`
extern "C" const char* keel_state_save(const char* tape, const char* tunings, long long tick, const char* snapshot) {
  static std::string text;
  const std::string shot = snapshot;
  mol::JsonReader reader(shot);
  const mol::Json read = reader.value();
  std::string tuned;
  std::istringstream lines(tunings);
  for (std::string key, value; lines >> key >> value;) tuned += (tuned.empty() ? "" : ",") + mol::text_json(key) + ":" + mol::text_json(value);
  text = "{\"schema\":\"molten-state@1\",\"entry\":" + mol::text_json(molten_game::entry) + ",\"source\":" + mol::text_json(mol_tune::source) + ",\"tick\":" + std::to_string(tick) +
         ",\"proof\":false,\"tunables\":{" + tuned + "},\"tape\":" + mol::text_json(tape) + ",\"digest\":" + mol::text_json(read.at("digest").text) + ",\"snapshot\":" + shot + "}\n";
  return text.c_str();
}

// Reads a state file. 1 when this build can load it: `tape` is its tape with its tunings as v lines, as the host's tape
// reader takes it, `tick` is where it stands, and `digest` the game's digest there. 0, with `said` saying why, when it can't.
extern "C" int keel_state_load(const char* text, const char** tape, long long* tick, const char** digest, const char** said) {
  static std::string whole, played, sum, why;
  whole = text;
  mol::JsonReader reader(whole);
  const mol::Json j = reader.value();
  const mol::Json& source = j.at("source");
  if (reader.bad || j.at("schema").text != "molten-state@1" || j.at("tick").kind != mol::Json::Num || j.at("tick").whole() < 0 || j.at("tape").kind != mol::Json::Str ||
      source.kind != mol::Json::Str) {
    why = "it isn't a molten-state@1 file";
  } else if (source.text != mol_tune::source) {
    why = "it was saved from sources whose sha256 is " + source.text + ", and this build's is " + mol_tune::source + ": a state loads only into the build it was saved from";
  } else {
    played = j.at("tape").text;
    for (const auto& [key, value] : j.at("tunables").fields) played += "v " + key + " " + value.text + "\n";
    sum = j.at("digest").text;
    *tape = played.c_str(), *tick = j.at("tick").whole(), *digest = sum.c_str();
    return 1;
  }
  *said = why.c_str();
  return 0;
}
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

std::string state_header_cpp(const std::vector<WorldInput>& inputs, const std::string& entry) {
  std::string fields, held, put;
  for (size_t i = 0; i < inputs.size(); i += 1) {
    const std::string slot = "input_" + std::to_string(i), at = inputs[i].space + "::" + inputs[i].field;
    fields += "  " + inputs[i].type + " " + slot + "{};  // " + inputs[i].name + "\n";
    held += "  h." + slot + " = " + at + ";\n";
    put += "  " + at + " = h." + slot + ";\n";
  }
  return "// molten_state.hpp: a play build's saved states. Written by the molten tools. Do not edit.\n"
         "// The editor holds a copy of the game every few hundred ticks, so `g` puts the nearest back and steps on, rather than\n"
         "// playing from tick 0. MOLTEN.md, \"Saved states (M13)\".\n"
         "#pragma once\n#define MOLTEN_STATES 1\n\nnamespace molten_game {\n\n"
         "inline const char* const entry = " + json_string(entry) + ";\n\n"
         "// Everything a tick reads that the source doesn't fix: the game, with its tables and what's in flight between ticks, and\n"
         "// each input the host sets. game_snapshot's tables leave out what's in flight, so a held state is a copy, with its digest.\n"
         "struct Held {\n  Game game;\n  std::string digest;\n" + fields + "};\n\n"
         "inline Held hold(Game& g) {\n  Held h{g, digest_of(g)};\n" + held + "  return h;\n}\n\n"
         "// Puts a held state back: the next tick plays as it did from there.\n"
         "inline void put(Game& g, const Held& h) {\n  g = h.game;\n" + put + "}\n\n}  // namespace molten_game\n" + kStateLink;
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
