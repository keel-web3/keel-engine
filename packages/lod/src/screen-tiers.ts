// Screen tiers: the ONE screen-size policy every LOD system in KEEL switches on (the manager's ruling on the
// collision contract, 2026-12-05): the collision tier (entity/contact/collision.ts), hair density (hairLOD) and the
// shadow LOD chain all read SCREEN_TIERS, so they change detail at the same pixel sizes.
//
//   screenPx = projected height in picture pixels of an object's reference height (a person: stature)
//   screenPx >= heroPx -> hero;  >= midPx -> mid;  else far (the 128 px LOD and below).
// When the renderer also picked a mesh LOD level, the coarser of the two answers wins (lodToTier[level]).

export const SCREEN_TIERS_ORDER = ["hero", "mid", "far"] as const;
export type ScreenTier = typeof SCREEN_TIERS_ORDER[number];

export interface ScreenTierPolicy {
  /** At or above: hero (full detail). */
  readonly heroPx: number;
  /** At or above: mid. Below: far. */
  readonly midPx: number;
  /** The far tier's reference size: the 128 px sprite LOD (pixel floors at far are measured at this size). */
  readonly farPx: number;
  /** Mesh LOD level index (0 finest) -> its tier; levels past the end are far. */
  readonly lodToTier: readonly ScreenTier[];
}

export const SCREEN_TIERS: ScreenTierPolicy = Object.freeze({
  heroPx: 540, midPx: 160, farPx: 128,
  lodToTier: Object.freeze(["hero", "hero", "mid", "far"] as const),
});

const rank = (t: ScreenTier) => SCREEN_TIERS_ORDER.indexOf(t);
/** The coarser of two tiers. */
export const coarserTier = (a: ScreenTier, b: ScreenTier): ScreenTier => rank(a) >= rank(b) ? a : b;

/** The tier for an object's screen size (and, when given, the mesh LOD level the renderer chose). */
export function screenTierOf(screenPx: number, lod?: number, policy: ScreenTierPolicy = SCREEN_TIERS): ScreenTier {
  const byPx: ScreenTier = screenPx >= policy.heroPx ? "hero" : screenPx >= policy.midPx ? "mid" : "far";
  if (lod === undefined) return byPx;
  const byLod = policy.lodToTier[Math.max(0, Math.floor(lod))] ?? "far";
  return coarserTier(byPx, byLod);
}

/** The smallest screen size (px of reference height) a tier is drawn at: the size its pixel floors are measured at. */
export function tierMinPx(tier: ScreenTier, policy: ScreenTierPolicy = SCREEN_TIERS): number {
  return tier === "hero" ? policy.heroPx : tier === "mid" ? policy.midPx : policy.farPx;
}
