import { worldClient } from "./world-client.mjs";

function connection() {
  const url = process.env.KEEL_WORLD_URL, token = process.env.KEEL_WORLD_TOKEN;
  if (!url || !token) throw new Error("Set KEEL_WORLD_URL and KEEL_WORLD_TOKEN in the MCP host");
  return worldClient(url, { headers: { authorization: "Bearer " + token } });
}

const empty = { type: "object", properties: {}, additionalProperties: false };
export const keelPlugin = {
  apiVersion: 1, id: "keel/world", version: "0.1.0",
  instructions: "Use keel-world-catalog to discover this world's calls and their inputs. Read keel-world-state for the current revision. Submit the intended call with that revision. If another edit wins, read the new state before applying the intent again.",
  tools: [
    { descriptor: { name: "keel-world-catalog", description: "List the configured world's callable extensions and input schemas.", inputSchema: empty },
      run: () => connection().calls() },
    { descriptor: { name: "keel-world-state", description: "Read the configured world's current revision and shared values.", inputSchema: empty },
      run: () => connection().state() },
    { descriptor: { name: "keel-world-call", description: "Run a named extension on the configured world at the given revision.", inputSchema: {
      type: "object", required: ["name", "input", "ifRevision"], additionalProperties: false,
      properties: { name: { type: "string", pattern: "^[a-z][a-z0-9.-]{0,95}$" }, input: {}, ifRevision: { type: "integer", minimum: 0 } },
    } }, run: (_context, { name, input, ifRevision }) => connection().call(name, input, ifRevision) },
  ],
};
