// Exact static merges: parts that are drawn identically (same parent, same material instance, same local transform,
// same attribute layout, no per-object hooks) become one draw. Because the local transform is shared, the merged
// vertices stay in the same object space, so object-space shading is unchanged: the merge is lossless by
// construction. Merges across transforms would also need an object-space audit of every shader, so they are not
// done here.

export interface MergePart {
  readonly id: number;
  /** the group key: parent identity, material identity, local matrix and attribute layout */
  readonly key: string;
  /** false: skinned, instanced, named (picked or animated by name), has per-object render hooks, or multi-group */
  readonly mergeable: boolean;
}

/** Groups of two or more part ids that can be drawn as one. */
export function planMerges(parts: readonly MergePart[]): number[][] {
  const by = new Map<string, number[]>();
  for (const p of parts) if (p.mergeable) { const l = by.get(p.key); if (l) l.push(p.id); else by.set(p.key, [p.id]); }
  return [...by.values()].filter((l) => l.length > 1);
}

export interface FlatGeometry {
  readonly attributes: Readonly<Record<string, { readonly array: ArrayLike<number>; readonly itemSize: number; readonly normalized?: boolean }>>;
  readonly index: ArrayLike<number> | null;
  readonly vertexCount: number;
}

/** Concatenate geometries of one layout (same attribute names and item sizes); a missing index is made sequential. */
export function mergeArrays(gs: readonly FlatGeometry[]): { attributes: Record<string, { array: Float32Array; itemSize: number; normalized: boolean }>; index: Uint32Array } {
  const names = Object.keys(gs[0]!.attributes).sort();
  let nv = 0, ni = 0;
  for (const g of gs) { nv += g.vertexCount; ni += g.index ? g.index.length : g.vertexCount; }
  const attributes: Record<string, { array: Float32Array; itemSize: number; normalized: boolean }> = {};
  for (const n of names) { const a = gs[0]!.attributes[n]!; attributes[n] = { array: new Float32Array(nv * a.itemSize), itemSize: a.itemSize, normalized: !!a.normalized }; }
  const index = new Uint32Array(ni);
  let vo = 0, io = 0;
  for (const g of gs) {
    for (const n of names) { const src = g.attributes[n]!, dst = attributes[n]!; const len = g.vertexCount * src.itemSize; for (let i = 0; i < len; i++) dst.array[vo * src.itemSize + i] = src.array[i]!; }
    if (g.index) for (let i = 0; i < g.index.length; i++) index[io++] = g.index[i]! + vo;
    else for (let i = 0; i < g.vertexCount; i++) index[io++] = vo + i;
    vo += g.vertexCount;
  }
  return { attributes, index };
}
