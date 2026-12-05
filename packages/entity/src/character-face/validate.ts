// The face recipe's own checks (pure: the geometric checks, lids closing, glasses and hoops seated, the hair off the
// scalp, the 128 px identity distance, run on the built head in the engine: SKYWAY src/face-validate.ts). Here: every
// field inside its bounds, the combinations that read as a distortion rather than a person (re-tuned when seeded, only
// reported when pinned), and the face's distinctiveness against the population (z-score root-sum-square).
import { FACE_FIELDS, FIELD_RANGES, type FaceField } from "./anthro.ts";
import { DISTINCT_MAX, type CharacterFace, type CharacterSkin, albedoOf } from "./recipe.ts";

export interface FaceIssue { readonly check: string; readonly value: number; readonly need: number; readonly field: string; readonly fixed: boolean }

const lstar = (c: readonly number[]): number => { const y = 0.2126 * c[0]! + 0.7152 * c[1]! + 0.0722 * c[2]!; const f = y > 216 / 24389 ? Math.cbrt(y) : (24389 / 27 * y + 16) / 116; return 116 * f - 16; };

export function validateFace(face: CharacterFace, skin: CharacterSkin, opts: { fix?: boolean; pinned?: ReadonlySet<string> } = {}): { face: CharacterFace; issues: FaceIssue[]; numbers: Record<string, number> } {
  const pinned = opts.pinned ?? new Set<string>();
  const v: Record<string, number> = { ...face.var };
  const issues: FaceIssue[] = [];
  const numbers: Record<string, number> = {};
  const fix = (f: FaceField, to: number, check: string, need: number) => {
    const can = opts.fix && !pinned.has(f);
    issues.push({ check, value: +v[f]!.toFixed(5), need, field: f, fixed: !!can });
    if (can) v[f] = to;
  };
  for (const f of FACE_FIELDS) { const r = FIELD_RANGES[f]; if (v[f]! < r.lo - 1e-12 || v[f]! > r.hi + 1e-12) fix(f, Math.min(r.hi, Math.max(r.lo, v[f]!)), "bounds", f === "hooded" ? 1 : r.hi); }
  // a monolid has no crease to hood
  if (v.monolid! > 0.5 && v.hooded! > 0.4) fix("hooded", 0.4 * (1 - v.monolid!) + 0.1, "monolid-hooded", 0.4);
  // big eyes set wide and protruding together read as a doll (the look the head was pushed away from)
  const doll = v.eyeSize! / FIELD_RANGES.eyeSize.sd + Math.max(0, v.eyeSpacing! / FIELD_RANGES.eyeSpacing.sd) - Math.min(0, v.eyeDepth! / FIELD_RANGES.eyeDepth.sd);
  numbers.doll = +doll.toFixed(2);
  if (doll > 4.2) fix("eyeSize", v.eyeSize! * 0.5, "doll-eyes", 4.2);
  // a long chin under a long midface on a narrow face: a horse face, not a long one
  const longF = v.chinLength! / FIELD_RANGES.chinLength.sd + v.midface! / FIELD_RANGES.midface.sd - v.faceWidth! / FIELD_RANGES.faceWidth.sd;
  numbers.long = +longF.toFixed(2);
  if (longF > 5.5) fix("chinLength", v.chinLength! * 0.4, "long-face", 5.5);
  // distinctiveness (continuous fields)
  let ss = 0;
  for (const f of FACE_FIELDS) if (!["hooded", "monolid", "cleft", "nasolabialDepth", "underEye", "cheekHollow"].includes(f)) ss += (v[f]! / FIELD_RANGES[f].sd) ** 2;
  numbers.distinct = +Math.sqrt(ss).toFixed(2);
  if (Math.sqrt(ss) > DISTINCT_MAX * 1.35) issues.push({ check: "distinctiveness", value: numbers.distinct, need: DISTINCT_MAX * 1.35, field: "face", fixed: false });
  // skin: in the engine's readable range (deep skin above the film's black floor, light below its clip)
  const a = albedoOf(skin);
  numbers["skin.L"] = +lstar(a).toFixed(1);
  if (lstar(a) < 12) issues.push({ check: "skin-black-floor", value: numbers["skin.L"]!, need: 12, field: "skin.tone", fixed: false });
  return { face: { ...face, var: v as unknown as CharacterFace["var"] }, issues, numbers };
}
