# Sprint 2 evidence

Code at 296a0c8, gate wiring and docs after it. Companion at its local commit after 5134d54. Logs are in `raw/`.

| Part | Result |
| --- | --- |
| Module digests | 56 of 56 match `sprint-0/module-digests.json` in `catalog.json` |
| modules:check, modules:test | Pass, 56 modules, 227 vectors |
| gate:foundations | Pass |
| Mac arm64, Apple clang 17 | 17,633 of 17,633 |
| Mac WASM, emcc 6.0.5 | 17,633 of 17,633 |
| PC x64, clang 19 | 17,633 of 17,633 |
| PC x64, MSVC 14.29 | 17,633 of 17,633 |
| PC WASM, emcc 3.1.61 | 17,633 of 17,633 |
| TypeScript, Mac | 17,633 of 17,633 |
| TypeScript, PC | 17,202 of 17,202, 3 pinned suites skipped |
| yuna-mbp arm64 with companion | 17,670 of 17,670, private tests 19 of 19 |
