// A separate service owns these routes. POST /shape returns a KEEL shape node.
// GET /weather returns JSON to share with games. Only the host holds its service credential.
async function service(path, options = {}) {
  const base = process.env.KEEL_SERVICE_URL;
  if (!base) throw new Error("Set KEEL_SERVICE_URL for the HTTP world extension");
  const headers = { accept: "application/json" };
  if (options.body) headers["content-type"] = "application/json";
  if (process.env.KEEL_SERVICE_TOKEN) headers.authorization = "Bearer " + process.env.KEEL_SERVICE_TOKEN;
  const response = await fetch(new URL(path, base.endsWith("/") ? base : base + "/"), {
    ...options, headers, signal: AbortSignal.timeout(20000),
  });
  if (!response.ok) throw new Error("Upstream service returned " + response.status);
  return response.json();
}

export function generateShape(prompt) {
  return service("shape", { method: "POST", body: JSON.stringify({ prompt }) });
}

export function register(api) {
  api.register("weather.refresh", "Read the service forecast into the shared world.", async () => {
    const weather = await service("weather");
    return { set: { weather }, result: weather };
  });
}
