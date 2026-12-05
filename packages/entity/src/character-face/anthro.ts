// The face fields' population ranges (keel.character@1 `face`). Each continuous field is drawn as a z-score (the person's
// own variation, SD 1) plus a population prior's mean offset, times the field's SD in head-space units, clamped to the
// field's bounds. The SDs are scaled from published craniofacial anthropometry of adults (Farkas et al. 2005, the
// international anthropometric study of 26 populations; Farkas 1994 norms; ANSUR II head and face dimensions), expressed
// as the deformation each field drives on the existing head (human.ts faceVariety): metres for positions and depths,
// fractions for widths and sizes, radians for angles. A field's bounds are about 2.5 SD.
export type FaceField =
  | "eyeSize" | "eyeSpacing" | "eyeHeight" | "canthalTilt" | "eyeDepth" | "creaseHeight" | "hooded" | "monolid"
  | "browHeight" | "browArch" | "browThick" | "browRidge" | "lashLength" | "lashCurl" | "lashDensity"
  | "noseBridge" | "noseWidth" | "dorsum" | "tipProjection" | "tipRotation" | "tipWidth" | "alarWidth" | "nostrilFlare"
  | "cheekboneHeight" | "cheekboneProm" | "cheekFull" | "cheekHollow"
  | "upperLip" | "lowerLip" | "mouthWidth" | "cupidBow"
  | "jawWidth" | "chinLength" | "chinProjection" | "chinWidth" | "cleft"
  | "faceWidth" | "midface" | "foreheadSlope" | "earSize" | "earProtrusion" | "nasolabialDepth" | "underEye";

export const FACE_FIELDS: readonly FaceField[] = [
  "eyeSize", "eyeSpacing", "eyeHeight", "canthalTilt", "eyeDepth", "creaseHeight", "hooded", "monolid",
  "browHeight", "browArch", "browThick", "browRidge", "lashLength", "lashCurl", "lashDensity",
  "noseBridge", "noseWidth", "dorsum", "tipProjection", "tipRotation", "tipWidth", "alarWidth", "nostrilFlare",
  "cheekboneHeight", "cheekboneProm", "cheekFull", "cheekHollow",
  "upperLip", "lowerLip", "mouthWidth", "cupidBow",
  "jawWidth", "chinLength", "chinProjection", "chinWidth", "cleft",
  "faceWidth", "midface", "foreheadSlope", "earSize", "earProtrusion", "nasolabialDepth", "underEye",
];

export interface FieldRange {
  /** one SD of the person's own variation (head-space units) */
  readonly sd: number;
  readonly lo: number;
  readonly hi: number;
  readonly unit: "m" | "fraction" | "rad" | "0..1";
  /** what the field measures, and the anthropometric reference it is scaled from */
  readonly what: string;
}

const F = (sd: number, k: number, unit: FieldRange["unit"], what: string, lo = -k * sd, hi = k * sd): FieldRange => ({ sd, lo, hi, unit, what });

export const FIELD_RANGES: Readonly<Record<FaceField, FieldRange>> = {
  eyeSize: F(0.045, 2.6, "fraction", "palpebral fissure length (ex-en), SD ~2 mm of ~30 mm, with the ball"),
  eyeSpacing: F(0.0013, 2.6, "m", "half the intercanthal / interpupillary width: IPD SD ~3.5 mm"),
  eyeHeight: F(0.0007, 2.5, "m", "the eye line within the face (orbit height variation)"),
  canthalTilt: F(0.05, 2.6, "rad", "canthal tilt, ~-4..+10 deg across adults; 0 = the base's"),
  eyeDepth: F(0.0009, 2.6, "m", "globe position in the orbit (exophthalmometry SD ~2 mm, halved: the lids follow)"),
  creaseHeight: F(0.0011, 2.6, "m", "upper-lid crease height above the lash line, 4-12 mm across adults"),
  hooded: F(1, 1, "0..1", "lateral hooding: the brow's soft tissue over the crease", 0, 1),
  monolid: F(1, 1, "0..1", "no visible supratarsal crease, a full upper lid, a soft epicanthic fold", 0, 1),
  browHeight: F(0.0011, 2.6, "m", "brow position above the eye (sor-ps)"),
  browArch: F(0.3, 2.4, "fraction", "brow arch height relative to the base's"),
  browThick: F(0.18, 2.6, "fraction", "brow thickness / density"),
  browRidge: F(0.0006, 2.6, "m", "supraorbital (glabella / brow ridge) projection"),
  lashLength: F(0.14, 2.6, "fraction", "eyelash length (upper lash ~8-12 mm)"),
  lashCurl: F(0.2, 2.5, "fraction", "eyelash curl"),
  lashDensity: F(0.14, 2.5, "fraction", "eyelash count / density"),
  noseBridge: F(0.0009, 2.6, "m", "nasal bridge / dorsum height (radix and upper dorsum projection)"),
  noseWidth: F(0.07, 2.6, "fraction", "the nose's overall width"),
  dorsum: F(0.0006, 2.8, "m", "dorsal profile: + convex (a hump), - concave (a scoop)"),
  tipProjection: F(0.0013, 2.6, "m", "nasal tip protrusion (sn-prn), SD ~2 mm"),
  tipRotation: F(0.0011, 2.6, "m", "tip rotation: + up-turned (nasolabial angle up), - drooping"),
  tipWidth: F(0.08, 2.5, "fraction", "the tip's (lobule's) width"),
  alarWidth: F(0.075, 2.8, "fraction", "alar width (al-al), SD ~3 mm of ~35 mm; widest range across populations"),
  nostrilFlare: F(0.1, 2.5, "fraction", "the alae flaring and the nostrils' show"),
  cheekboneHeight: F(0.0016, 2.5, "m", "malar (zygion) height"),
  cheekboneProm: F(0.0007, 2.6, "m", "malar prominence"),
  cheekFull: F(0.0008, 2.6, "m", "buccal fullness"),
  cheekHollow: F(0.0004, 2.6, "m", "submalar hollow", 0, 0.0011),
  upperLip: F(0.14, 2.6, "fraction", "upper vermilion height (ls-sto), SD ~1.5 mm of ~8 mm"),
  lowerLip: F(0.14, 2.6, "fraction", "lower vermilion height (sto-li)"),
  mouthWidth: F(0.045, 2.6, "fraction", "mouth width (ch-ch), SD ~3.5 mm of ~50 mm"),
  cupidBow: F(0.3, 2.6, "fraction", "the cupid's bow's definition"),
  jawWidth: F(0.035, 2.6, "fraction", "bigonial width, SD ~6 mm of ~100 mm"),
  chinLength: F(0.0018, 2.6, "m", "lower-face height below the lips (sto-gn), SD ~4 mm, halved: the base's jaw stays"),
  chinProjection: F(0.0016, 2.6, "m", "chin projection (pogonion)"),
  chinWidth: F(0.065, 2.6, "fraction", "chin width"),
  cleft: F(0.0009, 1.4, "m", "a chin cleft's depth (present in a minority)", 0, 0.0013),
  faceWidth: F(0.022, 2.6, "fraction", "bizygomatic width, SD ~5 mm of ~130 mm"),
  midface: F(0.0016, 2.6, "m", "the middle third's height (n-sn), SD ~3.5 mm, halved"),
  foreheadSlope: F(0.0009, 2.6, "m", "frontal fullness / slope"),
  earSize: F(0.055, 2.6, "fraction", "ear length (sa-sba), SD ~4 mm of ~62 mm"),
  earProtrusion: F(0.07, 3, "rad", "auricle protrusion (the cephalo-auricular angle)", -0.12, 0.32),
  nasolabialDepth: F(0.0002, 3, "m", "nasolabial fold depth (age)", 0, 0.0009),
  underEye: F(0.00015, 3, "m", "tear trough depth (age)", 0, 0.0006),
};

/**
 * Population priors: a person's face and skin draw around one prior or a blend of two (most people). Each is a set of
 * mean offsets in SD units for the fields where the international anthropometric data differ most between populations
 * (nasal bridge, alar width, tip projection, lip heights, intercanthal width, face width, lid crease), and a skin
 * melanin range on the Monk Skin Tone scale. They are mild (<= 1.5 SD): within any population people vary more than
 * between them, so the person's own draw dominates. Labels are broad geographic regions, not identities.
 */
export type Lineage = "west-africa" | "east-africa" | "north-europe" | "south-europe-mena" | "south-asia" | "east-asia" | "southeast-asia" | "americas" | "pacific";
export const LINEAGES: readonly Lineage[] = ["west-africa", "east-africa", "north-europe", "south-europe-mena", "south-asia", "east-asia", "southeast-asia", "americas", "pacific"];
export interface Prior {
  readonly z: Partial<Record<FaceField, number>>;
  /** monolid / epicanthic prevalence; hooding prevalence */
  readonly monolid: number; readonly hooded: number;
  /** the skin: Monk scale range (1 lightest .. 10 deepest) */
  readonly mst: readonly [number, number];
  /** undertone odds: cool, neutral, warm, olive */
  readonly undertone: readonly [number, number, number, number];
  /** freckle odds (light, sun-reactive skin) */
  readonly freckles: number;
}
export const PRIORS: Readonly<Record<Lineage, Prior>> = {
  "west-africa": { z: { alarWidth: 1.5, noseBridge: -0.9, tipProjection: -0.6, upperLip: 1.1, lowerLip: 1.2, mouthWidth: 0.4, nostrilFlare: 0.7, eyeSpacing: 0.4, cupidBow: 0.3, browRidge: 0.3, chinProjection: -0.3 }, monolid: 0.01, hooded: 0.12, mst: [7, 10], undertone: [3, 4, 5, 1], freckles: 0.02 },
  "east-africa": { z: { alarWidth: 0.6, noseBridge: 0.1, midface: 0.5, upperLip: 0.6, lowerLip: 0.7, faceWidth: -0.4, cheekboneProm: 0.5, eyeSize: 0.3 }, monolid: 0.01, hooded: 0.1, mst: [7, 10], undertone: [3, 4, 4, 2], freckles: 0.02 },
  "north-europe": { z: { noseBridge: 0.8, alarWidth: -0.6, tipProjection: 0.6, upperLip: -0.5, lowerLip: -0.3, eyeDepth: 0.5, browRidge: 0.4, midface: 0.3, chinProjection: 0.3 }, monolid: 0.01, hooded: 0.3, mst: [1, 4], undertone: [5, 4, 3, 0.3], freckles: 0.4 },
  "south-europe-mena": { z: { noseBridge: 0.7, dorsum: 0.6, browThick: 0.6, browRidge: 0.3, eyeDepth: 0.3, tipRotation: -0.3, lashDensity: 0.4 }, monolid: 0.01, hooded: 0.3, mst: [3, 6], undertone: [2, 4, 5, 5], freckles: 0.08 },
  "south-asia": { z: { eyeSize: 0.4, browThick: 0.6, lashLength: 0.5, lashDensity: 0.4, upperLip: 0.3, lowerLip: 0.4, noseBridge: 0.3, alarWidth: 0.3, underEye: 0.6 }, monolid: 0.03, hooded: 0.2, mst: [4, 8], undertone: [1, 4, 5, 4], freckles: 0.03 },
  "east-asia": { z: { eyeSpacing: 0.8, noseBridge: -1.0, tipProjection: -0.5, alarWidth: 0.6, faceWidth: 0.7, cheekboneProm: 0.4, eyeDepth: -0.7, creaseHeight: -0.8, browRidge: -0.6, canthalTilt: 0.6, chinProjection: -0.3, lashLength: -0.4 }, monolid: 0.5, hooded: 0.15, mst: [2, 5], undertone: [2, 4, 4, 3], freckles: 0.05 },
  "southeast-asia": { z: { eyeSpacing: 0.6, noseBridge: -0.9, alarWidth: 1.0, tipProjection: -0.5, faceWidth: 0.6, upperLip: 0.5, lowerLip: 0.6, cheekboneProm: 0.4, creaseHeight: -0.5, eyeDepth: -0.4 }, monolid: 0.3, hooded: 0.15, mst: [4, 8], undertone: [1, 3, 5, 4], freckles: 0.03 },
  "americas": { z: { cheekboneProm: 0.9, faceWidth: 0.6, noseBridge: 0.3, dorsum: 0.4, eyeSpacing: 0.4, creaseHeight: -0.4, jawWidth: 0.4, canthalTilt: 0.3 }, monolid: 0.2, hooded: 0.2, mst: [4, 8], undertone: [1, 3, 5, 3], freckles: 0.03 },
  "pacific": { z: { faceWidth: 0.7, alarWidth: 1.0, upperLip: 0.6, lowerLip: 0.7, jawWidth: 0.5, cheekFull: 0.6, noseBridge: -0.3, browRidge: 0.4 }, monolid: 0.05, hooded: 0.15, mst: [5, 9], undertone: [1, 3, 5, 3], freckles: 0.03 },
};
