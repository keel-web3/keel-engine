// One authoritative world (or shard) per host. Its trusted extensions can call local code, an agent or an external service.
import { randomUUID } from "node:crypto";
import { readFile, rename, rm, writeFile } from "node:fs/promises";
import { WorldInputError } from "./world-client.mjs";

class HttpError extends Error {
  constructor(status, message) { super(message); this.status = status; }
}
const record = (v) => v !== null && typeof v === "object" && !Array.isArray(v);
const validKey = (key) => typeof key === "string" && key.length > 0 && key.length <= 256;
const jsonCopy = (v) => JSON.parse(JSON.stringify(v));
const reply = (res, status, value) => {
  if (res.destroyed) return;
  res.writeHead(status, { "content-type": "application/json", "cache-control": "no-store" });
  res.end(Buffer.isBuffer(value) ? value : JSON.stringify(value));
};

async function bodyOf(req) {
  if (req.headers["content-type"]?.split(";")[0] !== "application/json") throw new HttpError(415, "Use application/json");
  const chunks = [];
  let length = 0;
  for await (const chunk of req) {
    length += chunk.length;
    if (length > 1024 * 1024) throw new HttpError(413, "Call exceeds 1 MiB");
    chunks.push(chunk);
  }
  try { return JSON.parse(Buffer.concat(chunks).toString("utf8")); }
  catch { throw new HttpError(400, "Invalid JSON"); }
}

async function persist(file, snapshot) {
  const scratch = file + "." + randomUUID() + ".tmp";
  try {
    await writeFile(scratch, JSON.stringify(snapshot), { mode: 0o600, flag: "wx" });
    await rename(scratch, file);
  } finally { await rm(scratch, { force: true }); }
}

/** Mount handle(req,res) on a Node HTTP server. authorize(request, operation) returns a principal or false. */
export async function openWorldApi({ authorize, stateFile, databaseFile, basePath = "/keel", allowedOrigins = [] }) {
  if (typeof authorize !== "function") throw new TypeError("A world needs an authorize function");
  if (stateFile && databaseFile) throw new TypeError("Choose one world storage file");
  const origins = new Set(allowedOrigins.map((value) => new URL(value).origin));
  const database = databaseFile ? await (await import("./world-sqlite.mjs")).openWorldDatabase(databaseFile) : null;
  let revision = database?.revision ?? 0, values = database?.values ?? new Map();
  if (stateFile) {
    let saved;
    try { saved = JSON.parse(await readFile(stateFile, "utf8")); } catch (e) { if (e.code !== "ENOENT") throw e; }
    if (saved !== undefined) {
      if (!record(saved) || !Number.isSafeInteger(saved.revision) || saved.revision < 0 || !record(saved.values))
        throw new Error("Invalid saved world");
      revision = saved.revision;
      values = new Map(Object.entries(saved.values));
    }
  }
  const methods = new Map(), history = [], waiters = new Set();
  let pending = Promise.resolve(), closed = false;
  // All readers of the latest edit receive the same JSON. Encode it only when one asks.
  let latestUpdate;
  function updates(after) {
    if (after === revision) return { revision, changes: [] };
    const firstCursor = revision - history.length;
    if (after >= firstCursor && after < revision) {
      if (after === revision - 1) {
        latestUpdate ??= Buffer.from(JSON.stringify({ revision, changes: [history.at(-1)] }));
        return latestUpdate;
      }
      return { revision, changes: history.slice(after - firstCursor) };
    }
    return { revision, values: Object.fromEntries(values) };
  }
  async function call(name, body, principal) {
    if (closed) throw new HttpError(503, "World closed");
    const method = methods.get(name);
    if (!method) throw new HttpError(404, "Unknown call");
    if (!record(body) || !Number.isSafeInteger(body.ifRevision) || body.ifRevision < 0)
      throw new HttpError(400, "Call needs ifRevision and input");
    if (body.ifRevision !== revision) throw new HttpError(409, "World revision changed");
    const reply = await method.run(body.input, { principal, revision, has: (key) => values.has(key), get: (key) => structuredClone(values.get(key)) });
    if (!record(reply)) throw new Error("A call must return an object");
    const set = jsonCopy(reply.set ?? {}), remove = reply.remove ?? [], result = jsonCopy(reply.result ?? null);
    if (!record(set) || !Object.keys(set).every(validKey) || !Array.isArray(remove) || !remove.every(validKey))
      throw new Error("Invalid world patch");
    if (remove.some((key) => Object.hasOwn(set, key))) throw new Error("A key cannot be set and removed together");
    const change = { revision: revision + 1, set, remove: [...remove] };
    if (stateFile) {
      const snapshot = Object.fromEntries(values);
      for (const key of change.remove) delete snapshot[key];
      // defineProperty also preserves an ordinary JSON key named "__proto__".
      for (const [key, value] of Object.entries(set)) Object.defineProperty(snapshot, key, { value, enumerable: true, configurable: true });
      await persist(stateFile, { revision: change.revision, values: snapshot });
    }
    if (database) database.commit(change);
    for (const key of change.remove) values.delete(key);
    for (const [key, value] of Object.entries(set)) values.set(key, value);
    revision = change.revision;
    latestUpdate = undefined;
    history.push(change);
    if (history.length > 64) history.shift();
    for (const wake of waiters) wake();
    return { revision, result };
  }
  async function handle(req, res) {
    try {
      const url = new URL(req.url, "http://localhost");
      if (closed) throw new HttpError(503, "World closed");
      if (!url.pathname.startsWith(basePath + "/")) throw new HttpError(404, "Unknown endpoint");
      const origin = req.headers.origin;
      if (origin) {
        res.setHeader("Vary", "Origin");
        if (origins.has(origin)) res.setHeader("Access-Control-Allow-Origin", origin);
        else if (origin !== (req.socket.encrypted ? "https://" : "http://") + req.headers.host)
          throw new HttpError(403, "Origin denied");
      }
      if (req.method === "OPTIONS") {
        res.writeHead(204, { "Access-Control-Allow-Methods": "GET, POST, OPTIONS", "Access-Control-Allow-Headers": "Authorization, Content-Type" });
        return res.end();
      }
      const path = url.pathname.slice(basePath.length + 1);
      const name = req.method === "POST" && path.startsWith("calls/") ? path.slice(6) : null;
      const op = name === null ? { kind: "read", path } : { kind: "call", name };
      const principal = await authorize(req, op);
      if (!principal) throw new HttpError(403, "Access denied");
      if (closed) throw new HttpError(503, "World closed");
      if (name !== null) {
        const body = await bodyOf(req);
        const work = pending.then(() => call(name, body, principal));
        pending = work.catch(() => {});
        return reply(res, 200, await work);
      }
      if (req.method !== "GET") throw new HttpError(405, "Unsupported method");
      if (path === "calls") return reply(res, 200, { calls: [...methods.values()].map((m) => m.info) });
      if (path === "state") return reply(res, 200, updates(-1));
      if (path !== "updates") throw new HttpError(404, "Unknown endpoint");
      const cursor = url.searchParams.get("after");
      if (cursor !== null && (!/^\d+$/.test(cursor) || !Number.isSafeInteger(Number(cursor)))) throw new HttpError(400, "Invalid cursor");
      const after = cursor === null ? -1 : Number(cursor);
      if (after === revision && !res.destroyed) {
        await new Promise((resolve) => {
          const wake = () => { clearTimeout(timer); waiters.delete(wake); res.off("close", wake); resolve(); };
          const timer = setTimeout(wake, 25000);
          waiters.add(wake);
          res.once("close", wake);
        });
      }
      reply(res, closed ? 503 : 200, closed ? { error: "World closed" } : updates(after));
    } catch (e) {
      const status = e instanceof HttpError ? e.status : e instanceof WorldInputError ? 422 : 500;
      reply(res, status, { error: status === 500 ? "World call failed" : e.message, revision });
    }
  }
  return {
    handle,
    register(name, description, run, inputSchema) {
      if (!/^[a-z][a-z0-9.-]{0,95}$/.test(name) || typeof description !== "string" || typeof run !== "function" || methods.has(name))
        throw new TypeError("Invalid or duplicate world call: " + name);
      if (inputSchema !== undefined && !record(inputSchema)) throw new TypeError("inputSchema must be an object");
      const info = { name, description };
      if (inputSchema !== undefined) info.inputSchema = jsonCopy(inputSchema);
      methods.set(name, { info, run });
      return () => { if (methods.get(name)?.run === run) methods.delete(name); };
    },
    async close() {
      const first = !closed;
      closed = true;
      for (const wake of waiters) wake();
      await pending;
      if (first) database?.close();
    },
  };
}
