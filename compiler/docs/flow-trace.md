# Flow trace (keel-flow-trace@1)

A play build (`molten build --play`, any desktop target) can say, while it plays, which of its rules, `on`s and actions ran,
the values on the edges of its logic graph, and the events that fired: one sample per world step, named by the tick the step
made. The ids are `molten graph`'s, and the objects are the Scene's (`objects`), so an editor can light up the graph it already
draws. The trace is off until something asks for it, and asking never pauses, steps, records or changes the game.

A shipping build (no `--play`) has none of it: its generated code is byte for byte what it was before the trace existed.

## Where it lives

| Part | File |
| --- | --- |
| The graph's model, shared with `molten graph` | `compiler/src/flow_graph.hpp` |
| The recorder the rules report to (`molten_trace.hpp`, written into a play build) | `compiler/src/trace_header.cpp` (`kTraceHeader`) |
| The build's graph ids and the C calls (`molten_trace_link.hpp`) | `compiler/src/trace_header.cpp` (`trace_link_cpp`) |
| The hooks in the lowered rules | `compiler/src/lower_cpp.cpp` (only when `Reached::flow` is set: play builds) |
| The desktop host's `trace` line | `native/platform/desktop/src/editor_trace.hpp`, `desktop_main.cpp` |
| Checks | `compiler/test/trace/` (run by `compiler/test/run.mjs`) |

## The graph's ids

`molten graph` now gives each edge an `id` and the graph a `revision`; everything else it prints is unchanged.

- Node: `Kind`, `State`, `Kind.rule.NAME`, `Kind.action.NAME`, `Kind.on.EVENT`, `Kind.on.EVENT(REGION) TRIGGER`. A second
  node with the same id gets `#2`, a third `#3`.
- Edge: `FROM -[TYPE LABEL]-> TO`. LABEL is the field (`reads`, `writes`, `refers`), `field=VALUE` (`transition`), the event
  (`sends`), or nothing (`spawns`, `from`). Example: `Beacon.rule.light -[transition mode=lit]-> Beacon.rule.darken`.
- `revision`: sha256 of `molten-graph@1\n`, then `ID\tTYPE\n` for each node and `ID\n` for each edge, in order. Ids come from
  names only, so `molten fmt` or reordering members keeps them; renaming changes them.

## The link

On the editor link (stdin and stdout of an App started with `KEEL_EDITOR_FRAMES`), one line in, one line out:

```
trace on [JSON]     subscribe. JSON (optional): {"samples":240,"rows":16,"values":256,"events":64,"reads":true}
trace poll [JSON]   take the samples waiting, oldest first. JSON (optional): {"max":60,"app":"…","world":N,"subscription":N}
trace off           unsubscribe
trace               where it stands, and whether this build has a trace ("supported")
```

Every reply is one line, `trace {...}`, and starts with the same fields:

| Field | Meaning |
| --- | --- |
| `schema` | `"keel-flow-trace@1"` |
| `reply` | `on`, `poll`, `off`, `status`, or `ended` (unasked) |
| `ok` | false when refused; `why` says why |
| `app` | 32 hex digits, new each time the App starts: this run of the App |
| `world` | which world it plays, from 1: a fresh start (`g` back, `seed`, the `g` after a `v` or `level`), a loaded state (`L`) or a held or tape state put back makes the next one |
| `subscription` | the current subscription's number, or null |
| `frame` | the ticks the App has played, as the frame file's header says |
| `tick` | the world's own tick now |
| `paused` | whether it's paused |

`trace on` also gives `graph` (`schema`, `revision`, `source`, the node count, the count of edges a trace can name (all but `from` and `refers`), `untracedNodes` and
`unobservedEdges`), `limits` (as taken), and `endedSubscription` (the one it replaced, or null). A refused `trace on` leaves
the old subscription as it was.

`trace poll` gives `samples`, `dropped` (samples that went unread because more than `samples` waited: the oldest go first),
`waiting` (still there for the next poll), `firstSeq`, `lastSeq` and `seq` (the last sample made). A poll naming another `app`,
an old `world` or an ended `subscription` is refused with `"why":"stale: …"`, and takes nothing: a reply for a replaced world
can't be read as this one's.

When the world is replaced or the App exits, a subscription ends with an unasked line:
`trace {"reply":"ended", …, "ended":"replaced: a fresh start from tick 0", "newWorld":3}` or `"ended":"exit"`. Nothing of the old world is
given after it; subscribe again for the new one.

Bounds: `samples` 1–3600, `rows` 0–1024, `values` 0–8192, `events` 0–2048, `max` 1–3600. Anything else is refused.

## A sample

```json
{"seq":12,"frame":412,"tick":412,"stepFrom":411,"stepped":true,
 "nodes":[{"id":"Beacon.rule.tick","type":"rule","checks":3,"runs":3,"objects":["Beacon#0","Beacon#1","Beacon#2"],"moreObjects":0}],
 "edges":[{"id":"Beacon.rule.tick -[writes steady]-> Beacon","type":"writes","count":3}],
 "values":[{"edge":"Beacon.rule.tick -[writes steady]-> Beacon","type":"writes","object":"Beacon#0","valueType":"bool",
            "known":true,"value":true,"was":true,"same":true}],
 "events":[{"node":"Beacon.on.ping","event":"ping","region":null,"object":"Beacon#1","value":{"by":1}}],
 "objects":[{"id":"Beacon#0","kind":"Beacon","key":0,"row":0}],
 "more":{"values":0,"events":0}}
```

- `seq` counts samples from 1 in a subscription. `tick` is the tick the step made (the frame header's tick when it's shown);
  `stepFrom` is the tick the step started from, what `tick` reads inside the rules. `frame` counts the App's ticks played.
- `stepped` is true for a world step. Inputs, actions and sends that come between steps go into the next step's sample; a poll
  between steps closes what came so far as a sample of its own with `stepped: false`.
- `nodes`: each rule, `on` and action that was checked in the step. `checks` counts rows whose condition was tested; `runs`
  counts those that ran. A rule that runs and writes what was already there still runs, and shows as a run with
  `"same":true` on its write: execution is never inferred from a change.
- `edges`: each edge that carried something in the step, with how often. Reads count once per row per edge, and only for rows
  that ran.
- `values`: what was on the edges. `type` is `reads`, `writes`, `transition` (the write that makes another node's
  `when VAR == VALUE` true), `sends` (the event's value) or `spawns`. `valueType` is the field's Molten type (or the event's
  name, or the spawned kind). `known` is false, with `why`, when a value isn't sampled: a spawn's starting values (its row is
  in the next sample's objects). A write has `was` and `same`.
- `events`: each `on` that an event reached, with the event, its region (a region's enter or leave) or null, the row it reached
  and the event's value (null for a region's).
- `objects`: the rows named in this sample, by the Scene's ids: `KIND#KEY` (KEY is the key's JSON, quotes taken off a string),
  `KIND@ROW` for a kind with no key, or the state's name.
- `more` counts values and events that didn't fit `values` and `events`; `moreObjects` counts rows past `rows`. Counts are
  never cut: `checks`, `runs` and edge `count`s are whole whatever the bounds.

## What it doesn't see

- `untracedNodes` and `unobservedEdges` (in `trace on`'s `graph`) list what this build can't report, so an editor can grey them
  instead of reading silence as "didn't run". Today that's: a read edge `molten graph` draws for a field a rule only writes, a
  region `on`'s condition reads, and nodes whose code the play build doesn't reach.
- Reads in a row whose condition failed aren't listed (they're in `checks`).
- `begin` runs before a subscription can exist, so it's never in a sample.
- Flows (screens) and the TypeScript and browser targets aren't traced. The trace is the native desktop App's.

## Pause and step

`p 1` freezes the world: polls then give no new samples. `n` makes exactly one step, so the next poll gives one sample whose
`tick` is the tick it made and `stepFrom` the one before. `p 0` plays on.

## Cost and determinism

Off (the default, and always in shipping builds), each hook is one test of a flag that's false. On, a hook reads the game and
writes only to the recorder: the game's state, tape and digest (`d`) are the same with it on, off or never built in, which
`compiler/test/trace/checks.mjs` checks against a `molten replay` of the same input. The cost of it on is measured in E5's
report.
