# Molten capture

The E3 capture interface supports headless shots, recordings and tape replay
when the installed Molten build provides these commands:

```sh
molten shot ./game --at 0,60,600 --size 640x360 --exact -o ./captures --json
molten record ./game --from 0 --to 60 --every 2 --fps 30 -o ./clip --json
molten shot ./game --tape ./session.tape --at 60 -o ./replay --json
```

Entry is a project directory or `.mol` file. Shot defaults to tick 0, size to
640x360 and target to native. Record produces PNG frames and an APNG clip.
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
