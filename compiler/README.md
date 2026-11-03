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
molten agents [-o FILE] [--check FILE]
molten melt FILE... --module NAME -o DIR [--lang cpp|ts] [--proved FILE] [--strict] [--json]
molten codes [--json]
```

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

A game is deterministic unless its molten.json says `"deterministic": false`, and a `targets` entry may say otherwise for what it names. `src/determinism.cpp` works it out per machine: an entry naming the machine beats its class, then its lane, then the project, and a profile with `deterministic_only` (on chain) is always true. False lets a rule or an on read `now` and `entropy()` (MOL0430 anywhere else: generation stays a function of its key); the maths doesn't change. Only a module that reads them gets `mol_live` in its header, or `live$` in the TS, so a deterministic build is the same bytes as before. A replay of such a game plays and holds its `always` and `see` lines, and is never compared as a proof. A machine whose profile says `clock` or `entropy` false (every C class) is MOL0523, and `check` plays each machine molten.json names that can't take the reads.

Each piece says how true it must stay on each pipeline molten.json enables, as a leading word like `pub`: `core` (0), `faithful` (1), `close` (2), `loose` (3) or `extra` (4), and `need`, as in `close var score: i64 = 0` or `core need fn shadow(m: Mesh)`. A block, `extra { ... }`, sets it for its members, a member takes its parent's, and a piece with none takes molten.json's `"weight"` (or a targets entry's, resolved like `"deterministic"`), which is `core` unless it says. That holds for a kind, a screen and a section's `whole` cut too: MOL0501, which made a kind say its tier, is retired, and its entry stays in the catalog marked so. The words are keywords only there, so a value may still be called `close`. The old `tier core|feature|detail` is `core`, `faithful` and `extra`, lowers the same, and `fmt --weights` rewrites it. `src/weights.cpp` resolves each piece on each pipeline as exact, hybrid, custom, dropped or failed: `molten support` prints that grid (`molten-support@1`), and `check`, `build` and `fit` stop on a core piece a pipeline can't take (MOL0524) or a `need` piece with no part (MOL0525). A piece may read only what is as essential (MOL0526), a stand-in keeps its piece's shape (MOL0527), and lint flags a part for a pipeline that already runs the shared piece (MOL0732). `test/weights/m8` is the prototype: one game for desktop, web and Game Boy Color.

`fmt --numbers` rewrites each bare conversion that can lose a value to the word that gives the result it gave before, such as `u8(x)` to `u8(x, wrap)`. `numbers` lists what each fn and value can hold; with `--target`, what holds it there, and what the sums in between cost. The rules are in `test/numbers`: each one is a `.mol` with a `.vec` of answers that every backend runs, `plants.mjs` breaks each one for `mutants.mjs`, and `lock.mjs` ties every line of the Numbers doc to them. `tools/dmath_gen.mjs` writes `src/runtime_dmath.hpp` from `packages/core/src/dmath.ts`.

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
| Manifests | `src/main.cpp`, `recipe_manifest` in `src/lower_cpp.cpp` |
| A missing engine name | `examples/stubs.mol` |

A new code needs `CODE.pass.mol` and `CODE.fail.mol`, or folders of those names with a `main.mol` and a `molten.json`; `CODE.name.fail.mol` or `CODE.name.fail/` adds another way to trip it. A fail fixture starts with `// expect: CODE line N`, and `// run: ...` replaces `check` where the code comes from another command.
