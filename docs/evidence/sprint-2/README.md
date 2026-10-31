# Sprint 2 evidence

Code at 47dda81. Companion at f9b5ee2. Logs are in `raw/`. The first clang attempt in `pc-msvc-wasm.log` fails on a linker flag. `pc-clang.log` is the rerun with `-fuse-ld=link`, and it's the result below.

| Part | Result |
| --- | --- |
| Module digests | `modules:reproduce` passes on the Mac at this commit, and `catalog.json` is unchanged. 56 of 56 matched the Sprint 0 reference on yuna-mbp at d5c608c, with `packages/` unchanged since |
| `index --check` on yuna-mbp | Fails on `keel/render` only: see below |
| modules:check, modules:test | Pass, 56 modules, 227 vectors. modules:test ran on the Mac at d5c608c and on yuna-mbp at this commit |
| gate:foundations, with companion | Pass, on the Mac |
| Companion's native tests | 19 of 19, on the Mac |
| Link check | 9 modules, 0 problems, on the Mac and yuna-mbp |
| Mac arm64, Apple clang 17 | 18,185 of 18,185 |
| Mac WASM, emcc 6.0.5 | 18,185 of 18,185 |
| yuna-mbp arm64, Apple clang 15 | 18,185 of 18,185 |
| PC x64, clang 19 | 18,185 of 18,185 |
| PC x64, MSVC 14.29 | 18,185 of 18,185 |
| PC WASM, emcc 3.1.61 | 18,185 of 18,185 |
| TypeScript, Mac and yuna-mbp | 18,185 of 18,185 |
| TypeScript, PC | 17,563 of 17,563, 6 pinned suites skipped |

On yuna-mbp, `index --check` differs from the catalog in `keel/render`'s `recipeDigest` and `receiptDigest` only. That module is the only engine module selected with gzip-9, and yuna-mbp's zlib is 1.2.12 where the Mac's is 1.3.1. That cause is inferred, not proven. It isn't from this sprint: `packages/` has no diff.
