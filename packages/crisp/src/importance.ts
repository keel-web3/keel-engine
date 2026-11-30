// Importance: what a recipe says about its parts so the renderer knows what it may not break.
//
// A stylized or low-resolution picture loses detail on purpose (fewer scene pixels, cel bands, a
// palette snap, a dither screen, ink). Most surfaces take that well. Lettering and faces do not: a
// 12-texel headline drawn across 5 scene rows and dithered is a smear, and a face whose eyes fall
// between two scene pixels is a blank. So a recipe names the parts that carry meaning, by CLASS:
//
//   text        lettering, numbers, logos that must be read
//   face        eyes, mouths, a character's expression
//   detail      small things that should survive (a gauge's needle, a key's teeth)
//   normal      everything else (the default: never tagged)
//   background  what may degrade first (far scenery, skyboxes, crowds)
//
// Each class has a RULE: which ROUTE its pixels take when the scene pass cannot hold them, the smallest
// size at which its feature still reads, and the size below which it is illegible anyway (so it may
// as well dissolve into the world). The routes:
//
//   stylize     drawn by the scene pass like everything else
//   protect     stays in the scene pass, but exempt from the stylization (no cel, palette, dither, ink);
//               moved to the crisp layer only when the scene's own pixels are too coarse to hold it
//   crisp       drawn again on the crisp layer at output resolution and composited over the scene
//
// Classes are plain data and deterministic: the same recipe and rung always choose the same routes.

/** The importance classes, least important first (their index is their rank and their GPU code). */
export const IMPORTANCE_CLASSES = ["background", "normal", "detail", "face", "text"] as const;
export type Importance = (typeof IMPORTANCE_CLASSES)[number];

/** Where a class's pixels go. */
export const CRISP_ROUTES = ["stylize", "protect", "crisp"] as const;
export type CrispRoute = (typeof CRISP_ROUTES)[number];

export interface ImportanceRule {
  /** Where its pixels go (see above). */
  readonly route: CrispRoute;
  /** The smallest legible feature, in OUTPUT pixels (a glyph's cap height; an eye's height). The legibility guard. */
  readonly minPx: number;
  /** Below this many output pixels the feature is illegible at any resolution: it joins the stylized world (0: never). */
  readonly dissolvePx: number;
}

/**
 * The default rules. Text goes to the crisp layer whenever there is one (7 output pixels is a 5x7 pixel font's
 * cap height); below 3 pixels a word is a texture, so it dissolves into the world (SKYWAY's readable range).
 * Faces and detail stay in the scene, protected, and move to the crisp layer only when the scene's pixels are
 * too coarse. Normal and background content is stylized.
 */
export const IMPORTANCE_RULES: Readonly<Record<Importance, ImportanceRule>> = Object.freeze({
  background: Object.freeze({ route: "stylize", minPx: 0, dissolvePx: 0 }),
  normal: Object.freeze({ route: "stylize", minPx: 0, dissolvePx: 0 }),
  detail: Object.freeze({ route: "protect", minPx: 3, dissolvePx: 0 }),
  face: Object.freeze({ route: "protect", minPx: 6, dissolvePx: 0 }),
  text: Object.freeze({ route: "crisp", minPx: 7, dissolvePx: 3 }),
});

export type ImportanceRules = Readonly<Record<Importance, ImportanceRule>>;

/** The default rules with some classes' fields replaced (a piece's own taste: e.g. text always crisp, dissolvePx 0). */
export function importanceRules(overrides: Partial<Record<Importance, Partial<ImportanceRule>>> = {}): ImportanceRules {
  const out = {} as Record<Importance, ImportanceRule>;
  for (const c of IMPORTANCE_CLASSES) {
    const r = { ...IMPORTANCE_RULES[c], ...overrides[c] };
    if (!CRISP_ROUTES.includes(r.route)) throw new RangeError(`importance ${c}: unknown route ${String(r.route)}`);
    if (!(r.minPx >= 0) || !(r.dissolvePx >= 0)) throw new RangeError(`importance ${c}: minPx and dissolvePx are pixel sizes >= 0`);
    out[c] = Object.freeze(r);
  }
  return Object.freeze(out);
}

/** A class's rank (its index, least important first) and GPU code. */
export function importanceRank(c: Importance): number {
  const i = IMPORTANCE_CLASSES.indexOf(c);
  if (i < 0) throw new RangeError(`unknown importance ${String(c)}`);
  return i;
}
export const isImportance = (v: unknown): v is Importance => typeof v === "string" && (IMPORTANCE_CLASSES as readonly string[]).includes(v);

// ---- recipes: importance by part name

/**
 * A recipe's importance table: part names (the engine's dotted part names, `"plate.text"`, `"head.eye.L"`)
 * to classes. A part takes its longest named prefix: with `{ plate: "detail", "plate.text": "text" }` the plate
 * is detail and its lettering text; an unnamed part is normal.
 */
export type ImportanceTable = Readonly<Record<string, Importance>>;

/**
 * Opt-in name hints: dotted segments that mean a class on their own, for generators whose parts are named
 * well already (`"sign.text"`, `"head.eye.L"`, `"badge.logo"`). A table entry always wins over a hint.
 */
export const IMPORTANCE_HINTS: ImportanceTable = Object.freeze({
  text: "text", label: "text", glyph: "text", glyphs: "text", logo: "text", number: "text", digits: "text", screen: "text",
  face: "face", eye: "face", eyes: "face", mouth: "face", brow: "face", pupil: "face",
  needle: "detail", dial: "detail", gauge: "detail", icon: "detail",
  sky: "background", backdrop: "background", far: "background",
});

/** The class a part takes from a recipe's table (longest dotted prefix), then, with `hints`, from IMPORTANCE_HINTS. */
export function importanceOfPart(part: string, table: ImportanceTable = {}, options: { readonly hints?: boolean } = {}): Importance {
  const segs = part.split(".");
  for (let n = segs.length; n > 0; n -= 1) {
    const c = table[segs.slice(0, n).join(".")];
    if (c !== undefined) {
      if (!isImportance(c)) throw new RangeError(`importance table: ${segs.slice(0, n).join(".")} -> unknown class ${String(c)}`);
      return c;
    }
  }
  if (options.hints) {
    // The deepest hinted segment decides ("badge.logo" is text; "mask.eye.L" a face).
    for (let i = segs.length - 1; i >= 0; i -= 1) { const c = IMPORTANCE_HINTS[segs[i]!]; if (c !== undefined) return c; }
  }
  return "normal";
}

/**
 * Per-vertex importance for a merged mesh, from its parts: `parts[i]` names the part vertex i belongs to (or
 * gives a part index into `names`). The result is a Float32Array of class codes (importanceRank), one a vertex:
 * the `crisp` attribute's first component (see CRISP_VERTEX_GLSL).
 */
export function partImportance(parts: ArrayLike<number>, names: readonly string[], table: ImportanceTable = {}, options: { readonly hints?: boolean } = {}): Float32Array {
  const codes = names.map((n) => importanceRank(importanceOfPart(n, table, options)));
  const out = new Float32Array(parts.length);
  for (let i = 0; i < parts.length; i += 1) out[i] = codes[parts[i]!] ?? 1;
  return out;
}

/**
 * The `crisp` vertex attribute (itemSize 2: class code, feature size in metres) for a mesh whose vertices carry
 * one class each, e.g. modelled lettering merged into a body: `featureM` is its glyph height.
 */
export function crispAttribute(classes: ArrayLike<number>, featureM: number | ArrayLike<number>): Float32Array {
  const out = new Float32Array(classes.length * 2);
  for (let i = 0; i < classes.length; i += 1) {
    out[i * 2] = classes[i]!;
    out[i * 2 + 1] = typeof featureM === "number" ? featureM : (featureM[i] ?? 0);
  }
  return out;
}

// ---- the sprite path (keel/bake): importance as a slot paint

/**
 * The slot paint a class wears in keel/bake's look table (structural, so this module needs no bake import):
 * a protected or crisp class gets no dither screen and no reach, so its colours stay its ramp's own entries.
 * (The outline is the draw call's and stays: it is the pixel art's line, one picture pixel at every size.)
 */
export function importancePaint<P extends { readonly screen?: string | undefined; readonly dither?: number | undefined }>(paint: P, c: Importance, rules: ImportanceRules = IMPORTANCE_RULES): P {
  return rules[c].route === "stylize" ? paint : { ...paint, screen: "none", dither: 0 };
}

// ---- the scene-alpha code (shared with SKYWAY's post, so the film's passes read it unchanged)

/**
 * The scene target's alpha carries the code. Opaque surfaces write 1 (a piece may use integers >= 1 for its own
 * style classes). An importance surface writes CRISP_CODE: the stylize pass leaves it plain, and the composite
 * shows the crisp layer there. A translucent layer in front leaves a signed veil on top (GLASS_VEIL adds 0.2 x its
 * coverage, SMOKE_VEIL takes 0.08 x its coverage), so the composite knows how much of a crisp pixel it covers.
 */
export const CRISP_CODE = 0.3;
/** The band a veiled CRISP_CODE stays inside (a denser layer lifts it out: found by depth instead). */
export const CRISP_BAND: readonly [number, number] = Object.freeze([0.15, 0.62]) as readonly [number, number];
/** The crisp layer's alpha for a surface the composite masks by the scene's code (screens, signs, whole parts). */
export const LAYER_MASKED = 1;
/** The crisp layer's alpha for a surface the composite depth-tests against the scene (modelled lettering, too thin for a mask). */
export const LAYER_DEPTH = 0.5;

/** Blend state for see-through glass: the usual colour blend; the scene's alpha gains 0.2 x coverage (the glass veil). */
export const GLASS_VEIL = Object.freeze({
  blending: "custom", blendEquation: "add", blendSrc: "src-alpha", blendDst: "one-minus-src-alpha",
  blendEquationAlpha: "add", blendSrcAlpha: "constant-alpha", blendDstAlpha: "one", blendAlpha: 0.2,
} as const);
/** Blend state for smoke, smog and dust: the usual colour blend; the scene's alpha loses 0.08 x coverage (the smoke veil). */
export const SMOKE_VEIL = Object.freeze({
  blending: "custom", blendEquation: "add", blendSrc: "src-alpha", blendDst: "one-minus-src-alpha",
  blendEquationAlpha: "reverse-subtract", blendSrcAlpha: "constant-alpha", blendDstAlpha: "one", blendAlpha: 0.08,
} as const);

/** How much of a pixel a veil covers, from its offset on the code (the composite lets a veil take at most half). */
export function veilCoverage(veil: number): number {
  return Math.min(1, Math.max(0, veil > 0 ? veil / 0.2 : -veil / 0.08));
}

/** Decode a scene alpha: is it an importance pixel, and the veil over it (+ glass, - smoke). */
export function decodeCode(alpha: number): { readonly crisp: boolean; readonly veil: number } {
  const crisp = alpha >= CRISP_BAND[0] && alpha < CRISP_BAND[1];
  return { crisp, veil: crisp ? alpha - CRISP_CODE : 0 };
}
