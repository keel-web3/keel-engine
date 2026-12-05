// packs/animals: proportion bands for the domestic cat (SKYWAY SYSTEM.md §8): a minimal proof row set that the proportion
// system is not human-only. The size driver is withers height; segments are the limb bones, the body and the tail.
// Adult rows cite Hudson & Hamilton (domestic shorthair) but are UNVERIFIED (the atlas is not online); the radius:humerus
// and tibia:femur ratios agree with a published index study (Kartal 2026). Kitten rows (12 weeks) are DERIVED: the adult
// rows at ~0.6 linear scale, head and paws scaled less. Validate floors every adult-cat finding at amber.
import type { Pack } from "@keel-engine/entity/character-catalogue";
import type { Population, Provenance, SegmentBand } from "@keel-engine/entity";
import { ratioRow, rowAt, segmentRow } from "@keel-engine/entity";

export const CAT_SOURCES = {
  HH: "Hudson LC, Hamilton WP. Atlas of Feline Anatomy for Veterinarians, 2nd ed. Teton NewMedia, 2010 (domestic shorthair skeleton)",
} as const;

const rowsAt = (W: number, prov: (id: string) => Provenance) => (id: string, label: string, kind: SegmentBand["kind"], frac: number, sdMm: number, rho: number, group: string | undefined, source: string): SegmentBand =>
  ({ ...segmentRow(W, id, label, kind, frac, sdMm, rho, group, source, prov(id)), at: rowAt(2) });
const KARTAL = "Kartal et al., Med Weter 82(2):78-83, 2026 (55 adult cats): brachial index 96.65 +- 3.54, crural index 106.55 +- 6.63";
/** The atlas is not online, so no absolute length is checked; the limb ratios are checked against a published index study. */
const adultProv = (id: string): Provenance => ({
  unverified: id === "withersHeight" ? "Hudson & Hamilton not online; 25 cm is the top of the 20-25 cm adult range a pet-care page quotes"
    : id === "radius" || id === "humerus" ? `absolute length not checked (atlas not online); radius : humerus .95 agrees with ${KARTAL}`
    : id === "tibia" || id === "femur" ? `absolute length not checked (atlas not online); tibia : femur 1.07 agrees with ${KARTAL}`
    : "Hudson & Hamilton not online; not checked",
});
const kittenProv = (): Provenance => ({ derived: "the adult row (itself unverified) at ~0.6 linear scale, head x0.75 and paws x0.7 of adult proportion; no 12-week linear-size table checked" });
const GROUPS = { fore: 0.6, hind: 0.6, body: 0.3 };
const RATIOS = () => [
  ratioRow("tibia-femur", "tibia : femur", { tibia: 1 }, { femur: 1 }),
  ratioRow("radius-humerus", "radius : humerus", { radius: 1 }, { humerus: 1 }),
  ratioRow("hind-fore", "hind limb : fore limb (bones)", { femur: 1, tibia: 1, pes: 1 }, { humerus: 1, radius: 1, manus: 1 }),
  ratioRow("body-withers", "body length : withers height", { bodyLength: 1 }, { withersHeight: 1 }),
  ratioRow("head-withers", "head length : withers height", { headLength: 1 }, { withersHeight: 1 }),
];

const W_A = 0.25, W_K = 0.15;
const A = rowsAt(W_A, adultProv), K = rowsAt(W_K, kittenProv);

export const CAT_ADULT: Population = {
  id: "cat.any.adult", title: "Domestic cat, adult", species: "cat", sex: "any", age: "adult", size: "withersHeight",
  groups: GROUPS, sources: CAT_SOURCES, ratios: RATIOS(),
  segments: [
    A("withersHeight", "withers (shoulder) height", "size", 1, 20, 1, undefined, "HH adult withers height"),
    A("scapula", "scapula length", "length", .34, 7, .70, "fore", "HH scapula"),
    A("humerus", "humerus length", "length", .40, 8, .85, "fore", "HH humerus"),
    A("radius", "radius length", "length", .38, 8, .85, "fore", "HH radius"),
    A("manus", "forepaw (metacarpus + digits)", "length", .22, 5, .60, "fore", "HH manus"),
    A("femur", "femur length", "length", .44, 9, .85, "hind", "HH femur"),
    A("tibia", "tibia length", "length", .47, 9, .85, "hind", "HH tibia"),
    A("pes", "hind paw (tarsus + metatarsus + digits)", "length", .30, 6, .70, "hind", "HH pes"),
    A("bodyLength", "body length, withers to tail base", "length", 1.84, 40, .60, "body", "HH body length"),
    A("neck", "neck (cervical) length", "length", .32, 10, .40, "body", "HH cervical vertebrae"),
    A("headLength", "head (skull) length", "length", .36, 7, .50, undefined, "HH skull length"),
    A("tail", "tail length", "length", 1.12, 30, .30, undefined, "HH caudal vertebrae"),
  ],
};

export const CAT_KITTEN_12WK: Population = {
  id: "cat.any.kitten-12wk", title: "Domestic cat, kitten (12 weeks)", species: "cat", sex: "any", age: "kitten-12wk", size: "withersHeight",
  groups: GROUPS, sources: CAT_SOURCES, ratios: RATIOS(),
  segments: [
    K("withersHeight", "withers (shoulder) height", "size", 1, 15, 1, undefined, "HH adult withers x ~0.6 at 12 weeks"),
    K("scapula", "scapula length", "length", .34, 5, .70, "fore", "HH scapula, adult ratio"),
    K("humerus", "humerus length", "length", .39, 6, .85, "fore", "HH humerus, adult ratio"),
    K("radius", "radius length", "length", .37, 6, .85, "fore", "HH radius, adult ratio"),
    K("manus", "forepaw", "length", .26, 4, .60, "fore", "HH manus, paws scaled less (x0.7)"),
    K("femur", "femur length", "length", .43, 6, .85, "hind", "HH femur, adult ratio"),
    K("tibia", "tibia length", "length", .46, 6, .85, "hind", "HH tibia, adult ratio"),
    K("pes", "hind paw", "length", .35, 5, .70, "hind", "HH pes, paws scaled less (x0.7)"),
    K("bodyLength", "body length, withers to tail base", "length", 1.75, 25, .60, "body", "HH body length, adult ratio"),
    K("neck", "neck length", "length", .30, 6, .40, "body", "HH cervical vertebrae, adult ratio"),
    K("headLength", "head (skull) length", "length", .45, 5, .50, undefined, "HH skull length, head scaled less (x0.75)"),
    K("tail", "tail length", "length", 1.03, 20, .30, undefined, "HH caudal vertebrae x0.55"),
  ],
};

export const CAT_POPULATIONS: readonly Population[] = [CAT_ADULT, CAT_KITTEN_12WK];

/** What packs/animals registers in the character catalogue (and, as keel/catalogue.json, in catalog/catalog.json). */
export const ANIMALS_CATALOGUE: Pack = { id: "packs/animals", owner: "packs/animals", version: "1.0.0", description: "proportion bands for animals: the domestic cat, adult and 12-week kitten (Hudson & Hamilton)", populations: CAT_POPULATIONS };
