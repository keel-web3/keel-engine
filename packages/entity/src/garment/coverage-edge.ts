type Point = readonly [number, number, number];
export type BindingEdge = readonly [start: number, end: number, inside: number];

/** Open pattern edges after sewing. Shared gusset edges are interior. */
export function bindingEdges(index: ArrayLike<number>, exclude: (vertex: number) => boolean = () => false): BindingEdge[] {
  const uses = new Map<string, BindingEdge | null>();
  for (let i = 0; i < index.length; i += 3) {
    const [a, b, c] = [index[i]!, index[i + 1]!, index[i + 2]!];
    for (const [start, end, inside] of [[a, b, c], [b, c, a], [c, a, b]] as const) {
      if (start === end || (exclude(start) && exclude(end))) continue;
      const key = `${Math.min(start, end)}:${Math.max(start, end)}`;
      uses.set(key, uses.has(key) ? null : [start, end, inside]);
    }
  }
  return Array.from(uses.values()).filter((edge): edge is BindingEdge => edge !== null);
}

const diff = (a: Point, b: Point): Point => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: Point, b: Point) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const shifted = (p: Point, d: Point, n: number): Point => [p[0] + d[0] * n, p[1] + d[1] * n, p[2] + d[2] * n];

/** Fit a seam marker from its nearest sewn binding, along the cloth's
 * inward tangent. Apply the fitted point to a connector or blend control.
 * The surface carrying the seam and its joints are authored elsewhere. */
export function fitSeamUnderBinding(
  edges: readonly BindingEdge[], vertex: (index: number) => Point, seam: Point,
  fit: { readonly inset: number; readonly maxShift: number },
) {
  let closest = Infinity;
  let anchor: { point: Point; inward: Point; distance: number; edge: BindingEdge } | undefined;
  for (const edge of edges) {
    const [a, b, c] = edge.map(vertex) as [Point, Point, Point];
    const span = diff(b, a), length2 = dot(span, span);
    if (length2 < 1e-12) continue;
    const hit = shifted(a, span, Math.max(0, Math.min(1, dot(diff(seam, a), span) / length2)));
    const delta = diff(seam, hit), distance2 = dot(delta, delta);
    if (distance2 >= closest) continue;
    const interior = diff(c, a);
    const across = shifted(interior, span, -dot(interior, span) / length2);
    const width = Math.hypot(...across);
    if (width < 1e-6) continue;
    const inward: Point = [across[0] / width, across[1] / width, across[2] / width];
    closest = distance2;
    anchor = { point: hit, inward, distance: dot(delta, inward), edge };
  }
  if (!anchor) return null;
  const requiredShift = Math.max(0, fit.inset - anchor.distance);
  const shift = Math.min(requiredShift, fit.maxShift);
  return { ...anchor, point: shifted(seam, anchor.inward, shift), shift, requiredShift,
    finalInset: anchor.distance + shift, status: requiredShift > fit.maxShift ? "outside-fit" : "covered" } as const;
}
