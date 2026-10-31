# Molten compiler

C++20 with no third-party dependencies. `docs/MOLTEN.md` in keel-space is the language. `examples/` holds exact copies of the M0 files.

```bash
compiler/build.sh                 # or: cmake -S compiler -B compiler/build/cmake && cmake --build compiler/build/cmake
node compiler/test/run.mjs        # every test, including the evidence run
node compiler/test/mutants.mjs    # proves each test fails when what it guards is broken
```

```bash
molten check PATH... [--json]
molten fmt FILE [--write | --check]
molten outline NAME [PATH] [--json]
molten build --target cpp FILE -o DIR [--partial] [--json]
molten codes [--json]
```

A folder with a `stubs.mol` in it is one project, and its files share names. A lone file stands alone.

| To change | Look in |
| --- | --- |
| An error code | `src/catalog.def`, plus its fixtures in `test/fixtures/` |
| Syntax | `src/parse_*.cpp`, `src/format.cpp` |
| Types and names | `src/check_*.cpp` |
| Who can write what | `Checker::assign` in `src/check_stmt.cpp` |
| C++ output | `src/lower_cpp.cpp`, `src/runtime_header.cpp` |
| A missing engine name | `examples/stubs.mol` |

A new code needs `CODE.pass.mol` and `CODE.fail.mol`. A fail fixture starts with `// expect: CODE line N`, and `// run: ...` replaces `check` where the code comes from another command.
