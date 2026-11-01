// packages/lit's textures, materials and scene: what native/keel/test/vectors/lit_scene_ops.cpp is held to. A dump reads every field
// under its TS name, so a default or a field the port lost changes the digest; the two files carry the same list.

import { Vector2, Vector3, Matrix4, Quaternion, reseed, Box3 } from "./lit-ops.ts";
import { Color } from "../../packages/lit/src/math/Color.ts";
import { Euler } from "../../packages/lit/src/math/Euler.ts";
import { Matrix3 } from "../../packages/lit/src/math/Matrix3.ts";
import { Sphere } from "../../packages/lit/src/math/Sphere.ts";
import { Frustum } from "../../packages/lit/src/math/Frustum.ts";
import { Attribute } from "../../packages/lit/src/core/Attribute.ts";
import { Geometry } from "../../packages/lit/src/core/Geometry.ts";
import { Node } from "../../packages/lit/src/core/Node.ts";
import { Texture } from "../../packages/lit/src/texture/Texture.ts";
import { DataTexture } from "../../packages/lit/src/texture/DataTexture.ts";
import { DepthTexture } from "../../packages/lit/src/texture/DepthTexture.ts";
import { CanvasTexture } from "../../packages/lit/src/texture/CanvasTexture.ts";
import { RenderTarget } from "../../packages/lit/src/texture/RenderTarget.ts";
import { Material } from "../../packages/lit/src/material/Material.ts";
import { FlatMaterial } from "../../packages/lit/src/material/FlatMaterial.ts";
import { LitMaterial } from "../../packages/lit/src/material/LitMaterial.ts";
import { ToonMaterial } from "../../packages/lit/src/material/ToonMaterial.ts";
import { BillboardMaterial } from "../../packages/lit/src/material/BillboardMaterial.ts";
import { DepthMaterial } from "../../packages/lit/src/material/DepthMaterial.ts";
import { DistanceMaterial } from "../../packages/lit/src/material/DistanceMaterial.ts";
import { CustomMaterial } from "../../packages/lit/src/material/CustomMaterial.ts";
import { Camera } from "../../packages/lit/src/scene/Camera.ts";
import { PerspectiveCamera } from "../../packages/lit/src/scene/PerspectiveCamera.ts";
import { OrthoCamera } from "../../packages/lit/src/scene/OrthoCamera.ts";
import { Stage } from "../../packages/lit/src/scene/Stage.ts";
import { Fog, FogExp2 } from "../../packages/lit/src/scene/Fog.ts";
import { AmbientLight, SkyLight } from "../../packages/lit/src/scene/Light.ts";
import { SunLight } from "../../packages/lit/src/scene/SunLight.ts";
import { Mesh } from "../../packages/lit/src/scene/Mesh.ts";
import { Billboard } from "../../packages/lit/src/scene/Billboard.ts";
import { Instances } from "../../packages/lit/src/scene/Instances.ts";
import { Group } from "../../packages/lit/src/scene/Group.ts";
import { cloneUniforms, mergeUniforms } from "../../packages/lit/src/shader/uniforms.ts";
import { drawer, sha } from "./maths-ops.ts";
import { uOf, sOf, type Op } from "./tokens.ts";

type R = () => number;
let OUT: number[] = [];
const put = (...v: number[]): void => { for (const x of v) OUT.push(x !== x ? Number.NaN : x); };
const PS = (t: string): void => { for (let i = 0; i < t.length; i += 1) put(t.charCodeAt(i)); };
const P2 = (v: { x: number; y: number }): void => put(v.x, v.y);
const P3 = (v: { x: number; y: number; z: number }): void => put(v.x, v.y, v.z);
const PC = (c: Color): void => put(c.r, c.g, c.b);
const PM = (m: { elements: ArrayLike<number> }): void => { for (let i = 0; i < m.elements.length; i += 1) put(m.elements[i]!); };
const sc = (r: R): number => (r() - 0.5) * 8;
const pick = <T>(r: R, list: readonly T[]): T => list[Math.floor(r() * list.length)]!;
const v2 = (r: R): Vector2 => { const x = sc(r), y = sc(r); return new Vector2(x, y); };
const v3 = (r: R): Vector3 => { const x = sc(r), y = sc(r), z = sc(r); return new Vector3(x, y, z); };
const qu = (r: R): Quaternion => { const x = sc(r), y = sc(r), z = sc(r), w = sc(r); return new Quaternion(x, y, z, w).normalize(); };
const m4 = (r: R): Matrix4 => { const p = v3(r), q = qu(r), o = v3(r); return new Matrix4().compose(p, q, o); };

const HIDDEN = new Set(["id", "uuid", "userData", "defines", "clippingPlanes", "uniforms", "version", "extensions", "defaultAttributeValues", "uniformsGroups", "onUpdate", "source", "image", "mipmaps", "updateRanges", "renderTarget", "pmremVersion", "colorSpace", "isRenderTargetTexture", "isArrayTexture"]);
/** Every field by name, sorted, as C++'s fields() map reads them. A texture field gives its name. */
function dump(o: object, hideType = false): void {
  const rec = o as unknown as Record<string, unknown>;
  for (const k of Object.keys(rec).sort()) {
    if (k.startsWith("is") || k.startsWith("_") || HIDDEN.has(k) || (hideType && k === "type")) continue;
    if (k === "index0AttributeName" && rec[k] === undefined) { PS(k); put(-1); continue; }
    const v = rec[k];
    if (typeof v === "function") continue;
    PS(k);
    if (typeof v === "number") put(v);
    else if (typeof v === "boolean") put(v ? 1 : 0);
    else if (typeof v === "string") PS(v);
    else if (v === null || v === undefined) put(-1);
    else if (v instanceof Color) PC(v);
    else if (v instanceof Vector2) P2(v);
    else if (v instanceof Euler) { put(v.x, v.y, v.z); PS(v.order); }
    else if (v instanceof Matrix3) PM(v);
    else if (v instanceof Texture) PS(v.name);
    else throw new Error(`no dump for ${k}`);
  }
}
const PT = (t: Texture): void => {
  dump(t);
  PS(t.uuid); PS(t.source.uuid); PS(t.colorSpace);
  put(t.width, t.height, t.depth, t.version, t.source.version, t.pmremVersion, t.isArrayTexture ? 1 : 0, t.isRenderTargetTexture ? 1 : 0);
};
const PMAT = (m: Material): void => {
  dump(m, true); PS(m.type); PS(m.uuid); put(m.version, m.alphaTest);
};

const WRAPS = ["repeat", "clamp", "mirror"] as const;
const FILTERS = ["nearest", "linear", "linear-mipmap-linear"] as const;
const texture = (r: R): Texture => {
  const t = new Texture(null);
  const a = v2(r), b = v2(r), c = v2(r), rot = sc(r);
  const wrapS = pick(r, WRAPS), wrapT = pick(r, WRAPS), flip = r() < 0.5;
  t.setValues({ name: "tex", wrapS, wrapT, flipY: flip, offset: a, repeat: b, center: c, rotation: rot, nothing: 1 } as never);
  return t;
};

const COLORS = [0xff0000, 0x336699, 0x000000, 0xabcdef] as const;
const settings = (r: R, target: Material): void => {
  const color = pick(r, COLORS), opacity = r(), alphaTest = r() < 0.5 ? 0 : r(), side = pick(r, ["front", "back", "double"] as const), wire = r() < 0.5, map = texture(r);
  target.setValues({ opacity, alphaTest, side, transparent: wire, shadowSide: r() < 0.5 ? null : "back", color, map, wireframe: wire, nothing: 2 } as never);
};
const MATERIALS: Record<string, () => Material> = { flat: () => new FlatMaterial(), lit: () => new LitMaterial(), toon: () => new ToonMaterial(), billboard: () => new BillboardMaterial(), depth: () => new DepthMaterial(), distance: () => new DistanceMaterial(), custom: () => new CustomMaterial() };

const PN = (n: Node): void => { PS(n.type); PS(n.uuid); P3(n.position); PM(n.matrix); PM(n.matrixWorld); put(n.children.length); };
const PCAM = (c: Camera): void => { PN(c); PM(c.projectionMatrix); PM(c.projectionMatrixInverse); PM(c.matrixWorldInverse); };

const morphing = (r: R, relative: boolean): Geometry => {
  const g = new Geometry();
  const base: number[] = [], m0: number[] = [], m1: number[] = [];
  for (let i = 0; i < 12; i += 1) { const a = sc(r), b = sc(r), c = sc(r); base.push(a); m0.push(b); m1.push(c); }
  g.setAttribute("position", new Attribute(new Float32Array(base), 3));
  const one = new Attribute(new Float32Array(m0), 3);
  const two = new Attribute(new Float32Array(m1), 3);
  two.name = "second";
  g.morphAttributes.position = [one, two];
  g.morphTargetsRelative = relative;
  return g;
};

const SWEEPS: Record<string, (r: R) => void> = {
  "lit.texture.transform": (r) => {
    const t = texture(r);
    t.updateMatrix();
    PM(t.matrix);
    for (let i = 0; i < 8; i += 1) { const uv = v2(r); P2(t.transformUv(uv)); }
    t.mapping = "cube-reflection";
    P2(t.transformUv(new Vector2(3, -2)));
  },
  "lit.texture.clone": (r) => {
    const t = texture(r);
    PT(t);
    const c = t.clone();
    PT(c);
    put(c.source === t.source ? 1 : 0);
    t.needsPMREMUpdate = true;
    t.needsUpdate = true;
    PT(t); PT(c);
    t.addUpdateRange(1, 2); put(t.updateRanges.length); t.clearUpdateRanges(); put(t.updateRanges.length);
  },
  "lit.texture.data": (r) => {
    const w = 1 + Math.floor(r() * 4), h = 1 + Math.floor(r() * 4);
    const t = new DataTexture(new Float32Array(w * h), w, h, "red", "float");
    PT(t);
    const c = t.clone();
    PT(c);
    const n = new DataTexture();
    PT(n);
    const size = new Vector3();
    P3(t.source.getSize(size));
    const empty = new Texture();
    PT(empty);
    P3(empty.source.getSize(size));
    const sized = new Texture({ width: 5, height: 6, depth: 3 });
    PT(sized);
    const canvas = new CanvasTexture({ width: w, height: h });
    PT(canvas); PT(canvas.clone());
  },
  "lit.texture.depth": (r) => {
    const w = 1 + Math.floor(r() * 64), h = 1 + Math.floor(r() * 64), d = 1 + Math.floor(r() * 3);
    const t = new DepthTexture(w, h, undefined, undefined, undefined, undefined, undefined, undefined, undefined, undefined, d);
    PT(t);
    t.compareFunction = "less";
    const c = t.clone();
    PT(c);
    put(c.source === t.source ? 1 : 0, c.image === t.image ? 1 : 0);
    PS(c.compareFunction!);
    let thrown = 0;
    try { new DepthTexture(w, h, undefined, undefined, undefined, undefined, undefined, undefined, undefined, "rgba" as never); } catch { thrown = 1; }
    put(thrown);
  },
  "lit.texture.target": (r) => {
    const w = 1 + Math.floor(r() * 64), h = 1 + Math.floor(r() * 64), count = 1 + Math.floor(r() * 3), mips = r() < 0.5, d = r() < 0.5 ? 1 : 3, withDepth = r() < 0.5, wrap = pick(r, WRAPS), mag = pick(r, FILTERS);
    const depth = withDepth ? new DepthTexture(w, h) : null;
    const t = new RenderTarget(w, h, { count, generateMipmaps: mips, depth: d, wrapS: wrap, magFilter: mag, depthTexture: depth, samples: 2 });
    const look = (x: RenderTarget): void => {
      put(x.width, x.height, x.depth, x.textures.length, x.depthBuffer ? 1 : 0, x.stencilBuffer ? 1 : 0, x.samples, x.multiview ? 1 : 0, x.depthTexture ? 1 : 0, x.scissorTest ? 1 : 0);
      put(x.viewport.x, x.viewport.y, x.viewport.z, x.viewport.w, x.scissor.z, x.scissor.w);
      for (const i of x.textures) { PT(i); put(i.renderTarget === x ? 1 : 0); }
      if (x.depthTexture) { PT(x.depthTexture); put(x.depthTexture.renderTarget === x ? 1 : 0); }
    };
    look(t);
    let disposed = 0;
    t.addEventListener("dispose", () => { disposed += 1; });
    t.setSize(w, h, d);
    put(disposed);
    t.setSize(w + 1, h + 2, d + 1);
    put(disposed);
    look(t);
    const c = t.clone();
    look(c);
    c.setSize(3, 4);
    put(t.width, t.textures[0]!.width, c.textures[0]!.width);
  },
  "lit.texture.uniforms": (r) => {
    const a = sc(r), plain = new Texture(), target = new RenderTarget(2, 2);
    const one = { x: { value: a }, c: { value: new Color(0x336699) }, t: { value: plain }, rt: { value: target.texture }, n: { value: null }, v: { value: new Vector2(1, a) }, list: { value: [a, 2] } };
    const two = { x: { value: 2 * a }, m: { value: new Matrix3() } };
    const look = (u: Record<string, { value: unknown }>): void => {
      for (const k of Object.keys(u)) {
        const v = u[k]!.value;
        PS(k);
        if (typeof v === "number") put(v);
        else if (v === null) put(-1);
        else if (v instanceof Color) PC(v);
        else if (v instanceof Vector2) P2(v);
        else if (v instanceof Matrix3) PM(v);
        else if (v instanceof Texture) PS(v.uuid);
        else put(...(v as number[]));
      }
    };
    const c = cloneUniforms(one as never);
    look(c as never);
    put(c.c!.value === one.c.value ? 1 : 0, c.list!.value === one.list.value ? 1 : 0);
    look(mergeUniforms([one, two] as never) as never);
  },
  "lit.material.defaults": () => { for (const k of Object.keys(MATERIALS)) PMAT(MATERIALS[k]!()); },
  "lit.material.values": (r) => {
    for (const k of Object.keys(MATERIALS)) {
      const m = MATERIALS[k]!();
      settings(r, m);
      PMAT(m);
      const c = m.clone();
      PMAT(c);
    }
  },
  "lit.material.alphatest": (r) => {
    const m = new FlatMaterial();
    for (let i = 0; i < 12; i += 1) { m.alphaTest = r() < 0.5 ? 0 : r(); put(m.version, m.alphaTest); }
    m.needsUpdate = true; put(m.version);
    const made = new LitMaterial({ color: "steelblue", roughness: 0.25, emissive: 0x112233, normalScale: new Vector2(2, 3), envMapRotation: new Euler(1, 2, 3, "ZYX") });
    PMAT(made);
  },
  "lit.material.custom": (r) => {
    const m = new CustomMaterial({ vertexShader: "v", fragmentShader: "f", fog: true, lights: true, wireframe: true });
    const a = sc(r);
    m.uniforms = { a: { value: a }, c: { value: new Color(1, 2, 3) } } as never;
    m.defines = { X: "1" } as never;
    PMAT(m);
    const c = m.clone() as CustomMaterial;
    PMAT(c);
    put(c.uniforms.a!.value as number, c.uniforms.c!.value === m.uniforms.c!.value ? 1 : 0);
    PS(new CustomMaterial().vertexShader); PS(new CustomMaterial().fragmentShader);
  },
  "lit.scene.perspective": (r) => {
    const fov = 20 + r() * 90, aspect = 0.5 + r() * 2, near = 0.1 + r(), far = near + 1 + r() * 900;
    const c = new PerspectiveCamera(fov, aspect, near, far);
    PCAM(c);
    c.zoom = 0.5 + r(); c.filmOffset = r() < 0.5 ? 0 : r(); c.updateProjectionMatrix();
    PM(c.projectionMatrix);
    put(c.getFocalLength(), c.getEffectiveFOV(), c.getFilmWidth(), c.getFilmHeight());
    const a = new Vector2(), b = new Vector2(), distance = 1 + r() * 10;
    c.getViewBounds(distance, a, b); P2(a); P2(b); P2(c.getViewSize(distance, a));
    c.setFocalLength(20 + r() * 80);
    put(c.fov); PM(c.projectionMatrix);
    c.setViewOffset(1920, 1080, 10, 20, 300 + r(), 200);
    PM(c.projectionMatrix);
    const m = c.clone();
    PCAM(m); put(m.fov, m.aspect, m.view!.width);
    c.clearViewOffset();
    PM(c.projectionMatrix);
    c.position.copy(v3(r)); c.quaternion.copy(qu(r)); c.updateMatrixWorld();
    PM(c.matrixWorldInverse);
    P3(c.getWorldDirection(new Vector3()));
    c.updateWorldMatrix(false, false);
    PM(c.matrixWorldInverse);
  },
  "lit.scene.ortho": (r) => {
    const a = sc(r), b = a + 1 + r(), c = sc(r), d = c + 1 + r();
    const o = new OrthoCamera(a, b, d, c, 0.5, 100);
    PCAM(o);
    o.zoom = 0.5 + r(); o.updateProjectionMatrix();
    PM(o.projectionMatrix);
    o.setViewOffset(800, 600, 1, 2, 100, 50 + r());
    PM(o.projectionMatrix);
    const m = o.clone();
    PCAM(m); put(m.left, m.right, m.top, m.bottom, m.near, m.far, m.zoom);
    o.clearViewOffset();
    PM(o.projectionMatrix);
    const webgpu = new OrthoCamera(a, b, d, c);
    webgpu.coordinateSystem = "webgpu"; webgpu.updateProjectionMatrix();
    PM(webgpu.projectionMatrix);
  },
  "lit.scene.lights": (r) => {
    const hex = pick(r, COLORS), i = r() * 3;
    const a = new AmbientLight(hex, i), s = new SkyLight(hex, 0x00ff00, i), l = new SunLight(hex, i);
    for (const x of [a, s, l]) { PN(x); PC(x.color); put(x.intensity); }
    PC(s.groundColor);
    PC(new AmbientLight().color); PC(new SkyLight().groundColor);
    const c = s.clone(); PN(c); PC(c.groundColor);
    l.position.copy(v3(r)); l.target.position.copy(v3(r)); l.updateMatrixWorld(); l.target.updateMatrixWorld();
    l.shadow.bias = r(); l.shadow.mapSize.set(1024, 2048); l.shadow.normalBias = r(); l.shadow.radius = 2; l.shadow.blurSamples = 4;
    l.shadow.updateMatrices(l);
    PM(l.shadow.matrix); PCAM(l.shadow.camera);
    for (const p of l.shadow.getFrustum().planes) { P3(p.normal); put(p.constant); }
    put(l.shadow.getViewportCount()); P2(l.shadow.getFrameExtents());
    const k = l.clone();
    PN(k); PS(k.target.uuid); P3(k.target.position); put(k.shadow.bias, k.shadow.normalBias, k.shadow.radius, k.shadow.blurSamples, k.shadow.autoUpdate ? 1 : 0); P2(k.shadow.mapSize); PCAM(k.shadow.camera);
    PM(k.shadow.matrix);
  },
  "lit.scene.mesh": (r) => {
    const relative = r() < 0.5;
    const g = morphing(r, relative);
    const m = new Mesh(g, new FlatMaterial());
    PN(m);
    put(m.morphTargetInfluences!.length, m.morphTargetDictionary!["0"]!, m.morphTargetDictionary!.second!);
    m.morphTargetInfluences![0] = r() < 0.5 ? 0 : r(); m.morphTargetInfluences![1] = r();
    for (let i = 0; i < 4; i += 1) P3(m.getVertexPosition(i, new Vector3()));
    const c = m.clone();
    PN(c);
    put(c.geometry === m.geometry ? 1 : 0, c.material === m.material ? 1 : 0, c.morphTargetInfluences![1]!, c.morphTargetInfluences === m.morphTargetInfluences ? 1 : 0);
    const plain = new Mesh();
    PN(plain); PS(plain.geometry.uuid); PS((plain.material as Material).uuid); put(plain.morphTargetInfluences === undefined ? 0 : 1);
    const list = new Mesh(g, [new FlatMaterial(), new LitMaterial()]);
    put((list.material as Material[]).length);
    PN(new Group());
  },
  "lit.scene.billboard": (r) => {
    const a = new Billboard(), b = new Billboard(new BillboardMaterial({ rotation: r() }));
    PN(a); put(a.geometry === b.geometry ? 1 : 0, a.geometry.index!.count, a.geometry.attributes.position!.count);
    for (let i = 0; i < 4; i += 1) { const x = a.geometry.attributes.position!; put(x.getX(i), x.getY(i), x.getZ(i)); }
    a.center.set(r(), r());
    a.position.copy(v3(r)); a.updateMatrixWorld();
    const c = a.clone(); PN(c); P2(c.center); put(c.material === a.material ? 1 : 0, c.geometry === a.geometry ? 1 : 0);
    const cam = new PerspectiveCamera(60, 1, 0.1, 100);
    cam.position.set(0, 0, 5 + r() * 90); cam.updateMatrixWorld();
    const f = new Frustum().setFromProjectionMatrix(new Matrix4().multiplyMatrices(cam.projectionMatrix, cam.matrixWorldInverse));
    put(f.intersectsSprite(a) ? 1 : 0);
    const mesh = new Mesh(morphing(r, true), new FlatMaterial());
    mesh.position.copy(v3(r)); mesh.updateMatrixWorld();
    put(f.intersectsObject(mesh) ? 1 : 0);
  },
  "lit.scene.instances": (r) => {
    const count = 1 + Math.floor(r() * 5);
    const g = morphing(r, r() < 0.5);
    const m = new Instances(g, new FlatMaterial(), count);
    PN(m); put(m.morphTargetInfluences === undefined ? 0 : 1, m.count);
    for (let i = 0; i < m.instanceMatrix.array.length; i += 1) put(m.instanceMatrix.array[i]!);
    for (let i = 0; i < count; i += 1) { const x = m4(r); m.setMatrixAt(i, x); }
    const at = new Matrix4();
    for (let i = 0; i < count; i += 1) { m.getMatrixAt(i, at); PM(at); }
    m.computeBoundingBox(); m.computeBoundingSphere();
    P3(m.boundingBox!.min); P3(m.boundingBox!.max); P3(m.boundingSphere!.center); put(m.boundingSphere!.radius);
    const hex = pick(r, COLORS);
    m.setColorAt(0, new Color(hex));
    for (let i = 0; i < m.instanceColor!.array.length; i += 1) put(m.instanceColor!.array[i]!);
    const c = new Color(); m.getColorAt(0, c); PC(c);
    const one = new Mesh(g, new FlatMaterial());
    one.morphTargetInfluences![0] = r(); one.morphTargetInfluences![1] = r();
    m.setMorphAt(count - 1, one);
    const data = m.morphTexture!.image.data as Float32Array;
    PT(m.morphTexture!);
    for (let i = 0; i < data.length; i += 1) put(data[i]!);
    const back = new Mesh(g, new FlatMaterial());
    m.getMorphAt(count - 1, back); put(...back.morphTargetInfluences!);
    const k = m.clone();
    PN(k); put(k.count, k.morphTexture !== null ? 1 : 0, k.instanceColor!.array[0]!, k.boundingSphere!.radius);
    let disposed = 0;
    m.addEventListener("dispose", () => { disposed += 1; });
    m.dispose(); put(disposed, m.morphTexture === null ? 1 : 0);
    PN(new Instances(undefined, undefined, 2));
  },
  "lit.scene.stage": (r) => {
    const s = new Stage();
    PN(s);
    s.background = new Color(pick(r, COLORS));
    s.environment = new Texture();
    s.fog = r() < 0.5 ? new Fog(0x112233, 2, 3) : new FogExp2(0x445566, 0.5);
    s.fog.name = "mist";
    s.backgroundBlurriness = r(); s.backgroundIntensity = r(); s.environmentIntensity = r();
    s.backgroundRotation.set(r(), r(), r()); s.environmentRotation.set(r(), r(), r(), "YXZ");
    s.overrideMaterial = new FlatMaterial();
    s.add(new Group());
    const c = s.clone(false);
    PN(c);
    PC(c.background as Color); PS(c.environment!.uuid); PS(c.environment!.source.uuid);
    PC(c.fog!.color); PS(c.fog!.name);
    put(c.backgroundBlurriness, c.backgroundIntensity, c.environmentIntensity, c.backgroundRotation.x, c.environmentRotation.z);
    PMAT(c.overrideMaterial!);
    PN(s.clone());
    PC(new Fog().color); put(new Fog().near, new Fog().far, new FogExp2().density);
  },
};

export const LIT_SCENE_OPS: Record<string, Op> = Object.fromEntries(Object.entries(SWEEPS).map(([name, fn]) => [name, ([seed, count]) => {
  const r = drawer(uOf(seed!));
  OUT = [];
  reseed(uOf(seed!));
  for (let i = 0; i < uOf(count!); i += 1) fn(r);
  return [sha(new Float64Array(OUT))];
}] as [string, Op]));
