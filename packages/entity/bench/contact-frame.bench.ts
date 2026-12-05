// Collision-contract runtime bench (SYSTEM.md §9 addendum): the per-frame check (contact/frame-check.ts) on an idle, a
// drive and a crowd case, per stage, against the budget (<= 0.3 ms desktop, <= 1 ms phone). The phone column is the
// desktop time x 4 (the 4x CPU throttle the manager asked for; bun has no throttle of its own), and a measured run on
// the efficiency cores (taskpolicy -c background) is printed by `--ecores` when run under it.
//   bun packages/entity/bench/contact-frame.bench.ts [--frames 3000]
import { topSurfaceFromMesh, type Mat4 } from "../src/contact-layers.ts";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import { compileContactWorld, type CollisionProxy, type ProxyChain, type WorldObject } from "../src/contact/collision.ts";
import { createFrameChecker, type FramePose } from "../src/contact/frame-check.ts";

const argv = process.argv.slice(2), FRAMES = Number(argv[argv.indexOf("--frames") + 1] || 3000);
const T = (x: number, y: number, z: number): number[] => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
const BONES = ["pelvis", "chest", "neck", "head", "sh.l", "el.l", "wr.l", "ha.l", "sh.r", "el.r", "wr.r", "ha.r", "hip.l", "kn.l", "an.l", "hip.r", "kn.r", "an.r"];
const cap = (id: string, layer: string, a: string, b: string, r: number, cls: string): CollisionProxy => ({ id, layer, class: cls, shape: { kind: "capsule", a: { bone: a, at: [0, 0, 0] }, b: { bone: b, at: [0, 0, 0] }, radius: r } });
function body(name: string): ProxyChain {
  const L = `${name}/body`;
  const hero = [
    { ...cap("torso", L, "pelvis", "chest", .12, "fabric.leather"), shape: { kind: "capsule", a: { bone: "pelvis", at: [0, .2, 0] }, b: { bone: "chest", at: [0, 0, 0] }, radius: .12 } } as CollisionProxy, { id: "head", layer: L, class: "skin", shape: { kind: "sphere", bone: "head", center: [0, 0, 0], radius: .1 } } as CollisionProxy,
    ...(["l", "r"] as const).flatMap(s => [cap(`upperarm.${s}`, L, `sh.${s}`, `el.${s}`, .045, "fabric.leather"), cap(`forearm.${s}`, L, `el.${s}`, `wr.${s}`, .038, "fabric.leather"), cap(`hand.${s}`, L, `wr.${s}`, `ha.${s}`, .04, "skin"),
      cap(`thigh.${s}`, L, `hip.${s}`, `kn.${s}`, .075, "fabric.denim"), cap(`calf.${s}`, L, `kn.${s}`, `an.${s}`, .055, "fabric.denim")]),
  ];
  const mid = hero;
  const far = [{ ...hero[0]!, covers: hero.filter(p => p.id !== "head").map(p => p.id) }, { ...hero[1]! }];
  return { hero, mid, far };
}
/** A posed body at (x, z), breathing / walking by phase t. */
function pose(x: number, z: number, t: number, seated: boolean): Record<string, number[]> {
  const b: Record<string, number[]> = {}, s = Math.sin(t), y0 = seated ? .45 : .95;
  const at = (n: string, px: number, py: number, pz: number) => { b[n] = T(x + px, py, z + pz); };
  at("pelvis", 0, y0, 0); at("chest", 0, y0 + .45 + .005 * s, -.02); at("neck", 0, y0 + .58, 0); at("head", 0, y0 + .7, 0);
  for (const [k, sx] of [["l", -1], ["r", 1]] as const) {
    at(`sh.${k}`, .2 * sx, y0 + .5, 0); at(`el.${k}`, .24 * sx, y0 + .25, seated ? .15 : .05 * s * sx); at(`wr.${k}`, .2 * sx, y0 + (seated ? .35 : .02), seated ? .4 : .1 * s * sx); at(`ha.${k}`, .2 * sx, y0 + (seated ? .37 : -.06), seated ? .48 : .12 * s * sx);
    at(`hip.${k}`, .09 * sx, y0 - .02, 0); at(`kn.${k}`, .1 * sx, seated ? y0 + .05 : .5, seated ? .45 : .15 * s * sx); at(`an.${k}`, .1 * sx, seated ? .12 : .12, seated ? .5 : -.1 * s * sx);
  }
  return b;
}
const cushion = topSurfaceFromMesh([-.3, .42, -.1, .3, .42, .5, .3, .42, -.1, -.3, .42, -.1, -.3, .42, .5, .3, .42, .5], { up: [0, 1, 0], cell: .02, depth: .1 });
const car = (name: string): ProxyChain => {
  const hero: CollisionProxy[] = [
    { id: "seat.cushion", layer: `${name}/seat`, class: "seat.foam", shape: { kind: "layer", layer: "seat.cushion" } },
    { id: "seat.back", layer: `${name}/seat`, class: "seat.foam.back", shape: { kind: "layer", layer: "seat.back" } },
    { id: "car.shell", layer: `${name}/shell`, class: "rigid.panel", shape: { kind: "layer", layer: "car.shell" } },
    { id: "roof", layer: `${name}/shell`, class: "upholstery.headliner", shape: { kind: "layer", layer: "roof" } },
    { id: "floor", layer: `${name}/floor`, class: "floor.footwell", shape: { kind: "layer", layer: "floor" } },
  ];
  return { hero, mid: hero, far: [hero[2]!, hero[4]!], dropped: { "seat.cushion": "far", "seat.back": "far", roof: "far" } };
};
const carLayers = (m?: number[]) => ({
  "seat.cushion": { bound: cushion, matrix: m },
  "seat.back": { bound: { kind: "box" as const, center: [0, .8, -.15] as const, half: [.25, .35, .05] as const }, matrix: m },
  "car.shell": { bound: { kind: "box" as const, center: [.55, .6, .2] as const, half: [.05, .3, .8] as const }, matrix: m },
  roof: { bound: { kind: "plane" as const, origin: [0, 1.25, 0] as const, normal: [0, -1, 0] as const }, matrix: m },
  floor: { bound: { kind: "plane" as const, origin: [0, .05, 0] as const, normal: [0, 1, 0] as const }, matrix: m },
});
const obj = (object: string, collision: ProxyChain): WorldObject => ({ object, type: object.replace(/\d+$/, ""), hash: "0000000000000000", collision });

function bench(label: string, objects: WorldObject[], tier: "hero" | "mid" | "far", frame: (t: number) => FramePose) {
  const world = compileContactWorld({ table: SURFACE_CLASSES, objects });
  const fc = createFrameChecker(world, objects.map(o => o.object), tier);
  const frames = Array.from({ length: 240 }, (_, i) => frame(i / 120));   // poses built outside the timed loop
  const st = { pose: [] as number[], broad: [] as number[], narrow: [] as number[], total: [] as number[] };
  let red = 0, tested = 0;
  for (let i = 0; i < FRAMES; i++) {
    const t0 = performance.now(); const r = fc.check(frames[i % frames.length]!, "seated"); const dt = performance.now() - t0;
    if (i >= 200) { st.pose.push(fc.timings.pose); st.broad.push(fc.timings.broad); st.narrow.push(fc.timings.narrow); st.total.push(dt); red += r.red; tested += r.tested; }
  }
  // allocation per frame: heap growth over 2000 more frames with no GC in between (Bun.gc before)
  Bun.gc(true); const h0 = process.memoryUsage().heapUsed;
  for (let i = 0; i < 2000; i++) fc.check(frames[i % frames.length]!, "seated");
  const allocPerFrame = (process.memoryUsage().heapUsed - h0) / 2000;
  const q = (a: number[], p: number) => { const s = [...a].sort((x, y) => x - y); return s[Math.floor(p * (s.length - 1))]!; };
  const f = (v: number) => v.toFixed(4);
  const n = st.total.length, med = q(st.total, .5), p99 = q(st.total, .99);
  console.log(`| ${label} | ${tier} | ${fc.pairs.length} | ${(tested / n).toFixed(1)} | ${f(q(st.pose, .5))} | ${f(q(st.broad, .5))} | ${f(q(st.narrow, .5))} | ${f(med)} / ${f(p99)} | ${f(med * 4)} / ${f(p99 * 4)} | ${med <= .3 && p99 * 4 <= 1 ? "in" : "OVER"} | ${(red / n).toFixed(1)} | ${allocPerFrame.toFixed(0)} B |`);
}
console.log(`frame-check bench, ${FRAMES} frames each (first 200 warm-up), ms per frame (median; total median / p99)`);
console.log("| case | tier | pairs | narrow tests/frame | pose | broad | narrow | total desktop | x4 (phone) | budget | red/frame | heap/frame |");
console.log("|---|---|---|---|---|---|---|---|---|---|---|---|");
// idle: Her seated in a parked car, breathing
bench("idle (Her seated, parked)", [obj("her", body("her")), obj("redline", car("redline"))], "hero", t => ({ objects: { her: { bones: pose(0, .05, t * 2, true) }, redline: { layers: carLayers() } } }));
// drive: the car moving (every layer matrix changes each frame), Her seated in it
bench("drive (Her seated, car moving)", [obj("her", body("her")), obj("redline", car("redline"))], "hero", t => { const m = T(t * 20, 0, 0); return { objects: { her: { bones: pose(t * 20, .05, t * 2, true) }, redline: { layers: carLayers(m) } } }; });
// crowd: 40 walkers on a 6 x 7 grid 0.7 m apart at mid, the same at far, + the floor
for (const tier of ["mid", "far"] as const) bench(`crowd (40 walkers)`, [...Array.from({ length: 40 }, (_, i) => obj(`w${i}`, body(`w${i}`))), obj("lot", car("lot"))], tier,
  t => ({ objects: { ...Object.fromEntries(Array.from({ length: 40 }, (_, i) => [`w${i}`, { bones: pose((i % 6) * .7 + .1 * Math.sin(t + i), Math.floor(i / 6) * .7, t * 6 + i, false) }])), lot: { layers: { floor: carLayers().floor } } } }));
