// Open a built page in one real browser, wait for what it publishes in the verified child frame, and hand it back.
// playwright-core isn't a dependency of the engine: PLAYWRIGHT_CORE names a checkout of it, so a run needs no install or download.
import { createRequire } from "node:module";
import { createServer } from "node:http";
import { readFileSync } from "node:fs";
import { extname, join, posix } from "node:path";

const require = createRequire(import.meta.url);
const pw = require(process.env.PLAYWRIGHT_CORE ?? "/Users/ravonus/dev/keel-sdk/node_modules/.pnpm/playwright-core@1.62.0/node_modules/playwright-core");

const TYPES = { ".html": "text/html", ".js": "text/javascript", ".mjs": "text/javascript", ".wasm": "application/wasm", ".json": "application/json" };

/** A plain static server for one folder, with the headers a test asks for. */
export function serve(dir, headers = {}, posted = () => {}) {
  return new Promise((done) => {
    const server = createServer((req, res) => {
      if (req.method === "POST") { const parts = []; req.on("data", (c) => parts.push(c)); req.on("end", () => { res.writeHead(200); res.end(); posted(Buffer.concat(parts).toString()); }); return; }
      const path = posix.normalize(decodeURIComponent(req.url.split("?")[0]));
      try {
        const body = readFileSync(join(dir, path === "/" ? "index.html" : path));
        res.writeHead(200, { "content-type": TYPES[extname(path)] ?? (path === "/" ? "text/html" : "application/octet-stream"), "cache-control": "no-store", ...headers });
        res.end(body);
      } catch { res.writeHead(404); res.end(); }
    });
    server.listen(0, "127.0.0.1", () => done({ url: `http://127.0.0.1:${server.address().port}/`, close: () => server.close() }));
  });
}

/** engine: "chrome" (the installed browser), "chromium", "firefox" or "webkit". */
export async function launch(engine, { headed = false, executablePath, args = [] } = {}) {
  if (engine === "firefox") return pw.firefox.launch({ headless: !headed, ...(executablePath ? { executablePath } : {}) });
  if (engine === "webkit") return pw.webkit.launch({ headless: !headed });
  const chromeArgs = ["--enable-unsafe-swiftshader", "--ignore-gpu-blocklist", "--disable-frame-rate-limit", "--disable-gpu-vsync", ...args];
  if (engine === "chromium") return pw.chromium.launch({ headless: !headed, args: chromeArgs });
  return pw.chromium.launch({ headless: !headed, args: chromeArgs, ...(executablePath ? { executablePath } : { channel: "chrome" }) });
}

/** Load a page in a fresh context and wait until `name` is set on globalThis in some frame. Returns its value, with load times. */
export async function open(browser, url, name, { timeoutMs = 240000, before } = {}) {
  const context = await browser.newContext({ viewport: { width: 1280, height: 720 } });
  const page = await context.newPage();
  const logs = [];
  page.on("console", (m) => { if (m.type() === "error") logs.push(m.text().slice(0, 400)); });
  page.on("pageerror", (e) => logs.push(String(e).slice(0, 400)));
  if (before) await before(page);
  const t0 = Date.now();
  await page.goto(url);
  const deadline = t0 + timeoutMs;
  try {
    for (;;) {
      for (const frame of page.frames()) {
        const got = await frame.evaluate((key) => { const v = globalThis[key]; return v === undefined ? undefined : JSON.parse(JSON.stringify(v)); }, name).catch(() => undefined);
        if (got !== undefined) {
          const child = await frame.evaluate(() => ({ now: performance.now(), parts: globalThis.__KEEL_PARTS__ ? JSON.parse(JSON.stringify(globalThis.__KEEL_PARTS__)) : null }));
          if (process.env.WEB_PARTS_SHOT) await page.screenshot({ path: process.env.WEB_PARTS_SHOT });
          return { result: got, parts: child.parts, wallMs: Date.now() - t0, logs };
        }
      }
      if (Date.now() > deadline) throw new Error(`${name} never appeared on ${url}\n${logs.join("\n")}`);
      await new Promise((r) => setTimeout(r, 100));
    }
  } finally {
    await context.close();
  }
}
