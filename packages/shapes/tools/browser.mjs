// The browser's copy of @keel-engine/shapes: each src/*.ts with its types taken out (node:module's stripTypeScriptTypes, so
// every line keeps its place) and its ".ts" imports made ".js". `molten build --target browser` puts these beside a game whose
// level has the editor's shapes, so its page meshes them with no bundler and no network. Checked in; the suite checks them.
//   node packages/shapes/tools/browser.mjs           writes packages/shapes/browser/
//   node packages/shapes/tools/browser.mjs --check   exits 1 when one differs from its source
import { stripTypeScriptTypes } from "node:module";
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const src = resolve(here, "../src");
const out = resolve(here, "../browser");
// module.ts is the package's KEEL manifest, which the page doesn't need (and which reaches @keel-engine/runtime).
const names = readdirSync(src).filter((n) => n.endsWith(".ts") && n !== "module.ts").sort();

export function browserFiles() {
  const files = {};
  for (const name of names) {
    let js = stripTypeScriptTypes(readFileSync(join(src, name), "utf8"), { mode: "strip" });
    js = js.replace(/(from\s+["']\.\/[\w-]+)\.ts(["'])/g, "$1.js$2");
    js = js.replace(/[ \t]+$/gm, "");
    if (/from\s+["'](?!\.\/)/.test(js)) throw new Error(`${name} imports from outside the package: the browser copy can't hold it`);
    files[name.replace(/\.ts$/, ".js")] = `// Generated from packages/shapes/src/${name} by packages/shapes/tools/browser.mjs. Do not edit.\n` + js;
  }
  return files;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const files = browserFiles();
  if (process.argv.includes("--check")) {
    const stale = Object.entries(files).filter(([name, text]) => !existsSync(join(out, name)) || readFileSync(join(out, name), "utf8") !== text).map(([name]) => name);
    const extra = existsSync(out) ? readdirSync(out).filter((n) => !(n in files)) : [];
    if (stale.length + extra.length > 0) {
      console.error(`packages/shapes/browser is stale: ${[...stale, ...extra].join(", ")}: node packages/shapes/tools/browser.mjs`);
      process.exit(1);
    }
    console.log(`packages/shapes/browser: ${Object.keys(files).length} files, as their sources say`);
  } else {
    mkdirSync(out, { recursive: true });
    for (const [name, text] of Object.entries(files)) writeFileSync(join(out, name), text);
    console.log(`wrote ${Object.keys(files).length} files to packages/shapes/browser`);
  }
}
