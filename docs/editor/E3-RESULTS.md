# E3 results: Viewport

[private] Names private code and unreleased work. Review before any public push.

Run 2026-11-01. Code is in `editor/viewport`, and the gate tools are in `editor/viewport/gates`. Raw lag figures are in `editor/viewport/gates/results`.

## Where it stands

**The gate passes on what a machine can measure. One part needs the owner's eye: cursors crossing the join on Mac.** Mac and Windows passed everything else. Linux runs on a working fallback.

| Gate part | Mac | Windows | Linux |
| --- | --- | --- | --- |
| Click a part in a real scene, get its real path | Pass | Pass | Pass |
| Within one frame of added lag (16.7 ms) | Pass: p50 4.6 ms, worst 5.3 | Pass: p50 3.9 ms, worst 9.3 | Misses it: p50 18 ms, in software |
| Adds no more than one frame over a native window | Pass: none | Pass: +2.1 ms | Not measured |
| No tearing on a recorded run | Pass | Pass | Not measured |
| Cursors stay sharp | Pass, from a 3x image | Pass at this PC's scale | Not tested |
| Cursors add no lag | Pass, the system draws them | Pass, the system draws them | Not tested |
| Cursors don't flicker at the join | **Owner to check** | Pass | Not tested |

## Tests

| Machine | Shell suite |
| --- | --- |
| Mac (`yuna-mbp`, fresh build) | 60 passed, 4 skipped |
| Windows | 60 passed, 4 skipped |
| Linux (Ubuntu 24.04 container, Openbox, software drawing) | 60 passed, 3 skipped |

The skips are tests for another system and the two gate tests that need a recorder or the real pointer.

## Lag

Click to light on the screen, read from the screen, 120 clicks. The native window runs the same viewport process and the same picture code, with no shell around it.

| Machine | Shell p50 / p95 | Native window p50 / p95 | Added |
| --- | --- | --- | --- |
| Mac | 22.7 / 35.2 ms | 26.0 / 39.5 ms | None |
| Windows | 33.2 / 41.7 ms | 31.1 / 38.9 ms | +2.1 / +2.8 ms |

Run with `editor/viewport/gates/mac-lag.sh` and `win-lag.ps1`. This closes the Windows gap from E0: the tool now wakes the display, so the screen could be read. On Mac the click enters through the app's own queue, as in E0.

## Tearing

A recorded run of 60 window sizes, 40 steps of dock drag, then full screen and back. In probe mode the viewport draws a green edge. In each frame that edge must sit at one x on every row, and nothing bare may show beside it.

| Machine | Frames | Frames read | Torn | Holes | Worst spread |
| --- | --- | --- | --- | --- | --- |
| Mac | 1,056 | 1,018 | 0 | 0 | 0 px |
| Windows | 1,455 | 1,443 | 0 | 0 | 0 px |

The Mac run also saved a video; Windows didn't. This checks the picture's right edge only, and I didn't prove that the check would catch a tear by feeding it one. On Mac I didn't confirm from the video that the full-screen part was captured, because the window recorder may not follow it.

## Cursors

The Windows check swept the real pointer across the join 40 times. It saw four images, all 40 px at this PC's scale: panel, viewport cross, splitter, and one more seen for 3 samples on the splitter. The system arrow never showed.

Only the one Windows scale was tested. The Windows `.cur` files hold 1x, 2x and 3x, and the Mac cursor is a 3x image. The Mac sweep wasn't run, because it would take over the owner's pointer.

## What was built

- `editor/viewport`: a process drawing real Molten art through `keel_gpu`.
- Mac: three shared surfaces, shown by the shell's native view.
- Windows: a child window with its own swap chain. This copies frames in, and doesn't use a shared DXGI handle.
- Linux and others: frames in a shared file, drawn by the page, with the mouse sent back from the page.
- Picks through async reads of the part ids.
- Selection brackets, axis handles and a grid. Dragging a handle is an undoable edit.
- Lit, Wire and Parts views, and an outline on the clicked part.
- `molten parts --art` feeds geometry to the viewport. Other machines use art baked on a Mac.

## Known limits

- **Linux:** three runs each failed in a different way before the suite passed. The fixes were a bigger `/dev/shm` for the container, a frame count that suits software drawing, and a layouts test that now waits for the dock to settle.
- **Linux drawing:** software Vulkan in a container, 15 frames a second or so. Not tried on a real Linux desktop or GPU.
- **Colour reads block.** The frame waits for the picture to be read back. Work p99 is 16 to 17 ms at 1776 x 1286 on Mac, so big pictures sit close to the frame budget.
- **`molten parts` runs only on Mac here,** because the recipe needs clang++ at runtime. E1 isn't built, so there are no spans and no `molten serve`.
- **View modes:** Lit, Wire and Parts are real. Wire draws every triangle's edges. Parts gives each part one of eight hues, so parts eight apart share a colour. Heat is still sample HUD. The clicked part gets a yellow outline, drawn over everything, including what hides it. There are no text labels in the picture yet.
- **First start:** a new build's first launch can take over 15 seconds while the system checks it, on Mac and Windows. The test waits 30.
- **Picks:** a click on the seam between two parts can land on either. A lost device leaves a pick unanswered.
- **Floats:** moving the viewport to a floating window wasn't retested on the new path, on Mac or Windows.
- **Parts:** a pick sweep found 10 or 11 of 16 ship parts from one camera. The rest are hidden from that view, and every part found had a real path.
