# Target profiles

One profile per target, `keel-target@1`. `packages/keel/src/target.ts` and `native/generate/src/target.cpp` read them. A change here reaches one target, and the scopes its facts put it in.

| Field | Meaning |
| --- | --- |
| `id`, `label` | The file's name, and what people read |
| `route` | `onchain` or `offchain`. Only `onchain` may use the on-chain route, and it's the default for `--target` |
| `generate` | `live`, `first_run` or `build`: see "When things generate" in `MOLTEN.md` |
| `forms` | Envelope forms this target runs, in load order. A form not listed is refused at build time |
| `builder` | `onchain`, `document`, `cmake-wasm`, `cmake-native`, `gbdk`, `devkitarm`, `sgdk`, `pvsneslib`, `libdragon`, `psn00bsdk`, `yaul`, `blocksds`, `pspdev`, `libogc`, `libctru`, `ps2sdk`, `kallistios`, `nxdk`, `browser`, `pack`, or `none` where the builder comes later |
| `class` | A row of the class table in `TARGETS.md`: `tiles-8`, `tiles-16`, `early-3d`, `fixed-gpu`, `early-shaders`, `modern-gpu`, `browser`. `compiler/src/targets.cpp` holds the rules |
| `facts` | The hardware a scope reads: `width`, `height` (what the build draws; `any` for modern and web, `none` for a server), `bits` (the CPU's word), `cpu`, `fpu`, `draws` (`tiles`, `polygons`, `gpu-fixed`, `gpu-shaders`, `gpu-modern`, `none`), `depth` (colour bits a pixel), `colours` (on screen at once, or `any`), `handheld`, `clock` and `entropy` (its runtime gives a game that isn't deterministic `now` and `entropy()`: the C++ and browser hosts do, no C class does yet), `deterministic_only` (it proves a run by playing it again, as a KEEL Inline work on chain is, so molten.json's `"deterministic": false` never reaches it), and `source`, where each comes from. `target where bits <= 8`, `target where not clock` and the groups `3d`, `2d`, `retro` and `handheld` read them |
| `lane` | `open`, `homebrew`, `store` or `licensed`. A licensed target is locked until its private pack is here |
| `toolchain` | `name`, `host` (`here`, `pc`, `pack`), and `probe` and `version` once it's pinned |
| `tester` | `testers/<name>/play.sh` in `compiler/`, or null if none is picked |
| `tools` | The toolchain, tester and player `molten tools` installs on first use: see below |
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

## `tools`

What installs on first use, into `~/.keel/tools/<id>/<version>`, or `KEEL_TOOLS_DIR`. One folder serves every project and every target that pins the same `id` and `version`, so those pins must match across profiles.

| Field | Meaning |
| --- | --- |
| `id`, `version` | Plain words; the folder it installs to |
| `role` | `toolchain`, which `molten build --target` installs; `tester`, which `test/replay_gate.sh` installs; or `player`, the emulator a person plays the ROM in, which `molten play` and `molten tools install T --role player` install. A player is never needed to build or to pass the gate, so plain `molten tools install T` leaves it, and it doesn't count in a target's `installed` or `downloadBytes` |
| `name` | What people read |
| `host` | `pc` for the PC's WSL distro, `pc-windows` for its Windows side. Elsewhere it's reported, never installed |
| `assets` | Downloads by platform: `darwin-arm64`, `darwin-x64`, `linux-x64`, `linux-arm64`, `windows-x64`, or `unix` for any Mac or Linux. Each has `url` (the upstream release, https only), `sha256`, `bytes`, `unpack` (`tar.gz`, `tar.xz`, `tar`, `zip`, `file`, `appimage`, or `dmg` on a Mac, which copies out each `pick` whole), and `strip`, `into`, `pick` or `as` |
| `build` | A shell line run where it unpacked, before it moves into place. `MOLTEN_TESTERS` is `compiler/testers` |
| `needs` | Commands `build` runs, checked first |
| `check` | A file a whole install has, or one by platform, as `{"darwin-arm64": "SameBoy.app/Contents/MacOS/SameBoy", "windows-x64": "sameboy.exe"}`. A player's is the program to launch: `molten targets --json` and `molten tools list T --json` give it as `exe` once it's installed |
| `live` | A tester's live mode: a program its `build` makes beside `check`, which plays for the editor's viewport. `molten play T ROM --frames FILE` runs it, and `molten targets --json` gives `viewport` true for a target whose tester has one and runs here, and `viewportWhy` for the rest. An install without it is stale |
| `env` | When this is set, as `GBDK_HOME`, that copy is used and nothing installs |
| `from` | Where each pin came from |
| `gap` | Why nothing is pinned yet. A tool with no `assets` must have one |

A download is checked by sha256 before it's unpacked, everything happens in `.partial/`, and only a whole install, with its `.keel-tool.json`, moves into place. `testerFiles` are never in `tools`: a target that needs one stops and names it.
