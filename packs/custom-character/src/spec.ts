// characters/<slug>/spec.json -> CharacterRecipe (the view of the pins, pins.ts). The spec is the authoring form (readable: linear colours as floats,
// face and neck fields by name as z-scores, absent = 0 / the default); the recipe is the codec's quantised form. A spec
// is converted once; recipe -> bytes -> recipe is exact.
import { toRgb8, type CharacterRecipe } from "./recipe.ts";

type RGB = [number, number, number];
export interface CharacterSpec {
  slug: string;
  name: string;
  base: CharacterRecipe["base"];
  notes?: string;
  face: { age: number; z?: Record<string, number>; hooded?: number; monolid?: number;
    /** the skull's proportions (fractions) and the crown's roundness */
    skull?: { length?: number; breadth?: number; height?: number; round?: number };
    /** the philtrum lengthened (m), the iris' size (x), caricature (x: the z pins scaled from the mean) */
    philtrum?: number; iris?: number; caricature?: number };
  neck?: Record<string, number>;
  /** body slots: neck length (m), head-forward posture (m), belly (m), male chest softness (0..1) */
  body?: { neckLength?: number; neckForward?: number; belly?: number; chestSoft?: number;
    /** broader shoulders (m per side), longer arms (m), arm muscle definition (0..1) */
    shoulderWidth?: number; armLength?: number; armMuscle?: number };
  skin: { albedo: RGB; stubble?: number; pores?: number; ageSpots?: number; flush?: number; freckles?: number; weathered?: number };
  hair: {
    cut: CharacterRecipe["hair"]["cut"];
    length?: { top: number; front: number; sides: number; back: number };
    recession?: number; density?: number;
    beard: {
      kind: CharacterRecipe["hair"]["beard"]["kind"];
      length?: { chin: number; cheek: number; moustache: number };
      density?: number; sideburns?: number; cheekLine?: number; neckline?: number;
      texture?: CharacterRecipe["hair"]["beard"]["texture"]; coarse?: number;
      /** grey share by zone (format 2; absent: look.facial.grey everywhere, the moustache by moustacheDark) and the
       *  cheek line's crispness */
      grey?: { moustache?: number; chin?: number; cheek?: number }; edge?: number;
    };
  };
  look: {
    facial: { eu: number; pheo: number; grey: number; jitter?: number; moustacheDark?: number };
    brows: RGB; iris: RGB; iris2?: RGB; lip: RGB; lipGloss?: number;
    eyewear?: CharacterRecipe["look"]["eyewear"];
    headwear?: { kind: CharacterRecipe["look"]["headwear"]["kind"]; colour?: RGB; tilt?: number; back?: number; height?: number;
      /** the crown's height (m) and its top's radius over the rim's (format 2) */
      crown?: number; top?: number;
      /** the rim's depth below the skull top (m) and the diameter's scale over the fitted rim (fraction) */
      perch?: number; diameter?: number };
    /** brow fill (0 default sparse .. 2 solid), hair thickness, strand texture over the fill (0..1) */
    browGroom?: { density?: number; hair?: number; strands?: number };
  };
  /** cling: 0 the garment's ease .. 1 clinging; scoop: a U-scoop neckline's depth below the notch (m) */
  wardrobe: { top: CharacterRecipe["wardrobe"]["top"]; colour?: RGB; wear?: number; cling?: number; scoop?: number };
  prop?: { kind: CharacterRecipe["prop"]["kind"]; variant?: CharacterRecipe["prop"]["variant"]; scale?: number; handle?: RGB; hand?: "right" | "left" };
  idles?: Record<string, number>;
  mint?: {
    pose?: CharacterRecipe["mint"]["pose"]; scene?: CharacterRecipe["mint"]["scene"]; camera?: CharacterRecipe["mint"]["camera"]; light?: CharacterRecipe["mint"]["light"];
    expression?: { brows?: number; eyes?: number; mouthOpen?: number; smile?: number; smirk?: number; lidRaise?: number; browLift?: number;
      browLower?: number; browRaise?: number; noseWrinkle?: number; mouthSquare?: number; mouthO?: number; teeth?: number };
    head?: { turn?: number; tilt?: number; nod?: number };
  };
}

const q = (v: number, step: number, lo: number, hi: number) => Math.max(lo, Math.min(hi, Math.round(v / step) * step));
const r4 = (v: number) => Math.round(v * 1e6) / 1e6;
const Q = (v: number | undefined, step: number, lo: number, hi: number, d = 0) => r4(q(v ?? d, step, lo, hi));

export function specToRecipe(s: CharacterSpec): CharacterRecipe {
  const zs = (rec: Record<string, number> | undefined) => Object.entries(rec ?? {}).filter(([, v]) => Math.abs(v) >= 0.025).sort(([a], [b]) => a.localeCompare(b)).map(([k, v]) => [k, Q(v, 0.05, -3.2, 3.15)] as [string, number]);
  const H = s.hair, B = H.beard, L = s.look, hw = L.headwear ?? { kind: "none" as const };
  const len = (v: number | undefined) => Q(v, 0.0005, 0, 0.6);
  const u5 = (v: number | undefined, d = 0) => Q(v, 1 / 32, 0, 1, d);
  const sg = (v: number | undefined, d = 0) => Q(v, 1 / 32, -1, 1, d);
  const P = s.prop ?? { kind: "none" as const };
  const M = s.mint ?? {};
  const c = (v: number | undefined) => q(v ?? 0, 1 / 512, -2, 2);   // (a control: the former format 3 ext grid)
  const E = M.expression ?? {}, Bd = s.body ?? {}, Sk = s.face.skull ?? {};
  return {
    kind: "keel.character.custom",
    slug: s.slug, name: s.name, base: s.base,
    face: { age: Math.round(s.face.age), z: zs(s.face.z) as never, hooded: u5(s.face.hooded), monolid: u5(s.face.monolid), skull: { length: c(Sk.length), breadth: c(Sk.breadth), height: c(Sk.height), round: c(Sk.round) } , philtrum: +q(s.face.philtrum ?? 0, 0.0002, -0.006, 0.0124).toFixed(4), iris: q(s.face.iris ?? 1, 1 / 64, 0.75, 1.25), caricature: q(s.face.caricature ?? 1, 1 / 64, 1, 1.75) },
    neck: zs(s.neck) as never,
    body: { neckLength: c(Bd.neckLength), neckForward: c(Bd.neckForward), belly: c(Bd.belly), chestSoft: c(Bd.chestSoft),
      shoulderWidth: +q(Bd.shoulderWidth ?? 0, 0.0005, -0.02, 0.06).toFixed(4), armLength: +q(Bd.armLength ?? 0, 0.0005, -0.06, 0.1).toFixed(4), armMuscle: u5(Bd.armMuscle) },
    skin: { albedo: toRgb8(s.skin.albedo), stubble: Q(s.skin.stubble, 1 / 16, 0, 2, 1), pores: Q(s.skin.pores, 1 / 16, 0, 2, 1), ageSpots: u5(s.skin.ageSpots), flush: u5(s.skin.flush), freckles: u5(s.skin.freckles), weathered: u5(s.skin.weathered) },
    hair: {
      cut: H.cut,
      length: [len(H.length?.top), len(H.length?.front), len(H.length?.sides), len(H.length?.back)],
      recession: u5(H.recession), density: Q(H.density, 1 / 32, 0, 1.5, 1),
      beard: {
        kind: B.kind, length: [len(B.length?.chin), len(B.length?.cheek), len(B.length?.moustache)],
        density: u5(B.density, 1), sideburns: u5(B.sideburns), cheekLine: u5(B.cheekLine, 0.3), neckline: u5(B.neckline, 0.8),
        texture: B.texture ?? "wavy", coarse: u5(B.coarse, 0.6),
      },
    },
    look: {
      facial: { eu: Q(L.facial.eu, 1 / 32, 0, 4), pheo: Q(L.facial.pheo, 1 / 32, 0, 2), grey: u5(L.facial.grey), jitter: Q(L.facial.jitter, 1 / 64, 0, 0.6, 0.2), moustacheDark: u5(L.facial.moustacheDark) },
      brows: toRgb8(L.brows), iris: toRgb8(L.iris), iris2: toRgb8(L.iris2 ?? L.iris), lip: toRgb8(L.lip), lipGloss: Q(L.lipGloss, 1 / 8, 0, 4, 0.5),
      eyewear: L.eyewear ?? "none",
      headwear: {
        kind: hw.kind, colour: toRgb8(hw.colour ?? [0, 0, 0]), tilt: Math.max(-32, Math.min(31, Math.round(hw.tilt ?? 0))), back: Math.max(0, Math.min(31, Math.round(hw.back ?? 0))), height: u5(hw.height, 0.5),
        crown: Q(hw.crown ?? 0.085 + 0.06 * (hw.height ?? 0.5), 0.0025, 0.04, 0.2), top: Q(hw.top, 1 / 64, 0.5, 1, 0.8), perch: c(hw.perch), diameter: c(hw.diameter),
      },
      beardZones: {
        grey: [u5(B.grey?.moustache ?? L.facial.grey * (1 - (L.facial.moustacheDark ?? 0))), u5(B.grey?.chin ?? L.facial.grey), u5(B.grey?.cheek ?? L.facial.grey)],
        edge: u5(B.edge, 0.5),
      },
      browGroom: { density: Q(L.browGroom?.density, 1 / 32, 0, 2), hair: Q(L.browGroom?.hair, 1 / 32, 0.5, 2, 1), strands: c(L.browGroom?.strands) },
    },
    wardrobe: { top: s.wardrobe.top, colour: toRgb8(s.wardrobe.colour ?? [0.8, 0.8, 0.8]), wear: u5(s.wardrobe.wear), cling: c(s.wardrobe.cling), scoop: c(s.wardrobe.scoop) },
    prop: { kind: P.kind, variant: P.variant ?? "bread", scale: Q(P.scale, 1 / 32, 0.5, 2, 1), handle: toRgb8(P.handle ?? [0.01, 0.01, 0.01]), hand: P.hand ?? "right" },
    idles: Object.entries(s.idles ?? {}).sort(([a], [b]) => a.localeCompare(b)).slice(0, 7).map(([k, w]) => [k, Q(w, 1 / 8, 0, 4)]) as never,
    mint: {
      pose: M.pose ?? "stand", scene: M.scene ?? "studio", camera: M.camera ?? "three-quarter", light: M.light ?? "studio",
      expression: { brows: sg(E.brows), eyes: sg(E.eyes), mouthOpen: u5(E.mouthOpen), smile: sg(E.smile), smirk: c(E.smirk), lidRaise: c(E.lidRaise), browLift: c(E.browLift),
        browLower: u5(E.browLower), browRaise: u5(E.browRaise), noseWrinkle: u5(E.noseWrinkle), mouthSquare: u5(E.mouthSquare), mouthO: u5(E.mouthO), teeth: u5(E.teeth) },
      head: [M.head?.turn ?? 0, M.head?.tilt ?? 0, M.head?.nod ?? 0].map((v) => Math.max(-32, Math.min(31, Math.round(v)))) as [number, number, number],
    },
  };
}
