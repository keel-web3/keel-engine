// Screen tiers: the ONE table of screen-size thresholds every LOD system in KEEL switches on. Manager rulings,
// 2026-12-05: one exported policy (collision contract), then (c): each threshold a named row owned by its consumer, with
// mid and far shared. No consumer keeps its own literal; each has a test that it reads its row from here, and any new
// LOD system adds its named row here.
//
//   screenPx = projected height in picture pixels of an object's reference height (a person: stature)
//   screenPx >= the consumer's near row -> hero;  >= mid -> mid;  else far (the 128 px LOD and below).
// When the renderer also picked a mesh LOD level, the coarser of the two answers wins (lodToTier[level]).
//
//   row          px   owner / consumers
//   contactHero  540  collision hero tier (entity/contact/collision.ts), hair density hero (SKYWAY hairLOD)
//   renderNear   300  shadow capsule / PCSS near level (SKYWAY shadow chain; look-matched, pairing/lighting/shadows)
//   mid          160  all three: collision mid, hair mid, shadow mid (shadow moved 170 -> 160, inside its +/-18 % band)
//   far          128  all three: the 128 px sprite LOD (pixel floors at far are measured here)
//
// Listed LOD systems with NO screen-size row (audit them here too; manager ruling 2026-12-05):
//   bake shadowLod  KEEL packages/bake/src/draw-mesh.ts (style.shadowLod): swaps in a caster's coarse shadow mesh by
//                   shadow-map error (under a quarter texel and the depth budget, shadow-mesh-lod.ts shadowMeshError),
//                   independent of camera distance by design (test/capsule-shader.test.ts). Texel error is the better
//                   perceptual criterion for a light map, so it reads no row from this table.

export const SCREEN_TIERS_ORDER = ["hero", "mid", "far"] as const;
export type ScreenTier = typeof SCREEN_TIERS_ORDER[number];

export interface ScreenTierPolicy {
  /** Collision hero tier and hair density hero: at or above, hero. */
  readonly contactHero: number;
  /** The shadow chain's near level (capsule / PCSS): at or above, near. */
  readonly renderNear: number;
  /** Shared by every consumer: at or above, mid; below, far. */
  readonly mid: number;
  /** Shared: the far tier's reference size, the 128 px sprite LOD. */
  readonly far: number;
  /** Mesh LOD level index (0 finest) -> its tier; levels past the end are far. */
  readonly lodToTier: readonly ScreenTier[];
  /** @deprecated read contactHero (kept equal for code built against 3e984f5c, e.g. SKYWAY hair a8519076). */
  readonly heroPx: number;
  /** @deprecated read mid. */
  readonly midPx: number;
  /** @deprecated read far. */
  readonly farPx: number;
}

/** The consumers and the near row each one owns (mid and far are shared). Error-based LOD with no row (bake
 *  shadowLod) is listed in SCREEN_TIER_ERROR_BASED. */
export const SCREEN_TIER_CONSUMERS = { collision: "contactHero", hair: "contactHero", shadow: "renderNear" } as const;
export type ScreenTierConsumer = keyof typeof SCREEN_TIER_CONSUMERS;
/** LOD systems that reduce by an error budget, not screen size: no row here, listed so an audit sees every LOD system. */
export const SCREEN_TIER_ERROR_BASED = {
  bakeShadowLod: "packages/bake/src/draw-mesh.ts style.shadowLod: shadow-map error < 1/4 texel and the depth budget (shadowMeshError); camera-independent",
} as const;

/** A policy from its named rows (the deprecated aliases derived, never set separately). */
export function screenTierPolicy(o: Omit<ScreenTierPolicy, "heroPx" | "midPx" | "farPx">): ScreenTierPolicy {
  if (!(o.contactHero > o.mid && o.renderNear > o.mid && o.mid > o.far && o.far > 0)) throw new Error(`screen tiers: each near row > mid > far > 0 (${o.contactHero}, ${o.renderNear}, ${o.mid}, ${o.far})`);
  return Object.freeze({ ...o, lodToTier: Object.freeze([...o.lodToTier]), heroPx: o.contactHero, midPx: o.mid, farPx: o.far });
}

export const SCREEN_TIERS: ScreenTierPolicy = screenTierPolicy({
  contactHero: 540, renderNear: 300, mid: 160, far: 128,
  lodToTier: ["hero", "hero", "mid", "far"],
});

/** The px at or above which a consumer draws its hero / near level. */
export const nearPx = (consumer: ScreenTierConsumer, policy: ScreenTierPolicy = SCREEN_TIERS): number => policy[SCREEN_TIER_CONSUMERS[consumer]];

const rank = (t: ScreenTier) => SCREEN_TIERS_ORDER.indexOf(t);
/** The coarser of two tiers. */
export const coarserTier = (a: ScreenTier, b: ScreenTier): ScreenTier => rank(a) >= rank(b) ? a : b;

/** The tier for an object's screen size (and, when given, the mesh LOD level the renderer chose). */
export function screenTierOf(screenPx: number, lod?: number, policy: ScreenTierPolicy = SCREEN_TIERS, consumer: ScreenTierConsumer = "collision"): ScreenTier {
  const byPx: ScreenTier = screenPx >= nearPx(consumer, policy) ? "hero" : screenPx >= policy.mid ? "mid" : "far";
  if (lod === undefined) return byPx;
  const byLod = policy.lodToTier[Math.max(0, Math.floor(lod))] ?? "far";
  return coarserTier(byPx, byLod);
}

/** The smallest screen size (px of reference height) a tier is drawn at: the size its pixel floors are measured at. */
export function tierMinPx(tier: ScreenTier, policy: ScreenTierPolicy = SCREEN_TIERS, consumer: ScreenTierConsumer = "collision"): number {
  return tier === "hero" ? nearPx(consumer, policy) : tier === "mid" ? policy.mid : policy.far;
}
