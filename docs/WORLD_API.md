# Shared world calls

A game, editor agent, webhook worker or another game can call the same world over HTTP. Its host registers
the operations it accepts. A call can run local code, call an external API, or ask an agent for a KEEL shape.
On success the host commits one revision and connected clients receive the changed keys. A named asset
such as `gate` refers to a content-addressed definition. Each game chooses its own rendering and loading policy.

## Start a world

From the engine root, build `keel_generate_web` using the [shape build instructions](SHAPES.md#webassembly-in-a-game-or-web-worker).
Set `KEEL_WORLD_TOKEN` in the host environment. A minimal world supports `shape.define` immediately.

```sh
npm run serve:world -- --database ./world.sqlite --origin http://localhost:5173
```

The default address is `http://127.0.0.1:8787/keel`. Each `--origin` permits one browser origin. The example
host grants one operator token full access. For separate player, service and editor roles, mount
`openWorldApi({authorize, allowedOrigins, databaseFile})` from `@keel-engine/plugins/world-api` on a Node HTTP server.
`authorize(request, operation)` returns a principal or false. For writes, `operation.name` names the registered call.
Use a read-only or specifically scoped credential in a shipped game. Keep the provider credential on the host.

## Plug in a service outside the game

Load any trusted local module using `--extension /path/to/extension.mjs`. A module can export `register(api, {loader})`,
`generateShape(prompt, context)`, or both. `generateShape` returns a KEEL node and enables `shape.generate`.
The included [HTTP extension](../packages/plugins/examples/http-world-extension.mjs) calls two separate service
routes. `GET /weather` returns a JSON value. `POST /shape` receives `{"prompt":"…"}` and returns the shape node itself.

```sh
KEEL_SERVICE_URL=http://localhost:9000 npm run serve:world -- \
  --database ./world.sqlite --extension ./packages/plugins/examples/http-world-extension.mjs
```

To add another kind of call, register a named handler. For example, a service that receives forecast events can
publish a new value directly with `weather.publish`. Its input schema is available to agents through discovery.

```js
import { WorldInputError } from "@keel-engine/plugins/world-client";

export function register(api) {
  api.register("weather.publish", "Set the sky in every connected game.", async (input) => {
    if (!["clear", "rain", "snow"].includes(input?.sky)) throw new WorldInputError("Choose clear, rain or snow");
    return { set: { weather: { sky: input.sky } }, result: input.sky };
  }, { type: "object", required: ["sky"], properties: { sky: { enum: ["clear", "rain", "snow"] } } });
}
```

A handler receives `{principal, revision, get, has}` as its second argument. `has(key)` checks for a key and `get(key)` reads a copy of its value.
Return `{set, remove, result}` using the fields you need. The server commits after the handler succeeds and the
optional state file is saved. Handlers validate their own inputs. For operations with external side effects,
use the service's idempotency support if a caller may repeat an operation after a timeout.

## Call from an agent, game or external server

Install the optional MCP integration with `node tools/plugins.mjs install ./packages/plugins`. Configure
`KEEL_WORLD_URL` (including `/keel`) and `KEEL_WORLD_TOKEN` in the MCP host and restart it.
`keel-world-catalog` discovers the world's methods, `keel-world-state` reads its revision, and `keel-world-call`
submits `{name, input, ifRevision}`. An agent that already has a shape can call `shape.define` directly.

| HTTP request under `/keel` | Result |
| --- | --- |
| `GET /calls` | Method names, descriptions and optional input schemas |
| `GET /state` | Snapshot with `revision` and `values` |
| `POST /calls/shape.define` | Send `{"ifRevision":0,"input":{"slot":"gate","node":{"shape":"gear"}}}` to an empty world |
| `POST /calls/shape.generate` | Send `{"ifRevision":1,"input":{"slot":"gate","prompt":"Make an arch"}}` to the configured provider |
| `GET /updates?after=1` | Wait for changes after revision 1, or receive a snapshot if the cursor has expired |

The demo host takes `Authorization: Bearer <token>`. POST uses `Content-Type: application/json`. On a 409,
read the current state and reconsider the intended edit. A rejected stale request never invokes the handler.

## Consume an update in the engine

```js
import { applyWorldUpdate, worldClient, worldShape } from "@keel-engine/plugins/world-client";

const client = worldClient(worldUrl, { headers: { authorization: "Bearer " + playerToken } });
const values = new Map();
let displayed;
for await (const update of client.watch({ signal })) {
  applyWorldUpdate(values, update);
  const next = values.get("assets/gate");
  if (next === displayed) continue;
  if (next === undefined) {
    removeGate(); // The game's scene removal function.
  } else {
    const id = worldShape(loader, values, "gate");
    const [model] = await loader.load([id + "(format:glb)"]);
    await replaceGate(model.bytes); // The game's asset/scene binding.
  }
  displayed = next;
}
```

`loader` is the existing `createLoader` from `native/generate/web/keel-loader.mjs`. Give it the target profile,
engine WebAssembly module, and optional native-built pack. A C++ game can use its HTTP client for the same
messages, register `definitions/<id>` with `add_shape_source`, verify the resulting ID, and call `engine.get`.
Both clients should pin the desired engine version. A scene that reuses one asset can attach the same mesh
to every placement. Each placement still needs its own transform or deterministic placement rule.

The included authority runs one process per world or shard and serializes writes, including awaited service
calls. It retains 64 recent changes. With `--database`, SQLite commits just the changed keys and revision in one
durable transaction. `--state` writes a complete portable JSON snapshot per edit. Omitting both keeps state in memory.
Run only one writer
for each file. Long polling recovers a client after a disconnect. These measurements and tests cover local world
updates. Capacity, spatial streaming and multi-region replication require a deployment-specific test.
