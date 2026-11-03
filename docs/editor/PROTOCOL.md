# keel-editor@1

[private] The contract between the Core, the shell, the `keel` CLI and later MCP. Version 1 grows by adding. Nothing here is renamed without a new version.

## Connecting

- Core runs one per open project: `keel-core --project <dir>`.
- It listens on `127.0.0.1` on a free port, and writes `.keel/local/core.json`: `{ "port", "token", "pid", "protocol": "keel-editor@1" }`, readable only by the user.
- Local TCP, because Node has no Unix sockets on Windows.
- Each message is one line of JSON-RPC 2.0. The first call must be `session.hello { token, actor, client }`. Anything else closes the connection.
- `actor` is who's acting, such as `you`, `agent:art` or `cli`. It decides whose undo stack an op joins. `client` is free text for logs.
- If `core.json` names a live process, a new Core refuses to start. If that process is gone, it takes over.

## Calls

| Method | Params | Result |
| --- | --- | --- |
| `session.hello` | `token, actor, client` | `protocol, project, head` |
| `state.get` | `path?` | value at `path`, or everything |
| `state.digest` | none | `head`, plus SHA-256 of canonical state |
| `op.set` | `path, value, group?` | `op` |
| `op.delete` | `path, group?` | `op` |
| `op.group.begin` | `label` | `group` |
| `op.group.end` | `group` | `op` count |
| `history.undo` | `actor?` | undone op ids, `conflicts` |
| `history.redo` | `actor?` | redone op ids |
| `history.list` | `limit?, before?` | ops, newest first |
| `history.heads` | none | every branch tip |
| `labels.get` / `labels.set` | `key, text` | labels |
| `layout.list` / `layout.get` / `layout.save` / `layout.delete` | `name, layout` | names or layout |
| `table.open` | `name` | `file, schema, rows` |
| `table.page` | `name, from, count` | rows as JSON, for tests and the CLI |
| `ring.open` | `name` | `file, capacity, stride` |
| `core.stats` | none | ops, memory, uptime |
| `core.shutdown` | none | flushes and exits |

Errors use JSON-RPC's `error` with a stable string in `error.data.code`, such as `no_path` or `nothing_to_undo`.

## Events

Sent as JSON-RPC notifications to every client: `op.applied { op, by }`, `history.moved { head }`, `layout.changed { name }`, `labels.changed`.

A client updates its view from these events only, so panels, CLI and agents can't disagree.

## State

State is one JSON document. A path is a `/` list of keys, such as `objects/ship/engine_heat`. In E2 it's stored as `scene.json` at the project root. Molten source takes over in E5.

An object with a `shape` member is drawn from that node by `keel_shapes`: `{ shape, params?, facets?, at?, yaw? }` or `{ op, k?, parts }`, as packages/shapes takes it (docs/SHAPES.md). Its `pos`, `yaw` and `scale` place it like any object. To change one parameter, set the whole `objects/<id>/shape`, so an undo puts back the node it replaced.

## Op log and undo

- Every change is an op: `{ id, parent, actor, group, at, path, before, after }`.
- Ops append to `.keel/local/ops.jsonl`. Each line is flushed before the event goes out. A crash loses nothing that was announced.
- The log is a tree. `parent` is the op this one followed. Undo moves `head` back and writes a new inverse op, so history never truncates.
- A new op after an undo starts a branch from there. `history.heads` shows all tips.
- Undo covers only the calling actor's own ops, newest first. A group undoes as one.
- If another actor has since changed the same path, that op isn't undone. It's returned in `conflicts`, and nothing else in the group changes.
- Redo replays the actor's undone ops until they make a new op.
- `state.digest` is the same for any client at the same head.

**Settled while building Core:**

- If an actor's ops are at the tip, undo moves `head` back. If another actor's ops sit above them, the inverse op goes on top and becomes `head`.
- One conflicting op refuses its whole group: `undone` is empty and `conflicts` lists why. That entry leaves the actor's undo stack, so they can't get stuck behind it. Redo returns `conflicts` too.
- "Same path" includes parents and children of that path.
- Arrays are single values, so `tags/0` is `no_path`. A key can't contain `/`. Setting under a missing parent is `no_path`. The root can't be set.
- An absent `before` or `after` is left out, because `null` is a real value. The first op's `parent` is `0`.
- Ops also carry `head`, `label`, `undoes`, `redoes` and `batch`, so recovery can drop a half-written group undo whole.
- Canonical state for the digest is compact JSON with sorted keys and shortest round-trip numbers.
- `.keel/local/scene.mark.json` records digests for crash recovery. If `scene.json` changed while Core was down, your file wins: the log moves to `ops.<ms>.jsonl` and history restarts. Edits while Core runs are overwritten at the next save, until a file watcher arrives.

## Project files

| File | Use | In git |
| --- | --- | --- |
| `scene.json` | State, formatted with sorted keys | Yes |
| `.keel/labels.json` | Renamed panels, tabs and groups | Yes |
| `.keel/layouts/<name>.json` | Saved workspaces | Yes |
| `.keel/local/` | Op log, `core.json`, tables, rings | No |

Core adds `.keel/local/` to `.gitignore` if it isn't there.

## Fast data

Files in `.keel/local/` mapped by Core and read by clients. Electron can't map memory directly into a page, so the shell reads with positioned reads of the part it needs.

**Ring.** One writer. A 64-byte header of little-endian `u64`: `seq, capacity, stride`, and slots after it. The writer fills slot `seq % capacity`, then bumps `seq`. Readers recheck `seq` after copying, and drop anything overwritten.

**Ring reader rule:** a slot is good only if `n + capacity > seq`. Files are `rings/<name>.ring`.

**Table.** Files are `tables/<name>.table`. Columns in Arrow's memory layout: fixed-width values packed in order, strings as `i32` offsets plus UTF-8 bytes, no nulls in version 1. A one-line JSON header at the start, padded to 64 bytes, gives `rows`, and each column's `name, type, offset, data_offset`. This isn't Arrow's IPC file format, which needs a dependency this doesn't yet justify.
