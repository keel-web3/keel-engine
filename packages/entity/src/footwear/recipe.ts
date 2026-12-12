// Footwear: the `footwear` section of a keel.character@1 recipe. Every field is an explicit value or drawn from its own
// choice stream, choiceStream(seed, "footwear.<field>"). The recipe splits in two on purpose:
//   - the GEOMETRY fields (program, toe, heel, sole, shaft, spring) decide the last and the mesh: they are the cache key;
//   - the LOOK fields (palette, leather) are material uniforms only: a colour change never rebuilds a shoe.
import { publishedStream } from "../species.ts";

export type ProgramId =
  // closed: the last's shell upper on a sole
  | "sneaker" | "hightop" | "runner" | "slipon" | "chelsea" | "combat" | "blockboot" | "loafer" | "driver"
  // open: a footbed and straps / bands over the visible foot
  | "mule" | "slide" | "flipflop" | "strappy" | "gladiator" | "platform";
/** How a program is made: a closed shell upper, or an open footbed with straps (the foot shows). */
export const OPEN_PROGRAMS: ReadonlySet<ProgramId> = new Set<ProgramId>(["mule", "slide", "flipflop", "strappy", "gladiator", "platform"]);
/** The sole a program stands on. */
export type SoleKind = "cup" | "foam" | "lug" | "leather" | "nub" | "bed";
export const SOLE_OF: Readonly<Record<ProgramId, SoleKind>> = {
  sneaker: "cup", hightop: "cup", slipon: "cup", runner: "foam", combat: "lug", chelsea: "leather", blockboot: "leather", loafer: "leather", driver: "nub",
  mule: "bed", slide: "bed", flipflop: "bed", strappy: "bed", gladiator: "bed", platform: "bed",
};
/** The upper's material (a look field: a uniform, never geometry). */
export type UpperMaterial = "leather" | "suede" | "canvas" | "rubber" | "patent";
export const UPPER_MATERIALS: readonly UpperMaterial[] = ["leather", "suede", "canvas", "rubber", "patent"];
export type ToeShape = "round" | "almond" | "square";
/** How a closed shoe fastens (SYSTEM.md 9.y). Absent: the program's own (laces on the laced programs, the blockboot's
 *  zip, the Chelsea's gores). "lace" on a laced program is that default; "strap" lays flat hook-and-loop straps across
 *  the opening (the tongue stays, the laces and eyelets go); "buckle" the same straps each through a metal buckle on the
 *  lateral side; "maryjane" cuts the upper low round an open instep with one buckled strap across it. Open programs
 *  ignore it (their straps are the program). */
export type Closure = "lace" | "strap" | "buckle" | "maryjane";
export const CLOSURE_KINDS: readonly Closure[] = ["lace", "strap", "buckle", "maryjane"];
export type RGB = readonly [number, number, number];
/** The style families of pairing/costume/research/STYLE.md. */
export type Family = "STREET" | "SYNTH" | "NIGHT" | "TECH" | "WORK" | "GLAM" | "TAILOR";

export interface ShoeGeometry {
  readonly program: ProgramId;
  readonly toe: ToeShape;
  /** floor to the heel seat (the heel's height under the footbed), real m */
  readonly heel: number;
  /** floor to the footbed under the ball (the forefoot stack), real m */
  readonly sole: number;
  /** the collar / shaft top over the ankle joint (m; negative: below it) */
  readonly shaft: number;
  /** the toe's rise off the floor at its tip (m) */
  readonly spring: number;
  /** lace pairs (laced programs) */
  readonly eyelets: number;
  /** the fastening (absent: the program's own; see Closure) */
  readonly closure?: Closure;
}

/** Colour slots the shader reads (uniform array; the mesh stores only the slot index). */
export const SLOTS = ["upper", "overlay", "accent", "cup", "outsole", "lace", "lining", "thread", "metal", "edge"] as const;
export type Slot = (typeof SLOTS)[number];
export type Palette = Readonly<Record<Slot, RGB>>;

export interface ShoeLook {
  readonly palette: Palette;
  /** the upper's main leather: 0 smooth (gloss in .gloss), 1 suede / nubuck */
  readonly suede: number;
  /** smooth leather gloss, 0 matte .. 1 polished */
  readonly gloss: number;
  /** the upper's material (leather / suede / canvas / rubber / patent); suede and gloss follow it */
  readonly material?: UpperMaterial;
}

export interface FootwearRecipe { readonly geometry: ShoeGeometry; readonly look: ShoeLook }

const hex = (h: string): RGB => {
  const c = (i: number) => { const v = parseInt(h.slice(1 + i, 3 + i), 16) / 255; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return [c(0), c(2), c(4)];
};

/** The programs' own defaults (real m). */
export const PROGRAMS: Readonly<Record<ProgramId, ShoeGeometry>> = {
  // a court sneaker on a stitched rubber cupsole: 3 cm heel stack, 2 cm forefoot, laced, padded collar under the ankle bone
  sneaker: { program: "sneaker", toe: "round", heel: 0.026, sole: 0.017, shaft: -0.006, spring: 0.011, eyelets: 6 },
  // a Chelsea boot: leather upper, elastic side gores, Goodyear-welted leather sole, stacked 3 cm block heel
  chelsea: { program: "chelsea", toe: "almond", heel: 0.032, sole: 0.012, shaft: 0.072, spring: 0.008, eyelets: 0 },
  // a driving moccasin: one-piece suede wrap with a raised apron, rubber nub sole that climbs the heel, collar lace
  driver: { program: "driver", toe: "round", heel: 0.013, sole: 0.007, shaft: -0.022, spring: 0.007, eyelets: 0 },
  // a basketball high-top: the court sneaker's cupsole, a padded shaft over the ankle bone, laced to the top
  hightop: { program: "hightop", toe: "round", heel: 0.027, sole: 0.018, shaft: 0.045, spring: 0.011, eyelets: 8 },
  // a running shoe: engineered-mesh upper with welded overlays, a thick rockered foam midsole and rubber pods
  runner: { program: "runner", toe: "round", heel: 0.034, sole: 0.024, shaft: -0.004, spring: 0.016, eyelets: 6 },
  // a canvas slip-on: vulcanised cupsole with a foxing stripe, elastic gores under the vamp, padded collar
  slipon: { program: "slipon", toe: "round", heel: 0.022, sole: 0.016, shaft: -0.012, spring: 0.008, eyelets: 0 },
  // a combat boot: lace-to-toe-ish laced shaft to mid-shin, toe cap, lugged rubber sole, padded collar
  combat: { program: "combat", toe: "round", heel: 0.036, sole: 0.022, shaft: 0.105, spring: 0.01, eyelets: 9 },
  // a block-heel ankle boot: side zip, almond toe, leather sole on a 5.5 cm block heel
  blockboot: { program: "blockboot", toe: "almond", heel: 0.055, sole: 0.01, shaft: 0.085, spring: 0.007, eyelets: 0 },
  // a penny loafer: moccasin apron with a raised seam, saddle strap, leather sole, low stacked heel
  loafer: { program: "loafer", toe: "round", heel: 0.024, sole: 0.01, shaft: -0.024, spring: 0.007, eyelets: 0 },
  // a block-heel mule: a closed-toe vamp, backless, a leather sole on a 5 cm block heel
  mule: { program: "mule", toe: "almond", heel: 0.05, sole: 0.01, shaft: -0.05, spring: 0.006, eyelets: 0 },
  // a pool slide: one wide band over the instep on a contoured footbed
  slide: { program: "slide", toe: "round", heel: 0.024, sole: 0.017, shaft: -0.05, spring: 0.006, eyelets: 0 },
  // a flip-flop: a thong post between the first and second toes, a Y of straps, a flat foam sole
  flipflop: { program: "flipflop", toe: "round", heel: 0.016, sole: 0.012, shaft: -0.05, spring: 0.004, eyelets: 0 },
  // a strappy heeled sandal: toe strap, an ankle strap with a buckle, a slim block heel
  strappy: { program: "strappy", toe: "square", heel: 0.065, sole: 0.008, shaft: 0.012, spring: 0.004, eyelets: 0 },
  // a flat gladiator: a T-strap and rings up the ankle to mid-shin, a spine down the back
  gladiator: { program: "gladiator", toe: "round", heel: 0.014, sole: 0.01, shaft: 0.12, spring: 0.004, eyelets: 0 },
  // a platform sandal: a thick footbed (3.5 cm under the ball, 9 cm under the heel), two wide straps and an ankle strap
  platform: { program: "platform", toe: "square", heel: 0.085, sole: 0.035, shaft: 0.012, spring: 0.004, eyelets: 0 },
};

const P = (o: Partial<Record<Slot, string>>, base: Record<Slot, string>): Palette =>
  Object.fromEntries(SLOTS.map((s) => [s, hex(o[s] ?? base[s])])) as unknown as Palette;
const SNEAKER_BASE: Record<Slot, string> = { upper: "#ECE8DF", overlay: "#E3DCCB", accent: "#E3DCCB", cup: "#F1EEE6", outsole: "#B9875A", lace: "#F2F0EA", lining: "#D9D4C8", thread: "#E6E0D2", metal: "#C9C6BE", edge: "#F1EEE6" };
const BOOT_BASE: Record<Slot, string> = { upper: "#17161A", overlay: "#17161A", accent: "#232126", cup: "#141316", outsole: "#2B2622", lace: "#1A191C", lining: "#6B4A33", thread: "#2A2826", metal: "#8E8A84", edge: "#1E1B1A" };
const SANDAL_BASE: Record<Slot, string> = { upper: "#6F4A2E", overlay: "#6F4A2E", accent: "#5A3A22", cup: "#C9A97A", outsole: "#3B2A20", lace: "#4A3020", lining: "#C8B79C", thread: "#D8CCB4", metal: "#B8A57A", edge: "#3B2A20" };
const DRIVER_BASE: Record<Slot, string> = { upper: "#6F4A2E", overlay: "#6F4A2E", accent: "#5A3A22", cup: "#3B2A20", outsole: "#3B2A20", lace: "#4A3020", lining: "#C8B79C", thread: "#D8CCB4", metal: "#B8A57A", edge: "#3B2A20" };

/** Colourways per program (STYLE.md palettes: bone, black, oxblood, tobacco, olive, faded indigo; accents sparingly). */
export const PALETTES: Readonly<Record<ProgramId, readonly (readonly [Palette, number, number])[]>> = {
  sneaker: [
    [P({}, SNEAKER_BASE), 0, 0.25],                                                                 // all-bone court
    [P({ overlay: "#1C1B1F", accent: "#1C1B1F" }, SNEAKER_BASE), 0, 0.3],                            // bone + black overlays
    [P({ overlay: "#4A6592", accent: "#4A6592", lace: "#ECE8DF" }, SNEAKER_BASE), 1, 0.2],             // bone + faded-indigo suede
    [P({ overlay: "#6B6B43", accent: "#6B6B43", outsole: "#9A7550" }, SNEAKER_BASE), 1, 0.2],          // bone + olive suede, gum
    [P({ upper: "#1C1B1F", overlay: "#1C1B1F", accent: "#2A282D", cup: "#ECE8DF", lace: "#1C1B1F", lining: "#2A282D", thread: "#2A282D" }, SNEAKER_BASE), 0, 0.3],
  ],
  chelsea: [
    [P({}, BOOT_BASE), 0, 0.22],                                                                   // black calf, soft (waxed, not mirrored)
    [P({ upper: "#5A3422", overlay: "#5A3422", accent: "#3A2419", lining: "#8A6A4A", thread: "#4A2E1E", edge: "#3A2419", cup: "#3A2419" }, BOOT_BASE), 1, 0.15], // tobacco suede
    [P({ upper: "#4A1E22", overlay: "#4A1E22", accent: "#2A1416", thread: "#3A1A1C" }, BOOT_BASE), 0, 0.55], // oxblood
    [P({}, BOOT_BASE), 0, 0.5],                                                                    // black calf, polished
  ],
  driver: [
    [P({}, DRIVER_BASE), 1, 0.1],
    [P({ upper: "#22324A", overlay: "#22324A", accent: "#1A2638", lace: "#1A2638", outsole: "#2A2A2E", cup: "#2A2A2E", edge: "#2A2A2E" }, DRIVER_BASE), 1, 0.1],
    [P({ upper: "#1C1B1F", overlay: "#1C1B1F", accent: "#141316", lace: "#141316", outsole: "#2A2A2E", cup: "#2A2A2E", edge: "#2A2A2E", thread: "#3A3A3E" }, DRIVER_BASE), 0, 0.5],
  ],
  hightop: [
    [P({}, SNEAKER_BASE), 0, 0.25],
    [P({ upper: "#1C1B1F", overlay: "#1C1B1F", accent: "#ECE8DF", cup: "#ECE8DF", lace: "#1C1B1F", lining: "#2A282D", thread: "#2A282D" }, SNEAKER_BASE), 0, 0.3],
    [P({ overlay: "#7A2028", accent: "#7A2028", lace: "#ECE8DF" }, SNEAKER_BASE), 0, 0.3],
    [P({ upper: "#3E4A2E", overlay: "#3E4A2E", accent: "#2C3322", outsole: "#9A7550", lace: "#ECE8DF" }, SNEAKER_BASE), 1, 0.2],
  ],
  runner: [
    [P({ upper: "#C9CDD3", overlay: "#2B2F36", accent: "#FF5A36", cup: "#F1EEE6", outsole: "#2B2F36", lace: "#F2F0EA", thread: "#C9CDD3" }, SNEAKER_BASE), 0, 0.3],
    [P({ upper: "#1D2026", overlay: "#3A3F48", accent: "#C8F24A", cup: "#1D2026", outsole: "#3A3F48", lace: "#1D2026", lining: "#3A3F48", thread: "#3A3F48" }, SNEAKER_BASE), 0, 0.3],
    [P({ upper: "#E8E4DA", overlay: "#B5AE9C", accent: "#5A7A9A", cup: "#E8E4DA", outsole: "#8A8478", lace: "#E8E4DA" }, SNEAKER_BASE), 0, 0.3],
    [P({ upper: "#2A3550", overlay: "#F2F0EA", accent: "#F2F0EA", cup: "#F2F0EA", outsole: "#2A3550", lace: "#F2F0EA" }, SNEAKER_BASE), 0, 0.3],
  ],
  slipon: [
    [P({ upper: "#1C1B1F", overlay: "#1C1B1F", accent: "#1C1B1F", cup: "#F1EEE6", lining: "#2A282D" }, SNEAKER_BASE), 0, 0.2],
    [P({}, SNEAKER_BASE), 0, 0.2],
    [P({ upper: "#5A6B4A", overlay: "#5A6B4A", accent: "#5A6B4A", outsole: "#9A7550" }, SNEAKER_BASE), 0, 0.2],
    [P({ upper: "#7A2028", overlay: "#7A2028", accent: "#7A2028" }, SNEAKER_BASE), 0, 0.2],
  ],
  combat: [
    [P({ lace: "#141316" }, BOOT_BASE), 0, 0.3],
    [P({ upper: "#4A3524", overlay: "#4A3524", accent: "#3A2719", lace: "#2A1D14", thread: "#C9B48A", outsole: "#1E1B1A" }, BOOT_BASE), 1, 0.15],
    [P({ upper: "#4A1E22", overlay: "#4A1E22", accent: "#2A1416", thread: "#3A1A1C", lace: "#141316" }, BOOT_BASE), 0, 0.45],
    [P({ upper: "#4B4A3A", overlay: "#4B4A3A", accent: "#3A3A2C", lace: "#2A2A22", outsole: "#2B2622" }, BOOT_BASE), 0, 0.2],
  ],
  blockboot: [
    [P({}, BOOT_BASE), 0, 0.3],
    [P({ upper: "#6A4A34", overlay: "#6A4A34", accent: "#4A3324", lining: "#8A6A4A", thread: "#4A2E1E", edge: "#3A2419" }, BOOT_BASE), 1, 0.15],
    [P({ upper: "#D8CBB4", overlay: "#D8CBB4", accent: "#B8A88E", lining: "#C8B79C", thread: "#B8A88E", edge: "#6A5A48", outsole: "#6A5A48" }, BOOT_BASE), 1, 0.15],
    [P({ upper: "#4A1E22", overlay: "#4A1E22", accent: "#2A1416", thread: "#3A1A1C" }, BOOT_BASE), 0, 0.6],
  ],
  loafer: [
    [P({ upper: "#3A2016", overlay: "#3A2016", accent: "#2A160E", lining: "#B89A72", thread: "#3A2016", edge: "#2A160E" }, BOOT_BASE), 0, 0.45],
    [P({}, BOOT_BASE), 0, 0.5],
    [P({ upper: "#5A3422", overlay: "#5A3422", accent: "#3A2419", lining: "#B89A72", thread: "#4A2E1E", edge: "#3A2419" }, BOOT_BASE), 1, 0.15],
    [P({ upper: "#4A1E22", overlay: "#4A1E22", accent: "#2A1416", thread: "#3A1A1C" }, BOOT_BASE), 0, 0.55],
  ],
  mule: [
    [P({ lining: "#B89A72" }, BOOT_BASE), 0, 0.35],
    [P({ upper: "#D8CBB4", overlay: "#D8CBB4", accent: "#B8A88E", lining: "#C8B79C", edge: "#6A5A48", outsole: "#6A5A48" }, BOOT_BASE), 1, 0.15],
    [P({ upper: "#7A2028", overlay: "#7A2028", accent: "#5A161C", lining: "#B89A72" }, BOOT_BASE), 0, 0.5],
    [P({ upper: "#2E4A3A", overlay: "#2E4A3A", accent: "#22382C", lining: "#B89A72" }, BOOT_BASE), 1, 0.15],
  ],
  slide: [
    [P({ upper: "#1C1B1F", cup: "#1C1B1F", outsole: "#2A282D", edge: "#2A282D", lining: "#1C1B1F", accent: "#ECE8DF" }, SANDAL_BASE), 0, 0.3],
    [P({}, SANDAL_BASE), 0, 0.3],
    [P({ upper: "#ECE8DF", cup: "#ECE8DF", outsole: "#D9D4C8", edge: "#D9D4C8", lining: "#ECE8DF" }, SANDAL_BASE), 0, 0.3],
    [P({ upper: "#6B6B43", cup: "#2A282D", outsole: "#2A282D", edge: "#2A282D" }, SANDAL_BASE), 1, 0.15],
  ],
  flipflop: [
    [P({ upper: "#1C1B1F", cup: "#2A282D", outsole: "#1C1B1F", edge: "#2A282D" }, SANDAL_BASE), 0, 0.2],
    [P({ upper: "#E8B44A", cup: "#F1EEE6", outsole: "#2A6B8A", edge: "#2A6B8A" }, SANDAL_BASE), 0, 0.2],
    [P({ upper: "#6F4A2E", cup: "#C9A97A", outsole: "#3B2A20", edge: "#3B2A20" }, SANDAL_BASE), 0, 0.35],
    [P({ upper: "#ECE8DF", cup: "#ECE8DF", outsole: "#B9875A", edge: "#B9875A" }, SANDAL_BASE), 0, 0.2],
  ],
  strappy: [
    [P({ upper: "#17161A", cup: "#17161A", outsole: "#17161A", edge: "#17161A", lining: "#6B4A33", metal: "#C9B48A" }, SANDAL_BASE), 0, 0.45],
    [P({ upper: "#C9A07A", cup: "#C9A07A", outsole: "#6A4A34", edge: "#6A4A34", lining: "#D8C0A0", metal: "#C9B48A" }, SANDAL_BASE), 0, 0.4],
    [P({ upper: "#7A2028", cup: "#7A2028", outsole: "#2A1416", edge: "#2A1416", lining: "#B89A72", metal: "#C9C6BE" }, SANDAL_BASE), 0, 0.5],
    [P({ upper: "#B8B4AC", cup: "#B8B4AC", outsole: "#2A282D", edge: "#2A282D", lining: "#D9D4C8", metal: "#E0DED8" }, SANDAL_BASE), 0, 0.9],
  ],
  gladiator: [
    [P({}, SANDAL_BASE), 0, 0.3],
    [P({ upper: "#17161A", cup: "#2A282D", outsole: "#17161A", edge: "#17161A", metal: "#8E8A84" }, SANDAL_BASE), 0, 0.35],
    [P({ upper: "#C9A97A", cup: "#E3D4B4", outsole: "#8A6A4A", edge: "#8A6A4A" }, SANDAL_BASE), 0, 0.3],
  ],
  platform: [
    [P({ upper: "#17161A", cup: "#C9A97A", outsole: "#2A282D", edge: "#8A6A4A", metal: "#C9B48A" }, SANDAL_BASE), 0, 0.4],
    [P({ upper: "#6F4A2E", cup: "#C9A97A", outsole: "#3B2A20", edge: "#8A6A4A" }, SANDAL_BASE), 1, 0.15],
    [P({ upper: "#ECE8DF", cup: "#ECE8DF", outsole: "#D9D4C8", edge: "#D9D4C8" }, SANDAL_BASE), 0, 0.4],
  ],
};

/** The upper materials each program comes in (weights; the colourway's own suede / gloss is the "leather" look). */
export const MATERIALS: Readonly<Record<ProgramId, readonly (readonly [UpperMaterial, number])[]>> = {
  sneaker: [["leather", 5], ["suede", 2], ["canvas", 2]], hightop: [["leather", 4], ["suede", 2], ["canvas", 3]],
  runner: [["canvas", 1]], slipon: [["canvas", 5], ["suede", 1], ["leather", 1]],
  chelsea: [["leather", 4], ["suede", 2], ["patent", 1]], combat: [["leather", 5], ["suede", 1], ["patent", 1]],
  blockboot: [["leather", 3], ["suede", 2], ["patent", 1]], loafer: [["leather", 4], ["suede", 2], ["patent", 1]],
  driver: [["suede", 3], ["leather", 1]], mule: [["leather", 3], ["suede", 2], ["patent", 1]],
  slide: [["rubber", 4], ["leather", 2], ["suede", 1]], flipflop: [["rubber", 4], ["leather", 2]],
  strappy: [["leather", 4], ["patent", 2], ["suede", 1]], gladiator: [["leather", 4], ["suede", 1]],
  platform: [["leather", 3], ["suede", 2], ["patent", 1]],
};

/** A colourway in a material: the look the shader gets. "leather" keeps the colourway's own suede / gloss. */
export function lookOf(program: ProgramId, colourway: number, material?: UpperMaterial): ShoeLook {
  const pals = PALETTES[program], [palette, suede, gloss] = pals[((colourway % pals.length) + pals.length) % pals.length]!;
  if (!material) return { palette, suede, gloss, material: suede > 0.5 ? "suede" : "leather" };
  if (material === "suede") return { palette, suede: 1, gloss: 0.1, material };
  if (material === "patent") return { palette, suede: 0, gloss: 0.95, material };
  if (material === "canvas") return { palette, suede: 0, gloss: 0.05, material };
  if (material === "rubber") return { palette, suede: 0, gloss: 0.35, material };
  return { palette, suede: 0, gloss: suede > 0.5 ? 0.3 : gloss, material };
}

/** Which programs a family wears (weights; STYLE.md "shoes" lines mapped onto the programs built so far). */
const FAMILY_PROGRAMS: Readonly<Record<Family, readonly (readonly [ProgramId, number])[]>> = {
  STREET: [["sneaker", 5], ["hightop", 3], ["slipon", 2], ["runner", 2], ["slide", 2], ["chelsea", 1], ["combat", 1]],
  SYNTH: [["sneaker", 2], ["chelsea", 2], ["driver", 2], ["platform", 2], ["strappy", 2], ["blockboot", 2], ["mule", 1]],
  NIGHT: [["chelsea", 3], ["blockboot", 3], ["strappy", 3], ["combat", 2], ["sneaker", 1], ["driver", 1], ["mule", 2]],
  TECH: [["runner", 4], ["sneaker", 3], ["hightop", 2], ["slide", 1], ["chelsea", 1]],
  WORK: [["combat", 4], ["chelsea", 3], ["sneaker", 1], ["hightop", 1]],
  GLAM: [["strappy", 4], ["platform", 3], ["mule", 3], ["blockboot", 2], ["chelsea", 1], ["gladiator", 2]],
  TAILOR: [["loafer", 4], ["chelsea", 3], ["driver", 3], ["mule", 1], ["sneaker", 1]],
};
/** Summer / beach: the sandals (a family can be overridden by an explicit program). */
export const SANDAL_PROGRAMS: readonly ProgramId[] = ["slide", "flipflop", "strappy", "gladiator", "platform", "mule"];

type Pick<T> = T | "seeded";
export interface FootwearChoices {
  readonly family?: Family;
  readonly program?: Pick<ProgramId>;
  readonly toe?: Pick<ToeShape>;
  readonly heel?: Pick<number>;
  readonly colourway?: Pick<number>;
  readonly material?: Pick<UpperMaterial>;
}

const weighted = <T>(u: number, l: readonly (readonly [T, number])[]): T => {
  let tot = 0; for (const [, w] of l) tot += w;
  let a = u * tot;
  for (const [v, w] of l) { if (a < w) return v; a -= w; }
  return l[l.length - 1]![0];
};

/** The footwear section from a seed and any explicit values (explicit wins; "seeded" or absent draws). */
export function footwearOf(seed: unknown, c: FootwearChoices = {}): FootwearRecipe {
  const fam = c.family ?? "STREET";
  const program = c.program && c.program !== "seeded" ? c.program : weighted(publishedStream(seed, "footwear.program").f(), FAMILY_PROGRAMS[fam]);
  const base = PROGRAMS[program];
  const TOES: Partial<Record<ProgramId, readonly (readonly [ToeShape, number])[]>> = {
    chelsea: [["almond", 3], ["round", 2], ["square", 1]], blockboot: [["almond", 3], ["square", 2], ["round", 1]], loafer: [["round", 3], ["almond", 2]],
    driver: [["round", 3], ["almond", 1]], mule: [["almond", 3], ["square", 2], ["round", 1]], strappy: [["square", 2], ["almond", 2], ["round", 1]],
    platform: [["square", 2], ["round", 2]],
  };
  const toe = c.toe && c.toe !== "seeded" ? c.toe : TOES[program] ? weighted<ToeShape>(publishedStream(seed, "footwear.toe").f(), TOES[program]!) : base.toe;
  const range: Record<ProgramId, [number, number]> = {
    sneaker: [0.024, 0.029], hightop: [0.025, 0.03], runner: [0.03, 0.038], slipon: [0.02, 0.024], chelsea: [0.024, 0.040], combat: [0.032, 0.042],
    blockboot: [0.045, 0.065], loafer: [0.02, 0.028], driver: [0.011, 0.015], mule: [0.04, 0.06], slide: [0.02, 0.028], flipflop: [0.013, 0.019],
    strappy: [0.05, 0.075], gladiator: [0.012, 0.018], platform: [0.075, 0.095],
  };
  const heel = typeof c.heel === "number" ? c.heel : range[program][0] + (range[program][1] - range[program][0]) * publishedStream(seed, "footwear.heel").f();
  const pals = PALETTES[program];
  const ci = typeof c.colourway === "number" ? c.colourway % pals.length : Math.floor(publishedStream(seed, "footwear.colourway").f() * pals.length) % pals.length;
  const material = c.material && c.material !== "seeded" ? c.material : weighted(publishedStream(seed, "footwear.material").f(), MATERIALS[program]);
  return { geometry: { ...base, toe, heel: Math.round(heel * 10000) / 10000 }, look: lookOf(program, ci, material) };
}

/** The geometry part of a recipe as a fixed-order text (the canonical build's cache key, with the engine lock). */
export function geometryKey(g: ShoeGeometry): string {
  const n = (v: number) => (Math.round(v * 1e6) / 1e6).toFixed(6);
  // (a closure joins the key only when given, so every key built before closures stays the same)
  return [g.program, g.toe, n(g.heel), n(g.sole), n(g.shaft), n(g.spring), g.eyelets, ...(g.closure ? [g.closure] : [])].join("|");
}
