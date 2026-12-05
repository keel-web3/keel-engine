// Footwear: the `footwear` section of a keel.character@1 recipe. Every field is an explicit value or drawn from its own
// choice stream, choiceStream(seed, "footwear.<field>"). The recipe splits in two on purpose:
//   - the GEOMETRY fields (program, toe, heel, sole, shaft, spring) decide the last and the mesh: they are the cache key;
//   - the LOOK fields (palette, leather) are material uniforms only: a colour change never rebuilds a shoe.
import { choiceStream } from "../species.ts";

export type ProgramId = "sneaker" | "chelsea" | "driver";
export type ToeShape = "round" | "almond" | "square";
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
};

const P = (o: Partial<Record<Slot, string>>, base: Record<Slot, string>): Palette =>
  Object.fromEntries(SLOTS.map((s) => [s, hex(o[s] ?? base[s])])) as unknown as Palette;
const SNEAKER_BASE: Record<Slot, string> = { upper: "#ECE8DF", overlay: "#E3DCCB", accent: "#E3DCCB", cup: "#F1EEE6", outsole: "#B9875A", lace: "#F2F0EA", lining: "#D9D4C8", thread: "#E6E0D2", metal: "#C9C6BE", edge: "#F1EEE6" };
const BOOT_BASE: Record<Slot, string> = { upper: "#17161A", overlay: "#17161A", accent: "#232126", cup: "#141316", outsole: "#2B2622", lace: "#1A191C", lining: "#6B4A33", thread: "#2A2826", metal: "#8E8A84", edge: "#1E1B1A" };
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
};

/** Which programs a family wears (weights; STYLE.md "shoes" lines mapped onto the programs built so far). */
const FAMILY_PROGRAMS: Readonly<Record<Family, readonly (readonly [ProgramId, number])[]>> = {
  STREET: [["sneaker", 6], ["chelsea", 1]],
  SYNTH: [["sneaker", 2], ["chelsea", 2], ["driver", 2]],
  NIGHT: [["chelsea", 4], ["sneaker", 2], ["driver", 1]],
  TECH: [["sneaker", 4], ["chelsea", 1]],
  WORK: [["chelsea", 3], ["sneaker", 1]],
  GLAM: [["chelsea", 3], ["driver", 1]],
  TAILOR: [["chelsea", 3], ["driver", 3], ["sneaker", 1]],
};

type Pick<T> = T | "seeded";
export interface FootwearChoices {
  readonly family?: Family;
  readonly program?: Pick<ProgramId>;
  readonly toe?: Pick<ToeShape>;
  readonly heel?: Pick<number>;
  readonly colourway?: Pick<number>;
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
  const program = c.program && c.program !== "seeded" ? c.program : weighted(choiceStream(seed, "footwear.program").f(), FAMILY_PROGRAMS[fam]);
  const base = PROGRAMS[program];
  const toe = c.toe && c.toe !== "seeded" ? c.toe
    : program === "sneaker" ? "round" : weighted<ToeShape>(choiceStream(seed, "footwear.toe").f(), program === "chelsea" ? [["almond", 3], ["round", 2], ["square", 1]] : [["round", 3], ["almond", 1]]);
  const range: Record<ProgramId, [number, number]> = { sneaker: [0.024, 0.029], chelsea: [0.024, 0.040], driver: [0.011, 0.015] };
  const heel = typeof c.heel === "number" ? c.heel : range[program][0] + (range[program][1] - range[program][0]) * choiceStream(seed, "footwear.heel").f();
  const pals = PALETTES[program];
  const ci = typeof c.colourway === "number" ? c.colourway % pals.length : Math.floor(choiceStream(seed, "footwear.colourway").f() * pals.length) % pals.length;
  const [palette, suede, gloss] = pals[ci]!;
  return { geometry: { ...base, toe, heel: Math.round(heel * 10000) / 10000 }, look: { palette, suede, gloss } };
}

/** The geometry part of a recipe as a fixed-order text (the canonical build's cache key, with the engine lock). */
export function geometryKey(g: ShoeGeometry): string {
  const n = (v: number) => (Math.round(v * 1e6) / 1e6).toFixed(6);
  return [g.program, g.toe, n(g.heel), n(g.sole), n(g.shaft), n(g.spring), g.eyelets].join("|");
}
