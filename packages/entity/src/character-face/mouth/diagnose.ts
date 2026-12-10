// Mouth diagnose (pairing/speech/DESIGN.md §7): the checks KEEL can run on the mouth alone, against MouthMarks. The
// checks that need the posed head mesh (teeth through the skin, the ID-buffer visibility of teeth with the lips closed,
// see-through at the commissures under deformation) run in the scene against the same GpuSkin pose and report in the
// same Finding shape. Every finding names its rule, the owning file:function and the measured value against its limit.
import { adjacentOverlap, crownDepth, crownSamples, jawAngleFor, jawOpening, jawPoint, measureOcclusion, type ArchLayout, type ToothSpec } from "./arch.ts";
import { cavityDepth, lipInnerZ, type V3 } from "./marks.ts";
import type { CharacterMouth } from "./recipe.ts";
import { validateMouth } from "./recipe.ts";

export interface Finding {
  readonly rule: string;
  readonly level: "red" | "amber";
  readonly owner: string;
  readonly message: string;
  readonly value: number;
  readonly limit: number;
}

const MM = 0.001;
const F = (rule: string, level: Finding["level"], owner: string, message: string, value: number, limit: number): Finding => ({ rule, level, owner, message, value, limit });
const mm = (v: number) => `${(v / MM).toFixed(2)} mm`;

/** Limits (DESIGN §7). U: planning values, S: from a source. */
export const MOUTH_LIMITS = {
  /** lips may not sink into a crown beyond this (hero) */
  lipThroughTeeth: 0.2 * MM,
  /** at rest every tooth vertex stays this far behind the lips' inner surface */
  behindLips: 0.5 * MM,
  /** a rendered (seen-through-the-shell) crown sample lies this far inside the shell */
  inShell: 0.5 * MM,
  /** neighbouring crowns overlap at most this much (plus 1 mm per unit crowding past 0.15) */
  adjacent: 0.1 * MM,
  /** upper and lower crowns at closure */
  bite: 0.1 * MM,
  /** the layout's measured overjet / overbite against the recipe */
  occlusion: 0.3 * MM,
  /** interincisal opening while speaking (U ~ a quarter of the maximum) and the anatomical maximum (S 40-55 mm adult) */
  speechOpening: 15 * MM,
  maxOpening: 45 * MM,
  /** the jaw angle that gives the maximum opening may not exceed this (rad; rotation plus the condyle's glide) */
  maxJawAngle: 0.65,
} as const;

/** Which crowns are seen through the shell (rendered) and which are hidden behind its wall (culled at every tier): a
 *  crown is rendered when at least 40 % of its labial half lies inside the shell. */
export function shellVisibility(L: ArchLayout): Map<number, { inside: number; rendered: boolean }> {
  const out = new Map<number, { inside: number; rendered: boolean }>();
  for (const t of L.teeth) {
    let n = 0, k = 0;
    for (const p of crownSamples(t, 6, 12)) {
      const lab = (p[0] - t.frame.o[0]) * t.frame.z[0] + (p[1] - t.frame.o[1]) * t.frame.z[1] + (p[2] - t.frame.o[2]) * t.frame.z[2];
      if (lab < 0) continue;
      n++; if (cavityDepth(L.marks, p) > MOUTH_LIMITS.inShell) k++;
    }
    const inside = n ? k / n : 0;
    out.set(t.fdi, { inside, rendered: inside >= 0.4 });
  }
  return out;
}

/** All KEEL-side mouth checks for one recipe on one face. `lips` (optional): posed lip points with the jaw angle they
 *  were posed at (a viseme sheet); without them, the rest contours are checked. */
export function diagnoseMouth(m: CharacterMouth, L: ArchLayout, opts: { lips?: readonly { readonly points: readonly V3[]; readonly jaw: number }[] } = {}): Finding[] {
  const out: Finding[] = [];
  const own = (fn: string) => `packages/entity/src/character-face/mouth/${fn}`;
  for (const msg of validateMouth(m)) out.push(F("mouth.recipe", "red", own("recipe.ts:validateMouth"), msg, 0, 0));

  // occlusion: the built crowns against the recipe, and no bite into each other at closure
  const occ = measureOcclusion(L.teeth, L.teeth);
  if (Math.abs(occ.overjet - m.occlusion.overjet) > MOUTH_LIMITS.occlusion) out.push(F("mouth.occlusion", "red", own("arch.ts:archLayout"), `overjet ${mm(occ.overjet)} vs recipe ${mm(m.occlusion.overjet)}`, Math.abs(occ.overjet - m.occlusion.overjet), MOUTH_LIMITS.occlusion));
  if (Math.abs(occ.overbite - m.occlusion.overbite) > MOUTH_LIMITS.occlusion) out.push(F("mouth.occlusion", "red", own("arch.ts:archLayout"), `overbite ${mm(occ.overbite)} vs recipe ${mm(m.occlusion.overbite)}`, Math.abs(occ.overbite - m.occlusion.overbite), MOUTH_LIMITS.occlusion));
  const upper = L.teeth.filter((t) => t.jaw === "upper"), lower = L.teeth.filter((t) => t.jaw === "lower");
  let bite = 0, biteAt = "";
  for (const l of lower) for (const p of crownSamples(l, 6, 12)) for (const u of upper) { const d = crownDepth(u, p); if (d > bite) { bite = d; biteAt = `${l.fdi} into ${u.fdi}`; } }
  if (bite > MOUTH_LIMITS.bite) out.push(F("mouth.bite", "red", own("arch.ts:settle"), `crowns overlap at closure (${biteAt}) by ${mm(bite)}`, bite, MOUTH_LIMITS.bite));

  // contacts
  for (const [jaw, teeth] of [["upper", upper], ["lower", lower]] as const) {
    const allow = MOUTH_LIMITS.adjacent + 1 * MM * Math.max(0, m.teeth.crowding - 0.15);
    const o = adjacentOverlap(teeth);
    if (o > allow + 0.05 * MM) out.push(F("mouth.contacts", "red", own("arch.ts:archLayout fitSlack"), `${jaw} neighbouring crowns overlap ${mm(o)}`, o, allow));
  }

  // behind the lips at rest: every crown sample within the lips' width is behind their inner surface by the clearance
  let worst = -Infinity, worstAt = "";
  for (const t of L.teeth) for (const p of crownSamples(t, 6, 12)) {
    const zi = lipInnerZ(L.marks, p[0], t.jaw === "upper");
    if (zi === null) continue;
    const over = p[2] - (zi - MOUTH_LIMITS.behindLips);
    if (over > worst) { worst = over; worstAt = `${t.fdi}`; }
  }
  if (worst > 0) out.push(F("mouth.behind-lips", "red", own("arch.ts:archLayout labialTarget"), `tooth ${worstAt} is ${mm(worst)} past the lips' inner surface less ${mm(MOUTH_LIMITS.behindLips)}`, worst, 0));

  // lips through teeth: posed lip points (with their jaw angle) against every crown, the lower ones carried by the jaw
  const sets = opts.lips ?? [{ points: [...L.marks.innerUpper, ...L.marks.innerLower, ...L.marks.seam, ...L.marks.outerUpper, ...L.marks.outerLower], jaw: 0 }];
  let lt = 0, ltAt = "";
  for (const s of sets) for (const p of s.points) for (const t of L.teeth) {
    const q = t.jaw === "lower" && s.jaw ? jawPoint(L.marks, p, -s.jaw) : p;   // into the jaw's rest frame
    const d = crownDepth(t, q);
    if (d > lt) { lt = d; ltAt = `${t.fdi} (jaw ${s.jaw.toFixed(3)})`; }
  }
  if (lt > MOUTH_LIMITS.lipThroughTeeth) out.push(F("mouth.lip-through-teeth", "red", own("expression/rig.ts (lip handles) or arch.ts"), `a lip point is ${mm(lt)} inside crown ${ltAt}`, lt, MOUTH_LIMITS.lipThroughTeeth));

  // the shell: the front teeth should be seen through it; report what is culled (amber: the shell is the face's)
  const vis = shellVisibility(L);
  const culledFront = [...vis].filter(([fdi, v]) => fdi % 10 <= 2 && !v.rendered).map(([fdi]) => fdi);
  if (culledFront.length) out.push(F("mouth.shell", "amber", "face (MouthMarks.cavity) / mouth/diagnose.ts:shellVisibility", `incisors outside the interior shell (culled): ${culledFront.join(", ")}`, culledFront.length, 0));

  // jaw range
  const aMax = jawAngleFor(L, MOUTH_LIMITS.maxOpening);
  if (aMax > MOUTH_LIMITS.maxJawAngle) out.push(F("mouth.jaw-range", "red", own("arch.ts:jawAngleFor"), `a ${mm(MOUTH_LIMITS.maxOpening)} opening needs ${(aMax * 180 / Math.PI).toFixed(1)} deg`, aMax, MOUTH_LIMITS.maxJawAngle));
  return out;
}

/** The clamp the speech and expression layers apply to the jaw (rad): speech never opens past speechOpening, anything
 *  else never past maxOpening. */
export function jawClamp(L: ArchLayout): { speech: number; max: number } {
  return { speech: jawAngleFor(L, MOUTH_LIMITS.speechOpening), max: jawAngleFor(L, MOUTH_LIMITS.maxOpening) };
}

export { jawOpening, type ToothSpec };
