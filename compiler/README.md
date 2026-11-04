# Molten compiler

C++20 with no third-party dependencies. `docs/MOLTEN.md` in keel-space is the language. `examples/` began as the M0 files and now carries what M2 changed.

```bash
compiler/build.sh                 # or: cmake -S compiler -B compiler/build/cmake && cmake --build compiler/build/cmake
node compiler/test/run.mjs        # every test, including the evidence run
node compiler/test/mutants.mjs    # proves each test fails when what it guards is broken
```

```bash
molten check PATH... [--json]
molten fmt FILE [--write | --check] [--numbers] [--weights]
molten numbers ENTRY [--target T] [--json]
molten outline NAME [PATH] [--json]
molten build --target cpp|wasm FILE -o DIR [--partial] [--keep-all] [--emcc PATH] [--json]
molten parts RECIPE [PATH] --seed N [--ARG VALUE] [--art FILE] [--json]
molten why PATH [FILE] [--replay F --frame N --row N] [--json]
molten snapshot [ENTRY | --replay F] [PATH] [--frame N] [--json]
molten step [ENTRY | --replay F] [--ticks N] [--seed N] [--set NAME=VALUE] [--input JSON] [--save F] [--json]
molten replay FILE [--mark-fail] [--update] [--json]
molten test ENTRY [--json]
molten see PATH [FILE] [--replay F] [--row N] [--frame N] [--view V] [-o PNG] [--json]
molten diff [PATH] [FILE] --before OLD [--replay F] [--json]
molten impact PATH [FILE] [--json]
molten explain PATH [FILE] | CODE | FILE.hpp:LINE [--json]
molten fit ENTRY --target T [--budget BYTES] [--json]
molten support ENTRY [--target T] [--json]
molten project set [PATH] FIELD VALUE [--target T] [--json]
molten project unset [PATH] FIELD [--target T] [--json]
molten agents [-o FILE] [--check FILE]
molten melt FILE... --module NAME -o DIR [--lang cpp|ts] [--proved FILE] [--strict] [--json]
molten activity [--follow] [--since T] [--project P] [--agent A] [--json]
molten activity post KIND TEXT [--files F...] [--project P] [--json]
molten activity note TO TEXT [--json]
molten codes [--json]
molten level check LEVEL [--entry E] [--json]
molten level edit LEVEL OP|@FILE|- [--entry E] [--json]
molten level palette [--entry E] [--json]
molten level upgrade [LEVEL] [--gen ID] [--entry E] [--json]
molten triggers [ENTRY] [--json]
molten edit ENTRY OP|@FILE|- [--json]
molten graph [ENTRY] [--json]
```

A game starts on a map with a `level "NAME.level.json"` line, beside its module: `examples/skirmish` is one. The file is `molten-level@1`, written in one canonical form, one entry to a line and each list in a stable order (biomes, teams and players by id, things by kind then key, generators by id, regions and layers by name, chunks by row then column), so the same level is always the same bytes and diffs stay small. It holds players, teams and start spots; placed things (`{"kind","key","owner","at","fields"}`, a row of a game kind with a key, spawned at tick 0 in that order, before `event begin`, `at` going to `in x`/`in y` or `in start_x`/`in start_y` and `owner` to `in owner`); placed generators (`{"id","gen","version","seed","params","at"|"region","density"}`, never baked, pinned to the version they were placed with); regions (`rect` or `polygon`, with an optional `biome` override); the biome table; and terrain, a generator with painted layers in 32x32 chunks. A chunk is its own file, `NAME.chunks/LAYER/CX_CY.hex` (32 lines of 64 hex digits), named in the level by `{"at":[cx,cy],"digest"}`, so a stroke rewrites only the chunks it touches, and a chunk painted back to its layer's fill is removed. `check` reads the level with the game (MOL0801 to MOL0807), and a replay's source digest covers it.

`level edit` applies one op: `place`, `move`, `delete`, `set-field` (a thing's `owner`, `at` or in field; a generator's `seed`, `version`, `density`, `at`, `region` or `params.NAME`), `region` (`rect`, `polygon` or `remove`), `layer` (`fill` or `remove`) and `paint` (`{"op":"paint","layer":"biome","cells":[[x,y,v],...]}`). It answers `{"ok","changed","level","op","inverse","files","diagnostics"}`: the inverse is the op that undoes it, byte for byte. It checks the result first and refuses only a problem the level didn't already have, leaving every file as it was; else it writes the chunks, then the level, each beside its old self and renamed over it. The game is `--entry`, molten.json's entry, or the `.mol` beside the level whose `level` line names it. `level palette` lists what a level can place: the game's kinds with a key, and the generators of the engine's `catalog/catalog.json` (found above the level or entry, or at `KEEL_CATALOG`), each module's `generators.json` (`keel-generators@1`: `name`, `entry`, `category`, `native`, `scatter`, `biomes`, typed `params` with ranges) grouped by biome and category, with keel/biome's biome ids. A generator with no C++ port says `"runs":"browser only"`. A placed generator keeps the version it was saved with. When the catalog's module has moved on, that version stays makeable while the generator's entry in `generators.json` lists it under `"kept"` (`[{"version":"0.1.0"}]`, with its own `"entry"` and `"params"` when they differ from today's): the module still carries the old code under that entry, and the level builds byte for byte as it did. That is MOL0807 as a notice: severity `"notice"` in the diagnostics JSON and `notice:` in text, after any problems, never changing an exit code. A version neither the catalog nor `"kept"` has can't be made, and is MOL0807 as an error. Nothing upgrades on its own: `level upgrade` (the op `{"op":"upgrade","id":ID}`, every generator with no id) moves pins to the catalog's version and answers `{"op":"pin","versions":{ID:OLD}}`, which puts them back. A `--play` build also writes `molten_level_link.hpp`: `keel_level` is what the desktop host calls for `level FILE` on the editor link, and the next `g` plays that level from tick 0, as a `v` does. The TS play build's `level_set(text)` is the same.

A trigger is an `on` with words after its event, in this order: `on EVENT(e) [trigger "NAME"] [folder "FOLDER"] [off] [when CONDITION] { actions }`. The name and folder are for the editor and change nothing that runs; `off` sets the trigger aside (it's kept and formatted, never run); `when` runs the body only while the condition holds. A kind with `x` and `y` also has region events, `on enter(region "gate")` and `on leave(region "gate")`, for the regions of the game's level (MOL0804 names an unknown one). Each region a kind's triggers use becomes a hidden flag and rule: the test is compiled from the region as the level has it, so a play build's `keel_level` and `level_set` refuse a level whose regions moved, and a region change takes a rebuild. One plain-event `on` per event per kind still holds (MOL0202); region triggers can be many.

`triggers` (`molten-triggers@1`) is the palette, read from the game's declarations: `regions`, `events` (the declared ones, then `enter` and `leave`), `owners` (kinds and states with their fields, which are `writable`, and whether they have `regionEvents`), `actions` (`send` and `spawn` for each event and kind, `set`, `end`), `fns`, `syntax`, and every trigger with its `id`, `owner`, `event`, `region`, `name`, `folder`, `on`, `when`, `actions` and `span`. `graph` (`molten-graph@1`) has `nodes` of type `kind`, `state`, `flow` (a screen), `rule`, `on` and `action` (and room for `material`), each with its `span`, and `edges` of type `reads`, `writes` (to the owner, with the `field`), `spawns`, `sends` and `transition` (a write of `VAR = VALUE` to a rule or screen that runs `when VAR == VALUE`). An id is built from names, so it holds across `fmt` and reordering: `Unit`, `Unit.rule.walk`, `Unit.on.hit`, `Unit.on.enter(gate)`, with a trigger's name after it (`Unit.on.enter(gate) "Halve at the gate"`) and `#2` on a repeat.

`edit` applies one op to the source and answers as `level edit` does, `{"ok","changed","file","op","inverse","files","diagnostics"}`: `add-trigger` (`owner`, `event`, `region`, `name`, `folder`, `off`, `when`, `actions`, or the whole `on` as `text`), `remove-trigger`, `set-trigger` (`name`, `folder`, `off`), `add-condition` (anded on), `set-condition`, `remove-condition`, `add-action` and `remove-action` (`action`, `index`), `set-argument` (no `index`: the event's region or binding; with one: an assignment's value or a send's or spawn's `arg`), and `connect` / `disconnect` (`from`, `to`, `type`: `transition` or `spawn`, with `fields`). Ops name what they change by graph id (`trigger`, `node`, `from`, `owner`). The level ops go to the game's level. A file not in `fmt`'s form is refused (MOL0808), so an edit changes only what it says; the result is formatted, checked, and refused when it brings a problem the source didn't have, leaving the file as it was. The inverse restores the bytes.

`parts --art FILE` keeps the art beside the rows. The file is little-endian with no header. It holds one block per row of `parts`, in the same order: rows sort by `number`, and rows with the same number keep the order they were declared in.

| Bytes | Type | Holds |
| --- | --- | --- |
| 4 | `u32` | `count`, the floats in this part |
| `4 * count` | `f32` | the part's art |

A row's `size` is `4 * count`, so each block is `4 + size` bytes. The exception is a part from a file (`"kind":"file"`): its `size` and `digest` describe that file, and its block is `count` 0.

A mesh is 8 floats per vertex, `x, y, z, nx, ny, nz, part, paint`, as unindexed triangles, so `count` is a multiple of 24. `part` is the row's `number`. `paint` means what the recipe says it means: in `examples/ships.mol` it's 0 hull, 1 trim, 2 glass, 3 glow, 4 dark. `--art` writes whatever floats a part returns, and a recipe may return something other than a mesh: the parts in `examples/crate.mol` are 3 floats each.

Files reach each other only through `use`. A build holds only what its entry reaches: its `show` lines, or everything in the file when it has none. `--keep-all` keeps the rest, for a host that calls in by name. Each build writes `<recipe>.parts.json`, `<module>.module.json` (a `keel-engine-link@1`) and `shared.json`. Type, recipe, kind and event names are per module: a file sees its own and those of the modules it uses, and a name in two used modules is MOL0211.

A build with nothing left unlowered also writes `molten_world.hpp`: every table, face and queue, `start`, `step` and `draw`. A tick is: pause check, last tick's sends land in key order, rules in file order, ends and spawns apply, faces are taken. `--target wasm` adds a `show_N` export for each `show` line, whose open arguments are what the JS passes, and the loader hands back the list of parts.

`melt` writes `DIR/NAME.mol`, a `stubs.mol` holding the typed interface of everything wrapped, and `NAME.melt.json`. What converts is only `converted` until `--proved` names it: `test/melt/prove.mjs` swaps each function for compiled Molten in Sprint 2's runner, keeps those its suites pass with and fail on when planted wrong, and that list is `test/melt/proved/`.

A run is a seed and inputs, in a `molten-replay@1` file, so any bug report is a replay. `snapshot`, `step` and `replay` build the slice once with `Reached.tools`, which keeps every field as a column and adds walkers to JSON and to a digest, and play it in a program kept in the system temp folder by what it was made from. A `stub const input.*` is set from the run. Other stubs come from `ENTRY.host.hpp` beside the entry. `protocol/game.ts` is the same `game_snapshot` and `game_step` for the TS engine, and `test/protocol/` plays one slice through both, to the byte.

A game is deterministic unless its molten.json says `"deterministic": false`, and a `targets` entry may say otherwise for what it names. `src/determinism.cpp` works it out per machine: an entry naming the machine beats its class, then its lane, then the project. No machine is always deterministic: on chain is the browser shell, takes false as a browser does, and its runs are then smoke runs too (MOL0522, which once refused that, is retired and keeps its catalog entry). False lets a rule or an on read `now` and `entropy()` (MOL0430 anywhere else: generation stays a function of its key); the maths doesn't change. Only a module that reads them gets `mol_live` in its header, or `live$` in the TS, so a deterministic build is the same bytes as before. A replay of such a game plays and holds its `always` and `see` lines, and is never compared as a proof. A machine whose profile says `clock` or `entropy` false (every C class) is MOL0523, and `check` plays each machine molten.json names that can't take the reads.

Each piece says how true it must stay on each pipeline molten.json enables, as a leading word like `pub`: `core` (0), `faithful` (1), `close` (2), `loose` (3) or `extra` (4), and `need`, as in `close var score: i64 = 0` or `core need fn shadow(m: Mesh)`. A block, `extra { ... }`, sets it for its members, a member takes its parent's, and a piece with none takes molten.json's `"weight"` (or a targets entry's, resolved like `"deterministic"`), which is `core` unless it says. That holds for a kind, a screen and a section's `whole` cut too: MOL0501, which made a kind say its tier, is retired, and its entry stays in the catalog marked so. The words are keywords only there, so a value may still be called `close`. The old `tier core|feature|detail` is `core`, `faithful` and `extra`, lowers the same, and `fmt --weights` rewrites it. `src/weights.cpp` resolves each piece on each pipeline as exact, hybrid, custom, dropped or failed: `molten support` prints that grid (`molten-support@1`), and `check`, `build` and `fit` stop on a core piece a pipeline can't take (MOL0524) or a `need` piece with no part (MOL0525). A piece may read only what is as essential (MOL0526), a stand-in keeps its piece's shape (MOL0527), and lint flags a part for a pipeline that already runs the shared piece (MOL0732). `test/weights/m8` is the prototype: one game for desktop, web and Game Boy Color.

`molten project set` and `unset` are the one writer for molten.json, so an agent and the editor change it the same way. `src/project_set.cpp` has a line per field it writes, `deterministic` (true or false) and `weight` (a level word), and the text is changed only where the value is: spacing, key order, one-line entries and the trailing newline stay, a new key goes beside the others set this way or after `"entry"` (at the end of a target's entry), and a set then an unset gives back the same bytes. `--target T` sets it on the `targets` entry named T, which must be there (MOL0731): a bare `"gbc"` becomes `{ "target": "gbc", "deterministic": false }`, in the shape of a one-line entry beside it, and is `"gbc"` again when its last field goes. The result is read as molten.json before it's written (`set_project_text`) and checked as `molten project` and `molten check` would check it. A problem the file didn't already have refuses it, such as MOL0523 (a machine with no clock or randomness made to read them), MOL0405 or MOL0406 (a game that reads the clock or randomness made deterministic) or MOL0730 (a value the field doesn't take), and the file stays as it was. Otherwise it's written beside it and renamed over it. `--json` is `{"ok","changed","file","field","target","old","new","standing","diagnostics"}`: old and new as JSON values (null for none), `standing` the problems it already had, and `diagnostics` the new ones that refused it.

On a pipeline that builds a cut, the grid lowers it as `fit` and `build` do, so `check`, `check --target T`, `support`, `fit` and `build` stop on the same problems, at the same line and in the same words (art no `fix` bakes, say, is MOL0516 in each). A piece the cut doesn't hold is `dropped` there, never `exact`: a fn nothing its whole pieces reach calls, or a recipe no `fix` bakes. A `need` piece still needs its part. A plain `check` plays a class section through each machine of its class, as `--target` does, so a cut split between a group and a class section checks the same both ways. A class section played alone, as by a replay whose `target` is `early3d`, takes the groups that reach every machine of the class. A kind's `keep` is read for the machine being built, then its class's section (`keep fixedgpu 4`), then the shared cut's name (`keep n64 2`, which sizes every class that shares the n64 cut, as `target n64` did). A name that builds no cut, such as `keep steam 3`, is MOL0504. A cut build takes a replay recorded for its machine, for its class's section, or for another machine of its class, and refuses one of another class (MOL0602). The game and the replay are checked before any toolchain is looked for.

Each `support --json` pipeline has a `group`, naming what decides its build so an editor can merge the columns of machines that come out the same: `{"name": "early3d", "label": "Early 3D", "from": "target early3d"}`. The same source and the same sections give the same build within a class. So `name` is the class's section name (or the class id, such as `modern-gpu`, for a class with no cut), with the class's `label`, when the machine takes no section of its own and every other machine of its class here, apart from those with their own section, takes the same `sections`. Otherwise `name` is the machine's id, with the machine's label. `from` is the strongest section its build took, written `target ...`, or `the shared game` when none did. A game that doesn't compile has no grid: `support` fails with the diagnostics `check` gives.

`fmt --numbers` rewrites each bare conversion that can lose a value to the word that gives the result it gave before, such as `u8(x)` to `u8(x, wrap)`. `numbers` lists what each fn and value can hold; with `--target`, what holds it there, and what the sums in between cost. The rules are in `test/numbers`: each one is a `.mol` with a `.vec` of answers that every backend runs, `plants.mjs` breaks each one for `mutants.mjs`, and `lock.mjs` ties every line of the Numbers doc to them. `tools/dmath_gen.mjs` writes `src/runtime_dmath.hpp` from `packages/core/src/dmath.ts`.

Agent activity (M14) is one log that agents, molten and a Claude Code hook write to, so the editor can show live what each agent is doing and which files it touches. It's `~/.keel/activity/` (or `KEEL_ACTIVITY_DIR`), one `YYYY-MM-DD.jsonl` file per UTC day, so a reader opens only the days `--since` reaches and `--follow` moves to the next file when the date turns. Each line is `keel-activity@1`:

```json
{"schema":"keel-activity@1","t":"2026-11-03T14:02:11.123Z","agent":{"id":"2514a24e-…","name":"claude-2514a24e","provider":"claude-code"},"parent":null,"project":"/abs/game","cwd":"/abs/worktree","branch":"sprint/x","kind":"edit","files":["src/a.mol"],"text":"fmt --write: 1 file"}
```

`kind` is `start`, `step`, `edit`, `run`, `result`, `done`, `blocked` or `note`. `project` is the folder holding molten.json, else the repository's top, else cwd. `files` are relative to `cwd` when they're under it. A note adds `"to"`, the agent it's for, and its delivery is a `result` with `"of"`, the note's `t`. `"more"` counts files left out to fit. The agent is `KEEL_AGENT_ID`, `KEEL_AGENT_NAME`, `KEEL_AGENT_PROVIDER` and `KEEL_AGENT_PARENT` when set, else `CLAUDE_CODE_SESSION_ID` (which Claude Code sets in every Bash it runs: the hook's `session_id`, so both name the same agent) as `claude-XXXXXXXX`, provider `claude-code`, else `person`. molten's own lines carry the agent that ran it. Each line is one `write(2)` on an `O_APPEND` descriptor, at most 4096 bytes, so writers in many processes never tear or interleave a line; that's Linux's `PIPE_BUF`, and a note's 500 characters need more than POSIX's 512. A day's file takes no more lines past 16 MiB. That caps a runaway writer, and nothing is deleted, because the log is the person's. Lines hold paths and short text only (200 bytes, a note 500 characters): never a file's contents, a command, or an environment value besides the agent's own identity, and text that looks like a key, token or password is written `[redacted]`. `src/activity.cpp` writes and reads it.

`tools/activity-hook.mjs` is the Claude Code hook. On PostToolUse it adds an `edit` line for Edit, Write and NotebookEdit (`tool_input.file_path`, or `notebook_path`) and a `run` line for Bash with `tool_input.description`, never `command`. Inside a subagent, Claude Code's input carries `agent_id` and `agent_type`: that's the agent, with `session_id` its `parent`. On PostToolUse and UserPromptSubmit it also hands the agent any `note` to its id or name that it hasn't shown, as `hookSpecificOutput.additionalContext`, records each as delivered, and keeps its place in `cursors/AGENT.json`, so each note is shown once. A note is text for the agent to read; the hook runs nothing from it. It is not installed. To turn it on, the owner adds this to `~/.claude/settings.json` (every project) or a project's `.claude/settings.json`, with the path to this checkout:

```json
{
  "hooks": {
    "PostToolUse": [{ "matcher": "*", "hooks": [{ "type": "command", "command": "node /path/to/keel-engine/compiler/tools/activity-hook.mjs" }] }],
    "UserPromptSubmit": [{ "hooks": [{ "type": "command", "command": "node /path/to/keel-engine/compiler/tools/activity-hook.mjs" }] }]
  }
}
```

The matcher is `*` so a note arrives after any tool; only Edit, Write, NotebookEdit and Bash add lines.

`AGENTS.md` is written by `molten agents` from `src/tools_agents.cpp`. Its bad lines are the lines the compiler flags in each code's fixture, and `test/run.mjs` holds them to that.

| To change | Look in |
| --- | --- |
| An error code | `src/catalog.def`, plus its fixtures in `test/fixtures/` |
| Syntax | `src/parse_*.cpp`, `src/format.cpp` |
| Types and names | `src/check_*.cpp` |
| Who can write what | `Checker::assign` in `src/check_stmt.cpp` |
| C++ output | `src/lower_cpp.cpp`, `src/runtime_header.cpp` |
| What a build keeps | `src/reach.cpp` |
| What melt reads | `src/melt.cpp` |
| Run, snapshot, replay | `src/tools.cpp`, `src/run_header.cpp`, `game_header` in `src/lower_cpp.cpp` |
| `"deterministic"`, `now`, `entropy()` | `src/determinism.cpp`, `Checker::live_read` in `src/check_symbols.cpp` |
| Levels, `need`, the support grid | `src/weights.cpp`, the leading words in `Parser::take_mark` in `src/parse_decl.cpp` |
| why, impact, explain, fit | `src/tools_ask.cpp` |
| see, diff | `src/tools_see.cpp` |
| The guide for agents | `src/tools_agents.cpp` |
| Agent activity | `src/activity.cpp`, `tools/activity-hook.mjs` |
| Manifests | `src/main.cpp`, `recipe_manifest` in `src/lower_cpp.cpp` |
| A missing engine name | `examples/stubs.mol` |

A new code needs `CODE.pass.mol` and `CODE.fail.mol`, or folders of those names with a `main.mol` and a `molten.json`; `CODE.name.fail.mol` or `CODE.name.fail/` adds another way to trip it. A fail fixture starts with `// expect: CODE line N`, and `// run: ...` replaces `check` where the code comes from another command.
