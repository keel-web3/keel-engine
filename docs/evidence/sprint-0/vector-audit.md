# Sprint 0 vector audit

Method: every failing vector was run from readable source at the commit that last edited its `test/vectors.mjs`, then at the baseline head (3d09780). A vector counts as stale only if it passed at the old commit, or if the change has a named commit. Tables were compared key by key, and surfaces name by name.

No export was removed from any module.

## Updated (25 expectations in 15 modules, commit 8f4c592)

| Module | Checked from | Surface | Other vectors | Cause |
| --- | --- | --- | --- | --- |
| keel/codec | a5eb8b0 | +37 | tables, schema list | 5 new schemas, the new `grow` kind, retro and ctx codecs (16c8a56, 9a47e65) |
| keel/core | 376a8e0 | +7 | none | New helpers |
| keel/road | 376a8e0 | +1 | none | `pathPolyline` |
| keel/architecture | 376a8e0 | +2 | neon streets | 355e90a: signals 70 to 134, signposts 40 to 8. Lamps, signs, bins and chunks unchanged |
| keel/audio | 8106c04 | +23 | tables | Night song voices and tables added. No older table changed |
| keel/render | f62671f | +1 | none | `linkProgram` |
| keel/particles | 9542115 | +2 | none | New pool exports |
| keel/bake | 376a8e0 | +35 | tables | `WALL_DETAILS` gained `barrier` (e22aba0), plus new tables |
| keel/builder | df831e0 | +8 | tables | Construction constants added. No older table changed |
| keel/controls | a5eb8b0 | +3 | tables | `RACING_THUMBS_CSS` added |
| keel/vehicle | 37ef8a9 | +1 | none | `followPath` |
| keel/lod | a5eb8b0 | +1 | none | `pixelErrorAt` |
| keel/ui | a5eb8b0 | +6 | tables | `driving` widget, 5 paint-only fields, UI_SCREEN v1 to v2 (b1434f0) |
| packs/buildings | 376a8e0 | 0 | tables | `passage`, city@2 to city@3, streets@4 to streets@6, lake 0.35 to 1 (ea6aa29, e22aba0, 36865d8) |
| packs/vehicles | 787d232 | +6 | tables, service list | 4 service vehicles added; the first 5 are unchanged and the pinned cars vector still passes (36865d8) |

The audit proves what changed and which commit changed it. It relies on those commits' stated intent for "this was wanted". Only the first change, 355e90a, was bisected commit by commit; the others were attributed by searching history for the changed value.

## New (6 modules, commit b57cd19)

biome, flora, lit, materials, tiles and tree-mechanics had no `test/vectors.mjs`. Their files are new and capture current output, so they guard against later drift and do not prove today's output correct.

## Not updated (3 expectations in 2 modules)

| Module | Vector | Expected | Actual |
| --- | --- | --- | --- |
| keel/studio | tables and constants | `86e81ea1...` | `aef85d13...` |
| keel/handheld | tables and constants | `b8df2bbf...` | `8d5c5f2b...` |
| keel/handheld | triangle counts | `[7258,18126]` | `[8757,19883]` |

All three already fail at 055b64d, the commit that first added these packages, so they never matched committed source. That commit is their only history for those files. The search for the old state found nothing:

- no copy in any other branch or checkout under `~/dev`
- no older build: the main checkout's `dist/` is from Oct 26 and gives today's values
- no subset of today's exported tables gives either old digest (1,024 subsets for studio, 128 for handheld)
- no session transcript mentions them

The handheld table digest also moved later on purpose (f9f0034, d-pad span 22.4 to 19.8 mm), but that does not explain the mismatch at 055b64d. The old values are likely from unrecorded source before the import. That can't be proved, and nothing shows today's output is right, so these stay failing for the owner to decide.

## x64 check

Every vector was also run from readable source on the Windows PC (x64, Node 24.13.0), against a9668f9. The only mismatches were the 3 above. keel/runtime could not run in that probe, and scene's `angles` vector showed a probe artifact only (NaN against null), so neither result is meaningful. This is not a gate run: it skips the minified bytes.

## Owner decision

On 2026-10-31 the owner chose to accept current output for all three. No cause was found, so this records today's values; it doesn't explain the old ones.

| Module | Vector | New value |
| --- | --- | --- |
| keel/studio | tables and constants | `aef85d131202307d6adcc3a7e88f16c6c6da2e96bf09b9256ca599e7a675b513` |
| keel/handheld | tables and constants | `8d5c5f2bb1856e053d87688b33f0a0117df50716f00bf682c1459ffd776411ee` |
| keel/handheld | triangle counts | `[8757,19883]` |

Both the readable build and the shipped bytes gave these values. `modules:test` then passed 56 of 56 modules and 227 vectors, and `modules:check` passed after reindexing. All 56 output digests still match `module-digests.json`. The catalog changed only in the digests of the two vector files.
