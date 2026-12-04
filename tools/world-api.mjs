// Start a world host, optionally with trusted extension modules from outside the game.
import { createServer } from "node:http";
import { timingSafeEqual } from "node:crypto";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { parseArgs } from "node:util";
import { openWorldApi } from "../packages/plugins/src/world-api.mjs";
import { registerShapeCalls } from "../packages/plugins/src/world-client.mjs";
import { createLoader } from "../native/generate/web/keel-loader.mjs";

const { values } = parseArgs({ options: {
  host: { type: "string", default: "127.0.0.1" }, port: { type: "string", default: "8787" },
  state: { type: "string" }, database: { type: "string" }, wasm: { type: "string" }, extension: { type: "string", multiple: true },
  origin: { type: "string", multiple: true },
  help: { type: "boolean" },
} });
if (values.help) {
  console.log("KEEL_WORLD_TOKEN=... node tools/world-api.mjs [--database world.sqlite | --state world.json] [--extension file.mjs] [--origin https://game.example] [--host 127.0.0.1] [--port 8787] [--wasm keel_generate_web.mjs]");
  process.exit(0);
}
const key = process.env.KEEL_WORLD_TOKEN;
if (!key) throw new Error("Set KEEL_WORLD_TOKEN for this world host");
const credential = Buffer.from("Bearer " + key);
const port = Number(values.port);
if (!Number.isInteger(port) || port < 0 || port > 65535) throw new RangeError("Invalid port");
const wasm = values.wasm ? pathToFileURL(resolve(values.wasm)) : new URL("../native/build/wasm/generate/keel_generate_web.mjs", import.meta.url);
const { default: create } = await import(wasm.href);
const loader = await createLoader({ module: await create(), storage: "none", profile: JSON.stringify({
  format: "keel-target@1", id: "world-host", route: "offchain", generate: "live", forms: ["wasm"],
}) });
const api = await openWorldApi({ stateFile: values.state, databaseFile: values.database, allowedOrigins: values.origin, authorize(req) {
  const supplied = Buffer.from(req.headers.authorization ?? "");
  return supplied.length === credential.length && timingSafeEqual(supplied, credential) && "world-owner";
} });
let generate;
for (const path of values.extension ?? []) {
  const plugin = await import(pathToFileURL(resolve(path)).href);
  if (plugin.register) await plugin.register(api, { loader });
  if (plugin.generateShape) {
    if (generate) throw new Error("Only one default shape provider can serve shape.generate");
    generate = plugin.generateShape;
  }
  if (!plugin.register && !plugin.generateShape) throw new Error("Extension needs register or generateShape: " + path);
}
registerShapeCalls(api, { identify: (node) => loader.addShape(node), generate });
const server = createServer(api.handle);
server.listen(port, values.host, () => console.log(JSON.stringify({ host: values.host, port: server.address().port, path: "/keel" })));
async function stop() { server.close(); await api.close(); }
process.once("SIGINT", stop);
process.once("SIGTERM", stop);
