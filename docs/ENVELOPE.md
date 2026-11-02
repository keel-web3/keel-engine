# Envelopes

One addressed object per module or work. `packages/keel/src/envelope.ts` and `native/generate/src/envelope.cpp` read and write it, and the `envelope` vector suite holds them equal.

## The manifest

`keel-envelope@1`, canonical JSON (sorted keys, no spaces):

| Field | Meaning |
| --- | --- |
| `id`, `version` | What this is |
| `contract` | `exports` and a `vectors` digest. Every part honours this, and it's what makes two forms the same module |
| `parts` | `js`, `wasm`, `native`, `assets`: each a list of `{ name, digest, bytes }`, sorted by name |
| `sources` | Part digest to what built it, for tracing a part to its source |

A form with nothing in it is left out. `native` is one part per target, such as `gbc` or `n64`. A digest is sha256 of the part's bytes, `0x` and lower-case hex.

| Form | Parts | For |
| --- | --- | --- |
| dual | `js` and `wasm` | Engine modules, see `docs/MODULE-TRIAL.md` and `docs/WEB-PARTS.md` |
| js-only | `js` | Every module in catalog @1 |
| wasm-only | `wasm` | Ports |
| asset-only | `assets` | Sealed baked content, generated packs |
| native-only | `native` | Handhelds, consoles |

A dual module's `wasm` part is usually `kernels`, not a whole module. It holds the exports that earned a WASM form, and the rest of the module stays its JavaScript. So its envelope has three parts: `js/main`, the catalog's bytes, `js/wasm-glue`, which joins the two, and `wasm/kernels`. Kernels can't stand alone: an envelope with them and without both js parts is `ENV109`, and stripping to `js` drops the glue. `resolveEnvelopeRun` hands a host all three, each checked, and `startKernels` puts the overrides in place. Only exports the JavaScript already has can change.

A dual or wasm-only work can run from chain under the registered Inline shell today: `docs/WASM-ONCHAIN.md`. The `onchain` target's `forms` stay `js` until the owner decides otherwise.

Load order comes from the target's `forms`: `web` is `wasm` then `js`. Stripping a form for a target keeps the contract. `checkStripped` refuses a strip that changes it.

## The file

`.kenv`: `KENV`, the manifest's length as u32 little-endian, the manifest, then each distinct part's bytes in manifest order. Two parts with one digest are stored once, and two envelopes naming one digest can share a store. Every part is checked on read and on write: a part that doesn't match is `ENV103`, and a file with bytes left over is `ENV105`.

## Catalogs

`catalog/catalog.json` stays `keel-engine-module-catalog@1`, byte for byte, and stays what `plan` publishes. `catalog/catalog-v2.json` is `@2`: every @1 field, plus `envelope` per module. `upgradeCatalog` makes one from the other, so a v1 entry has a js-only envelope through `envelopeOf`, and adds only the kernels listed in `catalog/parts/index.json`, whose bytes sit beside it. `node tools/module-trial.mjs dual --check` rebuilds them and compares. `parseEngineRelease` takes both, and refuses a @2 entry whose envelope names other bytes than its `output`. `resolveEnvelopePart(entry, order, read)` picks a part and checks it before handing it over.

## Generation

Things generate at one of four times: `live`, `on_load`, `first_run` or `build`. All four give the same bits, because each path has one source and a mode only says when it runs.

A cache key is sha256 of the canonical JSON `{ args, engine, path }`, where `path` has its arguments taken out. `engine` is the digest of the engine's own sources, so a new engine misses everything and nothing has to be cleared.

| Store | Where | Note |
| --- | --- | --- |
| `FolderStore` | Native, a folder | One file per key, written to a temp name then moved |
| `indexedDbStore` | Browser | See below |
| `fileStore` | Browser, origin file store | See below |
| `MemoryStore` | Tests | |

A cache entry is `KGC1`, the sha256 of its bytes, then the bytes. A bad entry counts as a miss: it's thrown out and regenerated. A store that throws, is full or doesn't exist is also a miss, so a sandboxed frame or private window generates live and still loads. Storage is only ever a speed-up.

`build` reads `KGPK` packs, shipped as an asset-only envelope. A path the pack doesn't have generates live, so a missing pack makes a build slow rather than broken.

The browser's half is `native/generate/web/keel-loader.mjs`. WebAssembly can't wait on storage without Asyncify, which costs size, so the loader reads storage first and hands what it finds to the engine (`kg_offer`), then runs the job a slice at a time and writes new entries back.

### Which browser store goes first

Measured in headless Chrome on an M4 Max by `tools/test-generate-web.mjs`, two runs while the machine was busy. Milliseconds per entry, write then read:

| Entry size | IndexedDB, run 1 | Origin files, run 1 | IndexedDB, run 2 | Origin files, run 2 |
| --- | --- | --- | --- | --- |
| 4 KB | 0.17, 0.11 | 1.23, 0.43 | 0.27, 0.18 | 5.14, 2.47 |
| 256 KB | 1.66, 0.45 | 1.35, 0.55 | 1.99, 0.65 | 2.56, 0.87 |
| 2 MB | 2.64, 2.11 | 5.44, 1.39 | 3.04, 3.10 | 7.27, 2.71 |

`storage: "best"` is IndexedDB, then origin files. IndexedDB wins clearly on small entries, which is most of what generates, and origin files only win on 2 MB reads. Firefox and WebKit weren't measured.

## Targets

See `recipes/targets/README.md`. `--target` defaults to `onchain`, which changes nothing. An off-chain build goes under `targets/<id>/<name>/` with `target-report.json`: `keel-target-build@1`, `publishable: false`, every file's size raw, gzip and brotli, and a `reaches` scan for wallet, contract and RPC code. The publish commands refuse any target but `onchain` (`TGT303`). Stable error codes are in `native/generate/src/errors.inc` and `packages/keel/src/engine-errors.ts`, and a test holds the two equal.
