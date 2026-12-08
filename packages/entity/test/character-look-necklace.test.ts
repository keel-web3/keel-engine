// The necklace program: seeded primitives, and the chain sim resting where a real chain would on a plain upper body
// (a rounded torso with a shoulder line at 0.47 m and a neck filleted into it), never inside it, and swinging only a
// little about its rest under walking and car motion.
import { test } from "bun:test";
import assert from "node:assert/strict";
import {
  CHAIN_TYPES, ChainSim, clearChainSample, HER_LOOK, HER_NECKLACE, HIM_LOOK, NECKLACE_LENGTHS, chainMesh, contactStrip, lengthName, lookOf, lookStages,
  measureNeckLoop, necklaceKey, seedNecklace, type ChainShell, type NecklaceSpec,
} from "../src/character-look/index.ts";

const smin = (a: number, b: number, k: number) => { const h = Math.max(k - Math.abs(a - b), 0) / k; return Math.min(a, b) - (h * h * k) / 4; };
const rbox = (x: number, y: number, z: number, hx: number, hy: number, hz: number, r: number) => {
  const qx = Math.abs(x) - hx + r, qy = Math.abs(y - 0.27) - hy + r, qz = Math.abs(z) - hz + r;
  return Math.hypot(Math.max(qx, 0), Math.max(qy, 0), Math.max(qz, 0)) + Math.min(Math.max(qx, qy, qz), 0) - r;
};
const cap = (x: number, y: number, z: number) => Math.hypot(x, y - Math.max(0.4, Math.min(0.65, y)), z + 0.012) - 0.054;
const shell: ChainShell = { d: (x, y, z) => smin(rbox(x, y, z, 0.17, 0.2, 0.09, 0.07), cap(x, y, z), 0.05) };
let nz = 0; while (shell.d(0, 0.47, nz) < 0) nz += 0.0005;
let cz = 0; while (shell.d(0, 0.5, cz) < 0) cz -= 0.0005;
const NECK = { notch: [0, 0.47, nz] as const, c7: [0, 0.5, cz] as const, halfWidth: 0.054 };
const friction = () => ({ static: 0.6, kinetic: 0.45 });
const sim = (spec: NecklaceSpec) => { const s = new ChainSim(spec, shell, NECK, { friction }); s.settle(); return s; };

test("necklace: saved recipes, named lengths, seeded primitives", () => {
  assert.equal(HER_LOOK.necklace, HER_NECKLACE);
  assert.equal(HIM_LOOK.necklace, null);
  assert.equal(lengthName(HER_NECKLACE.length), "princess");
  for (const [k, [a, b]] of Object.entries(NECKLACE_LENGTHS)) assert.equal(lengthName((a + b) / 2), k);
  let worn = 0;
  for (let id = 0; id < 400; id++) {
    const n = seedNecklace(id, "f");
    assert.deepEqual(n, seedNecklace(id, "f"));
    assert.deepEqual(lookOf(id, { frame: "f" }).necklace, n);
    if (!n) continue;
    worn++;
    assert.ok(CHAIN_TYPES.includes(n.chain));
    assert.ok(n.length >= NECKLACE_LENGTHS.collar[0] && n.length <= NECKLACE_LENGTHS.opera[1]);
  }
  assert.ok(worn > 150 && worn < 350, `worn ${worn}`);
  // a pinned necklace moves no other field, and only the necklace stage
  const a = lookOf(7, { frame: "f" }), b = lookOf(7, { frame: "f" }, { necklace: HER_NECKLACE });
  assert.deepEqual({ ...a, necklace: null }, { ...b, necklace: null });
  const ka = lookStages(a), kb = lookStages(b);
  assert.equal(ka.material, kb.material); assert.equal(ka.nails, kb.nails); assert.equal(ka.eyewear, kb.eyewear);
  if (necklaceKey(a.necklace ?? null) !== necklaceKey(HER_NECKLACE)) assert.notEqual(ka.necklace, kb.necklace);
});

test("chain sim: princess rests at the notch, a choker higher on the neck, a matinee on the chest; never inside", () => {
  const front = (len: number) => { const s = sim({ ...HER_NECKLACE, length: len }); assert.ok(s.clearance().min >= -1e-5, `clearance ${s.clearance().min}`); assert.ok(s.stretch() < 0.01, `stretch ${s.stretch()}`); return s.curve()[0]!; };
  const ch = front(0.38), pr = front(0.44), ma = front(0.55);
  // princess: the front at or within ~2.5 cm below the notch, on the skin of the upper chest (not into the cleavage)
  assert.ok(pr[1] <= NECK.notch[1] + 0.005 && pr[1] >= NECK.notch[1] - 0.025, `princess front y ${pr[1]}`);
  assert.ok(ch[1] > pr[1] && pr[1] > ma[1], `order ${ch[1]} ${pr[1]} ${ma[1]}`);
  // the back rests at the base of the neck (where it meets the shoulders), above the front, never down the back
  const s = sim(HER_NECKLACE), back = s.curve()[s.n >> 1]!;
  assert.ok(back[1] > pr[1] && back[1] > NECK.c7[1] - 0.04, `back y ${back[1]}`);
});

test("chain sim runtime: frozen rest, small swing under walk and car motion, never below the shell, cheap", () => {
  const s = sim(HER_NECKLACE);
  s.freeze();
  const p0 = s.pendant()!.centre;
  let swing = 0, minClear = Infinity, maxStretch = 0;
  const t0 = performance.now();
  for (let i = 0; i < 1200; i++) {
    const t = i / 60;
    s.step(1 / 60, [Math.sin(t * 2 * Math.PI * 0.9) * 0.6 + (t > 5 && t < 7 ? 3 : 0), Math.sin(t * 2 * Math.PI * 1.8) * 2, t > 12 && t < 13 ? -4 : 0]);
    const c = s.pendant()!.centre;
    swing = Math.max(swing, Math.hypot(c[0] - p0[0], c[1] - p0[1], c[2] - p0[2]));
    if (i % 4 === 0) minClear = Math.min(minClear, s.clearance().min);
    maxStretch = Math.max(maxStretch, s.stretch());
  }
  const perFrame = (performance.now() - t0) / 1200;
  assert.ok(minClear >= -1e-4, `below the shell by ${minClear}`);
  assert.ok(swing > 0.0003 && swing < 0.012, `pendant swing ${swing}`);
  assert.ok(maxStretch < 0.06, `stretch ${maxStretch}`);
  assert.ok(perFrame < 20, `per frame ${perFrame} ms`);   // (a loose bound: shared machines run at load 60+; the measured cost is ~0.1 ms)
  // the cache: a snapshot restores the same rest
  const r = s.snapshot(), t = new ChainSim(HER_NECKLACE, shell, NECK, { friction });
  t.restore(r);
  assert.deepEqual(t.curve(), s.curve());
});

test("chain mesh: links up close, a tube at mid, a fine line far; a contact strip on the shell", () => {
  const s = sim(HER_NECKLACE), c = s.curve();
  const hero = chainMesh(c, HER_NECKLACE, "hero"), mid = chainMesh(c, HER_NECKLACE, "mid"), far = chainMesh(c, HER_NECKLACE, "far");
  assert.ok(hero.ix.length > mid.ix.length * 5 && mid.ix.length > far.ix.length, `${hero.ix.length} ${mid.ix.length} ${far.ix.length}`);
  for (const m of [hero, mid, far]) { assert.equal(m.pos.length, m.nor.length); assert.ok(m.ix.every((i) => i < m.pos.length / 3)); }
  for (const t of CHAIN_TYPES) assert.ok(chainMesh(c, { ...HER_NECKLACE, chain: t }, "hero").ix.length > 0, t);
  const st = contactStrip(c, shell, 0.004);
  assert.equal(st.a.length, st.pos.length / 3);
  // the strip lies on the shell, above it by its lift
  for (let i = 0; i < st.pos.length; i += 3) assert.ok(Math.abs(shell.d(st.pos[i]!, st.pos[i + 1]!, st.pos[i + 2]!) - 0.00015) < 0.0004);
  assert.ok(Math.max(...st.a) > 0.5);
});

test("chain mesh topology: a function of the recipe and the worn length, not of where the chain settled", () => {
  const s = sim(HER_NECKLACE), a = s.curve();
  // (the same loop bunched: its polyline 4% short, as a settle's slack or the solver's stretch leaves it)
  const cx = a.reduce((m, p) => m + p[0], 0) / a.length, cy = a.reduce((m, p) => m + p[1], 0) / a.length, cz = a.reduce((m, p) => m + p[2], 0) / a.length;
  const b = a.map((p) => [cx + (p[0] - cx) * 0.96, cy + (p[1] - cy) * 0.96, cz + (p[2] - cz) * 0.96] as [number, number, number]);
  for (const t of ["hero", "mid", "far"] as const) for (const ch of CHAIN_TYPES) {
    const x = chainMesh(a, { ...HER_NECKLACE, chain: ch }, t, 0, s.worn), y = chainMesh(b, { ...HER_NECKLACE, chain: ch }, t, 0, s.worn);
    assert.equal(x.pos.length, y.pos.length, `${t} ${ch}`); assert.deepEqual(x.ix, y.ix, `${t} ${ch}`);
  }
  assert.equal(contactStrip(a, shell, 0.004, 0.00015, 0.0025, s.worn).pos.length, contactStrip(b, shell, 0.004, 0.00015, 0.0025, s.worn).pos.length);
});

test("a tucked loop retained at the nape stays attached during settling and motion", () => {
  const point: [number, number, number] = [0, .21, -.077];
  const reach = .004;
  const tucked = new ChainSim(HER_NECKLACE, shell, NECK, { friction, napeSupport: { point, reach } });
  const measure = () => {
    const a = tucked.at(Math.round(tucked.n / 2));
    return Math.hypot(a[0] - point[0], a[1] - point[1], a[2] - point[2]);
  };
  tucked.settle(180);
  assert.ok(measure() <= reach + 1e-8);
  tucked.freeze();
  for (let i = 0; i < 100; i++) tucked.step(1 / 60, [Math.sin(i*.08)*4,0,2]);
  assert.ok(measure() <= reach + 1e-8);
  assert.throws(() => new ChainSim(HER_NECKLACE, shell, NECK, { friction, napeSupport: { point, reach: -.1 } }), /Invalid necklace nape support/);
});

test("scene gravity drives measured load on the same supported recipe", () => {
  const unsupportedShell = {d:() => 10};
  const nape = { point: [0,.22,-.07] as [number,number,number], reach:.004 };
  const line = {material:"metal" as const,reviewTensionN:.0001};
  const solve = (g: number) => {
    const chain=new ChainSim(HER_NECKLACE,unsupportedShell,NECK,{friction,napeSupport:nape,line,gravity:[0,-g,0]});
    for(let i=0;i<480;i++)chain.step(1/240,[0,0,0],.91,30);
    return chain.tension();
  };
  const earth = solve(9.81), moon = solve(1.62);
  assert.ok(earth.peakN > moon.peakN);
  assert.ok(earth.overReviewLimit);
});

test("drawn link samples clear the shell between solved chain nodes", () => {
  const plane = { d: (_x: number, y: number) => y };
  const point=clearChainSample([.02,-.001,.04],plane,.001);
  assert.deepEqual([point[0],point[2]],[.02,.04]);
  assert.ok(Math.abs(point[1]-.001)<1e-6);
});

test("physical sizing keeps the same authored length across wearer chart fits", () => {
  const spec = { ...HER_NECKLACE, sizing: "physical" as const };
  const small = new ChainSim(spec, shell, { ...NECK, fit: .83 }, { friction });
  const large = new ChainSim(spec, shell, { ...NECK, fit: 1.18 }, { friction });
  assert.equal(small.worn, spec.length);
  assert.equal(large.worn, spec.length);
  assert.notEqual(necklaceKey(spec), necklaceKey(HER_NECKLACE));
});

test("nape retention supports the back of a normal drape and allows an authored relaxed loop", () => {
  const necklace: NecklaceSpec = { ...HER_NECKLACE, length: .51, pendant: { kind: "none", size: 0, mass: 0 } };
  const napeRetention = { dropM: .006, blendDropM: .030, halfArc: .18 };
  const supported = new ChainSim(necklace, shell, NECK, { nodes: 64, friction, napeRetention });
  supported.settle();
  const rear = supported.at(32), front = supported.at(0);
  assert.ok(rear[1] >= NECK.c7[1] - .0065, String(rear[1]));
  assert.ok(rear[1] > front[1] + .025, String(front[1]));
  assert.ok(supported.stretch() < .01);
  assert.ok(supported.clearance().min > -.001);
  const relaxed = { ...necklace, drape: "relaxed" as const };
  const ordinarySolve = new ChainSim(relaxed, shell, NECK, { nodes: 64, friction });
  const explicitRelaxed = new ChainSim(relaxed, shell, NECK, { nodes: 64, friction, napeRetention });
  ordinarySolve.settle();
  explicitRelaxed.settle();
  assert.deepEqual(explicitRelaxed.snapshot(), ordinarySolve.snapshot());
  assert.notEqual(necklaceKey(necklace), necklaceKey(relaxed));
});

test("putting on a measured chain leaves gravity free to move it along the shell", () => {
  const dressingContour={axisZ:-.012,height:.525,sideDrop:.008,radiusAt:()=>.054};
  const spec:NecklaceSpec={...HER_NECKLACE,length:.51};
  const earth=new ChainSim(spec,shell,NECK,{friction,dressingContour});
  const zero=new ChainSim(spec,shell,NECK,{friction,dressingContour,gravity:[0,0,0]});
  assert.deepEqual(earth.snapshot(),zero.snapshot());
  earth.settle();
  zero.settle();
  assert.ok(earth.at(0)[1]<zero.at(0)[1]-.005);
  assert.ok(earth.clearance().min>-.001);
  assert.ok(earth.stretch()<.03);
  const relaxed={...spec,drape:"relaxed" as const};
  const free=new ChainSim(relaxed,shell,NECK,{friction});
  const configured=new ChainSim(relaxed,shell,NECK,{friction,dressingContour});
  assert.deepEqual(free.snapshot(),configured.snapshot());
});

test("different chain sizes keep their own length on different neck sections",()=>{
  for(const [radius,length,gauge] of [[.041,.36,.0012],[.067,.59,.005]] as const){
    const circumferenceM=measureNeckLoop(0,.517,0,()=>radius);
    assert.ok(circumferenceM!==undefined && Math.abs(circumferenceM-2*Math.PI*radius)<.001);
    const neck={notch:[0,.47,radius] as const,c7:[0,.50,-radius] as const,halfWidth:radius,circumferenceM};
    const section:ChainShell={d:(x,y,z)=>Math.min(
      rbox(x,y,z,.19,.19,.096,.061),
      Math.hypot(x,y-Math.max(.42,Math.min(.68,y)),z)-radius,
    )};
    const dressingContour={axisZ:0,height:.517,sideDrop:.006,radiusAt:()=>radius};
    const chain=new ChainSim({...HER_NECKLACE,length,gauge,sizing:"physical"},section,neck,{friction,dressingContour});
    chain.settle();
    assert.equal(chain.worn,length);
    assert.ok(chain.at(chain.n>>1)[1]>chain.at(0)[1],String(chain.at(0)));
    assert.ok(chain.clearance().min>-.001);
    assert.ok(chain.stretch()<.03,String(chain.stretch()));
  }
});

test("measured chart sizing preserves the chain's ease around different necks", () => {
  const chartCircumferenceM=.398;
  for(const circumferenceM of [.31,.46]){
    const neck={...NECK,circumferenceM,chartCircumferenceM};
    const wearing=(length:number)=>new ChainSim({...HER_NECKLACE,length},shell,neck,{friction}).worn;
    const choker=wearing(.36), collarbone=wearing(.43), longer=wearing(.52);
    assert.ok(choker<collarbone);
    assert.ok(Math.abs(collarbone-circumferenceM-.032)<1e-9);
    assert.ok(Math.abs(longer-collarbone-.09)<1e-9);
    assert.equal(new ChainSim({...HER_NECKLACE,length:.43,sizing:"physical"},shell,neck,{friction}).worn,.43);
  }
});
