// Toenail polish: a seeded part of the footwear section. Every field draws from its own stream,
// choiceStream(seed, "footwear.polish.<field>"), or takes an explicit value. Polish is material only: uniforms for the
// barefoot shader (barefoot-glsl.ts), never geometry (the nails are the foot's, barefoot.ts).
//   kind     none | nude | red | dark | neon | chrome | glitter | french
//   colour   the lacquer (linear RGB); french: the sheer base, tip the white tip; glitter: the base, flake the flakes
//   finish   0 matte .. 1 high gloss (top coat)
//   chip     0 fresh .. 1 worn: chips bitten out of the free edge, then scuffed patches over the plate
import { publishedStream } from "../species.ts";
import type { RGB } from "./recipe.ts";

export type PolishKind = "none" | "nude" | "red" | "dark" | "neon" | "chrome" | "glitter" | "french";
export const POLISH_KINDS: readonly PolishKind[] = ["none", "nude", "red", "dark", "neon", "chrome", "glitter", "french"];

export interface Polish {
  readonly kind: PolishKind;
  readonly colour: RGB;
  /** french: the tip; glitter: the flakes; otherwise the colour again */
  readonly accent: RGB;
  readonly finish: number;
  /** 0 a cream lacquer .. 1 a chrome (mirror) film */
  readonly metal: number;
  /** glitter flake density, 0 none */
  readonly glitter: number;
  readonly chip: number;
  /** a 0..1 number that places the chips and the flakes (so two feet with the same polish differ) */
  readonly pattern: number;
}

export interface PolishChoices {
  readonly kind?: PolishKind | "seeded";
  readonly colour?: number | "seeded";
  readonly finish?: number | "seeded";
  readonly chip?: number | "seeded";
}

const lin = (h: string): RGB => {
  const c = (i: number) => { const v = parseInt(h.slice(1 + i, 3 + i), 16) / 255; return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4); };
  return [c(0), c(2), c(4)];
};

/** The shades per kind (sRGB hex). */
export const POLISH_SHADES: Readonly<Record<PolishKind, readonly string[]>> = {
  none: ["#000000"],
  nude: ["#D9B4A0", "#C99A86", "#E6C9BC", "#B4846F", "#D8A89A"],
  red: ["#A80F1A", "#8A0B17", "#C21B2A", "#6E0914", "#D02A2A", "#B3122E"],
  dark: ["#1C1216", "#2A1838", "#141C34", "#3A0D1C", "#18261E", "#0E0E10"],
  neon: ["#FF2E9A", "#3DFF1E", "#FF6A12", "#22E4E8", "#FFE81A", "#B21CFF"],
  chrome: ["#C4C8D0", "#D6B04A", "#B8774A", "#A7B2C6", "#C8A6DA", "#9AD0C2"],
  glitter: ["#E9E9F2", "#FFD27A", "#FF86D4", "#86D8FF", "#C0A0FF"],
  french: ["#F7F4EE"],
};
const GLITTER_BASE = ["#20161C", "#E8D6D0", "#3A1430", "#0F1830", "#F0E0E8"];
const FRENCH_BASE = ["#F1D3CC", "#EBCDC4", "#F3DCD6"];

/** The polish from a seed and any explicit values (explicit wins). */
export function polishOf(seed: unknown, c: PolishChoices = {}): Polish {
  const kind: PolishKind = c.kind && c.kind !== "seeded" ? c.kind
    : publishedStream(seed, "footwear.polish.kind").weighted<PolishKind>([["none", 3], ["nude", 2], ["red", 3], ["dark", 2], ["neon", 1], ["chrome", 1], ["glitter", 1], ["french", 1.5]]);
  const shades = POLISH_SHADES[kind];
  const ci = typeof c.colour === "number" ? c.colour : Math.floor(publishedStream(seed, "footwear.polish.colour").f() * 997);
  const finishS = publishedStream(seed, "footwear.polish.finish");
  const finish = typeof c.finish === "number" ? c.finish
    : kind === "chrome" ? 0.95 : finishS.chance(0.2) ? finishS.between(0.05, 0.25) : finishS.between(0.82, 1);
  const chipS = publishedStream(seed, "footwear.polish.chip");
  const u = chipS.f();
  const chip = kind === "none" ? 0 : typeof c.chip === "number" ? c.chip : u < 0.6 ? u / 0.6 * 0.08 : u < 0.9 ? 0.1 + (u - 0.6) / 0.3 * 0.3 : 0.4 + (u - 0.9) / 0.1 * 0.4;
  const pattern = publishedStream(seed, "footwear.polish.pattern").f();
  const shade = lin(shades[ci % shades.length]!);
  let colour = shade, accent = shade;
  if (kind === "french") { colour = lin(FRENCH_BASE[ci % FRENCH_BASE.length]!); accent = shade; }
  if (kind === "glitter") { colour = lin(GLITTER_BASE[ci % GLITTER_BASE.length]!); accent = shade; }
  return {
    kind, colour, accent, finish: Math.round(finish * 1000) / 1000, metal: kind === "chrome" ? 1 : 0,
    glitter: kind === "glitter" ? 0.55 : 0, chip: Math.round(chip * 1000) / 1000, pattern: Math.round(pattern * 1e6) / 1e6,
  };
}

/** The barefoot shader's polish uniforms (plain values; the host wraps them). A polish change is only these. */
export function polishUniformValues(p: Polish): Record<string, number | number[]> {
  const kindId: Record<PolishKind, number> = { none: 0, nude: 1, red: 1, dark: 1, neon: 1, chrome: 2, glitter: 3, french: 4 };
  return {
    uPolishKind: kindId[p.kind], uPolishCol: [...p.colour], uPolishAccent: [...p.accent], uPolishFinish: p.finish,
    uPolishMetal: p.metal, uPolishGlitter: p.glitter, uPolishChip: p.chip, uPolishPattern: p.pattern,
    // neons glow a little (fluorescent pigment re-emits)
    uPolishNeon: p.kind === "neon" ? 1 : 0,
  };
}
