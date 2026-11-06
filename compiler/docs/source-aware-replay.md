# Counterfactual input re-simulation

This is an editor-link operation on a newly launched candidate App. Keep the
accepted App and its original tape until the candidate acknowledges success.

## Read-only session descriptor

Send either line to the relevant actual App (one JSON object per line):

```
engine {"command":"engine.replaySession","run":1,"args":{"schema":"keel-replay-session-request@1"}}
engine {"command":"engine.replaySession","run":2,"args":{"schema":"keel-replay-session-request@1","tape":"/absolute/path/session.tape"}}
```

The `keel-replay-session-response@1` reply has `ok` and, on success, a
`keel-replay-session@1` result with actual `tick`, `paused`, `source`,
`render`, `startSha256`, effective `levelSha256`, `seed`, applied `tunings`
(array of `{key,value}`), `proof`, and `tapeSha256` or null. The level and
start hashes are over the App's own bytes; manual Play's actual `[]` start is
not the unused compiled replay cue. When a tape is supplied, the App reads it
once and requires its exact bytes to equal the current session's canonical
saved recording; the returned SHA-256 binds those bytes to that App's actual
identities, start, seed, level and applied tunings. Obtain this descriptor from
the paused accepted App after `w` and before preparing the replacement.
Descriptor requests never change the world. Missing identities/level bytes,
pending edits, or a tape that is not the session's current saved recording are
refused explicitly. Obtain the candidate's own descriptor from its fresh App.

## Re-simulate

```
engine {"command":"engine.counterfactual","run":3,"args":{"schema":"keel-counterfactual-request@1","tape":"/absolute/path/session.tape","tapeSha256":"<sha256>","oldSource":"<sha256>","oldRender":"<sha256>","newSource":"<sha256>","newRender":"<sha256>","levelSha256":"<sha256>","tick":215,"pause":true}}
```

The trusted editor uses the bound old descriptor's tape/source/render/level
hashes and the candidate descriptor's source/render identities. All six hashes
are lowercase SHA-256 hex. The candidate must be newly started, paused, unedited
and at tick 0. A refusal before mutation reports `candidateDiscardRequired:false`;
a failure during re-simulation reports true, and the editor must discard that
candidate. No rollback of a mutated candidate is promised.

The original file is read once, bounded and hashed, and parsed by the ordinary
strict tape parser. Its source/render must match the trusted old identities;
both must be present. The candidate's identities must match the requested new
identities. Its built level must be available and match the trusted effective
level hash; embedded live-level bytes must also match. Seed and explicitly
recorded frame-zero inputs must match the candidate's actual fresh start.
Each recorded tuning is checked through the candidate's ordinary typed
`keel_tune` path before re-simulation. Unknown keys, invalid values and values
outside the candidate's permitted range are refused without changing its
running world. Accepted values, including values equal to the rebuilt source,
remain recorded in resulting false-proof tapes and state-contained tapes.

The requested tick must be inside the recorded pad stream. Unsized earlier
taps and taps at the target tick are refused. Sized earlier taps use the real
App draw/tap path; pad frames use its ordinary player stepping. Future input is
not imported. This preserves physical inputs but does not promise changed code
interprets them identically. Ordinary `l` and `L` source/render guards remain
unchanged.

Every response has schema `keel-counterfactual-response@1`, the request's
`command` and `run`, and `ok`. Success has a `keel-counterfactual-result@1`
result containing actual `tick`, full App `digest`, `paused`, `proof:false`,
old/new identities, `tapeSha256` and `inputPrefixSha256`. The prefix hash is
SHA-256 of the canonical metadata-free KEEL tape writer's selected pad/tap
prefix with seed, start, any level, recorded tunings and `proof false`.
`pause:false` resumes only after the acknowledged tick. This is a new-source
counterfactual, never proof of the old result. False-proof status survives
saving and reloading both tapes and state-contained tapes.
