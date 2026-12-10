// [wardrobe] Draft slots for the paused wardrobe spike (pattern-cut tee and bomber, XPBD drape). Draft recipes are
// resolvable but never seeded; outfits compose garments by layer.
import type { Pack, Primitive } from "../types.ts";
import { recipe } from "./util.ts";
import { WARDROBE_SLOTS } from "./slots.ts";

const O = "wardrobe";
const G = (id: string, node: string, values: string[], d: string): Primitive => ({ id, node, owner: O, type: { kind: "enum", values }, stage: "wardrobe.drape", description: d, vis128: "high", tier: "core" });
const N = (id: string, node: string, lo: number, hi: number, d: string): Primitive => ({ id, node, owner: O, type: { kind: "number", lo, hi, unit: "cm" }, stage: "wardrobe.drape", description: d, vis128: "medium", tier: "core" });
export const WARDROBE_PACK: Pack = {
  id: "wardrobe", owner: O, version: "0.1.0", description: "keel.character@1 wardrobe (draft: the paused spike's tee and bomber programs)",
  primitives: [
    G("wardrobe.top.program", "wardrobe.top", ["tee"], "top garment program"), N("wardrobe.top.ease", "wardrobe.top", 0, 20, "chest ease (cm): snug 2 .. loose 12"), N("wardrobe.top.sleeveLen", "wardrobe.top", 0, 70, "sleeve length (cm)"),
    { id: "wardrobe.top.colour", node: "wardrobe.top", owner: O, type: { kind: "rgb" }, stage: "wardrobe.material", description: "top fabric colour (linear)", vis128: "high", tier: "core" },
    // SYSTEM.md §10.3: the top's neckline gates the necklace layer (names pending the clothing engineer)
    { id: "wardrobe.top.neckline", node: "wardrobe.top", owner: O, type: { kind: "enum", values: ["crew", "v-neck", "scoop"] }, stage: "wardrobe.drape", status: "draft", description: "DRAFT (clothing engineer: the top recipe's NecklineRecipe.kind in SKYWAY garment-recipes.ts; final name when the neckline-loop hook exists): the top's neckline: crew, v-neck, scoop. An open V from a jacket is wardrobe.outer.closure, not this", vis128: "high", tier: "core" },
    { id: "wardrobe.top.necklineDepth", node: "wardrobe.top", owner: O, type: { kind: "number", lo: -8, hi: 25, unit: "cm" }, stage: "wardrobe.drape", status: "draft", description: "DRAFT, NOT BUILT (clothing engineer will derive it from the recipe's frontY and the live neck once the neckline-loop hook exists; no number before that): the neckline's lowest front point below the jugular notch (cm; negative = above it); a chain whose front drop is above it lies on the skin", vis128: "medium", tier: "detail" },
    G("wardrobe.outer.program", "wardrobe.outer", ["bomber"], "outer garment program"), N("wardrobe.outer.ease", "wardrobe.outer", 0, 30, "outer ease (cm)"),
    { id: "wardrobe.outer.colour", node: "wardrobe.outer", owner: O, type: { kind: "rgb" }, stage: "wardrobe.material", description: "outer fabric colour (linear)", vis128: "high", tier: "core" },
    { id: "wardrobe.outer.closure", node: "wardrobe.outer", owner: O, type: { kind: "enum", values: ["zipped", "half", "open"] }, stage: "wardrobe.drape", status: "draft", description: "DRAFT (clothing engineer, queued after neck and thickness): the outer garment's closure state: zipped (closed to the collar), half (open to mid-chest), open (open down the front, collar to hem: < 20 % of the front centre line covered). Hair tucks inside the outer layer require open.", vis128: "high", tier: "core" },
    { id: "wardrobe.outer.collar", node: "wardrobe.outer", owner: O, type: { kind: "enum", values: ["none", "stand"] }, stage: "wardrobe.drape", description: "the outer garment's collar (clothing engineer, confirmed 2026-12-05; look variety's NeckGarment.collar): none, or stand (a band standing up round the neck; Her's jacket is stand). A stand collar defaults the necklace to under:top (owner); over:outer, riding the collar's back through an open front, only as an explicit statement-chain pick", vis128: "medium", tier: "core" },
    { id: "wardrobe.outer.sleeveLen", node: "wardrobe.outer", owner: O, type: { kind: "number", lo: 0, hi: 70, unit: "cm" }, stage: "wardrobe.drape", status: "draft", description: "DRAFT (clothing engineer, queued after closure): the outer garment's cut sleeve length (cm), as wardrobe.top.sleeveLen; a short-sleeve cut is a short length here, full reaches the wrist", vis128: "high", tier: "core" },
    { id: "wardrobe.outer.sleeve", node: "wardrobe.outer", owner: O, type: { kind: "enum", values: ["full", "rolled-cuff", "pushed-up"] }, stage: "wardrobe.drape", status: "draft", description: "DRAFT (clothing engineer, queued after closure): what is done to the sleeve the garment has (its length is wardrobe.outer.sleeveLen): full (worn as cut), rolled-cuff (the last 1-2 turns rolled up at the wrist), pushed-up (shoved to just under the elbow and bunched)", vis128: "high", tier: "core" },
    G("wardrobe.bottom.program", "wardrobe.bottom", ["jeans"], "bottom garment program"),
    // SYSTEM.md 9.x leg-sock-shoe-hem: the hem state is generative from fit x shoe shaft, never a clip (clothing engineer;
    // Driver.pants() gives fit, hem radius, wall, path length). Draft until a generator reads them.
    { id: "wardrobe.bottom.fit", node: "wardrobe.bottom", owner: O, type: { kind: "enum", values: ["skinny", "slim", "straight", "baggy"] }, stage: "wardrobe.drape", status: "draft", description: "DRAFT: the pant leg's fit class, thigh to hem: skinny (follows the calf), slim, straight (falls straight from the knee), baggy (the clothing engineer's four cuts of one pant program; SYSTEM 9.x 'relaxed' is built as straight)", vis128: "high", tier: "core" },
    { id: "wardrobe.bottom.break", node: "wardrobe.bottom", owner: O, type: { kind: "number", lo: 0, hi: 6.5, unit: "cm" }, scale: { kind: "linear", jnd: 0.5 }, stage: "wardrobe.drape", status: "draft",
      description: "DRAFT: the cloth the leg has past the ankle (cm), which the hem breaks or stacks; seeded per fit, uniform: skinny 0-1, slim 1-2, straight 2.5-4, baggy 4-6.5 (SKYWAY src/pant-fit.ts PANT_BREAK_RANGE / pickBreak)",
      vis128: "medium", tier: "core", prior: { unverified: "per-fit break ranges are the hem-drape engineer's estimates (pant-fit.ts PANT_BREAK_RANGE), not sourced" } },
    { id: "wardrobe.bottom.hem", node: "wardrobe.bottom", owner: O, type: { kind: "enum", values: ["over-break", "stack", "tucked", "cuffed", "cropped"] }, stage: "wardrobe.drape", status: "draft",
      description: "DRAFT: the hem state over the shoe: over-break (rests on the vamp with one soft break), stack (compresses into folds above the shaft or vamp), tucked (the leg ends inside the shaft), cuffed (rolled), cropped (ends above the ankle, sock or bare ankle shows). Seeded from fit x shoe, never free",
      vis128: "high", tier: "core",
      allowed: [{ path: "wardrobe.bottom.fit", in: ["straight", "baggy"], values: ["over-break", "stack"] }],
      valid: { rule: "tucked only for skinny or slim fit with a shaft at least as high as the ankle and a shaft inner radius >= the pant hem radius + wall + 2 mm; straight and baggy (9.x: relaxed, built as straight) are always over (break or stack) and their hem opening must clear the shaft or vamp + wall + 2 mm; otherwise the hem stacks (shortens and folds) and never penetrates (SYSTEM.md 9.x)", checker: "SKYWAY src/pant-fit.ts Driver.pants() (fit, hem radius, wall) against the footwear shaft; the fit rule is also checked by resolve (allowed)" } },
    ...WARDROBE_SLOTS,
  ],
  recipes: [
    recipe("wardrobe.top", "tee", O, "crew-neck tee", { "wardrobe.top.program": "tee", "wardrobe.top.ease": 5, "wardrobe.top.sleeveLen": 13 }, { layer: 1, status: "draft", features: ["short-sleeve crew-neck"] }),
    recipe("wardrobe.outer", "bomber", O, "bomber jacket with rib cuffs and band", { "wardrobe.outer.program": "bomber", "wardrobe.outer.ease": 15 }, { layer: 2, status: "draft", features: ["blouson jacket, ribbed hem and cuffs"], requires: ["node:wardrobe.top"] }),
    recipe("wardrobe.bottom", "jeans", O, "five-pocket jeans", { "wardrobe.bottom.program": "jeans" }, { layer: 1, status: "draft", features: ["denim jeans"] }),
    recipe("wardrobe.outfit", "street.bomber-tee-jeans", O, "street: bomber over a tee, jeans", {}, { uses: ["wardrobe.top/tee", "wardrobe.outer/bomber", "wardrobe.bottom/jeans"], status: "draft", features: ["bomber jacket", "tee", "jeans"], tags: ["STREET"] }),
  ],
};
