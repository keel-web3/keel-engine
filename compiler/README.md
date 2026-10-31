# Molten compiler

C++20 with no third-party dependencies. `docs/MOLTEN.md` in keel-space is the language. `examples/` began as the M0 files and now carries what M2 changed.

```bash
compiler/build.sh                 # or: cmake -S compiler -B compiler/build/cmake && cmake --build compiler/build/cmake
node compiler/test/run.mjs        # every test, including the evidence run
node compiler/test/mutants.mjs    # proves each test fails when what it guards is broken
```

```bash
molten check PATH... [--json]
molten fmt FILE [--write | --check]
molten outline NAME [PATH] [--json]
molten build --target cpp|wasm FILE -o DIR [--partial] [--keep-all] [--emcc PATH] [--json]
molten parts RECIPE [PATH] --seed N [--ARG VALUE] [--json]
molten why PATH FILE [--json]
molten melt FILE... --module NAME -o DIR [--lang cpp|ts] [--proved FILE] [--strict] [--json]
molten codes [--json]
```

Files reach each other only through `use`. A build holds only what its entry reaches: its `show` lines, or everything in the file when it has none. `--keep-all` keeps the rest, for a host that calls in by name. Each build writes `<recipe>.parts.json`, `<module>.module.json` (a `keel-engine-link@1`) and `shared.json`. Type, recipe, kind and event names are per module: a file sees its own and those of the modules it uses, and a name in two used modules is MOL0211.

A build with nothing left unlowered also writes `molten_world.hpp`: every table, face and queue, `start`, `step` and `draw`. A tick is: pause check, last tick's sends land in key order, rules in file order, ends and spawns apply, faces are taken. `--target wasm` adds a `show_N` export for each `show` line, whose open arguments are what the JS passes, and the loader hands back the list of parts.

`melt` writes `DIR/NAME.mol`, a `stubs.mol` holding the typed interface of everything wrapped, and `NAME.melt.json`. What converts is only `converted` until `--proved` names it: `test/melt/prove.mjs` swaps each function for compiled Molten in Sprint 2's runner, keeps those its suites pass with and fail on when planted wrong, and that list is `test/melt/proved/`.

| To change | Look in |
| --- | --- |
| An error code | `src/catalog.def`, plus its fixtures in `test/fixtures/` |
| Syntax | `src/parse_*.cpp`, `src/format.cpp` |
| Types and names | `src/check_*.cpp` |
| Who can write what | `Checker::assign` in `src/check_stmt.cpp` |
| C++ output | `src/lower_cpp.cpp`, `src/runtime_header.cpp` |
| What a build keeps | `src/reach.cpp` |
| What melt reads | `src/melt.cpp` |
| Manifests | `src/main.cpp`, `recipe_manifest` in `src/lower_cpp.cpp` |
| A missing engine name | `examples/stubs.mol` |

A new code needs `CODE.pass.mol` and `CODE.fail.mol`. A fail fixture starts with `// expect: CODE line N`, and `// run: ...` replaces `check` where the code comes from another command.
