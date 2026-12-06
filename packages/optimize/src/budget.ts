// Shading and lighting budgets per view: which objects cast shadows, which lights each object takes, and the
// screen-size floors under which a view draws nothing (sub-pixel objects) or a cheaper shader.

export interface Caster { readonly key: string; readonly px: number; readonly wants: boolean }

/** The shadow casters that matter in this view: the largest on screen first, up to `max`, none under `minPx`. */
export function shadowCasters(items: readonly Caster[], max = 24, minPx = 6): Set<string> {
  const c = items.filter((i) => i.wants && i.px >= minPx).sort((a, b) => b.px - a.px).slice(0, max);
  return new Set(c.map((i) => i.key));
}

export interface PointLight { readonly key: string; readonly pos: readonly [number, number, number]; readonly intensity: number; readonly range: number }

/** The k lights with the most influence at a point (intensity over squared distance, zero past range). */
export function lightsFor(p: readonly [number, number, number], lights: readonly PointLight[], k = 4): string[] {
  const w = lights.map((l) => {
    const d2 = (l.pos[0] - p[0]) ** 2 + (l.pos[1] - p[1]) ** 2 + (l.pos[2] - p[2]) ** 2;
    return { key: l.key, w: d2 > l.range * l.range ? 0 : l.intensity / Math.max(1e-4, d2) };
  }).filter((x) => x.w > 0).sort((a, b) => b.w - a.w);
  return w.slice(0, k).map((x) => x.key);
}

/** Per-view draw floors (projected bounding-sphere diameter, px of that view's own target). */
export interface ViewFloors {
  /** the main view: objects under this are sub-pixel and never resolve (lossless). */
  readonly main: number;
  /** a reflection drawn at 1/div resolution and blurred by roughness: its floor in ITS pixels */
  readonly reflection: number;
  /** an aux view (rear-view LCD, PiP) */
  readonly aux: number;
}
export const VIEW_FLOORS: ViewFloors = { main: 0.5, reflection: 1.0, aux: 1.5 };
