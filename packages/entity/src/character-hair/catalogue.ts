// The hair STYLE CATALOGUE: every style a named recipe (hair.style.<family>.<variant>) that a commission, an AI or a
// person can ask for by name. Each entry is a set of pins over the HairStyle fields (the primitives it fixes), a
// plain-language description and the visual features that identify it, and the primitives it leaves OPEN (seeded per
// character: texture, colour, part, bangs, exact lengths...). No style is gendered: every entry applies to every base,
// and seeding (hairOf) draws every field from the full range on both frames, weighted by base but never excluding.
//
// New guide programs are available as explicit commissions without expanding
// the published catalogue or its seeded defaults.
import type { HairStyle, HairPins } from "./recipe.ts";

export interface StyleEntry {
  readonly id: string;
  readonly family: string;
  /** what it is, for people and models choosing it */
  readonly description: string;
  /** what identifies it on sight */
  readonly features: readonly string[];
  readonly pins: Partial<HairStyle>;
  /** the HairStyle fields it leaves to the seed (or to further pins) */
  readonly open: readonly (keyof HairStyle)[];
}

const LOOSE_OPEN = ["texture", "curl", "part", "bangs", "length", "volume", "layering", "density", "frizz", "sweep"] as const;
const SHORT_OPEN = ["texture", "curl", "part", "length", "volume", "density", "frizz"] as const;
const e = (id: string, description: string, features: string[], pins: Partial<HairStyle>, open: readonly (keyof HairStyle)[]): StyleEntry =>
  ({ id, family: id.split(".")[2]!, description, features, pins, open });

export const STYLE_CATALOGUE: readonly StyleEntry[] = [
  // ---- long and mid, loose
  e("hair.style.long.loose", "Long hair worn down, past the shoulders, in any texture.", ["lengths past the shoulders", "falls over the back and shoulders", "moves in clumps"], { cut: "long", tie: "none" }, LOOSE_OPEN),
  e("hair.style.mid.loose", "Mid-length hair worn down, to the shoulders or just past.", ["ends at or just below the shoulders"], { cut: "mid", tie: "none" }, LOOSE_OPEN),
  e("hair.style.shoulder.loose", "Shoulder-length, one length or softly layered.", ["ends at the shoulder line"], { cut: "lob", layering: 0.4, tie: "none" }, LOOSE_OPEN),
  // ---- ponytails and buns
  e("hair.style.ponytail.high", "A high ponytail tied at the crown.", ["elastic at the crown", "tail falls from high on the back of the head"], { tie: "high-ponytail" }, ["texture", "curl", "length", "volume", "frizz", "density"]),
  e("hair.style.ponytail.mid", "A ponytail tied at the back of the head.", ["elastic at the back", "tail hangs between the shoulder blades"], { tie: "ponytail" }, ["texture", "curl", "length", "volume", "frizz", "density"]),
  e("hair.style.ponytail.low", "A low ponytail at the nape.", ["elastic at the nape", "tail lies on the back"], { tie: "low-ponytail" }, ["texture", "curl", "length", "volume", "frizz", "density"]),
  e("hair.style.bun.top", "A bun on top of the head.", ["round knot on the crown"], { tie: "bun" }, ["texture", "curl", "length", "frizz", "density"]),
  e("hair.style.bun.low", "A low bun at the nape.", ["round knot at the nape"], { tie: "low-bun" }, ["texture", "curl", "length", "frizz", "density"]),
  e("hair.style.bun.messy", "A loose, messy bun with strands escaping.", ["knot on the crown", "loose strands and flyaways"], { tie: "bun", frizz: 0.7 }, ["texture", "curl", "length", "density"]),
  e("hair.style.top-knot.man-bun", "A top knot (man bun): the lengths gathered into a small knot high on the head.", ["small knot high on the back of the crown", "sides pulled back"], { tie: "top-knot" }, ["texture", "curl", "length", "density", "frizz"]),
  // ---- bangs (with any loose cut)
  e("hair.style.bangs.blunt", "Straight-across bangs to the brows.", ["one straight line across the forehead"], { bangs: { kind: "blunt", length: 0.09 } }, ["cut", ...LOOSE_OPEN.filter((f) => f !== "bangs")]),
  e("hair.style.bangs.curtain", "Curtain bangs parted in the middle, sweeping to each side.", ["parted fringe", "frames the face"], { bangs: { kind: "curtain", length: 0.1 } }, ["cut", ...LOOSE_OPEN.filter((f) => f !== "bangs")]),
  e("hair.style.bangs.side-swept", "Bangs swept to one side across the forehead.", ["diagonal fringe"], { bangs: { kind: "side-swept", length: 0.1 } }, ["cut", ...LOOSE_OPEN.filter((f) => f !== "bangs")]),
  e("hair.style.bangs.wispy", "Thin, see-through bangs.", ["sparse fringe", "forehead shows through"], { bangs: { kind: "wispy", length: 0.08 } }, ["cut", ...LOOSE_OPEN.filter((f) => f !== "bangs")]),
  e("hair.style.bangs.micro", "Very short bangs well above the brows.", ["short straight fringe high on the forehead"], { bangs: { kind: "micro", length: 0.032 } }, ["cut", ...LOOSE_OPEN.filter((f) => f !== "bangs")]),
  // ---- bobs and lobs
  e("hair.style.bob.blunt", "A blunt bob: one length at the jaw.", ["even edge at the jaw line"], { cut: "bob", layering: 0.05, tie: "none" }, ["texture", "curl", "part", "bangs", "volume", "density", "frizz"]),
  e("hair.style.bob.a-line", "An A-line bob: shorter at the back, longer toward the face.", ["edge slopes down toward the chin"], { cut: "bob", length: { top: 0.13, front: 0.17, sides: 0.15, back: 0.09 }, tie: "none" }, ["texture", "curl", "part", "bangs", "volume", "density", "frizz"]),
  e("hair.style.bob.layered", "A layered bob with texture through the ends.", ["broken, layered ends at the jaw"], { cut: "bob", layering: 0.6, tie: "none" }, ["texture", "curl", "part", "bangs", "volume", "density", "frizz"]),
  e("hair.style.lob.blunt", "A long bob to the collarbone.", ["even edge between jaw and shoulder"], { cut: "lob", layering: 0.1, tie: "none" }, ["texture", "curl", "part", "bangs", "volume", "density", "frizz"]),
  // ---- pixies
  e("hair.style.pixie.classic", "A classic pixie: short back and sides, a little length on top.", ["tapered nape", "short sides over the ears", "soft top"], { cut: "pixie", frizz: 0.1 }, SHORT_OPEN),
  e("hair.style.pixie.textured", "A textured pixie, piecey on top.", ["piecey separated top", "short sides"], { cut: "pixie", frizz: 0.45, volume: 0.6 }, SHORT_OPEN),
  // ---- buzz guards
  e("hair.style.buzz.1", "A #1 buzz (about 3 mm all over).", ["scalp shows through", "even all over"], { cut: "buzz", length: { top: 0.003, front: 0.003, sides: 0.0025, back: 0.0025 } }, ["texture", "density", "recession"]),
  e("hair.style.buzz.2", "A #2 buzz (about 6 mm).", ["even short cover", "scalp tone underneath"], { cut: "buzz", length: { top: 0.006, front: 0.006, sides: 0.005, back: 0.005 } }, ["texture", "density", "recession"]),
  e("hair.style.buzz.4", "A #4 buzz (about 12 mm).", ["short even cover, scalp hidden"], { cut: "buzz", length: { top: 0.012, front: 0.012, sides: 0.01, back: 0.01 } }, ["texture", "density", "recession"]),
  e("hair.style.crew.classic", "A crew cut: short top, shorter tapered sides.", ["top a few cm", "tapered sides and back"], { cut: "crop", length: { top: 0.03, front: 0.035, sides: 0.01, back: 0.012 }, bangs: { kind: "none", length: 0 } }, ["texture", "curl", "part", "density", "frizz", "sweep"]),
  // ---- fades
  e("hair.style.fade.low", "A low fade: the sides blend from skin-short just above the ears.", ["fade starts just above the ear", "any top"], { cut: "fade", fade: { height: 0.02, length: 0.0015 } }, ["texture", "curl", "length", "part", "density", "frizz", "sweep"]),
  e("hair.style.fade.mid", "A mid fade, blending from the temple line.", ["fade at temple height"], { cut: "fade", fade: { height: 0.035, length: 0.001 } }, ["texture", "curl", "length", "part", "density", "frizz", "sweep"]),
  e("hair.style.fade.high", "A high fade up to the parietal ridge.", ["sides almost bare to the top's corner"], { cut: "fade", fade: { height: 0.055, length: 0.0008 } }, ["texture", "curl", "length", "part", "density", "frizz", "sweep"]),
  e("hair.style.fade.skin", "A skin (bald) fade: the sides shaved to the skin at the bottom.", ["bare skin at the bottom of the sides"], { cut: "fade", fade: { height: 0.04, length: 0.0002 } }, ["texture", "curl", "length", "part", "density", "frizz", "sweep"]),
  // ---- other short cuts
  e("hair.style.undercut.classic", "An undercut: a longer top over sides and back cut very short, no blend.", ["disconnected long top", "very short sides"], { cut: "undercut" }, ["texture", "curl", "length", "part", "density", "frizz", "sweep"]),
  e("hair.style.side-part.classic", "A side part: short sides, the top combed over from a deep side parting.", ["deep side parting", "top combed across"], { cut: "crop", part: { kind: "left", x: 0.034 }, bangs: { kind: "none", length: 0 }, sweep: 0.2 }, ["texture", "curl", "length", "density", "frizz"]),
  e("hair.style.slick-back.classic", "Slicked back: the top combed straight back off the face.", ["combed straight back", "sleek, shiny"], { cut: "slick-back" }, ["length", "density"]),
  e("hair.style.crop.classic", "A short textured crop.", ["short, textured top", "short sides"], { cut: "crop" }, ["texture", "curl", "length", "part", "bangs", "density", "frizz"]),
  e("hair.style.crop.french", "A French crop: short sides and a short blunt fringe.", ["short straight fringe high on the forehead", "short sides"], { cut: "crop", bangs: { kind: "micro", length: 0.03 }, sweep: -0.5 }, ["texture", "curl", "length", "density", "frizz"]),
  e("hair.style.quiff.classic", "A quiff: the front lifted up and back.", ["front swept up"], { cut: "quiff" }, ["texture", "curl", "length", "density", "frizz"]),
  e("hair.style.afro.round", "An afro: coily hair worn out in a rounded shape.", ["rounded halo silhouette", "coils"], { cut: "afro" }, ["texture", "curl", "length", "volume", "density"]),
  e("hair.style.bald.shaved", "A shaved head.", ["bare scalp"], { cut: "bald" }, ["recession"]),
];

export const STYLE_IDS: readonly string[] = STYLE_CATALOGUE.map((s) => s.id);
export const EXTENDED_STYLE_CATALOGUE: readonly StyleEntry[] = [
  e("hair.style.mohawk.classic", "A tall, narrow crest from forehead to nape with shaved sides.", ["narrow continuous upright crest", "close-shaved sides"], { cut:"mohawk", tie:"none", texture:"straight", volume:.88 }, ["length", "density"]),
  e("hair.style.fauxhawk.classic", "A shorter raised centre ridge blended into tapered sides.", ["soft wide ridge", "tapered side texture"], { cut:"fauxhawk", tie:"none", volume:.66 }, ["length", "texture", "curl", "frizz"]),
  e("hair.style.pigtails.high", "Two separate high loose tails with a clean centre part.", ["symmetrical side gathers", "two loose lengths"], { cut:"long", tie:"pigtails" }, ["length", "texture", "curl"]),
  e("hair.style.pigtails.braided", "Two braided tails gathered high on opposite sides.", ["two separate braids", "divided scalp gather"], { cut:"long", tie:"braided-pigtails", frizz:.08 }, ["length", "texture"]),
  e("hair.style.braid.french", "An integrated French braid from crown to nape and a single braided length.", ["raised centre braid feeds from the scalp", "one tapered low tail"], { cut:"long", tie:"french-braid", frizz:.06 }, ["length", "texture"]),
  e("hair.style.cornrows.straight-back", "Close parallel braids following the scalp from front to nape.", ["parallel scalp tracks", "exposed parts between rows"], { cut:"cornrows", tie:"none", frizz:.03 }, ["length", "density"]),
  e("hair.style.box-braids.shoulder", "Hanging individual braids rooted in discrete scalp sections.", ["separate draping braids", "small sectioned parts"], { cut:"box-braids", tie:"none", frizz:.04 }, ["length", "density"]),
];

/** Rounded synthetic curls for an explicitly commissioned costume wig. Dye comes from the look recipe. */
export const CLOWN_WIG_STYLE: Partial<HairStyle> = {
  cut:"afro", tie:"none", texture:"curly", curl:{radius:.010,pitch:.028},
  length:{top:.26,front:.24,sides:.255,back:.25}, volume:1, density:1.18, frizz:.09,
  recession:0, thinning:0, part:{kind:"none",x:0},
};

export function styleEntry(id: string): StyleEntry | undefined {
  return STYLE_CATALOGUE.find(s => s.id === id) ?? EXTENDED_STYLE_CATALOGUE.find(s => s.id === id);
}
/** Pins for a named style (merged under any explicit style pins). */
export function stylePins(id: string, over: Partial<HairStyle> = {}): HairPins {
  const s = styleEntry(id);
  if (!s) throw new Error(`unknown hair style ${id}`);
  return { style: { ...s.pins, ...over } };
}
/** The catalogue name of a style (the most specific entry whose pins it matches; tie and bangs before the cut). */
export function styleIdOf(st: HairStyle): string {
  const tieId = { "high-ponytail": "hair.style.ponytail.high", ponytail: "hair.style.ponytail.mid", "low-ponytail": "hair.style.ponytail.low", bun: st.frizz >= 0.6 ? "hair.style.bun.messy" : "hair.style.bun.top", "low-bun": "hair.style.bun.low", "top-knot": "hair.style.top-knot.man-bun", braid: "hair.style.braid.single", pigtails: "hair.style.pigtails.high", "braided-pigtails": "hair.style.pigtails.braided", "french-braid": "hair.style.braid.french", none: "" }[st.tie];
  if (tieId) return tieId;
  switch (st.cut) {
    case "long": return "hair.style.long.loose";
    case "mid": return "hair.style.mid.loose";
    case "lob": return st.layering > 0.25 ? "hair.style.shoulder.loose" : "hair.style.lob.blunt";
    case "bob": return st.length.front > st.length.back * 1.5 ? "hair.style.bob.a-line" : st.layering > 0.4 ? "hair.style.bob.layered" : "hair.style.bob.blunt";
    case "pixie": return st.frizz > 0.35 ? "hair.style.pixie.textured" : "hair.style.pixie.classic";
    case "buzz": return st.length.top < 0.0045 ? "hair.style.buzz.1" : st.length.top < 0.009 ? "hair.style.buzz.2" : "hair.style.buzz.4";
    case "fade": return st.fade.length < 0.0004 ? "hair.style.fade.skin" : st.fade.height < 0.028 ? "hair.style.fade.low" : st.fade.height < 0.045 ? "hair.style.fade.mid" : "hair.style.fade.high";
    case "crop": return Math.abs(st.part.x) > 0.02 ? "hair.style.side-part.classic" : st.bangs.kind === "micro" && st.sweep < -0.3 ? "hair.style.crop.french" : st.length.top <= 0.035 ? "hair.style.crew.classic" : "hair.style.crop.classic";
    case "undercut": return "hair.style.undercut.classic";
    case "slick-back": return "hair.style.slick-back.classic";
    case "quiff": return "hair.style.quiff.classic";
    case "afro": return "hair.style.afro.round";
    case "bald": return "hair.style.bald.shaved";
    case "shag": return "hair.style.shag.classic";
    case "mohawk": return "hair.style.mohawk.classic";
    case "fauxhawk": return "hair.style.fauxhawk.classic";
    case "cornrows": return "hair.style.cornrows.straight-back";
    case "box-braids": return "hair.style.box-braids.shoulder";
  }
}
