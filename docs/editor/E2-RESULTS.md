# E2 results: Core and shell

[private] Names private code and unreleased work. Review before any public push.

Run 2026-11-01. Code is in `editor/core`, `editor/shell` and `editor/perf`. Raw speed numbers are in `editor/perf/results/`.

## Where it stands

**The gate passes everything a machine can check.** Two checks still need a person: hovering the maximise button on Windows for Snap Layouts, and a real trackpad pinch on a Mac. The Linux build ran in a container, not on a real Linux desktop.

| Gate part | Result |
| --- | --- |
| Open a project, undo 1,000 commands from UI and CLI, state matches | Pass on Mac, Windows and Linux |
| `editor-perf` runs on `yuna-mbp` and reports a baseline | Pass |
| A 1M-row table holds its frame target | Pass |
| The system table passes row by row on Mac and Windows | Pass by test, two rows need a person, below |
| A Linux build runs with the system's title bar | Pass in a container |

## Tests

| Machine | Core | Shell |
| --- | --- | --- |
| Mac (this one) | 27 of 27 | 53 passed, 1 Windows and Linux test skipped |
| Windows | 27 of 27 | 53 passed, 1 Mac test skipped |
| Linux (Ubuntu 24.04 container, Openbox, software drawing) | Built, tests not run | 53 passed, 1 Mac test skipped |

The Windows run found a real bug: Core died with the window after a crash. Core now runs detached, so a crash leaves it running and the next launch reconnects, as on Mac.

Linux used the page built on Mac, because Weft's compiler is Mac only so far.

## Speed baseline

`yuna-mbp`, M3 Pro, 5 rounds, load 4 to 6, commit `140fb87`, before Save as and pinch zoom, which aren't in the measured paths. File: `editor/perf/results/MacBook-Pro-3-2026-11-02.json`.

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
| Snap and full screen | Tested | Meets Microsoft's conditions, below; hover not tried | Not tested | **A person on Windows** |
| Open and save dialogs | Tested with the dialog stubbed | Tested with the dialog stubbed | Portal not tried | Pass on Mac and Windows |
| Show a file | Tested | Tested | Tested | Pass |
| Scrolling | Bars tested; pinch tested with made-up events, Flow graph only | Bars tested | Follows the system default | **A person on a Mac trackpad** |
| Text and shortcuts on screen | Tested | Tested | Tested | Pass |
| Install | Not this sprint | Not this sprint | Not this sprint | E17 |

The test swaps the system dialogs for stand-ins, since a test can't click a real one. It checks that Electron's system dialog calls are the ones made. Save project as copies the project, leaves `.keel/local` behind, and carries on in the copy with a fresh history. Pinch zoom works on the Flow graph, which is the only zoomable surface so far.

## Checked against the guides

Read 2026-11-01. Apple pages are the Human Interface Guidelines on the menu bar, alerts and keyboards. Microsoft's dialog and keyboard pages are the Windows 7 design guide, which Microsoft says is not updated but still applies in principle.

| Row | Guide says | Result |
| --- | --- | --- |
| Mac Settings | App menu, Command-comma | Matches |
| Mac Redo | Shift-Command-Z | Matches |
| Mac buttons | Default on the trailing side, Cancel on the leading side | Matches |
| Mac Save as | Shift-Command-S is Duplicate or Save As. Apple prefers the name Duplicate | Key matches. The name stays Save project as, because the editor moves into the copy, which Duplicate doesn't do |
| Windows buttons | OK, then Cancel, right-aligned | Matches |
| Windows Snap Layouts | Maximise button available, Electron 13 or later, minimum width at most 500 | Matches: Electron 44, system-drawn buttons, no minimum width on the main window. Floats are frameless, so they don't get it |
| Windows shortcut text | Ctrl+A form with a plus and no spaces | Matches |
| Windows keys | Ctrl+Shift with a letter is free for less-used commands | Matches for Save project as |

**Not settled by the pages read:** Windows Redo keys, Settings in the File menu, Ctrl+comma, and the words Reveal in Finder and Show in Explorer. The table keeps them as common practice. Mac closing-last-window and scrolling weren't checked either.

**Gap found:** Microsoft's guide wants an Alt access key on every menu item. The in-window menu has none yet.

## Known limits

- Floating windows have no system frame on Linux.
- The in-window menu has no Alt access keys.
- Bare keys 1 to 8 work in the page, but aren't menu shortcuts.
- `editor/shell` still uses `editor/e0` for the viewport, native add-on and cursors.
- Two shells open at once failed to open a window in one test run. Not looked into.
- Overlays over the live viewport wait for E3. By default the viewport shows HTML frames.
- `keel-editor@1` tables are plain files so far. Arrow tables and the shared memory ring aren't proven under load.
- The views still show sample data, labelled as such.
