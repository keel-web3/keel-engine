#!/usr/bin/env node
// Reproductions of the three TS bugs the module trial found. Nothing here fixes them. Each hang runs in its own process with a limit.
//   node tools/web-parts/ts-bugs.mjs
import { spawnSync } from "node:child_process";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
const LIMIT = 5000;
const run = (name, body) => {
  const r = spawnSync(process.execPath, ["--input-type=module", "-e", body], { cwd: root, timeout: LIMIT, encoding: "utf8", killSignal: "SIGKILL" });
  const hung = r.error?.code === "ETIMEDOUT" || r.signal === "SIGKILL";
  console.log(`${name}: ${hung ? `HANGS, killed after ${LIMIT} ms` : `returned, exit ${r.status}: ${(r.stdout + r.stderr).trim().slice(0, 300)}`}`);
};
const at = (p) => JSON.stringify(join(root, p));

run("ui crisp, control (good coverage)", `import { crisp } from ${at("packages/ui/src/index.ts")}; console.log(crisp(new Float32Array(16).fill(0.5), 4, 4).length);`);
run("ui crisp, NaN in cov", `import { crisp } from ${at("packages/ui/src/index.ts")}; const c = new Float32Array(16).fill(0.5); c[5] = NaN; console.log(crisp(c, 4, 4).length);`);
run("ui crisp, cov shorter than w * h", `import { crisp } from ${at("packages/ui/src/index.ts")}; console.log(crisp(new Float32Array(8).fill(0.5), 4, 4).length);`);
const decal = (scale) => `import { rasterize, toGlyphs } from ${at("packages/decal/src/index.ts")}; const inks = [{ light: 0.9, chroma: 0, hue: 0 }]; console.log(Object.keys(rasterize({ kind: "text", inks, font: 0, style: 0, glyphs: toGlyphs("A").glyphs }, { scale: ${scale} })).length);`;
run("decal rasterize, control (scale 4)", decal("4"));
run("decal rasterize, scale Infinity", decal("Infinity"));
run("codec union key order", `import { t, encode, decode, fromJSON, toJSON } from ${at("packages/codec/src/index.ts")};
const s = t.union("kind", { a: t.struct({ x: t.uint(8) }) });
const v = { kind: "a", x: 7 }, viaBytes = decode(s, encode(s, v)), viaJson = fromJSON(s, toJSON(s, v));
console.log("decode", JSON.stringify(viaBytes), "fromJSON", JSON.stringify(viaJson), JSON.stringify(viaBytes) === JSON.stringify(viaJson) ? "same" : "DIFFERENT");`);
