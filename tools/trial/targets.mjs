// resolveTarget is the only computing export the shipped module has. The CGB code (cgb/color, cgb/palette-groups) is reached by subpath and isn't in the bundle a host loads.
const rng = (seed) => () => { seed = (seed + 0x6d2b79f5) | 0; let t = Math.imul(seed ^ (seed >>> 15), 1 | seed); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const AGE = { schema: "keel-age@1", id: "dual-screen", name: "Dual screen", quality: { detail: 2, meshDetail: "high", views: 16, phases: 8, variants: 4, particles: 512 }, renderers: ["program", "frames"], surfaces: 2, stereo: false, input: ["touch", "buttons"] };
const DEVICE = { schema: "keel-device@1", id: "handheld-one", quality: { detail: 1, meshDetail: "medium", views: 8, phases: 8, variants: 8, particles: 256 }, renderers: ["frames"], surfaces: 2, stereo: false, input: ["buttons", "touch", "tilt"], budget: { objectBytes: 1048576, bundleBytes: 4194304, triangles: 20000 } };

const outcome = (f, ...a) => { try { return { v: f(...a) }; } catch (e) { return { e: `${e.name}: ${e.message}` }; } };
const canon = (v) => JSON.stringify(v, (_, x) => (typeof x === "number" && !Number.isFinite(x) ? String(x) : Object.is(x, -0) ? "-0" : x));
const clone = (v) => structuredClone(v);
const BAD = [undefined, null, NaN, Infinity, -1, -0, 0, 1, 2, 3, 1.5, "1", "", true, 2 ** 53, 2 ** 53 - 1, [], {}, "high", "low", "program", "x y", "-a", "a-", "a--b", "é"];

export default {
  id: "keel/targets",
  suites: [],
  port: true,
  kernels: [{
    name: "resolveTarget",
    workload: "one age against one device",
    make(js, glue, kp) {
      const x = kp.x, f = new Float64Array([2, 2, 16, 8, 4, 512, 2, 0, 2, 1, 0, 1, 1, 8, 8, 8, 256, 2, 0, 1, 0, 1048576, 4194304, 1, 20000, 2, 3]);
      const [at, n] = kp.text(["dual-screen", "handheld-one", "touch", "buttons", "buttons", "touch", "tilt"].join("\0"));
      const nums = kp.put?.(f) ?? 0;
      x.kp_resolve_prepare(nums, f.length, at, n);
      x.kp_free(at); x.kp_free(nums);
      return {
        runJs: () => js.resolveTarget(AGE, DEVICE),
        runWasm: () => glue.resolveTarget(AGE, DEVICE),
        inner: (m) => x.kp_resolve_repeat(m),
        check() {
          const g = rng(1999), any = (l) => l[Math.floor(g() * l.length)];
          let count = 0;
          const one = (a, d) => {
            const p = outcome(js.resolveTarget, a, d), q = outcome(glue.resolveTarget, a, d);
            if (canon(p) !== canon(q)) throw new Error(`resolveTarget differs: ${canon(p)} / ${canon(q)}`);
            count += 1;
          };
          const fairQuality = () => ({ detail: any([0, 1, 2, -0]), meshDetail: any(["low", "medium", "high"]), views: 1 + Math.floor(g() * 20), phases: 1 + Math.floor(g() * 20), variants: 1 + Math.floor(g() * 20), particles: any([0, -0, 1, 2 ** 53 - 1, Math.floor(g() * 1000)]) });
          const fair = (base) => { const v = clone(base); v.quality = fairQuality(); v.surfaces = 1 + Math.floor(g() * 3); v.stereo = g() < 0.3; v.renderers = any([["frames"], ["program"], ["frames", "program"], ["program", "frames"]]); v.input = any([[], ["touch"], ["touch", "buttons"], ["buttons", "touch", "tilt"], ["é", "touch"]]); return v; };
          for (let i = 0; i < 20000; i += 1) {
            const a = fair(AGE), d = fair(DEVICE);
            if (g() < 0.5) d.input = [...new Set([...d.input, ...a.input])];
            if (g() < 0.5) { d.surfaces = 4; d.stereo = true; d.renderers = ["frames", "program"]; }
            if (g() < 0.2) delete d.budget.triangles;
            if (g() < 0.1) d.budget.extra = 1;
            one(a, d);
          }
          const paths = [["id"], ["schema"], ["quality"], ["quality", "detail"], ["quality", "meshDetail"], ["quality", "views"], ["quality", "particles"], ["surfaces"], ["stereo"], ["renderers"], ["input"], ["renderers", 0], ["input", 0]];
          for (const path of paths) for (const bad of BAD) for (const who of [0, 1]) {
            const a = clone(AGE), d = clone(DEVICE), o = who ? d : a;
            let at = o;
            for (const k of path.slice(0, -1)) at = at[k];
            at[path.at(-1)] = bad;
            one(a, d);
          }
          for (const key of ["objectBytes", "bundleBytes", "triangles"]) for (const bad of BAD) { const d = clone(DEVICE); d.budget[key] = bad; one(AGE, d); }
          for (const words of [["a\0b"], ["\ud83d"], ["�"], ["", "a"]]) { const a = clone(AGE), d = clone(DEVICE); a.input = words; d.input = [...words, "�"]; one(a, d); }
          const sparse = clone(AGE); sparse.input = [, "touch"]; one(sparse, DEVICE);
          for (const v of [null, undefined, 1, {}]) { one(v, DEVICE); one(AGE, v); }
          const noBudget = clone(DEVICE); delete noBudget.budget; one(AGE, noBudget);
          return count;
        },
      };
    },
  }],
};
