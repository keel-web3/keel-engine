#!/usr/bin/env node
// The bench in a browser no driver can reach, as installed: node tools/web-parts/stock.mjs <bench dir> <browser path> <out.json> [ms]
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { serve } from "./browser.mjs";

const [dir, exe, out, ms = "60"] = process.argv.slice(2);
const profile = mkdtempSync(join(tmpdir(), "web-parts-"));
let finish;
const posted = new Promise((r) => { finish = r; });
const server = await serve(dir, {}, finish);
const child = spawn(exe, ["-no-remote", "-profile", profile, `${server.url}?post&ms=${ms}`], { stdio: "ignore" });
const body = await Promise.race([posted, new Promise((r) => setTimeout(() => r(null), 1_400_000))]);
writeFileSync(out, JSON.stringify({ job: "bench", browser: "stock", exe, bench: body ? JSON.parse(body) : null }));
child.kill();
await new Promise((r) => setTimeout(r, 1000));
server.close();
await new Promise((r) => setTimeout(r, 3000));
rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
console.log(body ? "ok" : "no result");
