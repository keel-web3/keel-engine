// The runtime per-frame contact check on the collision contract (SYSTEM.md §9 performance addendum): the same compiled
// world as the offline swept checker (contact/swept.ts), read for one frame inside a frame budget.
//
//   const fc = createFrameChecker(world, ["her", "redline"], "hero");     // once per (cast, tier): SoA + pair table
//   const r = fc.check(frame, "seated");                                  // per frame: no allocation
//   r.red, r.depth[pair], fc.timings.{pose, broad, narrow}
//
// Layout: every capsule / sphere proxy is a row of a Float64Array (a xyz, b xyz, r) plus its AABB row; boundary layers
// keep their bound, its world box and a world->local affine (inverted in place when the object moves). The compiled
// pairs are an Int32Array (proxy x proxy -> pair + 1). Broadphase: sweep-and-prune on x over an index array kept sorted
// by insertion sort (a frame like the last costs ~n), then y / z. Temporal coherence: each proxy accumulates how far it
// has moved; a pair whose last separation is larger than both sides' travel since it was measured cannot touch yet and is
// not re-measured (exact: a lower bound, never a miss). A moved layer re-measures its pairs. Narrow: segment-segment
// closed form; a capsule against a layer reads the layer's field at 9 points along the axis. sdf / box / footprint proxies are offline-only (the
// gate's swept checker reads them); a chain meant for runtime gives capsules at the tiers it ships.
// Statuses follow the compiled limits: red past the tier tolerance (held laws: past allowance + red depth), amber
// (soft) past the allowance; holds and obligations are the swept checker's (they need time).

import { boundBox, boundDistance, type ContactBound, type Mat4 } from "../contact-layers.ts";
import type { CompiledPair, ContactWorld, Tier } from "./collision.ts";

export interface FramePose {
  readonly objects: Readonly<Record<string, {
    readonly bones?: Readonly<Record<string, Mat4 | ArrayLike<number>>>;
    readonly layers?: Readonly<Record<string, { readonly bound: ContactBound; readonly matrix?: Mat4 | ArrayLike<number> }>>;
  }>>;
}
export interface FrameResult {
  /** Signed depth per compiled pair, as last measured (m; NaN = never measured: bounds apart, or an offline-only proxy). */
  readonly depth: Float64Array;
  /** 0 ok, 1 amber, 2 red per pair. */
  readonly status: Uint8Array;
  /** Per pair, 1 when this frame's verdict read a law field the table marks unverified (amber, never a silent pass or
   *  fail; the fields are `unverifiedFields[pair]`). */
  readonly unverified: Uint8Array;
  red: number;
  amber: number;
  /** Pairs that reached the narrow phase. */
  tested: number;
  /** Pairs the broad phase passed but coherence proved still apart. */
  coherent: number;
}
export interface FrameChecker {
  readonly tier: Tier;
  readonly pairs: readonly CompiledPair[];
  /** Per pair, the unverified law fields its verdict can read (the source note of an amber `unverified` status). */
  readonly unverifiedFields: readonly (readonly string[])[];
  /** Proxies the runtime cannot read (sdf, box, footprint): ids, for the shipping report. */
  readonly offlineOnly: readonly string[];
  check(frame: FramePose, phase?: string): FrameResult;
  /** The last frame's stage times, ms. */
  readonly timings: { pose: number; broad: number; narrow: number };
}

const now = () => performance.now();

export function createFrameChecker(world: ContactWorld, objects: readonly string[], tier: Tier, { coherence = true }: { readonly coherence?: boolean } = {}): FrameChecker {
  const ids = [...new Set(objects)].sort();
  const pairs = world.pairs(ids, tier);
  // proxy rows
  type Row = { object: string; kind: 0 | 1 | 2; boneA: string; atA: readonly number[]; boneB: string; atB: readonly number[]; radius: number; layer: string };
  const rows: Row[] = [], base = new Map<string, number>(), offlineOnly: string[] = [];
  for (const o of ids) {
    base.set(o, rows.length);
    for (const p of world.proxies(o, tier)) {
      const s = p.shape;
      if (s.kind === "capsule") rows.push({ object: o, kind: 1, boneA: s.a.bone, atA: s.a.at, boneB: s.b.bone, atB: s.b.at, radius: s.radius, layer: "" });
      else if (s.kind === "sphere") rows.push({ object: o, kind: 1, boneA: s.bone, atA: s.center, boneB: s.bone, atB: s.center, radius: s.radius, layer: "" });
      else if (s.kind === "layer") rows.push({ object: o, kind: 2, boneA: "", atA: [0, 0, 0], boneB: "", atB: [0, 0, 0], radius: 0, layer: s.layer });
      else { rows.push({ object: o, kind: 0, boneA: "", atA: [0, 0, 0], boneB: "", atB: [0, 0, 0], radius: 0, layer: "" }); offlineOnly.push(`${o}:${p.id}`); }
    }
  }
  const n = rows.length;
  const seg = new Float64Array(n * 7), box = new Float64Array(n * 6), live = new Uint8Array(n);
  const inv = new Float64Array(n * 12), scale = new Float64Array(n), bounds: (ContactBound | undefined)[] = new Array(n).fill(undefined);
  const lastMatrix: (unknown)[] = new Array(n).fill(undefined);
  const table = new Int32Array(n * n);
  pairs.forEach((cp, i) => { const a = base.get(cp.a.object)! + cp.a.proxy, b = base.get(cp.b.object)! + cp.b.proxy; table[a * n + b] = i + 1; table[b * n + a] = i + 1; });
  const order = new Int32Array(n); for (let i = 0; i < n; i++) order[i] = i;
  const active = new Int32Array(n);
  const depth = new Float64Array(pairs.length).fill(NaN), status = new Uint8Array(pairs.length);
  const unverified = new Uint8Array(pairs.length);
  const result: FrameResult = { depth, status, unverified, red: 0, amber: 0, tested: 0, coherent: 0 };
  const prevSeg = new Float64Array(n * 7), travel = new Float64Array(n), moved = new Uint8Array(n), prevM = new Float64Array(n * 16).fill(NaN);
  const lastD = new Float64Array(pairs.length).fill(NaN), snapA = new Float64Array(pairs.length), snapB = new Float64Array(pairs.length);
  const cand = new Int32Array(pairs.length * 3);
  const localBox = new Map<ContactBound, readonly number[]>();
  const timings = { pose: 0, broad: 0, narrow: 0 };
  const corner = new Float64Array(3);
  // phase limits per pair, resolved lazily per phase name (compiled pairs carry them)
  const lim = (cp: CompiledPair, phase?: string) => (phase !== undefined && cp.phased?.[phase]) || cp;
  const laws = pairs.map(cp => { const pa = world.proxies(cp.a.object, tier)[cp.a.proxy]!, pb = world.proxies(cp.b.object, tier)[cp.b.proxy]!; return world.law({ object: cp.a.object, proxy: pa.id }, { object: cp.b.object, proxy: pb.id }, tier).law; });
  const reds = laws.map(l => l.red.depth);
  const tolF = tier === "hero" ? "tolerance" : "tierTolerance";
  const verdictFields = (cp: CompiledPair) => cp.hold > 0 ? ["allowance", "hold", "red", "behaviour"] : [tolF, "allowance", "behaviour"];
  const unverifiedFields = pairs.map((cp, i) => verdictFields(cp).filter(f => (laws[i]!.unverified as readonly string[]).includes(f)));
  const tolUnverified = Uint8Array.from(laws, l => (l.unverified as readonly string[]).includes(tolF) ? 1 : 0);

  const put = (m: ArrayLike<number>, p: readonly number[], o: number) => {
    const x = p[0]!, y = p[1]!, z = p[2]!;
    seg[o] = m[0]! * x + m[4]! * y + m[8]! * z + m[12]!; seg[o + 1] = m[1]! * x + m[5]! * y + m[9]! * z + m[13]!; seg[o + 2] = m[2]! * x + m[6]! * y + m[10]! * z + m[14]!;
  };
  /** world -> local of an affine (3x3 inverse + translation), in place. */
  const invert = (m: ArrayLike<number>, o: number) => {
    const a = m[0]!, b = m[4]!, c = m[8]!, d = m[1]!, e = m[5]!, f = m[9]!, g = m[2]!, h = m[6]!, k = m[10]!;
    const A = e * k - f * h, B = -(d * k - f * g), C = d * h - e * g, det = a * A + b * B + c * C, s = 1 / det;
    const i00 = A * s, i01 = -(b * k - c * h) * s, i02 = (b * f - c * e) * s, i10 = B * s, i11 = (a * k - c * g) * s, i12 = -(a * f - c * d) * s, i20 = C * s, i21 = -(a * h - b * g) * s, i22 = (a * e - b * d) * s;
    const tx = m[12]!, ty = m[13]!, tz = m[14]!;
    inv[o] = i00; inv[o + 1] = i01; inv[o + 2] = i02; inv[o + 3] = -(i00 * tx + i01 * ty + i02 * tz);
    inv[o + 4] = i10; inv[o + 5] = i11; inv[o + 6] = i12; inv[o + 7] = -(i10 * tx + i11 * ty + i12 * tz);
    inv[o + 8] = i20; inv[o + 9] = i21; inv[o + 10] = i22; inv[o + 11] = -(i20 * tx + i21 * ty + i22 * tz);
    return Math.cbrt(Math.abs(det));
  };
  const IDENT = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
  const fieldAt = (j: number, x: number, y: number, z: number) => {
    const o = j * 12;
    return boundDistance(bounds[j]!, inv[o]! * x + inv[o + 1]! * y + inv[o + 2]! * z + inv[o + 3]!, inv[o + 4]! * x + inv[o + 5]! * y + inv[o + 6]! * z + inv[o + 7]!, inv[o + 8]! * x + inv[o + 9]! * y + inv[o + 10]! * z + inv[o + 11]!) * scale[j]!;
  };
  /** Segment-segment distance minus radii (Ericson 5.1.9), scalar. */
  const capCap = (i: number, j: number) => {
    const p = i * 7, q = j * 7;
    const d1x = seg[p + 3]! - seg[p]!, d1y = seg[p + 4]! - seg[p + 1]!, d1z = seg[p + 5]! - seg[p + 2]!;
    const d2x = seg[q + 3]! - seg[q]!, d2y = seg[q + 4]! - seg[q + 1]!, d2z = seg[q + 5]! - seg[q + 2]!;
    const rx = seg[p]! - seg[q]!, ry = seg[p + 1]! - seg[q + 1]!, rz = seg[p + 2]! - seg[q + 2]!;
    const a = d1x * d1x + d1y * d1y + d1z * d1z, e = d2x * d2x + d2y * d2y + d2z * d2z, f = d2x * rx + d2y * ry + d2z * rz, EPS = 1e-12;
    let s = 0, t = 0;
    if (a <= EPS && e <= EPS) { s = 0; t = 0; }
    else if (a <= EPS) { t = Math.min(1, Math.max(0, f / e)); }
    else {
      const c = d1x * rx + d1y * ry + d1z * rz;
      if (e <= EPS) s = Math.min(1, Math.max(0, -c / a));
      else {
        const b = d1x * d2x + d1y * d2y + d1z * d2z, den = a * e - b * b;
        s = den !== 0 ? Math.min(1, Math.max(0, (b * f - c * e) / den)) : 0;
        t = (b * s + f) / e;
        if (t < 0) { t = 0; s = Math.min(1, Math.max(0, -c / a)); } else if (t > 1) { t = 1; s = Math.min(1, Math.max(0, (b - c) / a)); }
      }
    }
    const x = rx + d1x * s - d2x * t, y = ry + d1y * s - d2y * t, z = rz + d1z * s - d2z * t;
    return Math.sqrt(x * x + y * y + z * z) - seg[p + 6]! - seg[q + 6]!;
  };
  const capLayer = (i: number, j: number) => {
    const p = i * 7; let best = Infinity;
    for (let k = 0; k <= 8; k++) { const u = k / 8, d = fieldAt(j, seg[p]! + (seg[p + 3]! - seg[p]!) * u, seg[p + 1]! + (seg[p + 4]! - seg[p + 1]!) * u, seg[p + 2]! + (seg[p + 5]! - seg[p + 2]!) * u); if (d < best) best = d; }
    return best - seg[p + 6]!;
  };

  function check(frame: FramePose, phase?: string): FrameResult {
    let t0 = now();
    for (let i = 0; i < n; i++) {
      const r = rows[i]!, o = frame.objects[r.object];
      live[i] = 0;
      if (!o || r.kind === 0) continue;
      const b = i * 6;
      if (r.kind === 1) {
        const ma = o.bones?.[r.boneA], mb = o.bones?.[r.boneB];
        if (!ma || !mb) continue;
        put(ma, r.atA, i * 7); put(mb, r.atB, i * 7 + 3);
        const sc = Math.sqrt(ma[0]! * ma[0]! + ma[1]! * ma[1]! + ma[2]! * ma[2]!), rad = r.radius * sc, q = i * 7;
        seg[q + 6] = rad;
        let mv = 0;
        for (let e = 0; e < 6; e += 3) { const dx = seg[q + e]! - prevSeg[q + e]!, dy = seg[q + e + 1]! - prevSeg[q + e + 1]!, dz = seg[q + e + 2]! - prevSeg[q + e + 2]!; const dd = Math.sqrt(dx * dx + dy * dy + dz * dz); if (dd > mv) mv = dd; }
        mv += Math.abs(rad - prevSeg[q + 6]!);
        travel[i] = travel[i]! + (mv === mv ? mv : 1e9);
        for (let e = 0; e < 7; e++) prevSeg[q + e] = seg[q + e]!;
        box[b] = Math.min(seg[q]!, seg[q + 3]!) - rad; box[b + 1] = Math.min(seg[q + 1]!, seg[q + 4]!) - rad; box[b + 2] = Math.min(seg[q + 2]!, seg[q + 5]!) - rad;
        box[b + 3] = Math.max(seg[q]!, seg[q + 3]!) + rad; box[b + 4] = Math.max(seg[q + 1]!, seg[q + 4]!) + rad; box[b + 5] = Math.max(seg[q + 2]!, seg[q + 5]!) + rad;
      } else {
        const l = o.layers?.[r.layer];
        if (!l) continue;
        bounds[i] = l.bound;
        const m = l.matrix ?? IDENT;
        let changed = lastMatrix[i] !== m;
        if (!changed) for (let e = 0; e < 16; e++) if (prevM[i * 16 + e] !== m[e]) { changed = true; break; }
        moved[i] = changed ? 1 : 0;
        if (changed) {
          scale[i] = invert(m, i * 12); lastMatrix[i] = m;
          for (let e = 0; e < 16; e++) prevM[i * 16 + e] = m[e]!;
          // the layer's world box: its local box's corners (an unbounded axis stays unbounded)
          let lb = localBox.get(l.bound); if (!lb) { lb = Array.from(boundBox(l.bound)); localBox.set(l.bound, lb); }
          box[b] = Infinity; box[b + 1] = Infinity; box[b + 2] = Infinity; box[b + 3] = -Infinity; box[b + 4] = -Infinity; box[b + 5] = -Infinity;
          for (let c = 0; c < 8; c++) {
            const x = lb[c & 1 ? 3 : 0]!, y = lb[c & 2 ? 4 : 1]!, z = lb[c & 4 ? 5 : 2]!;
            corner[0] = m[0]! * x + m[4]! * y + m[8]! * z + m[12]!; corner[1] = m[1]! * x + m[5]! * y + m[9]! * z + m[13]!; corner[2] = m[2]! * x + m[6]! * y + m[10]! * z + m[14]!;
            for (let e = 0; e < 3; e++) { const v = corner[e]!; if (v !== v) { box[b + e] = -Infinity; box[b + 3 + e] = Infinity; } else { if (v < box[b + e]!) box[b + e] = v; if (v > box[b + 3 + e]!) box[b + 3 + e] = v; } }
          }
        }
      }
      live[i] = 1;
    }
    const t1 = now(); timings.pose = t1 - t0; t0 = t1;
    // SAP on x: insertion sort of the coherent order, then the active list
    for (let i = 1; i < n; i++) { const v = order[i]!, key = box[v * 6]!; let j = i - 1; while (j >= 0 && box[order[j]! * 6]! > key) { order[j + 1] = order[j]!; j--; } order[j + 1] = v; }
    status.fill(0); unverified.fill(0);
    result.red = 0; result.amber = 0; result.tested = 0; result.coherent = 0;
    let na = 0, nc = 0;
    for (let k = 0; k < n; k++) {
      const i = order[k]!;
      if (!live[i]) continue;
      const minx = box[i * 6]!;
      let w = 0;
      for (let a = 0; a < na; a++) { const j = active[a]!; if (box[j * 6 + 3]! >= minx) active[w++] = j; }
      na = w;
      for (let a = 0; a < na; a++) {
        const j = active[a]!, pi = table[i * n + j]!;
        if (!pi) continue;
        if (box[i * 6 + 1]! > box[j * 6 + 4]! || box[j * 6 + 1]! > box[i * 6 + 4]! || box[i * 6 + 2]! > box[j * 6 + 5]! || box[j * 6 + 2]! > box[i * 6 + 5]!) continue;
        const k0 = pi - 1, ld = lastD[k0]!;
        // coherence: still apart by more than both sides travelled since the last measure
        if (coherence && ld === ld && !moved[i] && !moved[j] && ld > (travel[i]! - (i < j ? snapA[k0]! : snapB[k0]!)) + (travel[j]! - (i < j ? snapB[k0]! : snapA[k0]!))) { result.coherent++; continue; }
        cand[nc++] = k0; cand[nc++] = i < j ? i : j; cand[nc++] = i < j ? j : i;
      }
      active[na++] = i;
    }
    const t2 = now(); timings.broad = t2 - t0;
    for (let c = 0; c < nc; c += 3) {
      const k0 = cand[c]!, i = cand[c + 1]!, j = cand[c + 2]!;
      const ki = rows[i]!.kind, kj = rows[j]!.kind;
      const d = ki === 1 && kj === 1 ? capCap(i, j) : ki === 1 ? capLayer(i, j) : capLayer(j, i);
      const cp = pairs[k0]!, L = lim(cp, phase), dep = -d;
      depth[k0] = d; lastD[k0] = d; snapA[k0] = travel[i]!; snapB[k0] = travel[j]!; result.tested++;
      const red = L.hold > 0 ? dep - L.allowance > reds[k0]! : dep > L.tolerance;
      // an unverified deciding field: amber with its fields named, not red / not a silent pass (past the allowance)
      const unv = unverifiedFields[k0]!.length > 0 && (red || (dep > L.allowance && (cp.behaviour === "soft" || tolUnverified[k0] === 1)));
      if (unv) { unverified[k0] = 1; status[k0] = 1; result.amber++; }
      else if (red) { status[k0] = 2; result.red++; } else if (cp.behaviour === "soft" && dep > L.allowance) { status[k0] = 1; result.amber++; }
    }
    timings.narrow = now() - t2;
    return result;
  }
  return { tier, pairs, unverifiedFields, offlineOnly, check, timings };
}
