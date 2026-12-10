export class WorldInputError extends Error {}

// fetch is supplied by browsers, Node or a game's HTTP transport.
export function worldClient(url, { headers = {}, fetch: request = globalThis.fetch } = {}) {
  const base = String(url).replace(/\/$/, "");
  async function send(path, options) {
    const res = await request(base + "/" + path, { ...options, headers: { ...headers, ...options?.headers } });
    const body = await res.json();
    if (!res.ok) throw Object.assign(new Error(body.error), { status: res.status, revision: body.revision });
    return body;
  }
  const updates = (after, signal) => send(after == null ? "updates" : "updates?after=" + encodeURIComponent(after), { signal });
  return {
    calls: (signal) => send("calls", { signal }),
    state: (signal) => send("state", { signal }),
    call: (name, input, ifRevision, signal) => send("calls/" + encodeURIComponent(name), {
      method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ ifRevision, input }), signal,
    }),
    updates,
    async *watch({ after, signal } = {}) {
      while (!signal?.aborted) {
        let change;
        try { change = await updates(after, signal); }
        catch (error) {
          if (signal?.aborted) return;
          if (error.status ? error.status < 500 : !(error instanceof TypeError)) throw error;
          await new Promise((resolve) => setTimeout(resolve, 500));
          continue;
        }
        if (change.values || change.changes?.length) yield change;
        after = change.revision;
      }
    },
  };
}

/** A host supplies the same C++ definition registration used in its game, and optionally an agent callback. */
export function registerShapeCalls(api, { identify, generate }) {
  if (typeof identify !== "function") throw new TypeError("A shape extension needs identify(node)");
  function slotOf(input) {
    if (typeof input?.slot !== "string" || !/^[a-zA-Z0-9_.-]{1,96}$/.test(input.slot)) throw new WorldInputError("Invalid asset slot");
    return input.slot;
  }
  async function define(slot, context, node) {
    let id;
    try { id = await identify(node); }
    catch (error) { throw new WorldInputError("Invalid shape: " + error.message); }
    const key = "definitions/" + id;
    const set = { ["assets/" + slot]: id };
    if (!context.has(key)) set[key] = node;
    return { set, result: { id } };
  }
  const slot = { type: "string", pattern: "^[a-zA-Z0-9_.-]{1,96}$" };
  api.register("shape.define", "Bind a KEEL shape node to a named world asset.", (input, ctx) => define(slotOf(input), ctx, input.node),
    { type: "object", required: ["slot", "node"], properties: { slot, node: { oneOf: [{ type: "object" }, { type: "string" }] } } });
  if (generate) api.register("shape.generate", "Generate a shape using the host's agent and bind it to a world asset.", async (input, ctx) => {
    const slot = slotOf(input);
    if (typeof input.prompt !== "string" || !input.prompt.trim()) throw new WorldInputError("A prompt is required");
    return define(slot, ctx, await generate(input.prompt, ctx));
  }, { type: "object", required: ["slot", "prompt"], properties: { slot, prompt: { type: "string", minLength: 1 } } });
}

/** Update a local Map from a snapshot or the ordered changes sent by watch(). */
export function applyWorldUpdate(values, update) {
  if (update.values) {
    values.clear();
    for (const [key, value] of Object.entries(update.values)) values.set(key, value);
  } else for (const { set, remove } of update.changes) {
    for (const key of remove) values.delete(key);
    for (const [key, value] of Object.entries(set)) values.set(key, value);
  }
}

/** Bind one shared asset to the engine on this device. */
export function worldShape(loader, values, slot) {
  const id = values.get("assets/" + slot);
  const definition = values.get("definitions/" + id);
  if (definition === undefined || loader.addShape(definition) !== id) throw new Error("Missing or mismatched shape: " + slot);
  return id;
}
