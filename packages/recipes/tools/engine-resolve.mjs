// Lets node load engine packages from their workspace source when they aren't linked into node_modules (a fresh
// worktree): `@keel-engine/<name>` and `@keel-engine/<name>/<entry>` go to packages/<name>, by its exports.
//   node --import ./packages/recipes/tools/engine-resolve.mjs --test packages/recipes/test/*.test.ts
import { register } from "node:module";

register("./engine-resolve-hook.mjs", import.meta.url);
