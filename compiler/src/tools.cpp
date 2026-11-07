// Snapshot, step, replay and test: a run is a seed and inputs, kept in a file, played by a program built from the slice.
#include "project_file.hpp"
#include "flow_graph.hpp"
#include "tools.hpp"
#include "ext.hpp"
#include "views.hpp"
#include "lower_ts.hpp"
#include "states.hpp"
#include "target.hpp"
#include "tunables.hpp"
#include "level.hpp"
#include "cameras.hpp"
#include "ui_layer.hpp"

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "check.hpp"
#include "json.hpp"

namespace molten {

namespace fs = std::filesystem;

std::string read_file(const std::string& path, bool* ok) {
  std::ifstream in(path, std::ios::binary);
  if (ok != nullptr) *ok = static_cast<bool>(in);
  std::stringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

namespace {

int shell(const std::string& command, std::string& output) {
  FILE* pipe = popen(command.c_str(), "r");
  if (pipe == nullptr) return -1;
  char buffer[4096];
  while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
  return pclose(pipe);
}

// A compiled slice is kept by what it was made from, so asking twice costs one compile. Old ones go.
fs::path cache_dir() {
  std::error_code ec;
  fs::path dir = fs::temp_directory_path(ec) / "molten-run";
  fs::create_directories(dir, ec);
  return dir;
}

void trim_cache(const fs::path& dir) {
  std::error_code ec;
  std::vector<std::pair<fs::file_time_type, fs::path>> kept;
  for (const auto& e : fs::directory_iterator(dir, ec)) kept.emplace_back(fs::last_write_time(e.path(), ec), e.path());
  std::sort(kept.begin(), kept.end());
  while (kept.size() > 24) {
    fs::remove_all(kept.front().second, ec);
    kept.erase(kept.begin());
  }
}

}  // namespace

std::string source_digest(const Project& project, const std::string& host) {
  std::vector<std::string> parts;
  for (const SourceFile& f : project.files) parts.push_back(base_name(f.path) + "\n" + f.text);
  // The level a game starts on is source too: a changed map is a changed game.
  if (project.level_decl != nullptr) parts.push_back(base_name(project.level_path) + "\n" + project.level_text);
  std::sort(parts.begin(), parts.end());
  std::string all = host;
  for (const std::string& p : parts) all += "\n" + p;
  return sha256(all);
}

namespace {

// Each module whose consts a fresh start works out again, after the modules it reads.
void tune_order(Module* m, std::map<Module*, LoweredCpp>& lowered, std::set<Module*>& seen, std::vector<std::string>& out) {
  if (!seen.insert(m).second) return;
  for (Module* used : lowered[m].uses) tune_order(used, lowered, seen, out);
  if (!lowered[m].tunes) return;
  std::string space = "::";
  for (char c : m->name) space += c == '.' ? std::string("::") : std::string(1, c);
  out.push_back(space);
}

}  // namespace

int slice_files(const std::string& entry, bool json, Slice& out, bool probe, bool play, std::map<std::string, std::string>& files) {
  Project project;
  Diagnostics diags;
  if (load_project({entry}, project, diags)) check_project(project, diags);
  Items items = all_errors(project, diags);
  if (!items.empty()) return report(items, json, "error", false);
  // A play build checks its folded consts again as ranges first: what's lowered then holds across them.
  TunePlan plan;
  if (play) plan = plan_tunables(project, {entry}, &diags);
  out.deterministic = project.determinism.value;
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[size_t(m->file)].requested) module = m.get();
  }
  if (module == nullptr) return tool_error(Code::MOL0603, entry, "can't read " + entry, json);
  // An entry that holds only its `use`s, targets and level is a whole game: rules in other modules run it, so nothing is left out.
  Reached reached = reach_from(project, *module, whole_game_entry(*module));
  reached.tools = true;
  reached.probe = probe;
  if (play) reached.tune = &plan;
  ViewLines views;
  if (play) reached.views = &views;
  // And its Flow trace (E5): the rules report by `molten graph`'s ids, off until the host's `trace on`.
  FlowGraph flow;
  if (play) flow = flow_graph(project), reached.flow = &flow;
  std::vector<Module*> order = {module};
  std::map<Module*, LoweredCpp> lowered;
  lower_all(project, reached, order, lowered);
  for (Module* m : order) out.numbers.insert(out.numbers.end(), lowered[m].numbers.begin(), lowered[m].numbers.end());
  Items problems;
  std::set<std::string> stubs;
  for (Module* m : order) {
    Diagnostics found;
    for (const LowerProblem& p : lowered[m].problems) found.add(p.code, p.span, p.message);
    for (const NotLowered& n : lowered[m].skipped) found.add(Code::MOL0601, n.span, n.piece + ": " + n.reason);
    for (const Diagnostic& d : found.all()) problems.emplace_back(d, project.files[size_t(m->file)].path);
    stubs.insert(lowered[m].world.stubs.begin(), lowered[m].world.stubs.end());
  }
  if (!problems.empty()) return report(problems, json, "error", false);
  std::string host_path = sidecar_path(entry, ".host.hpp");
  bool has_host = false;
  std::string host = read_file(host_path, &has_host);
  if (!has_host && !stubs.empty()) {
    std::string names;
    for (const std::string& s : stubs) names += (names.empty() ? "" : ", ") + s;
    return tool_error(Code::MOL0611, entry, "these need a host, in " + base_name(host_path) + ": " + names, json);
  }
  if (run_on_ts && !probe) {
    LoweredTs ts = lower_ts(project, order, reached, base_name(entry), true);
    Items refused;
    for (auto& [m, n] : ts.skipped) {
      Diagnostics found;
      found.add(Code::MOL0601, n.span, n.piece + ": " + n.reason);
      refused.emplace_back(found.all()[0], project.files[size_t(m->file)].path);
    }
    if (!refused.empty()) return report(refused, json, "error", false);
    fs::path dir = cache_dir() / ("ts-" + sha256(ts.code + ts_runtime_for(ts.code) + kTsRunMain).substr(0, 24));
    std::string error;
    if (!write_ts_run(ts, dir.string(), read_file(sidecar_path(entry, ".host.js")), error)) return tool_error(Code::MOL0612, entry, error, json);
    out.entry = entry;
    out.exe = (dir / "run").string();
    out.source = source_digest(project, host);
    return -1;
  }
  std::string world = world_header(order, lowered, play);
  if (world.empty()) return tool_error(Code::MOL0601, entry, "this entry has no rules and no events, so there's nothing to run: try `molten parts` or `molten see`", json);

  out.source = source_digest(project, host);
  files["molten.hpp"] = kRuntimeHeader;
  files["molten_run.hpp"] = kRunHeader;
  files["molten_world.hpp"] = world;
  const bool ui = on_ui_layer(project);
  if (ui) files["molten_ui.hpp"] = ui_header(on_ui_kit(project));
  files["molten_game.hpp"] = game_header(order, lowered, play);
  for (Module* m : order) files[m->short_name + ".hpp"] = lowered[m].header;
  std::string main_text = std::string(probe ? "#define MOLTEN_PROBE 1\n" : "") + "#include \"molten_game.hpp\"\n";
  if (probe) files["molten_probe.hpp"] = kProbeHeader;
  if (play) {
    // The play build's table, and the C calls the desktop host makes. The list goes beside the build.
    std::set<const Decl*> consts;
    for (Module* m : order) consts.insert(lowered[m].consts.begin(), lowered[m].consts.end());
    std::vector<TuneItem> listed = tune_items(project, plan, order, consts);
    std::vector<std::string> modules;
    std::set<Module*> seen;
    for (Module* m : order) tune_order(m, lowered, seen, modules);
    tune_headers_cpp(project, listed, modules, out.source, files["molten_tune.hpp"], files["molten_tune_link.hpp"]);
    out.tunables = tunables_json(project, listed, entry, out.source);
    main_text += "#include \"molten_tune_link.hpp\"\n";
    std::set<int> traced_nodes, traced_edges;
    for (Module* m : order) traced_nodes.insert(lowered[m].traced_nodes.begin(), lowered[m].traced_nodes.end()), traced_edges.insert(lowered[m].traced_edges.begin(), lowered[m].traced_edges.end());
    files["molten_trace.hpp"] = kTraceHeader;
    files["molten_trace_link.hpp"] = trace_link_cpp(flow, out.source, traced_nodes, traced_edges);
    main_text += "#include \"molten_trace_link.hpp\"\n";
    // A game with a level takes `level FILE` too.
    if (project.level_decl != nullptr && !project.level_text.empty()) {
      std::error_code ec;
      const fs::path folder = fs::absolute(fs::path(entry), ec).parent_path();
      const fs::path built = fs::absolute(fs::path(project.level_path), ec).lexically_relative(folder);
      // `seed N` reaches a level's generators: the scene's, else, in a build that carries catalog generators, theirs alone.
      const bool gens_seed = !scene_level(project.level_text) && (gens_level(played_level(project)) || play_gens(project));
      files["molten_level_link.hpp"] = std::string(kLevelLinkCpp) + (scene_level(project.level_text) ? kSceneLinkCpp : gens_seed ? kGenSeedLinkCpp : "") +
                                       level_link_places_cpp(built.empty() ? project.level_path : built.generic_string());
      main_text += "#include \"molten_level_link.hpp\"\n";
    }
    // And its saved states, which read the game, so they go after it.
    std::set<std::string> defined;
    std::vector<WorldInput> inputs;
    for (Module* m : order) {
      for (const WorldInput& i : lowered[m].world.inputs) {
        if (defined.insert(i.name).second) inputs.push_back(i);
      }
    }
    std::vector<std::pair<std::string, std::vector<std::string>>> walk;
    for (Module* m : order) walk.insert(walk.end(), lowered[m].world.walk.begin(), lowered[m].world.walk.end());
    files["molten_state.hpp"] = state_header_cpp(inputs, base_name(entry), walk);
    // A game whose molten.json says "record": true keeps a tape of every Play in the editor from its start. Any other keeps
    // none until the editor says `record on`, so its files are what they were.
    const ProjectFile pf = find_project_file(entry);
    if (pf.found && pf.error.empty() && pf.record) {
      files["molten_record.hpp"] = "// molten_record.hpp: this game's molten.json says \"record\": true. Written by molten build --play. Do not edit.\n"
                                   "// Play in the editor keeps a tape from tick 0, so it can go back to any tick. `record off` on the link lets it go.\n"
                                   "#pragma once\n#define MOLTEN_RECORD 1\n\nextern \"C\" int keel_record() { return 1; }\n";
      main_text += "#include \"molten_record.hpp\"\n";
    }
    // And its class views: what each line is, and what each class drops.
    for (const TuneItem& t : listed) {
      if (t.why.empty()) views.tunable[t.decl] = t.key;
    }
    view_files(views, project, entry, files["molten_view.hpp"], files["molten_view_link.hpp"], out.views);
  }
  if (has_host) main_text += "#include \"host.hpp\"\n";
  // The game's cameras (M16): the rig in the World, run after each tick; a play build's link for the editor. None, byte for
  // byte, for a game with no camera line.
  std::string run_main = kRunMain, cam_link;
  if (const CameraPlan cams = camera_plan(project, nullptr); cams.any()) {
    files["molten_camera.hpp"] = camera_cpp(cams);
    camera_into_cpp(cams, files["molten_world.hpp"], files["molten_game.hpp"], run_main);
    if (play) {
      files["molten_camera_link.hpp"] = camera_link_cpp(cams);
      cam_link = "#include \"molten_camera_link.hpp\"\n";
      out.cameras = cameras_json(cams, base_name(entry));
    }
  }
  // Its editor extensions (M19): every play build can load one live, and carries those built in with --ext. A shipping
  // build has none of it.
  std::string ext_link;
  if (play) {
    const ExtBuild ext = ext_build(project, entry, out.tunables, out.exts, json);
    if (ext.failed) return 1;
    files["molten_ext_link.hpp"] = ext.header;
    if (!out.exts.empty()) out.extensions = ext.plan + "\n";
    ext_link = "#include \"molten_ext_link.hpp\"\n";
  }
  // molten_state.hpp stays last.
  files["game.cpp"] = main_text + ui_run_main(run_main, ui) + cam_link + ext_link + (play ? "#include \"molten_view_link.hpp\"\n#include \"molten_state.hpp\"\n" : "");
  if (has_host) files["host.hpp"] = host;
  return -1;
}

int build_slice(const std::string& entry, bool json, Slice& out, bool probe, bool play) {
  std::map<std::string, std::string> files;
  int code = slice_files(entry, json, out, probe, play, files);
  if (code != -1 || files.empty()) return code;  // An error, or a TS run, which is ready as it is.
  std::string all;
  for (const auto& [name, text] : files) all += name + "\n" + text + "\n";
  // The evidence compiles these same files with emcc.
  if (const char* keep = std::getenv("MOLTEN_RUN_SOURCE"); keep != nullptr && *keep != 0) {
    for (const auto& [name, text] : files) std::ofstream(fs::path(keep) / name, std::ios::binary) << text;
  }
  std::string key = sha256(all).substr(0, 24);
  fs::path dir = cache_dir() / key;
  out.entry = entry;
  out.exe = (dir / "run").string();
  std::error_code ec;
  if (fs::exists(out.exe, ec)) {
    fs::last_write_time(dir, fs::file_time_type::clock::now(), ec);
    return -1;
  }
  fs::path work = cache_dir() / (key + "." + std::to_string(::getpid()));
  fs::create_directories(work, ec);
  for (const auto& [name, text] : files) std::ofstream(work / name, std::ios::binary) << text;
  std::string output;
  int status = shell("cd " + shell_quote(work.string()) + " && clang++ -std=c++20 -O1 -ffp-contract=off -w game.cpp -o run 2>&1", output);
  if (status != 0) {
    fs::remove_all(work, ec);
    return tool_error(Code::MOL0612, entry, output.substr(0, 6000), json);
  }
  fs::rename(work, dir, ec);
  if (ec) fs::remove_all(work, ec);  // Another run made the same program first.
  trim_cache(cache_dir());
  return -1;
}

bool play(const Slice& slice, const std::string& replay_file, const std::vector<long long>& at, Ran& out, const std::string& env) {
  std::string command = env + (env.empty() ? "" : " ") + shell_quote(slice.exe) + " " + shell_quote(replay_file);
  for (long long f : at) command += " " + std::to_string(f);
  int status = shell(command + " 2>&1", out.raw);
  std::stringstream in(out.raw);
  std::string line;
  while (std::getline(in, line)) {
    JsonValue v;
    if (!parse_json(line, v)) continue;
    std::string type = v.str("type");
    if (type == "always") out.always.push_back(v);
    else if (type == "done") out.done = v;
    else if (type == "trace") out.trace = std::move(v);
    else if (v.find("schema") != nullptr) out.snapshots.push_back(std::move(v));
  }
  return status == 0 && out.done.find("frames") != nullptr;
}

std::string replay_entry(const std::string& replay_file, const JsonValue& replay) {
  // A replay of a cut plays that cut, so a target's rules run here as well as on its hardware.
  set_active_section(replay.str("target"));
  fs::path dir = fs::path(replay_file).parent_path();
  std::string entry = replay.str("entry");
  return dir.empty() ? entry : (dir / entry).string();
}

namespace {

JsonValue new_replay(const std::string& entry, const std::string& replay_path, uint32_t seed) {
  JsonValue r;
  r.set("schema") = json_text("molten-replay@1");
  std::error_code ec;
  fs::path from = fs::path(replay_path).parent_path();
  std::string relative = fs::relative(fs::absolute(entry, ec), fs::absolute(from.empty() ? "." : from, ec), ec).string();
  r.set("entry") = json_text(relative);
  r.set("seed") = json_number(seed);
  r.set("frames") = json_number(0);
  JsonValue& inputs = r.set("inputs");
  inputs.kind = JsonValue::Arr;
  return r;
}

fs::path scratch_file() {
  std::error_code ec;
  static int count = 0;
  count += 1;
  fs::path dir = fs::temp_directory_path(ec) / "molten-replay";
  fs::create_directories(dir, ec);
  return dir / (std::to_string(::getpid()) + "." + std::to_string(count) + ".json");
}

std::string snapshot_summary(const JsonValue& snap) {
  std::string out = "frame " + snap.str("frame") + ", tick " + snap.str("tick") + ", digest " + snap.str("digest") + ":";
  const JsonValue* tables = snap.find("tables");
  if (tables != nullptr) {
    for (const JsonValue& t : tables->items) out += " " + t.str("name") + " " + t.str("count");
  }
  return out;
}

}  // namespace

// A path into a snapshot: `Ship`, `Ship.shield`, `Ship[2]`, `Ship[2].flight.at`, or a let.
bool lookup(const JsonValue& snap, const std::string& path, JsonValue& out, std::string& error) {
  std::string name = path, rest;
  long long row = -1;
  size_t dot = name.find('.');
  if (dot != std::string::npos) {
    rest = name.substr(dot + 1);
    name = name.substr(0, dot);
  }
  size_t bracket = name.find('[');
  if (bracket != std::string::npos) {
    row = std::strtoll(name.c_str() + bracket + 1, nullptr, 10);
    name = name.substr(0, bracket);
  }
  const JsonValue* tables = snap.find("tables");
  const JsonValue* table = nullptr;
  if (tables != nullptr) {
    for (const JsonValue& t : tables->items) {
      if (t.str("name") == name) table = &t;
    }
  }
  if (table == nullptr) {
    error = "no table is named `" + name + "`";
    return false;
  }
  const JsonValue* columns = table->find("columns");
  const JsonValue* lets = snap.find("lets") != nullptr ? snap.find("lets")->find(name) : nullptr;
  long long count = table->num("count");
  if (row >= count) {
    error = name + " has " + std::to_string(count) + " rows";
    return false;
  }
  auto row_of = [&](long long r) {
    JsonValue v;
    v.kind = JsonValue::Obj;
    for (const auto& c : columns->fields) v.set(c.first) = c.second.items[size_t(r)];
    if (lets != nullptr && size_t(r) < lets->items.size()) v.set("lets") = lets->items[size_t(r)];
    return v;
  };
  if (rest.empty()) {
    if (row >= 0) out = row_of(row);
    else out = *table;
    return true;
  }
  if (rest == "count" && row < 0) {
    out = json_number(count);
    return true;
  }
  std::string first = rest.substr(0, rest.find('.'));
  std::string inner = first.size() < rest.size() ? rest.substr(first.size() + 1) : "";
  size_t first_bracket = first.find('[');
  long long item = -1;
  if (first_bracket != std::string::npos) {
    item = std::strtoll(first.c_str() + first_bracket + 1, nullptr, 10);
    first = first.substr(0, first_bracket);
  }
  auto walk = [&](JsonValue v, std::string& why) {
    if (item >= 0) {
      if (size_t(item) >= v.items.size()) {
        why = first + " has " + std::to_string(v.items.size()) + " items";
        return JsonValue{};
      }
      JsonValue copy = v.items[size_t(item)];
      v = copy;
    }
    std::string left = inner;
    while (!left.empty()) {
      std::string step = left.substr(0, left.find('.'));
      left = step.size() < left.size() ? left.substr(step.size() + 1) : "";
      if (step == "count" && v.kind == JsonValue::Arr) { v = json_number(static_cast<long long>(v.items.size())); continue; }
      size_t open = step.find('[');
      if (open != std::string::npos) {
        // Into a list, as ledger.missions[0].reward.
        long long at = std::strtoll(step.c_str() + open + 1, nullptr, 10);
        step = step.substr(0, open);
        const JsonValue* list = v.find(step);
        if (list == nullptr || at < 0 || size_t(at) >= list->items.size()) {
          why = list == nullptr ? "no field `" + step + "`" : step + " has " + std::to_string(list->items.size()) + " items";
          return JsonValue{};
        }
        JsonValue copy = list->items[size_t(at)];
        v = copy;
        continue;
      }
      const JsonValue* next = v.find(step);
      if (step == "x" && v.kind == JsonValue::Arr && v.items.size() == 3) { JsonValue copy = v.items[0]; v = copy; continue; }
      if (step == "y" && v.kind == JsonValue::Arr && v.items.size() == 3) { JsonValue copy = v.items[1]; v = copy; continue; }
      if (step == "z" && v.kind == JsonValue::Arr && v.items.size() == 3) { JsonValue copy = v.items[2]; v = copy; continue; }
      if (next == nullptr) {
        why = "no field `" + step + "`";
        return JsonValue{};
      }
      JsonValue copy = *next;
      v = copy;
    }
    return v;
  };
  const JsonValue* column = columns->find(first);
  JsonValue whole;
  if (column != nullptr) {
    whole = *column;
  } else if (lets != nullptr) {
    whole.kind = JsonValue::Arr;
    bool any = false;
    for (const JsonValue& r : lets->items) {
      if (const JsonValue* v = r.find(first)) {
        whole.items.push_back(*v);
        any = true;
      }
    }
    if (!any) {
      error = name + " has no field or let `" + first + "`";
      return false;
    }
  } else {
    error = name + " has no field `" + first + "`";
    return false;
  }
  if (row >= 0) {
    out = walk(whole.items[size_t(row)], error);
    return error.empty();
  }
  if (inner.empty() && item < 0) {
    out = whole;
    return true;
  }
  out.kind = JsonValue::Arr;
  for (JsonValue& one : whole.items) {
    out.items.push_back(walk(one, error));
    if (!error.empty()) return false;
  }
  return true;
}

namespace {

std::vector<JsonValue> expect_lines(const JsonValue& replay) {
  const JsonValue* lines = replay.find("expect");
  return lines != nullptr ? lines->items : std::vector<JsonValue>{};
}

struct Verdict {
  Ran ran;
  std::vector<std::string> broken;  // Each thing that failed, for a person to read.
  std::string first;                // The first of them in a stable form, for failed_before.
  std::string bad;
  bool repeats = true;
  std::string differs_at;
};

// Plays a replay and holds it to its always lines, its expect lines, and, on the same source, its digest.
bool judge(const Slice& slice, const std::string& file, const JsonValue& replay, Verdict& v) {
  std::vector<long long> at;
  std::vector<JsonValue> expects = expect_lines(replay);
  for (const JsonValue& e : expects) {
    if (e.find("see") == nullptr) at.push_back(e.num("frame"));
  }
  if (!play(slice, file, at, v.ran)) {
    v.bad = v.ran.done.str("bad").empty() ? "the run stopped: " + v.ran.raw.substr(0, 400) : v.ran.done.str("bad");
    return false;
  }
  if (!v.ran.done.str("bad").empty()) {
    v.bad = v.ran.done.str("bad");
    return false;
  }
  for (const JsonValue& a : v.ran.always) {
    std::string line = "frame " + a.str("frame") + ", " + a.str("table") + "[" + a.str("row") + "]: " + a.str("what");
    if (v.first.empty()) v.first = a.str("what");
    if (v.broken.size() < 8) v.broken.push_back(line);
  }
  if (v.ran.done.num("failures") > 8) v.broken.push_back("frame " + v.ran.always[0].str("frame") + " on: " + std::to_string(v.ran.done.num("failures")) + " always failures in all, and these are the first 8");
  for (const JsonValue& e : expects) {
    if (e.find("see") != nullptr) {
      std::string pixels, error;
      if (!see_pixels(slice.entry, e.str("see"), e.str("view").empty() ? "iso" : e.str("view"), pixels, error)) {
        v.bad = "expect see " + e.str("see") + ": " + error;
        return false;
      }
      if (pixels != e.str("pixels")) {
        if (v.first.empty()) v.first = "expect see " + e.str("see");
        v.broken.push_back(e.str("see") + " draws pixels " + pixels + ", and " + e.str("pixels") + " was expected");
      }
      continue;
    }
    // A game that reads the wall clock or real randomness gives other values on another run: only its art and its always
    // lines hold every time.
    if (!slice.deterministic) continue;
    const JsonValue* snap = nullptr;
    for (const JsonValue& s : v.ran.snapshots) {
      if (s.num("frame", -1) == e.num("frame")) snap = &s;
    }
    if (snap == nullptr) {
      v.bad = "expect at frame " + e.str("frame") + ": the run has no such frame";
      return false;
    }
    JsonValue got;
    std::string error;
    std::string text;
    if (!lookup(*snap, e.str("path"), got, error)) {
      text = "expect " + e.str("path") + " at frame " + e.str("frame") + ": " + error;
    } else {
      std::string have = write_json(got);
      if (const JsonValue* want = e.find("equals")) {
        if (write_json(*want) != have) text = e.str("path") + " at frame " + e.str("frame") + " is " + have + ", and " + write_json(*want) + " was expected";
      }
      if (const JsonValue* low = e.find("atLeast")) {
        if (got.number() < low->number()) text = e.str("path") + " at frame " + e.str("frame") + " is " + have + ", under " + low->text;
      }
      if (const JsonValue* high = e.find("atMost")) {
        if (got.number() > high->number()) text = e.str("path") + " at frame " + e.str("frame") + " is " + have + ", over " + high->text;
      }
    }
    if (!text.empty()) {
      if (v.first.empty()) v.first = "expect " + e.str("path");
      v.broken.push_back(text);
    }
  }
  if (slice.deterministic && replay.str("source") == slice.source && !replay.str("digest").empty() && replay.str("digest") != v.ran.done.str("digest")) {
    v.repeats = false;
    v.differs_at = "the end";
    if (const JsonValue* old = replay.find("checkpoints")) {
      if (const JsonValue* now = v.ran.done.find("checkpoints")) {
        for (const auto& c : old->fields) {
          const JsonValue* same = now->find(c.first);
          if (same == nullptr || same->text != c.second.text) {
            v.differs_at = "frame " + c.first;
            break;
          }
        }
      }
    }
  }
  return true;
}

void stamp(JsonValue& replay, const Slice& slice, const Ran& ran) {
  replay.set("frames") = json_number(ran.done.num("frames"));
  replay.set("digest") = json_text(ran.done.str("digest"));
  if (const JsonValue* c = ran.done.find("checkpoints")) replay.set("checkpoints") = *c;
  replay.set("source") = json_text(slice.source);
}

bool load_replay(const std::string& file, JsonValue& out, std::string& why) {
  bool ok = false;
  std::string text = read_file(file, &ok);
  if (!ok) {
    why = "can't read " + file;
    return false;
  }
  if (!parse_json(text, out) || out.str("schema") != "molten-replay@1") {
    why = file + " isn't molten-replay@1";
    return false;
  }
  return true;
}

// What's being run: --replay's file, or an entry, played for no frames.
int open_run(const Args& a, Slice& slice, JsonValue& replay, std::string& file) {
  file = a.opt("replay");
  if (!file.empty()) {
    std::string why;
    if (!load_replay(file, replay, why)) return tool_error(Code::MOL0614, file, why, a.json);
    return build_slice(replay_entry(file, replay), a.json, slice);
  }
  if (a.plain.empty()) return usage("name an entry .mol, or --replay FILE", a.json);
  std::string entry = a.plain[0];
  int code = build_slice(entry, a.json, slice);
  if (code != -1) return code;
  file = scratch_file().string();
  replay = new_replay(entry, file, uint32_t(std::strtoul(a.opt("seed", "0").c_str(), nullptr, 0)));
  return -1;
}

void parse_sets(const Args& a, long long frame, JsonValue& inputs, std::string& error) {
  for (const std::string& set : a.sets) {
    size_t eq = set.find('=');
    if (eq == std::string::npos) {
      error = "--set takes NAME=VALUE, as input.fire=true";
      return;
    }
    JsonValue line;
    line.set("frame") = json_number(frame);
    line.set("set") = json_text(set.substr(0, eq));
    JsonValue value;
    if (!parse_json(set.substr(eq + 1), value)) value = json_text(set.substr(eq + 1));
    line.set("value") = value;
    inputs.items.push_back(line);
  }
  for (const std::string& text : a.inputs) {
    JsonValue line;
    if (!parse_json(text, line) || line.kind != JsonValue::Obj) {
      error = "--input takes one JSON object, as {\"send\":\"hit\",\"to\":3,\"value\":{}}";
      return;
    }
    if (line.find("frame") == nullptr) line.set("frame") = json_number(frame);
    inputs.items.push_back(line);
  }
}

}  // namespace

int run_snapshot(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  Slice slice;
  JsonValue replay;
  std::string file;
  const std::string level = a.opt("level");
  if (!level.empty()) {
    std::error_code ec;
    if (!fs::is_regular_file(level, ec)) return tool_error(Code::MOL0801, level, "there's no level at " + level, a.json);
    g_level_path = level;
    g_level_taken = false;
  }
  int code = open_run(a, slice, replay, file);
  const bool taken = g_level_taken;
  g_level_path.clear();
  if (code != -1) return code;
  if (!level.empty() && !taken) return usage("--level starts the game on another level, and this game has no `level` line", a.json);
  std::string path = !a.opt("replay").empty() ? (a.plain.empty() ? "" : a.plain[0]) : (a.plain.size() > 1 ? a.plain[1] : "");
  long long frame = std::strtoll(a.opt("frame", std::to_string(replay.num("frames"))).c_str(), nullptr, 10);
  if (frame > replay.num("frames")) {
    if (!a.opt("replay").empty()) return tool_error(Code::MOL0614, file, "this run has " + replay.str("frames") + " frames, so it has no frame " + std::to_string(frame), a.json);
    replay.set("frames") = json_number(frame);
  }
  JsonValue copy = replay;
  copy.set("frames") = json_number(frame);
  std::string scratch = scratch_file().string();
  std::ofstream(scratch, std::ios::binary) << write_json(copy);
  Ran ran;
  bool ok = play(slice, scratch, {frame}, ran);
  std::error_code ec;
  fs::remove(scratch, ec);
  if (!ok || ran.snapshots.empty()) return tool_error(Code::MOL0614, file, ran.done.str("bad").empty() ? "the run stopped: " + ran.raw.substr(0, 400) : ran.done.str("bad"), a.json);
  if (!ran.done.str("bad").empty()) return tool_error(Code::MOL0614, file, ran.done.str("bad"), a.json);
  const JsonValue& snap = ran.snapshots.back();
  if (path.empty()) {
    if (a.json) std::puts(write_json(snap).c_str());
    else std::puts(snapshot_summary(snap).c_str());
    return 0;
  }
  JsonValue got;
  std::string error;
  if (!lookup(snap, path, got, error)) return tool_error(Code::MOL0605, path, error, a.json);
  JsonValue out;
  out.set("path") = json_text(path);
  out.set("frame") = json_number(snap.num("frame"));
  out.set("tick") = json_number(snap.num("tick"));
  out.set("value") = got;
  std::puts(write_json(out, !a.json).c_str());
  return 0;
}

int run_step(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  Slice slice;
  JsonValue replay;
  std::string file;
  bool had_replay = !a.opt("replay").empty();
  int code = open_run(a, slice, replay, file);
  if (code != -1) return code;
  long long ticks = std::strtoll(a.opt("ticks", "1").c_str(), nullptr, 10);
  long long start = replay.num("frames");
  std::string error;
  parse_sets(a, start, replay.set("inputs"), error);
  if (!error.empty()) return usage(error, a.json);
  replay.set("inputs").kind = JsonValue::Arr;
  replay.set("frames") = json_number(start + ticks);
  std::string save = a.opt("save", had_replay ? file : "");
  if (!save.empty() && !had_replay) {
    std::string seed = replay.str("seed");
    JsonValue moved = new_replay(a.plain[0], save, uint32_t(replay.num("seed")));
    replay.set("entry") = *moved.find("entry");
  }
  std::string scratch = !save.empty() ? save : file;
  std::ofstream(scratch, std::ios::binary) << write_json(replay, true) << "\n";
  std::error_code ec;
  if (!save.empty() && !had_replay) {
    // The entry is relative to the saved file.
  }
  Ran ran;
  bool ok = play(slice, scratch, {start + ticks}, ran);
  if (!ok) return tool_error(Code::MOL0614, scratch, ran.done.str("bad").empty() ? "the run stopped: " + ran.raw.substr(0, 400) : ran.done.str("bad"), a.json);
  if (!ran.done.str("bad").empty()) return tool_error(Code::MOL0614, scratch, ran.done.str("bad"), a.json);
  stamp(replay, slice, ran);
  if (!save.empty()) std::ofstream(save, std::ios::binary) << write_json(replay, true) << "\n";
  else fs::remove(scratch, ec);
  for (const JsonValue& f : ran.always) {
    if (f.str("what").rfind("a `known` broke", 0) == 0) return tool_error(Code::MOL0618, file, "frame " + f.str("frame") + ", " + f.str("table") + "[" + f.str("row") + "]: " + f.str("what"), a.json);
  }
  const JsonValue& snap = ran.snapshots.back();
  JsonValue out;
  out.set("frame") = json_number(snap.num("frame"));
  out.set("tick") = json_number(snap.num("tick"));
  out.set("digest") = json_text(snap.str("digest"));
  JsonValue& rows = out.set("rows");
  rows.kind = JsonValue::Obj;
  for (const JsonValue& t : snap.find("tables")->items) rows.set(t.str("name")) = json_number(t.num("count"));
  out.set("failures") = json_number(ran.done.num("failures"));
  JsonValue& first = out.set("always");
  first.kind = JsonValue::Arr;
  for (size_t i = 0; i < ran.always.size() && i < 8; i += 1) first.items.push_back(ran.always[i]);
  if (!save.empty()) out.set("replay") = json_text(save);
  if (a.json) {
    std::puts(write_json(out).c_str());
  } else {
    std::puts(snapshot_summary(snap).c_str());
    std::printf("always failures: %lld\n", ran.done.num("failures"));
    for (const JsonValue& f : ran.always) {
      if (&f - ran.always.data() < 8) std::printf("  frame %s, %s[%s]: %s\n", f.str("frame").c_str(), f.str("table").c_str(), f.str("row").c_str(), f.str("what").c_str());
    }
    if (!save.empty()) std::printf("saved %s\n", save.c_str());
  }
  return 0;
}

namespace {

// One line, and whether it holds. Prints only under text; the JSON goes out whole at the end.
// One failed run line. It goes through Diagnostics, as every other error does.
void add_item(Items& items, Code code, const std::string& message, const std::string& file) {
  Diagnostics found;
  Span span;
  span.line = 1;
  span.col = 1;
  found.add(code, span, message);
  for (const Diagnostic& d : found.all()) items.emplace_back(d, file);
}

Code broken_code(const std::string& line) {
  if (line.find("a `known` broke") != std::string::npos) return Code::MOL0618;
  bool expected = line.find(", and ") != std::string::npos || line.find(", under ") != std::string::npos || line.find(", over ") != std::string::npos || line.rfind("expect ", 0) == 0;
  return expected ? Code::MOL0617 : Code::MOL0615;
}

}  // namespace

int run_replay(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  // No file in a project: the replay its molten.json names.
  ProjectFile project = a.plain.empty() ? find_project_file(".") : ProjectFile{};
  bool by_project = a.plain.empty() && project.found && project.error.empty() && !project.replay.empty();
  if (a.plain.size() != 1 && !by_project) return usage("replay takes one file", a.json);
  std::string file = by_project ? project.replay : a.plain[0];
  JsonValue replay;
  std::string why;
  if (!load_replay(file, replay, why)) return tool_error(Code::MOL0614, file, why, a.json);
  // --expect 'Ship[2].shield=4200' --save NAME.replay.json: the run again, holding it to what a report says.
  if (!a.opt("expect").empty()) {
    size_t eq = a.opt("expect").find('=');
    if (eq == std::string::npos) return usage("--expect takes PATH=VALUE, as Ship[2].shield=4200", a.json);
    JsonValue line;
    line.set("frame") = json_number(std::strtoll(a.opt("frame", replay.str("frames")).c_str(), nullptr, 10));
    line.set("path") = json_text(a.opt("expect").substr(0, eq));
    if (a.opt("expect").rfind("see:", 0) == 0) {
      // A part's pixels, as `see` prints them.
      JsonValue art;
      art.set("see") = json_text(a.opt("expect").substr(4, eq - 4));
      art.set("pixels") = json_text(a.opt("expect").substr(eq + 1));
      if (replay.find("expect") == nullptr) replay.set("expect").kind = JsonValue::Arr;
      replay.set("expect").items.push_back(art);
    } else {
      JsonValue value;
      if (!parse_json(a.opt("expect").substr(eq + 1), value)) value = json_text(a.opt("expect").substr(eq + 1));
      line.set("equals") = value;
      if (replay.find("expect") == nullptr) replay.set("expect").kind = JsonValue::Arr;
      replay.set("expect").items.push_back(line);
    }
    file = a.opt("save", file);
    std::ofstream(file, std::ios::binary) << write_json(replay, true) << "\n";
  }
  Slice slice;
  int code = build_slice(replay_entry(file, replay), a.json, slice);
  if (code != -1) return code;
  Verdict v;
  if (!judge(slice, file, replay, v)) return tool_error(Code::MOL0614, file, v.bad, a.json);
  if (a.update) {
    stamp(replay, slice, v.ran);
    std::ofstream(file, std::ios::binary) << write_json(replay, true) << "\n";
    v.repeats = true;
  }
  if (a.mark_fail) {
    if (!slice.deterministic) return tool_error(Code::MOL0616, file, std::string("this game says \"deterministic\": false, so a run of it is ") + kNotAProof + " and can't be marked as failing", a.json);
    if (v.broken.empty()) return tool_error(Code::MOL0616, file, "this run holds on this code, so it can't be marked as failing: make it show the bug first", a.json);
    JsonValue& before = replay.set("failed_before");
    before.set("source") = json_text(slice.source);
    before.set("failure") = json_text(v.first);
    stamp(replay, slice, v.ran);
    std::ofstream(file, std::ios::binary) << write_json(replay, true) << "\n";
  }
  Items items;
  for (const std::string& line : v.broken) {
    add_item(items, broken_code(line), line, file);
  }
  if (!v.repeats) add_item(items, Code::MOL0613, "the digest differs at " + v.differs_at + " on the same source", file);
  if (a.json) {
    JsonValue out;
    out.set("replay") = json_text(file);
    out.set("ok").kind = JsonValue::Bool;
    out.set("ok").yes = items.empty();
    out.set("marked").kind = JsonValue::Bool;
    out.set("marked").yes = a.mark_fail;
    out.set("frames") = json_number(v.ran.done.num("frames"));
    out.set("tick") = json_number(v.ran.done.num("tick"));
    out.set("digest") = json_text(v.ran.done.str("digest"));
    out.set("sourceChanged").kind = JsonValue::Bool;
    out.set("sourceChanged").yes = replay.str("source") != slice.source;
    out.set("stamped").kind = JsonValue::Bool;
    out.set("stamped").yes = !replay.str("digest").empty();
    out.set("failures") = json_number(v.ran.done.num("failures"));
    out.set("firstFailure");
    if (!v.ran.always.empty()) out.set("firstFailure") = v.ran.always[0];
    if (!slice.deterministic) {
      out.set("proof").kind = JsonValue::Bool;
      out.set("proof").yes = false;
      out.set("note") = json_text(kNotAProof);
    }
    std::string text = write_json(out);
    text.pop_back();
    std::string diags = "[";
    for (size_t i = 0; i < items.size(); i += 1) {
      const CatalogEntry& c = catalog_entry(items[i].first.code);
      diags += (i > 0 ? ",\n" : "\n") + std::string("{\"code\":") + json_string(c.name) + ",\"severity\":\"error\",\"file\":" + json_string(file) + ",\"span\":{\"line\":1,\"col\":1,\"endLine\":1,\"endCol\":1},\"title\":" + json_string(c.title) + ",\"message\":" + json_string(items[i].first.message) + ",\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix) + ",\"safe\":false}";
    }
    std::puts((text + ",\"diagnostics\":" + diags + "]}").c_str());
    return items.empty() ? 0 : 1;
  }
  if (items.empty() && !slice.deterministic) {
    std::printf("%s played: %s frames, tick %s, its always lines held: %s\n", file.c_str(), v.ran.done.str("frames").c_str(), v.ran.done.str("tick").c_str(), kNotAProof);
    return 0;
  }
  if (items.empty()) {
    std::printf("%s holds: %s frames, tick %s, digest %s\n", file.c_str(), v.ran.done.str("frames").c_str(), v.ran.done.str("tick").c_str(), v.ran.done.str("digest").c_str());
    if (replay.str("digest").empty()) std::puts("This file has no digest stamped, so it pins nothing: only its always and expect lines were held. `replay FILE --update` stamps this run.");
    else if (replay.str("source") != slice.source) std::puts("The source changed since this file's digest, so only its always and expect lines were held. It proves no more than that.");
    if (expect_lines(replay).empty()) std::puts("This run has no expect lines: add one for what the bug report says.");
    return 0;
  }
  if (a.mark_fail) std::printf("marked %s as failing on this code\n", file.c_str());
  for (const auto& item : items) std::printf("%s: %s: %s\n", file.c_str(), catalog_entry(item.first.code).name, item.first.message.c_str());
  return 1;
}

// The test gate: the slice checks, its vectors hold, and each replay beside it failed once and holds now.
int run_test(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.size() > 1) return usage("test takes an entry .mol", a.json);
  std::string entry = a.plain.empty() ? "" : a.plain[0];
  if (entry.empty()) {
    // A project's entry, else the entry a replay here names.
    ProjectFile project = find_project_file(".");
    if (project.found && project.error.empty() && !project.entry.empty()) entry = project.entry;
  }
  if (entry.empty()) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(".", ec)) {
      std::string name = e.path().filename().string();
      if (name.size() < 12 || name.compare(name.size() - 12, 12, ".replay.json") != 0) continue;
      JsonValue r;
      if (parse_json(read_file(e.path().string()), r) && !r.str("entry").empty()) entry = r.str("entry");
    }
    if (entry.empty()) return usage("test takes an entry .mol, or a folder with a replay in it", a.json);
  }
  Slice slice;
  int code = build_slice(entry, a.json, slice);
  if (code != -1) return code;
  fs::path dir = replays_folder(entry);
  std::vector<std::string> files;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    std::string name = e.path().filename().string();
    if (name.size() > 12 && name.compare(name.size() - 12, 12, ".replay.json") == 0) files.push_back(e.path().string());
  }
  std::sort(files.begin(), files.end());
  JsonValue results;
  results.kind = JsonValue::Arr;
  Items items;
  size_t held = 0;
  for (const std::string& file : files) {
    JsonValue replay;
    std::string why;
    if (!load_replay(file, replay, why)) {
      add_item(items, Code::MOL0614, why, file);
      continue;
    }
    if (base_name(replay_entry(file, replay)) != base_name(entry)) continue;
    Verdict v;
    JsonValue line;
    line.set("replay") = json_text(base_name(file));
    if (!judge(slice, file, replay, v)) {
      add_item(items, Code::MOL0614, v.bad, file);
      line.set("status") = json_text("bad");
      results.items.push_back(line);
      continue;
    }
    const JsonValue* before = replay.find("failed_before");
    std::string status = "held";
    if (!v.broken.empty()) {
      status = "failed";
      add_item(items, broken_code(v.broken[0]), v.broken[0], file);
    } else if (!slice.deterministic) {
      status = kNotAProof;  // It played, and its always lines held: a smoke run, never a proof.
    } else if (before == nullptr) {
      status = "never failed";
      add_item(items, Code::MOL0616, "this replay was never seen to fail, so it proves nothing yet", file);
    } else if (before->str("source") == slice.source) {
      status = "not fixed";
      add_item(items, Code::MOL0616, "it's marked as failing on this very source, and now it passes, so a run doesn't repeat", file);
    } else {
      held += 1;
    }
    if (!v.repeats) add_item(items, Code::MOL0613, "the digest differs at " + v.differs_at + " on the same source", file);
    line.set("status") = json_text(status);
    results.items.push_back(line);
  }
  if (files.empty()) add_item(items, Code::MOL0616, "no *.replay.json beside this entry, so nothing is proved yet", entry);
  bool ok = items.empty();
  if (a.json) {
    JsonValue out;
    out.set("ok").kind = JsonValue::Bool;
    out.set("ok").yes = ok;
    out.set("held") = json_number(static_cast<long long>(held));
    out.set("replays") = results;
    if (!slice.deterministic) {
      out.set("proof").kind = JsonValue::Bool;
      out.set("proof").yes = false;
      out.set("note") = json_text(kNotAProof);
    }
    std::string text = write_json(out);
    text.pop_back();
    std::string diags = "[";
    for (size_t i = 0; i < items.size(); i += 1) {
      const CatalogEntry& c = catalog_entry(items[i].first.code);
      diags += (i > 0 ? ",\n" : "\n") + std::string("{\"code\":") + json_string(c.name) + ",\"severity\":\"error\",\"file\":" + json_string(items[i].second) + ",\"span\":{\"line\":1,\"col\":1,\"endLine\":1,\"endCol\":1},\"title\":" + json_string(c.title) + ",\"message\":" + json_string(items[i].first.message) + ",\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix) + ",\"safe\":false}";
    }
    std::puts((text + ",\"diagnostics\":" + diags + "]}").c_str());
  } else {
    for (const JsonValue& r : results.items) std::printf("%s: %s\n", r.str("replay").c_str(), r.str("status").c_str());
    std::printf("%zu of %zu replays proved\n", held, files.size());
    if (!slice.deterministic) std::printf("this game says \"deterministic\": false, so its replays played, and each is %s\n", kNotAProof);
    for (const auto& item : items) std::printf("%s: %s: %s\n", item.second.c_str(), catalog_entry(item.first.code).name, item.first.message.c_str());
  }
  return ok ? 0 : 1;
}

}  // namespace molten
