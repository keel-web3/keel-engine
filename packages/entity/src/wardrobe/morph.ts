// Drape by delta (keel.character@1 SYSTEM.md section 6), prototype on the stand-in bodies.
// Each garment program keeps a canonical drape per base body, all on ONE topology (the program's panel counts are
// fixed by a reference cut, only the geometry is re-cut per body). A person's drape:
//   1. blend the canonical drapes of their nearest bases with the person's base weights,
//   2. re-cut the pattern from the person's own measurements (rest lengths, same counts),
//   3. project out of the person's body and run a short local settle (few frames, tethered to the blend),
//   4. residual check (penetration, seam gap, strain); only on failure run the full drape, and log it.
// Pure and fixed-order like the full drape: the same inputs give the same bytes.
import type { BodyMeasurements } from "./measure.ts";
import { buildBody, type Body } from "./body.ts";
import { FABRICS, teeProgram, bomberProgram, TEE_DEFAULT, BOMBER_DEFAULT, type GarmentSpec, type PanelSpec, type Seg, type Side } from "./pattern.ts";
import { buildCloth, drape, projectOut, squishUnder, vertexNormals, weldSeams, orientOutward, type Cloth, type SDF3 } from "./cloth.ts";
import { fitFrame } from "./index.ts";
import { hashF64 } from "./sha256.ts";

export type ProgramId = "tee" | "bomber";
const SKIN = 0.0016;
const SIDES: Side[] = ["bottom", "right", "top", "left"];

/** The same program cut for another body, with the reference cut's vertex counts: one topology for every body. */
export function recount(spec: GarmentSpec, ref: GarmentSpec): GarmentSpec {
  const panels: PanelSpec[] = spec.panels.map((p, i) => {
    const r = ref.panels[i]!;
    const sides = {} as Record<Side, Seg[]>;
    for (const s of SIDES) sides[s] = p.sides[s].map((g, j) => ({ ...g, n: r.sides[s][j]!.n }));
    return { ...p, sides };
  });
  return { ...spec, panels };
}

export function cutFor(id: ProgramId, m: BodyMeasurements, body: Body, ref?: GarmentSpec): GarmentSpec {
  const fit = fitFrame(body);
  const s = id === "tee" ? teeProgram(m, fit, TEE_DEFAULT) : bomberProgram(m, fit, BOMBER_DEFAULT);
  return ref ? recount(s, ref) : s;
}

function margins(id: ProgramId, c: Cloth, spec: GarmentSpec): Float64Array | number {
  if (id === "tee") return SKIN + FABRICS.jersey.thickness * 0.5;
  const teeLayer = FABRICS.jersey.thickness - FABRICS.jersey.compress + 0.0012;
  const mg = new Float64Array(c.n);
  for (let i = 0; i < c.n; i++) mg[i] = SKIN + teeLayer + FABRICS[spec.panels[c.panelOf[i]!]!.fabric].thickness * 0.35;
  return mg;
}

/** The full drape (the canonical one, and the fallback): sew from the flat pattern. */
export function fullDrape(id: ProgramId, spec: GarmentSpec, body: Body): { cloth: Cloth; ms: number } {
  const t0 = performance.now();
  const c = buildCloth(spec);
  projectOut(c, body.sdf, SKIN + (id === "tee" ? 0.004 : 0.012));
  drape(c, { frames: 80, substeps: 8, closeFrames: id === "tee" ? 26 : 30, sdf: body.sdf, margin: margins(id, c, spec), friction: id === "tee" ? 0.15 : 0.25, damping: 0.6, vmax: 1 });
  orientOutward(c, body.sdf); weldSeams(c);
  return { cloth: c, ms: performance.now() - t0 };
}

export interface Residual { penetrating: number; maxSeamGap: number; meanStrain: number; p99Strain: number; ok: boolean }
export function residual(id: ProgramId, c: Cloth, spec: GarmentSpec, sdf: SDF3): Residual {
  const mg = margins(id, c, spec);
  let pen = 0;
  for (let i = 0; i < c.n; i++) { const m0 = typeof mg === "number" ? mg : mg[i]!; if (sdf(c.x[i * 3]!, c.x[i * 3 + 1]!, c.x[i * 3 + 2]!) < m0 * 0.25) pen++; }
  let gap = 0;
  for (let q = 0; q < c.sI.length; q++) {
    const a = c.sI[q]! * 3, b = c.sJ[q]! * 3;
    const dx = c.x[a]! - c.x[b]!, dy = c.x[a + 1]! - c.x[b + 1]!, dz = c.x[a + 2]! - c.x[b + 2]!;
    const d = Math.sqrt(dx * dx + dy * dy + dz * dz) - c.sGap[q]!;
    if (d > gap) gap = d;
  }
  const e: number[] = [];
  let sum = 0;
  for (let q = 0; q < c.nStretch; q++) {
    const a = c.cI[q]! * 3, b = c.cJ[q]! * 3;
    const dx = c.x[a]! - c.x[b]!, dy = c.x[a + 1]! - c.x[b + 1]!, dz = c.x[a + 2]! - c.x[b + 2]!;
    const s = Math.abs(Math.sqrt(dx * dx + dy * dy + dz * dz) / c.cRest[q]! - 1);
    e.push(s); sum += s;
  }
  e.sort((p, q) => p - q);
  const mean = sum / e.length, p99 = e[Math.floor(e.length * 0.99)]!;
  return { penetrating: pen, maxSeamGap: gap, meanStrain: mean, p99Strain: p99, ok: pen <= c.n * 0.002 && gap < 0.004 && mean < 0.07 && p99 < 0.35 };
}

export interface MorphResult { cloth: Cloth; ms: { blend: number; settle: number; check: number; fallback: number }; residual: Residual; fellBack: boolean; log: string[] }
/** A person's drape from base drapes (same topology): blend, re-cut, project, short settle, residual check. */
export function morphDrape(id: ProgramId, bases: { w: number; x: Float64Array }[], spec: GarmentSpec, body: Body, o: { frames?: number } = {}): MorphResult {
  const log: string[] = [];
  const t0 = performance.now();
  const c = buildCloth(spec);
  c.x.fill(0);
  for (const b of bases) for (let i = 0; i < c.x.length; i++) c.x[i] = c.x[i]! + b.w * b.x[i]!;
  const t1 = performance.now();
  projectOut(c, body.sdf, SKIN + 0.002);
  const target = c.x.slice();
  drape(c, { frames: o.frames ?? 10, substeps: 8, closeFrames: 0, sdf: body.sdf, margin: margins(id, c, spec), friction: id === "tee" ? 0.15 : 0.25, damping: 0.6, vmax: 1, tether: { target, max: 0.03 } });
  orientOutward(c, body.sdf); weldSeams(c);
  const t2 = performance.now();
  const r = residual(id, c, spec, body.sdf);
  const t3 = performance.now();
  let out = c, fb = 0, fellBack = false;
  if (!r.ok) {
    log.push(`${id}: residual check failed (pen ${r.penetrating}, gap ${(r.maxSeamGap * 1000).toFixed(1)} mm, strain ${r.meanStrain.toFixed(3)}/${r.p99Strain.toFixed(3)}): full drape`);
    const f = fullDrape(id, spec, body);
    out = f.cloth; fb = f.ms; fellBack = true;
  }
  return { cloth: out, ms: { blend: t1 - t0, settle: t2 - t1, check: t3 - t2, fallback: fb }, residual: r, fellBack, log };
}

export const lerpMeasurements = (a: BodyMeasurements, b: BodyMeasurements, t: number): BodyMeasurements => {
  const o: Record<string, number> = {};
  for (const k of Object.keys(a) as (keyof BodyMeasurements)[]) o[k] = a[k] * (1 - t) + b[k] * t;
  return o as unknown as BodyMeasurements;
};

/** The prototype: two bases (the stand-in standard and altMeasurements bodies) and a person blended between them. */
export function morphPrototype(mA: BodyMeasurements, mB: BodyMeasurements, t: number) {
  const bodyA = buildBody(mA), bodyB = buildBody(mB);
  const mP = lerpMeasurements(mA, mB, t), bodyP = buildBody(mP);
  const rows: Record<string, unknown>[] = [];
  const log: string[] = [];
  const results: Record<string, { morph: Cloth; full: Cloth }> = {};
  for (const id of ["tee", "bomber"] as const) {
    const ref = cutFor(id, mA, bodyA);
    const sA = ref, sB = cutFor(id, mB, bodyB, ref), sP = cutFor(id, mP, bodyP, ref);
    // canonical drapes (computed once per (program, base) and cached in the real system)
    const dA = fullDrape(id, sA, bodyA), dB = fullDrape(id, sB, bodyB);
    const mr = morphDrape(id, [{ w: 1 - t, x: dA.cloth.x }, { w: t, x: dB.cloth.x }], sP, bodyP);
    log.push(...mr.log);
    const full = fullDrape(id, sP, bodyP);
    const fr = residual(id, full.cloth, sP, bodyP.sdf);
    // morph vs full: per-vertex distance
    let mx = 0, sum = 0;
    for (let i = 0; i < full.cloth.n; i++) {
      const dx = mr.cloth.x[i * 3]! - full.cloth.x[i * 3]!, dy = mr.cloth.x[i * 3 + 1]! - full.cloth.x[i * 3 + 1]!, dz = mr.cloth.x[i * 3 + 2]! - full.cloth.x[i * 3 + 2]!;
      const d = Math.sqrt(dx * dx + dy * dy + dz * dz); sum += d; if (d > mx) mx = d;
    }
    results[id] = { morph: mr.cloth, full: full.cloth };
    rows.push({
      garment: id, verts: full.cloth.n, canonicalA: Math.round(dA.ms), canonicalB: Math.round(dB.ms),
      morph: { blend: +mr.ms.blend.toFixed(1), settle: Math.round(mr.ms.settle), check: +mr.ms.check.toFixed(1), fallback: Math.round(mr.ms.fallback) },
      full: Math.round(full.ms), fellBack: mr.fellBack,
      residualMorph: mr.residual, residualFull: fr,
      vsFull: { meanMm: +(sum / full.cloth.n * 1000).toFixed(1), maxMm: +(mx * 1000).toFixed(1) },
      hash: hashF64(mr.cloth.x).slice(0, 16),
    });
  }
  // layering on the person: the tee compresses under the morphed bomber, as in the full path
  const tq = performance.now();
  const gap = FABRICS.satin.thickness * 0.35 + FABRICS.jersey.thickness * 0.5 + 0.0006;
  const sq = squishUnder(results.tee!.morph, results.bomber!.morph, results.bomber!.morph.x, vertexNormals(results.bomber!.morph), gap, bodyP.sdf, SKIN + FABRICS.jersey.thickness * 0.5);
  return { rows, log, squish: { ...sq, ms: +(performance.now() - tq).toFixed(1) }, results };
}
