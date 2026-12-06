// View tiers: per object and per view, hero / mid / far from the object's projected size, read from the ONE screen
// tier table (@keel-engine/lod SCREEN_TIERS). A hysteresis band stops a steady camera flickering a tier, a dwell holds
// each switch, and every switch is a fade (t 0..1) the consumer dithers across, so nothing pops.
// The camera class caps the tier: the bay overview and the in-car cameras use the cheap tiers on their own, and only
// a free close-up can reach hero.
import { SCREEN_TIERS, SCREEN_TIERS_ORDER, coarserTier, nearPx, type ScreenTier, type ScreenTierConsumer, type ScreenTierPolicy } from "@keel-engine/lod";

export type CameraClass = "close" | "free" | "overview" | "in-car";
export type ObjectRole = "character" | "car-exterior" | "car-interior" | "prop" | "accessory";

/** The finest tier each camera class allows per role. */
export const CAMERA_CAPS: Record<CameraClass, Record<ObjectRole, ScreenTier>> = {
  close: { character: "hero", "car-exterior": "hero", "car-interior": "hero", prop: "hero", accessory: "hero" },
  free: { character: "hero", "car-exterior": "hero", "car-interior": "mid", prop: "mid", accessory: "mid" },
  overview: { character: "mid", "car-exterior": "mid", "car-interior": "far", prop: "far", accessory: "far" },
  "in-car": { character: "mid", "car-exterior": "far", "car-interior": "hero", prop: "far", accessory: "mid" },
};

export interface TierState {
  readonly tier: ScreenTier;
  /** while fading: the tier being faded to and how far (0..1); the consumer draws both, dithered */
  readonly fading?: { readonly to: ScreenTier; readonly t: number };
}

export interface TierPolicy {
  policy?: ScreenTierPolicy;
  consumer?: ScreenTierConsumer;
  /** the hysteresis band: refine at row * band, coarsen under row / band. Default 1.15 */
  band?: number;
  /** s held after a switch before the next coarsening. Default 0.5 */
  dwell?: number;
  /** s of each fade. Default 0.3 */
  fade?: number;
}

interface S { tier: ScreenTier; to: ScreenTier | null; t: number; held: number }

const rank = (t: ScreenTier) => SCREEN_TIERS_ORDER.indexOf(t);

export function createViewTiers(o: TierPolicy = {}) {
  const P = o.policy ?? SCREEN_TIERS, consumer = o.consumer ?? "collision";
  const band = o.band ?? 1.15, dwell = o.dwell ?? 0.5, fade = o.fade ?? 0.3;
  const near = nearPx(consumer, P);
  const states = new Map<string, S>();
  /** the tier for px, given the current tier (hysteresis: leaving a tier needs the band crossed) */
  const target = (px: number, cur: ScreenTier): ScreenTier => {
    const up = (row: number) => px >= row * band, down = (row: number) => px < row / band;
    if (cur === "hero") return down(near) ? (down(P.mid) ? "far" : "mid") : "hero";
    if (cur === "mid") return up(near) ? "hero" : down(P.mid) ? "far" : "mid";
    return up(near) ? "hero" : up(P.mid) ? "mid" : "far";
  };
  return {
    /** Advance one object's tier for this frame. `px`: projected height of its reference size (a person: stature). */
    update(key: string, px: number, dt: number, camera: CameraClass = "free", role: ObjectRole = "character"): TierState {
      let s = states.get(key);
      const cap = CAMERA_CAPS[camera][role];
      // (first sight: placed by the plain rows, no band and no fade)
      if (!s) { const t0: ScreenTier = px >= near ? "hero" : px >= P.mid ? "mid" : "far"; s = { tier: coarserTier(t0, cap), to: null, t: 0, held: dwell }; states.set(key, s); return { tier: s.tier }; }
      s.held += dt;
      if (s.to) {
        s.t = fade > 0 ? s.t + dt / fade : 1;
        if (s.t >= 1) { s.tier = s.to; s.to = null; s.t = 0; s.held = 0; }
        return s.to ? { tier: s.tier, fading: { to: s.to, t: s.t } } : { tier: s.tier };
      }
      const want = coarserTier(target(px, s.tier), cap);
      // refine at once (detail is missing); coarsen only after the dwell
      if (want !== s.tier && (rank(want) < rank(s.tier) || s.held >= dwell)) { s.to = want; s.t = fade > 0 ? Math.min(1, dt / fade) : 1; }
      return s.to ? { tier: s.tier, fading: { to: s.to, t: s.t } } : { tier: s.tier };
    },
    forget(key: string) { states.delete(key); },
    reset() { states.clear(); },
    get size() { return states.size; },
  };
}
export type ViewTiers = ReturnType<typeof createViewTiers>;

/** Projected height in px of a reference height h (m) at distance d (m), vertical fov (rad), viewport height (px). */
export function projectedPx(h: number, d: number, fovY: number, viewportH: number): number {
  return d <= 1e-6 ? Infinity : (h * viewportH) / (2 * d * Math.tan(fovY / 2));
}
