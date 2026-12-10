// [tattoo] The tattoo family's catalogue pack (pairing/character/CATALOGUE.md §11): node skin.tattoo (owner tattoo, a
// priors node), section "tattoo" (the keel.tattoo@1 record exactly as tattoosOf consumes it), primitives in stages
// tattoo.layout / tattoo.ink, one recipe per style family at its typical region (draft, rarity 0, until the look gate
// >= 7), and the generator (seedTattoos at Pew 2023 rates; validate = diagnose on the proportion charts).
// Typed structurally (the catalogue's Pack shape) so this module needs nothing from the catalogue: it is added to
// standardPacks by the catalogue, which owns that list.
import { MOTIFS, STYLES, STYLE_BANDS, type TattooStyle } from "./design.ts";
import { PALETTE_NAMES } from "./ink.ts";
import { AGE_PROV, MULTI, PEW_2023, PREVALENCE, REGION_PROV, STYLE_PROV } from "./priors.ts";
import { REGION_IDS, proportionCharts, type RegionId } from "./regions.ts";
import { tattoosOf, type TattooPins, type TattooSet } from "./place.ts";
import { diagnoseTattoos, tattooMessages } from "./diagnose.ts";

type Prior = { readonly verified: string } | { readonly derived: string } | { readonly unverified: string };
const txt = (p: Prior): string => ("verified" in p ? p.verified : "derived" in p ? p.derived : p.unverified);
const O = "tattoo", NODE = "skin.tattoo";
const PREV_PRIOR: Prior = { verified: `${PEW_2023}: overall 32 %, women 38 %, men 27 %, ages 18-29 41 %, 30-49 46 %, 50-64 25 %, 65+ 13 %, women 18-29 56 %, women 30-49 53 %; the other sex x age cells derived (${PREVALENCE.filter((r) => "derived" in r.prov).length} rows, priors.ts PREVALENCE)` };

/** The section's record from the document's value: whatever the document holds (null, a whole set, recipe pins), the
 *  pieces resolved on the frame's proportion charts. */
export function tattooSectionOf(seed: unknown, frame: "f" | "m", rec: unknown, seg: Readonly<Record<string, number>> = {}): TattooSet | null {
  return tattoosOf(seed, { frame, charts: proportionCharts({ sex: frame, seg }) }, rec as TattooPins | undefined);
}

/** A recipe per family at its usual place (the region a seeded piece of that style most often lands on). */
const FAMILY_RECIPES: readonly { slug: string; style: TattooStyle; region: RegionId; features: string[]; description: string }[] = [
  { slug: "traditional-forearm", style: "traditional", region: "forearm-outer", features: ["bold black outlines", "flat red, green, yellow fills", "a rose, dagger, swallow, anchor or heart"], description: "an American-traditional piece on the outer forearm: heavy outline, flat primary colours, solid black shading" },
  { slug: "fineline-wrist", style: "fineline", region: "wrist", features: ["thin single-needle lines", "small", "a sprig, constellation, moon phases or line flower"], description: "a small fine-line piece on the inner wrist" },
  { slug: "script-forearm", style: "script", region: "forearm-inner", features: ["a handwritten word", "thin and thick pen strokes", "runs along the arm"], description: "a script word along the inner forearm (generated neutral words, never names)" },
  { slug: "blackwork-forearm", style: "blackwork", region: "forearm-outer", features: ["solid black areas", "mandala, moon, mountains or filigree"], description: "a blackwork piece on the outer forearm" },
  { slug: "blackwork-band", style: "blackwork", region: "arm-band", features: ["a solid black band round the arm"], description: "a blackwork band round the upper arm" },
  { slug: "tribal-armband", style: "tribal", region: "arm-band", features: ["black flowing blades round the arm"], description: "a tribal / Polynesian-inspired band round the upper arm (generated shapes, no cultural motifs copied)" },
  { slug: "geometric-forearm", style: "geometric", region: "forearm-outer", features: ["fine straight lines", "nested shapes, dot mandala, lattice"], description: "a geometric or dotwork piece on the outer forearm" },
  { slug: "floral-upper-arm", style: "floral", region: "upper-arm-outer", features: ["flowers and leaves", "soft grey or muted colour shading"], description: "a floral piece on the outer upper arm" },
  { slug: "japanese-half-sleeve", style: "japanese", region: "forearm-sleeve", features: ["a full forearm sleeve", "waves, koi, peony, clouds", "black wind-bar background"], description: "a Japanese-style half sleeve, elbow to wrist, all round" },
  { slug: "minimal-wrist", style: "minimal", region: "wrist", features: ["a tiny single symbol"], description: "a minimal symbol (heart, star, moon, arrow, wave, sun, mountain) on the wrist" },
];

export function tattooPack() {
  return {
    id: "tattoo", owner: O, version: "1.0.0",
    description: "Procedural tattoos (KEEL character-look/tattoo): 9 style families of generated motifs, fitted to each region's measured surface, ink-aged, on the skin layer; prevalence from Pew 2023",
    primitives: [
      { id: "tattoo.version", node: NODE, owner: O, type: { kind: "enum", values: ["keel.tattoo@1"] }, stage: "tattoo.layout", vis128: "none", tier: "detail", description: "tattoo record version" },
      { id: "tattoo.pieces", node: NODE, owner: O, type: { kind: "json", shape: "keel.tattoo@1 pieces: [{style, motif, designSeed, palette, line mm, region, chart, side, centre [v,u] mm, size [w,h] mm, rotation, age years, composition, wrap}]; a recipe may give only {style, region} and the placer fits the rest" },
        stage: "tattoo.layout", vis128: "medium", tier: "core", prior: { derived: `who has any: ${txt(PREV_PRIOR)}; count: one, or more than one with p ${MULTI.p.toFixed(3)} (Pew 2023 22 % of 32 %), then a geometric tail; region and style: ${txt(REGION_PROV)}; ${txt(STYLE_PROV)}; age: ${txt(AGE_PROV)}` },
        default: { any: { kind: "const", value: [] } },
        description: "the tattoos (an empty list: no ink; the seeded section is null for a person without any): each piece's style family, motif, where it sits on which body chart, its size in mm (fitted to the region's real surface), rotation and years since inked" },
      { id: "tattoo.dropped", node: NODE, owner: O, type: { kind: "json", shape: "[{region, style, why}]: pieces the layout could not fit (diagnose reports them)" }, stage: "tattoo.layout", vis128: "none", tier: "detail", description: "pieces the placer dropped, kept for troubleshooting" },
    ],
    recipes: [
      { id: `${NODE}/none`, version: 1, node: NODE, owner: O, description: "no tattoos", tags: ["none"], features: ["no visible ink"], sets: { "tattoo.version": "keel.tattoo@1", "tattoo.pieces": [], "tattoo.dropped": [] }, rarity: { f: 0, m: 0 }, status: "live" },
      ...FAMILY_RECIPES.map((r) => ({
        id: `${NODE}/${r.slug}`, version: 1, node: NODE, owner: O, description: r.description, tags: [r.style, r.region], features: r.features,
        sets: { "tattoo.version": "keel.tattoo@1", "tattoo.pieces": [{ style: r.style, region: r.region }] },
        open: ["tattoo.pieces"],
        rarity: { f: 0, m: 0 },   // (draft: commission only until this family's look gate >= 7)
        prior: { unverified: `${txt(STYLE_PROV)}; ${txt(REGION_PROV)}` } as Prior,
        status: "draft" as const,
      })),
    ],
    generators: [{
      section: "tattoo", after: ["skin"],
      // (no ink seeds an empty list, not null: every leaf of the section stays described by a primitive)
      seed: (seed: string | number, frame: "f" | "m") => tattooSectionOf(seed, frame, undefined) ?? { version: "keel.tattoo@1", pieces: [], dropped: [] },
      validate: (section: unknown) => {
        if (section === null || section === undefined) return [];
        // (the section does not carry its frame: the pieces were fitted on one frame's charts, so judge them on the frame
        // that fits them best; the renderer re-checks on its measured mesh)
        const runs = (["f", "m"] as const).map((frame) => tattooMessages(diagnoseTattoos(tattooSectionOf(0, frame, section), proportionCharts({ sex: frame, seg: {} }))));
        const reds = (m: string[]) => m.filter((x) => x.startsWith("red")).length;
        return reds(runs[0]!) <= reds(runs[1]!) ? runs[0]! : runs[1]!;
      },
    }],
  };
}

/** Every enum the pack's documents may hold (the registry checks these). */
export const TATTOO_ENUMS = { styles: STYLES, motifs: MOTIFS, regions: REGION_IDS, palettes: PALETTE_NAMES, bands: STYLE_BANDS };
