// Skin tone (keel.character@1 `skin.tone`): a melanin + haemoglobin + carotene model on the Monk Skin Tone scale.
// The base tone runs along the measured Monk Skin Tone swatches (Google, CC-BY 4.0: ten tones spanning human skin,
// lightest to deepest), interpolated in log reflectance by the melanin index m (0 = tone 1 .. 1 = tone 10). The
// undertone and the person's own blood and carotene act on it as absorbers with their spectral shapes (eumelanin ~
// lambda^-3.3, pheomelanin ~ lambda^-4.8, oxy-haemoglobin's alpha/beta bands in the green, carotene in the blue), at
// three wavelengths standing for linear R / G / B (650 / 550 / 460 nm). Output: the linear albedo the skin shader takes
// (uAlbedo); a tone change is uniforms only.
export type RGB = readonly [number, number, number];
export type Undertone = "cool" | "neutral" | "warm" | "olive";
export const UNDERTONES: readonly Undertone[] = ["cool", "neutral", "warm", "olive"];

const lin = (hex: string): RGB => {
  const c = [0, 2, 4].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255).map((v) => (v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4));
  return [c[0]!, c[1]!, c[2]!];
};
/** The Monk Skin Tone scale, linear sRGB (tone 1 .. 10). */
// (the two deepest swatches are display colours darker and more neutral than deep skin's measured albedo: diffuse
// reflectance of the deepest skin is still ~5-8 % in the red (spectrophotometry of Fitzpatrick V-VI skin). They are
// set to that, keeping their hue order; without it the deepest tones fell under the film's black floor)
export const MST: readonly RGB[] = [...["f6ede4", "f3e7db", "f7ead0", "eadaba", "d7bd96", "a07e56", "825c43", "604134"].map(lin), [0.075, 0.04, 0.027] as RGB, [0.05, 0.028, 0.019] as RGB];

/** Spectral shapes at R / G / B (relative). */
const EU: RGB = [1, 1.45, 2.1];          // eumelanin (softened by scattering)
const PHEO: RGB = [1, 1.9, 3.6];         // pheomelanin
const HB: RGB = [0.05, 1, 0.75];         // oxy-haemoglobin (the alpha/beta bands)
const CAR: RGB = [0, 0.15, 1];           // carotene / bilirubin

export interface SkinToneSpec {
  /** melanin index 0 (Monk 1) .. 1 (Monk 10) */
  readonly melanin: number;
  readonly undertone: Undertone;
  /** undertone strength 0..1 */
  readonly undertoneK: number;
  /** the person's own blood (rosiness) and carotene (golden), -1..1 around the scale's */
  readonly blood: number;
  readonly carotene: number;
}

/** Where on the Monk scale a melanin index sits (1..10). */
export const monkOf = (m: number): number => 1 + 9 * Math.min(1, Math.max(0, m));
export const melaninOfMonk = (t: number): number => Math.min(1, Math.max(0, (t - 1) / 9));

/** The base tone along the scale (log-linear between swatches). */
export function monkColour(m: number): RGB {
  const f = Math.min(1, Math.max(0, m)) * 9, i = Math.min(8, Math.floor(f)), t = f - i;
  const a = MST[i]!, b = MST[i + 1]!;
  return [0, 1, 2].map((c) => Math.exp(Math.log(a[c]!) * (1 - t) + Math.log(b[c]!) * t)) as unknown as RGB;
}

/** The linear skin albedo for a tone spec (the shader's uAlbedo). */
export function skinAlbedo(s: SkinToneSpec): RGB {
  const base = monkColour(s.melanin);
  const k = s.undertoneK;
  // undertone as absorbers: cool = more blood, less carotene; warm = pheomelanin and carotene; olive = a little
  // eumelanin in the red and carotene with less blood (the greenish-gold cast)
  let hb = 0.06 * s.blood, car = 0.08 * s.carotene, ph = 0, eu = 0, olive = 0;
  if (s.undertone === "cool") { hb += 0.1 * k; car -= 0.05 * k; }
  else if (s.undertone === "warm") { ph += 0.035 * k; car += 0.1 * k; }
  else if (s.undertone === "olive") { olive = 0.08 * k; car += 0.06 * k; hb -= 0.05 * k; }
  const out = [0, 1, 2].map((c) => {
    const a = eu * EU[c]! + ph * PHEO[c]! + hb * HB[c]! + car * CAR[c]! + olive * [0.75, 0.3, 0.7][c]!;
    return Math.min(0.95, Math.max(0.004, base[c]! * Math.exp(-a)));
  });
  return out as unknown as RGB;
}

/** Fit a measured linear colour (a commission's photo, sampled on lit cheek skin) back to a tone spec. */
export function toneOfColour(c: RGB): SkinToneSpec {
  let best: SkinToneSpec = { melanin: 0.5, undertone: "neutral", undertoneK: 0, blood: 0, carotene: 0 }, bestE = Infinity;
  for (let i = 0; i <= 90; i++) for (const u of UNDERTONES) for (const k of [0, 0.5, 1]) for (const b of [-0.6, 0, 0.6]) {
    const s: SkinToneSpec = { melanin: i / 90, undertone: u, undertoneK: k, blood: b, carotene: 0 };
    const a = skinAlbedo(s);
    const e = [0, 1, 2].reduce((acc, j) => acc + (Math.log(a[j]!) - Math.log(Math.max(1e-4, c[j]!))) ** 2, 0);
    if (e < bestE) { bestE = e; best = s; }
  }
  return best;
}

/** Named tones for the commission vocabulary (Monk 1..10, and the common words). */
export const TONE_NAMES: Readonly<Record<string, number>> = {
  "porcelain": 1, "very-fair": 1.5, "fair": 2.2, "light": 3, "light-medium": 4, "medium": 5, "tan": 5.8, "olive-medium": 5.5,
  "brown": 6.6, "medium-deep": 7.3, "deep": 8.4, "very-deep": 9.3, "ebony": 10,
};
