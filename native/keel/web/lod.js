// native/keel/src/lod/lod.cpp (packages/lod error.ts): the view maths a tree selects with. Math.max and min are js::max and min.
export const Facing = Object.freeze({ Free: 'Free', Roof: 'Roof', Wall: 'Wall' })

export function nearest_point(p, lo, hi) {
  return [Math.max(lo[0], Math.min(hi[0], p[0])), Math.max(lo[1], Math.min(hi[1], p[1])), Math.max(lo[2], Math.min(hi[2], p[2]))]
}

export function box_distance(p, lo, hi) {
  const q = nearest_point(p, lo, hi)
  const dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2]
  return Math.sqrt(dx * dx + dy * dy + dz * dz)
}

export function facing_visibility(facing, down, eye_y, roof_y = null) {
  if (facing === Facing.Roof) {
    if (roof_y !== null && roof_y !== undefined && eye_y < roof_y - 0.5) return 0
    return Math.max(0, down)
  }
  if (facing === Facing.Wall) return Math.max(0.2, Math.sqrt(Math.max(0, 1 - down * down)))
  return 1
}

/** { distance, down }. */
export function view_of(view, lo, hi) {
  if (view.ortho) return { distance: box_distance(view.origin, lo, hi), down: -view.forward[1] }
  const q = nearest_point(view.origin, lo, hi)
  const dx = q[0] - view.origin[0], dy = q[1] - view.origin[1], dz = q[2] - view.origin[2]
  const d = Math.sqrt(dx * dx + dy * dy + dz * dz)
  return { distance: d, down: d > 1e-6 ? -dy / d : 1 }
}

export function pixels_per_metre(view, distance) {
  if (view.ortho) return view.k
  return view.height / (2 * Math.max(distance, 1e-3) * Math.max(view.tanHalfFov, 1e-6))
}

export function term_error(view, term, distance, down) {
  return term.error * facing_visibility(term.facing ?? Facing.Free, down, view.origin[1], term.roofY ?? null) * pixels_per_metre(view, distance)
}

export function pixel_error_at(view, step, distance, down) {
  let worst = 0
  const scale = pixels_per_metre(view, distance)
  for (const t of step.terms) worst = Math.max(worst, t.error * facing_visibility(t.facing ?? Facing.Free, down, view.origin[1], t.roofY ?? null) * scale)
  return worst
}

export function pixel_error(view, lo, hi, step) {
  const v = view_of(view, lo, hi)
  return pixel_error_at(view, step, v.distance, v.down)
}

/** A LodView with the C++ defaults. */
export const lod_view = (v = {}) => ({ ortho: false, origin: [0, 0, 0], forward: [0, 0, 0], k: 0, tanHalfFov: 0, height: 0, ...v })
