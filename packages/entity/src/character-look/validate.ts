// Readability of a look at 128 px and in the film's neon light (BIBLE §7). Measured on lit albedo under two lights:
// the neutral studio and the film's key (magenta key, cyan fill, STYLE.md §1). A failing seeded field is re-tuned
// (the hair's dye lift / melanin, a frame's colour or rim); a pinned field (a commission's likeness, a saved character)
// is never changed, only reported. Skin tone is never an input to a fix (BIBLE §4.2): it is read, not written.
import type { CharacterLook } from "./recipe.ts";
import { meanHairColour, strandColour, type HairPigment, type RGB } from "./pigment.ts";
import { irisColour } from "./iris.ts";

/** The film's light on a surface facing the camera: magenta key and cyan fill (relative, white = [1, 1, 1]). */
export const FILM_LIGHT: RGB = [0.7 * 1.0 + 0.3 * 0.3, 0.7 * 0.42 + 0.3 * 0.85, 0.7 * 0.82 + 0.3 * 1.0];
export const NEUTRAL_LIGHT: RGB = [1, 1, 1];

/** Where along the lengths the hair's read is sampled (roots and the last tips excluded). */
const HAIR_LIGHT_S = [0.2, 0.35, 0.5, 0.65, 0.8, 0.9] as const;

export const lstar = (c: RGB, light: RGB = NEUTRAL_LIGHT): number => {
  const y = 0.2126 * c[0] * light[0] + 0.7152 * c[1] * light[1] + 0.0722 * c[2] * light[2];
  const f = y > 216 / 24389 ? Math.cbrt(y) : (24389 / 27 * y + 16) / 116;
  return 116 * f - 16;
};

export interface LookIssue { readonly check: string; readonly light: "neutral" | "film"; readonly value: number; readonly need: number; readonly field: string; readonly fixed: boolean }

/** The hair's mean read (lengths 0.2 .. 0.9, grey share mixed, the dye at its placement's typical coverage). */
export function hairRead(look: CharacterLook): RGB {
  const c = look.hair.colour;
  if (c.mode === "rgb") {
    const m = (a: RGB, b: RGB, t: number): RGB => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
    return m(c.mid, c.tip, 0.4);
  }
  const dye = look.hair.dye;
  const cover = !dye ? 0 : dye.placement === "full" ? 1 : dye.placement === "peekaboo" ? 0.1 : dye.placement === "money-pieces" ? 0.12 : dye.placement === "tips" || dye.placement === "ombre" ? 0.45 : dye.params[0] * 0.6;
  const acc: [number, number, number] = [0, 0, 0];
  for (const s of HAIR_LIGHT_S) {
    const c0 = meanHairColour(c.pigment, dye, s, 0), c1 = meanHairColour(c.pigment, dye, s, 1);
    for (let i = 0; i < 3; i++) acc[i] = acc[i]! + (c0[i]! * (1 - cover) + c1[i]! * cover) / HAIR_LIGHT_S.length;
  }
  return acc;
}

/** Validate (and with fix, re-tune the seeded fields) a look against a skin albedo. Returns the look and the issues. */
export function validateLook(look: CharacterLook, skin: RGB, opts: { fix?: boolean; pinned?: ReadonlySet<string> } = {}): { look: CharacterLook; issues: LookIssue[]; numbers: Record<string, number> } {
  const issues: LookIssue[] = [];
  let out = look;
  const pinned = opts.pinned ?? new Set<string>();
  const numbers: Record<string, number> = {};
  // 1. hair vs skin, ≥ 12 L* in both lights
  for (let iter = 0; iter < 6; iter++) {
    const h = hairRead(out);
    const dn = Math.abs(lstar(h) - lstar(skin)), df = Math.abs(lstar(h, FILM_LIGHT) - lstar(skin, FILM_LIGHT));
    numbers["hairSkinL.neutral"] = +dn.toFixed(1); numbers["hairSkinL.film"] = +df.toFixed(1);
    if (dn >= 12 && df >= 12) break;
    const canFix = opts.fix && !pinned.has("hair") && out.hair.colour.mode === "pigment";
    if (!canFix || iter === 5) {
      issues.push({ check: "hair-vs-skin", light: dn < 12 ? "neutral" : "film", value: +Math.min(dn, df).toFixed(1), need: 12, field: "hair.colour", fixed: false });
      break;
    }
    // move the hair away from the skin's value: darker if the hair is the darker of the two, else lighter
    const c = out.hair.colour as Extract<CharacterLook["hair"]["colour"], { mode: "pigment" }>;
    const darker = lstar(h) <= lstar(skin);
    const k = darker ? 1.6 : 0.55;
    const pig: HairPigment = { ...c.pigment, melanin: { eu: c.pigment.melanin.eu * k, pheo: c.pigment.melanin.pheo * (darker ? 1.2 : 0.8) } };
    const dye = out.hair.dye && out.hair.dye.placement === "full" && !darker ? { ...out.hair.dye, lift: Math.min(1, out.hair.dye.lift + 0.1) } : out.hair.dye;
    out = { ...out, hair: { ...out.hair, colour: { ...c, pigment: pig }, dye } };
    issues.push({ check: "hair-vs-skin", light: dn < 12 ? "neutral" : "film", value: +Math.min(dn, df).toFixed(1), need: 12, field: "hair.colour (seeded melanin re-tuned)", fixed: true });
  }
  // 2. an unnatural dye that cannot show: deposited on an unlifted dark base it is only a tint
  const dye = out.hair.dye, col = out.hair.colour;
  if (dye && col.mode === "pigment") {
    const nat = strandColour(col.pigment, null, 0.6, 0), dyed = strandColour(col.pigment, dye, 0.6, 1);
    const shift = Math.hypot(lstar(dyed) - lstar(nat), (dyed[0] - dyed[2]) * 100 - (nat[0] - nat[2]) * 100, (dyed[1] - dyed[0]) * 100 - (nat[1] - nat[0]) * 100);
    numbers["dyeShift"] = +shift.toFixed(1);
    if (shift < 6) {
      const fix = opts.fix && !pinned.has("hair.dye");
      if (fix) out = { ...out, hair: { ...out.hair, dye: { ...dye, lift: Math.max(dye.lift, 0.9) } } };
      issues.push({ check: "dye-shows", light: "neutral", value: +shift.toFixed(1), need: 6, field: "hair.dye.lift", fixed: !!fix });
    }
  }
  // 3. the iris reads against the sclera (an eye never washes out), unless the contact is a deliberate white-out
  const sclera: RGB = [0.56, 0.5, 0.47];
  const iris = out.eyes.mode === "rgb" ? out.eyes.iris : irisColour(out.eyes.iris.outer);
  const di = lstar(sclera) - lstar(iris);
  numbers["irisScleraL"] = +di.toFixed(1);
  if (di < 15) issues.push({ check: "iris-vs-sclera", light: "neutral", value: +di.toFixed(1), need: 15, field: "eyes", fixed: false });
  // 4. eyewear: the band across the eyes reads against the skin at 128 px (frame weight x contrast + the lens)
  const e = out.eyewear;
  if (e) {
    const rimShare = e.rim === "rimless" ? 0.02 : e.rim === "wire" ? Math.min(0.25, e.rimW * 90) : Math.min(0.5, e.rimW * 80);
    const lensA = (e.lens.alpha + e.lens.alphaBot) / 2;
    const band = (light: RGB) => {
      const fl = lstar(e.frame.colour, light), ll = lstar(e.lens.tint, light), sl = lstar(skin, light);
      return rimShare * fl + (1 - rimShare) * (lensA * ll + (1 - lensA) * sl);
    };
    const bn = Math.abs(band(NEUTRAL_LIGHT) - lstar(skin)), bf = Math.abs(band(FILM_LIGHT) - lstar(skin, FILM_LIGHT));
    numbers["eyewearBandL.neutral"] = +bn.toFixed(1); numbers["eyewearBandL.film"] = +bf.toFixed(1);
    if (Math.min(bn, bf) < 6) {
      const fix = opts.fix && !pinned.has("eyewear");
      if (fix && e.lens.kind === "clear") {
        // clear lenses: the frame carries the read: a heavier, darker rim (never the skin)
        const dark = lstar(e.frame.colour) > lstar(skin) - 20;
        out = { ...out, eyewear: { ...e, rimW: e.rim === "wire" ? Math.max(e.rimW, 0.0013) : Math.max(e.rimW, 0.0045), frame: dark ? { ...e.frame, colour: [0.02, 0.018, 0.02], colour2: [0.05, 0.03, 0.02] } : e.frame } };
      }
      issues.push({ check: "eyewear-band", light: bn < 6 ? "neutral" : "film", value: +Math.min(bn, bf).toFixed(1), need: 6, field: "eyewear.frame / rimW", fixed: !!fix && e.lens.kind === "clear" });
    }
  }
  // 5. polish vs skin (a bare nail is meant to be quiet): a polish that vanishes into the skin is a nude, reported
  const p = out.hands.polish;
  if (p.kind !== "none" && p.kind !== "clear") {
    const dp = Math.abs(lstar(p.colour, FILM_LIGHT) - lstar(skin, FILM_LIGHT));
    numbers["polishSkinL.film"] = +dp.toFixed(1);
  }
  return { look: out, issues, numbers };
}
