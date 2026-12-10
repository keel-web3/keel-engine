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

/** Concatenate geometries of one layout (same attribute names and item sizes); optional per-geometry 4x4 column-major
 *  relative matrices bake `position` and `normal` into the target root space while preserving exact shading. */
export function mergeArrays(
  gs: readonly FlatGeometry[],
  relMatrices?: readonly (ArrayLike<number> | null)[],
): { attributes: Record<string, { array: Float32Array; itemSize: number; normalized: boolean }>; index: Uint32Array } {
  const names = Object.keys(gs[0]!.attributes).sort();
  let nv = 0, ni = 0;
  for (const g of gs) { nv += g.vertexCount; ni += g.index ? g.index.length : g.vertexCount; }
  const attributes: Record<string, { array: Float32Array; itemSize: number; normalized: boolean }> = {};
  for (const n of names) { const a = gs[0]!.attributes[n]!; attributes[n] = { array: new Float32Array(nv * a.itemSize), itemSize: a.itemSize, normalized: !!a.normalized }; }
  const index = new Uint32Array(ni);
  let vo = 0, io = 0;
  for (let gi = 0; gi < gs.length; gi++) {
    const g = gs[gi]!;
    const mx = relMatrices?.[gi] ?? null;
    for (const n of names) {
      const src = g.attributes[n]!, dst = attributes[n]!;
      const base = vo * src.itemSize;
      if (mx && n === "position" && src.itemSize === 3) {
        const e = mx, arr = src.array;
        for (let i = 0; i < g.vertexCount; i++) {
          const i3 = i * 3, x = arr[i3]!, y = arr[i3 + 1]!, z = arr[i3 + 2]!;
          dst.array[base + i3] = e[0]! * x + e[4]! * y + e[8]! * z + e[12]!;
          dst.array[base + i3 + 1] = e[1]! * x + e[5]! * y + e[9]! * z + e[13]!;
          dst.array[base + i3 + 2] = e[2]! * x + e[6]! * y + e[10]! * z + e[14]!;
        }
      } else if (mx && n === "normal" && src.itemSize === 3) {
        // Upper-left 3x3 cofactor (inverse-transpose direction matrix, scale-invariant after normalization)
        const e = mx, arr = src.array;
        const a00 = e[0]!, a01 = e[4]!, a02 = e[8]!;
        const a10 = e[1]!, a11 = e[5]!, a12 = e[9]!;
        const a20 = e[2]!, a21 = e[6]!, a22 = e[10]!;
        const n00 = a11 * a22 - a12 * a21, n01 = a12 * a20 - a10 * a22, n02 = a10 * a21 - a11 * a20;
        const n10 = a02 * a21 - a01 * a22, n11 = a00 * a22 - a02 * a20, n12 = a01 * a20 - a00 * a21;
        const n20 = a01 * a12 - a02 * a11, n21 = a02 * a10 - a00 * a12, n22 = a00 * a11 - a01 * a10;
        for (let i = 0; i < g.vertexCount; i++) {
          const i3 = i * 3, x = arr[i3]!, y = arr[i3 + 1]!, z = arr[i3 + 2]!;
          const nx = n00 * x + n01 * y + n02 * z, ny = n10 * x + n11 * y + n12 * z, nz = n20 * x + n21 * y + n22 * z;
          const len = Math.hypot(nx, ny, nz);
          if (len > 1e-12) { dst.array[base + i3] = nx / len; dst.array[base + i3 + 1] = ny / len; dst.array[base + i3 + 2] = nz / len; }
          else { dst.array[base + i3] = x; dst.array[base + i3 + 1] = y; dst.array[base + i3 + 2] = z; }
        }
      } else {
        const len = g.vertexCount * src.itemSize;
        for (let i = 0; i < len; i++) dst.array[base + i] = src.array[i]!;
      }
    }
    if (g.index) for (let i = 0; i < g.index.length; i++) index[io++] = g.index[i]! + vo;
    else for (let i = 0; i < g.vertexCount; i++) index[io++] = vo + i;
    vo += g.vertexCount;
  }
  return { attributes, index };
}
