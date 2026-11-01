# Targets and Blender: editor research
Read on 2026-11-01, checked against `keel-space/docs/MOLTEN.md` and `TARGETS.md`.

- **Marks.** No mark: a source supports it. `[snippet]`: search result only, page not opened. `[memory]`: known from before, not checked today. `[idea]`: my proposal or inference. Proposed Molten syntax isn't in the language yet.
- **Limits.** blender.org docs and developer pages returned 403 to the fetch tool, and I didn't bypass that. The search budget ran out before rebase methods, GPU contexts, extension licences, name lengths and baking, so those are `[memory]`. Blender isn't on this Mac or yuna-mbp, so nothing was measured. Licence notes are engineering reading, not legal advice.

# Topic 1: target pipelines
## How the big engines model a target
| Idea | Unity | Unreal | Godot | KEEL today |
| --- | --- | --- | --- | --- |
| Named setup | Build Profile | Launch and device profiles | Export preset | `target x {}` plus profile JSON |
| Code selection | `#if`, symbols, asmdef | C++ and CVars | Feature tags | `target` cuts, `fix` |
| Asset selection | Per-platform import tabs | Per-platform LOD fields | Filters, tag overrides | `level`, `fix` |
| Quality tiers | Quality levels | Scalability groups | Tag overrides | `core`, `feature`, `detail`, `rank` |
| When it doesn't fit | Nothing stops it | Nothing stops it | Nothing stops it | `core` is a compile error |
| Device ladder | Default per platform | Profile tree with rules | Tags | Named targets, no inheritance |

**Unity.**
- A Build Profile holds its own scenes, added settings sections, additive defines and quality levels. Reset falls back to globals.
- Texture imports have a Default tab and per-platform tabs. Presets have had trouble with them. The tracker suggests an `AssetPostprocessor`.
- A profile can force low texture sizes for quick iteration, in development only.
- Quality is a matrix of levels by platform. Traps exist: the smallest Maximum LOD Level across all levels decides what ships.
- Docs conflict on whether Play mode uses profile overrides.
- Addressables split address from location. Content builds once per platform. A catalog and hash detect changed remote content.

**Unreal.**
- `BuildCookRun` runs build, cook, stage, package, deploy, run. Those six names make a good progress bar.
- Cook by the book makes everything ahead. Cook on the fly serves content from a cook server.
- Device profiles form a tree: base, performance bucket, specific device. Rules pick the lowest match. Settings apply top down.
- CVar precedence has 11 layers, from constructor to live console.
- Per-platform overrides sit on the asset, such as Minimum LOD. A LOD Settings asset shares them.
- Turnkey checks an SDK against what the engine expects, installs it, lists devices and powers them.

**Godot.**
- `export_presets.cfg` is committed. Secrets stay in `.godot/export_credentials.cfg`. CLI export takes a preset name.
- Feature tags cover platform, build type and texture format. A key suffix such as `example.debug` overrides a setting.
- Custom tags are ignored in the editor, and plain `get_setting` ignores overrides. So preview can differ from the build.
- One-click deploy exports, installs and runs in debug: Android, iOS, SSH to desktop, a local web server.
## Retro tools and budget display
**GB Studio** has the best budget display I found.
- A bar under each scene reads `A: 0/20 S: 0/96 T: 0/30`: actors, unique sprite tiles, triggers.
- The S maximum changes with the background's tile use, since they share a pool. It is computed, not constant.
- It warns if over 10 actors could fall in one screen area. It admits they can still vanish at run time. A debugger VRAM panel shows tile use.

- **NESmaker, now Retro Game Forge.** Press says it shows memory use and bank placement, and has a Wi-Fi dev cart. I found no per-scanline view. `[snippet]`
- **NES rules any view must show.** 64 sprites, 8 on a line, OAM order sets priority. Background has a backdrop plus 4 subpalettes of 3 colours, chosen per 16 by 16 area. Sprite 0 hit fires once a frame on opaque overlap.
## Emulator debug views
**Mesen, now MesenCE.**
- Nametable viewer: scroll rectangle, tile and attribute grids, update highlights on changed tiles.
- A selected CHR tile highlights everywhere it appears. CHR view shows banks not currently selected.
- Sprite viewer with screen preview, editable palettes.
- Event viewer plots PPU reads and writes, NMI and IRQ across the frame. Breakpoints add custom marks. It proves updates finish in vblank.
- Labels, watch expressions, step back, Lua, a profiler. Labels import from an assembler.

- **mGBA.** Sprite, tile, map and I/O viewers, Lua, GDB remote. **ares.** The README confirms CLI options, but not systems, a debugger or headless use. TARGETS.md leans on it for six systems, so test that early. `[idea]`
## Embedding emulators
| Core | Licence | How to use it |
| --- | --- | --- |
| SameBoy | Expat (MIT), has a `lib` target | Link in. Best first core. Already the GBC tester |
| TetaNES core | MIT or Apache-2.0, headless, Rust, not 1.0 | NES candidate. Pin power-on RAM. Docs conflict on its default |
| ares | ISC, permissive deps, MPL librashader | Licence allows linking. No library seen. Run as a process |
| mGBA | MPL-2.0 | Process or libretro core. Changed MPL files stay open `[memory]` |
| Mesen2, MesenCE | GPL-3.0 | Separate process, user-installed, optional |
| libretro API | MIT header only | One host, many cores. Each core has its own licence |

- **libretro.** A core is a shared library. The header names `retro_run`, `retro_serialize` and `retro_get_memory_data`. There's no true headless mode, only a hint to skip work. A host that discards output is enough. `[idea]`

**GPL.**
- The FSF says pipes, sockets and arguments normally mean separate programs. A shared address space usually means one. Dynamic linking with shared structures means one. Shared memory with complex data counts like linking.
- `dlopen` of a GPL core makes one program. MIT is GPL-compatible, so that's possible, but the binary then goes out under the GPL. `[idea]`
- That collides with private console packs under NDA. This is the real reason to keep GPL out of the editor. `[idea]`
- Rule: GPL cores are child processes on pipes with plain frames and input, installed separately. `[idea]`
## Showing N targets side by side
No tool I read does this. All of it is `[idea]`.
- **Clock:** panes step by sim tick, never wall clock. One input log, the one the replay gates use, feeds all.
- **Workers:** one process and pinned build per pane. A slow pane skips drawing, never a tick.
- **Start state:** fixed RAM, fixed seed, no real clock, no carried save.
- **Rewind:** each worker saves every K ticks. A scrub restores the nearest save and replays.
- **Proof:** each pane shows a state digest and a frame digest for the tick.
- **Replay groups:** MOLTEN.md says art fixes keep replays matching and movement fixes don't. Group panes by rule digest. Same group: a mismatch is a bug. Other group: labelled "own rules", frames only.
- **Pixels:** integer scale, no shaders by default, so the frame judged is the frame hashed.
- **Pane kinds:** a fast model pane on KEEL's PPU model, and a truth pane on the tester emulator. Gates use truth panes.
## KEEL's design checked
**Where others are better.**
1. **Shared budgets.** GB Studio computes a limit from what else is used. `fit` reports bytes and room.
2. **Run-time truth.** MOLTEN.md lists ROM, RAM, tiles, sprites, colours, cycles. NES failures are per line and per frame: sprites on a scanline, palette area, vblank bytes. `fit` can't see those.
3. **Ladders.** Unreal's tree saves work. "Inherit from nothing" is safer, but a fix for NES, Master System and Game Boy is typed once each.
4. **Setup and deploy.** `molten targets` reports toolchains. It doesn't verify, install, flash or run.
5. **Timing views.** Nothing in KEEL matches Mesen's event viewer.

**KEEL's edge.**
1. `core` can't vanish silently, and `fit` reports what was kept, lowered and dropped. I found no match.
2. One path reaches art, rules, camera and controls, from your module. The others scatter this over tabs and fields.
3. `molten see --target` can use real build output, unlike Godot tags or Unity Play mode.
4. Paths in the debugger. Mesen shows tile `$42`. KEEL can show `boss.core.art.level[tiles]`. Retro tools can't, since they start from bytes. `[idea]`
5. Byte-identical builds and replays make N-way panes possible. Steam to NES on one source is unique to KEEL among those read.

**Gaps.** "Inherit from nothing" and TARGETS.md classes pull apart: say which owns defaults. Two modules can `fix` one path, and MOLTEN.md doesn't say what happens. TARGETS.md says Mesen2 is archived and unused, but MesenCE continues it under nesdev-org with 2.2.x tagged. Check which NES boards GBDK-2020 supports, since the board sets the rules. `[idea]`
## Worked example: a Gradius-like NES shmup
| Real game | Status |
| --- | --- |
| Mapper 3 (CNROM), 2 x 16 KiB PRG, 4 x 8 KiB CHR, vertical mirroring | Data Crystal, Japanese dump |
| CNROM: no PRG banking, no IRQ, one 8 KiB CHR window | NESdev |
| Options cut from 4 to 2, blamed on sprite limits | Reviews `[snippet]` |
| Meter: Speed Up, Missile, Double, Laser, Option, ? | `[snippet]` |
| Bosses on plain backgrounds drawn as background, moved by scroll | Forum claim `[snippet]` |
| Stars mostly tiles, faster ones maybe sprites | Forum guess `[snippet]` |
| Status bar method | **Not confirmed.** No disassembly found |

- **What the board implies.** `[idea]` One CHR window swaps background and sprite patterns together, so four banks suit per-stage art, not layer animation. No IRQ means a split needs sprite 0 and a CPU wait. Sprite 0 hit is seen once a frame. OAM DMA costs 513 CPU cycles a frame.
- **Camera.** There is no camera. Scroll registers and a seam loader replace it. New columns are written off-screen. Colour changes in 16 pixel steps, so seams need care. A boss "moving" is the world scrolling behind a sprite-free scene.
- **Flicker.** Dropped sprites are rotated by shuffling OAM order each frame. Overflow can also break a sprite 0 split, as TMNT shows `[snippet]`, so sprite 0 stays first in OAM.

| Budget | Limit | Proved by |
| --- | --- | --- |
| PRG, CHR | 32 KiB, 8 KiB x 4 banks | `fit` |
| Tiles | 256 per pattern table `[memory]` | `fit` |
| Palettes | BG 4 x 3 + backdrop per 16 x 16, sprites 4 x 3 | `fit` on maps |
| Sprites per screen, per line | 64, 8 | Replay |
| Vblank writes | About 2,273 cycles, less 513 for DMA `[memory]` | Replay |
| Split | One sprite 0 hit, opaque overlap | Replay plus truth pane |

**Line count, assuming 16 pixel wide metasprites.** `[idea]` Ship 2, each option 2, enemy 2. Ship plus two options is 6. An enemy makes 8. One bullet makes 9. Four options reach 10 alone. This fits why the cap fell, though no source states the sum.

```
module my.shmup
use craft.dart
use stage.cavern

part dart.body tag core
part dart.option[each] tag feature else dart.option.ghost
part stage.stars tag detail rank 2
part explosion.frames tag detail rank 1

target nes {
  board: cnrom
  screen {
    hud  rows 216..240 fixed  split: sprite0
    play rows 0..216 scroll: x
  }
  fix game.camera = bg_scroll(speed: 1)
  fix dart.art view: side
  fix dart.option limit: 2
  fix boss.core.art layer: background
  fix stage[each].art.tiles bank: per_stage
  fix game.sprites overflow: cycle(order: shuffle)
}
```

`board`, `screen`, `limit`, `layer` and `overflow` are proposed. `core` holds ship, hit boxes, capsules and meter logic. `feature` holds options and boss detail, which lower by `else`. `detail` holds star sprites and explosion frames, which drop first by `rank`.

What it brings out: `[idea]`
- `fix dart.option limit: 2` changes state, so NES leaves Steam's replay group. The editor must say so when the fix is written.
- `overflow: cycle` is drawing only. Hit tests never read what's drawn, so replays still match.
- A `screen` split should place sprite 0 itself, and `fit` should fail if no opaque HUD pixel exists.
- The meter is HUD tiles. Only changed cells cost vblank writes.

**Editor views.** `[idea]` A budget bar: `CHR 212/256  PRG 28.1/32  S-line 9/8 at tick 8412`. A scanline heat strip by sprite count. A timeline with a jump to the next breach. A Mesen-style event strip: NMI, DMA, writes, sprite 0, end of vblank. Hover a tile or sprite for its part path, tier and other uses. A tag toggle that shows budget change, which needs a fast or incremental `fit`.
## Take / Avoid / KEEL's design change
- **Take:** GB Studio's computed budget bar. Mesen's update highlights, tile uses, event strip, hidden CHR banks. Godot's committed presets and separate secrets. Unreal's pipeline names and Turnkey's verify. A hash-checked catalog for `first_run` content. SameBoy linked in, MesenCE launched as a debugger.
- **Avoid:** Unreal's precedence ladder. Preview that differs from build. Per-asset platform tabs. A static check that claims run-time truth. GPL cores in the editor process. Silent flicker with no report.

**KEEL's design change.** `[idea]`
1. Split budgets into static and replay: `molten fit --target nes --replay run`. Static blocks in `fit`, replay blocks in the gate.
2. Add to profiles: per-line sprites, palette area, vblank cycles, shared pools with computed maximums, split count.
3. Add `board` to targets and `screen` regions to Molten. The split method follows the board: sprite 0 on CNROM, IRQ on MMC3.
4. Allow `target nes, sms, gbc { ... }`. It keeps no inheritance and removes retyping.
5. Make two `fix`es of one path an error.
6. Infer whether each `fix` is `art` or `rule`, and show replay groups from that.
7. Emit a debug sidecar per build: OAM slot, tile, bank and ROM range to part path. Also write Mesen labels.
8. Give `molten see` a tick and pane kind: `--tick 8412 --pane truth`.
9. Grow `molten targets` with `verify`, and add `molten run --target x`.
10. Update TARGETS.md for MesenCE, and record which NES board comes first.

# Topic 2: Blender round trip
## Blender today
- Latest is **5.2 LTS**, released 2026-07-14, fixed until July 2028. 5.2.3 reached PyPI on 2026-10-22. 5.1 came on 2026-03-17, 5.0 on 2025-11-18, 4.5 LTS on 2025-07-15.
- Python is 3.13 since 5.1. `[snippet]`
- Blender's 5.2 page says Geometry Nodes modifier inputs moved from custom keys to RNA properties, so scripts must change. Guides give `modifier.properties.inputs.identifier.value`, and say 5.0 removed the legacy Action API and BGL. `[snippet]`
- So scripts are tied to a version. Target 5.2 LTS first.
- 5.2 adds user online asset libraries and glTF hook errors that halt export. `[snippet]` One vendor blog says 5.1 rewrote the glTF exporter. Unconfirmed.
## Headless and `bpy`
- `blender -b -P script.py` runs with no UI. `--python-exit-code N` makes a script error a real failure. `--factory-startup` skips the user's startup file. `[snippet]`
- `pip install bpy` 5.2.3 needs exactly Python 3.13. Wheels: Windows x64 and ARM64, Linux x64, macOS ARM64, no Intel Mac. GPL-3.0. About 1.2 GB across files.
- `bpy` allows one `.blend` per process, and has no `--threads` equivalent. `[snippet]`
- Many operators need a viewport, which background mode lacks. `[snippet]`
- Cycles renders with no display. EEVEE needs OpenGL, and Xvfb gave trouble, but that evidence is from the 2.8 era. Measure it. `[snippet]`
- Texture bake is `bpy.ops.object.bake`, on Cycles. `[memory]`
## Licence
- Blender binaries are GPL-3.0-or-later. Cycles is Apache-2.0. Your output, including `.blend` files, is yours.
- Blender says its Python API is integral, so published scripts need a GPL-compliant licence. It says scripts can work with proprietary software "under certain conditions", and doesn't name them.
- By the FSF's reading, a separate program using a socket and plain messages is normally a separate work.

| Piece | Licence, `[idea]` | Note |
| --- | --- | --- |
| Editor, `molten`, engine | MIT | Never `import bpy` |
| Add-on and scripts calling `bpy` | GPL-3.0-or-later | Own folder and LICENSE. MIT may be allowed, but GPL ends the argument |
| Wire protocol | Open spec | Plain JSON and file paths |
| Blender | Not shipped | "Your own Blender", as MOLTEN.md says |

Generated `bpy` scripts count as add-on code. Private pack code never enters the add-on. Get a real legal check before an extension ships.
## Live links compared
| Tool | Method | Lesson |
| --- | --- | --- |
| Godot `.blend` import | Calls the user's Blender, exports glTF, normal import | Simplest. Name suffixes such as `-col` carry intent |
| Send to Unreal | One click from an `Export` collection, shared templates | A named collection is a clear contract. Transport not confirmed |
| Unity FBX Exporter | Round trip for Maya and Max | Tracks what returns. No Blender path seen |
| Khronos glTF I/O | Apache-2.0, mirrored into Blender, has hooks | Our importer and exporter |
| Blender Lab MCP | Add-on, TCP, stdio server. Background needs sync replies | Official agent route |
| `blender-mcp` | JSON over TCP on 9876, no auth, runs any Python | Anyone reaching the port runs code. Don't copy it |
## Determinism
**Do same inputs give the same bytes? Unknown, so treat as no.** From the exporter source:
- Roots, children, collection objects and bones are sorted by natural name.
- Geometry Nodes instances and dupli paths follow depsgraph order, unsorted. That's a risk. `[idea]`
- `uuid4` ids don't reach output order. Sets are sorted before use.
- `asset.generator` likely carries a version, so bytes change on upgrade. `[memory]`
- Unknown: float output from evaluated meshes, threading, and vertex order after glTF splits by normal and UV.

- **Renders.** A Cycles report says repeat renders differ slightly, and `-t 1` was identical there. CPU and GPU mixes differ too. `[snippet]`

**So KEEL must not need Blender to be deterministic.** MOLTEN.md already saves results with a digest, and builds use the file. Add: `[idea]`
- Record Blender version, exporter version, script digest, input digest and settings.
- Keep two digests: `bytes` for builds, and `content` over canonical data.
- Canonical form: nodes sorted by part path, sorted JSON keys, no `generator`, floats as exact bits.

- **Spike.** Export one scene twice on two machines, with and without `-t 1`, for meshes, Geometry Nodes, instances and renders. Diff JSON and buffers.
## Part names
- Object name becomes the node name. `gather_node_name_hook` can change it. With no object, the name is `GN Instance`.
- Custom properties reach `extras` when the option is on. Keys starting with `gltf` and a blacklist are skipped. Strings, numbers, lists and JSON-able dicts survive. `set_extras` restores them on import.
- Artists rename, and Blender adds `.001`. `[memory]` Names can't be identity.

**Rule.** `[idea]` Custom property `keel_part` holds the path. On return: a changed name is fine. A duplicate `keel_part` is an error for the artist. A missing part is listed for the user to confirm. A new node stays unlabelled, as MOLTEN.md says. `GN Instance` is rejected until realized.
## Procedural to mesh, LOD, sprites
- **Bake.** Evaluate, realize instances, write a mesh: `evaluated_get`, `to_mesh`. `[memory]` "Rasterize" and "burn" both mean this.
- **LOD.** `derive` stays the default. Decimate suits a hand-made low. `[memory]`
- **Retopo.** QuadriFlow runs headless. `[memory]` Saved level.
- **Texture bake.** Cycles, selected to active, one device, `-t 1`. `[memory]` Saved level.
- **8-view sprites.** A camera ring, Cycles CPU, transparent film, fixed seed, one thread. `derive.sprite` stays the default, since it runs in the engine.
- **Quantise later.** Tiles and palettes run in the engine on saved PNGs, so that step stays exact. `[idea]`
## Embedding Blender
| Option | Verdict |
| --- | --- |
| Side by side, normal window | **Pick.** Full tool, no licence issue |
| Add-on panel showing the KEEL part | **Pick, with the above.** Path, level, budgets, Save to KEEL |
| Editor places the window | Good. `--window-geometry` at launch `[memory]` |
| `bpy` sidecar rendering frames | Preview only, in its own process. Little value |
| Reparent Blender's window | No. Fragile, no support found `[memory]` |
| `import bpy` in the editor | No. GPL, one file per process, huge install |

I found no supported way to embed Blender's UI. The search ran out here, so this is likely, not proven.
## Bringing edits back
**Bridge.** `[idea]` The editor launches the user's Blender. The add-on listens on `127.0.0.1` with a random token in a file. Verbs are an allowlist: `open_part`, `status`, `save_level`, `close`. There's **no run-code verb**. Data travels as files. Agents use the same verbs.

**One trip.** `[idea]`
1. `molten part export ship.hull --level full` writes `hull.base.glb` with `keel_part` extras and a base digest.
2. Blender opens it. The add-on makes a shape key `keel.edit` if topology stays.
3. Save exports `hull.glb`, and sends path, digest and version.
4. The editor canonicalises, shows the diff and runs `fit`. The user approves.
5. The level becomes a `blender` level, recorded in a lock file so source doesn't churn:

```
level full = blender "art/hull.glb" {
  bytes: sha256:..  content: sha256:..  base: sha256:..  recipe: sha256:..
  tool: "blender 5.2.3"
}
```

- **Diff.** Per part: added, removed, vertices, triangles, bounds, materials, largest move. An overlay in the engine, JSON for agents.
- **Re-derive.** A `derive` level records its input digest. A new file makes levels below stale, and they re-run in the engine.
- **Stale.** `base` no longer equals what the recipe makes now. `molten check` flags it. Builds keep the saved file until a person decides.

**Rebase.** `[idea]`, Blender features `[memory]`.

| Situation | Method | Automatic? |
| --- | --- | --- |
| Level came from a script | Re-run it | Yes, on request |
| Same vertex count and order | `new + (edit - base)`, as a shape key or morph target | Yes, with review |
| Topology changed, surface similar | Store surface location plus offset, reproject like Data Transfer or Surface Deform | Proposal only |
| Detail sculpted on | Bake to displacement or normal map on base UVs | Proposal only |
| Pieces added | New `file` part on the regenerated part | Yes, if the mount exists |
| Structure remade | Conflict. Old file stays, artist redoes it | Never |

**Store the edit, not only the result.** When topology holds, save the delta as a morph target. glTF needs matching counts, so only that case works. `[memory]` It's small, diffable, and fits "part changes sit beside the shared copy". A rebased result is a new file that needs approval. Seeds reach a hand edit only through a delta.
## Take / Avoid / KEEL's design change
- **Take:** Godot's "call the user's Blender" and path setting. Send to Unreal's named collection and templates. The add-on plus separate process shape. Exporter hooks and `extras`. 5.2 LTS first.
- **Avoid:** `import bpy` in the editor. A run-Python socket. Names as identity. Assuming re-export gives the same bytes. Silent rebase. Shipping Blender or claiming it's embedded.

**KEEL's design change.** `[idea]`
1. Add `base`, `recipe`, `tool` and `content` digests to `blender` and `agent` levels.
2. Add a canonical form and `molten part diff`.
3. Reserve `keel_part`. MOLTEN.md says named nodes become parts: change to "tagged nodes, falling back to names".
4. Add a `stale` state, reported by `check` and `fit`. Builds keep the file.
5. Add `molten rebase <path>`. It only proposes.
6. Add a delta level: `level full = edit(base: generated, delta: "hull.delta.glb")`.
7. Put the GPL add-on in its own folder or repo, with a written protocol.
8. Run the spike before any promise about re-export.
9. Show which levels are exact (`derive`) and which are captured (`file`, `blender`, `agent`).

# Sources
All read 2026-11-01. "Snippet" means search result only. "Blocked" means the page returned 403.

| URL | Supports |
| --- | --- |
| https://docs.unity3d.com/Manual/build-profiles-reference.html | Defines, quality, texture override (snippet) |
| https://docs.unity.com/en-us/engine/6000.3/manual/building-and-publishing/build-settings/build-profiles-override-settings<br>https://docs.unity.com/en-us/engine/current/manual/programming-environment/script-compilation/conditional-compilation/platform-dependent-compilation<br>https://docs.unity.com/en-us/engine/current/manual/unity-editor/editor-settings-reference/comp-manager-group/class-quality-settings | Profile overrides, `#if`, quality matrix |
| https://docs.unity3d.com/Manual/class-TextureImporter-type-specific.html | Platform override panel (snippet) |
| https://issuetracker.unity3d.com/issues/platform-settings-are-overriden-by-a-different-platform-in-texture-settings-when-applying-a-preset | Preset issue (snippet) |
| https://docs.unity3d.com/Packages/com.unity.addressables@2.3/manual/AddressableAssetsOverview.html | Addressables |
| https://docs.unity3d.com/Packages/com.unity.formats.fbx@3.2/manual/index.html | FBX round trip (snippet) |
| https://dev.epicgames.com/documentation/en-us/unreal-engine/scalability-and-device-profiles-in-lyra-sample-game-for-unreal-engine<br>https://dev.epicgames.com/documentation/en-us/unreal-engine/build-operations-cooking-packaging-deploying-and-running-projects-in-unreal-engine<br>https://dev.epicgames.com/documentation/unreal-engine/automating-platform-and-sdk-management-with-unreal-turnkey<br>https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-per-platform-lods | CVar layers, profiles, pipeline, cook, Turnkey and per-platform LOD (last two snippet) |
| https://docs.godotengine.org/en/stable/tutorials/export/feature_tags.html<br>https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html<br>https://docs.godotengine.org/en/stable/tutorials/export/one-click_deploy.html<br>https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_3d_scenes/available_formats.html<br>https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_3d_scenes/node_type_customization.html | Tags, presets, deploy, `.blend` import, name suffixes |
| https://gbstudio.dev/docs/project-editor/scenes/limits | Counter bar, pools, warning |
| https://www.generationamiga.com/2026/08/11/retrogameforge-kickstarter-hits-e63k-with-new-nes-and-snes-development-tool/ | Retro Game Forge |
| https://www.mesen.ca/docs/debugging/eventviewer.html<br>https://www.mesen.ca/docs/debugging/ppuviewer.html<br>https://mesen.ca/docs/debugging/debugger.html | Event, PPU and debugger views (last snippet) |
| https://github.com/SourMesen/Mesen2 | Archived, GPL-3.0, MesenCE pointer |
| https://github.com/nesdev-org/MesenCE/releases/tag/2.2.0 | Successor releases (snippet) |
| https://github.com/mgba-emu/mgba | MPL-2.0, Lua, GDB |
| https://mgba.io/2017/07/16/mgba-0.6.0/ | Viewers (snippet) |
| https://github.com/ares-emulator/ares<br>https://raw.githubusercontent.com/ares-emulator/ares/master/LICENSE | ISC, CLI, third-party notices |
| https://github.com/LIJI32/SameBoy | Expat, `lib` target |
| https://github.com/lukexor/tetanes | MIT or Apache, headless, RAM state |
| https://raw.githubusercontent.com/libretro/libretro-common/master/include/libretro.h | MIT header, functions, AV hint |
| https://docs.libretro.com/development/libretro-overview/ | API licence |
| https://www.gnu.org/licenses/gpl-faq.html | Aggregation, plug-ins, sockets |
| https://www.nesdev.org/wiki/PPU_OAM<br>https://www.nesdev.org/wiki/Sprite-0_hit<br>https://www.nesdev.org/wiki/PPU_scrolling<br>https://www.nesdev.org/wiki/PPU_attribute_tables | Sprite limits, DMA, hit rules, splits, palette areas |
| https://www.nesdev.org/wiki/CNROM | Board, no IRQ |
| https://nesdev.org/wiki/CHR-ROM | Status bars, TMNT flicker (snippet) |
| https://nesdev.nes.science/f10/t18010.xhtml | Sprite flicker (snippet) |
| https://datacrystal.tcrf.net/wiki/Gradius | Mapper, sizes, mirroring |
| https://www.hardcoregaming101.net/gradius/ | NES port changes (snippet) |
| https://shmups.system11.org/viewtopic.php?p=1211547 | Bosses on background (snippet, blocked) |
| https://www.blender.org/download/releases/<br>https://www.blender.org/download/releases/5-2/<br>https://www.blender.org/about/license/ | Release dates, 5.2 highlights, LTS end, GPL, output |
| https://developer.blender.org/docs/release_notes/5.1/python_api/ | Python 3.13 (snippet) |
| https://app.cinevva.com/guides/blender-5-for-game-artists | 5.0 removals, GN syntax (snippet) |
| https://www.strayspark.studio/blog/blender-5-1-features-game-developers-spring-2026 | 5.1 exporter claim (snippet, vendor) |
| https://docs.blender.org/manual/en/latest/advanced/command_line/arguments.html | CLI flags (snippet, blocked) |
| https://docs.blender.org/api/current/info_advanced_blender_as_bpy.html | `bpy` limits (snippet, blocked) |
| https://pypi.org/project/bpy/ | Version, wheels, licence, size |
| https://github.com/KhronosGroup/glTF-Blender-IO | Repo state, Apache-2.0 |
| https://raw.githubusercontent.com/KhronosGroup/glTF-Blender-IO/main/addons/io_scene_gltf2/blender/exp/tree.py<br>https://raw.githubusercontent.com/KhronosGroup/glTF-Blender-IO/main/addons/io_scene_gltf2/blender/exp/nodes.py<br>https://raw.githubusercontent.com/KhronosGroup/glTF-Blender-IO/main/addons/io_scene_gltf2/blender/com/extras.py | Sorting, uuid4, instances, node names, extras |
| https://projects.blender.org/blender/blender/issues/101726 | Cycles differences (snippet, blocked) |
| https://devtalk.blender.org/t/blender-2-8-unable-to-open-a-display-by-the-rendering-on-the-background-eevee/1436 | EEVEE headless, old (snippet) |
| https://projects.blender.org/lab/blender_mcp/raw/branch/main/readme.md | Official MCP |
| https://github.com/ahujasid/blender-mcp | Community MCP, no auth warning |
| https://github.com/EpicGamesExt/BlenderTools | Send to Unreal repo |
| https://epicgames.github.io/BlenderTools/send2ue/ | `Export` collection, templates |
