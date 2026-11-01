# Sprint 2 evidence

Code at cbf532f. Companion at f9b5ee2. Logs are in `raw/`, cut to their result lines where a full build log would be large.

| Part | Result |
| --- | --- |
| gate:foundations, with companion | Pass, on the Mac |
| Companion's native tests | 19 of 19, on the Mac |
| Link check, with a planted bad link | 25 modules, 0 problems, on the Mac and yuna-mbp |
| Mac arm64, Apple clang 17 | 24,498 of 24,498 |
| Mac WASM, emcc | 24,498 of 24,498 |
| yuna-mbp arm64, Apple clang 15 | 24,498 of 24,498 |
| PC x64, clang 19 | 24,498 of 24,498 |
| PC x64, MSVC 14.29 | 24,498 of 24,498 |
| PC WASM, emcc 3.1.61 | 24,498 of 24,498 |
| TypeScript, Mac | 24,498 of 24,498 |
| TypeScript, PC | 17,797 of 17,797, with suites pinned to arm64 Math skipped |
| typecheck, npm test, quality, gates, plugins | Pass, on yuna-mbp |
| modules:reproduce, modules:test | Pass, 56 modules, on the Mac and yuna-mbp |
| modules:check | Pass on the Mac. Fails on yuna-mbp on `keel/render` only |
| SDK and MCP | 3,251 pass, 2 fail, 91 skipped, on yuna-mbp |

The `keel/render` difference and both SDK failures come from zlib: Homebrew Node on yuna-mbp links libz 1.2.12, the Mac's Node bundles 1.3.1, and the builder records gzip sizes and the zlib version in the recipe. It's left unfixed for the owner to decide, because a fix changes digests.
