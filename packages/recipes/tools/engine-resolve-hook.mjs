// The resolve hook engine-resolve.mjs registers.
import { existsSync, readFileSync } from "node:fs";
import { dirname, resolve as join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const packages = join(dirname(fileURLToPath(import.meta.url)), "../..");

export async function resolve(specifier, context, next) {
  const m = /^@keel-engine\/([\w-]+)(\/.+)?$/.exec(specifier);
  if (m) {
    const dir = join(packages, m[1]), manifest = join(dir, "package.json");
    if (existsSync(manifest)) {
      const exports = JSON.parse(readFileSync(manifest, "utf8")).exports ?? {};
      const want = m[2] ? `.${m[2]}` : ".";
      let entry = exports[want];
      // (A pattern export, "./schemas/*": the star's match goes into the target's star.)
      for (const [key, value] of Object.entries(exports)) {
        if (entry || !key.includes("*")) continue;
        const [head, tail] = key.split("*");
        if (want.startsWith(head) && want.endsWith(tail) && typeof value === "string") entry = value.replace("*", want.slice(head.length, want.length - tail.length));
      }
      const target = typeof entry === "string" ? entry : entry?.import ?? entry?.default;
      if (target) return { url: pathToFileURL(join(dir, target)).href, shortCircuit: true };
    }
  }
  return next(specifier, context);
}
