// Generated from packages/shapes/src/solid.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Solids and voxels: what the bake mesh pass, physics and the voxel builder take. A shape that is a box, a wedge or a
// capsule (a ball is a capsule with both ends at one point) is given as itself; anything else is filled into voxels
// from its distance and the voxels merged into as few boxes as cover them.

                                              
import { shape } from "./catalog.js";
                                               
import { boundsOf, paramsOf, quatOf, rotate, sdfOf } from "./compose.js";

/** A solid placed in its parent frame; boxes and wedges also carry a turn round y. */
                         
                                                                          
                                        

/** Voxels: `cells[i + j * nx + k * nx * ny]` is 1 inside, the cell (i, j, k) spanning origin + cell * (i..i+1, ...). */
                         
                      
                        
                                                   
                             
 

/** Fills the node's voxels: a cell is inside when the distance at its centre is. */
export function fill(node      , cell        )         {
  const b = boundsOf(node), f = sdfOf(node);
  const size = [0, 1, 2].map((i) => Math.max(1, Math.ceil((b.max[i]  - b.min[i] ) / cell - 1e-9)))                            ;
  const origin = [0, 1, 2].map((i) => (b.min[i]  + b.max[i]  - size[i]  * cell) / 2)                 ;
  const cells = new Uint8Array(size[0] * size[1] * size[2]);
  for (let k = 0; k < size[2]; k += 1) for (let j = 0; j < size[1]; j += 1) for (let i = 0; i < size[0]; i += 1) {
    const d = f(origin[0] + (i + 0.5) * cell, origin[1] + (j + 0.5) * cell, origin[2] + (k + 0.5) * cell);
    cells[i + j * size[0] + k * size[0] * size[1]] = d <= 0 ? 1 : 0;
  }
  return { origin, cell, size, cells };
}

/** Voxels merged into boxes: runs along x, then widened along z, then stacked along y, while every cell is filled. */
export function voxelBoxes(v        )                                    {
  const [nx, ny, nz] = v.size, used = new Uint8Array(v.cells.length), out                                    = [];
  const at = (i        , j        , k        )         => i + j * nx + k * nx * ny;
  const free = (i        , j        , k        )          => v.cells[at(i, j, k)] === 1 && used[at(i, j, k)] === 0;
  for (let j = 0; j < ny; j += 1) for (let k = 0; k < nz; k += 1) for (let i = 0; i < nx; i += 1) {
    if (!free(i, j, k)) continue;
    let w = 1;
    while (i + w < nx && free(i + w, j, k)) w += 1;
    let d = 1;
    while (k + d < nz && Array.from({ length: w }, (_, a) => free(i + a, j, k + d)).every(Boolean)) d += 1;
    let h = 1;
    const layer = (y        )          => { for (let c = 0; c < d; c += 1) for (let a = 0; a < w; a += 1) if (!free(i + a, y, k + c)) return false; return true; };
    while (j + h < ny && layer(j + h)) h += 1;
    for (let y = 0; y < h; y += 1) for (let c = 0; c < d; c += 1) for (let a = 0; a < w; a += 1) used[at(i + a, j + y, k + c)] = 1;
    const c0 = v.origin, s = v.cell;
    out.push({ kind: "box", c: [c0[0] + (i + w / 2) * s, c0[1] + (j + h / 2) * s, c0[2] + (k + d / 2) * s], h: [(w * s) / 2, (h * s) / 2, (d * s) / 2] });
  }
  return out;
}

const yawOnly = (q      )                => (Math.abs(q[0]) < 1e-9 && Math.abs(q[2]) < 1e-9 ? 2 * Math.atan2(q[1], q[3]) : null);

/**
 * The node as solids in its parent frame: a box, wedge or capsule shape as itself (a box or wedge only when it turns
 * round y alone), anything else as voxel boxes of side `cell`. `exact` says which.
 */
export function solidsOf(node      , cell        )                                                                       {
  if ("shape" in node) {
    const own = shape(node.shape).solids?.(paramsOf(node));
    const full = quatOf(node), s = node.scale ?? 1, at = node.at ?? [0, 0, 0];
    const move = (p    )     => {
      const r = rotate(full, [p[0] * s, p[1] * s, p[2] * s]);
      return [r[0] + at[0], r[1] + at[1], r[2] + at[2]];
    };
    const yaw = yawOnly(full);
    if (own && own.every((o) => o.kind === "capsule" || yaw !== null)) {
      return {
        exact: true,
        solids: own.map((o)              => (o.kind === "capsule"
          ? { kind: "capsule", a: move(o.a), b: move(o.b), r: o.r * s }
          : { ...o, c: move(o.c), h: [o.h[0] * s, o.h[1] * s, o.h[2] * s], yaw: yaw ?? 0 })),
      };
    }
  }
  return { exact: false, solids: voxelBoxes(fill(node, cell)).map((b) => ({ ...b, yaw: 0 })) };
}
