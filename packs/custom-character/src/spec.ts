// characters/<slug>/spec.json -> CharacterRecipe. The spec is the authoring form (readable: linear colours as floats,
// face and neck fields by name as z-scores, absent = 0 / the default); the recipe is the codec's quantised form. A spec
// is converted once; recipe -> bytes -> recipe is exact.
import { toRgb8, type CharacterRecipe } from "./recipe.ts";

type RGB = [number, number, number];
export interface CharacterSpec {
  slug: string;
  name: string;
  base: CharacterRecipe["base"];
  notes?: string;
  face: { age: number; z?: Record<string, number>; hooded?: number; monolid?: number };
  neck?: Record<string, number>;
  skin: { albedo: RGB; stubble?: number; pores?: number; ageSpots?: number; flush?: number; freckles?: number };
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
      crown?: number; top?: number };
    /** brow fill (0 default sparse .. 2 solid) and hair thickness (format 2) */
    browGroom?: { density?: number; hair?: number };
  };
  wardrobe: { top: CharacterRecipe["wardrobe"]["top"]; colour?: RGB; wear?: number };
  prop?: { kind: CharacterRecipe["prop"]["kind"]; variant?: CharacterRecipe["prop"]["variant"]; scale?: number; handle?: RGB; hand?: "right" | "left" };
  idles?: Record<string, number>;
  /** ext controls by name (recipe EXT_KEYS: skull, expression extras, brow strands); absent = 0 */
  ext?: Record<string, number>;
  mint?: {
    pose?: CharacterRecipe["mint"]["pose"]; scene?: CharacterRecipe["mint"]["scene"]; camera?: CharacterRecipe["mint"]["camera"]; light?: CharacterRecipe["mint"]["light"];
    expression?: { brows?: number; eyes?: number; mouthOpen?: number; smile?: number };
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
  return {
    kind: "keel.character.custom",
    slug: s.slug, name: s.name, base: s.base,
    face: { age: Math.round(s.face.age), z: zs(s.face.z) as never, hooded: u5(s.face.hooded), monolid: u5(s.face.monolid) },
    neck: zs(s.neck) as never,
    skin: { albedo: toRgb8(s.skin.albedo), stubble: Q(s.skin.stubble, 1 / 16, 0, 2, 1), pores: Q(s.skin.pores, 1 / 16, 0, 2, 1), ageSpots: u5(s.skin.ageSpots), flush: u5(s.skin.flush), freckles: u5(s.skin.freckles) },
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
      headwear: { kind: hw.kind, colour: toRgb8(hw.colour ?? [0, 0, 0]), tilt: Math.max(-32, Math.min(31, Math.round(hw.tilt ?? 0))), back: Math.max(0, Math.min(31, Math.round(hw.back ?? 0))), height: u5(hw.height, 0.5) },
    },
    wardrobe: { top: s.wardrobe.top, colour: toRgb8(s.wardrobe.colour ?? [0.8, 0.8, 0.8]), wear: u5(s.wardrobe.wear) },
    prop: { kind: P.kind, variant: P.variant ?? "bread", scale: Q(P.scale, 1 / 32, 0.5, 2, 1), handle: toRgb8(P.handle ?? [0.01, 0.01, 0.01]), hand: P.hand ?? "right" },
    idles: Object.entries(s.idles ?? {}).sort(([a], [b]) => a.localeCompare(b)).slice(0, 7).map(([k, w]) => [k, Q(w, 1 / 8, 0, 4)]) as never,
    mint: {
      pose: M.pose ?? "stand", scene: M.scene ?? "studio", camera: M.camera ?? "three-quarter", light: M.light ?? "studio",
      expression: { brows: sg(M.expression?.brows), eyes: sg(M.expression?.eyes), mouthOpen: u5(M.expression?.mouthOpen), smile: sg(M.expression?.smile) },
      head: [M.head?.turn ?? 0, M.head?.tilt ?? 0, M.head?.nod ?? 0].map((v) => Math.max(-32, Math.min(31, Math.round(v)))) as [number, number, number],
    },
    detail: {
      headwear: { crown: Q(hw.crown ?? 0.085 + 0.06 * (hw.height ?? 0.5), 0.0025, 0.04, 0.2), top: Q(hw.top, 1 / 64, 0.5, 1, 0.8) },
      beard: {
        grey: [u5(B.grey?.moustache ?? L.facial.grey * (1 - (L.facial.moustacheDark ?? 0))), u5(B.grey?.chin ?? L.facial.grey), u5(B.grey?.cheek ?? L.facial.grey)],
        edge: u5(B.edge, 0.5),
      },
      brows: { density: Q(L.browGroom?.density, 1 / 32, 0, 2), hair: Q(L.browGroom?.hair, 1 / 32, 0.5, 2, 1) },
    },
    ext: Object.entries(s.ext ?? {}).filter(([, v]) => Math.abs(v) >= 1 / 1024).sort(([a], [b]) => a.localeCompare(b)).map(([k, v]) => [k, q(v, 1 / 512, -2, 2)]) as never,
  };
}
