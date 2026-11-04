// Generated from packages/shapes/src/catalog.ts by packages/shapes/tools/browser.mjs. Do not edit.
// The catalog: every primitive shape, once. A shape is its named parameters (with ranges, so an editor draws its
// controls), its bounds, a signed distance, triangles at any detail, and, where one fits exactly, the solid the bake
// mesh pass and physics take (box, wedge, capsule). Every shape sits in its own frame: centred on its bounds, y up,
// sizes in metres.

                                   
import * as sd from "./sdf.js";
                                                                
import { MeshBuilder, arc, extrude, line, parametric, revolve, roundedBox, sidesAt, sidesPart, sweep } from "./mesh.js";

                            
                       
                         
                       
                       
                           
                                                   
                         
                                         
 

                                                      
                                                   

/** A solid the bake mesh pass, physics and voxels take as they are. */
                   
                                                            
                                                                                    
                                                                                     

                           
                      
                         
                                                                  
                                                                                                              
                                                    
                                        
                                                                                                           
                                                     
                      
                                                          
                                            
                                       
 

const m = (key        , label        , def        , min = 0.001, max = 100)            => ({ key, label, min, max, default: def, unit: "m" });
const count = (key        , label        , def        , min        , max        )            => ({ key, label, min, max, default: def, step: 1, unit: "count" });
const ratio = (key        , label        , def        , min = 0, max = 1)            => ({ key, label, min, max, default: def, unit: "ratio" });
const P = (p        , k        )         => p[k] ;
const built = (fill                          )           => {
  const b = new MeshBuilder();
  fill(b);
  return b.done();
};
/** Moves every vertex from `from` on by dy. */
const lift = (b             , dy        , from = 0)       => {
  for (let k = from * 3 + 1; k < b.p.length; k += 3) b.p[k]  += dy;
};
/** Stands a mesh built as an xz polygon extruded along y on its side: the polygon in xy, the depth along z. */
const standUp = (b             )       => {
  for (const arr of [b.p, b.n]) {
    for (let k = 0; k < arr.length; k += 3) {
      const y = arr[k + 1] , z = arr[k + 2] ;
      arr[k + 1] = -z;
      arr[k + 2] = y;
    }
  }
};
/** The profile of a cone with round ends: a ball of r0 at y = -h/2, one of r1 at y = h/2, joined by their tangent. */
function roundConeProfile(r0        , r1        , h        , steps        )                 {
  const phi = Math.asin(Math.max(-1, Math.min(1, (r0 - r1) / Math.max(h, 1e-9))));
  const low = arc(0, -h / 2, r0, -Math.PI / 2, phi, steps);
  const high = arc(0, h / 2, r1, phi, Math.PI / 2, steps);
  return [...low, ...high.slice(1)];
}
/** An outline moved so its box is centred on the origin (an odd polygon's point and flat side reach differently). */
function centred(poly      )       {
  const xs = poly.map((q) => q[0]), ys = poly.map((q) => q[1]);
  const mx = (Math.min(...xs) + Math.max(...xs)) / 2, my = (Math.min(...ys) + Math.max(...ys)) / 2;
  return poly.map(([x, y]) => [x - mx, y - my]);
}
/** An outline's half extents as a shape's (x, half height, z), the outline lying in x and -z. */
const outlineHalf = (poly               , h        )     => [Math.max(...poly.map((q) => Math.abs(q[0]))), h, Math.max(...poly.map((q) => Math.abs(q[1])))];
const regular = (n        , r        , start = Math.PI / 2)       =>
  centred(Array.from({ length: n }, (_, k) => [r * Math.cos(start + (k * 2 * Math.PI) / n), r * Math.sin(start + (k * 2 * Math.PI) / n)]      ));
function starOutline(points        , outer        , inner        )       {
  return centred(Array.from({ length: points * 2 }, (_, k) => {
    const a = Math.PI / 2 + (k * Math.PI) / points, r = k % 2 === 0 ? outer : inner;
    return [r * Math.cos(a), r * Math.sin(a)]      ;
  }));
}
function gearOutline(teeth        , radius        , depth        )       {
  const out       = [], pitch = (2 * Math.PI) / teeth, root = radius - depth;
  const at = (a        , r        )     => [r * Math.cos(a), r * Math.sin(a)];
  for (let i = 0; i < teeth; i += 1) {
    const t = i * pitch;
    out.push(at(t - 0.3 * pitch, root), at(t - 0.15 * pitch, radius), at(t + 0.15 * pitch, radius), at(t + 0.3 * pitch, root), at(t + 0.5 * pitch, root));
  }
  return centred(out);
}
/** An arch's face: a wall with an opening that rises straight to its springing and closes in a half circle. */
function archOutline(w        , h        , opening        , crown        , steps        )       {
  const bottom = -h / 2, spring = Math.max(0, h - crown - opening / 2), half = opening / 2;
  const curve = Array.from({ length: steps + 1 }, (_, s) => {
    const a = Math.PI - (Math.PI * s) / steps;
    return [half * Math.cos(a), bottom + spring + half * Math.sin(a)]      ;
  });
  return [[-w / 2, bottom], [-half, bottom], ...curve, [half, bottom], [w / 2, bottom], [w / 2, h / 2], [-w / 2, h / 2]];
}
function archSdf(p        , x        , y        )         {
  const w = P(p, "width"), h = P(p, "height"), o = P(p, "opening"), bottom = -h / 2;
  const spring = Math.max(0, h - P(p, "crown") - o / 2);
  const outer = sd.sdPolygon(x, y, [[-w / 2, -h / 2], [w / 2, -h / 2], [w / 2, h / 2], [-w / 2, h / 2]]);
  const shaft = sd.sdPolygon(x, y, [[-o / 2, bottom - 1], [o / 2, bottom - 1], [o / 2, bottom + spring], [-o / 2, bottom + spring]]);
  const crownHole = Math.hypot(x, y - bottom - spring) - o / 2;
  return sd.cut(outer, Math.min(shaft, crownHole));
}
function superAt(p        ) {
  const rx = P(p, "rx"), ry = P(p, "ry"), rz = P(p, "rz"), e1 = P(p, "e1"), e2 = P(p, "e2");
  const sp = (v        , e        )         => Math.sign(v) * Math.abs(v) ** e;
  return (lat        , lon        ) => {
    const cl = Math.cos(lat), sl = Math.sin(lat), co = Math.cos(lon), so = Math.sin(lon);
    return {
      p: [rx * sp(cl, e1) * sp(co, e2), ry * sp(sl, e1), rz * sp(cl, e1) * sp(so, e2)],
      n: [sp(cl, 2 - e1) * sp(co, 2 - e2) / rx, sp(sl, 2 - e1) / ry, sp(cl, 2 - e1) * sp(so, 2 - e2) / rz],
    };
  };
}
function helixCurve(p        , sides        ) {
  const R = P(p, "radius"), pitch = P(p, "pitch"), turns = P(p, "turns");
  const n = Math.max(8, Math.ceil(sides * turns));
  return Array.from({ length: n + 1 }, (_, i) => {
    const t = -turns / 2 + (turns * i) / n, a = t * 2 * Math.PI, c = Math.cos(a), s = Math.sin(a);
    const T = [-2 * Math.PI * R * s, pitch, 2 * Math.PI * R * c], tl = Math.hypot(T[0] , T[1] , T[2] );
    const t3 = T.map((v) => v / tl), N = [c, 0, s];
    const B = [t3[1]  * N[2]  - t3[2]  * N[1] , t3[2]  * N[0]  - t3[0]  * N[2] , t3[0]  * N[1]  - t3[1]  * N[0] ];
    return { p: [R * c, t * pitch, R * s], u: N, v: B };
  });
}

export const SHAPES                      = [
  {
    id: "sphere", label: "Sphere", family: "round", distance: "exact", params: [m("radius", "Radius", 0.5)],
    half: (p) => [P(p, "radius"), P(p, "radius"), P(p, "radius")],
    sdf: (p, x, y, z) => sd.sdSphere(x, y, z, P(p, "radius")),
    mesh: (p, d) => built((b) => revolve(b, [arc(0, 0, P(p, "radius"), -Math.PI / 2, Math.PI / 2, sidesPart(d, 2))], sidesAt(d))),
    solids: (p) => [{ kind: "capsule", a: [0, 0, 0], b: [0, 0, 0], r: P(p, "radius") }],
  },
  {
    id: "ellipsoid", label: "Ellipsoid", family: "round", distance: "estimate",
    params: [m("rx", "Radius across", 0.5), m("ry", "Radius up", 0.35), m("rz", "Radius deep", 0.4)],
    half: (p) => [P(p, "rx"), P(p, "ry"), P(p, "rz")],
    sdf: (p, x, y, z) => sd.sdEllipsoid(x, y, z, P(p, "rx"), P(p, "ry"), P(p, "rz")),
    mesh: (p, d) => built((b) => {
      const rx = P(p, "rx"), ry = P(p, "ry"), rz = P(p, "rz");
      parametric(b, (lat, lon) => {
        const q = [rx * Math.cos(lat) * Math.cos(lon), ry * Math.sin(lat), rz * Math.cos(lat) * Math.sin(lon)];
        return { p: q, n: [q[0]  / (rx * rx), q[1]  / (ry * ry), q[2]  / (rz * rz)] };
      }, sidesPart(d, 2), sidesAt(d));
    }),
  },
  {
    id: "box", label: "Box", family: "box", distance: "exact", params: [m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1)],
    half: (p) => [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2],
    sdf: (p, x, y, z) => sd.sdBox(x, y, z, P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2),
    mesh: (p) => built((b) => roundedBox(b, P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2, 0, 1)),
    solids: (p) => [{ kind: "box", c: [0, 0, 0], h: [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2] }],
  },
  {
    id: "rounded-box", label: "Rounded box", family: "box", distance: "exact",
    params: [m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1), m("round", "Rounding", 0.1, 0)],
    fix: (p) => { p.round = Math.min(p.round , p.width  / 2, p.height  / 2, p.depth  / 2); },
    half: (p) => [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2],
    sdf: (p, x, y, z) => sd.sdBox(x, y, z, P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2, P(p, "round")),
    mesh: (p, d) => built((b) => roundedBox(b, P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2, P(p, "round"), sidesPart(d, 4) + 1)),
  },
  {
    id: "cylinder", label: "Cylinder", family: "round", distance: "exact", params: [m("radius", "Radius", 0.5), m("height", "Height", 1)],
    half: (p) => [P(p, "radius"), P(p, "height") / 2, P(p, "radius")],
    sdf: (p, x, y, z) => sd.extrusion(Math.hypot(x, z) - P(p, "radius"), y, P(p, "height") / 2),
    mesh: (p, d) => built((b) => {
      const r = P(p, "radius"), h = P(p, "height") / 2;
      revolve(b, [line([0, -h], [r, -h]), line([r, -h], [r, h]), line([r, h], [0, h])], sidesAt(d));
    }),
  },
  {
    id: "cone", label: "Cone", family: "round", distance: "exact", params: [m("radius", "Radius", 0.5), m("height", "Height", 1)],
    half: (p) => [P(p, "radius"), P(p, "height") / 2, P(p, "radius")],
    sdf: (p, x, y, z) => sd.sdFrustum(x, y, z, P(p, "height") / 2, P(p, "radius"), 0),
    mesh: (p, d) => built((b) => {
      const r = P(p, "radius"), h = P(p, "height") / 2;
      revolve(b, [line([0, -h], [r, -h]), line([r, -h], [0, h], sidesPart(d, 8))], sidesAt(d));
    }),
  },
  {
    id: "frustum", label: "Frustum", family: "round", distance: "exact",
    params: [m("bottom", "Bottom radius", 0.5, 0), m("top", "Top radius", 0.25, 0), m("height", "Height", 1)],
    half: (p) => [Math.max(P(p, "bottom"), P(p, "top")), P(p, "height") / 2, Math.max(P(p, "bottom"), P(p, "top"))],
    sdf: (p, x, y, z) => sd.sdFrustum(x, y, z, P(p, "height") / 2, P(p, "bottom"), P(p, "top")),
    mesh: (p, d) => built((b) => {
      const r0 = P(p, "bottom"), r1 = P(p, "top"), h = P(p, "height") / 2;
      revolve(b, [line([0, -h], [r0, -h]), line([r0, -h], [r1, h]), line([r1, h], [0, h])], sidesAt(d));
    }),
  },
  {
    id: "round-cone", label: "Round cone", family: "round", distance: "exact",
    params: [m("bottom", "Bottom radius", 0.4), m("top", "Top radius", 0.2), m("length", "Length between ends", 1)],
    fix: (p) => { p.length = Math.max(p.length , Math.abs(p.bottom  - p.top ) + 1e-3); },
    half: (p) => {
      const r = Math.max(P(p, "bottom"), P(p, "top"));
      return [r, (P(p, "length") + P(p, "bottom") + P(p, "top")) / 2, r];
    },
    sdf: (p, x, y, z) => sd.sdRoundCone(x, y + (P(p, "top") - P(p, "bottom")) / 2, z, P(p, "bottom"), P(p, "top"), P(p, "length")),
    mesh: (p, d) => built((b) => {
      revolve(b, [roundConeProfile(P(p, "bottom"), P(p, "top"), P(p, "length"), sidesPart(d, 4))], sidesAt(d));
      lift(b, -(P(p, "top") - P(p, "bottom")) / 2);
    }),
  },
  {
    id: "capsule", label: "Capsule", family: "round", distance: "exact", params: [m("radius", "Radius", 0.25), m("length", "Straight length", 0.5, 0)],
    half: (p) => [P(p, "radius"), P(p, "length") / 2 + P(p, "radius"), P(p, "radius")],
    sdf: (p, x, y, z) => sd.sdCapsule(x, y, z, P(p, "radius"), P(p, "length") / 2),
    mesh: (p, d) => built((b) => {
      const r = P(p, "radius"), h = P(p, "length") / 2, q = sidesPart(d, 4);
      revolve(b, [[...arc(0, -h, r, -Math.PI / 2, 0, q), ...arc(0, h, r, 0, Math.PI / 2, q)]], sidesAt(d));
    }),
    solids: (p) => [{ kind: "capsule", a: [0, -P(p, "length") / 2, 0], b: [0, P(p, "length") / 2, 0], r: P(p, "radius") }],
  },
  {
    id: "dome", label: "Dome", family: "round", distance: "exact", params: [m("radius", "Radius", 0.5)],
    half: (p) => [P(p, "radius"), P(p, "radius") / 2, P(p, "radius")],
    sdf: (p, x, y, z) => {
      const r = P(p, "radius"), yy = y + r / 2;
      // (A half ball: outside its base disc the distance is to the disc's rim, not the plane.)
      if (yy >= 0) return Math.max(sd.sdSphere(x, yy, z, r), -yy);
      const q = Math.hypot(x, z);
      return q <= r ? -yy : Math.hypot(q - r, yy);
    },
    mesh: (p, d) => built((b) => {
      const r = P(p, "radius");
      revolve(b, [line([0, -r / 2], [r, -r / 2]), arc(0, -r / 2, r, 0, Math.PI / 2, sidesPart(d, 4))], sidesAt(d));
    }),
  },
  {
    id: "torus", label: "Torus", family: "ring", distance: "exact", params: [m("radius", "Ring radius", 0.4), m("tube", "Tube radius", 0.12)],
    fix: (p) => { p.tube = Math.min(p.tube , p.radius  * 0.999); },
    half: (p) => [P(p, "radius") + P(p, "tube"), P(p, "tube"), P(p, "radius") + P(p, "tube")],
    sdf: (p, x, y, z) => sd.sdTorus(x, y, z, P(p, "radius"), P(p, "tube")),
    mesh: (p, d) => built((b) => revolve(b, [arc(P(p, "radius"), 0, P(p, "tube"), -Math.PI / 2, (3 * Math.PI) / 2, sidesPart(d, 2))], sidesAt(d))),
  },
  {
    id: "tube", label: "Tube", family: "ring", distance: "exact", params: [m("radius", "Radius", 0.5), m("wall", "Wall", 0.1), m("height", "Height", 1)],
    fix: (p) => { p.wall = Math.min(p.wall , p.radius  * 0.999); },
    half: (p) => [P(p, "radius"), P(p, "height") / 2, P(p, "radius")],
    sdf: (p, x, y, z) => sd.extrusion(Math.abs(Math.hypot(x, z) - (P(p, "radius") - P(p, "wall") / 2)) - P(p, "wall") / 2, y, P(p, "height") / 2),
    mesh: (p, d) => built((b) => {
      const r = P(p, "radius"), ri = r - P(p, "wall"), h = P(p, "height") / 2;
      revolve(b, [line([ri, -h], [r, -h]), line([r, -h], [r, h]), line([r, h], [ri, h]), line([ri, h], [ri, -h])], sidesAt(d));
    }),
  },
  {
    id: "pyramid", label: "Pyramid", family: "prism", distance: "bound", params: [m("width", "Width", 1), m("depth", "Depth", 1), m("height", "Height", 1)],
    half: (p) => [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2],
    sdf: (p, x, y, z) => {
      const w = P(p, "width") / 2, d = P(p, "depth") / 2, h = P(p, "height");
      const lx = Math.hypot(h, w), lz = Math.hypot(h, d), yy = y + h / 2;
      return Math.max(-yy, (h * Math.abs(x) + w * yy - w * h) / lx, (h * Math.abs(z) + d * yy - d * h) / lz);
    },
    mesh: (p) => built((b) => {
      const w = P(p, "width") / 2, d = P(p, "depth") / 2;
      extrude(b, [[-w, -d], [w, -d], [w, d], [-w, d]], P(p, "height") / 2, 0);
    }),
  },
  {
    id: "wedge", label: "Wedge", family: "box", distance: "exact",
    params: [m("width", "Width", 1), m("height", "Height", 1), m("depth", "Depth", 1), ratio("low", "Low side (share of height)", 0)],
    half: (p) => [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2],
    sdf: (p, x, y, z) => {
      const w = P(p, "width") / 2, h = P(p, "height") / 2;
      return sd.extrusion(sd.sdPolygon(x, y, [[-w, -h], [w, -h], [w, -h + 2 * h * P(p, "low")], [-w, h]]), z, P(p, "depth") / 2);
    },
    mesh: (p) => built((b) => {
      const w = P(p, "width") / 2, h = P(p, "height") / 2;
      const low = -h + 2 * h * P(p, "low"), poly       = P(p, "low") > 1e-6 ? [[-w, -h], [w, -h], [w, low], [-w, h]] : [[-w, -h], [w, -h], [-w, h]];
      extrude(b, poly, P(p, "depth") / 2);
      standUp(b);
    }),
    solids: (p) => [{ kind: "wedge", c: [0, 0, 0], h: [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2], low: P(p, "low") }],
  },
  {
    id: "prism", label: "Prism", family: "prism", distance: "exact", params: [count("sides", "Sides", 6, 3, 16), m("radius", "Radius", 0.5), m("height", "Height", 1)],
    half: (p) => outlineHalf(regular(P(p, "sides"), P(p, "radius")), P(p, "height") / 2),
    sdf: (p, x, y, z) => sd.extrusion(sd.sdPolygon(x, -z, regular(P(p, "sides"), P(p, "radius"))), y, P(p, "height") / 2),
    mesh: (p) => built((b) => extrude(b, regular(P(p, "sides"), P(p, "radius")), P(p, "height") / 2)),
  },
  {
    id: "star", label: "Star", family: "prism", distance: "exact",
    params: [count("points", "Points", 5, 3, 16), m("outer", "Outer radius", 0.5), m("inner", "Inner radius", 0.22), m("height", "Thickness", 0.2)],
    fix: (p) => { p.inner = Math.min(p.inner , p.outer  * 0.99); },
    half: (p) => outlineHalf(starOutline(P(p, "points"), P(p, "outer"), P(p, "inner")), P(p, "height") / 2),
    sdf: (p, x, y, z) => sd.extrusion(sd.sdPolygon(x, -z, starOutline(P(p, "points"), P(p, "outer"), P(p, "inner"))), y, P(p, "height") / 2),
    mesh: (p) => built((b) => extrude(b, starOutline(P(p, "points"), P(p, "outer"), P(p, "inner")), P(p, "height") / 2)),
  },
  {
    id: "gear", label: "Gear", family: "prism", distance: "exact",
    params: [count("teeth", "Teeth", 12, 4, 64), m("radius", "Tip radius", 0.5), m("tooth", "Tooth depth", 0.08), m("height", "Thickness", 0.2)],
    fix: (p) => { p.tooth = Math.min(p.tooth , p.radius  * 0.5); },
    half: (p) => outlineHalf(gearOutline(P(p, "teeth"), P(p, "radius"), P(p, "tooth")), P(p, "height") / 2),
    sdf: (p, x, y, z) => sd.extrusion(sd.sdPolygon(x, -z, gearOutline(P(p, "teeth"), P(p, "radius"), P(p, "tooth"))), y, P(p, "height") / 2),
    mesh: (p) => built((b) => extrude(b, gearOutline(P(p, "teeth"), P(p, "radius"), P(p, "tooth")), P(p, "height") / 2)),
  },
  {
    id: "arch", label: "Arch", family: "special", distance: "bound",
    params: [m("width", "Width", 1.2), m("height", "Height", 1.5), m("depth", "Depth", 0.3), m("opening", "Opening", 0.7), m("crown", "Crown", 0.15)],
    fix: (p) => {
      p.opening = Math.min(p.opening , p.width  * 0.95);
      p.crown = Math.min(p.crown , p.height  - p.opening  / 2);
    },
    half: (p) => [P(p, "width") / 2, P(p, "height") / 2, P(p, "depth") / 2],
    sdf: (p, x, y, z) => sd.extrusion(archSdf(p, x, y), z, P(p, "depth") / 2),
    mesh: (p, d) => built((b) => {
      extrude(b, archOutline(P(p, "width"), P(p, "height"), P(p, "opening"), P(p, "crown"), sidesPart(d, 2)), P(p, "depth") / 2);
      standUp(b);
    }),
  },
  {
    id: "helix", label: "Helix", family: "special", distance: "estimate",
    params: [m("radius", "Coil radius", 0.4), m("tube", "Wire radius", 0.05), m("pitch", "Rise per turn", 0.3), m("turns", "Turns", 3, 0.25, 64)],
    fix: (p) => { p.tube = Math.min(p.tube , p.radius  * 0.999, p.pitch  * 0.499); },
    half: (p) => [P(p, "radius") + P(p, "tube"), (P(p, "turns") * P(p, "pitch")) / 2 + P(p, "tube"), P(p, "radius") + P(p, "tube")],
    sdf: (p, x, y, z) => sd.sdHelix(x, y, z, P(p, "radius"), P(p, "tube"), P(p, "pitch"), P(p, "turns")),
    mesh: (p, d) => built((b) => sweep(b, helixCurve(p, sidesAt(d)), P(p, "tube"), Math.max(6, sidesPart(d, 2)))),
  },
  {
    id: "superquadric", label: "Superquadric", family: "round", distance: "estimate",
    params: [m("rx", "Radius across", 0.5), m("ry", "Radius up", 0.5), m("rz", "Radius deep", 0.5), ratio("e1", "Squareness top to bottom", 0.4, 0.1, 2), ratio("e2", "Squareness around", 0.4, 0.1, 2)],
    half: (p) => [P(p, "rx"), P(p, "ry"), P(p, "rz")],
    sdf: (p, x, y, z) => sd.sdSuperquadric(x, y, z, P(p, "rx"), P(p, "ry"), P(p, "rz"), P(p, "e1"), P(p, "e2")),
    mesh: (p, d) => built((b) => parametric(b, superAt(p), sidesAt(d), sidesAt(d) * 2)),
  },
];

                                                    
const BY_ID = new Map(SHAPES.map((s) => [s.id, s]));

/** A shape by id, or throws naming the ones there are. */
export function shape(id        )           {
  const def = BY_ID.get(id);
  if (!def) throw new RangeError(`Unknown shape "${id}"; the shapes are ${SHAPES.map((s) => s.id).join(", ")}`);
  return def;
}

/** A shape's parameters from untrusted input: each one bounded, counts whole, the rest its default, then tied together. */
export function shapeParams(id        , input                                    = {})         {
  const def = shape(id), out                         = {};
  for (const spec of def.params) {
    const v = input[spec.key];
    let n = typeof v === "number" && Number.isFinite(v) ? Math.min(spec.max, Math.max(spec.min, v)) : spec.default;
    if (spec.step) n = Math.round(n / spec.step) * spec.step;
    out[spec.key] = n;
  }
  def.fix?.(out);
  return Object.freeze(out);
}

/** Every shape's id, label, family, distance quality and parameters, as plain data for an editor or a schema. */
export function shapeSchema()                                                                                                                                                        {
  return SHAPES.map(({ id, label, family, distance, params }) => ({ id, label, family, distance, params }));
}
