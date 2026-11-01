# Parts on the web

A web build now carries the WebAssembly parts of its dual modules, with the JavaScript beside them. On-chain output doesn't change. Raw results are in `docs/evidence/web-parts/`, and `docs/MODULE-TRIAL.md` holds the Sprint 6 trial this revises.

## What a page does

- `keel build <game> --target web` embeds each part and its glue as verified items. `--no-parts` leaves them out. Dev builds never carry them.
- The verification shell blocks `fetch` in the child frame, so parts are read with `__KEEL_CONTENT__.bytes` and compiled from memory.
- `keel/runtime` can't change, so a loader (`keel-parts/loader`) wraps `KEEL_ENGINE.define`. Overrides reach other modules through `ctx.use`. A module's calls to its own exports stay JavaScript.
- A part that won't start, or traps, is dropped and that module runs JavaScript. `__KEEL_PARTS__` records each module's form and why.
- Parts run on Chromium only. Elsewhere the loader stays on JavaScript, because `camera armPath`, and on WebKit `handheld domeKey`, differ from those browsers' own JavaScript.

## Revised decisions

Same rule as the trial, with Chrome 156 on the PC and on a Mac as the two machines. Eight kernels fell, in `docs/evidence/web-parts/redecided.json`. 24 dual modules became 21.

| Kernel | Why it left | Module |
| --- | --- | --- |
| `camera bonnetCrest` | 1.09x on the PC | stays dual |
| `driver drive` | a NaN's sign differs on x64 Chrome | now JS |
| `import voxelize` | 1.14x on the M4 Max | now JS |
| `studio transformMesh` | 1.01x on the PC | stays dual |
| `tiles importTileAtlas` | 0.99x on the PC | now JS |
| `world namedStream.f` | 0.63x on the PC, slower than JS | stays dual |
| `world worldSeed` | 1.02x on the PC | stays dual |
| `worldgen overworld.block` | 1.10x on the PC | stays dual |

`driver drive` is 2.9x, so it left on the bit rule alone. The other 31 kernels held.

## Whole scene

`packages/keel/test/fixtures/scene` is a test scene, not a game: a level build, then 16 cars driving, a camera, effects, replay hashing and WebGL2 with a GPU wait. 180 warm frames, then 600 measured. 17 parts, 29 modules. Medians, with rounds taking turns.

| Browser | Rounds | Sim ms, on / off | Frame ms, on / off | Level ms, on / off | First frame ms, on / off |
| --- | --- | --- | --- | --- | --- |
| Chrome 156, PC, RTX 3080 Ti | 7 | 0.45 / 0.64 (1.40x) | 0.86 / 0.90 (1.05x) | 423 / 556 | 1020 / 983 |
| Chrome 156, M4 Max | 7 | 0.66 / 0.92 (1.40x) | 1.40 / 1.68 (1.20x) | 790 / 1002 | 1612 / 1616 |
| Stock Firefox 145, PC, gate lifted | 5 | 0.67 / 0.91 (1.35x) | 2.39 / 2.48 (1.04x) | 397 / 574 | 775 / 864 |
| Playwright WebKit 26.5, PC, gate lifted | 3 | 0.79 / 1.10 (1.40x) | 2.07 / 2.38 (1.15x) | 820 / 996 | 3941 / 2590 |

Sim and frame are means, because medians sit on the timers: 100 us in Chrome and 1 ms in Firefox. Load: the PC was 50 to 97% busy with other work, and the Mac's 1-minute load was 9.6 to 15.

The hash `6da29e39` matched in every Chrome run on both machines, with parts, without, and in all three fallback cases. Firefox and WebKit each hold their own hash, on and off. With the gate in place, stock Firefox started no parts: 17 modules ran JavaScript. The scene doesn't hash `armPath`'s result, so that equality says nothing about that kernel.

An earlier run of this scene is void: the cars had no `handbrake` input, so every car was NaN from the first frame, and the numbers looked better than these (1.66x to 2.09x). `scene-frame-final.png` is a final frame.

## Start-up

A page with all 21 parts, ms to `main`, median of 5, parts on / off:

| Browser | Load | Parts' share |
| --- | --- | --- |
| Chrome 156, PC | 747 / 527 | 149 |
| Chrome 156, M4 Max | 640 / 448 | 154 |

Parts start together. In the scene the level build wins back about what the parts cost, so first frame comes out about even. A page that doesn't build a level pays the 200 ms. Page size, scene: 1.14 MB to 1.83 MB. All parts: 1.24 MB to 2.00 MB. Parts repeat libc.

## Kernels

JS time over WASM time for each kernel is in `bench-*.json`. Every kept kernel clears 1.25x in Chrome on the PC, the M4 Max and the M3 Pro. Firefox and WebKit win on most kernels, but `world parseLocks` is 0.38x on Firefox and 0.08x on WebKit. Use stock Firefox numbers only: Playwright's Firefox build lost on nearly everything and isn't representative.

## Rerun

`tools/web-parts/`: `measure.mjs <bench|scene|fallback|all> <engine> <out> [rounds]`, `stock.mjs` and `stock-scene.mjs` for stock Firefox over WebDriver BiDi, `ts-bugs.mjs` for three TS bugs. `WEB_PARTS_UNGATE=1` lifts the gate.
