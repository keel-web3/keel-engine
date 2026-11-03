// Bundles the views page into tools/dist/ (gitignored). Engine packages resolve to
// their workspace source, linked or not; `keel-modules/<id>` resolves to that module's readable source in a
// keel-modules checkout (KEEL_MODULES, default the sibling ../keel-modules), for the pixel looks.
//   node packages/recipes/tools/build.mjs (look.mjs runs it when the page is older than its source)
import { build } from "esbuild";
import { existsSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, "../../..");
const engine = {
  name: "keel-engine-source",
  setup(b) {
    b.onResolve({ filter: /^@keel-engine\/[\w-]+$/ }, (a) => {
      const file = resolve(root, "packages", a.path.slice("@keel-engine/".length), "src/index.ts");
      return existsSync(file) ? { path: file } : undefined;
    });
    const modules = resolve(process.env.KEEL_MODULES ?? resolve(root, "../keel-modules"));
    b.onResolve({ filter: /^keel-modules\/[\w-]+$/ }, (a) => {
      const file = resolve(modules, "modules/keel-web3/render", a.path.slice("keel-modules/".length), "src/index.ts");
      if (!existsSync(file)) throw new Error(`No ${a.path} in ${modules}: set KEEL_MODULES to a keel-modules checkout`);
      return { path: file };
    });
  },
};
const common = { bundle: true, format: "esm", platform: "browser", target: "es2022", logLevel: "warning", plugins: [engine] };
for (const name of ["views"]) await build({ ...common, entryPoints: [resolve(here, `${name}.ts`)], outfile: resolve(here, `dist/${name}.js`) });
