// packages/lit's core and geometry: what native/keel/test/vectors/lit_geo_ops.cpp is held to. A sweep draws inputs, runs the code and
// digests every number it gives; the two files carry the same list.

import { Vector2, Vector3, Matrix3, Matrix4, Quaternion, reseed } from "./lit-ops.ts";
import { Attribute, InstanceAttribute } from "../../packages/lit/src/core/Attribute.ts";
import { Emitter } from "../../packages/lit/src/core/Emitter.ts";
import { Geometry } from "../../packages/lit/src/core/Geometry.ts";
import { Layers } from "../../packages/lit/src/core/Layers.ts";
import { Node } from "../../packages/lit/src/core/Node.ts";
import { R180 } from "../../packages/lit/src/constants.ts";
import { generateUUID, Box3 } from "./lit-ops.ts";
import * as G from "../../packages/lit/src/geometry/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { s, sOf, u, uOf, type Op } from "./tokens.ts";

type R = () => number;
let OUT: number[] = [];
const put = (...v: number[]): void => { for (const x of v) OUT.push(x !== x ? Number.NaN : x); };
const PS = (t: string): void => { for (let i = 0; i < t.length; i += 1) put(t.charCodeAt(i)); };
const P2 = (v: { x: number; y: number }): void => put(v.x, v.y);
const P3 = (v: { x: number; y: number; z: number }): void => put(v.x, v.y, v.z);
const PM4 = (m: Matrix4): void => put(...m.elements);
const PBX = (b: Box3): void => { P3(b.min); P3(b.max); };
const PA = (a: Attribute): void => { put(a.itemSize, a.count, a.normalized ? 1 : 0, a.version); for (let i = 0; i < a.array.length; i += 1) put(a.array[i]!); };
const PG = (g: Geometry): void => {
  PS(g.type);
  if (g.index) { put(1); PA(g.index); } else put(0);
  for (const name of Object.keys(g.attributes)) { PS(name); PA(g.attributes[name]!); }
  for (const a of g.groups) put(a.start, a.count, a.materialIndex ?? 0);
  put(g.drawRange.start, g.drawRange.count);
  if (g.boundingBox) PBX(g.boundingBox);
  if (g.boundingSphere) { P3(g.boundingSphere.center); put(g.boundingSphere.radius); }
  const p = (g as { parameters?: Record<string, unknown> }).parameters;
  if (p) for (const k of Object.keys(p)) { const v = p[k]; if (typeof v === "number" || typeof v === "boolean") { PS(k); put(Number(v)); } }
};
const sc = (r: R): number => (r() - 0.5) * 8;
const seg = (r: R, n: number): number => 1 + Math.floor(r() * n);
const v2 = (r: R): Vector2 => { const x = sc(r), y = sc(r); return new Vector2(x, y); };
const v3 = (r: R): Vector3 => { const x = sc(r), y = sc(r), z = sc(r); return new Vector3(x, y, z); };
const qu = (r: R): Quaternion => { const x = sc(r), y = sc(r), z = sc(r), w = sc(r); return new Quaternion(x, y, z, w).normalize(); };
const m4 = (r: R): Matrix4 => { const p = v3(r), q = qu(r), o = v3(r); return new Matrix4().compose(p, q, o); };

const ARRAYS = [Float32Array, Uint32Array, Uint16Array, Uint8Array, Int32Array, Int16Array, Int8Array] as const;

function curve2(r: R): G.Curve<Vector2> {
  const k = Math.floor(r() * 7);
  const a = v2(r), b = v2(r), c = v2(r), e = v2(r);
  switch (k) {
    case 0: return new G.LineCurve(a, b);
    case 1: return new G.QuadraticBezierCurve(a, b, c);
    case 2: return new G.CubicBezierCurve(a, b, c, e);
    case 3: return new G.SplineCurve([a, b, c, e]);
    case 4: { const s0 = sc(r), s1 = sc(r); return new G.EllipseCurve(a.x, a.y, b.x, b.y, s0, s1, r() < 0.5, sc(r)); }
    case 5: { const s0 = sc(r), s1 = sc(r); return new G.ArcCurve(a.x, a.y, b.x, s0, s1, r() < 0.5); }
    default: return new G.Path([a, b, c, e]);
  }
}
function curve3(r: R): G.Curve<Vector3> {
  const k = Math.floor(r() * 6);
  const a = v3(r), b = v3(r), c = v3(r), e = v3(r);
  switch (k) {
    case 0: return new G.LineCurve3(a, b);
    case 1: return new G.QuadraticBezierCurve3(a, b, c);
    case 2: return new G.CubicBezierCurve3(a, b, c, e);
    case 3: return new G.CatmullRomCurve3([a, b, c, e], r() < 0.5, "centripetal");
    case 4: return new G.CatmullRomCurve3([a, b, c, e], r() < 0.5, "chordal");
    default: { const t = r(); return new G.CatmullRomCurve3([a, b, c, e], r() < 0.5, "catmullrom", t); }
  }
}
function sweepCurve<V extends Vector2 | Vector3>(c: G.Curve<V>, r: R, PV: (v: V) => void): void {
  const t = r(), w = r(), n = seg(r, 8);
  PV(c.getPoint(t)); PV(c.getPointAt(w));
  put(c.getLength());
  put(c.getUtoTmapping(t)); put(c.getUtoTmapping(0, w));
  PV(c.getTangent(t)); PV(c.getTangentAt(w));
  for (const p of c.getPoints(n)) PV(p);
  for (const p of c.getSpacedPoints(n)) PV(p);
  for (const l of c.getLengths(n * 3)) put(l);
  c.updateArcLengths();
  const k = c.clone();
  PV(k.getPoint(t));
  put(k.arcLengthDivisions);
}
function shapeOf(r: R): G.Shape {
  const o = new G.Shape();
  const x = 2 + r(), y = 2 + r(), q = r(), w = r();
  o.moveTo(-x, -y);
  o.lineTo(x, -y);
  o.quadraticCurveTo(x + q, 0, x, y);
  o.bezierCurveTo(x / 2, y + w, -x / 2, y + q, -x, y);
  o.splineThru([new Vector2(-x - q, y / 2), new Vector2(-x - w, -y / 2), new Vector2(-x, -y)]);
  o.autoClose = r() < 0.5;
  if (r() < 0.7) {
    const h = new G.Path();
    h.absellipse(-0.5, 0, 0.5 * q + 0.25, 0.5 * w + 0.25, 0, Math.PI * 2, r() < 0.5, 0);
    o.holes.push(h);
  }
  if (r() < 0.5) {
    const h = new G.Path();
    h.moveTo(0.5, 0.5);
    h.lineTo(1.25, 0.5);
    h.absarc(1, 1, 0.25, 0, Math.PI, false);
    h.lineTo(0.5, 0.5);
    o.holes.push(h);
  }
  return o;
}
function polygon(r: R, n: number, holes: number): { data: number[]; hole: number[] } {
  const data: number[] = [], hole: number[] = [];
  for (let i = 0; i < n; i += 1) {
    const a = i / n * Math.PI * 2, b = 4 + r() * 3;
    data.push(Math.fround(b * Math.cos(a)), Math.fround(b * Math.sin(a)));
  }
  for (let h = 0; h < holes; h += 1) {
    hole.push(data.length / 2);
    const cx = (h - holes / 2) * 1.5, cy = r() - 0.5, m = 3 + Math.floor(r() * 6);
    for (let i = 0; i < m; i += 1) {
      const a = i / m * Math.PI * 2, b = 0.25 + r() * 0.25;
      data.push(cx + b * Math.cos(a), cy + b * Math.sin(a));
    }
  }
  return { data, hole };
}

const SWEEPS: Record<string, (r: R) => void> = {
  "lit.core.attribute": (r) => {
    const K = Math.floor(r() * ARRAYS.length), item = seg(r, 4), n = seg(r, 6), norm = K !== 0 && r() < 0.5;
    const list: number[] = [];
    for (let i = 0; i < n * item; i += 1) list.push(Math.floor(r() * 512) - 256 + r());
    const a = new Attribute(new ARRAYS[K]!(list), item, norm);
    PA(a);
    const i = Math.floor(r() * n);
    const x = r(), y = r(), z = r(), w = r();
    put(a.getX(i));
    a.setX(i, x); put(a.getX(i));
    if (item > 1) { a.setXY(i, x, y); put(a.getX(i), a.getY(i)); }
    if (item > 2) { a.setXYZ(i, x, y, z); put(a.getZ(i)); }
    if (item > 3) { a.setXYZW(i, x, y, z, w); put(a.getW(i)); }
    a.copyAt(0, a, i);
    PA(a);
    PA(a.clone());
    const f: number[] = [];
    for (let j = 0; j < 12; j += 1) f.push(sc(r));
    const b = new Attribute(new Float32Array(f), 3);
    const m = m4(r), k = new Matrix3().setFromMatrix4(m);
    b.applyMatrix4(m); PA(b);
    b.applyMatrix3(k); PA(b);
    b.applyNormalMatrix(k); PA(b);
    b.transformDirection(m); PA(b);
    const c = new InstanceAttribute(new Float32Array(f), 2, false, 3);
    const e = c.clone();
    PA(e); put(e.meshPerAttribute);
  },
  "lit.core.layers": (r) => {
    const a = new Layers(), b = new Layers();
    for (let i = 0; i < 6; i += 1) {
      const n = Math.floor(r() * 32), c = Math.floor(r() * 7);
      if (c === 0) a.set(n); else if (c === 1) a.enable(n); else if (c === 2) a.toggle(n); else if (c === 3) a.disable(n); else if (c === 4) b.enable(n); else if (c === 5) a.enableAll(); else b.disableAll();
      put(a.mask, b.mask, a.test(b) ? 1 : 0, a.isEnabled(n) ? 1 : 0);
    }
  },
  "lit.core.emitter": (r) => {
    const e = new Emitter();
    const f = (): void => { put(1); }, g = (): void => { put(2); e.removeEventListener("a", g); };
    if (r() < 0.5) { e.addEventListener("a", f); e.addEventListener("a", f); }
    e.addEventListener("a", g);
    put(e.hasEventListener("a", f) ? 1 : 0, e.hasEventListener("b", f) ? 1 : 0);
    e.dispatchEvent({ type: "a" }); e.dispatchEvent({ type: "a" }); e.dispatchEvent({ type: "b" });
  },
  "lit.core.geometry": (r) => {
    const a = sc(r), b = sc(r), c = sc(r), q = qu(r), v = v3(r), m = m4(r);
    const g = G.box(1 + r(), 1 + r(), 1 + r(), seg(r, 3), seg(r, 3), seg(r, 3));
    g.computeBoundingBox(); PBX(g.boundingBox!);
    g.computeBoundingSphere(); P3(g.boundingSphere!.center); put(g.boundingSphere!.radius);
    g.rotateX(a); g.rotateY(b); g.rotateZ(c); PG(g);
    g.translate(a, b, c); g.scale(1 + r(), 1 + r(), 1 + r()); PG(g);
    g.applyQuaternion(q); g.lookAt(v); PG(g);
    g.applyMatrix4(m); g.center(); PG(g);
    g.computeVertexNormals(); PG(g);
    PG(g.toNonIndexed());
    const k = g.clone(); PG(k);
    k.setDrawRange(1, 6); k.clearGroups(); k.addGroup(0, 3, 2); PG(k);
    k.deleteAttribute("uv"); put(k.hasAttribute("uv") ? 1 : 0);
    const p = new Geometry().setFromPoints([v, v3(r), v3(r)]); PG(p);
    p.setFromPoints([v3(r), new Vector3(sc(r), sc(r), 0)]); PG(p);
    p.computeBoundingBox(); PBX(p.boundingBox!);
    const big: number[] = [0, 1, 70000]; const h = new Geometry().setIndex(big); PA(h.index!); put(h.index!.array instanceof Uint32Array ? 1 : 0);
    const morph = G.plane(); morph.morphAttributes.position = [new Attribute(new Float32Array([1, 2, 3, 4, 5, 6, 7, 8, 9, -1, -2, -3]), 3)];
    morph.morphTargetsRelative = r() < 0.5; morph.computeBoundingBox(); morph.computeBoundingSphere(); PBX(morph.boundingBox!); put(morph.boundingSphere!.radius);
  },
  "lit.core.node": (r) => {
    const a = new Node(), b = new Node(), c = new Node();
    a.name = "a"; b.name = "b"; c.name = "c";
    const log = (t: string): void => PS(t);
    a.addEventListener("childadded", () => log("ca"));
    a.addEventListener("childremoved", () => log("cr"));
    b.addEventListener("added", () => log("ad"));
    b.addEventListener("removed", () => log("rm"));
    for (const n of [a, b, c]) { n.position.copy(v3(r)); n.quaternion.copy(qu(r)); n.scale.set(1 + r(), 1 + r(), 1 + r()); }
    a.add(b); b.add(c);
    a.updateMatrixWorld(true);
    PM4(c.matrixWorld);
    const p = v3(r), t = new Vector3(), w = new Quaternion();
    P3(c.localToWorld(p.clone())); P3(c.worldToLocal(p.clone()));
    P3(c.getWorldPosition(t)); P3(c.getWorldScale(t)); P3(c.getWorldDirection(t));
    const q = c.getWorldQuaternion(w); put(q.x, q.y, q.z, q.w);
    c.lookAt(p); put(c.quaternion.x, c.quaternion.y, c.quaternion.z, c.quaternion.w); put(c.rotation.x, c.rotation.y, c.rotation.z);
    c.rotateX(sc(r)); c.rotateY(sc(r)); c.rotateZ(sc(r)); c.rotateOnWorldAxis(new Vector3(0, 1, 0), sc(r));
    c.translateX(sc(r)); c.translateY(sc(r)); c.translateZ(sc(r));
    c.setRotationFromAxisAngle(new Vector3(1, 0, 0), sc(r)); put(c.rotation.x, c.rotation.y, c.rotation.z);
    c.applyQuaternion(qu(r)); c.applyMatrix4(m4(r)); P3(c.position); P3(c.scale);
    a.attach(c); P3(c.position); put(a.children.length, b.children.length);
    a.traverse((n) => PS(n.name)); a.traverseVisible((n) => PS(n.name)); c.traverseAncestors((n) => PS(n.name));
    PS(a.getObjectByName("c")!.name); put(a.getObjectByName("z") === undefined ? 1 : 0);
    const k = a.clone(); put(k.children.length); PM4(k.matrix); P3(k.children[0]!.position);
    a.remove(b); b.removeFromParent(); a.clear(); put(a.children.length, c.parent === null ? 1 : 0);
    const l = new Layers(); l.set(3); put(l.mask);
  },
  "lit.core.bounds": (r) => {
    const a = new Node(), m = v3(r); a.position.copy(m); a.quaternion.copy(qu(r));
    const g = G.sphere(1 + r(), 8, 6);
    const n = new (class extends Node { geometry = g; isMesh = false; })();
    n.position.copy(v3(r)); a.add(n);
    a.updateMatrixWorld(true);
    const b = new Box3();
    PBX(b.setFromObject(a)); PBX(b.setFromObject(a, true));
  },
  "lit.geometry.curves2": (r) => { sweepCurve(curve2(r), r, P2); },
  "lit.geometry.curves3": (r) => {
    const c = curve3(r), n = seg(r, 10), closed = r() < 0.5;
    sweepCurve(c, r, P3);
    const f = c.computeFrenetFrames(n, closed);
    for (const list of [f.tangents, f.normals, f.binormals]) for (const v of list) P3(v);
  },
  "lit.geometry.paths": (r) => {
    const o = shapeOf(r), n = seg(r, 12);
    put(o.getLength());
    for (const v of o.getPoints(n)) P2(v);
    for (const v of o.getSpacedPoints(n)) P2(v);
    for (const v of o.getPoints()) P2(v);
    P2(o.getPoint(r() * 0.999));
    const e = o.extractPoints(n);
    for (const v of e.shape) P2(v);
    for (const h of e.holes) for (const v of h) P2(v);
    const k = o.clone(); put(k.curves.length, k.holes.length, k.autoClose ? 1 : 0); P2(k.currentPoint);
    const c = new G.CurvePath<Vector3>();
    c.add(new G.LineCurve3(v3(r), v3(r))); c.add(new G.QuadraticBezierCurve3(v3(r), v3(r), v3(r)));
    c.closePath(); put(c.curves.length, c.getLength()); P3(c.getPointAt(r() * 0.99));
    for (const l of c.getCurveLengths()) put(l);
    const p = new G.Path(); p.moveTo(sc(r), sc(r)); p.arc(sc(r), sc(r), 1 + r(), 0, 2, true); p.ellipse(sc(r), sc(r), 1 + r(), 1 + r(), 1, 3, false, sc(r));
    for (const v of p.getPoints(n)) P2(v);
    put(G.interpolations.CatmullRom(r(), sc(r), sc(r), sc(r), sc(r)));
  },
  "lit.geometry.earcut": (r) => {
    const n = 3 + Math.floor(r() * 120), holes = Math.floor(r() * 4);
    const { data, hole } = polygon(r, n, holes);
    const t = G.earcut(data, hole);
    put(t.length, ...t);
    put(G.earcutDeviation(data, hole, 2, t));
    const c: Vector2[] = [];
    for (let i = 0; i < hole[0]! * 2 && hole.length; i += 2) c.push(new Vector2(data[i]!, data[i + 1]!));
    if (c.length) { put(G.shapeUtils.area(c), G.shapeUtils.isClockWise(c) ? 1 : 0); }
  },
  "lit.geometry.primitives": (r) => {
    const a = 0.5 + r(), b = 0.5 + r(), c = 0.5 + r(), n = seg(r, 8), m = seg(r, 8), s0 = sc(r), s1 = 1 + r() * 5, open = r() < 0.3;
    PG(G.box(a, b, c, n, m, n));
    PG(G.cylinder(a, b, c, 2 + n, m, open, s0, s1));
    PG(G.cone(a, b, 2 + n, m, open, s0, s1));
    PG(G.sphere(a, 2 + n, 1 + m, s0, s1, r(), r() * 3));
    PG(G.sphere(a));
    PG(G.plane(a, b, n + 0.5, m));
    PG(G.ring(a, a + b, 2 + n, m, s0, s1));
    PG(G.torus(a, b, 2 + n, 2 + m, s1));
  },
  "lit.geometry.polyhedra": (r) => {
    const a = 0.5 + r(), d = Math.floor(r() * 3);
    PG(G.icosahedron(a, d)); PG(G.octahedron(a, d)); PG(G.dodecahedron(a, d)); PG(G.tetrahedron(a, d));
  },
  "lit.geometry.sweeps": (r) => {
    const n = 2 + seg(r, 10), m = 2 + seg(r, 6), a = 0.1 + r(), closed = r() < 0.5, s0 = sc(r), s1 = r() * 8;
    const t = G.tube(curve3(r), n, a, m, closed);
    PG(t);
    for (const l of [t.tangents, t.normals, t.binormals]) for (const v of l) P3(v);
    PG(G.tube(undefined, 8));
    const pts: Vector2[] = [];
    for (let i = 0; i < m; i += 1) pts.push(new Vector2(0.25 + r(), i * 0.25));
    PG(G.lathe(pts, n, s0, s1));
    PG(G.lathe());
  },
  "lit.geometry.shapes": (r) => {
    const o = shapeOf(r), k = shapeOf(r), n = seg(r, 8);
    PG(G.shape(o, n));
    PG(G.shape([o, k], n));
    const bevel = r() < 0.6, depth = 0.5 + r(), steps = seg(r, 3), bs = seg(r, 3);
    PG(G.extrude(o, { curveSegments: n, steps, depth, bevelEnabled: bevel, bevelThickness: 0.2 * r(), bevelSize: 0.1 * r(), bevelOffset: 0.05 * r(), bevelSegments: bs }));
    PG(G.extrude([o, k], { curveSegments: 2, depth, bevelEnabled: false }));
    PG(G.extrude(o, { curveSegments: 2, steps: 2 + steps, extrudePath: curve3(r) }));
    PG(G.extrude()); PG(G.shape());
  },
};

const PARTS: Record<string, string[]> = { box: ["px", "nx", "py", "ny", "pz", "nz"], cylinder: ["side", "top", "bottom"], cone: ["side", "top", "bottom"], extrude: ["caps", "walls"] };

export const LIT_GEO_OPS: Record<string, Op> = {
  ...Object.fromEntries(Object.entries(SWEEPS).map(([name, fn]) => [name, ([seed, count]) => {
    const r = drawer(uOf(seed!));
    OUT = [];
    reseed(uOf(seed!));
    for (let i = 0; i < uOf(count!); i += 1) fn(r);
    return [sha(new Float64Array(OUT))];
  }] as [string, Op])),
  "lit.core.r180": ([table, name]) => [u((R180 as Record<string, Record<string, number>>)[sOf(table!)]![sOf(name!)]!)],
  "lit.core.uuid": ([seed]) => { reseed(uOf(seed!)); new Node(); new Geometry(); return [s(generateUUID())]; },
  // A part read from the whole: what geometry_part gives alone, and what the mesh draws for that part id.
  "lit.geometry.part": ([kind, seed, name]) => {
    const r = drawer(uOf(seed!));
    const a = 0.5 + r(), b = 0.5 + r(), c = 0.5 + r(), n = seg(r, 3), m = seg(r, 3);
    const g = sOf(kind!) === "box" ? G.box(a, b, c, n, m, n) : sOf(kind!) === "cylinder" ? G.cylinder(a, b, c, 2 + n, m) : sOf(kind!) === "cone" ? G.cone(a, c, 2 + n, m) : G.extrude(undefined, { curveSegments: n, depth: a });
    const id = PARTS[sOf(kind!)]!.indexOf(sOf(name!)), group = g.groups.find((x) => x.materialIndex === id)!;
    OUT = [];
    put(id, group.start, group.count);
    for (const k of Object.keys(g.attributes)) {
      const at = g.attributes[k]!;
      for (let i = group.start; i < group.start + group.count; i += 1) {
        const v = g.index ? g.index.getX(i) : i;
        for (let j = 0; j < at.itemSize; j += 1) put(at.array[v * at.itemSize + j]!);
      }
    }
    return [sha(new Float64Array(OUT))];
  },
  // Plain bytes and one copy: the TS has neither, so its side is the geometry itself, and C++ must reach it through the save and the
  // shared pointer.
  "lit.geometry.saved": ([kind, seed]) => {
    const r = drawer(uOf(seed!));
    const a = 0.5 + r(), b = 0.5 + r(), n = seg(r, 6), m = seg(r, 6);
    const k = sOf(kind!);
    const g = k === "box" ? G.box(a, b, 1, n, m) : k === "sphere" ? G.sphere(a, 2 + n, 1 + m) : k === "cylinder" ? G.cylinder(a, b, 1, 2 + n, m) : G.torus(a, b, 2 + n, 2 + m);
    OUT = [];
    PG(g);
    return [sha(new Float64Array(OUT))];
  },
};
