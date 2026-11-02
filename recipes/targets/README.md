# Target profiles

One profile per target, `keel-target@1`. `packages/keel/src/target.ts` and `native/generate/src/target.cpp` read them. Targets inherit from nothing, so a change here reaches one target.

| Field | Meaning |
| --- | --- |
| `id`, `label` | The file's name, and what people read |
| `route` | `onchain` or `offchain`. Only `onchain` may use the on-chain route, and it's the default for `--target` |
| `generate` | `live`, `first_run` or `build`: see "When things generate" in `MOLTEN.md` |
| `forms` | Envelope forms this target runs, in load order. A form not listed is refused at build time |
| `builder` | `onchain`, `document`, `cmake-wasm`, `cmake-native`, `gbdk`, `devkitarm`, `sgdk`, `pvsneslib`, `libdragon`, `psn00bsdk`, `yaul`, `blocksds`, `pspdev`, `libogc`, `libctru`, `ps2sdk`, `kallistios`, `nxdk`, `browser`, `pack`, or `none` where the builder comes later |
| `class` | A row of the class table in `TARGETS.md`: `tiles-8`, `tiles-16`, `early-3d`, `fixed-gpu`, `early-shaders`, `modern-gpu`, `browser`. `compiler/src/targets.cpp` holds the rules |
| `lane` | `open`, `homebrew`, `store` or `licensed`. A licensed target is locked until its private pack is here |
| `toolchain` | `name`, `host` (`here`, `pc`, `pack`), and `probe` and `version` once it's pinned |
| `tester` | `testers/<name>/play.sh` in `compiler/`, or null if none is picked |
| `testerFiles` | Files only the owner can supply, such as a BIOS, under `~/.keel/testers/` or `KEEL_TESTERS_DIR`. `molten targets` says yes or no and nothing else, and they never enter a build, a repo or a report |
| `wordBits` | The word a range is held in, in code. It stands in for the class where the machine differs from it, as a GBA does for 16-bit tiles |
| `tableBits` | The least a table column takes, 8 if it isn't set. It costs bytes and changes no value |
| `proven` | What has passed, in words. Empty until a gate passes |
| `budgets` | What the machine holds: `rom`, `ram`, `tiles`, `sprites`, `palettes`, `lines` |
| `machine` | What the class's runtime needs to know about this machine |
| `pack`, `borrow` | The pack that unlocks it. The target whose build a stand-in `fit` measures on |
| `maxBytes` | The largest build allowed, or `null` |
| `poolBytes` | What the engine's pool may hold. Left out means no fixed limit |
| `limits`, `judgedOn` | What holds a build back, and what it's measured on |
| `prepare` | Lines of `<path> generate: <mode> [pool] [pool: bytes] [texture: exact]` |
| `fix` | Lines of `<path> key: value` or `<path> = name(key: value)` |

`onchain` lists only `js` until Sprint 5 proves a WASM member through the Inline audits.

## `machine`

Words for a class's builder and runtime, all optional. For `tiles-8` through GBDK: `plat` (the `RT_` define), `ext`, `lcc` (port), `link`, `cflags`, `colour` (`rgb555`, `mono`, `sms`, `gg`, `nes`), `flipx` and `flipy` (0 for none), `runs` (load tiles a sheet at a time), `hud` (sprites the runtime keeps), `idle` (the cost report is idle counts, not lines), `costAt` (file offset of the per-frame cost), `gamebss` (an area in cart RAM for `game.c`).
