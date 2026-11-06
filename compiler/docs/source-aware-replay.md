# Counterfactual input re-simulation

This editor-link protocol resimulates recorded physical input on a separate fresh candidate App. It does not prove that changed code reproduces the old world. Core owns both processes and pins each response to its current project, revision and run. No key or signing is involved: producer identity comes from that owned link and Core's retained receipt, not from a freely supplied file hash.

## Describe and export

```
engine {"command":"engine.replaySession","run":1,"args":{"schema":"keel-replay-session-request@1","tape":"/absolute/new/session.tape"}}
engine {"command":"engine.replaySession","run":2,"args":{"schema":"keel-replay-session-request@1"}}
```

The first request is sent to the paused accepted App. It atomically creates a new file, never replaces an existing path, and exports the current tick-zero recording through the ordinary tape writer with the effective level bytes forced into it. Ordinary `w` may omit those bytes and is not the producer export. Preserve any existing recording unchanged. The second request is a read-only candidate descriptor; the export does not change the world either. A complete recording from tick zero, valid identities, actual level bytes and no pending level/tuning edit are required. The versioned `keel-replay-session-response@1` contains `ok` and `result` with `schema:keel-replay-session@1`, `tick`, `prefixBoundary` (recorded pad count), `paused`, `startMode` (`manual` or `replay`), `source`, `render`, `startSha256`, effective `levelSha256`, numeric `seed`, typed `tunings`, `inputContract`, `proof`, and `tapeSha256` (null without export). The export's tape proof may be false because it embeds level bytes even when the live session has proof true.

Core pins the producer receipt and file hash to the accepted run before requesting a candidate. Preserve accepted binary, level, process, frame stream, save directory, IPC and build resources; give the candidate separate instances of each. On refusal, late error, timeout, exit, cancellation, owner/revision change or obsolete ACK, discard the candidate and retain the accepted resources. Commit only a current-owner success ACK at the requested tick, with the expected digest and prefix. The native side does not promise candidate rollback after mutation.

## Candidate preparation and input policy

Launch the candidate in the accepted `startMode`. For manual Play set `KEEL_NO_REPLAY=1` even when the build contains a selected replay cue. If the descriptor's seed differs from the accepted seed, send the ordinary `seed N` command at tick zero, await `Seeded N`, and obtain a new candidate descriptor; verify the seed, mode, actual start, effective level and input contract against the producer before proceeding. A candidate must remain paused, unedited and at tick zero, with actual start equal to its launch start. Ordinary `l` can change the actual start and is not candidate preparation.

`inputContract` is SHA-256 of UTF-8 `keel-physical-pad@1\n`, `manual\n` or `replay\n`, followed by each entry in the host input binding list populated from the actual App `buttons()` at fresh start, in returned order: decimal bit, space, lowercase hex UTF-8 key, space, hex pad binding, space, hex label, newline. The same versioned codec and binding contract are required independently of source and render identities. The host must change this codec version whenever physical pad encoding or binding interpretation changes. This conservative policy fixes the desktop pad codec and actual bindings without deriving a contract from edited source text. It permits game logic changes that preserve these inputs; it does not claim the changed game interprets inputs identically. Only exact `[]` initial inputs are supported in v1. Recorded sized taps use the existing draw/tap path; unsized taps or a tap at the target tick are refused. Recorded tunings use the actual typed tuning API and incompatible keys/values are refused; accepted values are retained. The strict parser refuses malformed inputs rather than coercing them.

## Re-simulate

```
engine {"command":"engine.counterfactual","run":3,"args":{"schema":"keel-counterfactual-request@1","tape":"/absolute/new/session.tape","tapeSha256":"<producer tape sha256>","oldSource":"<producer source>","oldRender":"<producer render>","newSource":"<candidate source>","newRender":"<candidate render>","levelSha256":"<producer effective level sha256>","inputContract":"<producer input contract>","tick":215,"pause":true}}
```

All identity values are 64 lowercase hex digits from the pinned descriptors. The candidate reads the exported file once, enforces its SHA and strict tape parser, checks old identities and embedded effective level against the pinned producer values, and checks actual candidate source/render, start, seed, level and input contract. The trusted Core must pass the pinned producer values; native cannot distinguish fabricated matching claims from the producer response without that process boundary. The requested tick must fit the recorded pads. Pads before the tick and sized earlier taps run through the real App stepping and draw/tap paths; future input is excluded. No old held tables are restored. Ordinary `l` and `L` retain their exact source/render guards.

The `keel-counterfactual-response@1` reply has `command`, `run`, `ok` and either an exact `error` with `candidateDiscardRequired`, or a `keel-counterfactual-result@1` with actual `tick`, full `digest`, `paused`, `proof:false`, old/new source/render, `tapeSha256` and `inputPrefixSha256`. A failure after candidate mutation, including a reported App error after stepping, requires discarding it. `pause:false` resumes after the acknowledged tick.

The prefix hash is SHA-256 of UTF-8 `keel-counterfactual-prefix@1\n`, the lowercase input contract hash, `\n`, then the canonical metadata-free KEEL tape writer output for the consumed pads `[0,T)`, taps strictly before T, seed, exact start bytes, effective level bytes, typed tunings and `proof false`. The writer uses classic locale and its standard float/run encoding. It omits old/new source and render records; the input contract independently identifies the host pad codec and bindings. `proof:false` remains sticky through subsequent `w`, `l`, `S` and `L`; only a genuinely fresh run can discard that history.
