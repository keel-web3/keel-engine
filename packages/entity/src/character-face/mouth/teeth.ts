// Mouth geometry from an arch layout, per render tier: crowns, gums and the tongue. Generated live from the recipe and
// the face's MouthMarks, never baked; the topology of each tier is a pure function of (recipe, marks, tier). Meshes are
// in head space at rest; `bone` says what carries each mesh (the upper teeth and gums ride the head, the lower ones and
// the tongue the jaw). Materials are classes the renderer maps to shaders (no textures): enamel tinted from the recipe's
// CIELAB shade, gold, silver, gum, tongue.
import { CLASS_OF, crownExp, crownSection, crownTip, fromLocal, nrm, sub, crs, add, scl, dot, type ArchLayout, type Jaw, type ToothSpec } from "./arch.ts";
import type { V3 } from "./marks.ts";
import { enamelRgb, gumTone, type CharacterMouth } from "./recipe.ts";

export type MouthTier = "hero" | "near" | "far" | "px128";
export type MouthMaterial = "enamel" | "gold" | "silver" | "gum" | "tongue";
export interface MouthMesh {
  readonly name: string;
  readonly material: MouthMaterial;
  readonly bone: "head" | "jaw" | "tongue";
  readonly pos: number[];
  readonly nor: number[];
  readonly ix: number[];
  /** tongue only: 5 handle weights per vertex (tip, blade, dorsum, back, root) */
  readonly w?: number[];
  /** teeth only: the FDI number of each crown in the mesh (merged meshes list several) */
  readonly fdi?: readonly number[];
}
export interface MouthBuild {
  readonly tier: MouthTier;
  readonly meshes: readonly MouthMesh[];
  readonly colours: { readonly enamel: readonly [number, number, number]; readonly gum: readonly [number, number, number] };
  readonly tris: number;
}

const MM = 0.001;

/** recompute smooth normals from the triangles (area weighted) */
function normals(pos: number[], ix: number[]): number[] {
  const n = new Array<number>(pos.length).fill(0);
  for (let i = 0; i < ix.length; i += 3) {
    const a = ix[i]! * 3, b = ix[i + 1]! * 3, c = ix[i + 2]! * 3;
    const e1: V3 = [pos[b]! - pos[a]!, pos[b + 1]! - pos[a + 1]!, pos[b + 2]! - pos[a + 2]!];
    const e2: V3 = [pos[c]! - pos[a]!, pos[c + 1]! - pos[a + 1]!, pos[c + 2]! - pos[a + 2]!];
    const f = crs(e1, e2);
    for (const v of [a, b, c]) { n[v]! += f[0]; n[v + 1]! += f[1]; n[v + 2]! += f[2]; }
  }
  for (let i = 0; i < n.length; i += 3) { const q = nrm([n[i]!, n[i + 1]!, n[i + 2]!]); n[i] = q[0]; n[i + 1] = q[1]; n[i + 2] = q[2]; }
  return n;
}

/** Detail per tier and tooth: rings from the cervix to the tip, points around, cap rings into the occlusal surface. */
function detail(tier: MouthTier, sp: ToothSpec): { rings: number; around: number; cap: number } | null {
  const front = sp.pos <= 3;
  if (tier === "hero") return front ? { rings: 6, around: 16, cap: 3 } : { rings: 3, around: 10, cap: 2 };
  if (tier === "near") return front ? { rings: 3, around: 8, cap: 1 } : null;
  return null;
}

/** One crown: a stack of superellipse sections (cervix -> tip) closed by a cap whose height follows crownTip (mamelons,
 *  cusps, the canine point, wear, a chip). Outward-facing triangles. Appends into pos/ix. */
export function crownMesh(sp: ToothSpec, d: { rings: number; around: number; cap: number }, pos: number[], ix: number[]): void {
  const base = pos.length / 3, n = crownExp(sp.cls, sp.shape), h = sp.dims.h, S = d.around;
  const ring = (t: number, shrink: number, tipH: boolean) => {
    const s = crownSection(sp, t);
    for (let j = 0; j < S; j++) {
      const th = (2 * Math.PI * j) / S, c = Math.cos(th), sn = Math.sin(th);
      const u = Math.sign(c) * Math.abs(c) ** (2 / n), w = Math.sign(sn) * Math.abs(sn) ** (2 / n);
      const X = s.a * u * shrink, Z = s.zc + s.b * w * shrink;
      const V = tipH ? h * crownTip(sp, u * shrink, w * shrink) : h * t;
      const p = fromLocal(sp.frame, X, V, Z);
      pos.push(p[0], p[1], p[2]);
    }
  };
  // the cervix starts a little inside the gum (the crown's neck is hidden by it)
  for (let i = 0; i <= d.rings; i++) ring(i / d.rings, 1, i === d.rings);
  for (let k = 1; k <= d.cap; k++) ring(1, 1 - k / (d.cap + 1), true);
  const centre = fromLocal(sp.frame, 0, h * crownTip(sp, 0, 0), crownSection(sp, 1).zc);
  pos.push(centre[0], centre[1], centre[2]);
  const R = d.rings + d.cap + 1, ci = base + R * S;
  // winding: j increases counter-clockwise seen from the tip (x -> z); the outward side of a ring strip (i -> i+1 toward
  // the tip) is then (a, a1, b1) with a = (i, j), b = (i+1, j), a1 = (i, j+1)
  const flip = dot(crs(sp.frame.x, sp.frame.z), sp.frame.v) > 0;   // x cross z = -v for a right-handed (x, v, z)
  const tri = (a: number, b: number, c: number) => (flip ? ix.push(a, c, b) : ix.push(a, b, c));
  for (let i = 0; i < R - 1; i++) for (let j = 0; j < S; j++) {
    const a = base + i * S + j, a1 = base + i * S + ((j + 1) % S), b = a + S, b1 = a1 + S;
    tri(a, b, a1); tri(a1, b, b1);
  }
  for (let j = 0; j < S; j++) tri(base + (R - 1) * S + j, ci, base + (R - 1) * S + ((j + 1) % S));
  // the cervical opening stays open: it sits inside the gum
}

/** The far tier's arch card: a ribbon over the labial faces of the front six teeth of one jaw (cervix to tip). */
function archCard(L: ArchLayout, jaw: Jaw): MouthMesh | null {
  const front = L.teeth.filter((t) => t.jaw === jaw && t.pos <= 3).sort((a, b) => a.frame.o[0] - b.frame.o[0]);
  if (front.length < 2) return null;
  const pos: number[] = [], ix: number[] = [];
  const cols = 10;
  const x0 = front[0]!.frame.o[0], x1 = front.at(-1)!.frame.o[0];
  for (let c = 0; c <= cols; c++) {
    const x = x0 + ((x1 - x0) * c) / cols;
    let best = front[0]!; for (const t of front) if (Math.abs(t.frame.o[0] - x) < Math.abs(best.frame.o[0] - x)) best = t;
    const s = crownSection(best, 0.5);
    const cerv = fromLocal(best.frame, x - best.frame.o[0], 0, s.zc + s.b * 0.9), tip = fromLocal(best.frame, x - best.frame.o[0], best.dims.h * 0.97, s.zc + s.b * 0.5);
    const mid = scl(add(cerv, tip), 0.5);
    for (const p of [cerv, mid, tip]) pos.push(p[0], p[1], p[2]);
  }
  for (let c = 0; c < cols; c++) for (let r = 0; r < 2; r++) {
    const a = c * 3 + r, b = a + 3;
    if (jaw === "upper") ix.push(a, b, a + 1, a + 1, b, b + 1); else ix.push(a, a + 1, b, a + 1, b + 1, b);
  }
  return { name: `${jaw}-card`, material: "enamel", bone: jaw === "upper" ? "head" : "jaw", pos, nor: normals(pos, ix), ix };
}

/** One jaw's gum: a closed profile swept along the cervical line, labial deep -> labial margin -> crest -> lingual
 *  margin -> lingual deep. The path runs through the teeth in arch order (right third molar to left), each crown
 *  contributing `per` samples across its width at its cervix, so the gum is continuous from tooth to tooth. The margin
 *  scallops smoothly: lowest over each crown's middle (~1 mm onto the neck), peaking in the papilla at each contact
 *  (front ~3.5 mm, back ~2.2 mm); across a missing tooth the ridge heals flat between its neighbours' cervical levels.
 *  The crowns' necks pass through the crest. */
function gumMesh(L: ArchLayout, jaw: Jaw, per: number): MouthMesh {
  const order = L.teeth.filter((t) => t.jaw === jaw).sort((a, b) => a.side * (a.pos - 0.5) - b.side * (b.pos - 0.5)).reverse();
  // (sorted by side * position: right side first from its back tooth, then the left from the centrals out)
  order.sort((a, b) => (a.side === b.side ? (a.side === -1 ? b.pos - a.pos : a.pos - b.pos) : a.side - b.side));
  const tipward = jaw === "upper" ? -1 : 1;   // the crown tips point -y for the upper jaw
  const rootward: V3 = [0, -tipward, 0];
  interface S { c: V3; x: V3; out: V3; margin: number; half: number; crest: number }
  const samples: S[] = [];
  const outOf = (t: ToothSpec): V3 => nrm([t.frame.z[0], 0, t.frame.z[2]]);
  for (let k = 0; k < order.length; k++) {
    const t = order[k]!, nx = order[k + 1];
    const s0 = crownSection(t, 0.08), pap = t.pos <= 3 ? 3.5 * MM : 2.2 * MM;
    const c0 = add(t.frame.o, scl(t.frame.z, s0.zc));
    // the tooth's x axis points away from the midline; walking right -> left it is reversed on the right side
    const dir = t.side === -1 ? -1 : 1;
    for (let j = 0; j < per; j++) {
      const u = -1 + (2 * (j + 0.5)) / per;   // -1 .. 1 across the crown in walking order
      const xw = u * dir * s0.a;
      const c = add(c0, scl(t.frame.x, xw));
      const margin = c[1] + tipward * (1 * MM + (pap - 1 * MM) * u * u);
      samples.push({ c, x: t.frame.x, out: outOf(t), margin, half: s0.b * Math.sqrt(Math.max(0.15, 1 - u * u)) + 0.4 * MM, crest: c[1] - tipward * 1.2 * MM });
    }
    // a gap (missing tooth or a diastema) to the next tooth: a healed flat ridge
    if (nx) {
      const e0 = samples.at(-1)!, n0 = add(nx.frame.o, scl(nx.frame.z, crownSection(nx, 0.08).zc));
      const nEdge = add(n0, scl(nx.frame.x, -(nx.side === -1 ? -1 : 1) * crownSection(nx, 0.08).a));
      // (the sample count depends only on which teeth are absent, never on positions: topology is a function of the
      // recipe; three samples per missing tooth, none for a contact or a diastema)
      const skipped = nx.side === t.side ? Math.abs(nx.pos - t.pos) - 1 : nx.pos - 1 + t.pos - 1;
      const steps = 3 * Math.max(0, skipped);
      for (let g = 1; g <= steps; g++) {
        const f = g / (steps + 1), c: V3 = [e0.c[0] + (nEdge[0] - e0.c[0]) * f, e0.c[1] + (nEdge[1] - e0.c[1]) * f, e0.c[2] + (nEdge[2] - e0.c[2]) * f];
        samples.push({ c, x: e0.x, out: nrm([e0.out[0] + (outOf(nx)[0] - e0.out[0]) * f, 0, e0.out[2] + (outOf(nx)[2] - e0.out[2]) * f]), margin: c[1] + tipward * 1.0 * MM, half: 2.5 * MM, crest: c[1] + tipward * 1.0 * MM });
      }
    }
  }
  const pos: number[] = [], ix: number[] = [];
  const P = 7, deep = 5 * MM;
  for (const q of samples) {
    const at = (off: number, y: number): V3 => add([q.c[0], y, q.c[2]], scl(q.out, off));
    const prof: V3[] = [
      add(at(q.half + 1.3 * MM, q.margin), scl(rootward, deep)), add(at(q.half + 0.9 * MM, q.margin), scl(rootward, 2.2 * MM)), at(q.half + 0.2 * MM, q.margin),
      at(0, q.crest),
      at(-q.half - 0.2 * MM, q.margin), add(at(-q.half - 0.9 * MM, q.margin), scl(rootward, 2.2 * MM)), add(at(-q.half - 1.2 * MM, q.margin), scl(rootward, deep)),
    ];
    for (const p of prof) pos.push(p[0], p[1], p[2]);
  }
  for (let i = 0; i < samples.length - 1; i++) for (let j = 0; j < P - 1; j++) {
    const a = i * P + j, b = a + P;
    if (jaw === "upper") ix.push(a, a + 1, b, a + 1, b + 1, b); else ix.push(a, b, a + 1, a + 1, b, b + 1);
  }
  return { name: `${jaw}-gum`, material: "gum", bone: jaw === "upper" ? "head" : "jaw", pos, nor: normals(pos, ix), ix };
}

/** The tongue: a loft of elliptical sections from the tip (behind the lower incisors) back and down to the root, its
 *  width from the lower arch's inner width, resting with its dorsum just under the lower occlusal level. 5 handles
 *  (tip, blade, dorsum, back, root) weight the sections along its length. */
export const TONGUE_HANDLES = ["tip", "blade", "dorsum", "back", "root"] as const;
const HANDLE_U = [0, 0.2, 0.45, 0.7, 1];
function tongueMesh(L: ArchLayout, m: CharacterMouth, sections: number, around: number): MouthMesh {
  const lower = L.teeth.filter((t) => t.jaw === "lower");
  const inc = lower.filter((t) => t.pos <= 2);
  const tipZ = (inc.length ? Math.min(...inc.map((t) => t.frame.o[2])) : L.lowerEdge[2] - 0.004) - 2.5 * MM;
  const edgeY = L.lowerEdge[1];
  const k = 1 + m.tongue.size;
  const length = 0.05 * k;
  const pos: number[] = [], ix: number[] = [], w: number[] = [];
  const halfWidthAt = (z: number) => {
    // the lower arch's inner half-width at this depth (lingual faces), less a margin
    let best = 0.012; let bd = Infinity;
    for (const t of lower) { const dz = Math.abs(t.frame.o[2] - z); if (dz < bd) { bd = dz; best = Math.abs(t.frame.o[0]) - crownSection(t, 0.3).b - 0.8 * MM; } }
    return Math.max(0.006, best);
  };
  for (let i = 0; i <= sections; i++) {
    const u = i / sections, z = tipZ - length * u;
    const y = edgeY - 3.5 * MM - 0.012 * u * u;   // dorsum under the occlusal level, the root curving down
    const hw = Math.min(halfWidthAt(z), (0.006 + 0.022 * Math.sin(Math.min(1, u * 2.2) * Math.PI / 2)) * k) * (u > 0.85 ? 1 - (u - 0.85) * 1.5 : 1);
    const hh = (0.003 + 0.007 * Math.sin(Math.min(1, u * 2) * Math.PI / 2)) * k;
    for (let j = 0; j < around; j++) {
      const th = (2 * Math.PI * j) / around;
      const flat = Math.sin(th) < 0 ? 0.55 : 1;   // a flatter underside
      pos.push(hw * Math.cos(th), y + hh * Math.sin(th) * flat, z);
      // handle weights: hat functions along the length
      for (let hI = 0; hI < 5; hI++) {
        const a = HANDLE_U[hI - 1] ?? -1, b = HANDLE_U[hI]!, c = HANDLE_U[hI + 1] ?? 2;
        w.push(u <= b ? Math.max(0, (u - a) / (b - a)) : Math.max(0, (c - u) / (c - b)));
      }
    }
  }
  // the tip cap
  const tipC = pos.length / 3;
  pos.push(0, edgeY - 3.5 * MM, tipZ + 1.5 * MM); w.push(1, 0, 0, 0, 0);
  for (let i = 0; i < sections; i++) for (let j = 0; j < around; j++) {
    const a = i * around + j, a1 = i * around + ((j + 1) % around), b = a + around, b1 = a1 + around;
    ix.push(a, a1, b, a1, b1, b);
  }
  for (let j = 0; j < around; j++) ix.push(tipC, (j + 1) % around, j);
  return { name: "tongue", material: "tongue", bone: "tongue", pos, nor: normals(pos, ix), ix, w };
}

/** Build the mouth for a tier. */
/** `keep`: which teeth to build (the scene's culling: the teeth that can never be seen through the mouth's opening);
 *  default all. Gums and tongue are always built, so a cull changes the crowns' meshes only. */
export function buildMouth(m: CharacterMouth, L: ArchLayout, tier: MouthTier, opts: { melanin?: number; keep?: (fdi: number) => boolean } = {}): MouthBuild {
  const meshes: MouthMesh[] = [];
  if (tier === "hero" || tier === "near") {
    for (const jaw of ["upper", "lower"] as const) for (const mat of ["enamel", "gold", "silver"] as const) {
      const pos: number[] = [], ix: number[] = [], fdi: number[] = [];
      for (const t of L.teeth) {
        if (t.jaw !== jaw || t.material !== mat || (opts.keep && !opts.keep(t.fdi))) continue;
        const d = detail(tier, t); if (!d) continue;
        crownMesh(t, d, pos, ix); fdi.push(t.fdi);
      }
      if (ix.length) meshes.push({ name: `${jaw}-teeth-${mat}`, material: mat, bone: jaw === "upper" ? "head" : "jaw", pos, nor: normals(pos, ix), ix, fdi });
    }
    const per = tier === "hero" ? 5 : 2;
    meshes.push(gumMesh(L, "upper", per), gumMesh(L, "lower", per));
    meshes.push(tier === "hero" ? tongueMesh(L, m, 12, 14) : tongueMesh(L, m, 5, 8));
  } else if (tier === "far") {
    for (const jaw of ["upper", "lower"] as const) { const c = archCard(L, jaw); if (c) meshes.push(c); }
  }
  const tris = meshes.reduce((s, q) => s + q.ix.length / 3, 0);
  return { tier, meshes, colours: { enamel: enamelRgb(m), gum: gumTone(m, opts.melanin ?? 0.3) }, tris };
}

export { CLASS_OF };
