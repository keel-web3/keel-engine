// The TypeScript side of screens, quantize and the depth plan: what native/keel/test/vectors/screen_ops.cpp is held to. A shade
// buffer is drawn from the case's seed on both sides, so the suite carries no picture.

import { SCREENS, SCREEN_IDS, accentCode, createQuantizer, lumsOf, measureScreen, screenForTarget, screenIndex, screenPair } from "../../packages/core/src/index.ts";
import type { LayerScreen, Region, ScreenId } from "../../packages/core/src/index.ts";
import { MATERIAL_FAMILIES, createDepthQuantizer, familyOfMaterial, planDepthDither, solidIndex } from "../../packages/core/src/depth-dither.ts";
import type { DepthDitherSpec, RoleKey } from "../../packages/core/src/depth-dither.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op } from "./tokens.ts";

interface Case {
  width: number; height: number; seed: number; t: number; region?: Region;
  ramps: { key: [number, number]; accent: [number, number]; outside: [number, number]; accent2: [number, number] };
  colours: Array<[number, number, number] | null>;
}
type Layered = Case & { screens: LayerScreen[] };
type Depth = Case & { plan: DepthDitherSpec; roles: RoleKey[]; moved?: boolean };

const slots = (c: Case) => Object.fromEntries(Object.entries(c.ramps).map(([k, [base, len]]) => [k, { base, len }])) as never;
function shades(c: Case, r: () => number) {
  const n = c.width * c.height, L = new Float32Array(n), accent = new Uint8Array(n), layer = new Uint8Array(n), halo = new Uint8Array(n), cyc = new Uint8Array(n);
  for (let k = 0; k < n; k += 1) {
    L[k] = r() * 1.2;
    const a = Math.floor(r() * 3);
    accent[k] = r() < 0.5 ? a : a | (Math.floor(r() * 15 + 1) << 2);
    layer[k] = Math.floor(r() * 5);
    halo[k] = r() < 0.1 ? 1 : 0;
    cyc[k] = r() < 0.15 ? 1 : 0;
  }
  return { L, accent, layer, halo, cyc };
}

const ROWS = (spec: Depth["plan"], roles: RoleKey[]) => {
  const plan = planDepthDither(spec), out: string[] = [];
  // Asked in reverse, the picks must come out the same: a role's pick hangs off its own hash.
  const back = planDepthDither(spec);
  for (const k of [...roles].reverse()) back.index(k);
  for (const k of roles) {
    const i = plan.index(k), R = plan.table[i]!, B = back.table[back.index(k)]!;
    if (B.id !== R.id) throw new Error("a role's pick moved with the order asked");
    out.push(`${i}|${R.id}|${R.steps}|${R.bias}|${R.scale}|${d(R.contrast)}|${d(R.pivot)}|${d(R.gamma)}|${R.phase[0]}|${R.phase[1]}|${R.solid ? 1 : 0}|${d(R.flat)}|${R.why}`);
  }
  return out;
};

export const SCREEN_OPS: Record<string, Op> = {
  "screen.index": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out = new Float64Array(uOf(count!));
    for (let i = 0; i < out.length; i += 1) {
      const light = r() * 1.1 - 0.05, x = Math.floor((r() - 0.5) * 200), y = Math.floor((r() - 0.5) * 200), id = SCREEN_IDS[Math.floor(r() * 13)]!, steps = 2 + Math.floor(r() * 6), bias = Math.floor(r() * 3), len = 3 + Math.floor(r() * 10), mixed = r() < 0.7;
      const lums = new Float32Array(len);
      for (let at = 0; at < len; at += 1) lums[at] = (at + r()) / len;
      out[i] = screenIndex(light, x, y, { id, steps, bias }, len, mixed ? lums : null);
    }
    return [sha(out)];
  },
  "screen.pairs": () => {
    const out = new Float64Array(169);
    SCREEN_IDS.forEach((a, i) => SCREEN_IDS.forEach((b, j) => { out[i * 13 + j] = screenPair(a, b); }));
    return [sha(out)];
  },
  "screen.target": ([w, h, preference]) => { const t = screenForTarget(uOf(w!), uOf(h!), sOf(preference!)); return [s(t.id), u(t.steps), u(t.bias), s(t.family), s(t.band)]; },
  "screen.measure": ([id]) => { const m = measureScreen(SCREENS[sOf(id!) as ScreenId].at); return [u(m.levels), d(m.maxBin), d(m.period), d(m.angle), d(m.r), s(m.lines.join(","))]; },
  "screen.lums": ([colours]) => [sha(lumsOf(JSON.parse(sOf(colours!))))],
  "screen.accent": ([accent, share]) => [u(accentCode({ accent: uOf(accent!), share: share === "u:999" ? undefined : uOf(share!) / 32 }))],
  "screen.family": ([material]) => [s(MATERIAL_FAMILIES.includes(familyOfMaterial(sOf(material!))) ? familyOfMaterial(sOf(material!)) : "?")],
  "screen.quantize": ([text]) => {
    const c = JSON.parse(sOf(text!)) as Layered, r = drawer(c.seed);
    const q = createQuantizer({ width: c.width, height: c.height, screens: c.screens, ramps: slots(c), lums: lumsOf(c.colours) });
    return [sha(q(shades(c, r), c.region ?? null, undefined, c.t))];
  },
  "screen.plan": ([text]) => { const c = JSON.parse(sOf(text!)) as Depth; return ROWS(c.plan, c.roles).map(s); },
  "screen.depth": ([text]) => {
    const c = JSON.parse(sOf(text!)) as Depth, r = drawer(c.seed), buf = shades(c, r), plan = planDepthDither(c.plan), n = c.width * c.height;
    const ids = c.roles.map((k) => plan.index(k)), role = new Uint8Array(n), phx = new Int8Array(n), phy = new Int8Array(n);
    for (let k = 0; k < n; k += 1) { role[k] = ids[Math.floor(r() * ids.length)]!; phx[k] = Math.floor((r() - 0.5) * 8); phy[k] = Math.floor((r() - 0.5) * 8); }
    const q = createDepthQuantizer({ width: c.width, height: c.height, ramps: slots(c), lums: lumsOf(c.colours), plan });
    return [sha(q(buf, c.region ?? null, undefined, c.t, role, c.moved ? phx : null, c.moved ? phy : null))];
  },
  "screen.solid": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out = new Float64Array(uOf(count!));
    for (let i = 0; i < out.length; i += 1) { const light = r() * 1.2 - 0.1, steps = 2 + Math.floor(r() * 6), bias = Math.floor(r() * 3), len = 3 + Math.floor(r() * 10); out[i] = solidIndex(light, { id: "bayer4", steps, bias }, len); }
    return [sha(out)];
  },
};
