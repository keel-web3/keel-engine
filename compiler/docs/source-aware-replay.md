# Counterfactual input re-simulation

The editor may send a single `engine` JSON line to a newly built candidate App:

```
engine {"command":"engine.counterfactual","run":1,"args":{"schema":"keel-counterfactual-request@1","tape":"/absolute/path/session.tape","tapeSha256":"<sha256>","oldSource":"<sha256>","oldRender":"<sha256>","newSource":"<sha256>","newRender":"<sha256>","levelSha256":"<sha256>","tick":215,"pause":true}}
```

All six hashes are lowercase SHA-256 hex. The trusted editor supplies the
original tape hash and old identities from the accepted session, the new
identities from the candidate build, and the accepted effective level's byte
hash. The candidate must be newly started, paused, unedited and at tick 0;
the editor retains the accepted App until success. It must discard the
candidate after a failure with `candidateDiscardRequired:true`. A failure
before mutation reports false. This contract does not claim transactional
rollback of a candidate that fails during actual simulation.

For a play build, the editor can obtain the candidate identities from an
ordinary tick-zero `w /absolute/candidate-identity.tape` after `record on`;
read its `source` and `render` records. Hash the original accepted tape bytes,
and read its original `source` and `render` records before sending the
request. The trusted level hash is over the actual accepted level file bytes,
not the path or a reconstructed JSON document. Keep that original tape and
accepted App intact until the response has been checked.

The original file is read once, bounded and hashed, and parsed by the ordinary
strict tape parser. The source and render in the tape must match the trusted
old identities; both must be present. The candidate's actual identities must
match the requested new identities. Its built level must be available and match
the trusted level hash; an embedded live level must also match those exact
bytes. Seed and explicitly recorded frame-zero inputs must match the fresh
candidate. The requested tick must lie within the recorded pad stream.

This first policy refuses recorded tunings, unsized taps in the requested
prefix, and taps exactly at the target tick. Sized earlier taps use the regular
App draw/tap path; pad frames use its ordinary player stepping. Future input is
not imported. This preserves physical input semantics but does not promise
that changed game code interprets those inputs identically. Unsupported or
missing provenance is refused; ordinary `l` and `L` source/render identity
checks remain unchanged.

Every `engine` JSON reply has schema `keel-counterfactual-response@1`, the
request's `command` and `run`, and `ok`. Success has `ok:true` and a
`result` of schema `keel-counterfactual-result@1`. It includes actual `tick`,
full App `digest`, `paused`, `proof:false`, old and new identities,
`tapeSha256`, and `inputPrefixSha256`. The prefix hash is SHA-256 of the
canonical KEEL tape writer's metadata-free output for the selected pad/tap
prefix, including its seed, start and any level bytes, with `proof false`.
`pause:false` resumes only after the reported tick has been reached. This is a
new-source counterfactual, never proof of the old result. Resulting saved tapes
and state-contained tapes retain `proof false` after reload. States themselves
are always starting points rather than proofs.

The manager must verify this candidate on real native Apps before publishing
it as a landed editor contract. The separate old App is what makes failure safe
for the user's accepted world; this operation does not replace that App.
