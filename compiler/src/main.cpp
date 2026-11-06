// The molten command line.
#include <cstdint>
#include <functional>
#include <unistd.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "activity.hpp"
#include "capture.hpp"
#include "check.hpp"
#include "format.hpp"
#include "import.hpp"
#include "json.hpp"
#include "lower_cpp.hpp"
#include "melt.hpp"
#include "outline.hpp"
#include "parser.hpp"
#include "project.hpp"
#include "project_file.hpp"
#include "states.hpp"
#include "tools.hpp"
#include "target.hpp"
#include "targets.hpp"
#include "target_tools.hpp"
#include "tiles16.hpp"
#include "lower_ts.hpp"
#include "level.hpp"
#include "tables.hpp"
#include "ui_layer.hpp"
#include "triggers.hpp"
#include "behaviour_tools.hpp"
#include "numbers.hpp"
#include "views.hpp"
#include "ext.hpp"
#include "weights.hpp"

using namespace molten;

namespace molten {

static const char* const kHelp =
    "molten shot ENTRY --at TICKS --size WxH -o DIR [--exact] [--json]\n"
    "molten record ENTRY --from N --to N --every N --fps N -o DIR [--json]\n"
    "molten check PATH... [--json]              names, types and the model\n"
    "molten numbers ENTRY [--target T] [--json]  what each fn can return; with a target, what holds each value\n"
    "molten fmt PATH... [--write | --check] [--json] [--numbers] [--sections] [--weights]   one canonical format; a folder is every .mol\n"
    "                                           under it; `fmt - [--path F]` formats stdin to stdout; --numbers rewrites what the number rules\n"
    "                                           refuse, keeping its result; --sections writes `target gbc` and `target n64` as their classes;\n"
    "                                           --weights writes each old `tier core|feature|detail` as the leading word core, faithful or extra\n"
    "molten outline NAME [PATH] [--json]        declarations only\n"
    "molten lint PATH... [--fix] [--deny CODES] [--allow CODES] [--json]   names, layout and a few code rules, MOL07xx;\n"
    "                                           --fix makes only the changes where every use is known\n"
    "molten project [PATH] [--json]             a game as an editor opens it: entry, modules, targets and their sections,\n"
    "                                           replays and assets, from molten.json; says what it lists that isn't there;\n"
    "                                           each target's \"deterministic\" and what set it: the project, its entry, or the target\n"
    "molten project set [PATH] FIELD VALUE [--target T] [--json]   one field of molten.json, the rest of its text kept: deterministic\n"
    "                                           true|false, weight core|faithful|close|loose|extra; --target sets it on that targets\n"
    "                                           entry, which must be named there. Checked as project and check would first: a change that\n"
    "                                           brings a new problem is refused, and the file stays as it was\n"
    "molten project unset [PATH] FIELD [--target T] [--json]   the field gone, so it takes its default; a target left with only its\n"
    "                                           name is a bare name again. --json: field, old, new, target, file, diagnostics\n"
    "molten new FOLDER [--example ID | --from FOLDER] [--name N] [--title T]   a project: an empty game that builds and plays,\n"
    "                                           or a copy of an example made the user's own\n"
    "molten examples [--json]                   the examples there are to start from (examples.json)\n"
    "molten lsp                                 the language server, over stdio: diagnostics, fixes, format, definition,\n"
    "                                           references, rename, hover, outline and completion\n"
    "molten art ENTRY --target T [-o FILE]     the art T's build would ship, before and after its art rules, as JSON pictures\n"
    "molten build --target cpp|wasm|ts|TARGET FILE -o DIR [--partial] [--emcc PATH] [--replay F] [--frames N] [--play] [--json]\n"
    "                                           C++ output, or WASM through emcc with a thin loader;\n"
    "                                           --partial keeps going past pieces with no lowering;\n"
    "                                           --keep-all keeps what nothing reaches, for a host calling in;\n"
    "                                           --play is what the editor plays (cpp, ts, browser, desktop): each number\n"
    "                                           const it needn't fold is read at run time, listed in tunables.json, and\n"
    "                                           `v NAME VALUE` on the editor link changes it from tick 0; it holds a state\n"
    "                                           every 300 ticks for a fast `g`, `S FILE`/`L FILE` save and load molten-state@1,\n"
    "                                           and start.json gives tick 0 a replay's frame-0 inputs; views.json is what\n"
    "                                           a desktop app draws as with KEEL_EDITOR_CLASS or --class C: tiles-8,\n"
    "                                           tiles-16, early-3d, fixed-gpu, early-shaders or modern. Shipping builds\n"
    "                                           are unchanged. A play build loads an editor extension live (`ext load PATH`\n"
    "                                           on the link); --ext DIR (with --play, repeatable) builds one in instead.\n"
    "                                           --json says how many seconds the build took\n"
    "molten ext check DIR|MANIFEST [--entry ENTRY] [--json]   a keel-extension.json's engine object (keel-editor-ext@1),\n"
    "                                           strictly, against its game, and whether it loads live; ext list ENTRY: kinds,\n"
    "                                           fields, tunables, cameras, generators and link lines; ext inspect ENTRY KIND\n"
    "                                           --ext DIR: its inspectors\n"
    "molten parts RECIPE [PATH] --seed N [--ARG VALUE] [--art FILE] [--json]  what one key holds: path, kind, tags, values, parent, size, digest;\n"
    "                                           --art keeps the geometry at FILE, little-endian: for each row, in row order (by number),\n"
    "                                           u32 count then count f32s. A mesh is 8 per vertex, x y z nx ny nz part paint, as unindexed\n"
    "                                           triangles. A file part writes count 0, so its size is not in FILE\n"
    "molten why PATH [FILE] [--replay F --frame N --row N --depth N --into FN] [--json]\n"
    "molten try PATH=VALUE --replay F [--frame N] [--set NUMBER=VALUE] [--json]\n"
    "molten try RECIPE_PATH [FILE] [--pixels HEX] [--set NUMBER=VALUE] [--json]\n"
    "                                           the chain behind a value, with real numbers from a run;\n"
    "                                           or what a recipe path like ship(seed: 7).gun[0] reaches\n"
    "molten snapshot [ENTRY | --replay F] [--frame N] [--level L] [--json]   every table and let at one frame\n"
    "                                           --level L: the game started on level file L, as a build whose\n"
    "                                           `level` line names L would start\n"
    "molten step [ENTRY] [--replay F] [--ticks N] [--seed N] [--set input.x=V] [--input JSON] [--save F] [--json]\n"
    "                                           play on from a run and keep it, as a file of seed and inputs\n"
    "molten replay FILE [--expect PATH=VALUE --save F] [--mark-fail] [--update] [--json]   same tables and ticks, or it says where they split\n"
    "molten test ENTRY [--json]                 every .replay.json beside it, each must have failed before; with\n"
    "                                           \"deterministic\": false a replay plays and holds its always lines, not a proof\n"
    "molten see PATH [FILE] [--seed N --ARG V] | --replay F [--row N] [--frame N] [-o PNG] [--json]\n"
    "                                           a part as a picture, a value over a run as a graph, a table as a map\n"
    "molten diff PATH [FILE] --before OLD [--seed N] | diff --replay F --before OLD_ENTRY [--json]\n"
    "                                           what changed from an older copy: parts, pixels, or the first frame that split\n"
    "molten impact PATH [FILE] [--json]         everything that reads and writes this, through lets and faces\n"
    "molten explain PATH [FILE] | CODE | FILE.hpp:LINE [--json]   source beside its C++, or what a code means\n"
    "molten fit ENTRY --target T [--budget N] [--cut T] [--measured REPORT] [--json]   what's kept, lowered and dropped for a target,\n"
    "                                           the heaviest level first: extra (4), loose (3), close (2), then faithful (1)\n"
    "molten places ENTRY [--json]                where the editor can put the game: start, its screens and its states' enum\n"
    "                                           values (`P NAME` on the link), kept states (`L FILE`), moments and levels\n"
    "molten support ENTRY [--target T] [--json]   the support grid: each weighted piece on each pipeline molten.json enables, as\n"
    "                                           exact, hybrid (a section's version or else), custom (a `need` part), dropped or failed,\n"
    "                                           with its level, need, where it comes from and why; JSON is molten-support@1.\n"
    "                                           Levels are leading words: core (0), faithful (1), close (2), loose (3), extra (4), and `need`:\n"
    "                                           `close var score: i64 = 0`, `core need fn shadow(m: Mesh)`, `extra { ... }`\n"
    "                                           A piece with no word, a kind or screen too, takes molten.json's \"weight\", core unless it says\n"
    "molten agents [-o FILE] [--check FILE]     the guide for agents, generated from this compiler\n"
    "molten melt FILE... --module NAME -o DIR [--lang cpp|ts] [--proved FILE] [--strict] [--include DIR] [--no-verify] [--json]\n"
    "                                           C++ or TS into Molten: each function matched, wrapped or refused;\n"
    "                                           --proved names what vectors hold, --strict fails on a refusal\n"
    "                                           each converted fn runs against its source; --no-verify skips that, --include finds headers\n"
    "molten targets [ENTRY] [--facts] [--where F] [--check] [--json]   each target, its class, toolchain and what's proven; ENTRY: the\n"
    "                                           sections each takes, and each as written with its fix fields; --facts: its hardware;\n"
    "                                           --where: the targets a filter reaches; each says whether the project here is\n"
    "                                           deterministic on it, and why\n"
    "molten tools install|list|remove|update [TARGET] [--role toolchain|tester|player] [--json]   a target's pinned toolchain, tester\n"
    "                                           and player, in ~/.keel/tools or KEEL_TOOLS_DIR; install takes the toolchain and tester,\n"
    "                                           --role player the emulator a person plays in; build --target installs what's missing\n"
    "                                           on first use; --json streams keel-tools@1\n"
    "molten play TARGET ROM [--json]            the ROM in the target's pinned player, installed first if it isn't; molten becomes\n"
    "                                           the player, so stopping this process stops the game\n"
    "molten play TARGET ROM --frames FILE [--entry ENTRY] [--json]   its tester, live, for the editor's viewport: frames into\n"
    "                                           FILE and keys and tapes on stdin, as a desktop build with KEEL_EDITOR_FRAMES; a tape\n"
    "                                           it saves is a replay of ENTRY\n"
    "molten activity [--follow] [--since T] [--project P] [--agent A] [--json]   what each agent and molten did, and the\n"
    "                                           files it touched: keel-activity@1 lines in ~/.keel/activity or KEEL_ACTIVITY_DIR, a\n"
    "                                           file a UTC day. --since 30s|10m|2h|3d|2026-11-03T14:02|all, a day by default;\n"
    "                                           --follow streams new lines, as tail -f; --json prints the lines as written\n"
    "molten activity post KIND TEXT [--files F...] [--project P] [--json]   one line for an agent: KIND is start, step,\n"
    "                                           edit, run, result, done or blocked. Who from KEEL_AGENT_ID, _NAME, _PROVIDER and\n"
    "                                           _PARENT, else the Claude Code session. fmt --write, lint --fix, project set|unset,\n"
    "                                           build, tools, new, step --save and replay's writes add their own line\n"
    "molten activity note TO TEXT [--json]      a note to agent TO (its id or name), at most 500 characters: the activity hook\n"
    "                                           shows it to that agent once, as text, and records it delivered\n"
    "molten codes [--json]                      the diagnostics catalog\n"
    "molten level check LEVEL [--entry E] [--json]   a molten-level@1 file against the game's kinds and types, the catalog's\n"
    "                                           generators and biomes, and its chunk digests; E defaults to molten.json's entry\n"
    "molten level edit LEVEL OP [--entry E] [--json]   one op, as JSON (or @FILE, or - for stdin): place, move, delete, set-field,\n"
    "                                           region, layer or paint. One undo step: it answers with the op that undoes it, is\n"
    "                                           refused when it brings a new problem, and writes nothing then. The scene's ops: seed,\n"
    "                                           lock, unlock, bake (static or dynamic), set-spawn, put and batch; short forms: lock ID,\n"
    "                                           unlock ID, bake ID static, bake ID dynamic [RULE], spawn ID RULE, seed N|none. ID\n"
    "                                           is gen:ID, gen:ID:KEY or thing:KIND:KEY; RULE map, region:NAME, anchor:KIND:KEY@R,\n"
    "                                           anchor:KIND:KEY+DX,DY, point:X,Y@R or player:ID@R, then ~D for apart. A thing\n"
    "                                           of kind \"shape\" is an editor's shape: {\"node\": a packages/shapes node}, handed to\n"
    "                                           the app each frame\n"
    "molten level palette [--entry E] [--json]  what a level can place: the catalog's generators by biome and category, with\n"
    "                                           their params, and the game's kinds with their fields\n"
    "molten level upgrade [LEVEL] [--gen ID] [--entry E] [--json]   each placed generator pinned to an older version (or ID's),\n"
    "                                           to the catalog's: the edit op {\"op\":\"upgrade\",\"id\":ID}, undone by a pin\n"
    "molten behaviours ENTRY --json            typed behaviour fields, attachments, values and compiler diagnostics\n"
    "molten triggers [ENTRY] [--json]           the trigger palette, from the game's declarations: its events (and region\n"
    "                                           enter and leave), kinds and states with their fields, actions and fns, and every\n"
    "                                           trigger, `on EVENT(e) [trigger \"NAME\"] [folder \"F\"] [off] [when C] { ... }`, by id\n"
    "molten edit ENTRY OP [--json]              one op on the source, through fmt, checked first, answered with the op that undoes\n"
    "                                           it: add-trigger, remove-trigger, set-trigger, add-condition, set-condition,\n"
    "                                           remove-condition, add-action, remove-action, set-argument, connect, disconnect,\n"
    "                                           the object editor's copy-as-custom, set-field (no key or id), reset-field, rename,\n"
    "                                           remove-kind, add-kind and restore-field, and the level ops, sent to the game's level\n"
    "molten assets [ENTRY] [--thumbnail ID] [--json]   what the editor's asset browser lists, molten-assets@1: recipes, parts,\n"
    "                                           the catalog's generators, files and the level's things, each with an id, kind, file:line\n"
    "                                           and a thumbnail path. --thumbnail ID draws that one (molten see, iso), lazily, into\n"
    "                                           KEEL_THUMBS_DIR or ~/.keel/thumbs, named by a hash of the source\n"
    "molten ui kit [ENTRY] [--family F] [--seed N] [--version V] [--json]   the game's UI kit (M18, keel/ui:kit from its theme's\n"
    "                                           `kit`, `seed` and `version`, or these), keel-ui-kit@1, with each piece's digest and\n"
    "                                           preview PNG, cached by the kit's key in KEEL_KITS_DIR or ~/.keel/kits\n"
    "molten import FILE [--set K=V]... [--target T] [--check] [--json]   a PNG, GLB/glTF (OBJ, STL, .vox), TTF/OTF, WAV or OGG\n"
    "                                           made ready for every class, its settings in FILE.import.json (molten-import@1):\n"
    "                                           kind, digest, settings, per-class overrides (--set class.tiles-8.colours=3) and\n"
    "                                           each class's outputs by digest, exact, hybrid or dropped. Same file and settings,\n"
    "                                           same bytes; outputs are cached by key in KEEL_IMPORT_DIR or ~/.keel/imports.\n"
    "                                           Says what changed. --set K=default resets one. --check: is the sidecar fresh\n"
    "molten import --watch DIR [--every MS] [--json]   imports what's new or stale under DIR, then each change to a file\n"
    "                                           or its sidecar, as keel-import@1 lines: watch, ready, imported, failed, removed\n"
    "molten graph [ENTRY] [--json]              the logic graph: kinds, states, flows (screens), rules, ons and actions by id, with\n"
    "                                           their spans, and the reads, writes, spawns, sends, transitions, froms and refers\n"
    "molten table [ENTRY] [KIND] [--json]       the object editor's tables, molten-table@1: each kind's fields with type, range,\n"
    "                                           value and origin (base, override or level), its placed rows, and the from tree\n";

Args parse_args(int argc, char** argv) {
  Args a;
  for (int i = 2; i < argc; i += 1) {
    std::string s = argv[i];
    if (s == "--json") a.json = true;
    else if (s == "--write") a.write = true;
    else if (s == "--numbers") a.numbers = true;
    else if (s == "--sections") a.sections = true;
    else if (s == "--weights") a.weights = true;
    else if (s == "--facts") a.opts["facts"] = "yes";
    else if (s == "--check") a.check = true;
    else if (s == "--partial") a.partial = true;
    else if (s == "--play" && std::strcmp(argv[1], "build") == 0) a.play = true;
    else if (s == "--keep-all") a.keep_all = true;
    else if (s == "--c-only") a.c_only = true;
    else if (s == "--strict") a.strict = true;
    else if (s == "--module" && i + 1 < argc) a.module = argv[++i];
    else if (s == "--lang" && i + 1 < argc) a.lang = argv[++i];
    else if (s == "--proved" && i + 1 < argc) a.proved = argv[++i];
    else if (s == "--include" && i + 1 < argc) a.include_dirs.push_back(argv[++i]);
    else if (s == "--no-verify") a.no_verify = true;
    else if (s == "--target" && i + 1 < argc) a.target = argv[++i];
    else if (s == "--emcc" && i + 1 < argc) a.emcc = argv[++i];
    else if (s == "-o" && i + 1 < argc) a.out = argv[++i];
    else if (s == "--mark-fail") a.mark_fail = true;
    else if (s == "--update") a.update = true;
    else if (s == "-") a.plain.push_back(s);
    else if (s == "--fix") a.fix = true;
    else if (s == "--check") a.check = true;
    else if (s == "--set" && i + 1 < argc) a.sets.push_back(argv[++i]);
    else if (s == "--ext" && i + 1 < argc && (std::strcmp(argv[1], "build") == 0 || std::strcmp(argv[1], "ext") == 0)) a.exts.push_back(argv[++i]);
    else if (s == "--input" && i + 1 < argc) a.inputs.push_back(argv[++i]);
    else if (s == "--role" && std::strcmp(argv[1], "tools") == 0 && i + 1 < argc) a.opts["role"] = argv[++i];
    else if ((s == "--expect" || s == "--view" || s == "--field" || s == "--replay" || s == "--save" || s == "--before" || s == "--level" || s == "--entry" || s == "--ticks" || s == "--frame" || s == "--row" || s == "--seed-of" || s == "--budget" || s == "--to" || s == "--depth" || s == "--into" || s == "--pixels" || s == "--frames" || s == "--stride" || s == "--measured" || s == "--cut" || s == "--engine" || s == "--path" || s == "--allow" || s == "--deny" || s == "--from" || s == "--example" || s == "--name" || s == "--title" || s == "--where" || s == "--gen" || s == "--thumbnail" || s == "--watch" || s == "--every") && i + 1 < argc) a.opts[s.substr(2)] = argv[++i];
    else if (s == "--art" && std::strcmp(argv[1], "parts") == 0 && i + 1 < argc) a.opts["art"] = argv[++i];
    else if ((s == "--family" || s == "--version") && std::strcmp(argv[1], "ui") == 0 && i + 1 < argc) a.opts[s.substr(2)] = argv[++i];
    else if (s == "--seed" && std::strcmp(argv[1], "parts") != 0 && std::strcmp(argv[1], "see") != 0 && std::strcmp(argv[1], "try") != 0 && i + 1 < argc) a.opts["seed"] = argv[++i];
    else if (s.rfind("--", 0) == 0 && (std::strcmp(argv[1], "parts") == 0 || std::strcmp(argv[1], "see") == 0 || std::strcmp(argv[1], "diff") == 0 || std::strcmp(argv[1], "try") == 0) && i + 1 < argc) { a.named.emplace_back(s.substr(2), argv[i + 1]); i += 1; }
    else if (s.rfind("-", 0) == 0) a.bad = s;
    else a.plain.push_back(s);
  }
  return a;
}

std::string diagnostic_json(const Diagnostic& d, const std::string& file, const char* severity) {
  const CatalogEntry& c = catalog_entry(d.code);
  std::string out = "{\"code\":" + json_string(c.name) + ",\"severity\":" + json_string(severity) + ",\"file\":" + json_string(file);
  out += ",\"span\":{\"line\":" + std::to_string(d.span.line) + ",\"col\":" + std::to_string(d.span.col) + ",\"endLine\":" + std::to_string(d.span.end_line) +
         ",\"endCol\":" + std::to_string(d.span.end_col) + "}";
  out += ",\"title\":" + json_string(c.title) + ",\"message\":" + json_string(d.message) + ",\"why\":" + json_string(c.why) + ",\"fix\":" + json_string(c.fix);
  out += std::string(",\"safe\":") + (c.safe ? "true" : "false") + "}";
  return out;
}

void print_diagnostic(const Diagnostic& d, const std::string& file) {
  const CatalogEntry& c = catalog_entry(d.code);
  std::printf("%s:%d:%d: %s: %s\n  why: %s\n  fix: %s\n", file.c_str(), d.span.line, d.span.col, c.name, d.message.c_str(), c.why, c.fix);
}

std::string notices_json(bool after) {
  std::string out;
  for (const Notice& n : notices()) out += (after || !out.empty() ? ",\n" : "\n") + diagnostic_json(n.d, n.file, "notice");
  return out;
}

void print_notices() {
  for (const Notice& n : notices()) {
    std::printf("%s:%d:%d: notice: %s: %s\n  fix: %s\n", n.file.c_str(), n.d.span.line, n.d.span.col, catalog_entry(n.d.code).name, n.d.message.c_str(), catalog_entry(n.d.code).fix);
  }
}

std::string with_notices(const std::string& answer) {
  if (notices().empty() || answer.empty() || answer.back() != '}') return answer;
  return answer.substr(0, answer.size() - 1) + ",\"diagnostics\":[" + notices_json(false) + "]}";
}

int report(const std::vector<std::pair<Diagnostic, std::string>>& items, bool json, const char* severity, bool ok) {
  if (json) {
    std::string out = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"diagnostics\":[";
    for (size_t i = 0; i < items.size(); i += 1) out += (i > 0 ? ",\n" : "\n") + diagnostic_json(items[i].first, items[i].second, severity);
    out += notices_json(!items.empty()) + "]}\n";
    std::fputs(out.c_str(), stdout);
  } else {
    for (const auto& item : items) print_diagnostic(item.first, item.second);
    print_notices();
    if (items.empty() && ok) std::puts("no problems");
  }
  return ok ? 0 : 1;
}

// One diagnostic with no source position, for problems with the command itself.
int tool_error(Code code, const std::string& where, const std::string& message, bool json) {
  Diagnostics diags;
  diags.add(code, Span{}, message);
  std::vector<std::pair<Diagnostic, std::string>> items;
  for (const Diagnostic& d : diags.all()) items.emplace_back(d, where);
  return report(items, json, "error", false);
}

int usage(const std::string& message, bool json) { return tool_error(Code::MOL0604, "<command line>", message, json); }

std::vector<std::pair<Diagnostic, std::string>> visible(const Project& project, Diagnostics& diags) {
  diags.sort();
  std::vector<std::pair<Diagnostic, std::string>> out;
  for (const Diagnostic& d : diags.all()) {
    size_t file = static_cast<size_t>(d.span.file);
    if (file < project.files.size() && project.files[file].requested) out.emplace_back(d, project.files[file].path);
    if (project.files.empty()) out.emplace_back(d, "<none>");
  }
  return out;
}

// A build stands on every file it loads, so an error in any of them stops it, and says where.
std::vector<std::pair<Diagnostic, std::string>> all_errors(const Project& project, Diagnostics& diags) {
  diags.sort();
  std::vector<std::pair<Diagnostic, std::string>> out;
  for (const Diagnostic& d : diags.all()) {
    size_t file = static_cast<size_t>(d.span.file);
    if (file < project.files.size()) out.emplace_back(d, project.files[file].path);
    if (project.files.empty()) out.emplace_back(d, "<none>");
  }
  return out;
}

Items check_items(const Args& a) {
  std::vector<std::string> paths = a.plain.empty() ? std::vector<std::string>{"."} : a.plain;
  Project project;
  Diagnostics diags;
  set_active_section(a.target);
  if (load_project(paths, project, diags)) check_project(project, diags);
  // An attached source failure belongs to the requested game, even when its actual span is in an imported base.
  const bool attached_failure = std::any_of(diags.all().begin(), diags.all().end(), [](const Diagnostic& d) { return d.code == Code::MOL1602 || d.code == Code::MOL1603; });
  auto items = a.target.empty() && !attached_failure ? visible(project, diags) : all_errors(project, diags);
  // A machine a game has no section for gets nothing of it, and check says so as fit and build do.
  if (const TargetProfile* t = a.target.empty() ? nullptr : target_list().find(a.target); t != nullptr && items.empty() && !project.cut && needs_section(*t)) {
    Diagnostic d{Code::MOL0516, Span{}, no_section_message(*t, "")};
    std::string file = paths[0];
    for (const SourceFile& f : project.files) {
      if (f.requested) {
        file = f.path;
        break;
      }
    }
    items.emplace_back(d, file);
  }
  // A machine's cut is lowered as fit and build lower it, so what they'd stop on, check stops on too.
  if (const TargetProfile* t = a.target.empty() ? nullptr : target_list().find(a.target); t != nullptr && items.empty() && project.cut && needs_section(*t)) {
    items = grid_problems(support_grid(paths, {t}, true), false);
    set_active_section(a.target);
  }
  // A cut is only what it becomes, so each target in the source is played through and checked too.
  if (a.target.empty() && items.empty()) {
    // A class section is played through each machine of the class, as their builds take it, so a cut split between a
    // group and a class section checks as `--target` does on each machine.
    std::vector<std::string> plays;
    for (const std::string& target : targets_in(project)) {
      std::string cls = class_of_section(target);
      for (const TargetProfile& t : target_list().targets) {
        if (!cls.empty() && t.cls == cls && std::find(plays.begin(), plays.end(), t.id) == plays.end()) plays.push_back(t.id);
      }
      if (cls.empty() && std::find(plays.begin(), plays.end(), target) == plays.end()) plays.push_back(target);
    }
    for (const std::string& target : plays) {
      set_active_section(target);
      Project cut;
      Diagnostics found;
      if (load_project(paths, cut, found)) check_project(cut, found);
      // A group plays many targets, and one line wrong on each is one line wrong.
      for (auto& item : all_errors(cut, found)) {
        auto same = [&](const auto& x) { return x.second == item.second && x.first.code == item.first.code && x.first.message == item.first.message && x.first.span.line == item.first.span.line && x.first.span.col == item.first.span.col; };
        if (std::none_of(items.begin(), items.end(), same)) items.push_back(item);
      }
    }
    set_active_section("");
  }
  // A game that isn't deterministic and reads `now` or `entropy()`: each machine molten.json ships it on that can't give
  // them is checked as its build would be, for those codes alone. Sections that cut the rule for a machine count there.
  if (a.target.empty() && items.empty() && !project.live_reads.empty()) {
    ProjectFile layout = find_project_file(paths[0]);
    std::set<std::string> seen;
    for (const ProjectTarget& want : layout.targets) {
      for (const TargetProfile* t : machines_named(want.name)) {
        if (!seen.insert(t->id).second) continue;
        Determinism d = determinism_for(layout, t);
        if (!d.value && d.clock && d.entropy) continue;
        set_active_section(t->id);
        Project cut;
        Diagnostics found;
        if (load_project(paths, cut, found)) check_project(cut, found);
        for (auto& item : all_errors(cut, found)) {
          Code c = item.first.code;
          if (c == Code::MOL0405 || c == Code::MOL0406 || c == Code::MOL0430 || c == Code::MOL0523) items.push_back(item);
        }
      }
    }
    set_active_section("");
  }
  // Weights: every core piece happens on each pipeline molten.json enables, and every `need` piece has its part there.
  // With no molten.json, a file's sections name machines without promising them, so only `build` and `fit` for one stop
  // on it. A use of a less essential piece names where that piece is swapped or dropped, on the machines either names.
  bool only_uses = !items.empty() && std::all_of(items.begin(), items.end(), [](const auto& x) { return x.first.code == Code::MOL0526; });
  if (a.target.empty() && (items.empty() || only_uses)) {
    bool from_project = false;
    std::vector<const TargetProfile*> pipes = enabled_pipelines(paths, "", from_project);
    if (!pipes.empty() && (from_project || only_uses)) {
      SupportGrid grid = support_grid(paths, pipes, from_project);
      if (only_uses) name_pipelines(grid, project, items);
      else if (from_project) items = grid_problems(grid, false);
    }
  }
  return items;
}

int run_check(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  Items items = check_items(a);
  return report(items, a.json, "error", items.empty());
}

int run_fmt(const Args& a) {
  if (!a.bad.empty() || a.plain.size() != 1) return usage("fmt takes one file", a.json);
  std::ifstream in(a.plain[0], std::ios::binary);
  Project project;
  SourceFile source;
  source.path = a.plain[0];
  source.requested = true;
  project.files.push_back(source);
  Diagnostics diags;
  if (!in) {
    diags.add(Code::MOL0603, Span{}, "can't open " + a.plain[0]);
    return report(visible(project, diags), a.json, "error", false);
  }
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();
  in.close();
  if (a.numbers) {
    // Keeps the file's layout: this only changes the numbers, and `fmt` alone does the rest.
    Items stop;
    int changes = rewrite_numbers(a.plain[0], &stop);
    std::ifstream again(a.plain[0], std::ios::binary);
    std::stringstream after;
    after << again.rdbuf();
    if (!a.write) std::ofstream(a.plain[0], std::ios::binary) << text;
    // Saying nothing here would read as "nothing to rewrite".
    if (!stop.empty()) return report(stop, a.json, "error", false);
    if (a.check) {
      if (changes != 0) std::printf("%s has numbers to rewrite\n", a.plain[0].c_str());
      return changes != 0 ? 1 : 0;
    }
    if (!a.write) std::fputs(after.str().c_str(), stdout);
    return 0;
  }
  auto module = parse_module(text, 0, diags);
  if (!module) return report(visible(project, diags), a.json, "error", false);
  if (a.sections) rename_sections(text, *module);
  if (a.weights) rewrite_weights(*module);
  std::string out = format_module(*module);
  if (a.check) {
    if (out != text) {
      std::printf("%s isn't formatted\n", a.plain[0].c_str());
      return 1;
    }
    return 0;
  }
  if (a.write) {
    std::ofstream(a.plain[0], std::ios::binary) << out;
    if (out != text) activity_touch(a.plain[0]);
    return 0;
  }
  std::fputs(out.c_str(), stdout);
  return 0;
}

int run_outline(const Args& a) {
  if (!a.bad.empty() || a.plain.empty() || a.plain.size() > 2) return usage("outline takes a name and an optional path", a.json);
  std::string path = a.plain.size() == 2 ? a.plain[1] : ".";
  Project project;
  Diagnostics diags;
  if (!load_project({path}, project, diags)) return report(visible(project, diags), a.json, "error", false);
  check_project(project, diags);  // Fills in inferred types. An outline still works on a file with errors.
  std::string file;
  const Decl* d = find_declaration(project, a.plain[0], file);
  if (d == nullptr) {
    return tool_error(Code::MOL0605, path, "nothing here is named `" + a.plain[0] + "`", a.json);
  }
  std::fputs((a.json ? outline_json(*d, file) : outline_text(*d)).c_str(), stdout);
  return 0;
}

std::string shell_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') out += "'\\''";
    else out += c;
  }
  return out + "'";
}

// Runs emcc from the output folder with relative names, so the wasm holds no absolute path.
int run_emcc(const std::string& emcc, const std::string& dir, const std::string& name, std::string& output) {
  std::string command = "cd " + shell_quote(dir) + " && " + shell_quote(emcc) + " -std=c++20 -O2 -ffp-contract=off -fno-exceptions --no-entry -sSTANDALONE_WASM -sFILESYSTEM=0 -sSTACK_SIZE=1048576 " +
                        shell_quote(name + ".wasm.cpp") + " -o " + shell_quote(name + ".wasm") + " 2>&1";
  FILE* pipe = popen(command.c_str(), "r");
  if (pipe == nullptr) return -1;
  char buffer[512];
  while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
  return pclose(pipe);
}

// SHA-256, for a module's digest: the catalog pins sha256 of a module's bytes.
std::string sha256(const std::string& text) {
  static const uint32_t k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::string m = text;
  uint64_t bits = uint64_t(text.size()) * 8;
  m += static_cast<char>(0x80);
  while (m.size() % 64 != 56) m += static_cast<char>(0);
  for (int i = 7; i >= 0; i -= 1) m += static_cast<char>((bits >> (i * 8)) & 255);
  auto rot = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
  for (size_t at = 0; at < m.size(); at += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; i += 1) {
      const unsigned char* p = reinterpret_cast<const unsigned char*>(m.data()) + at + size_t(i) * 4;
      w[i] = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
    for (int i = 16; i < 64; i += 1) {
      uint32_t s0 = rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t v[8];
    std::copy(h, h + 8, v);
    for (int i = 0; i < 64; i += 1) {
      uint32_t s1 = rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25), ch = (v[4] & v[5]) ^ (~v[4] & v[6]), t1 = v[7] + s1 + ch + k[i] + w[i];
      uint32_t s0 = rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22), maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]), t2 = s0 + maj;
      v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i += 1) h[i] += v[i];
  }
  char out[65];
  for (int i = 0; i < 8; i += 1) std::snprintf(out + i * 8, 9, "%08x", h[i]);
  return out;
}

std::string enum_path(const Project& project, const Type* t) {
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d.get() == t->decl) {
        std::string ns = m->name;
        size_t dot;
        while ((dot = ns.find('.')) != std::string::npos) ns.replace(dot, 1, "::");
        return ns + "::" + t->decl->name;
      }
    }
  }
  return t->decl->name;
}

std::string module_id(const Module& m) {
  std::string id = m.name;
  std::replace(id.begin(), id.end(), '.', '/');
  return id;
}

// One module as the TS catalog sees one: packages/*/keel/link.json, keel-engine-link@1 around keel-engine-module@1.
std::string module_link(const Module& m, const LoweredCpp& lowered, const std::string& header) {
  std::string needs;
  for (const Module* used : lowered.uses) needs += (needs.empty() ? "\n      " : ",\n      ") + json_string(module_id(*used) + "@^0.1");
  std::string provides;
  for (const DeclP& d : m.decls) {
    if (d->kind == DK::Recipe || d->kind == DK::Kind || d->kind == DK::Fn) {
      if (d->stub) continue;
      provides += (provides.empty() ? "\n      " : ",\n      ") + json_string(d->name);
    }
  }
  std::string vectors;
  for (const DeclP& d : m.decls) {
    if (d->kind == DK::Vector) vectors += (vectors.empty() ? "\n      " : ",\n      ") + json_string(d->name);
  }
  std::string out = "{\n  \"schema\": \"keel-engine-link@1\",\n  \"manifest\": {\n    \"schema\": \"keel-engine-module@1\",\n    \"id\": " + json_string(module_id(m)) + ",\n    \"version\": \"0.1.0\",\n    \"kind\": \"runtime\",\n";
  out += "    \"needs\": [" + needs + (needs.empty() ? "" : "\n    ") + "],\n    \"title\": " + json_string("Molten " + m.name) + ",\n    \"description\": \"\",\n    \"provides\": [" + provides + (provides.empty() ? "" : "\n    ") + "],\n    \"compatible\": [],\n    \"phase\": \"runtime\",\n    \"weight\": -1000,\n";
  out += "    \"vectors\": [" + vectors + (vectors.empty() ? "" : "\n    ") + "],\n    \"digest\": " + json_string("sha256:" + sha256(header)) + "\n  },\n  \"imports\": {},\n  \"manifests\": {}\n}\n";
  return out;
}

// What several modules in this build use: one copy each, and the bytes that saved.
std::string shared_report(const Project& project, const std::vector<Module*>& order, const Reached& reached, std::map<Module*, LoweredCpp>& lowered) {
  (void)project;
  (void)reached;
  std::string out = "{\n  \"schema\": \"molten-shared@1\",\n  \"shared\": [";
  bool first = true;
  uint64_t saved = 0;
  for (Module* m : order) {
    int users = 0;
    for (Module* other : order) {
      if (other != m && std::find(lowered[other].uses.begin(), lowered[other].uses.end(), m) != lowered[other].uses.end()) users += 1;
    }
    if (users < 2) continue;
    uint64_t bytes = lowered[m].header.size();
    saved += bytes * uint64_t(users - 1);
    out += std::string(first ? "\n" : ",\n") + "    {\"module\": " + json_string(m->name) + ", \"users\": " + std::to_string(users) + ", \"bytes\": " + std::to_string(bytes) + ", \"saved\": " + std::to_string(bytes * uint64_t(users - 1)) + "}";
    first = false;
  }
  return out + (first ? "" : "\n  ") + "],\n  \"saved\": " + std::to_string(saved) + "\n}\n";
}

// The entry module, then every real module it reaches: through what it includes, through a kind that a path
// joined to its recipe, and through a state that a send names. Neither of those last two is included from here.
void lower_all(Project& project, const Reached& reached, std::vector<Module*>& order, std::map<Module*, LoweredCpp>& lowered) {
  for (size_t i = 0; i < order.size(); i += 1) {
    lowered[order[i]] = lower_cpp(project, *order[i], reached);
    for (Module* used : lowered[order[i]].uses) {
      if (std::find(order.begin(), order.end(), used) == order.end()) order.push_back(used);
    }
    if (i + 1 != order.size()) continue;
    for (auto& m : project.modules) {
      for (DeclP& d : m->decls) {
        if ((d->kind == DK::Kind || d->kind == DK::State) && reached.keep.count(d.get()) != 0 && std::find(order.begin(), order.end(), m.get()) == order.end()) order.push_back(m.get());
      }
    }
  }
}

// `build --target cpp --play`: the game as the desktop host compiles it for Play, run layer and all, with its tunables open to
// `v`: molten_tune.hpp, molten_tune_link.hpp, and tunables.json beside them.
int run_build_play(const Args& a) {
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  Slice slice;
  slice.exts = a.exts;
  std::map<std::string, std::string> files;
  int code = slice_files(a.plain[0], a.json, slice, false, true, files);
  if (code != -1) return code;
  std::error_code ec;
  std::filesystem::create_directories(a.out, ec);
  std::filesystem::path dir(a.out);
  for (const auto& [name, text] : files) std::ofstream(dir / name, std::ios::binary) << text;
  // Its editor extensions (M19), only with --ext: without, the play build is what it was.
  std::filesystem::remove(dir / "extensions.json", ec);
  if (!slice.extensions.empty()) std::ofstream(dir / "extensions.json", std::ios::binary) << slice.extensions;
  std::ofstream(dir / "tunables.json", std::ios::binary) << slice.tunables;
  std::ofstream(dir / "views.json", std::ios::binary) << slice.views;
  std::filesystem::remove(dir / "cameras.json", ec);
  if (!slice.cameras.empty()) std::ofstream(dir / "cameras.json", std::ios::binary) << slice.cameras;
  // What it starts from: a replay's inputs at frame 0, played in at tick 0 as the desktop host does.
  const std::string start = start_json(a.plain[0]);
  std::filesystem::remove(dir / "start.json", ec);
  if (!start.empty()) std::ofstream(dir / "start.json", std::ios::binary) << start;
  const std::string ext_file = slice.extensions.empty() ? "" : ",\"extensions\":" + json_string((std::filesystem::absolute(dir) / "extensions.json").string());
  if (a.json) std::printf("{\"ok\":true,\"tunables\":%s,\"views\":%s,\"start\":%s%s,\"diagnostics\":[%s]}\n", json_string((std::filesystem::absolute(dir) / "tunables.json").string()).c_str(),
                          json_string((std::filesystem::absolute(dir) / "views.json").string()).c_str(),
                          start.empty() ? "null" : json_string((std::filesystem::absolute(dir) / "start.json").string()).c_str(), ext_file.c_str(), notices_json(false).c_str());
  else print_notices();
  return 0;
}

int run_build(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  // An editor extension (M19) is for the play app the editor drives: never in a shipping build, and only where the host
  // draws its views and runs its commands, the desktop app (and cpp --play, which it compiles).
  if (!a.exts.empty()) {
    if (!a.play) return usage("--ext goes with --play: an editor extension is for the build the editor plays, never a shipping one", a.json);
    const TargetProfile* t = a.target == "cpp" ? nullptr : target_list().find(a.target);
    const Builder* b = t != nullptr ? builder_for(*t, target_list().pack_of(*t)) : nullptr;
    if (a.target != "cpp" && (b == nullptr || b->name.rfind("desktop", 0) != 0)) return usage("--ext builds cpp and the desktop targets: the " + a.target + " play host has no extension layer yet", a.json);
  }
  if (a.play && a.target == "cpp") return run_build_play(a);
  if (a.play && a.target == "wasm") return usage("--play builds cpp, ts, browser and the desktop targets", a.json);
  if (a.target == "ts") return run_build_ts(a);
  if (a.target != "cpp" && a.target != "wasm") {
    const TargetProfile* t = target_list().find(a.target);
    // A play build is what the editor plays inside it: the page, or the desktop app. A cut never takes `v`: its numbers stay folded.
    const Builder* b = t != nullptr ? builder_for(*t, target_list().pack_of(*t)) : nullptr;
    if (a.play && t != nullptr && t->builder != "browser" && (b == nullptr || b->name.rfind("desktop", 0) != 0)) return tool_error(Code::MOL0602, "<command line>", "--play builds what the editor plays: cpp, ts, browser and the desktop targets. " + a.target + " never takes `v`, so build it without --play", a.json);
    return t != nullptr && t->cls == "tiles-16" ? run_build_tiles16(a) : run_build_target(a);
  }
  if (a.plain.size() != 1 || a.out.empty()) return usage("build takes one file and -o DIR", a.json);
  Project project;
  Diagnostics diags;
  if (load_project(a.plain, project, diags)) check_project(project, diags);
  auto items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Module* module = nullptr;
  for (auto& m : project.modules) {
    if (project.files[m->file].requested) module = m.get();
  }

  // The requested module, then every real module it reaches.
  Reached reached = reach_from(project, *module, a.keep_all);
  std::vector<Module*> order = {module};
  std::map<Module*, LoweredCpp> lowered;
  lower_all(project, reached, order, lowered);
  std::vector<std::pair<Diagnostic, std::string>> problems;
  std::vector<std::pair<Diagnostic, std::string>> skipped;
  for (Module* m : order) {
    Diagnostics found;
    for (const LowerProblem& p : lowered[m].problems) found.add(p.code, p.span, p.message);
    for (const Diagnostic& d : found.all()) problems.emplace_back(d, project.files[m->file].path);
    Diagnostics not_lowered;
    for (const NotLowered& n : lowered[m].skipped) not_lowered.add(Code::MOL0601, n.span, n.piece + ": " + n.reason);
    for (const Diagnostic& d : not_lowered.all()) skipped.emplace_back(d, project.files[m->file].path);
  }
  if (!problems.empty()) return report(problems, a.json, "error", false);
  if (!skipped.empty() && !a.partial) return report(skipped, a.json, "error", false);

  std::error_code ec;
  std::filesystem::create_directories(a.out, ec);
  std::filesystem::path dir(a.out);
  std::ofstream(dir / "molten.hpp", std::ios::binary) << kRuntimeHeader;
  // Recipe names are per module, so two can meet in one build. Then their files carry the module too.
  std::map<std::string, int> manifest_users;
  for (Module* m : order) {
    for (const auto& [name, text] : lowered[m].manifests) manifest_users[name] += 1;
  }
  for (Module* m : order) {
    std::string header = lowered[m].header;
    if (!lowered[m].skipped.empty()) {
      std::string note = "// Partial build. These pieces have no C++ yet:\n";
      for (const NotLowered& n : lowered[m].skipped) note += "//   line " + std::to_string(n.span.line) + ", " + n.piece + ": " + n.reason + "\n";
      header.insert(header.find("#pragma once"), note);
    }
    std::ofstream(dir / (m->short_name + ".hpp"), std::ios::binary) << header;
    if (!lowered[m].check.empty()) std::ofstream(dir / (m->short_name + ".check.cpp"), std::ios::binary) << lowered[m].check;
    for (const auto& [name, text] : lowered[m].manifests) std::ofstream(dir / (manifest_users[name] > 1 ? m->short_name + "." + name : name), std::ios::binary) << text;
    std::ofstream(dir / (m->short_name + ".module.json"), std::ios::binary) << module_link(*m, lowered[m], header);
  }
  std::string shared = shared_report(project, order, reached, lowered);
  std::ofstream(dir / "shared.json", std::ios::binary) << shared;
  if (reached.partial.empty() && skipped.empty()) {
    std::string world = world_header(order, lowered);
    if (!world.empty()) std::ofstream(dir / "molten_world.hpp", std::ios::binary) << world;
    if (!world.empty() && on_ui_layer(project)) std::ofstream(dir / "molten_ui.hpp", std::ios::binary) << ui_header(on_ui_kit(project));
  }
  if (a.target == "wasm") {
    LoweredWasm wasm = lower_wasm(project, *module, !lowered[module].check.empty());
    {
      std::ofstream(dir / (module->short_name + ".wasm.cpp"), std::ios::binary) << wasm.exports_cpp;
      std::ofstream(dir / (module->short_name + ".mjs"), std::ios::binary) << wasm.loader;
    }
    std::string output;
    int status = run_emcc(a.emcc, a.out, module->short_name, output);
    if (status != 0) {
      if (output.size() > 2000) output = output.substr(output.size() - 2000);
      return tool_error(Code::MOL0607, "<command line>", a.emcc + " failed: " + output, a.json);
    }
  }
  return report(skipped, a.json, "warning", true);
}

// `build --json` says how long the build took, `"seconds"`, for the shell to show (M19): its answer is caught, and the
// last `{"ok"...}` line gets the time after "ok". The files it writes are untouched.
int run_build_timed(const Args& a) {
  const auto start = std::chrono::steady_clock::now();
  std::fflush(stdout);
  FILE* caught = std::tmpfile();
  const int kept = dup(1);
  if (caught == nullptr || kept < 0) return run_build(a);
  dup2(fileno(caught), 1);
  const int code = run_build(a);
  std::fflush(stdout);
  dup2(kept, 1), close(kept);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::string text;
  std::rewind(caught);
  char buffer[65536];
  for (size_t n; (n = std::fread(buffer, 1, sizeof buffer, caught)) > 0;) text.append(buffer, n);
  std::fclose(caught);
  size_t at = std::string::npos;
  for (size_t i = text.find("{\"ok\":"); i != std::string::npos; i = text.find("{\"ok\":", i + 1)) {
    if (i == 0 || text[i - 1] == '\n') at = i;
  }
  if (at != std::string::npos) {
    const size_t after = text.find_first_of(",}", at + 6);
    char b[64];
    std::snprintf(b, sizeof b, ",\"seconds\":%.1f", seconds);
    if (after != std::string::npos) text.insert(after, b);
  }
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
  return code;
}

int run_melt(const Args& a) {
  if (!a.bad.empty()) return usage("unknown option " + a.bad, a.json);
  if (a.plain.empty() || a.module.empty() || a.out.empty()) return usage("melt reads files, and needs --module and -o", a.json);
  MeltArgs in{a.plain, a.module, a.lang, a.out, a.proved, !a.no_verify, a.include_dirs};
  MeltResult out = melt(in);
  if (!out.error.empty()) return tool_error(out.error_code, "<melt>", out.error, a.json);
  if (a.strict && !out.refused.empty()) {
    Diagnostics diags;
    for (const Diagnostic& d : out.refused) diags.add(d.code, d.span, d.message);
    std::vector<std::pair<Diagnostic, std::string>> items;
    for (const Diagnostic& d : diags.all()) items.emplace_back(d, out.refused_files[&d - diags.all().data()]);
    return report(items, a.json, "error", false);
  }
  if (a.json) std::fputs(out.json.c_str(), stdout);
  else std::puts(out.summary.c_str());
  return 0;
}

Decl* find_recipe(Project& project, const std::string& name, Module*& home) {
  for (auto& m : project.modules) {
    for (DeclP& d : m->decls) {
      if (d->kind == DK::Recipe && d->name == name) {
        home = m.get();
        return d.get();
      }
    }
  }
  return nullptr;
}

// Sizes and digests come from running the recipe, so this builds a small program, runs it and removes it.
// Builds and runs a recipe's parts in a program of their own, and hands back the JSON it prints.
// Given art_file, each part's vertices go there too, each behind its count, in the order of the rows.
int recipe_program(Project& project, Module& home_module, Decl& recipe_decl, const std::vector<std::pair<std::string, std::string>>& named, const std::string& name, const std::string& path, bool json, const std::string& art_file, std::string& output) {
  Module* home = &home_module;
  Decl* recipe = &recipe_decl;
  std::string args;
  for (Param& p : recipe->params) {
    std::string value;
    for (const auto& [arg, given] : named) {
      if (arg == p.name) value = given;
    }
    if (value.empty() && p.fallback) value = format_expr(*p.fallback);
    if (value.empty()) return usage(name + " needs --" + p.name, json);
    if (p.resolved->kind == TK::Enum) value = home->short_name + "_enum_" + value;
    args += (args.empty() ? "" : ", ") + value;
  }
  Reached reached = reach_from(project, *home);
  reached.keep.insert(recipe);
  reached.probe = recipe_probe.on;
  std::vector<Module*> order = {home};
  std::map<Module*, LoweredCpp> lowered;
  for (size_t i = 0; i < order.size(); i += 1) {
    lowered[order[i]] = lower_cpp(project, *order[i], reached);
    for (Module* used : lowered[order[i]].uses) {
      if (std::find(order.begin(), order.end(), used) == order.end()) order.push_back(used);
    }
  }
  std::string ns = home->name;
  size_t dot;
  while ((dot = ns.find('.')) != std::string::npos) ns.replace(dot, 1, "::");
  std::string enums;
  for (Param& p : recipe->params) {
    if (p.resolved->kind != TK::Enum) continue;
    for (const std::string& n : p.resolved->decl->names) enums += "#define " + home->short_name + "_enum_" + n + " " + enum_path(project, p.resolved) + "::" + n + "\n";
  }
  std::string dump;
  dump = "  if (argc > 1) {\n  FILE* art = std::fopen(argv[1], \"wb\");\n  if (art == nullptr) { std::printf(\"can't write %s\\n\", argv[1]); return 1; }\n  for (const auto& p : rows) { uint32_t n = uint32_t(p.art.size()); std::fwrite(&n, 4, 1, art); std::fwrite(p.art.data(), 4, n, art); }\n  bool bad = std::ferror(art) != 0;\n  if (std::fclose(art) != 0 || bad) { std::printf(\"can't write %s\\n\", argv[1]); return 1; }\n  }\n";
  // A sheet takes its palette from the recipe, so colours come out with the art when an identity holds them.
  // The lambda is generic because outside a template `if constexpr` still compiles its other branch.
  std::string colours = "[](const auto& id_) {\n    if constexpr (requires { id_.colours.hull; }) {\n      const mol::Vec3 c_[3] = {id_.colours.hull, id_.colours.trim, id_.colours.glow};\n      std::printf(\",\\\"colours\\\":[\");\n      for (int i = 0; i < 3; i += 1) std::printf(\"%s%.6f,%.6f,%.6f\", i > 0 ? \",\" : \"\", c_[i].x, c_[i].y, c_[i].z);\n      std::printf(\"]\");\n    }\n  }(" + ns + "::" + recipe->name + "_recipe{" + args + "}.identity());\n";
  std::string main_text = "#include <cstdio>\n#include \"" + home->short_name + ".hpp\"\n" + enums + "int main(int argc, char** argv) {\n  auto rows = " + ns + "::" + recipe->name + "_recipe{" + args + "}.parts();\n" + dump + "  std::printf(\"{\\\"recipe\\\":\\\"" + recipe->name + "\\\",\\\"parts\\\":[\");\n  bool first = true;\n";
  main_text += "  for (const auto& p : rows) {\n    std::printf(\"%s\\n{\\\"path\\\":\\\"%s\\\",\\\"kind\\\":\\\"%s\\\",\\\"number\\\":%d,\\\"parent\\\":%d,\\\"size\\\":%llu,\\\"digest\\\":\\\"%016llx\\\",\\\"tags\\\":[\", first ? \"\" : \",\", p.path.c_str(), p.kind.c_str(), p.number, p.parent, (unsigned long long)p.size, (unsigned long long)p.digest);\n";
  main_text += "    first = false;\n    bool one = true;\n    for (const auto& t : p.tags) { std::printf(\"%s\\\"%s\\\"\", one ? \"\" : \",\", t.c_str()); one = false; }\n    std::printf(\"],\\\"values\\\":{\");\n    one = true;\n    for (const auto& v : p.values) { std::printf(\"%s\\\"%s\\\":\\\"%s\\\"\", one ? \"\" : \",\", v.first.c_str(), v.second.c_str()); one = false; }\n    std::printf(\"}}\");\n  }\n  std::printf(\"\\n]\");\n  " + colours + "  std::printf(\"}\\n\");\n}\n";
  // Kept by what it was made from, so looking again costs no compile.
  std::string all = main_text;
  for (Module* m : order) all += lowered[m].header;
  recipe_probe.numbers.clear();
  for (Module* m : order) recipe_probe.numbers.insert(recipe_probe.numbers.end(), lowered[m].numbers.begin(), lowered[m].numbers.end());
  std::error_code ec;
  std::filesystem::path root = std::filesystem::temp_directory_path(ec) / "molten-run";
  std::filesystem::path dir = root / ("parts-" + sha256(all).substr(0, 24));
  std::string exe = (dir / "run").string();
  output.clear();
  if (!std::filesystem::exists(exe, ec)) {
    std::filesystem::path work = root / ("parts." + std::to_string(::getpid()));
    std::filesystem::create_directories(work, ec);
    std::ofstream(work / "molten.hpp", std::ios::binary) << kRuntimeHeader;
    if (recipe_probe.on) std::ofstream(work / "molten_probe.hpp", std::ios::binary) << kProbeHeader;
    for (Module* m : order) std::ofstream(work / (m->short_name + ".hpp"), std::ios::binary) << lowered[m].header;
    std::ofstream(work / "run.cpp", std::ios::binary) << main_text;
    std::string command = "cd " + shell_quote(work.string()) + " && clang++ -std=c++20 -O1 -ffp-contract=off run.cpp -o run 2>&1";
    FILE* pipe = popen(command.c_str(), "r");
    char buffer[4096];
    while (pipe != nullptr && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
    int status = pipe != nullptr ? pclose(pipe) : -1;
    if (status != 0) {
      std::filesystem::remove_all(work, ec);
      return tool_error(Code::MOL0601, path, "parts couldn't build " + name + ": " + output.substr(0, 1500), json);
    }
    std::filesystem::rename(work, dir, ec);
    if (ec) std::filesystem::remove_all(work, ec);
  }
  output.clear();
  recipe_probe.exe = exe;
  FILE* pipe = popen((shell_quote(exe) + (art_file.empty() ? "" : " " + shell_quote(art_file))).c_str(), "r");
  char buffer[4096];
  while (pipe != nullptr && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) output += buffer;
  int status = pipe != nullptr ? pclose(pipe) : -1;
  if (status != 0) return tool_error(Code::MOL0601, path, "parts couldn't run " + name + ": " + output.substr(0, 1500), json);
  return 0;
}

int run_parts(const Args& a) {
  if (!a.bad.empty() || a.plain.empty() || a.plain.size() > 2) return usage("parts takes a recipe, an optional path, --seed N and --art FILE", a.json);
  std::string path = a.plain.size() == 2 ? a.plain[1] : ".";
  Project project;
  Diagnostics diags;
  if (load_project({path}, project, diags)) check_project(project, diags);
  auto items = all_errors(project, diags);
  if (!items.empty()) return report(items, a.json, "error", false);
  Module* home = nullptr;
  Decl* recipe = find_recipe(project, a.plain[0], home);
  if (recipe == nullptr) return tool_error(Code::MOL0605, path, "no recipe is named `" + a.plain[0] + "`", a.json);
  std::string output;
  auto art = a.opts.find("art");
  int code = recipe_program(project, *home, *recipe, a.named, a.plain[0], path, a.json, art == a.opts.end() ? "" : art->second, output);
  if (code != 0) return code;
  std::fputs(output.c_str(), stdout);
  return 0;
}

int run_codes(const Args& a) {
  if (a.json) {
    std::string out = "[";
    bool first = true;
    for (const CatalogEntry& c : catalog()) {
      out += std::string(first ? "\n" : ",\n") + "{\"code\":" + json_string(c.name) + ",\"title\":" + json_string(c.title) + ",\"why\":" + json_string(c.why) +
             ",\"fix\":" + json_string(c.fix) + ",\"safe\":" + (c.safe ? "true" : "false") + (retired(c.code) ? ",\"retired\":true" : "") + "}";
      first = false;
    }
    std::fputs((out + "]\n").c_str(), stdout);
  } else {
    for (const CatalogEntry& c : catalog()) std::printf("%s  %s\n", c.name, c.title);
  }
  return 0;
}

}  // namespace molten

static int molten_main(int argc, char** argv) {
  if (argc < 2 || std::strcmp(argv[1], "help") == 0) {
    std::fputs(kHelp, stdout);
    return argc < 2 ? 1 : 0;
  }
  std::string command = argv[1];
  if (command == "shot" || command == "record") return run_capture(argc, argv);
  Args args = parse_args(argc, argv);
  run_on_ts = args.opt("engine") == "ts";
  if (run_on_ts && command != "replay" && command != "step") return usage("--engine ts runs replay and step: try, why and probes read C++ internals", args.json);
  if (run_on_ts && !args.opt("before").empty()) return usage("--engine ts has no --before: an old build is built as C++", args.json);
  if (command == "check") return run_check(args);
  if (command == "fmt") return run_fmt_paths(args);
  if (command == "outline") return run_outline(args);
  if (command == "lint") return run_lint(args);
  if (command == "lsp") return run_lsp(args);
  if (command == "project") return run_project(args);
  if (command == "new") return run_new(args);
  if (command == "examples") return run_examples(args);
  if (command == "build") return args.json ? run_build_timed(args) : run_build(args);
  if (command == "parts") return run_parts(args);
  if (command == "why") return run_why(args);
  if (command == "try") return run_try(args);
  if (command == "snapshot") return run_snapshot(args);
  if (command == "step") return run_step(args);
  if (command == "replay") return run_replay(args);
  if (command == "test") return run_test(args);
  if (command == "see") return run_see(args);
  if (command == "diff") return run_diff(args);
  if (command == "impact") return run_impact(args);
  if (command == "explain") return run_explain(args);
  if (command == "fit") return run_fit(args);
  if (command == "support") return run_support(args);
  if (command == "places") return run_places(args);
  if (command == "numbers") return run_numbers(args);
  if (command == "targets") return run_targets(args);
  if (command == "art-check") return run_art_check(args);
  if (command == "art") return run_art(args);
  if (command == "tools") return run_tools(args);
  if (command == "play") return run_play(args);
  if (command == "agents") return run_agents(args);
  if (command == "melt") return run_melt(args);
  if (command == "codes") return run_codes(args);
  if (command == "level") return run_level(args);
  if (command == "triggers") return run_triggers(args);
  if (command == "edit") return route_behaviour_edit(args);
  if (command == "behaviours") return run_behaviours(args);
  if (command == "graph") return run_graph(args);
  if (command == "table") return run_table(args);
  if (command == "assets") return run_assets(args);
  if (command == "import") return run_import(args);
  if (command == "ui") return run_ui(args);
  if (command == "ext") return run_ext(args);
  return usage("unknown command " + command, args.json);
}

// Each command that changes files says so in the activity log, the one place the editor follows agents (M14).
int main(int argc, char** argv) {
  if (argc >= 2 && std::strcmp(argv[1], "activity") == 0) return molten::run_activity(argc, argv);
  int code = molten_main(argc, argv);
  molten::activity_after(argc, argv, code);
  return code;
}
