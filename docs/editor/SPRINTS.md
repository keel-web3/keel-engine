# KEEL Editor sprints

Status: proposal for the owner, 2026-11-01. Nothing is built. Design: [DESIGN.md](DESIGN.md). Mockups: [mockups/index.html](mockups/index.html). Sprint numbers use `E` so they don't clash with `ENGINE-CONVERSION-SPRINT.md`.

**Private note.** This plan names private and unreleased code, tagged [private]. Editor code stays private until the owner says otherwise. Weft is the owner's own repo, and this plan only requests changes to it.

## The brief

KEEL needs an editor like Unity and Unreal, built around seeing what agents are doing, live if you want. Most users won't code, so it's click-first with drag flows, and code stays one click away. You can change any output by prompting from that spot.

## Goal

A person with no code can open a running game, click any part, change it by hand or by prompt, watch agents work, check it on every target, and share it with a team.

## Rules for every sprint

1. **Every sprint ends in something a person can use,** with a gate that can fail.
2. **Speed is a gate, not a clean-up.** `editor-perf` runs from E2 on. A sprint fails if any metric in the speed table is more than 10% worse than E2's baseline, or misses the pass line for a metric that sprint owns.
3. **Every action is a command** from E2 on. Panels, the CLI and agents use the same ones.
4. **Tested on a real build.** Gates run on a release build, not a dev server.
5. **Heavy jobs check `uptime`.** Over a load of about 40, use `yuna-mbp`. Refused perf runs aren't passes.
6. **No GitHub Actions.** Gates run locally, on `yuna-mbp` or on the Windows PC.
7. **Commit locally.** Push or publish only with the owner's approval.
8. **Design is reviewed on real screens.** A sprint with UI ends with the owner using it, not reading about it.

## Order

```
E0 decisions, look test
 └─ E1 compiler service
     └─ E2 core and shell
         └─ E3 viewport ── E4 live play ── E5 scene ─┬─ E5T objects and tests
                                                     ├─ E6 flow
                                                     ├─ E7 recipe ── E10 Blender
                                                     ├─ E8 agents ─┬─ E9 targets
                                                     │             ├─ E8X open editor
                                                     │             ├─ E14 memory
                                                     │             └─ E15 safety
                                                     ├─ E11 KEEL UI
                                                     └─ E12 git ── E13 live together
 E16 bridge needs E13, E15 and a terms check
 E17 ship needs all of the above that are in the release
```

After E5, E5T, E6, E7, E11 and E12 can run side by side, and E8 follows E5T if they don't touch the same files. **First usable editor: E5. First version that shows the idea: E8.**

## Speed table

Pass lines fail a sprint. Goals are what we aim for, and the owner decides at E17 if a goal is missed. Figures are from the design doc, for the M3 Pro gate host.

| Metric | Pass line | Goal | Owned from |
| --- | --- | --- | --- |
| Cold start with a project open | 2.5 s | 1.2 s | E2 |
| Idle memory, all processes | 500 MB | 400 MB | E2 |
| 1M-row scroll, frame p99 | 8.33 ms | 8.33 ms | E2 |
| Panel open, p99 | 66 ms | 20 ms p50 | E2 |
| Viewport added lag | 1 frame | 1 frame | E3 |
| Hot reload, one value, p99 | 400 ms | 150 ms p50 | E4 |
| Hot reload, one module, p99 | 1000 ms | 350 ms p50 | E4 |
| Graph 5,000 nodes, pan, frame p99 | 8.33 ms | 8.33 ms | E6 |
| Seed thumbnail, p99 | 130 ms | 40 ms p50 | E7 |
| Sandbox reset, one ship | 100 µs, proposed | 20 µs | E5T |
| Small scenario, whole run | 1 ms, proposed | 100 µs | E5T |
| Live edit, one person to another, p99 | 250 ms, proposed | 100 ms | E13 |

## Sprints

| Sprint | Name | Needs | Size |
| --- | --- | --- | --- |
| E0 | Decisions and the look test | Nothing | M |
| E1 | Compiler service | E0 | M |
| E2 | Core and shell | E1 | L |
| E3 | Viewport | E2 | L |
| E4 | Live play | E3, `sprint/molten-m7` merged [private] | L |
| E5 | Scene and inspector | E4 | L |
| E5T | Objects and test bench | E5 | L |
| E6 | Flow and three doors | E5 | L |
| E7 | Recipe | E5. Agent-made and edited states arrive with E8 and E10 | L |
| E8 | Agents in the editor | E5T | L |
| E8X | Open editor | E8 | L |
| E9 | Targets | E5, E8, `sprint/target-pipeline` merged [private], open target choices settled | L |
| E10 | Blender | E7 | M |
| E11 | KEEL UI | E5 | L |
| E12 | Git | E5 | M |
| E13 | Live together | E5, E12 | L |
| E14 | Memory | E8 | M |
| E15 | Safety | E8 | M |
| E16 | Bridge | E13, E15, terms | M |
| E17 | Ship | The rest | L |

Sizes are guesses: S under a week, M one to two weeks, L two to four, with agents doing most of the building.

### E0. Decisions and the look test

**Status:** done. The owner picked Electron with Weft by feel, over a failed gate 11. See [E0-RESULTS.md](E0-RESULTS.md).

- Get the 12 owner decisions in the design doc, or accept the defaults.
- Build the same inspector, timeline, small dock and virtual tree in Electron with Weft and in Qt, on a stand-in viewport. Weft takes React's place in the spike plan, with `@weft/ui-core` as its look.
- Build a small node graph and virtual list in Weft, so the agent tasks in gates 10 and 11 can run.
- Test a shared texture from a separate viewport process on Mac, Windows and Linux.
- Run the spike's 13 gates from `research/ui-stack.md`.
- Use the owner's Windows PC (`ssh windows`) as the Windows host. Install CMake and clang there, and check Visual Studio's C++ tools first. Linux runs through the fallback path only, and stays provisional until E17.

**Gate:** the owner uses both and picks a shell. Hard gates 3, 4, 5, 9, 10 and 11 pass on Mac and Windows, or the pick changes. Linux results are recorded but don't decide the pick. If Weft fails and Electron passes, React goes on `@weft/ui-core`.

### E1. Compiler service

- Add `molten serve`: a daemon with watch mode.
- Add spans, levels, args and cost per part to `parts`.
- Add edit operations that change source by path, not by text search.
- Expose the same calls through MCP.
- Add `molten lsp` on the daemon: errors with `MOL` codes and fixes, jump to definition, find uses, rename, hover, completion, outline, format on save.

**Gate:** change one value by path and get a formatted, checked file back in under 50 ms, with no change anywhere else in the file. Every field in `parts` has a span. VS Code and one other editor show the same errors from `molten lsp` as `molten check` on every tracked `.mol` file.

### E2. Core and shell

**Status:** done. Core, the CLI, the shell, `editor-perf` and `ref-1m` work on Mac, Windows and Linux, and the baseline is recorded. See [E2-RESULTS.md](E2-RESULTS.md). The views still show sample data, and later sprints replace them. `editor/shell` still leans on `editor/e0` for the viewport, native add-on and cursors, and the folder split gets tidied here. [private]

- C++ Core: commands, undo, op log, caches.
- `keel-editor@1`: JSON-RPC, shared memory ring, Arrow tables.
- `keel` CLI as a thin client.
- `.keel/` project data: labels and saved layouts.
- Electron shell, docking, menus, keyboard map, palette.
- System behaviour from the design doc: real window controls, one action table, one dialog part, per-system shortcuts.
- Build `editor-perf` and the `ref-1m` fixture.
- Editor kit, in Weft or on top of it: compact density, dock, tree, virtual table.
- Custom cursor set for the panels, with the system cursor setting.

**Gate:** open a project and undo 1,000 commands from the UI and CLI with matching state. `editor-perf` runs on `yuna-mbp` and reports a baseline. A 1M-row table holds its frame target. The design doc's system table passes row by row on Mac and Windows, and a Linux build runs with the system's title bar.

### E3. Viewport

**Status:** done. The gate passes on Mac and Windows; the owner checked the Mac cursor at the join on 2026-11-02. Linux runs on a software fallback. See [E3-RESULTS.md](E3-RESULTS.md).

- Viewport process on `keel_gpu`, with the surface path from E0 on Mac and Windows, and Linux behind a fallback.
- Async readback for picking from the part ids in the G-buffer.
- Gizmos and overlays.
- Viewport cursors, set by the OS, matching the panels across the join.
- Bridge Molten output to the renderer.

**Gate:** click any part in a real scene and get its real path within one frame of added lag. Resize, dock and full-screen show no tearing on a recorded run. Cursors stay sharp at every display scale, add no lag over a system cursor, and never flicker when crossing from panel to viewport. It adds no more than one frame over a native window, measured. Mac and Windows must pass. Linux has a working fallback.

### E4. Live play

**Status:** started. The Play button and its target dropdown work. A project's `play.json` names the game, the targets that are on, and the default. Play builds with `molten build --target`, then runs the browser build in its own window and a console ROM in an emulator (SameBoy for Game Boy Color). A target that can't take the game says why. Not yet: playing on this computer in the viewport, a phone, live changes, input recording and scrubbing. The browser build plays with no input for now.

A play button, as in Unity. Press it and the game runs on the chosen target's engine: native C++ on a computer, and for the web WASM from the C++ (recommended) or the JS engine (supported, not recommended). Molten is always the source.

- The button plays on the default target. Its dropdown lists every target pipeline the project has enabled, and you can pick any of them or make one the default.
- Targets: this computer (in the viewport, from the start or a saved moment), an emulator opened for a console target, or a connected phone that gets the build pushed to it. One of each kind here; E9 adds the rest.
- Changes reach the running game with no restart where they can:
  - A number or other data: patched in the running game.
  - One recipe or part: rebuilt and swapped in by key.
  - Code or new fields: rebuilt natively, then back to the same tick by replaying the inputs. If a change can't apply, say exactly why.
- Record inputs as you play, with keyframes, so you can drag back to any moment.
- Logs, frame times and failures come back from every place the game plays.
- A shader edit has a working path to the screen.

**Gate:** in a real rendered scene, press play and it runs in the viewport. The dropdown runs it in an emulator for one console target and on a connected phone. While it runs, change a number and it shows with no restart, within the speed table. Change a rule and add a field: the game comes back at the same tick with the same digest as a fresh run of the changed game. Drag back through a 10-minute run and land on the exact tick. Logs and frame times come back from all three places.

**If it fails:** add sprint E4b before E5: native code swap, shipping a compiler with the editor. The owner decides on the size cost.

### E5. Scene and inspector

- Add `scene`, `place`, `situation`, `from` and scene-level overrides to Molten, as decisions 7 and 8 land.
- Scene tree, inspector, field states, drag to place.
- Situations panel, replay timeline.
- New project: default layout and a small running game, with no game's words built in.
- Your IDE setting and **Open in IDE** at the exact line, on Mac, Windows and Linux.
- VS Code and Cursor extension with **Show in KEEL**. Publishing it to a store needs the owner's approval. [private]

**Gate:** a person with no code builds a small scene by clicking, plays it, and undoes every step. Every field shows where its value came from. Moving one thing changes one line in the file. A coder opens a part in VS Code, saves a change, and sees it in the running game within the speed table. **This is the first usable editor.**

### E5T. Objects and test bench

- Open any recipe, animation or part alone as a live object.
- Animation player, seed change, levels, Make model, and download as GLB or PNG.
- Add `scenario`, `expect` and `sometimes` to Molten, if decision 13 is yes.
- Sandbox runner: sliced builds, memory-copy reset, situation forks, worker batches.
- Tests workspace: ladder, results, picture trail per step, Open in Scene.
- **Make test** and **Expect this** by clicking.
- `impact`-based runs, with results cached by digest.
- First-divergence report across C++, WASM and JS.
- Random play that shrinks to a saved replay.
- Measure the reset and record the result. Try many worlds in one table as a timed experiment.

**Gate:** a person with no code makes a scenario by clicking, watches it fail, and opens the failing step in Scene. One-ship sandboxes reset in under 100 µs and a small scenario finishes in under 1 ms on the M3 Pro, or the owner sets new numbers from the measurements. Changing one rule reruns only tests it can reach. A seeded bug is found by random play and shrunk to under 50 ticks. A downloaded GLB opens in Blender and keeps its recipe path.

### E6. Flow and three doors

- Node graph on a GPU or canvas surface, from flat arrays.
- Live values on wires.
- Code workspace: Monaco on `molten lsp`, with tabs, splits, search across files and diff.
- Shared selection between code, Scene and Flow.
- Safe handling when a file changes during unsaved edits, and a warning when a click touches a file unsaved in an IDE.
- Code node for anything the graph can't show.

**Gate:** round-trip every tracked `.mol` file through Flow (327 today) with no byte changed that wasn't edited. Edit in Click, Flow and Code in turn with no loss. A 5,000-node graph holds its frame target. Typing in the largest tracked `.mol` file holds the frame target. Changing a file from outside during unsaved edits loses nothing, in a scripted test.

### E7. Recipe

- Click into a recipe from any part.
- Three states first: seeded, pinned, saved. Agent-made arrives in E8 and edited in E10.
- Seed grid with fresh thumbnails, and cost for each choice.
- `file` and `derive` as level syntax. `agent` in E8, `blender` in E10.
- `keel_part` extras and digests.
- Full 3D view in Recipe: orbit, views, and Blender or Unity keys.
- Move, rotate, scale, snap, pivot, mirror and duplicate, using E3's gizmos.
- Write each drag to the recipe number or an override, and show which first.
- Pose a paused animation, once Molten's `anim` storage is checked.

**Gate:** find one part of a unit, change it, and either make it a model or keep it generative. Both give the expected digests. Rotate a part with a gizmo: it changes one line, undoes in one step, and gives the same digest when repeated by typing the same numbers. A mirrored pair stays mirrored. A stale saved part is flagged when its recipe changes. Seed thumbnails meet their target.

### E8. Agents in the editor

- Run Claude, Codex and others as their own CLI, under the user's login.
- Prompt from any selection, with its path attached.
- Agent timeline, world marks, before and after, keep or undo.
- Basic broker and permissions.
- A shadow checkpoint before each agent turn.
- `agent` level and the agent-made state.
- Live view of an agent's copy, which is a git worktree until E13.

**Gate:** select a ship, ask for a change, watch it appear live, then keep it or undo it. One undo removes the whole change. Pausing an agent stops it within a second. Two agents never share one worktree. Restoring a shadow checkpoint brings back everything on disk, including what a shell command changed.

### E8X. Open editor

- Publish `keel-editor@1` as a versioned API, with docs.
- Views as data: tables, inspectors and tuning sheets.
- Extensions: manifest, sandboxed panels, new tools and agent tools. Ask before running a project's code.
- Map workspace from `outline` and `impact`, with agent notes.
- Quiet, Ask first and Open modes, enforced by the broker, with suggestion cards.
- Buttons as data, bound to a command, situation, test or prompt.
- Ask an agent to arrange a layout, add a button or make a small UI, shown as a preview first, personal by default.
- A list of everything agents added, and Reset to default.

**Gate:** two games of different kinds run in the same editor, and a search of the editor's code finds neither game's words. An agent writes a working panel through the public API alone. In Quiet mode, a test asks an agent for one small change, and writes outside that change become cards. Asked for a playtest layout and a button, an agent shows a preview, and nothing moves until it's accepted. Undo removes every agent addition, and Reset to default keeps the game. An extension can't reach a key or raise a limit.

### E9. Targets

- Target workspace with lockstep panes and one input log.
- Run scenarios on targets by tier, with budgets as checks, and nightly runs on `yuna-mbp` and the PC.
- All ten Molten changes in the design doc's Targets section, including one joined `fix` and `fit --replay`.
- Add `board`, `screen`, `limit`, `layer` and `overflow`, if decision 9 is yes.
- Link SameBoy. Run ares and mGBA as processes. MesenCE stays an optional install.
- System files (BIOS): each person's own, checked by digest, kept per machine and never shipped or shared.
- Emulator manager: one list of what's installed, each target's emulator and what it still needs.
- Device targets, after E4's first phone and emulator: an adapter for each kind of hardware that finds it when connected, sends a build, runs a scenario and brings back logs, frame times and capture. Phones and tablets first, then handhelds and flash carts.
- The tier and survival table.
- Big view of any system's result, with pixel grid, palette and budget.
- The two scope choices on every edit, picking by colour or hex, and agent requests limited to that scope.
- Build the Gradius-style NES example.

**Gate:** the NES example builds by rules. Clicking any cut piece names the rule that cut it. Recolour one seed's fins by hex on NES alone: only that NES result changes, and every other system and seed keeps its digest. An agent asked to change that selection can't write outside it. Changing a rule by hand or by agent rebuilds only what it should. Replays match on every shared field within a replay group, and other panes compare by frame only. The target gate results stay as measured or better.

### E10. Blender

- Spike first, on a real Blender.
- GPL add-on in its own repo, over files, with a small verb list.
- Send a part out and back, with `blender` as a level and the edited state.
- Rebase when the recipe changes.

**Gate:** send one part to Blender, change it, bring it back, change the recipe, and get a clear rebase choice. The link to the recipe survives. Nothing runs if Blender isn't installed.

### E11. KEEL UI

- Fix the bugs found in `research/keel-ui-audit.md`.
- Skins, including a plain cheap skin.
- `screen` to `ScreenDoc`, then presenters per target.
- Screen editor.

**Gate:** one screen renders on native, web and one 8-bit target, in generative and plain skins, from one source. It works with a keyboard and a controller. The plain skin is smaller than the generative skin on every target, and the design doc gets the measured figure.

### E12. Git

- Checkpoints as normal git commits, from the op log.
- Merge driver for Molten files and manifests.
- Large files in LFS, with a size check.

**Gate:** two branches that change the same scene merge cleanly, or show a clear choice with both pictures. No checkpoint has holes: restoring any of them gives the same digest.

### E13. Live together

- Loro text per file, last-writer-wins for manifests. Needs decision 4.
- Peer-to-peer rooms: same network, direct, and pasted invite, all encrypted.
- Tiny introduction service, rate limited. It carries addresses only.
- Relay anyone can run, forwarding sealed bytes. Hosted paid relay comes later, with the owner's approval.
- Measure how often direct links fail, and how many peers a room holds.
- Cursors, selection, presence.
- Pick the link by what's happening, with the priority order and a TCP fallback.
- Chat, mic, camera and shared screen as dockable panels that float and minimise.
- Watch a run through inputs and digests, in a real viewport pane, with video as the fallback.

**Gate:** three people and one agent edit together for an hour with dropped connections, and all end with the same bytes. Latency meets the speed table. Two free users on different networks join with no KEEL relay. Blocking the direct link gives a clear message, not a silent failure. Mic stays clear while a large asset transfers. Watching a 10-minute run uses far less bandwidth than video and ends on the same digest. A minimised video panel decodes nothing, and calls don't break the speed table. The relay can be run by anyone with one command, and a capture of its traffic shows no readable project data.

### E14. Memory

- Markdown memory in git, personal and team.
- Rebuildable SQLite index with FTS5 and `sqlite-vec`.
- Review before a note becomes team memory.

**Gate:** delete the index, rebuild it, and get the same results. A wrong note can be traced to who wrote it and removed. No LangChain unless a real need appears.

### E15. Safety

- Harden the broker and sandbox.
- Taint for content read from outside.
- Limits on spend, files, network and computer control.

**Gate:** a break-in test passes, with prompts hidden in a page, a file and a code comment. An agent can't reach a key, push, publish or leave its limits. The owner reviews the result.

### E16. Bridge

- Check each provider's terms in writing first, and stop if they say no.
- Share agents and usage on the Technomancy wire, with Agorix's sharing model. [private]
- Team API keys first.

**Gate:** a teammate uses a shared agent within set limits, and usage is correct for each person. Turning sharing off stops it at once. No secret leaves its owner's machine.

### E17. Ship

- Run the system table again on real Mac, Windows, GNOME and KDE machines.
- Signed installers for Mac, Windows and Linux. Test Linux on real hardware, on both of its display systems (X11 and Wayland).
- Accessibility pass on all panels.
- Docs, starter projects, extension docs, and an hour-one test.

**Gate:** a new person installs it, makes a change and plays it in under 10 minutes on each system. All pass lines hold, and the owner has accepted any missed goal, including on the low PC. No test passes only on this Mac.

## Requests to Weft

Weft needs these before the sprint shown. Details: [research/weft-warp.md](research/weft-warp.md).

| Need | By |
| --- | --- |
| Small dock, virtual tree, small graph, for the test | E0 |
| A system setting for Mac, Windows and Linux, including dialog order | E2 |
| Denser stop, about 22 px rows | E2 |
| Full dock, tree, virtual table | E2 |
| Sweep off for rows and fields | E2 |
| Full node graph on a surface | E6 |
| Code editor binding | E6 |

## Changes wanted elsewhere

This session didn't change these.

| Where | Change |
| --- | --- |
| `keel-space/docs/MOLTEN.md` | `scenario`, `expect`, `sometimes`, `fix` by colour, `dither` and key, `scene`, `place`, `situation`, one `fix` with target scope, `file`, `derive`, `agent` and `blender` levels |
| `keel-space/docs/TARGETS.md` | `board`, `screen`, `limit`, `layer`, `overflow`. Check each emulator's licence and status |
| `keel-space/docs/ENGINE-CONVERSION-SPRINT.md` | Point its Editor section here |
| `keel-space/docs/STATUS.md` | Add the editor track |

## Risks

| Risk | What happens | Answer |
| --- | --- | --- |
| Weft stays young | Panels stall | React on `@weft/ui-core`. E0 decides |
| Electron feels slow or looks webby | Users judge it | Speed gates, dense design, GPU panels, Qt as the way out |
| Mac shared textures fail | No separate viewport process | Tested in E0. A small native add-on, or the viewport moves in-process |
| Native rebuilds are too slow for live changes | Slow reloads | E4 measures it. E4b swaps native code and ships a compiler |
| Three doors lose data | Trust is gone | Code nodes, and the E6 round-trip gate |
| Provider terms change | Harness or bridge breaks | API keys as fallback |
| Scope | 18 sprints is a lot | E5 and E8 are stopping points that still work |

## Still open

- Whether the editor is open source, paid or hosted. Needed before E8.
- Windows host: confirmed 2026-11-01, an i9-13900K with 192 GB, an RTX 3080 Ti and Intel UHD 770. It has no CMake or standalone clang yet.
- Linux is supported at launch. Linux desktops need a real machine by E17, because WSL on the PC doesn't prove real Linux graphics.
- The low PC gate can use the PC's UHD 770 for graphics, but its CPU and memory aren't low, so E17 still needs a real low machine for a full claim.
- The 8-bit tick rate, NES board and name of the shared `gbc` cut, from the target work.
