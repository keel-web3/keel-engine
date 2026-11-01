import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { pathToFileURL } from "node:url";

// tree-growth and tree-render live in keel-modules. vectors/keel-modules.json pins the bytes the suites were made from: the working file when it
// still matches, else the same bytes from that repo's history, copied out to a temporary folder. Anything else is out of reach.
export async function pinned(root, name) {
  const pin = JSON.parse(readFileSync(join(root, "vectors/keel-modules.json"), "utf8")).files, file = Object.keys(pin).find((f) => f.includes(`/${name}/`));
  let repo = process.env.KEEL_MODULES_DIR ?? null;
  for (let at = root; !repo; at = dirname(at)) {
    if (existsSync(join(at, "keel-modules", file))) repo = join(at, "keel-modules");
    if (dirname(at) === at) break;
  }
  if (!repo) throw new Error("keel-modules isn't reachable from this checkout");
  const sha = (b) => createHash("sha256").update(b).digest("hex");
  const here = join(repo, file);
  if (existsSync(here) && sha(readFileSync(here)) === pin[file]) return import(pathToFileURL(here).href);
  const bytes = execFileSync("git", ["-C", repo, "log", "--format=%H", "--", file], { encoding: "utf8", maxBuffer: 1 << 26 }).split("\n").filter(Boolean)
    .map((c) => { try { return execFileSync("git", ["-C", repo, "show", `${c}:${file}`], { maxBuffer: 1 << 26, stdio: ["ignore", "pipe", "ignore"] }); } catch { return null; } })
    .find((b) => b && sha(b) === pin[file]);
  if (!bytes) throw new Error(`no copy of ${file} at its pinned bytes`);
  const dir = join(tmpdir(), `keel-trial-${pin[file].slice(0, 16)}`);
  mkdirSync(dir, { recursive: true });
  writeFileSync(join(dir, "index.ts"), bytes);
  return import(pathToFileURL(join(dir, "index.ts")).href);
}

const INPUT = { species: "oak", seed: 42, maxNodes: 3000 };
const CYCLE = 90;

/** Species, mixes and frame options: both forms must make the same model and the same frames. */
function compare(js, glue) {
  let checked = 0;
  const same = (p, q, what) => {
    checked += 1;
    const t = (v) => JSON.stringify(v, (_, x) => (ArrayBuffer.isView(x) ? Array.from(x) : typeof x === "number" && !Number.isFinite(x) ? String(x) : Object.is(x, -0) ? "-0" : x));
    if (t(p) !== t(q)) throw new Error(`tree-growth glue differs on ${what}`);
  };
  const inputs = [...js.SPECIES_IDS.map((species) => ({ species, seed: 9, maxNodes: 500 })), { species: "nothing", seed: 3, maxNodes: 300 }, { species: "cherry", seed: 2.5e9 }, { species: "x", seed: 4, maxNodes: 400, mix: { oak: 2, willow: 1, nothing: 3 } }];
  for (const input of inputs) {
    const a = js.growTree(input), b = glue.growTree(input), name = JSON.stringify(input);
    same(a, b, `model ${name}`);
    if (Object.keys(a).join() !== Object.keys(b).join()) throw new Error("model key order");
    for (const [cycle, options] of [[0, {}], [a.cycles * 0.4, { ground: 0.5 }], [a.cycles * 0.9, { grand: true }], [a.cycles + 5, { grand: 0.5 }]]) {
      same(js.treeFrame(a, cycle, options), glue.treeFrame(b, cycle, options), `frame ${name} ${cycle}`);
      same(js.cycleAt(a, cycle, 200), glue.cycleAt(b, cycle, 200), "cycleAt");
    }
  }
  return checked;
}

export default {
  id: "keel-modules/tree-growth",
  suites: ["tree-growth"],
  load: (root) => pinned(root, "tree-growth"),
  kernels: [
    {
      name: "growTree",
      workload: "an oak of up to 3000 internodes",
      make(js, glue, kp) {
        let ready = false;
        return {
          runJs: () => js.growTree(INPUT),
          runWasm: () => glue.growTree(INPUT),
          check: () => compare(js, glue),
          inner: (m) => {
            if (!ready) { const [at, n] = kp.text(INPUT.species); kp.x.kp_grow_prepare(at, n, INPUT.seed, INPUT.maxNodes); kp.x.kp_free(at); ready = true; }
            return kp.x.kp_grow_repeat(m);
          },
        };
      },
    },
    {
      name: "treeFrame",
      workload: "one pose of that oak at cycle 90",
      make(js, glue, kp) {
        const a = js.growTree(INPUT), b = glue.growTree(INPUT), h = kp.x.kp_grown();
        return { runJs: () => js.treeFrame(a, CYCLE), runWasm: () => glue.treeFrame(b, CYCLE), inner: (m) => kp.x.kp_tree_frame_repeat(h, m, CYCLE) };
      },
    },
    {
      name: "cycleAt",
      workload: "one call",
      make(js, glue, kp) {
        const a = js.growTree(INPUT), b = glue.growTree(INPUT), h = kp.x.kp_grown();
        return { runJs: () => js.cycleAt(a, 40, 200), runWasm: () => glue.cycleAt(b, 40, 200), inner: (m) => kp.x.kp_cycle_repeat(h, m, 40, 200) };
      },
    },
  ],
};
