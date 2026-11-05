# Molten capture

The E3 capture interface supports headless shots, recordings and tape replay
when the installed Molten build provides these commands:

```sh
molten shot ./game --at 0,60,600 --size 640x360 --exact -o ./captures --json
molten record ./game --from 0 --to 60 --every 2 --fps 30 -o ./clip --json
molten shot ./game --tape ./session.tape --at 60 -o ./replay --json
```

Entry is a project directory or `.mol` file. Shot defaults to tick 0 and target to native. Native/browser size defaults to
640x360; console size follows the actual raster. Record produces PNG frames and an APNG clip.
`--exact` requests exact rendering. `--camera NAME` and `--object Kind#key`
select framing and are mutually exclusive. `--tape FILE` replays a saved tape;
`--replay FILE` is its alias. Alternatively `--input FILE` uses a
`molten-replay@1` scripted input. Tape recording is off by default and must be
requested during play. Output is local; `--json` returns the capture summary,
including frame paths, ticks, camera, objects and errors.

Node agents and editors can use `moltenShot`, `moltenRecord`, and
`moltenTapeReplay` from `@keel/sdk/molten-capture`, or MCP tools
`keel-molten-shot`, `keel-molten-record`, and `keel-molten-replay`. Editors can
use these for previews and tests without real input; they do not replace tests
that require real input. See the SDK's `docs/MOLTEN_CAPTURE.md` for inputs,
process limits and error handling. Availability and supported targets depend on
the installed Molten build.

## Targets and replay domains

Native uses the App host. Browser/web uses headless WebGL2 and a sized host draw/readback when available; fixed-size hosts refuse other sizes. NES/SMS/GG use ares video callbacks starting at frame 1. GB/GBC, GBA, MD, SNES, N64, DS and PS1 use the capture tester dispatcher, where frame 0 is the first completed emulator video callback, not simulation tick zero. No target is replaced by a different target's renderer.

The console dispatcher looks in `KEEL_CAPTURE_TESTERS_DIR` for its family binary. Missing binaries are built in capture scratch with `compiler/testers/capture/setup.mjs`; setup needs the pinned family sources and objects and reports what is unavailable. GB/GBC also need the matching owner-local SameBoy boot file under `KEEL_TESTERS_DIR/sameboy`. PS1 needs `KEEL_CAPTURE_PS1_EMULATOR` and `KEEL_CAPTURE_PS1_BOOT` pointing to the owner's local PCSX-Redux and OpenBIOS files. Neither firmware nor licensed code is supplied by capture.

`--input` builds the normal target ROM with a source replay and supplies an entry, input and ROM hash receipt to the dispatcher. The receipt identifies the build inputs; it does not independently prove the complete source graph. `--tape` is separate: GB/GBC accept a ROM-bound SameBoy live tape in game-input-read time; GBA, MD, SNES, N64 and DS accept a ROM-bound `keel-controller-tape@1` in emulator-video-frame time. PS1 and NES/SMS/GG refuse controller tapes. Browser refuses tape, camera and object requests; the T04 console routes refuse camera, object, explicit seed and exact. NES/SMS/GG accept a seed override only when it matches the scripted input. No console exact result is claimed. Native host features depend on the integrated host version. Unsupported targets fail with MOL1501; compiler build diagnostics are retained in the same JSON response.
