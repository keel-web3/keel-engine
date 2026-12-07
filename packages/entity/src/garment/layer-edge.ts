/** A garment opening fitted against a named, posed layer in the same zone.
 * All distances are metres. Clearance is measured from the rendered envelope.
 */
export interface LayerEdgeFit {
  readonly layer: string;
  readonly against: string;
  readonly zone: string;
  readonly over: {
    readonly clearance: number;
    readonly edgeClearance: number;
    readonly edgeBlend: readonly [number, number];
    readonly release: readonly [number, number];
  };
  readonly under: {
    readonly clearance: number;
    readonly release: readonly [number, number];
  };
}

function smoothRange([a, b]: readonly [number, number], value: number): number {
  const t = Math.max(0, Math.min(1, (value - a) / (b - a)));
  return t * t * (3 - 2 * t);
}

/** Apply the chosen layer order near the edge of a fitted lower garment.
 * 'above' is relative to the posed overlap edge. The rest radius is retained
 * past the release band, so the layer stays free higher up.
 */
export function layerEdgeRadius(
  fit: LayerEdgeFit, order: "over" | "under", rest: number, envelope: number, above: number,
): number {
  const spec = fit[order];
  const mix = smoothRange(spec.release, above);
  if (mix === 1) return rest;
  let limit: number;
  if (order === "over") {
    const { clearance, edgeClearance, edgeBlend } = fit.over;
    const minimum = Math.min(edgeClearance, clearance);
    const gap = minimum + (clearance - minimum) * smoothRange(edgeBlend, above);
    limit = Math.max(rest, envelope + gap);
  } else {
    limit = Math.min(rest, envelope - spec.clearance);
  }
  return limit + (rest - limit) * mix;
}
