# Shared vectors

One set of golden outputs, run by every implementation of the engine. A suite here is what holds the C++ and the WebAssembly to the TypeScript.

```bash
npm run vectors:check    # suites current, and every case passes on TypeScript
npm run native:vectors   # every case on this host's C++
npm run wasm:vectors     # every case on WebAssembly under Node
```

## Format

`keel-vectors@1`. `manifest.json` lists each suite with its file, sha256, case count and `ts`, the host that can check it on TypeScript (`any`, or one host). A runner refuses a file whose sha256 isn't the manifest's.

A suite is text. A `#` line is a comment, and every other line is one case:

```
op input... = output...
```

Tokens are typed, so a case is compared as strings on every host:

| Token | Meaning |
| --- | --- |
| `d:3ff0000000000000` | A double's bits, big-endian. Every NaN is `d:nan` |
| `u:42` | An unsigned integer |
| `s:a%20b` | Percent-encoded UTF-8. Letters, digits and `-_.:` pass through |
| `x:00ff` | Bytes as lower-case hex |

No tolerance exists. A case passes when every output token matches.

## Adding a suite

1. Add the op to an ops file in `tools/` and its twin in `native/keel/test/vectors/`.
2. Add the inputs to `tools/generate.ts`. Outputs come from the op, so a suite can't record what the engine doesn't compute.
3. Run `node vectors/tools/generate.ts` and commit the result. Regenerate only when the engine changed on purpose.

## Suites

| Suite | Holds to |
| --- | --- |
| `dmath-table` | fdlibm's own outputs, from `packages/core/test/dmath-table.txt`, with ECMAScript's `pow` rule applied |
| `dmath-built` | `dmath.ts`, including the functions it builds itself |
| `js-math` | `Math.*` as V8 computes it on Apple silicon |
| `rng` | `core` seeds, rolls and streams |
| `colour` | `oklch` and `rampColours` |
| `codec` | sha256 and `canonicalJson` |
| `mesh` | `lookMesh`, `mergeMeshes`, `worldsBounds` |
| `specimen` | Packing, `readSpecimen` and its refusals, `compileObject` without matter, and one part alone against the whole |
| `specimen-matter` | `compileObject` with emitters and dynamics, and `motionAt`. Pins Apple silicon |
| `looks` | `createLookTable` and `paintRoles` |
| `sprites` | `SCREENS`, `spriteFraming`, `specimenSprite`. Pins Apple silicon |
| `elevation` | Hills in any slice size, shaping, sampling, raycast |
| `generate` | Cache keys, and plants and atlases through `live`, `first_run` and `build` against flora's own ops. Pins Apple silicon |
| `envelope` | `.kenv` files of every form, a refused tampered part, and `.glb` parts against `packages/import` |

`js-math`, `specimen-matter` and `sprites` pin one host on purpose. V8 fuses multiply-adds on arm64 and not on x64, and `keel::jsmath` reproduces the arm64 result everywhere. So it's generated on Apple silicon, and TypeScript on another host reports it as skipped. Every C++ and WebAssembly build still has to pass it.

No suite may carry game data. The `rng` tokens and every other input here are written in `tools/generate.ts`.

## Suites from keel-modules

`tree-growth` and `tree-render` are generated from the public MIT repo keel-modules, which isn't copied here. `keel-modules.json` pins the source files' sha256. Regenerating these two suites is optional: their `.vec` files are committed as generated, and C++ runs them on every host. With the repo found (`KEEL_MODULES_DIR`, or `keel-modules` in any folder above) at the pinned bytes, `generate.ts` and `run.ts` treat them like any suite. Without it, or at other bytes, `generate.ts` says they're kept as committed, not checked, and `run.ts` skips them. `generate.ts --follow` moves the pin to what it finds.
