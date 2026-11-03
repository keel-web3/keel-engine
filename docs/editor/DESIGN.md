# KEEL Editor design

Status: proposal for the owner, 2026-11-01. Nothing here is built. Sprint plan: [SPRINTS.md](SPRINTS.md). Clickable mockups: [mockups/index.html](mockups/index.html). Research with sources: [research/](research/).

**Private note.** This folder names private repos and unreleased code, tagged [private]. Everything under `compiler/`, `native/` and `recipes/` counts as unreleased, because public `main` doesn't hold them yet. Review this folder before any public push.

## Summary

KEEL's editor is a click-first game editor where you can watch agents work on the game itself, not in a chat scroll. Click anything in a running scene and you get its real path, such as `ship(seed: 7).gun[0]`. From there you can change one number, ask an agent, keep it generative, save it to a file, or open it in Blender. Every click, drag, agent edit and hand edit lands in plain Molten files as one logged change, so people and agents always work on one source.

### Recommendations

| Question | Pick | Second choice |
| --- | --- | --- |
| UI stack | Native C++ core and viewport, with thin Electron panels in Weft and Warp | React on Warp's core, then Qt 6 panels on the same native core |
| Editor model | Three doors onto one truth: Click, Flow, Code | None. This is the design |
| Watching agents | A timeline of what each agent did, live marks on the game itself, a live view of each agent's copy, and before and after for every change | None |
| Live play | A play button, as in Unity: play on the real engine in the viewport, an emulator or a connected phone. Changes reach the running game with no restart where they can | Native code swap, which ships a compiler |
| Generation | Every piece of art shows one of five states: seeded, pinned, saved, edited or agent-made | None |
| Blender | Your own Blender opens beside the editor, and parts go back and forth through an add-on | None |
| Targets | Every machine runs the same play-through side by side, and each cut explains itself | None |
| Tests | People and agents test in small sandboxes that start from a memory copy, and every failure opens as a picture trail | Normal unit tests only |
| Objects | Any recipe, animation or part opens alone as a live game object | A plain asset preview |
| UI system | One way to make screens: what's on it, how it looks and how it reaches each machine are separate choices | None |
| Live editing together | Peer to peer and free, using the Loro library. Paying customers get a hosted relay as a fallback | Automerge 3 library |
| Git | Live changes are logged, then saved as normal git commits | Git only |
| Memory | Plain text notes kept in git, with a search index that can be rebuilt. No LangChain | Same notes, a different index |
| Open editor | Any game. Labels, views and a public extension API, with agents quiet unless you ask | Fixed tools |
| Agent harness | Claude, Codex and others run under your own login, inside KEEL's safety limits | API keys |

### Decisions for the owner

Each has a recommendation, so work can start on the default if you don't object.

| # | Decision | Recommendation | Why it's yours |
| --- | --- | --- | --- |
| 1 | Is the editor open source, paid or hosted? | Decide before Sprint E8 | It decides which provider terms apply |
| 2 | New app, or a mode inside today's KEEL Editor? | New app, sharing its chat and provider code. Publishing joins later as a panel | Today's project format is JSON in one SQLite row, which can't hold plain Molten files |
| 3 | Where does editor code live? | Private until you say otherwise | Public `keel-engine` rule |
| 4 | Is Rust allowed in the build? | Yes, only for the small piece that connects the Loro library | Adds a language |
| 5 | Which bridge did you mean? | Agorix's sharing model, on the Technomancy wire. See Working together | I found two |
| 6 | Can one person's subscription serve others? | Not until you've checked each provider's terms in writing. Share by team API key first | Terms look against it. I make no legal call |
| 7 | How do variants work: can a unit build on one base or many, can a variant change its shape, can one copy differ, and where is a locked seed stored? | One base. Yes, by matching tags. Yes, only inside a scene. In the Molten file | Molten language design |
| 8 | Add scenes, placed things and saved situations to Molten? | Yes | Molten language design |
| 9 | Add cartridge boards, screen regions and limits to target files? | Yes | Molten language design |
| 10 | Is a screen reader required at launch? | Yes for panels, which the web stack gives free. Not for the viewport | It rules stacks in or out |
| 11 | Does the relay need to be private from itself on day one? | Yes. It forwards sealed bytes and peers do the rest | Changed by peer to peer: a relay that only forwards has little to give up |
| 14 | Keep a tiny free service that only introduces peers? | **Decided: yes,** with rate limits. If its cost grows, fall back to pasted invites | It's the one thing free users would need from KEEL |
| 12 | Shell, by feel: Electron with Weft, or Qt? | **Decided: Electron with Weft.** See [E0 results](E0-RESULTS.md) | Only you can judge whether it feels native enough |
| 13 | Add scenarios to Molten, so a test is a Molten file? | Yes | Molten language design |

Open from the target work, not new here: the 8-bit tick rate, the NES board, and the name of the shared `gbc` cut. The NES example below doesn't depend on a tick rate, and E9 can't start until these are settled.

### What could sink this

1. **Weft is young.** It's at 0.0.0, and Warp has no docking, tree, big table or node graph yet. E0 builds small versions to test it, and React on Warp's core is the fallback.
2. **Viewport on Mac.** macOS won't let one program show another's window inside it, so the game picture has to be shared between programs in a way KEEL's renderer can't do yet. E0 tests this first.
3. **Three lossless doors.** No studied tool proves this. Sprint E6 tests it early, and a code node keeps anything the graph can't show.
4. **Compile speed.** Running changed code takes 1 to 15 s today. Data changes patch the running game, and code changes rebuild and replay to the same tick. Sprint E4 measures it on a real rendered scene.
5. **Provider terms.** They could close the subscription route. API keys stay as the fallback.

## What exists today

Full audits: [engine-foundations](research/engine-foundations.md), [keel-ui-audit](research/keel-ui-audit.md).

| Have | Don't have |
| --- | --- |
| `check` in 30 ms, `outline`, `why`, `impact` under 100 ms | A daemon, watch mode or language server |
| `parts` and `see` at about 35 ms once built, 1.2 s after an edit | Spans, levels, args or cost per part in `parts` |
| `step` 32 ms warm, 2.5 s after a code edit, using clang | Any hot swap. Run tools need `clang++` on the machine |
| `try` tests 828 numbers in 5.5 s, with `file:line:col` per number | A live tweak on a running game |
| Replay digests equal across C++, WASM and JS on the M7 branch | Scrub from memory. Replays start at frame 0 |
| `keel_gpu` owns no window, takes a caller's device or command buffer | IOSurface, DXGI or dmabuf paths. Blocking readback only |
| Part ids in the G-buffer | Reading them back. A click gives a draw index at best |
| `file` and `derive` in `native/generate` | Either one as level syntax. `agent` and `blender` are one comment |
| `fix` on the syntax tree, and `fix` lines in profiles | One `fix`. The two don't meet, and `target nes {}` is refused today |
| 41 target profiles, builders, testers, replay gate on the pipeline branch [private] | Per-target `fix` on the 8-bit cut, `see --target`, cost per scanline per piece |
| `keel/ui` with 27-byte themes, TS and C++ exact | A plain path, a text field, or any `screen` renderer on modern targets |
| KEEL Editor: Electron 44, React 19, tRPC, chat, review cards, memory, spawning provider CLIs | Any Molten support |

One fix found on the way: `molten parts box crate.mol` fails today (`compiler/src/main.cpp:509`).

## UI stack

Full comparison with sources: [ui-stack](research/ui-stack.md). Weft and Warp check: [weft-warp](research/weft-warp.md).

**You leaned native, and most of this is.** Everything that does real work is native C++. Only the panels use web tech.

```
 Panels (Electron, Weft, Warp)  <-- thin, replaceable
    | keel-editor@1: commands and events, plus shared memory
 Core (C++)  ops, undo, history, compiler service, caches, broker
    |-- Viewport process: keel_gpu, picking, gizmos, overlays
    |-- Live session: the running game, one per pane
    |-- Runners: emulators, Blender, agent CLIs, builds
 CLI `keel`, MCP server, agents  <-- same commands as the panels
```

**Why web panels.** Agent-buildability carries the most weight, as you asked. Only the web stack has the whole loop today: one rendering engine on all three systems, a DOM and accessibility tree, Playwright and hot reload. It also brings text, IME, right-to-left, screen readers and HiDPI for free. The KEEL UI audit reached the same place from the other side: drawing the editor in `keel_ui` means building a text stack first.

**Why Weft and Warp, not React.** The owner suggested them, and the fit is real. Fine-grained updates suit an inspector and timeline that change many small values at once. Warp gives a house look with one seed. Weft takes a Keel theme recipe as its token seed, and `defineSurface` gives canvas, WebGL and `keel-pixel` surfaces for heavy panels. KEEL also owns the whole stack.

**What Weft doesn't give.** It has no desktop native route: its native work is iOS and Android only, so on desktop it needs a web shell. It isn't cheaper for agents yet. In the `v4` evals, all three frameworks passed every hidden test, and the full run took 98k tokens on Weft, 92k on React and 88k on Solid with Sonnet, and 210k, 148k and 173k with Haiku. The 0.0.0 version and the missing editor widgets are the main risks.

**Will Electron be judged?** By some engine people, yes, and that's fair: Unreal, Unity and Godot all draw their own UI. Most people judge slow apps, and VS Code and Cursor are both Electron [from memory]. So the answer is the speed gates in every sprint, the native core, and a shell test the owner judges by feel.

**A native style system?** Possible, and Unity's UI Toolkit is that idea. On `keel_gpu` we would have to build text fields, scrolling, IME, screen reader support and a code editor first. That's a year or more with no editor gain, so it stays a later option. Colours and spacing live in plain data, so a native shell could use them.

**Looking webby comes from design.** Big padding, pills, floating cards and page layouts cause it. The editor uses docked panels, 22 to 28 px rows, small corners, real menus and full keyboard use, and action buttons are the only thing that animates under your own hand. See Visual language.

**The honest cost.** Electron doesn't win on smoothness, memory or size. It wins on the agent loop, and the scores are judgement. Move 15 points of weight from agents to smoothness and Qt wins 3.90 to 3.85. No source measured the agent advantage.

**Why that's safe.** Panels hold no logic. They render state and send commands, the same commands the CLI and agents send. Replacing them touches no layer below. If Weft fails E0, React binds to `@weft/ui-core` and keeps Warp's look. If Electron fails, Qt takes over the panels.

| Option | Score | Verdict |
| --- | ---: | --- |
| Electron + viewport process | 4.15 | Pick. React was scored, and Weft replaces it. Weft wasn't scored |
| Qt 6 | 3.75 | Second. Smoother and lighter. Fewer agent tools |
| CEF + SDL | 3.70 | Same web tools, you own input and accessibility |
| Dear ImGui | 3.55 | Good for debug panels. No screen reader, weak IME |
| Native per OS | 3.50 | Three editors for every change |
| Slint | 3.40 | Best native agent story, with an embedded MCP, on internal APIs and a tiny corpus |
| Tauri | 3.25 | Three different web engines, real NVIDIA and Wayland trouble |
| Drawn in KEEL | 2.90 | Years of text and input work first |

**What would change my mind.** The owner prefers Qt by feel in E0. Qt matches web on the agent tasks. Viewport lag goes over one extra frame with no fix. Headless test runs prove unstable. Panel lists or graphs miss targets even with canvas.

**Panels stay fast because:** heavy surfaces don't use the DOM. The graph, timeline, seed grid and big tables draw on canvas in a worker, from flat arrays. Only the one node or row under edit gets real controls.

### Viewport

This corrects a gap in the stack research. It starts from a native child surface, and that works on Windows and X11. **macOS has no supported way to host a view from another process, and neither does Wayland.** From memory, Chromium does this on Mac with a private layer API. Check this in the spike.

| System | First try | Fallback |
| --- | --- | --- |
| Mac | Viewport renders to an IOSurface. A small native add-on in the shell shows it on a layer | Run the viewport in process, and lose crash isolation for it |
| Windows | Child window owned by another process | DXGI shared handle |
| Linux X11 | Child window | Readback |
| Linux Wayland | dmabuf | Readback |

Built in E3: Windows copies frames into the child window's swap chain, with no DXGI shared handle. Both Linux rows use readback so far. Results: [E3-RESULTS.md](E3-RESULTS.md).

- `keel_gpu` has no shared texture path, and SDL GPU shows no external import. Expect a small patch to the 471-line SDL backend, or a Metal side path. Windows runs on Vulkan until DXIL lands, because `keel_gpu` can't select D3D12 today.
- Gizmos, selection marks and live agent outlines draw inside the viewport, with `keel/ui` or plain lines. HTML never sits above a live surface.
- Menus that cross the viewport are small child windows.
- A crash leaves the panels up, and the viewport reconnects in under 2 s with no lost edits. Godot always runs the game apart for the same reason.
- Readback is also the agent's eye. It needs the async read the engine lacks today.

### Protocol

`keel-editor@1`. One contract, three speeds.

| Data | How |
| --- | --- |
| Commands, events | JSON-RPC over a local socket |
| Values that change every frame | Single-producer ring in shared memory |
| Big tables (fit, logs, parts) | Arrow in shared memory |
| Frames | Shared texture, or shared memory for readback |

**Every action is a command.** A click calls `op.set`, a menu calls `target.pick`, an agent calls the same two. The `keel` CLI and the MCP server are thin clients. So anything a person can do, an agent can do, and tests drive the real thing. Weft's "one control surface" is the idea, and nothing else comes from it.

The running thing can be asked. Scene tree as JSON, frame capture, frame stats, hit test at a pixel: all commands.

## The editor model

Research: [editor-models](research/editor-models.md), with 25 rules and their evidence.

### Three doors, one truth

The source is plain `.mol` files. There's no project database and no binary graph.

| Door | For | Shows |
| --- | --- | --- |
| Click | Everyone | Scene, inspector, seed grid, targets |
| Flow | People who think in nodes | The same recipes, events and screens as a graph |
| Code | People who want it | The Molten, one key away from anything selected |

- Any edit in any door is one op, written through the formatter into source. The other doors update at once.
- Graph layout lives in a sidecar file and never changes meaning.
- **A shape the graph can't show becomes a code node,** holding its exact text. So no door loses data. Rule bodies start as read-only statement cards, and grow from there.
- Non-coders get logic as plain sentences that map to `on` and `rule`: when a bolt hits a ship, if shield is 0, lose hull.wing[1].

Unreal's lesson is the warning: Blueprints are binary, so a conflict means losing a side. Molten text can't do that.

### Writing code

You can edit code inside the editor, or send it to your own IDE. Unity, Unreal and Godot all offer a choice like this [from memory]. KEEL treats both as equal: the same smarts in each, and the same live result on save.

**Inside the editor.** A full code panel, not a text box.

- Monaco, the editor inside VS Code, including its diff view. It's heavy [from memory], but the shell is Electron already. CodeMirror is the fallback if E6 shows it's too slow.
- Tabs, split views, search across files, and the file tree. Any text file opens. Molten gets the full smarts.
- Select a ship in Scene and the code jumps to it. Put the cursor on a part and Scene selects it.
- Errors show as you type, with the stable `MOL` code and its fix. The fix is one click where it's safe.
- Hover shows the type, the live value, and where the value came from.

**In your own IDE.** A setting per person, stored outside the project.

| Choice | Opens with |
| --- | --- |
| VS Code, Cursor | `code --goto file:line:col`, `cursor --goto file:line:col` |
| Zed, Sublime | `zed file:line:col`, `subl file:line:col` |
| JetBrains | `idea --line N file`, or that IDE's own command |
| Neovim | A command you set, using your terminal |
| Anything else | Your own program and arguments, with `{file}`, `{line}`, `{col}` |

Check each command on E5's real install, since these are from memory. Arguments go straight to the program, never through a shell, so a file name can't run anything.

- **Open in IDE** sits on every path, error, test step and agent change. It opens the exact line. For an agent's work it opens that agent's own copy, so you never edit the wrong branch by mistake.
- **Show in KEEL** goes the other way, from a command in the IDE: the part under your cursor is selected in the editor.
- With the panel set to outside mode, double-clicking code opens your IDE instead.

**One language server.** `molten lsp` runs on the `molten serve` daemon from E1, and the code panel uses it too. So errors, jump to definition, find uses, rename, hover, completion, outline and format on save match everywhere. VS Code and Cursor get an extension. Zed, Neovim and JetBrains connect to the same server. There's no language server today, so this is new work.

**Saving from outside.** The file watcher picks up the save, and the change goes through the normal live reload.

- Agents, teammates and outside saves all land in the code panel with the sweep. Your own typing never animates.
- If a file changes while you have unsaved edits in the panel, nothing is overwritten. You get a diff and pick.
- The language server knows what's unsaved in your IDE. So a click in the editor that would touch that file warns you first.

**Debugging.** Later, after E6. A debug adapter lets the code panel and outside IDEs share breakpoints on a tick and a row, stepping over a replay, so a stop can be repeated exactly. `why`, `step` and `snapshot` already hold most of the data.

### Workspaces

Named layouts stored as data, so an agent can open the right view for you.

| Workspace | Purpose |
| --- | --- |
| Scene | Scene tree, viewport, inspector, timeline |
| Code | File tree, code, errors, and the live game beside it |
| Flow | Graph with live previews, and the same thing in code beside it |
| Recipe | One thing's parts, levels, seeds and sources |
| Targets | Target list, side-by-side panes, fit table |
| Agents | Who's doing what, changes waiting, permissions |
| Map | How the game's systems connect, with notes |
| Team | Cursors, history, memory |

Layout: hierarchy left, viewport centre, inspector right, time at the bottom. Panes don't overlap by default, and can float to a second monitor. One palette (⌘K) reaches every command, asset, node and doc, and shows the shortcut.

### Scenes and situations

You asked to see scenes and situations. Molten has neither word yet.

- **Scene:** a named starting state: what's placed, state values, camera. Proposed as plain Molten.
- **Situation:** a moment worth keeping, stored as a replay plus a tick, such as "boss fight, shield at 1". It costs a few hundred bytes because it's inputs and a seed.

```
scene stage1 {
  place ship(seed: 7, role: fighter) at 40, 90
  place station(seed: 21) at 2400, 60
  state game.lives = 3
}
situation boss_low from stage1 replay "boss.replay.json" tick 8412
```

Situations show as thumbnails in the tree. One click jumps there in any pane on any target. Each can be a test, and an agent can be pointed at one: "fix this moment".

### Overrides

This is the core of any engine editor. Unity's rules have hidden exceptions, Godot's editable children lose the link, and Figma's are cleanest because they refuse structure edits.

| Others say | KEEL | State today |
| --- | --- | --- |
| Prefab, component | Recipe | Works |
| Variant | `from` a recipe, single base | Reserved, not lowered |
| Platform override | `fix` in a `target` block | Works, with gaps |
| Instance override | `fix` inside a `scene` | Proposed |
| Nested swap | Part `from` | Reserved, matching tags |

Every field shows where its value comes from, the same way everywhere:

| Mark | Meaning |
| --- | --- |
| Plain | From the base |
| Dice | From the seed |
| Pin | Held across seeds |
| Bar and bold | Changed here |
| Bar and target letter | Changed for one target |
| Warning | Its target is gone. Never dropped quietly |

- Every field resets alone. One screen lists all changes on a thing, grouped by target.
- Before writing, the view says where the write goes: this seed, this recipe, or NES only. Unity's context trap comes from hiding that.
- Editing a base shows the blast radius from `impact` first.
- Paths are stable identity. Display names never are, which is how Figma's overrides break on a rename.

### Undo and history

- One op log. Person, agent and script all write through it. No tool writes around it, so no tool can break undo.
- Your undo covers only your own actions. Each agent turn undoes as one group.
- History branches and never truncates.
- Before each agent turn (from E8), a shadow commit in `refs/keel/checkpoints` covers everything on disk, including what a shell command changed. Claude Code's own rewind misses those, so the editor owns this.
- Undo covers files only. Outside effects are listed as not undoable, and need approval first.

### Play

Nothing blocks. Compiles, cooks and agents run behind a working UI, with cancel. Waiting is the top complaint about Unity and Unreal.

- Play is always on. The game runs in the viewport, and edits land while it runs.
- Edits made during play stay marked until you press Keep or drop them. Unity throws them away on exit, and people learn that the hard way.
- Hierarchy has Local and Running tabs, as Godot does.
- One time cursor drives the viewport, data, graph values and agent lanes.

### Live play

Molten is the source. People write in Molten, or in C#, JS or another accepted language that the compiler turns into Molten. The game runs on whichever engine the chosen target uses. On a computer that is the native C++ engine. For the web, WASM built from the C++ is the recommended engine; the JS engine (Molten lowered to JS) is also a target you can pick, but not the recommended one.

A play button, as in Unity. It plays on the default target, and its dropdown lists every target pipeline the project has enabled: this computer in the viewport, an emulator for a target, or a connected phone that gets the build pushed to it. Pick any of them, or make one the default.

The engine audit says a code change costs 2.4 to 2.7 s through clang in the simple case, and up to 15 s in a whole game, and users won't have clang. So changes take the cheapest path that works:

| Change | How | Target key to viewport |
| --- | --- | --- |
| A number | Patch the running game's data, same idea as `try` | 100 ms |
| One recipe or part | Rebuild that part, `set_mesh` by key | 250 ms |
| A rule body or new fields | Rebuild natively, then replay the inputs back to the same tick | Build plus replay time |
| Can't apply | Say exactly why, then offer a restart at the same tick | Replay time |

Open: how the editor rebuilds code on a machine with no clang. E4 measures it, and E4b ships a compiler or a native code swap if needed. The owner decides on the size cost.

## Watching agents

No studied tool joins a real engine editor to a legible agent. Game engines bolt on a chat panel, and code tools show text diffs. This is KEEL's opening. Research: [collab-memory-harness](research/collab-memory-harness.md) and [editor-models](research/editor-models.md).

**See it live.**
- **Agent timeline.** A lane per agent under the viewport, on the shared time cursor. Each step is a block with a title, scope and cost.
- **Live marks.** A thing an agent is editing gets its colour outline in the view and the tree. One key jumps to what it's touching.
- **Branch view.** Each agent works on its own copy: a git worktree in E8, a live branch from E13. Open it as a second viewport and watch the game change as it writes. Same hot reload as your own edits.
- **Honest status.** Thinking, working, waiting for you, blocked, done. Waiting for you is the loudest. Motion on a wire or block means real work now, and idle things stay still.

**See it afterwards.** Each session is a recording: ops, tool calls and messages against time. Scrub it, and the world follows. Each change links back to the step that made it.

**Judge a change on the world.**
- Art: before and after, with a slider and an overlay.
- Then rows: added, edited, deleted. Then values. Code comes last.
- Numbers: old to new. Graphs: changed nodes tinted. Speed: a before and after run.
- Direct edits never need a model call.

**Point the agent.**
- Select anything, press one key, and it becomes a chip in the prompt, with its path, manifest, cost and recent ops. Every inspector, node, fit row and timeline block has this ask box.
- Scope lock: draw a boundary, such as "only `Ship.art`", and writes outside it stop.
- Point at a situation: "fix this moment".
- Edit the plan. It's a checklist you can change before it runs, and steps link to things in the world.
- Steer while it runs: pause, redirect, or answer without stopping it.
- Pin what must not change, and reroll the rest.

**Autonomy.** A ladder per agent: Watch, Propose, Edit with review, Free on its branch. Approvals sort by whether a thing can be undone. Reversible edits apply, then you review. Publishing, signing, spending and deleting always stop, and no setting crosses that. No countdowns on approvals.

**Mini harness.** Chat in a panel, and a real terminal pane for CLI use.

- The editor spawns each provider's own unmodified CLI as a subprocess, under your own login in that CLI's own flow. It never shows a provider login button, and never reads tokens.
- API keys are a first-class path.
- All providers normalise to one event model shaped like ACP: message, tool start, tool end, approval, file change. Adapters for ACP, `claude -p` stream JSON, and Codex app-server.
- The editor exposes itself as one MCP server. A CLI agent you started yourself can drive the running editor with the same commands.
- Agents use `molten` tools through the Core, so `why`, `impact`, `see` and `fit` answer them with live data.
- `keel-sdk/apps/desktop/src/providers.mjs` already spawns CLIs with an allowlist. Start from it.

**Trust warning.** `claude -p` without `--bare` runs a project's hooks and MCP servers with no prompt, and `--bare` needs an API key. So a foreign repo opens untrusted: no hooks, no MCP, no merge drivers, until you say so.

## Click into generation

### The path

Click a pixel, get a part. The chain: ID target to draw and part, draw table to thing and key, part number to manifest path, path to source span, then to recipe argument. Most links are missing today and are listed in Sprint E3 and E7.

Breadcrumb in the inspector: `space.ship › ship(seed: 7, role: fighter) › gun[0] › art › level[tiles]`. Each step is a door to that level: module, type, seed, part, level. This is Molten's "one path for everything" as a UI.

### A piece's state

The word is **Make model**, or **Make sprite** for 2D, because it says what you get. We don't say burn: on KEEL that means destroying a token.

| State | Meaning | Writes |
| --- | --- | --- |
| Seeded | The recipe makes it for any seed | Nothing |
| Pinned | One key or argument held. Still code | `seed: 7` |
| Saved | **Make model** or **Make sprite** saved this result as a file. The seed stops reaching it | `level full = file "..."` |
| Edited | A delta over a base, or a Blender file | `level full = blender "..."` |
| Agent-made | Your agent made it, you approved it | `level tiles = agent "..."` |

Making a model works per level and per part. A ship can keep a generated hull with one hand-made gun. Levels below a saved level re-derive in the engine.

**`prepare` is not Make model.** `prepare` moves when generation runs and never changes bits. Make model changes the source. The UI keeps them apart: **Speed** (prepare) sits under Cost, and **Make model** sits under Source. The manifest gives the cost, so the panel can say what's worth preparing.

An edited or saved level shows a stamp in every view, so you can always see what's generated, hand-made or agent-made.

### Moving things in a recipe

Recipe has the full 3D tools of Scene. It's the same viewport and the same gizmos, on one live object.

**Looking.** None of this touches source.

- Orbit, pan, zoom, turntable, and frame the selection.
- Front, side, top and perspective, with wireframe, lighting and any level.
- Keys come from a preset: Blender or Unity style.

**Changing.** Select a part, or several, then:

- Move, rotate and scale, in local or world space, around the part's pivot or the group's centre.
- Snap to a grid, an angle or another part. Type an exact number in the inspector.
- Move the pivot, mirror, duplicate, hide and delete.

**Where a drag goes.** A recipe makes parts from numbers, so a drag has to land somewhere true.

| The value comes from | The drag writes | Reaches |
| --- | --- | --- |
| A plain number in the recipe | That number | Every seed |
| A sum or a random pick | An override on that path, for this key | This seed. **Every seed** is one click, shown only if the result can be written back to the recipe |
| A saved or edited level | The saved part's transform | That part |

- The panel shows which it is before you let go, and every change is one undo step and one line of source.
- Mirrored parts stay mirrored: move `gun[0]` and `gun[1]` follows, unless you break the link.
- Numbers are written exactly, so the same drag gives the same digest. Each target's fixed-point rules still apply.
- Moving and sizing are here. Sculpting and vertex work go to Blender.

**Posing.** Pause an animation and rotate a joint to change that pose. How it's stored depends on Molten's `anim`, so check that before E7.

### Seeds

- Contact sheet of many seeds, drawn from a worker, nearest the viewport first, cancelled on scroll.
- Thumbnails are keyed by recipe digest, seed, args, engine version and size, so a hit never needs checking.
- Pin a part and reroll the rest. Star seeds. Compare two.
- `try` already nudges each number and reports what moved. That becomes the inspector's "what does this slider touch".

### Blender

Research: [targets-and-blender](research/targets-and-blender.md).

You said use Blender "right there". I found no supported way to embed Blender's window, and reparenting it would be fragile. The pick is side by side: the editor places your Blender window beside it, and an add-on panel inside Blender shows the part, level, budget and **Save to KEEL**. It should feel like one tool.

- The editor never does `import bpy`, and never ships Blender. The add-on is GPL in its own repo, and talks over a loopback socket with a random token.
- Verbs are an allowlist: `open_part`, `status`, `save_level`, `close`. There's no run-code verb. `blender-mcp` runs any Python on an open port, and we won't.
- Parts track by a custom property `keel_part`, carried in glTF `extras`. Names can't be identity, because artists rename and Blender adds `.001`.

**One round trip.**
1. Export the level with `keel_part` tags and a base digest.
2. Blender opens it. The add-on adds a shape key if the topology stays.
3. Save sends path, digest and version.
4. The editor makes a canonical form, shows the diff, and runs `fit`. You approve.
5. The level becomes a `blender` level:

```
level full = blender "art/hull.glb" {
  bytes: sha256:..  content: sha256:..  base: sha256:..  recipe: sha256:..
  tool: "blender 5.2.3"
}
```

**Deterministic coming back.** Don't rely on Blender giving the same bytes twice. Geometry Nodes instances aren't sorted, and this is unmeasured. MOLTEN.md already has the right rule: the saved file with its digest is what builds use. Two digests help: `bytes` for builds, and `content` over canonical data for "did anything really change".

**When the recipe changes under a hand edit.** The level goes `stale`. Builds keep the saved file until a person decides.

| Situation | Method | Automatic |
| --- | --- | --- |
| Level came from a script | Re-run it | On request |
| Same vertices and order | Apply the stored delta to the new base | With review |
| Topology changed | Project the offsets | Proposal only |
| Sculpted detail | Bake to a map | Proposal only |
| Pieces added | New `file` part on the new base | If the mount exists |
| Structure remade | Conflict, the artist redoes it | Never |

Store the edit, not only the result, when topology holds: `level full = edit(base: generated, delta: "hull.delta.glb")`. It's small and diffable, and seeds still reach it.

Blender 5.2 LTS first. Scripts tie to a Blender version, since Geometry Nodes inputs changed in 5.2. Checked 2026-11-01: `/Applications/Blender.app` is on this Mac, `blender` isn't on the path, and `yuna-mbp` doesn't have it. No version has been tested, so all of this needs its spike first.

## Targets in the editor

Research: [targets-and-blender](research/targets-and-blender.md).

### Compared with the big three

| | Unity | Unreal | Godot | KEEL |
| --- | --- | --- | --- | --- |
| Setup | Build Profile | Device profile tree | Export preset | `target`, profile JSON |
| When it doesn't fit | Nothing stops it | Nothing stops it | Nothing stops it | `core` is an error |
| Art per platform | Import tabs | LOD fields | Filters | `level`, `fix` on a path |
| Preview equals build | Docs conflict | Partly | No, custom tags ignored | Yes, by design |

Take: GB Studio's computed budget bar, Mesen's event strip and update highlights, Godot's committed presets with separate secrets, Unreal's pipeline step names and Turnkey's toolchain check.

KEEL's edge is real: `core` can't vanish quietly, one path reaches art, rules, camera and controls, and a retro debugger can show `boss.core.art.level[tiles]` where Mesen shows tile `$42`.

Where others are better today: `fit` sees static budgets, but NES failures happen per line and per frame. It needs a replay.

### The workspace

- **Target list** by class, showing what's proven: emulator, device, over budget, locked.
- **Pick and run.** Icons appear when a target is ready, and one click runs it. Toolchains are checked and installed like Turnkey, through `molten targets verify`.
- **Side by side.** Panes step by sim tick, never wall clock. One input log feeds all. One process and pinned build per pane. A slow pane skips drawing, never a tick. Each shows a state digest and a frame digest. No tool I read does this.
- **Replay groups.** Panes group by rule digest. In one group, a mismatch is a bug. Across groups, a pane is labelled "own rules", and frames only are compared. The editor says so at the moment you write a fix that moves a target out.
- **Model panes and truth panes.** A fast model pane on KEEL's own machine model, and a truth pane on the tester emulator. Gates use truth panes.
- **Emulators.** SameBoy (MIT) links in. ares and mGBA run as processes. MesenCE (GPL-3.0) is an optional install, launched as a debugger. GPL cores stay out of the editor process, mainly because they'd collide with private console packs.
- **System files (BIOS).** Each person points the editor at their own files, and KEEL never ships them. The editor checks a file's digest against the known list for that system, says which targets need one, and keeps the path per machine, out of projects, git and shared sessions. A target that needs a missing file says so and doesn't run. Where an emulator has a free stand-in, the target can run on it, marked as not the real file.
- **Real devices.** Any connected hardware is a target like an emulator: phones, tablets, handhelds, consoles, and flash carts for older systems. Each kind of device has an adapter that finds it, sends a build, starts it, and brings back whatever it can: logs, frame times, screen capture. A scenario runs on it through the same test ladder and shows beside the emulators. The target list shows what's proven: emulator or device, and which device. Results note what the device can't report, and hard gates never pretend a device was tested when it wasn't connected.
- **Fit.** Kept, lowered, dropped, with each piece's cost and a stable path. Rows click through to the part.
- **Special cases.** Any path can get a fix for a console, store, phone class or one device, by agent or by hand, in Molten or the user's own code.

### One thing on one system

Click any version of a thing in Recipe or Targets, such as the NES sprite or the Game Boy tiles, and it fills the view. It's the real result for that system, with a pixel grid, its palette, and its budget. Every edit starts right there.

**Each edit answers two questions, next to the button.**

| Question | Choices | Writes |
| --- | --- | --- |
| Which systems? | **This system**, a group you pick, or tick **All** | A `fix` in that target, a `fix` in a target list, or the recipe itself |
| Which things? | **This one** (this seed), **every one of this kind**, or **everything with this colour** | The same `fix`, on that key, path or colour |

- This system is the default whenever you're looking at one, so an edit can't spread by accident.
- Before you apply, the panel shows how many things and systems change, and the new budget for each.
- Art edits stay in the replay group. A change to rules says it will leave the group first, as it does today.

**Picking by colour.** Say this instance has pink fins.

1. Click a fin, use the eyedropper, or type a hex such as `#ff5f79`.
2. Every matching pixel lights up, and the list names the parts: `ship.fin[0]`, `ship.fin[1]`.
3. Change the colour, change the dithering, redraw it, or ask an agent.

On a system with a fixed palette, a hex snaps to the nearest colour the machine has, and the panel says which. The debug sidecar and part ids link pixels to parts.

**Asking an agent.** The prompt box opens on the selection, so "less dither on these fins" needs nothing else. The agent gets the path, the pixels, the system and the two answers above, and it can write only inside them. The result comes back before and after, with the budget, stamped agent-made, through the normal review.

Hand-drawn pixels save that level for that system alone. Other systems stay generative.

```
target nes {
  fix ship.fin.art colours: { #ff5f79 = #e40058 } dither: none    // proposed
  fix ship.fin.art key seed: 7 style: flat                        // proposed: this one only
}
```

### Worked example: a Gradius-style NES cut

The real game fits CNROM: 32 KiB of code, four 8 KiB CHR banks, no line interrupt. How its status bar worked isn't confirmed. Budget for a line, assuming 16-pixel-wide metasprites: ship 2, each option 2, enemy 2. Ship and two options is 6, an enemy makes 8, and one bullet makes 9 of 8. That fits why options fell from 4 to 2, though no source states the sum.

```
module my.shmup
use craft.dart
use stage.cavern

part dart.body tag core                         // hit boxes, capsules, meter logic
rule dart.fly tag core                          // must survive every pipeline
part dart.option[each] tag feature else dart.option.ghost
part stage.stars tag detail rank 2
part explosion.frames tag detail rank 1

target nes {
  board: cnrom
  screen {
    hud  rows 216..240 fixed  split: sprite0
    play rows 0..216 scroll: x
  }
  fix game.camera = bg_scroll(speed: 1)         // no camera exists: scroll and a seam loader
  fix dart.art view: side
  fix dart.option limit: 2                      // changes state, leaves Steam's replay group
  fix boss.core.art layer: background
  fix stage[each].art.tiles bank: per_stage
  fix game.sprites overflow: cycle(order: shuffle)  // drawing only, replays still match
  fix boss.rule.think = my.nes_boss             // code only this machine runs
}
```

`board`, `screen`, `limit`, `layer` and `overflow` are proposed. Target profiles and the 8-bit cut can't do this yet: `target nes` is refused until the checker reads profiles.

| Your request | How |
| --- | --- |
| This function must survive every pipeline | `tag core`. Build fails if it can't fit, and the replay proves it |
| This one is for these machines | `target nes, sms, gbc { ... }` or a `native` block with a reason |
| Art, camera, code by flags | `fix` on the path. All one list, in your module |
| A creative change per target | Same `fix`, by agent or by hand, in Molten or your own code |
| A crazy hierarchy that stays deterministic | Module, type, seed, part, level. Same inputs, same bytes |

**What the NES panes show.**
- Budget bar: `CHR 212/256  PRG 28.1/32  S-line 9/8 at tick 8412`, with shared maximums computed like GB Studio.
- Scanline heat strip by sprite count, and a jump to the next breach.
- Event strip: NMI, DMA, writes, sprite 0, end of vblank.
- Hover a tile or sprite for its part path, tier and other uses.
- A tag toggle that shows the budget change at once.

### Molten changes this needs

1. `fit --replay`: static blocks in `fit`, replay truths block in the gate.
2. Profiles gain per-line sprites, palette areas, vblank cycles, shared pools and split count.
3. `board` on targets and `screen` regions in Molten.
4. `target nes, sms, gbc { }` as a list, keeping "no inheritance".
5. Two `fix`es of one path is an error. Today it's undefined.
6. Each `fix` is inferred as `art` or `rule`, which sets replay groups.
7. A debug sidecar per build: OAM slot, tile, bank and ROM range to part path. Write Mesen labels too.
8. `see --target --tick --pane truth`, and `molten run --target x`.
9. Join the two `fix` systems. Read the target list from profiles.
10. `fix` by colour, with `dither`, and on one key as well as a whole path.

`TARGETS.md` should also record that MesenCE continues Mesen under nesdev-org, and which NES board comes first.

## KEEL UI

Full audit: [keel-ui-audit](research/keel-ui-audit.md).

**Works.** Seeded themes in 27 bytes. Retained tree with dirty rectangles. `ScreenDoc` as plain data agents can write. TS and C++ held to exact vectors. The C++ split, which reads a baked pack and never generates. Molten `screen` as intent. Retro discipline: bounded writes per frame.

**Weak.** There's no plain path, because `ui.ts:24-27` welds generators in, so `createUi` alone is 112 KB. The best design, the pack, is private. Molten screens reach no real renderer on modern targets: only a test stub exists, and I couldn't find what drew the iOS and Android dock shots. Three UI paths share no model. `tabs`, `back` and retro lowercase drop silently, which breaks the compiler's own rule.

**One menu, measured under load:**

| Path | First frame | Full redraw | Size |
| --- | --- | --- | --- |
| TS, generated | 7 to 11 ms | 0.6 to 4.2 ms | 135 KB code, 305 B doc |
| TS, hand doc | 2 to 3.5 ms | 0.05 to 0.16 ms | 112 KB code, 177 B doc |
| C++ pack [private] | 0.1 ms, plus 1.4 to 1.9 ms pack load | 0.02 to 0.1 ms | 5 to 21 KB Brotli pack |
| GBC | About 5 frames | n/a | 94 B over a 4,915 B runtime |

### One model

**A screen says what. A skin says how it looks. A presenter says how it reaches the machine.** Generation is one way to fill a skin, never a requirement.

```
screen Menu when game.menu {
  title "KEEL"
  list items { each item in menu_items key item.id
    button item.name = game.pick(item.id) }
  slider "Volume" = game.volume
  field "Name" = game.name
  meter game.hp of game.hp_top tone good
  button "Quit" = game.quit back
}
```

| Skin | Filled by | Ships |
| --- | --- | --- |
| `plain` | Hand-made | One small pack, no generator code |
| `seed 7 culture industrial` | Generators at build | Baked pack, no generator code |
| Same, live | Generators at run time | 27-byte recipe plus generators |
| Art | Artist files | Baked pack |
| Retro | Baked to tiles | ROM data |

| Presenter | Targets |
| --- | --- |
| Pixel layer | Games on TS, WASM, native, phones |
| DOM | Browser native, Weft or React, the editor's previews |
| Tiles, sprites | 8-bit and 16-bit |
| Early 3D | N64, PS1, DS, Saturn |

Test of the model: one `.mol` screen on pixel layer, DOM and tiles gives the same node ids, focus order and actions.

### In the editor

- The editor's panels use DOM with Warp's tokens, themed as Studio. `keel/ui` stays for games and viewport overlays. Don't build a text stack.
- A Screens view in Flow: edit a screen by click, pick a skin from a seed grid or `plain`, and see it on every target at once.
- `fit` checks each screen. Too many lines or an unsupported character is an error that names a `whole` cut.

## Objects and sandboxes

**Everything is a game object.** A recipe, an animation, a part or a whole ship opens alone and runs as it would in the game. Molten already builds only what an entry reaches, and one object gives the same bits alone as in the game, so this is the same system with a smaller entry.

From that one view you can:

- Play its animations and scrub them.
- Change its seed, or try a value, and see it at once.
- See every level, from full 3D down to tiles.
- Make it a model or sprite in the game, or keep it generative.
- Download it: GLB for 3D, PNG for sprites and tiles, with its recipe path and seed in the file's extras.
- Send it to Blender, ask an agent, or turn what you're looking at into a test.

The same sandbox runs objects and tests, so there's one thing to make fast.

## Testing

Research with sources: [game-testing](research/game-testing.md). Factorio and Minecraft use the same core idea as KILN's lab: a tiny world, scripted inputs, a check and a state hash. KILN's `thruages` lab is a good small example: each scenario saves a picture strip and a hash per step [private]. We take the idea, not the code.

### Have today

`molten test` runs replays that must have failed before. `replay --expect`, `step`, `snapshot`, `always`, `vector`, `why` and `impact` exist too. So this builds on real tools. What's missing is a small starting world, batches, a viewer and a sandbox built for speed.

### The ladder

Each rung costs more and proves more. Run the cheapest one that can catch the bug. Times are proposed targets on the M3 Pro, none measured.

| Rung | What it is | Written by | Target time |
| --- | --- | --- | --- |
| Maths | Pure values, vectors, ranges | Code, or a table of inputs and outputs | Microseconds |
| Scripts | Steps through tools or panels | Script, or recorded clicks | Seconds |
| Scenarios | A tiny world, scripted inputs, checks | Clicks, agents or Molten | Under 1 ms for most |
| Situations | A fork of a real moment in play, asking "what if" | One click on the timeline | Milliseconds |
| Replays | Whole recorded runs, compared by hash | Recorded play | Seconds |
| Targets | The same tests on emulators, plus budgets | Automatic, by tier | Seconds to minutes |
| Bots | Random and guided play, overnight | Automatic | Hours |

### A scenario

This syntax is a proposal.

```
scenario dock_buys_fuel {
  start market_run
  do buy(fuel, 3)
  expect ship.credits == 1274
  within 10 ticks
}
```

A person makes one without code: pause anywhere, press **Make test**, click a field in the inspector and choose **Expect this**.

### Why it can be very fast

1. **Build only what it reaches.** The compiler already drops anything the entry doesn't reach, so a scenario with one ship doesn't carry the game.
2. **Reset by memory copy.** The world is flat tables, so a clean start is one copy, and many tests share a start. Reset should cost less than the test. Nobody has published this measured for column tables, so E5T measures it.
3. **Fork, don't replay.** A situation copies a saved moment rather than replaying up to it.
4. **Run only what changed.** `impact` picks the tests a change can reach. Results are cached by the digest of the code each test reaches, so an unchanged test never reruns.
5. **Many worlds per core.** Workers run batches with no shared state.
6. **Later, many worlds in one table.** Rules are loops, so a world id on each row could run thousands of sandboxes in a single loop. Reads such as `Ships.near` must respect it. It's an experiment, not a promise.
7. **Exact work counts.** Tests can check ops, rows and bytes per tick. Those counts are the same on every machine and free of timing noise. Frame time claims still need whole-scene runs on real devices.

### Finding bugs nobody wrote a test for

- **Where did two runs split?** Run C++, WASM and JS on one tape, and report the first tick, table, row and column that differ, with both frames.
- **Random play that shrinks.** Random inputs hunt for a broken `always`. A failure shrinks to the shortest input tape and is saved as a permanent test.
- **Explore by snapshot.** Keep a tree of saved moments and push into new ones, with no machine learning. A `sometimes` check proves a state can be reached at all, such as "a player can afford the warp drive".
- **Count everything.** A tiny scenario can run every possible input, and pin the count of end states.
- **Test the tests.** Change one line of a rule on purpose, and check that a test notices. Run this on changed lines only.

Golden images are left out for logic, because hashes are cheaper and sharper. Curiosity bots are left out too, because snapshot search costs less here.

### Target pipelines

- Every test is tagged by what it covers, so `tier core` pieces must pass on every target.
- A scenario can run on any target whose cut holds its pieces. `build --target gbc --replay` already puts a replay in a ROM, and an emulator save state gives the same fast start.
- Target tests add budgets: lines per frame, sprites per line, ROM and RAM.
- Heavier rungs run as a nightly job on `yuna-mbp` and the PC, with no GitHub Actions.

### The test viewer

The Tests workspace shows the ladder, a run bar and a results table.

- **Failures are pictures.** Each step shows a frame and a hash. Click one to see expected against got, and the `why` trail back to the rule.
- **Open in Scene.** Any step opens in the viewport at that tick, ready to scrub or change.
- **Coverage on the graph.** Flow can tint rules by whether a test reaches them.
- **Live.** Affected tests run after each save, and results sweep in as they land.
- **Flakes are bugs.** The engine is deterministic, so a test that changes its result is reported as a real fault.

### Agents and trust

- Agents use the same `keel test --json`, and every failure gives a path, tick and replay.
- An agent's new test must fail first, as `molten test` already requires.
- Changing an expected value is shown to a person, and is never mixed silently with a code fix.
- An agent gets a failure, a replay and `why`, so it can fix without reading the whole game.

## Any game, open by design

**KEEL is for any game.** Ships, fins and the NES example are only examples. The engine and editor know no game's words. Panels work from what a project declares, so a puzzle game, a shooter and a farming sim each get an editor that fits.

### Three layers of change

Use the lightest one that works.

| Layer | Changes | How it's stored |
| --- | --- | --- |
| Labels and layouts | Rename panels, tabs and groups, such as Scene to Levels. Save workspaces. Set the default view | Plain data in `.keel/`, in git |
| Views | A table of every enemy, a custom inspector for a type, a quick sheet for tuning | Plain data, built from existing parts |
| Extensions | New panels, tools, importers, overlays, gizmos, test kinds, target checks and agent tools | Code in `.keel/extensions/`, in git |

A rename changes only what the editor shows. Paths in the source stay as they are, and hovering shows the real one. Renaming the code itself is a normal edit.

### The extension API

One public, versioned API, `keel-editor@1`, for people and agents alike. It's the same commands the panels and CLI use, so nothing is hidden from it.

- An extension declares what it needs in a small manifest: files, network, commands.
- Panels run sandboxed and use Warp, so they match the editor.
- Every edit goes through commands, so it's logged, can be undone, and follows live editing.
- Extensions come with the project, so the team gets them. A project from someone else asks before its code runs.
- Extensions can't reach keys or raise an agent's limits.

### New projects

A new project opens with the default layout and a small running game, and it works with no setup. Nothing in it needs an agent. **Reset to default** is always one click, and it keeps your game.

### The map

Each project gets a Map: what the game's systems are, how they connect, and where to look. I'm reading "the web and map" as this.

- The links come from real code through `outline` and `impact`, so they can't go stale.
- Agents add short notes as they work, stored as plain Markdown beside team memory, and marked as agent notes.
- Click anything on the Map to open it in Scene, Code or Tests.

### Agents stay calm unless asked

Agents can shape the editor to the user's game as they go, in small steps. Normal work must not turn into rebuilding the tools.

| Mode | Agents may | When |
| --- | --- | --- |
| **Quiet** | Do the task asked. Add a Map note, a label, or one small view that helps it | The default |
| **Ask first** | New extension code, new workspaces, moving or renaming what you already use, anything outside the task | They suggest it on a card, and you say yes or no |
| **Open** | Rebuild tools and layout freely, inside the safety limits | Only when you ask. It ends with that task unless you turn it on for the project |

- This also covers the game. An agent doesn't add features, redesign or tidy beyond the ask.
- The broker enforces this from limits, not from an agent's good manners. A write outside the mode stops and becomes a card.
- Agents never move a panel you're using. Layout changes wait until you accept them.
- Everything an agent added shows in one list, with who added it and why, and each item undoes in one step.
- No mode gets past the safety limits.

### Asking an agent to shape the editor

You can ask an agent to organise things or make something new. "Tidy my panels for a playtest", "add a button that runs this situation", "make a layout for tuning enemies".

- **Layouts:** arrange panels, or save a named workspace.
- **Buttons:** add one anywhere, bound to a command, a situation, a test or a prompt. It's plain data, so it's easy to change.
- **Situations:** make a new starting point from what's on screen.
- **New UI:** a view, a panel or a small flow, using Warp, so it matches.

Asking is what allows it, for that one job. The change shows as a preview first, and nothing moves until you accept. It's one undo. You choose whether it's only yours or for the whole project, and the default is only yours.

## Performance

Research: [performance](research/performance.md). Five rules: draw only what's on screen and keep data as flat bytes. Never let input wait, and drop stale work. Name every derived result by its content, and keep nothing you can't rebuild. Recompute only what changed, and stop when a result comes out the same. A number with no gate will rot.

| Surface | Technique |
| --- | --- |
| Scene view | ID target with an async one-pixel read |
| Hierarchy | A virtual row index over counts. Rows aren't stored, because `space` makes only what's in the window. Own the scrollbar: 1M rows at 24 px passes Firefox's limit |
| Inspector | Rebuild once per frame, latest selection wins. Unreal's 40 ms rebuild against 31 ms key repeat is this bug |
| Node graph | Instanced GPU quads, semantic zoom, one live node |
| Recipe tree | Demand-driven queries keyed by digest, with early cutoff. Checked in shadow against full rebuilds |
| Seed grid | Content-addressed thumbnails in SQLite WAL, 128 px |
| Agent timeline | Tracy's model: fixed records, folded under 3 px, search apart from draw |
| Replay scrub | Show the nearest keyframe at once, re-sim to the exact tick on a worker, swap |
| Fit tables | Arrow columns and a canvas grid |
| Logs | Raw bytes plus a line-offset array, drained once per frame |

The compiler gives an honest base for this. `check` at 30 ms needs no incremental work to start, so the service caches what's costly: parts, art, previews.

### Measured targets

All proposed from the anchors in the research, none measured on KEEL. Molten compile time and generator cost could move the reload and thumbnail rows. M3 Pro is the nightly gate host, since this Mac is shared. UHD 770 is on the owner's PC, so it can stand in for low-end graphics, though that PC's CPU and memory are far from low.

| Metric | M4 Max | M3 Pro | UHD 770 |
| --- | --- | --- | --- |
| Cold start to interactive | 1.0 s | 1.2 s | 2.5 s |
| Warm start | 250 ms | 350 ms | 800 ms |
| Idle memory, all processes | 400 MB | 400 MB | 500 MB |
| Event to present, p50 / p99 | 10 / 17 ms | 12 / 20 ms | 20 / 33 ms |
| Input to photon, p50 / p99 | 30 / 45 ms | 35 / 50 ms | 50 / 80 ms |
| Frame work, p50 / p99 | 4 / 8 ms | 6 / 8.3 ms | 12 / 16.6 ms |
| Panel open, p50 / p99 | 16 / 50 ms | 20 / 66 ms | 50 / 100 ms |
| Search to first results, p50 / p99 | 16 / 50 ms | 20 / 66 ms | 40 / 100 ms |
| 1M-row scroll, frame p99 | 8.33 ms | 8.33 ms | 16.67 ms |
| Hot reload, constant, p50 / p99 | 100 / 400 ms | 150 / 400 ms | 300 / 1000 ms |
| Hot reload, one module, p50 / p99 | 250 / 1000 ms | 350 / 1000 ms | 800 / 2500 ms |
| Seed thumbnail, fresh, p50 / p99 | 30 / 100 ms | 40 / 130 ms | 120 / 400 ms |
| Graph 5,000 nodes, pan, frame p99 | 8.33 ms | 8.33 ms | 16.67 ms |

**The startup and memory rows clash with the stack.** Electron's empty app measured 279 to 589 MB and started in 153 to 582 ms in the one third-party run, and the spike's gates are 500 MB and 1.5 to 2.5 s. So 400 MB idle and 1.0 s cold with a project open are stretch numbers on web panels. I've kept them as goals. The spike's numbers are the pass line, and the first real run sets the baseline.

`editor-perf` drives a real release build with a pinned fixture, `ref-1m`: 1M rows, 5,000 nodes, 64 seeds, 1M log lines, 100M timeline spans. It refuses to run on a loaded machine, and a refused run isn't a pass. Follow `docs/OPTIMIZED_GAMES.md`: exact source hash, matched rounds, whole-scene evidence.

## Control of the computer

The editor can give real power because one process holds it. Agents never hold keys.

- **Broker.** Every tool call passes through the Core. Grants are scoped and short-lived: path set, verb, host, expiry, who granted it.
- **Tiers,** each with its own approval: read, edit in worktree, run in sandbox, network by domain, outside the project, machine control. Machine control is off by default.
- **Defaults.** Write: the agent's own worktree. Read: the project. Credential folders are refused outright.
- **Protected paths,** never auto-approved: `.git/hooks`, agent config, MCP config, grant files, shell profiles.
- **Taint.** Once a session reads web or foreign-repo content, network narrows and publish verbs need a person. No full prevention of prompt injection exists, so this removes the way data leaves.
- **Never delegated.** Wallet signing, publishing and credential entry. KEEL already says agent grants never authorise signing.
- **Sandbox.** Seatbelt on Mac, bubblewrap on Linux. Windows is the weak spot: no agent tool is confirmed on AppContainer, so plan for WSL2 first. Shell sandboxes don't cover file tools, MCP servers or hooks, so the broker must.
- **Audit log.** Append-only, local, per person: who, which agent, what, under what grant, with what result.
- **Approvals show** the exact command, resolved path and diff. Prompt fatigue is the enemy, so group low-risk items.
- **A person keeps real power too.** Run a shell, point at any folder, drive Blender, flash a device. Same broker, with you as the grantor.

## Working together

Research: [collab-memory-harness](research/collab-memory-harness.md), [bridge-and-memory-found](research/bridge-and-memory-found.md).

### Live editing

- **Text:** one Loro text per Molten file, behind a small C shim. Eg-walker's shape suits this: one person typing most of the time, with real branches.
- **Manifests:** last-writer-wins per key, ordered by a logical clock instead of a server. Different properties can't conflict.
- **Binaries:** never in the op log. By content hash, with LFS locks shown as presence.
- **Connection:** peer to peer by default, and KEEL hosts nothing for free users beyond the introduction below. See the table. Peers work offline and merge on reconnect. Text sync is cheap: 10 writers is about 1.3 GB out over 8 hours by arithmetic. Voice and assets are the real bandwidth.
- **Presence** stays out of the log: cursor, selection, camera, open file. Follow mode tracks a person's camera, and any input stops it.
- **Agents appear as participants,** with a badge, a cursor and a named owner.
- **Being in a room isn't a right to run things.** Terminal access and agent grants are separate.
- **No one online means no live copy.** Git holds the lasting copy, so a room needs nothing kept on a server. Someone joining late catches up from any peer.
- Backstitch for Godot is the warning: Automerge merges scrambled property order and broke loading. A merge must output what the loader expects, and plain text with a canonical formatter avoids most of that. Measure on real edit traces first.

**How people connect.** WebRTC direct links, encrypted end to end [from memory]. Electron's own WebRTC, in a helper process, because it already brings mic and video and never blocks the panels.

| Way | Who | KEEL pays for |
| --- | --- | --- |
| Same network | Free | Nothing. Peers find each other locally |
| Direct over the internet | Free | The tiny introduction only: addresses, a few KB, rate limited |
| Pasted invite | Free | Nothing. Works if the introduction is down or removed |
| Your own relay | Free | Nothing. One command, on your own machine |
| Hosted relay | Paying customers | Traffic and a kept copy of sealed batches, so a room survives when everyone's offline |

- Some networks block direct links. Free users then get a plain message and the choices: run a relay, use another network, or work through git. Measure how often this happens in E13.
- Relays never read a project. They hold sealed bytes, and peers compact and check them.
- Every peer sends to every other, so a direct room gets heavy as it grows. Set the free room size from E13's measurements. Six is a guess.
- Pricing is the owner's call later. Nothing free depends on the paid relay.

**Picking the right link.** WebRTC can send reliably, like TCP, or fast and lossy, like UDP. KEEL picks by what's happening.

| What's happening | Sent | Why |
| --- | --- | --- |
| Edits, chat | Reliable, in order | Nothing can be lost |
| Cursors, cameras, selection | Fast, newest wins | An old cursor is worthless |
| Mic | Audio track, fast | A late word is worse than a lost one |
| Camera, shared screen | Video track, only while on | It's the heaviest thing here |
| Watching someone play | Inputs and digests, reliable | The game is deterministic, so your machine runs the same game |
| Files, assets | Reliable, by hash, lowest priority | They wait while anyone is talking or playing |

- **Watching a run is exact.** You see the real game at full quality for a tiny part of video's bandwidth. You can scrub, or fork the moment into a situation. Digests show if your copy drifts.
- **Video is only the fallback,** when a viewer lacks the build, or for a real device or console.
- When the network is tight, the order is mic, then play, edits, cursors, video, files.
- If fast links are blocked, everything runs over TCP through a relay. Edits stay fine, and voice gets worse, and the editor says so.
- Mic and camera are off until you click them, with a clear on-air mark. Sharing a screen shows what's visible first. Agents get no audio or video unless a person turns that on.
- Direct voice works for a small room. Group video needs a media server, so it joins the paid relay, or a LiveKit server you run yourself.

**In the editor.** Calls are panels, not a separate app.

- People, Chat, Voice, each video and each Watch view are normal docked panels. Move, stack, float to a second monitor, or minimise to a small strip along the edge.
- A Watch view is a real viewport pane, the same kind Targets uses.
- Video never sits over the live viewport. It docks beside it, or floats in its own window, like every other panel.
- A minimised panel keeps the call going, but stops decoding video, so it costs almost nothing. Hidden panes draw nothing.
- Voice controls stay in the bottom bar, with a shortcut to mute and optional push to talk.

### Git

**Files on disk are the truth. The live layer is a faster way to reach the next commit. Anyone can ignore it and use plain git.** Zed's Delta went to public beta on 2026-09-16 with this same shape, commits as checkpoints.

1. Every file has a stable id, so renames survive concurrent edits.
2. A checkpoint picks a version, writes files, runs the formatter, and writes a tree to `refs/keel/live/<branch>` with git plumbing. It never touches your index.
3. A git note stores version to commit. A test replays ops and must get the same tree hash.
4. A pull diffs against the last bridge point and applies as ops authored `git:<sha>`. Same text makes no ops, so round trips are idempotent.
5. Live branches map to git branches.
6. Each agent gets a live branch (from E13) and, when it needs a shell, a real worktree.
7. After a merge, run the parser and compiler. CRDTs converge, and that doesn't make the code correct.

Canonical output: one formatter, its version pinned. No clock, locale or machine paths. Don't format per keystroke, since concurrent formatters fight. At a checkpoint the formatter's diff is one op. A `keel` merge driver uses Molten's own parser. `.gitattributes` can't make a clone run a program, so the editor sets it up per clone, with consent.

Attribution: ops carry author, agent, model and session. Commits carry `Co-Authored-By`. Line-level data goes in git notes, following Git AI. Prompts stay private unless you opt in.

### Sharing agents: the bridge

Two systems, both [private].

| System | Good at | Missing |
| --- | --- | --- |
| Technomancy AI Bridge, `medium/bridge`, Rust | Outbound long-poll, per-site tokens, budgets, usage ledger. Studio's queue speaks this wire, and names `keel-editor` as a client | Streaming, tools, sessions. People sharing with people. Currently not running, last exit 78 |
| Agorix codex-bridge | Real sharing: grants, pools, caps by capability tag, usage buckets that park an instance near its limit | Only Codex executes. Quiet since July |

**Recommendation:** three roles, built in order.

1. **Own seat, local tools.** No bridge. Covered by the harness.
2. **Serve Studio.** The editor pairs as `keel-editor` with `bridge:serve`. Mostly exists.
3. **Ask a remote seat.** Tools stay local, and the remote is a planner, as Agorix does. This needs `bridge:ask`, a job per model turn, streaming and usage rollups.

**Sharing starts with results, not seats.** A team can share an agent's session, branch, memory and costs with no terms problem, and can pool an API key with a budget. **Seat sharing waits for your terms answer.** As read today, Anthropic says third parties may not route requests through plan credentials for their users, and bars making an account available to others. OpenAI says app-server auth has never been permitted for commercial or hosted services. Google calls third-party access a violation. I make no legal call, and I'd ask each provider in writing. The Technomancy side has a public resume chat on a seat, and the Agorix grants look like the same question.

The UI must always say which seat a prompt runs on, who pays, what's left, and that the other machine's owner can read it.

Fix before reuse: the plain Claude rung passes no tools-off flag although a comment says it does, the Codex path sets no sandbox, and `/usage` and `/config-push` have no pairing check.

### Memory

**Use Markdown files in git, with a local SQLite index (FTS5, then a pinned sqlite-vec). No LangChain.**

| | |
| --- | --- |
| Personal | `~/.keel/memory/`, never leaves your machine unless you share it |
| Team | `memory/team/*.md` in the repo. One fact per file, so merges don't conflict |
| Agent notes | Proposals. A person approves anything entering team memory |
| Index | Local, disposable. Delete it and it rebuilds. Never committed |
| Access | One MCP server plus a memory-tool handler, so every provider sees one store |

Each note has front matter: author, agent, session, source, date, status, supersedes. Keyword search works with no model, and `grep` works with no KEEL. Embeddings stay out of git. Add vector search only when traces show keyword search missing. Notes from untrusted content carry a taint mark, since memory is a lasting injection path. Secrets are refused before write.

**LangChain, honestly.** You suggested it, and your other projects use it. It would add a store interface, extraction helpers and durable graphs. It has no C++ library, doesn't run offline by itself, and gives no attribution, reviewable team memory, plain-tool reading or git merging. It would add a Python or Node sidecar to a native core. One small prompt that proposes a note covers extraction, through whichever agent is running. If a durable multi-step job appears later, LangGraph can run beside it. Today's KEEL desktop already does reviewed notes in SQLite, and Agorix's scope, owner and visibility model is the one to copy.

## Visual language

Warp is the base, themed as KEEL Studio. The editor uses Warp at compact density and at its quiet end, with Studio's colours, fonts, 2 px corners, KEEL logo and uppercase buttons. Warp's specimen pages are made to show off, and an editor isn't. This replaces the earlier Heat idea. The mockup follows this section, and it doubles as a test of Warp's customisation: see [weft-warp](research/weft-warp.md).

**The sweep means someone else did this.** Warp's left-to-right sweep marks anything an agent or teammate changes, so what's happening now is readable at a glance. Your own edits never animate, and rows, fields and panels respond at once. The one exception is action buttons, which use Warp's frame button and its hover sweep. The click itself fires at once. Warp needs a way to keep the sweep off rows and fields.

**A tool, not a web page.** Panels dock edge to edge with 1 px lines. There are no floating cards, pills or shadows on panels. The menu bar, shortcuts and context menus are real. The picture gets the space, and heavy panels draw on the GPU.

- **Type:** Keel Text for UI, Keel Display for titles, DM Mono for values and code, as in Studio. Keel Text's punctuation fades at small sizes, so punctuation falls back to a system face in panels.
- **Density:** 4 px grid, 22 to 28 px rows, 11 to 13 px text, 1 px lines rather than gutters. Dense by default with a comfy mode. Warp's compact control stop starts at 24 px, so this needs a denser stop.
- **Colour:** Studio's near-black neutrals, `#4553e6` for fills and `#8d9bff` for text and sweeps, through Warp's tokens. Neutral chrome, so scene colour reads true. Colour is never the only signal, and every state also has a mark or word. Agent hues stay apart from state hues.
- **Motion:** 0 ms under the hand. 50 ms hover, 100 ms menus, 150 ms panels, 200 ms docking, Warp's sweep for an agent or teammate change arriving, shortened if it distracts. Motion never delays input. Reduced motion turns wires to static marks.
- **Icons:** Lucide, plus our own for seed, pin, fix, recipe, cook and agent, with labels on by default.
- **Cursors:** our own full set, in the KEEL look, for everything in the editor.
  - Basics: pointer, hand, text, wait, not allowed, resize in each direction, dock and drag.
  - Viewport: orbit, pan, zoom, move, rotate, scale, pivot, snap.
  - Tools: select, eyedropper, pixel pencil, fill, node wire, scrub.
  - Each tool shows what a click will do, such as a small + when adding.
  - They're real system cursors, set by the OS, in both the panels and the native viewport. A drawn cursor that follows the mouse would lag, so we never use one.
  - Each has 1x, 2x and 3x images and follows the system's cursor size. A setting switches back to system cursors, for people who need them.
  - Teammates and agents appear as coloured cursors drawn in the view, with a name, and never replace yours.
  - Extensions can add their own, and a game's own in-game cursors stay separate.
- **First run:** a running world, not an empty scene. Starters and a prompt. Every empty panel states one next action with a button.
- **Keyboard:** mouse-complete and keyboard-complete. Pick shortcuts once, with Unity and Unreal keymaps offered. Blender's keymap fight shows the cost of changing later.

## Feel at home on each system

The inside of the editor looks like KEEL everywhere. The frame around it, and how it behaves, follows the computer it's on. The rule is to use the system's own piece wherever one exists, and never draw a fake one.

| Thing | Mac | Windows | Linux |
| --- | --- | --- | --- |
| Close, minimise, maximise | Red, yellow, green dots, top left | `-`, box, `x`, top right | Follow the user's desktop. They can move them, so use the system's own title bar |
| Menus | In Mac's bar at the top of the screen | Inside the window | Inside the window |
| Main shortcut key | Cmd | Ctrl | Ctrl |
| Redo | Cmd+Shift+Z | Ctrl+Y and Ctrl+Shift+Z | Ctrl+Shift+Z and Ctrl+Y |
| Settings | KEEL menu, Cmd+comma | File menu, Ctrl+comma | Edit or app menu, Ctrl+comma |
| OK and Cancel order | Cancel, then OK on the right | OK, then Cancel | Follow the desktop: GNOME like Mac, KDE like Windows |
| Closing the last window | App keeps running | App quits | App quits |
| Snap and full screen | Green dot, full-screen spaces | Hover maximise for Snap Layouts | The desktop's own snapping |
| Open and save dialogs | Mac's own | Windows' own | The desktop's own, through its portal |
| Show a file | Reveal in Finder | Show in Explorer | Open containing folder |
| Scrolling | Trackpad momentum, pinch to zoom, thin bars that fade | Mouse wheel steps, visible bars | Follow the desktop |
| Text and shortcuts on screen | Key symbols such as ⌘ and ⇧ | Words such as Ctrl+Shift | Words such as Ctrl+Shift |
| Install | Signed `.dmg`, app in Applications | Signed installer, Start menu | AppImage and `.deb` first, Flatpak later |

The Mac and Windows rows are from memory of each system's guidelines, so check them against Apple's and Microsoft's guides in E2. Linux has no single design, and GNOME and KDE differ, so the rule there is to follow the desktop rather than copy one look.

Electron supports most of this: native Mac menus and window dots, the Windows title bar overlay that keeps Snap Layouts, and system dialogs. Three pieces are ours to build:

- **One action table.** Each command lists its label and shortcut per system, so menus, tooltips and the command palette all agree.
- **One dialog part** that orders its buttons for the system.
- **A system setting in Weft and Warp,** so panels can adapt without separate code.

Unity and Unreal keymaps stay optional, on top of each system's defaults.

## What to avoid

| Trap | From |
| --- | --- |
| Binary graph files | Blueprints |
| Blocking compiles, whole-world reloads | Unity, Unreal |
| Silent loss of play edits | Unity |
| Hidden override exceptions | Unity |
| One-way detach | Figma, Godot |
| Matching by display name | Figma |
| Undo as each tool's duty | Unity |
| Checkpoints with holes | Claude Code, Cursor |
| Approval on every step, or countdowns | Practitioner reports, Ludus |
| Paying for small direct edits | v0 |
| Live previews with no budget | TouchDesigner |
| Fake precision. Costs name their kind: measured or estimated | Blender, Unity |

## Unknowns

- Nobody has published sandbox reset times for column tables, so the testing speed targets are guesses until E5T.
- Nothing here ran. All targets are proposals. The mockup's target budgets are measured gate results, and its editor timings are samples.
- The mockup uses frames and `ship.mol` lines from the private test-bed game [private]. Remove or replace them before any public push.
- Several research claims rest on search excerpts or memory, and each note marks them. Blender's own docs refused reads.
- Windows testing uses the owner's PC, confirmed online 2026-11-01 with an RTX 3080 Ti and UHD 770. It still needs CMake and clang. No real Linux machine is confirmed.
- Figures from vendors are claims. Editor startup and memory comparisons are weak.
- This doc reads `from`, `fix` and `screen` as they stand at `968be99`, plus the pipeline and M7 branches. Those keep moving.
