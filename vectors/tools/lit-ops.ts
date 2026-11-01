// The TypeScript side of packages/lit: what native/keel/test/vectors/lit_ops.cpp is held to. A sweep runs a list of methods over
// drawn inputs and digests every number they give, so one case holds thousands of calls; the two files carry the same list.

import { generateUUID, seededRandom, reseedRandom, clamp, euclideanModulo, mapLinear, inverseLerp, lerp, damp, pingpong, smoothstep, smootherstep, randInt, randFloat, randFloatSpread, degToRad, radToDeg, isPowerOfTwo, ceilPowerOfTwo, floorPowerOfTwo, setQuaternionFromProperEuler, normalize, denormalize, random } from "../../packages/lit/src/math/mathUtils.ts";
import { Vector2, Vector3, Vector4, Matrix3, Matrix4, Quaternion, Euler, Color, Box3, Sphere, Plane, Frustum, Ray, colorManagement } from "../../packages/lit/src/math/index.ts";
import type { ColorSpace, CoordinateSystem, EulerOrder, HSL, RGB } from "../../packages/lit/src/math/index.ts";
import { drawer, sha } from "./maths-ops.ts";
import { d, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

type R = () => number;

let OUT: number[] = [];
const put = (...v: number[]): void => { for (const x of v) OUT.push(x !== x ? Number.NaN : x); };
const PN = (x: number): void => put(x);
const PB = (x: boolean): void => put(x ? 1 : 0);
const PS = (t: string): void => { for (let i = 0; i < t.length; i += 1) put(t.charCodeAt(i)); };
const P2 = (v: Vector2): void => put(v.x, v.y);
const P3 = (v: { x: number; y: number; z: number }): void => put(v.x, v.y, v.z);
const P4 = (v: Vector4): void => put(v.x, v.y, v.z, v.w);
const PQ = (q: Quaternion): void => put(q.x, q.y, q.z, q.w);
const ORDERS: EulerOrder[] = ["XYZ", "YXZ", "ZXY", "ZYX", "YZX", "XZY"];
const PE = (e: Euler): void => put(e.x, e.y, e.z, ORDERS.indexOf(e.order));
const PM3 = (m: Matrix3): void => put(...m.elements);
const PM4 = (m: Matrix4): void => put(...m.elements);
const PC = (c: { r: number; g: number; b: number }): void => put(c.r, c.g, c.b);
const PBX = (b: Box3): void => { P3(b.min); P3(b.max); };
const PSP = (o: Sphere): void => { P3(o.center); put(o.radius); };
const PPL = (l: Plane): void => { P3(l.normal); put(l.constant); };
const PRY = (o: Ray): void => { P3(o.origin); P3(o.direction); };
const PFR = (f: Frustum): void => { for (const l of f.planes) PPL(l); };
const PHSL = (h: HSL): void => put(h.h, h.s, h.l);
const PRGB = (c: RGB): void => put(c.r, c.g, c.b);
const PQY = (v: Vector3 | null): void => { if (v) { put(1); P3(v); } else put(-9); };
const PNY = (x: number | null): void => put(x === null ? -9 : x);

const sc = (r: R): number => (r() - 0.5) * 8;
const v2 = (r: R): Vector2 => { const x = sc(r), y = sc(r); return new Vector2(x, y); };
const v3 = (r: R): Vector3 => { const x = sc(r), y = sc(r), z = sc(r); return new Vector3(x, y, z); };
const v4 = (r: R): Vector4 => { const x = sc(r), y = sc(r), z = sc(r), w = sc(r); return new Vector4(x, y, z, w); };
const qu = (r: R): Quaternion => { const x = sc(r), y = sc(r), z = sc(r), w = sc(r); return new Quaternion(x, y, z, w).normalize(); };
const eu = (r: R): Euler => { const x = sc(r), y = sc(r), z = sc(r), o = Math.floor(r() * 6); return new Euler(x, y, z, ORDERS[o]!); };
const m3 = (r: R): Matrix3 => { const a: number[] = []; for (let i = 0; i < 9; i += 1) a.push(sc(r)); return new Matrix3().fromArray(a); };
const m4 = (r: R): Matrix4 => { const p = v3(r), q = qu(r), o = v3(r); return new Matrix4().compose(p, q, o); };
const MR = (q: Quaternion): Matrix4 => new Matrix4().makeRotationFromQuaternion(q);
const EO = (i: number): EulerOrder => ORDERS[i]!;
const CS = (i: number): CoordinateSystem => (i ? "webgpu" : "webgl");
const CSP = (i: number): ColorSpace => (["", "srgb", "linear"] as ColorSpace[])[i]!;
const PTS = (...a: Vector3[]): Vector3[] => a;
const ARR = (...a: number[]): number[] => a;
const LN = (start: Vector3, end: Vector3) => ({ start, end, delta: (t: Vector3) => t.subVectors(end, start) });
const TR = (a: Vector3, b: Vector3, c: Vector3) => ({ a, b, c });

const SWEEPS: Record<string, (r: R, P?: unknown) => void> = {
  "lit.math.vector2": (r, P) => {
    const u = v2(r);
    const w = v2(r);
    const lo = v2(r);
    const k = m3(r);
    const s = sc(r);
    const t = r();
    P2(u.clone().add(w)); P2(u.clone().addScalar(s)); P2(u.clone().addVectors(u, w)); P2(u.clone().addScaledVector(w, s));
    P2(u.clone().sub(w)); P2(u.clone().subScalar(s)); P2(u.clone().subVectors(u, w)); P2(u.clone().multiply(w)); P2(u.clone().multiplyScalar(s));
    P2(u.clone().divide(w)); P2(u.clone().divideScalar(s)); P2(u.clone().applyMatrix3(k)); P2(u.clone().min(w)); P2(u.clone().max(w));
    P2(u.clone().clamp(lo, lo.clone().addScalar(2))); P2(u.clone().clampScalar(-1, 1)); P2(u.clone().clampLength(0.5, 2)); P2(u.clone().floor()); P2(u.clone().ceil());
    P2(u.clone().round()); P2(u.clone().roundToZero()); P2(u.clone().negate()); P2(u.clone().normalize()); P2(u.clone().setLength(s)); P2(u.clone().lerp(w, t));
    P2(u.clone().lerpVectors(u, w, t)); P2(u.clone().rotateAround(w, s));
    PN(u.dot(w)); PN(u.cross(w)); PN(u.lengthSq()); PN(u.length()); PN(u.manhattanLength()); PN(u.angle()); PN(u.angleTo(w)); PN(u.distanceTo(w)); PN(u.distanceToSquared(w)); PN(u.manhattanDistanceTo(w));
  },
  "lit.math.vector3": (r, P) => {
    const a = v3(r);
    const b = v3(r);
    const lo = v3(r);
    const n = v3(r).normalize();
    const k = m3(r);
    const m = m4(r);
    const q = qu(r);
    const e = eu(r);
    const s = sc(r);
    const t = r();
    P3(a.clone().add(b)); P3(a.clone().addScalar(s)); P3(a.clone().addVectors(a, b)); P3(a.clone().addScaledVector(b, s)); P3(a.clone().sub(b)); P3(a.clone().subScalar(s)); P3(a.clone().subVectors(a, b));
    P3(a.clone().multiply(b)); P3(a.clone().multiplyScalar(s)); P3(a.clone().multiplyVectors(a, b)); P3(a.clone().applyEuler(e)); P3(a.clone().applyAxisAngle(n, s)); P3(a.clone().applyMatrix3(k)); P3(a.clone().applyNormalMatrix(k));
    P3(a.clone().applyMatrix4(m)); P3(a.clone().applyQuaternion(q)); P3(a.clone().transformDirection(m)); P3(a.clone().divide(b)); P3(a.clone().divideScalar(s)); P3(a.clone().min(b)); P3(a.clone().max(b));
    P3(a.clone().clamp(lo, lo.clone().addScalar(2))); P3(a.clone().clampScalar(-1, 1)); P3(a.clone().clampLength(0.5, 2)); P3(a.clone().floor()); P3(a.clone().ceil()); P3(a.clone().round()); P3(a.clone().roundToZero()); P3(a.clone().negate());
    P3(a.clone().normalize()); P3(a.clone().setLength(s)); P3(a.clone().lerp(b, t)); P3(a.clone().lerpVectors(a, b, t)); P3(a.clone().cross(b)); P3(a.clone().crossVectors(a, b)); P3(a.clone().projectOnVector(b)); P3(a.clone().projectOnPlane(n)); P3(a.clone().reflect(n));
    P3(a.clone().setFromSphericalCoords(s, t, a.x)); P3(a.clone().setFromCylindricalCoords(s, t, a.y)); P3(a.clone().setFromMatrixPosition(m)); P3(a.clone().setFromMatrixScale(m)); P3(a.clone().setFromMatrixColumn(m, 2)); P3(a.clone().setFromMatrix3Column(k, 1));
    P3(a.clone().setFromEuler(e)); P3(a.clone().setFromColor(new Color(a.x, a.y, a.z)));
    PN(a.dot(b)); PN(a.lengthSq()); PN(a.length()); PN(a.manhattanLength()); PN(a.angleTo(b)); PN(a.distanceTo(b)); PN(a.distanceToSquared(b)); PN(a.manhattanDistanceTo(b));
  },
  "lit.math.vector4": (r, P) => {
    const a = v4(r);
    const b = v4(r);
    const lo = v4(r);
    const m = m4(r);
    const q = qu(r);
    const s = sc(r);
    const t = r();
    P4(a.clone().add(b)); P4(a.clone().addScalar(s)); P4(a.clone().addVectors(a, b)); P4(a.clone().addScaledVector(b, s)); P4(a.clone().sub(b)); P4(a.clone().subScalar(s)); P4(a.clone().subVectors(a, b)); P4(a.clone().multiply(b));
    P4(a.clone().multiplyScalar(s)); P4(a.clone().applyMatrix4(m)); P4(a.clone().divide(b)); P4(a.clone().divideScalar(s)); P4(a.clone().setAxisAngleFromQuaternion(q)); P4(a.clone().setAxisAngleFromRotationMatrix(MR(q)));
    P4(a.clone().setFromMatrixPosition(m)); P4(a.clone().min(b)); P4(a.clone().max(b)); P4(a.clone().clamp(lo, lo.clone().addScalar(2))); P4(a.clone().clampScalar(-1, 1)); P4(a.clone().clampLength(0.5, 2)); P4(a.clone().floor()); P4(a.clone().ceil());
    P4(a.clone().round()); P4(a.clone().roundToZero()); P4(a.clone().negate()); P4(a.clone().normalize()); P4(a.clone().setLength(s)); P4(a.clone().lerp(b, t)); P4(a.clone().lerpVectors(a, b, t));
    PN(a.dot(b)); PN(a.lengthSq()); PN(a.length()); PN(a.manhattanLength());
  },
  "lit.math.quaternion": (r, P) => {
    const p = qu(r);
    const q = qu(r);
    const e = eu(r);
    const a = v3(r).normalize();
    const b = v3(r).normalize();
    const m = m4(r);
    const s = sc(r);
    const t = r();
    PQ(p.clone().setFromEuler(e)); PQ(p.clone().setFromAxisAngle(a, s)); PQ(p.clone().setFromRotationMatrix(MR(q))); PQ(p.clone().setFromRotationMatrix(m)); PQ(p.clone().setFromUnitVectors(a, b)); PQ(p.clone().rotateTowards(q, t));
    PQ(p.clone().identity()); PQ(p.clone().invert()); PQ(p.clone().conjugate()); PQ(p.clone().normalize()); PQ(p.clone().multiply(q)); PQ(p.clone().premultiply(q)); PQ(p.clone().multiplyQuaternions(p, q)); PQ(p.clone().slerp(q, t)); PQ(p.clone().slerpQuaternions(p, q, t));
    PQ(p.clone().slerp(p.clone().rotateTowards(q, 1e-9), t));
    PN(p.angleTo(q)); PN(p.dot(q)); PN(p.lengthSq()); PN(p.length());
  },
  "lit.math.euler": (r, P) => {
    const q = qu(r);
    const m = m4(r);
    const a = v3(r);
    const e = eu(r);
    PE(e.clone().setFromRotationMatrix(m)); PE(e.clone().setFromRotationMatrix(MR(q), EO(0))); PE(e.clone().setFromRotationMatrix(MR(q), EO(1))); PE(e.clone().setFromRotationMatrix(MR(q), EO(2)));
    PE(e.clone().setFromRotationMatrix(MR(q), EO(3))); PE(e.clone().setFromRotationMatrix(MR(q), EO(4))); PE(e.clone().setFromRotationMatrix(MR(q), EO(5))); PE(e.clone().setFromQuaternion(q));
    PE(e.clone().setFromQuaternion(q, EO(2))); PE(e.clone().setFromVector3(a)); PE(e.clone().setFromVector3(a, EO(4))); PE(e.clone().reorder(EO(3)));
  },
  "lit.math.matrix3": (r, P) => {
    const k = m3(r);
    const l = m3(r);
    const m = m4(r);
    const s = sc(r);
    const t = sc(r);
    const u = r();
    PM3(k.clone().multiply(l)); PM3(k.clone().premultiply(l)); PM3(k.clone().multiplyMatrices(k, l)); PM3(k.clone().multiplyScalar(s)); PN(k.determinant()); PM3(k.clone().invert()); PM3(k.clone().transpose()); PM3(k.clone().getNormalMatrix(m));
    PM3(k.clone().setUvTransform(s, t, u, s, t, u, s)); PM3(k.clone().scale(s, t)); PM3(k.clone().rotate(s)); PM3(k.clone().translate(s, t)); PM3(k.clone().makeTranslation(s, t)); PM3(k.clone().makeRotation(s)); PM3(k.clone().makeScale(s, t));
  },
  "lit.math.matrix4": (r, P) => {
    const m = m4(r);
    const l = m4(r);
    const a = v3(r);
    const b = v3(r);
    const c = v3(r);
    const n = v3(r).normalize();
    const q = qu(r);
    const e = eu(r);
    const s = sc(r);
    const t = sc(r);
    const f = 0.1 + r();
    PM4(m.clone().copyPosition(l)); PM4(m.clone().makeBasis(a, b, c)); PM4(m.clone().extractRotation(l)); PM4(m.clone().makeRotationFromEuler(e)); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(1)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(2))));
    PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(3)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(4)))); PM4(m.clone().makeRotationFromEuler(e.clone().reorder(EO(5)))); PM4(m.clone().makeRotationFromQuaternion(q)); PM4(m.clone().lookAt(a, b, c)); PM4(m.clone().lookAt(a, a, c));
    PM4(m.clone().multiply(l)); PM4(m.clone().premultiply(l)); PM4(m.clone().multiplyMatrices(m, l)); PM4(m.clone().multiplyScalar(s)); PN(m.determinant()); PM4(m.clone().transpose()); PM4(m.clone().setPosition(s, t, f)); PM4(m.clone().setPosition(a)); PM4(m.clone().invert()); PM4(m.clone().scale(a)); PN(m.getMaxScaleOnAxis());
    PM4(m.clone().makeTranslation(s, t, f)); PM4(m.clone().makeTranslation(a)); PM4(m.clone().makeRotationX(s)); PM4(m.clone().makeRotationY(s)); PM4(m.clone().makeRotationZ(s)); PM4(m.clone().makeRotationAxis(n, s)); PM4(m.clone().makeScale(s, t, f)); PM4(m.clone().makeShear(s, t, f, s, t, f)); PM4(m.clone().compose(a, q, b));
    PM4(m.clone().makePerspective(-f, f, f, -f, f, 10 + f)); PM4(m.clone().makePerspective(-f, f, f, -f, f, 10 + f, CS(1))); PM4(m.clone().makeOrthographic(-f, f, f, -f, f, 10 + f)); PM4(m.clone().makeOrthographic(-f, f, f, -f, f, 10 + f, CS(1)));
    { const x = new Vector3(); const y = new Vector3(); const z = new Vector3(); m.clone().extractBasis(x, y, z); P3(x); P3(y); P3(z); }
    { const x = new Vector3(); const y = new Quaternion(); const z = new Vector3(); m.clone().decompose(x, y, z); P3(x); PQ(y); P3(z); }
  },
  "lit.math.sphere": (r, P) => {
    const a = v3(r);
    const b = v3(r);
    const c = v3(r);
    const s = r() * 3;
    const o = new Sphere(a, s);
    const p = new Sphere(b, r() * 2);
    const x = new Box3().setFromCenterAndSize(c, b.clone().addScalar(5));
    const l = new Plane().setFromCoplanarPoints(a, b, c);
    PSP(o.clone().setFromPoints(PTS(a, b, c, a.clone().negate()))); PSP(o.clone().setFromPoints(PTS(a, b, c, a.clone().negate()), c)); PSP(o.clone().makeEmpty()); PSP(o.clone().translate(a)); PSP(o.clone().expandByPoint(c)); PSP(o.clone().union(p)); PSP(o.clone().applyMatrix4(m4(r)));
    PB(o.isEmpty()); PB(o.containsPoint(b)); PN(o.distanceToPoint(c)); PB(o.intersectsSphere(p)); PB(o.intersectsBox(x)); PB(o.intersectsPlane(l));
    { const t = new Vector3(); P3(o.clampPoint(c, t)); const q = new Box3(); PBX(o.getBoundingBox(q)); }
  },
  "lit.math.plane": (r, P) => {
    const a = v3(r);
    const b = v3(r);
    const c = v3(r);
    const d = v3(r);
    const l = new Plane().setFromCoplanarPoints(a, b, c);
    const o = new Plane().setFromNormalAndCoplanarPoint(d.clone().normalize(), a);
    const s = new Sphere(c, r() * 2);
    const x = new Box3().setFromCenterAndSize(d, a.clone().addScalar(5));
    const k = m4(r);
    PPL(l.clone().normalize()); PPL(l.clone().negate()); PPL(l.clone().translate(d)); PPL(l.clone().applyMatrix4(k)); PPL(o.clone().setComponents(a.x, a.y, a.z, b.x));
    PN(l.distanceToPoint(d)); PN(l.distanceToSphere(s)); PB(l.intersectsBox(x)); PB(l.intersectsSphere(s)); PB(l.intersectsLine(LN(a, d))); PB(l.intersectsLine(LN(d, b)));
    { const t = new Vector3(); P3(l.projectPoint(d, t)); PQY(l.intersectLine(LN(a, d), t)); PQY(l.intersectLine(LN(d, d.clone().add(b)), t)); P3(l.coplanarPoint(t)); }
  },
  "lit.math.box3": (r, P) => {
    const a = v3(r);
    const b = v3(r);
    const c = v3(r);
    const d = v3(r);
    const x = new Box3().setFromCenterAndSize(a, b.clone().addScalar(5));
    const y = new Box3().setFromPoints(PTS(a, b, c, d));
    const s = new Sphere(c, r() * 2);
    const l = new Plane().setFromCoplanarPoints(a, b, d);
    const k = m4(r);
    PBX(x.clone().setFromArray(ARR(a.x, b.y, c.z, d.x, a.y, b.z))); PBX(x.clone().makeEmpty()); PBX(x.clone().expandByPoint(c)); PBX(x.clone().expandByVector(d)); PBX(x.clone().expandByScalar(a.x)); PBX(x.clone().intersect(y)); PBX(x.clone().union(y)); PBX(x.clone().applyMatrix4(k)); PBX(x.clone().translate(d));
    PB(x.isEmpty()); PB(x.containsPoint(c)); PB(x.containsBox(y)); PB(x.intersectsBox(y)); PB(x.intersectsSphere(s)); PB(x.intersectsPlane(l)); PB(x.intersectsTriangle(TR(a, c, d))); PB(x.intersectsTriangle(TR(c, d, b))); PN(x.distanceToPoint(c));
    { const t = new Vector3(); P3(x.getCenter(t)); P3(x.getSize(t)); P3(x.getParameter(c, t)); P3(x.clampPoint(c, t)); const q = new Sphere(); PSP(x.getBoundingSphere(q)); }
  },
  "lit.math.ray": (r, P) => {
    const a = v3(r);
    const b = v3(r);
    const c = v3(r);
    const d = v3(r);
    const o = new Ray(a, b.clone().normalize());
    const s = new Sphere(c, r() * 4);
    const l = new Plane().setFromCoplanarPoints(b, c, d);
    const x = new Box3().setFromCenterAndSize(c, d.clone().addScalar(5));
    const k = m4(r);
    const t = r() * 4;
    PRY(o.clone().lookAt(c)); PRY(o.clone().recast(t)); PRY(o.clone().applyMatrix4(k));
    PN(o.distanceToPoint(c)); PN(o.distanceSqToPoint(c)); PB(o.intersectsSphere(s)); PB(o.intersectsPlane(l)); PB(o.intersectsBox(x)); PNY(o.distanceToPlane(l));
    { const p = new Vector3(); P3(o.at(t, p)); P3(o.closestPointToPoint(c, p)); PQY(o.intersectSphere(s, p)); PQY(o.intersectPlane(l, p)); PQY(o.intersectBox(x, p)); PQY(o.intersectTriangle(a, c, d, false, p)); PQY(o.intersectTriangle(c, d, b.clone().add(a), true, p)); PQY(o.intersectTriangle(a.clone().add(b), c, d, false, p)); }
    { const p = new Vector3(); const q = new Vector3(); PN(o.distanceSqToSegment(c, d, p, q)); P3(p); P3(q); }
  },
  "lit.math.frustum": (r, P) => {
    const p = new Matrix4().makePerspective(-1, 1, 1, -1, 1 + r(), 100);
    const w = m4(r);
    const v = p.clone().multiply(w);
    const o = new Matrix4().makeOrthographic(-3, 3, 3, -3, 0.1, 50);
    const a = v3(r);
    const b = v3(r);
    const s = new Sphere(a, r() * 2);
    const x = new Box3().setFromCenterAndSize(b, a.clone().addScalar(5));
    const f = new Frustum().setFromProjectionMatrix(v);
    const g = new Frustum().setFromProjectionMatrix(o, CS(1));
    const h = new Frustum().setFromProjectionMatrix(p, CS(1), true);
    const j = new Frustum().setFromProjectionMatrix(p, CS(0), true);
    PFR(f); PFR(g); PFR(h); PFR(j); PB(f.intersectsSphere(s)); PB(f.intersectsBox(x)); PB(f.containsPoint(a)); PB(g.intersectsSphere(s)); PB(g.intersectsBox(x)); PB(g.containsPoint(a));
  },
  "lit.math.color": (r, P) => {
    const s = r();
    const t = r();
    const u = r();
    const v = r() * 3 - 1;
    const c = new Color(s, t, u);
    const d = new Color(u, s, t);
    PC(c.clone().setHex(s * 16777215)); PC(c.clone().setHex(t * 16777215, CSP(2))); PC(c.clone().setRGB(s, t, u, CSP(1))); PC(c.clone().setRGB(v, t, u, CSP(1))); PC(c.clone().setHSL(v, t, u)); PC(c.clone().setHSL(s, t, u, CSP(1))); PC(c.clone().setHSL(s, 0, u)); PC(c.clone().setScalar(v));
    PC(c.clone().copySRGBToLinear(d)); PC(c.clone().copyLinearToSRGB(d)); PC(c.clone().convertSRGBToLinear()); PC(c.clone().convertLinearToSRGB()); PC(c.clone().offsetHSL(0.1, -0.1, 0.05)); PC(c.clone().add(d)); PC(c.clone().addColors(c, d)); PC(c.clone().addScalar(v)); PC(c.clone().sub(d)); PC(c.clone().multiply(d)); PC(c.clone().multiplyScalar(v));
    PC(c.clone().lerp(d, s)); PC(c.clone().lerpColors(c, d, t)); PC(c.clone().lerpHSL(d, u)); PC(c.clone().setFromVector3(new Vector3(s, t, v))); PC(c.clone().applyMatrix3(m3(r)));
    PN(c.getHex()); PN(c.getHex(CSP(2))); PS(c.getHexString()); PS(c.getStyle()); PS(c.getStyle(CSP(2))); PS(c.clone().multiplyScalar(0.0625).getStyle(CSP(2)));
    { const h = { h: 0, s: 0, l: 0 }; PHSL(c.getHSL(h)); PHSL(c.getHSL(h, CSP(1))); const g = { r: 0, g: 0, b: 0 }; PRGB(c.getRGB(g)); PRGB(c.getRGB(g, CSP(1))); }
  },
};

const HOST: Record<string, (x: number) => number> = { asin: Math.asin, acos: Math.acos, tan: Math.tan, log: Math.log };

const lit: Record<string, Op> = {};
for (const name of Object.keys(SWEEPS)) {
  lit[name] = ([seed, count]) => {
    const r = drawer(uOf(seed!));
    OUT = [];
    reseedRandom(uOf(seed!));
    for (let i = 0; i < uOf(count!); i += 1) SWEEPS[name]!(r);
    return [sha(new Float64Array(OUT))];
  };
}

export { Vector2, Vector3, Matrix3, Matrix4, Quaternion, Box3, generateUUID };
export const reseed = (seed: number): void => reseedRandom(seed);

export const LIT_OPS: Record<string, Op> = {
  ...lit,
  // Math's own, past core's jsmath suite: what the maths here reads from its host.
  "lit.math.host": ([fn, seed, count, lo, hi]) => {
    const f = HOST[sOf(fn!)]!, r = drawer(uOf(seed!)), out = new Float64Array(uOf(count!)), a = Number(sOf(lo!)), b = Number(sOf(hi!));
    for (let i = 0; i < out.length; i += 1) { const x = f(a + r() * (b - a)); out[i] = x !== x ? Number.NaN : x; }
    return [sha(out)];
  },
  "lit.math.host1": ([fn, x]) => { const v = HOST[sOf(fn!)]!(Number(sOf(x!))); return [d(v)]; },
  "lit.math.utils": ([seed, count]) => {
    const r = drawer(uOf(seed!)), out: number[] = [], ids: string[] = [];
    reseedRandom(uOf(seed!));
    seededRandom(uOf(seed!));
    for (let i = 0; i < uOf(count!); i += 1) {
      const a = sc(r), b = sc(r), t = r(), n = Math.floor(r() * 70000), o = new Quaternion();
      out.push(clamp(a, -1, 1), euclideanModulo(a, 1 + t), mapLinear(a, -4, 4, b, b + 1), inverseLerp(a, b, t), inverseLerp(a, a, t), lerp(a, b, t), damp(a, b, 1 + t, t), pingpong(a, 1 + t), smoothstep(a, -1, 1), smootherstep(b, -1, 1));
      out.push(randInt(-5, 5), randFloat(a, b), randFloatSpread(a), seededRandom(), degToRad(a), radToDeg(b), isPowerOfTwo(n) ? 1 : 0, ceilPowerOfTwo(n + 1), floorPowerOfTwo(n + 1));
      for (const order of ["XYX", "YZY", "ZXZ", "XZX", "YXY", "ZYZ"]) { setQuaternionFromProperEuler(o, a, b, t, order); out.push(o.x, o.y, o.z, o.w); }
      out.push(denormalize(n, new Uint32Array(1)), denormalize(n, new Uint16Array(1)), denormalize(n & 255, new Uint8Array(1)), denormalize(n - 35000, new Int32Array(1)), denormalize(n - 35000, new Int16Array(1)), denormalize((n & 255) - 128, new Int8Array(1)), denormalize(a, new Float32Array(1)));
      out.push(normalize(t, new Uint32Array(1)), normalize(t, new Uint16Array(1)), normalize(t, new Uint8Array(1)), normalize(a, new Int32Array(1)), normalize(a, new Int16Array(1)), normalize(a, new Int8Array(1)), normalize(a, new Float32Array(1)), random());
      ids.push(generateUUID());
    }
    return [sha(new Float64Array(out)), s(ids.slice(0, 4).join(",")), s(ids[ids.length - 1]!)];
  },
  "lit.math.style": ([text, space]) => {
    const c = new Color().setStyle(sOf(text!), CSP(uOf(space!)));
    return [d(c.r), d(c.g), d(c.b)];
  },
  "lit.math.management": () => {
    const v = colorManagement.getLuminanceCoefficients(new Vector3()), m = colorManagement._getMatrix(new Matrix3(), "srgb", "linear");
    return [d(v.x), d(v.y), d(v.z), ...m.elements.map(d), s(colorManagement.getTransfer("srgb")), s(colorManagement.getTransfer("")), s(colorManagement._getUnpackColorSpace()), s(colorManagement._getDrawingBufferColorSpace("linear")), ...colorManagement.getPrimaries("linear").map(d)];
  },
};
