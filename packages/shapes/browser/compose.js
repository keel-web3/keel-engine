// Generated from packages/shapes/src/compose.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Shapes placed and combined. A node is one catalog shape where it stands (moved, turned, scaled), or a boolean over
// parts: union, smooth union, cut (the first part less the rest) or intersection. Every node has a distance, bounds,
// triangles (a plain union keeps each part's own; the others are meshed from the distance) and, in solid.ts, solids.

                                               
import { shape, shapeParams } from "./catalog.js";
                                          
import { MAX_DETAIL } from "./mesh.js";
                                          
import { facetMesh, movedPoints, weld } from "./facets.js";
                                       
import { surfaceNets } from "./nets.js";
import { cut, intersect, smoothUnion } from "./sdf.js";

                                                                         

                            
                   
                                 
                        
                                                                             
                       
                                                              
                          
 
                                              
                         
                                                     
                                                                                                          
                           
 
                                           
                                                        
                                           
                      
                                                         
 
                                      

                                                              

const isShape = (node      )                    => "shape" in node;

/** A placement's whole turn: `turn`, then `yaw` round y. */
export function quatOf(p           )       {
  const t = p.turn ?? [0, 0, 0, 1];
  if (!p.yaw) return t;
  const s = Math.sin(p.yaw / 2), c = Math.cos(p.yaw / 2);
  // (yaw after turn: q = qYaw * qTurn)
  return [c * t[0] + s * t[2], c * t[1] + s * t[3], c * t[2] - s * t[0], c * t[3] - s * t[1]];
}

/** Turns v by the unit quaternion q (or its inverse). */
export function rotate(q      , v                   , inverse = false)                           {
  const qx = inverse ? -q[0] : q[0], qy = inverse ? -q[1] : q[1], qz = inverse ? -q[2] : q[2], qw = q[3];
  const x = v[0] , y = v[1] , z = v[2] ;
  const tx = 2 * (qy * z - qz * y), ty = 2 * (qz * x - qx * z), tz = 2 * (qx * y - qy * x);
  return [x + qw * tx + (qy * tz - qz * ty), y + qw * ty + (qz * tx - qx * tz), z + qw * tz + (qx * ty - qy * tx)];
}

                                                                                                     
function frameOf(p           )        {
  const q = quatOf(p), at = p.at ?? [0, 0, 0], s = p.scale ?? 1;
  return { q, at, s, identity: q[3] === 1 && at.every((v) => v === 0) && s === 1 };
}

/** A shape node's parameters, filled and bounded. */
export const paramsOf = (node           )         => shapeParams(node.shape, node.params ?? {});

/** The node's signed distance, in the frame it is placed in. */
export function sdfOf(node      )        {
  const f = frameOf(node);
  let local       ;
  if (isShape(node)) {
    const def = shape(node.shape), p = paramsOf(node);
    local = (x, y, z) => def.sdf(p, x, y, z);
  } else {
    const parts = (node.parts                   ).map(sdfOf), k = node.k ?? 0.1;
    if (!parts.length) throw new RangeError(`A ${node.op} needs parts`);
    local = combine(node.op, parts, k);
  }
  if (f.identity) return local;
  return (x, y, z) => {
    const l = rotate(f.q, [(x - f.at[0]) / f.s, (y - f.at[1]) / f.s, (z - f.at[2]) / f.s], true);
    return local(l[0], l[1], l[2]) * f.s;
  };
}

function combine(op              , parts                  , k        )        {
  const [first, ...rest] = parts                       ;
  switch (op) {
    case "union": return (x, y, z) => parts.reduce((d, f) => Math.min(d, f(x, y, z)), Infinity);
    case "smooth": return (x, y, z) => rest.reduce((d, f) => smoothUnion(d, f(x, y, z), k), first(x, y, z));
    case "cut": return (x, y, z) => rest.reduce((d, f) => cut(d, f(x, y, z)), first(x, y, z));
    case "intersect": return (x, y, z) => rest.reduce((d, f) => intersect(d, f(x, y, z)), first(x, y, z));
  }
}

/** The node's box, in the frame it is placed in. */
export function boundsOf(node      )         {
  let local        ;
  if (isShape(node)) {
    const h = shape(node.shape).half(paramsOf(node));
    local = node.facets?.moves?.length ? facetBounds(node, h) : { min: [-h[0], -h[1], -h[2]], max: h };
  } else {
    const parts = (node.parts                   ).map(boundsOf);
    if (node.op === "cut") local = parts[0] ;
    else if (node.op === "intersect") local = parts.reduce((a, b) => ({ min: a.min.map((v, i) => Math.max(v, b.min[i] ))                 , max: a.max.map((v, i) => Math.min(v, b.max[i] ))                  }));
    else {
      const grow = node.op === "smooth" ? (node.k ?? 0.1) * 0.25 : 0;
      local = parts.reduce((a, b) => ({ min: a.min.map((v, i) => Math.min(v, b.min[i] ))                 , max: a.max.map((v, i) => Math.max(v, b.max[i] ))                  }));
      local = { min: local.min.map((v) => v - grow)                 , max: local.max.map((v) => v + grow)                  };
    }
  }
  const f = frameOf(node);
  if (f.identity) return local;
  const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
  for (let c = 0; c < 8; c += 1) {
    const corner = [c & 1 ? local.max[0] : local.min[0], c & 2 ? local.max[1] : local.min[1], c & 4 ? local.max[2] : local.min[2]].map((v) => v * f.s);
    const p = rotate(f.q, corner);
    for (let i = 0; i < 3; i += 1) {
      min[i] = Math.min(min[i] , p[i]  + f.at[i] );
      max[i] = Math.max(max[i] , p[i]  + f.at[i] );
    }
  }
  return { min: min                 , max: max                  };
}

/** A facetted shape's box: its own, taking in every moved point (the triangles never leave the points' box). */
const facetBoxes = new Map                ();
function facetBounds(node           , h    )         {
  const key = JSON.stringify([node.shape, node.params, node.facets]);
  let b = facetBoxes.get(key);
  if (!b) {
    const min = [-h[0], -h[1], -h[2]], max = [h[0], h[1], h[2]];
    for (const p of facetPoints(node)) for (let i = 0; i < 3; i += 1) {
      min[i] = Math.min(min[i] , p[i] );
      max[i] = Math.max(max[i] , p[i] );
    }
    b = { min: min                 , max: max                  };
    // (Held for the few shapes being edited; a long session's old edits drop out.)
    if (facetBoxes.size > 256) facetBoxes.clear();
    facetBoxes.set(key, b);
  }
  return b;
}

/** A mesh moved into a placement's frame. */
function place(mesh          , f       )           {
  if (f.identity) return mesh;
  const positions = new Float32Array(mesh.positions.length), normals = new Float32Array(mesh.normals.length);
  for (let i = 0; i < mesh.positions.length; i += 3) {
    const p = rotate(f.q, [mesh.positions[i]  * f.s, mesh.positions[i + 1]  * f.s, mesh.positions[i + 2]  * f.s]);
    const n = rotate(f.q, [mesh.normals[i] , mesh.normals[i + 1] , mesh.normals[i + 2] ]);
    positions.set([p[0] + f.at[0], p[1] + f.at[1], p[2] + f.at[2]], i);
    normals.set(n, i);
  }
  return { positions, normals, indices: mesh.indices };
}

/** Several meshes as one. */
export function mergeMeshes(meshes                     )           {
  const verts = meshes.reduce((s, m) => s + m.positions.length, 0), tris = meshes.reduce((s, m) => s + m.indices.length, 0);
  const positions = new Float32Array(verts), normals = new Float32Array(verts), indices = new Uint32Array(tris);
  let v = 0, t = 0;
  for (const m of meshes) {
    positions.set(m.positions, v);
    normals.set(m.normals, v);
    for (let i = 0; i < m.indices.length; i += 1) indices[t + i] = m.indices[i]  + v / 3;
    v += m.positions.length;
    t += m.indices.length;
  }
  return { positions, normals, indices };
}

                              
                                                                   
                           
                                                                                                           
                         
 

/** The node's triangles, in the frame it is placed in. */
export function meshOf(node      , options              = {})           {
  const detail = Math.max(0, Math.min(MAX_DETAIL, Math.round(options.detail ?? 3)));
  const f = frameOf(node);
  if (isShape(node)) {
    // (A facetted shape keeps its own sides at every distance: its look is authored, not a level of detail.)
    const def = shape(node.shape), p = paramsOf(node);
    return place(node.facets ? facetMesh(def.mesh(p, { sides: node.facets.sides }), node.facets) : def.mesh(p, detail), f);
  }
  if (node.op === "union") {
    // (A plain union keeps each part's own triangles: exact, and far cheaper than meshing the field.)
    const inner              = options.cell === undefined ? { detail } : { detail, cell: options.cell / (node.scale ?? 1) };
    return place(mergeMeshes((node.parts                   ).map((p) => meshOf(p, inner))), f);
  }
  const b = boundsOf(node), size = Math.max(...b.max.map((v, i) => v - b.min[i] ));
  const cell = options.cell ?? size / (12 + detail * 10);
  return surfaceNets(sdfOf(node), b.min, b.max, cell);
}

/**
 * A shape's points at a number of sides (its own facets' by default), moves made, in its own frame: what a move
 * names by number. An editor or an agent picks the ones it wants by where they stand.
 */
export function facetPoints(node           , sides = node.facets?.sides ?? 8)       {
  return movedPoints(weld(shape(node.shape).mesh(paramsOf(node), { sides })), node.facets?.moves);
}

/**
 * The detail level for something `size` metres across drawn at `pixelsPerMetre`: a shape a few pixels wide gets 8
 * sides, one filling the screen 64.
 */
export function detailFor(size        , pixelsPerMetre        )         {
  const px = size * pixelsPerMetre;
  const steps = [8, 24, 64, 160, 400, 1000];
  const level = steps.findIndex((s) => px < s);
  return level < 0 ? MAX_DETAIL : level;
}

/** Meshes made once per node and level, then shared: ask for what's on screen and the level is picked for you. */
                             
                                             
                                                            
                                                             
                        
                
 

export function createShapeCache()             {
  const held = new Map                  ();
  const cache             = {
    mesh(node, detail) {
      const key = `${JSON.stringify(node)}#${String(detail)}`;
      let m = held.get(key);
      if (!m) {
        m = meshOf(node, { detail });
        held.set(key, m);
      }
      return m;
    },
    meshOnScreen(node, pixelsPerMetre) {
      const b = boundsOf(node);
      return cache.mesh(node, detailFor(Math.max(...b.max.map((v, i) => v - b.min[i] )), pixelsPerMetre));
    },
    get size() { return held.size; },
    clear() { held.clear(); },
  };
  return cache;
}
