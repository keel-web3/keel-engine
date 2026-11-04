// Generated from packages/shapes/src/facets.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Low-poly on purpose: a shape meshed with an exact number of sides (as few as 3), its faces flat if asked, and its
// corners moved one by one. A point is a corner of the welded mesh (every copy of one position, across seams, caps and
// poles, is one point), numbered in the order the mesh first reaches it, so one shape at one set of parameters and
// sides always numbers its points the same. Moves change the triangles only: the distance and solids are still the
// shape's own (its bounds take in the moved points), so a facetted shape cut, filled or collided reads as its smooth
// self.

                                       
                                          

                            
                                              
                         
                                                                     
                  
 
                         
                                           
                         
                                                                  
                          
                                        
 

/** A mesh's points: each vertex's point, and the points themselves. */
                         
                        
                                           
                                
 

/** Joins the vertices that share a position (to `tolerance` metres) into points, in the order first reached. */
export function weld(mesh          , tolerance = 1e-5)         {
  const ids = new Map                (), points       = [], n = mesh.positions.length / 3, pointOf = new Uint32Array(n);
  for (let v = 0; v < n; v += 1) {
    const p     = [mesh.positions[v * 3] , mesh.positions[v * 3 + 1] , mesh.positions[v * 3 + 2] ];
    const key = p.map((c) => Math.round(c / tolerance)).join(",");
    let id = ids.get(key);
    if (id === undefined) {
      id = points.length;
      ids.set(key, id);
      points.push(p);
    }
    pointOf[v] = id;
  }
  return { points, pointOf };
}

/** The points after the moves (a move to a point the mesh doesn't have is a RangeError). */
export function movedPoints(welded        , moves                       = [])       {
  const out = welded.points.map((p)                           => [p[0], p[1], p[2]]);
  for (const m of moves) {
    const p = out[m.point];
    if (!p || !Number.isInteger(m.point)) throw new RangeError(`No point ${String(m.point)} (this mesh has ${String(out.length)})`);
    for (let i = 0; i < 3; i += 1) p[i]  += m.by[i] ;
  }
  return out;
}

/** The longest move, metres: how far the triangles may stand outside the shape. */
export const reachOf = (facets        )         => {
  const sum = new Map                                  ();
  for (const m of facets.moves ?? []) {
    const s = sum.get(m.point) ?? [0, 0, 0];
    sum.set(m.point, [s[0] + m.by[0], s[1] + m.by[1], s[2] + m.by[2]]);
  }
  return Math.max(0, ...[...sum.values()].map((v) => Math.hypot(...v)));
};

const sub = (a                   , b                   )     => [a[0]  - b[0] , a[1]  - b[1] , a[2]  - b[2] ];
const cross = (a    , b    )     => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

/**
 * A mesh made facetted: its vertices moved with their points, triangles that weld to a line or a point dropped, and
 * normals either one per face (flat) or smoothed only across faces that the original mesh also smoothed across, so
 * a cylinder's rim stays sharp when its points move.
 */
export function facetMesh(base          , facets        )           {
  const welded = weld(base), points = movedPoints(welded, facets.moves), { pointOf } = welded;
  const tris           = [];
  for (let t = 0; t < base.indices.length; t += 3) {
    const a = base.indices[t] , b = base.indices[t + 1] , c = base.indices[t + 2] ;
    const pa = pointOf[a] , pb = pointOf[b] , pc = pointOf[c] ;
    if (pa !== pb && pb !== pc && pa !== pc) tris.push(a, b, c);
  }
  const faceNormal = (t        )     => {
    const [a, b, c] = [0, 1, 2].map((k) => points[pointOf[tris[t + k] ] ] )                ;
    return cross(sub(b, a), sub(c, a));
  };
  if (facets.flat ?? true) {
    const n = tris.length, positions = new Float32Array(n * 3), normals = new Float32Array(n * 3), indices = new Uint32Array(n);
    for (let t = 0; t < n; t += 3) {
      const f = faceNormal(t), l = Math.hypot(...f) || 1;
      for (let k = 0; k < 3; k += 1) {
        positions.set(points[pointOf[tris[t + k] ] ] , (t + k) * 3);
        normals.set([f[0] / l, f[1] / l, f[2] / l], (t + k) * 3);
        indices[t + k] = t + k;
      }
    }
    return { positions, normals, indices };
  }
  // (Smooth: each vertex sums the faces round its point that face the way its own normal did, area-weighted.)
  const round = new Map                  ();
  for (let t = 0; t < tris.length; t += 3) for (let k = 0; k < 3; k += 1) {
    const p = pointOf[tris[t + k] ] ;
    const list = round.get(p) ?? [];
    list.push(t);
    round.set(p, list);
  }
  const faces = new Map            ();
  const face = (t        )     => { let f = faces.get(t); if (!f) { f = faceNormal(t); faces.set(t, f); } return f; };
  const nv = base.positions.length / 3, positions = new Float32Array(nv * 3), normals = new Float32Array(nv * 3);
  for (let v = 0; v < nv; v += 1) {
    const own     = [base.normals[v * 3] , base.normals[v * 3 + 1] , base.normals[v * 3 + 2] ], sum = [0, 0, 0];
    for (const t of round.get(pointOf[v] ) ?? []) {
      const f = face(t), l = Math.hypot(...f) || 1;
      if ((f[0] * own[0] + f[1] * own[1] + f[2] * own[2]) / l > 0.5) for (let i = 0; i < 3; i += 1) sum[i]  += f[i] ;
    }
    const l = Math.hypot(...sum);
    positions.set(points[pointOf[v] ] , v * 3);
    normals.set(l ? sum.map((c) => c / l) : own, v * 3);
  }
  return { positions, normals, indices: Uint32Array.from(tris) };
}
