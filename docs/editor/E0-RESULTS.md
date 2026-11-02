# E0 results: Electron with Weft against Qt

[private] Names private code and unreleased work. Review before any public push.

Run 2026-11-01. Code is in `editor/e0/`, raw numbers in `editor/e0/results/raw/`.

## Where it stands

**The owner picked Electron with Weft on 2026-11-01,** after trying the rebuilt dock. Gate 11 failed and the rules said the pick moves to Qt, but the owner's feel decides. React on `@weft/ui-core` isn't needed.

- Both test shells run on Mac and Windows. To try them, see [the steps](../../editor/e0/README.md).
- **Every hard gate passes except gate 11.** Windows gate 4 passes only on a stand-in check, explained below.
- **Gate 11 failed.** Electron was not 30% better than Qt on the agent tasks. Qt was a little faster.
- **My recommendation from the gates alone was Qt, unless Electron clearly felt better. It did, apart from docking, which is now rebuilt.** The pick is yours.

## Owner's first try

Electron felt better on smoothness, look, dropdowns and everything except docking, where dragging didn't work. Qt looked bland, but its windows and docking were excellent. The owner said Electron wins if its docking gets as fluid as Qt's.

So the Electron dock was rebuilt after the gates. Panels now drag anywhere, split any pane, snap to the window edges, reorder, tear off into real windows and come back. Drop zones are drawn in a clear window, so they show over the viewport. UI tests pass 10 of 10 on Mac and Windows. **The gates below weren't rerun on the new dock.** Saved layouts are still E2.

The new dock held up, and that outweighs the scoring below.

After the pick, the owner asked for more, now in the test shell:

- Floating windows are full dock areas, so panels lock into them and split them. Dragging a floating window by its title bar moves it live and locks it back in.
- The viewport is an ordinary panel. It drags, tabs, and floats into its own window, where the native picture follows it.
- First pass of the custom cursors: arrow, hand, grab, grabbing, dock, two resize, text and cross, drawn by `editor/e0/shared/cursors/make.py`. They're real system cursors at 1x, 2x and 3x, including over the native viewport. The rest of the design's set and the system-cursor setting are still E2 and E3.

UI tests pass 13 of 13 on Mac and Windows. On Mac a window capture confirmed the picture moves with a floated viewport. On Windows that was checked by tests only, not by eye.

## The two rules disagree

`research/ui-stack.md` says that if gate 11 fails alone, redo the scoring with measured results. `SPRINTS.md` says a hard failure changes the pick. Either way the result here is the same, or close to it:

| Score | Electron | Qt |
| --- | ---: | ---: |
| Before E0, from research | 4.15 | 3.75 |
| Agent score equal, at 4 each | 3.85 | 4.05 |
| Also: Electron View 4 and Start 4, as measured; Parts stays 5 | 4.05 | 4.05 |
| Also: Electron Parts 3, since Weft has no dock, tree or graph yet | 3.85 | 4.05 |

The scores are judgement, not measurement. The design said Qt wins if it matches Electron on agent tasks, and it did.

Reasons to doubt this: gates 10 and 11 were one run of five small tasks, with Sonnet agents running side by side. Electron's times include Playwright start-up. A larger run could move it. Electron still has the lower cost of sharing look and code with the web, which no gate measures.

## Test machines

| Host | Machine | Notes |
| --- | --- | --- |
| Mac | M4 Max, load 10 to 16 during gates | Qt 6.11.1. Not the M3 Pro named in the speed table |
| Windows | i9-13900K, RTX 3080 Ti, 119 Hz, 7680x2160 | Qt 6.8.3, Visual Studio Build Tools |
| Linux | arm64 Docker on `yuna-mbp`, X11 in memory, software drawing | Qt 6.4. No Wayland, no real GPU. Recorded only |

## Gates

Numbers are Electron / Qt. **Hard** gates decide the pick. Times are milliseconds unless noted.

| # | Gate | Limit | Mac | Windows | Linux, recorded only | Result |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Cold start, median of 20 | 1.5 s Mac, 2.5 s others | 273 / 245 | 314 / 286 | not recorded / 28 | Pass |
| 2 | Shell memory after 5 min, MB | 500 | 318 / 113 | 344 / 93 | not measured | Pass |
| 3 **hard** | Frame p99, UI animating | 20 | 17.17 / 17.03 | 8.40 / 8.43 | 24.85 / 29.07 | Pass. Linux misses |
| 4 **hard** | Added click lag against a bare window, p50 | 1 frame | none: 15.2 / 19.6, bare 34.5 | +1.1 / +0.6: 13.4 / 12.9, bare 12.3 | not measured | Pass, see below |
| 5 **hard** | Kill viewport, reconnect, edit kept | 2 s | 35 / 36 | 148 / 39 | 34 / 33 | Pass |
| 6 | Dropdown over viewport works | works | yes / yes | yes / yes | yes / yes | Pass. Dock gap not measured, see below |
| 7 | 100,000 rows, scroll p95 | 16.7 | 9.1 / 17.30 | 10.1 / 17.32 | 16.8 / 17.2 | Qt misses by a hair, see below |
| 8 | 5,000-node graph, p95 | 33 | 9.2 / 16.9 | 10.1 / 16.9 | 16.7 / 16.6 | Pass |
| 9 **hard** | UI tests green in 20 runs | 20 of 20 | 20 / 20 | 20 / 20 | 20 / 20 | Pass |
| 10 **hard** | Fresh agent, tasks done under 15 min | 4 of 5 | 5 / 5 | Mac only | Mac only | Pass |
| 11 **hard** | Electron beats Qt by 30% | 30% | **fail** | Mac only | Mac only | **Fail** |
| 12 | Agent spots a planted viewport bug | yes | yes | Mac only | Mac only | Pass |
| 13 | No GPL in shipped parts | none | see below | not run | not run | Open item |

### Gate 11 detail

| | Electron | Qt |
| --- | ---: | ---: |
| Tasks done | 5 | 5 |
| Time per task, s | 18, 60, 34, 22, 46 | 18, 28, 35, 26, 34 |
| Total time, s | 180 | 141 |
| Total tokens | 336,316 | 346,350 |

I reran every test the agents wrote or copied: 8 for Electron and 9 for Qt, all passing. Task 5 crossed into the viewport process on both.

### Gate 4 detail

- **Mac:** read from the screen, 120 clicks, p50 / p95: bare 34.5 / 42.8, Electron 15.2 / 24.8, Qt 19.6 / 29.3. The shells beat the bare window because it queues frames in its swap chain, so this shows no added lag, not a true speed gain. macOS drops outside clicks, so clicks enter through each app's own queue.
- **Windows:** not the method the gate asks for. The screen couldn't be read because the display was asleep, so the viewport timed click to Present returning. p50 / p95: bare 12.3 / 16.0, Electron 13.4 / 16.2, Qt 12.9 / 16.2. The click goes straight to the viewport window, so this shows the shell doesn't slow the viewport's loop. It leaves out the system's own screen step.
- **To finish:** with the Windows display awake, run `build\viewport\Release\win-latency.exe 120` with each shell open. The `latency-*.json` files in `results/raw/win` are the failed screen reads, with `seen` at 0.

### Other misses

| Item | Note | Owner |
| --- | --- | --- |
| Gate 7, Qt at 17.3 ms | Its test scrolls on a 16 ms timer, so the figure is close to the timer itself. Electron's is paced differently. Treat as a test limit, not proven speed | E2 |
| Gate 3, Linux | Copying frames back is too slow at 960x540 in software. Expected for a fallback, and Linux stays provisional until E17 | E17 |
| Gate 6, dock gap | Measured the size message only: p99 0.4 ms Mac and Windows, 0.9 Linux. The screen gap needs your eye | Owner, by feel |
| Gate 1, Electron on Linux | Result wasn't saved and I didn't find why | E17 |
| Gate 2, Linux | Not measured | E17 |
| Wayland | Not tested | E17 |
| Windows viewport | Stand-in uses Direct3D 11. The spike said to record Windows as Vulkan, but `keel_gpu` isn't in this test. Retest in E3 | E3 |
| Spike day 4 | Code view and chat stream weren't built, since E0 doesn't list them | E2 |
| Sandbox | Electron here has node access in the page, for the test only. Real shell must not | E2 |

### Gate 13 detail

- Weft, Warp, `@weft/ui-core` and Electron are MIT.
- Chromium's licence file includes GPL text, so its list needs a proper review. Electron's bundled ffmpeg is LGPL, from memory, not checked here.
- Qt links Core, Gui, Widgets and Network under LGPL, as shared libraries. No GPL-only parts.
- Viewport links system libraries only.
- Report is from Mac, in `results/raw/mac/licence.txt`. Windows and Linux reports weren't run. Get a legal check on Qt's LGPL terms before shipping.

## How it works

- **Separate viewport:** the shell owns the scene and replays it on reconnect, so killing the viewport loses no edit.
- **Mac:** Metal draws into shared IOSurfaces and a small native add-on shows them from a background thread. The biggest risk in the design held up.
- **Windows:** the viewport is a child window inside the shell's window.
- **Linux:** frames are copied through a shared file.
- **Menus over the viewport:** small child windows on both shells.

## What each shell cost to build

- **Qt** came with docking, an undo stack and fast list views.
- **Weft** needed a local dock, tree, graph and undo. They work, but they're small.
- **Fallback:** React on `@weft/ui-core` wasn't needed, since Weft itself passed the same gates as Electron.

## Owner decisions

Decision 12 is decided: Electron with Weft. For the rest of the table in [DESIGN.md](DESIGN.md), no answer came in, so work moves on the listed recommendations unless you object. Decision 1 stays open until before E8.

## Changes wanted in Weft

Not made. Weft's repo wasn't touched. Added to the list in [research/weft-warp.md](research/weft-warp.md):

1. A denser stop for 22 px rows.
2. Select's floating label off in rows.
3. Style objects only honour kebab-case keys and ignore camelCase with no warning.
4. A compiler binary for Windows and Linux. Today the page is built on Mac and copied.
5. Dock, tree and graph, as the small local versions show the need.

## Left on the Windows PC

Installed with your approval: Visual Studio Build Tools with C++, CMake, and Qt 6.8.3 in `C:\Qt\6.8.3`. The test build is in `C:\Users\chadk\work\editor-e0`. Scheduled tasks and helper files are removed.
