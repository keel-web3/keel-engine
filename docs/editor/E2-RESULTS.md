# E2 results: Core and shell

[private] Names private code and unreleased work. Review before any public push.

Run 2026-11-01. Code is in `editor/core`, `editor/shell` and `editor/perf`. Raw speed numbers are in `editor/perf/results/`.

## Where it stands

**The gate is not fully passed.** Four of its five parts pass. The system table passes most rows, but three are open, listed below, and the check against the system guides hasn't been done. The Linux build ran in a container, not on a real Linux desktop.

| Gate part | Result |
| --- | --- |
| Open a project, undo 1,000 commands from UI and CLI, state matches | Pass on Mac, Windows and Linux |
| `editor-perf` runs on `yuna-mbp` and reports a baseline | Pass |
| A 1M-row table holds its frame target | Pass |
| The system table passes row by row on Mac and Windows | Open, three rows below |
| A Linux build runs with the system's title bar | Pass in a container |

## Tests

| Machine | Core | Shell |
| --- | --- | --- |
| Mac (this one) | 27 of 27 | 51 passed, 1 Windows and Linux test skipped; core tests rerun after the last fix |
| Windows | 27 of 27 | 51 passed, 1 Mac test skipped |
| Linux (Ubuntu 24.04 container, Openbox, software drawing) | Built, tests not run | 51 passed, 1 Mac test skipped, one commit before the last fix |

The Windows run found a real bug: Core died with the window after a crash. Core now runs detached, so a crash leaves it running and the next launch reconnects, as on Mac.

Linux used the page built on Mac, because Weft's compiler is Mac only so far.

## Speed baseline

`yuna-mbp`, M3 Pro, 5 rounds, load 4 to 6, commit `140fb87`. File: `editor/perf/results/MacBook-Pro-3-2026-11-02.json`.

| Metric | Median | Worst | Line |
| --- | --- | --- | --- |
| Cold start with a project open | 288 ms | 5,277 ms | 2,500 ms |
| Idle memory, all processes | 470.6 MB | 488 MB | 500 MB |
| 1M-row scroll, frame work p99 | 1.3 ms | 1.4 ms | 8.33 ms |
| 1M-row scroll, frame gap p99 | 10.1 ms | 10.3 ms | 12.45 ms |
| Panel open, p99 | 18.4 ms | 18.5 ms | 66 ms |
| 5,000-node graph pan, frame work p99 | 1.2 ms | 1.2 ms | 8.33 ms |
| 5,000-node graph pan, frame gap p99 | 10.3 ms | 10.3 ms | 12.45 ms |

- The 5,277 ms worst cold start is round 1, which also downloaded Electron.
- Idle memory misses the 400 MB target and is within 6% of the 500 MB limit, so the 10% slip rule won't catch growth past it. It needs watching.
- An earlier run at load 5 to 7 also passed on medians but was much noisier: scroll work worst 17.6 ms, panel open worst 275 ms. Its file was lost to a cleanup mistake, so only these figures remain. The table may not hold its target on a busy machine.
- `Chads-MacBook-Pro-3-2026-11-02-forced` is a forced run on a busy Mac and doesn't count.

## System table

"Tested" means a test ran on that system. "Stand-in" means Windows or Linux rules tested through `KEEL_OS`.

| Row | Mac | Windows | Linux | State |
| --- | --- | --- | --- | --- |
| Close, minimise, maximise | Tested | Tested, by the window's settings; not looked at | Tested, frame reported by Openbox | Pass |
| Menus | Tested | Tested | Tested | Pass |
| Main shortcut key | Tested | Tested | Tested | Pass |
| Redo | Tested | Tested | Tested | Pass |
| Settings | Tested | Tested | Tested | Pass |
| OK and Cancel order | Tested | Tested | Stand-in, GNOME or KDE not told apart | Pass on Mac and Windows |
| Closing the last window | Tested | Tested | Tested | Pass |
| Snap and full screen | Tested | Not tested: Snap Layouts need a person to hover | Not tested | **Open** |
| Open and save dialogs | Open built, not run by a test | Open built, not run by a test | Portal not tried | **Open:** no save dialog yet |
| Show a file | Tested | Tested | Tested | Pass |
| Scrolling | Bars tested; no pinch zoom | Bars tested | Follows the system default | **Open:** pinch zoom |
| Text and shortcuts on screen | Tested | Tested | Tested | Pass |
| Install | Not this sprint | Not this sprint | Not this sprint | E17 |

**Also open:** the Mac and Windows rows haven't been checked against Apple's and Microsoft's guides, which DESIGN.md asks for in E2.

## Known limits

- Floating windows have no system frame on Linux.
- Bare keys 1 to 8 work in the page, but aren't menu shortcuts.
- `editor/shell` still uses `editor/e0` for the viewport, native add-on and cursors.
- Two shells open at once failed to open a window in one test run. Not looked into.
- Overlays over the live viewport wait for E3. By default the viewport shows HTML frames.
- `keel-editor@1` tables are plain files so far. Arrow tables and the shared memory ring aren't proven under load.
- The views still show sample data, labelled as such.
