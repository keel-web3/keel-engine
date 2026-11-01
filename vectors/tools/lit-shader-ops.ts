// packages/lit's shaders and the pure logic of src/gl: what native/keel/test/vectors/lit_shader_ops.cpp is held to. A build runs the real
// TS assembly against a stand-in for WebGL that only records what gl.shaderSource is handed; the digests are of those bytes.

import { createHash } from "node:crypto";
import { Vector3, reseed } from "./lit-ops.ts";
import { Color } from "../../packages/lit/src/math/Color.ts";
import { Matrix3 } from "../../packages/lit/src/math/Matrix3.ts";
import { Matrix4 } from "../../packages/lit/src/math/Matrix4.ts";
import { Vector2 } from "../../packages/lit/src/math/Vector2.ts";
import { Attribute, InstanceAttribute } from "../../packages/lit/src/core/Attribute.ts";
import { Geometry } from "../../packages/lit/src/core/Geometry.ts";
import { Node } from "../../packages/lit/src/core/Node.ts";
import { Texture } from "../../packages/lit/src/texture/Texture.ts";
import { Material } from "../../packages/lit/src/material/Material.ts";
import { FlatMaterial } from "../../packages/lit/src/material/FlatMaterial.ts";
import { LitMaterial } from "../../packages/lit/src/material/LitMaterial.ts";
import { ToonMaterial } from "../../packages/lit/src/material/ToonMaterial.ts";
import { BillboardMaterial } from "../../packages/lit/src/material/BillboardMaterial.ts";
import { DepthMaterial } from "../../packages/lit/src/material/DepthMaterial.ts";
import { DistanceMaterial } from "../../packages/lit/src/material/DistanceMaterial.ts";
import { CustomMaterial } from "../../packages/lit/src/material/CustomMaterial.ts";
import { Mesh } from "../../packages/lit/src/scene/Mesh.ts";
import { Billboard } from "../../packages/lit/src/scene/Billboard.ts";
import { Instances } from "../../packages/lit/src/scene/Instances.ts";
import { PerspectiveCamera } from "../../packages/lit/src/scene/PerspectiveCamera.ts";
import { AmbientLight, SkyLight } from "../../packages/lit/src/scene/Light.ts";
import { SunLight } from "../../packages/lit/src/scene/SunLight.ts";
import { CHUNKS, PREFIX_CHUNKS } from "../../packages/lit/src/shader/chunks.ts";
import { LIBRARY } from "../../packages/lit/src/shader/library.ts";
import { createPrograms } from "../../packages/lit/src/gl/programs.ts";
import { resolveIncludes } from "../../packages/lit/src/gl/program.ts";
import { createCubeMaps } from "../../packages/lit/src/gl/cube-maps.ts";
import { createCubeUVMaps } from "../../packages/lit/src/gl/cube-uv-maps.ts";
import { createLights } from "../../packages/lit/src/gl/lights.ts";
import { painterSortStable, reversePainterSortStable } from "../../packages/lit/src/gl/render-lists.ts";
import { createUniforms, StructuredUniform, PureArrayUniform } from "../../packages/lit/src/gl/uniforms.ts";
import { drawer } from "./maths-ops.ts";
import { s, sOf, uOf, type Op } from "./tokens.ts";

type R = () => number;
const hex = (text: string): string => createHash("sha256").update(text, "utf8").digest("hex");
let LOG = "";
const say = (...v: Array<string | number>): void => { LOG += `${v.join(" ")}\n`; };

const pick = <T>(r: R, list: readonly T[]): T => list[Math.floor(r() * list.length)]!;
const chance = (r: R, p = 0.5): boolean => r() < p;
const whole = (r: R, n: number): number => Math.floor(r() * n);

const makeMaterial = (kind: number): Material => [() => new FlatMaterial(), () => new LitMaterial(), () => new ToonMaterial(), () => new BillboardMaterial(), () => new DepthMaterial(), () => new DistanceMaterial(), () => new CustomMaterial()][kind]!();
const MAPS = ["map", "aoMap", "lightMap", "bumpMap", "normalMap", "displacementMap", "emissiveMap", "metalnessMap", "roughnessMap", "specularMap", "gradientMap", "alphaMap"] as const;

interface Draw { kind: number; args: Args; material: Material; object: Node }
interface Args {
  precision: string; own: string | null; max: string; vt: boolean; log: boolean; rev: boolean; target: boolean; output: "srgb" | "linear"; tone: string; fog: number; dir: number; hemi: number; dirShadows: number;
  planes: number; inter: number; shadow: boolean; type: string; clip: boolean; multi: boolean;
}

function draw(r: R): Draw {
  const kind = whole(r, 7);
  const material = makeMaterial(kind);
  const own = pick(r, [null, null, "highp", "mediump", "lowp"]);
  const values: Record<string, unknown> = {};
  for (const name of MAPS) {
    const on = chance(r, 0.3), channel = whole(r, 4);
    if (on) { const t = new Texture(); t.channel = channel; values[name] = t; }
  }
  const envKind = whole(r, 4), mips = 4 + whole(r, 6);
  if (envKind > 0 && kind <= 1) {
    const t = new Texture({ width: 16, height: 2 ** mips });
    t.mapping = envKind === 1 ? "uv" : envKind === 2 ? "cube-uv-reflection" : kind === 0 ? "cube-reflection" : "cube-uv-reflection";
    values["envMap"] = t;
  }
  values["alphaTest"] = chance(r) ? 0 : 0.5;
  const flags = ["alphaHash", "vertexColors", "transparent", "dithering", "premultipliedAlpha", "alphaToCoverage", "flatShading", "wireframe", "sizeAttenuation", "fog"];
  for (const f of flags) { const on = chance(r); values[f] = on; }
  values["toneMapped"] = chance(r, 0.8);
  values["side"] = pick(r, ["front", "back", "both"]);
  values["blending"] = pick(r, ["normal", "additive"]);
  values["normalMapType"] = pick(r, ["tangent", "object"]);
  values["combine"] = pick(r, ["multiply", "mix", "add"]);
  values["depthPacking"] = pick(r, ["basic", "rgba"]);
  values["name"] = pick(r, ["", "wood", "bark"]);
  material.setValues(values as never);
  if (own !== null) (material as { precision: unknown }).precision = own;
  const version = pick(r, [null, null, "300 es"]), clipExt = chance(r), multiExt = chance(r), bare = chance(r);
  if (material instanceof CustomMaterial) {
    material.vertexShader = "#include <common>\nvoid main() { gl_Position = vec4( position, NUM_DIR_LIGHTS ); }\n";
    material.fragmentShader = "#pragma unroll_loop_start\nfor ( int i = 0; i < 3; i ++ ) {\n  x[ i ] += UNROLLED_LOOP_INDEX;\n}\n#pragma unroll_loop_end\nvoid main() { gl_FragColor = vec4( NUM_HEMI_LIGHTS ); }\n";
    material.defines = bare ? {} as never : { ALPHA: "1", BETA: "two" } as never;
    (material as { glslVersion: unknown }).glslVersion = version;
    material.extensions = { clipCullDistance: clipExt, multiDraw: multiExt } as never;
  }
  const g = new Geometry();
  const position = new Attribute(new Float32Array(9), 3);
  g.setAttribute("position", position);
  const tangent = chance(r), colors = whole(r, 3), morphP = chance(r, 0.3), morphN = chance(r, 0.2), morphC = chance(r, 0.1), objectKind = whole(r, 3);
  if (tangent) g.setAttribute("tangent", new Attribute(new Float32Array(12), 4));
  if (colors > 0) g.setAttribute("color", new Attribute(new Float32Array(colors === 1 ? 9 : 12), colors === 1 ? 3 : 4));
  if (morphP) g.morphAttributes.position = [new Attribute(new Float32Array(9), 3)];
  if (morphN) g.morphAttributes.normal = [new Attribute(new Float32Array(9), 3), new Attribute(new Float32Array(9), 3)];
  if (morphC) g.morphAttributes.color = [new Attribute(new Float32Array(9), 3)];
  let object: Node;
  if (kind === 3) object = new Billboard(material as BillboardMaterial);
  else if (objectKind === 0) object = new Mesh(g, material);
  else {
    const i = new Instances(g, material, 2);
    if (objectKind === 2) i.setColorAt(0, new Color(1, 0, 0));
    object = i;
  }
  const args: Args = {
    precision: pick(r, ["highp", "mediump"]), own, max: pick(r, ["highp", "mediump", "lowp"]), vt: chance(r, 0.8), log: chance(r, 0.2), rev: chance(r, 0.2), target: chance(r, 0.2),
    output: pick(r, ["srgb", "linear"]), tone: pick(r, ["none", "linear", "reinhard", "cineon", "aces-filmic", "agx", "neutral", "custom"]), fog: whole(r, 3), dir: whole(r, 4), hemi: whole(r, 3), dirShadows: 0,
    planes: whole(r, 4), inter: 0, shadow: chance(r), type: pick(r, ["basic", "pcf", "pcf-soft", "vsm"]), clip: chance(r), multi: chance(r),
  };
  args.dirShadows = whole(r, args.dir + 1);
  args.inter = whole(r, args.planes + 1);
  return { kind, args, material, object };
}

function build(d: Draw): { vertex: string; fragment: string; key: string } {
  const sources: string[] = [];
  const gl = new Proxy({}, { get: (_t, k) => (k === "shaderSource" ? (_s: unknown, text: string) => { sources.push(text); } : () => ({})) }) as unknown as WebGL2RenderingContext;
  const a = d.args;
  const renderer = {
    getContext: () => gl, getRenderTarget: () => (a.target ? { isXRRenderTarget: false } : null), state: { buffers: { depth: { getReversed: () => a.rev } } }, toneMapping: a.tone, outputColorSpace: a.output,
    shadowMap: { enabled: a.shadow, type: a.type }, debug: { checkShaderErrors: false },
  };
  const has = (name: string): boolean => (name === "WEBGL_clip_cull_distance" ? a.clip : name === "WEBGL_multi_draw" ? a.multi : false);
  const order = ["lowp", "mediump", "highp"];
  const capabilities = { precision: a.precision, logarithmicDepthBuffer: a.log, vertexTextures: a.vt, getMaxPrecision: (p: string) => (order.indexOf(p) > order.indexOf(a.max) ? a.max : p) };
  const programs = createPrograms(renderer as never, createCubeMaps(null) as never, createCubeUVMaps(null) as never, { has } as never, capabilities as never, {} as never, { numPlanes: a.planes, numIntersection: a.inter } as never);
  const fill = (n: number): null[] => new Array<null>(n).fill(null);
  const lights = { directional: fill(a.dir), point: [], spot: [], spotLightMap: [], rectArea: [], hemi: fill(a.hemi), directionalShadowMap: fill(a.dirShadows), pointShadowMap: [], spotShadowMap: [], numSpotLightShadowsWithMaps: 0, numLightProbes: 0 };
  const scene = { fog: a.fog === 0 ? null : a.fog === 1 ? {} : { isFogExp2: true }, environment: null };
  (d.material as { customProgramCacheKey: unknown }).customProgramCacheKey = () => "own";
  const parameters = programs.getParameters(d.material as never, lights as never, a.shadow ? [{}] : [], scene as never, d.object as never);
  const key = programs.getProgramCacheKey(parameters);
  programs.acquireProgram(parameters, key);
  return { vertex: sources[0]!, fragment: sources[1]!, key };
}

const BANNED = new Set(["sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "pow", "exp", "log", "exp2", "log2", "sqrt", "inversesqrt", "dFdx", "dFdy", "fwidth", "texture", "texture2D", "textureCube", "textureLod", "textureGrad", "textureProj", "textureProjLod", "textureProjGrad", "textureOffset", "texelFetch", "texture2DLodEXT", "textureCubeLodEXT", "texture2DGradEXT", "textureCubeGradEXT", "texture2DProj", "texture2DProjLodEXT", "texture2DProjGradEXT"]);
export function bannedIn(glsl: string, out: Map<string, number>): void {
  const text = glsl.replace(/\/\/[^\n]*|\/\*[\s\S]*?(?:\*\/|$)/g, (m) => (m.startsWith("/*") ? " " : ""));
  for (const m of text.matchAll(/\b([A-Za-z_0-9]+)[ \t]*\(/g)) if (BANNED.has(m[1]!)) out.set(m[1]!, (out.get(m[1]!) ?? 0) + 1);
}
export function programBanned(name: string): Map<string, number> {
  const p = LIBRARY[name as keyof typeof LIBRARY], out = new Map<string, number>();
  bannedIn(resolveIncludes(p.vertexShader), out);
  bannedIn(resolveIncludes(p.fragmentShader), out);
  return new Map([...out].sort(([a], [b]) => (a < b ? -1 : 1)));
}

function sayUniforms(name: string): void {
  const u = LIBRARY[name as keyof typeof LIBRARY].uniforms();
  for (const k of Object.keys(u)) {
    const v = u[k]!.value as { kind?: string; value?: number | number[] } | number | null;
    const shape = u[k]!.properties === undefined ? "" : JSON.stringify(u[k]!.properties);
    if (v === null) say(k, "null", shape);
    else if (typeof v === "number") say(k, v, shape);
    else if (v.kind === "color") { const c = new Color(v.value as number); say(k, c.r, c.g, c.b, shape); }
    else if (v.kind === "mat3") say(k, ...new Matrix3().elements, shape);
    else if (v.kind === "mat4") say(k, ...new Matrix4().elements, shape);
    else if (v.kind === "list") say(k, "list", shape);
    else say(k, ...(v.value as number[]), shape);
  }
}

const sweeps: Record<string, (r: R) => void> = {
  "lit.shader.build": (r) => { const d = draw(r); const b = build(d); say(d.kind, hex(b.vertex), hex(b.fragment), hex(b.key)); },
  "lit.shader.order": (r) => {
    const items = Array.from({ length: 12 }, (_, id) => { const groupOrder = whole(r, 2), renderOrder = whole(r, 3), m = whole(r, 3), z = whole(r, 4); return { id, material: { id: m }, groupOrder, renderOrder, z }; });
    say(...[...items].sort(painterSortStable as never).map((x) => x.id));
    say(...[...items].sort(reversePainterSortStable as never).map((x) => x.id));
  },
  "lit.shader.lights": (r) => {
    const lights = createLights({ has: () => false } as never);
    const nodes: Node[] = [];
    const n = 1 + whole(r, 6);
    for (let i = 0; i < n; i += 1) {
      const k = whole(r, 3), a = r(), cast = chance(r), x = r(), y = r(), z = r();
      const node = k === 0 ? new AmbientLight(0x336699, a) : k === 1 ? new SkyLight(0xff0000, 0x00ff00, a) : new SunLight(0xabcdef, a);
      node.castShadow = cast;
      node.position.set(x, y, z);
      node.updateMatrixWorld();
      if (node instanceof SunLight) { node.shadow.bias = a; node.shadow.mapSize.set(256, 128); node.target.updateMatrixWorld(); }
      nodes.push(node);
    }
    const cam = new PerspectiveCamera();
    cam.position.set(r(), r(), r());
    cam.updateMatrixWorld();
    lights.setup(nodes as never);
    lights.setupView(nodes as never, cam);
    const t = lights.state;
    say(t.version, ...t.ambient);
    const h = t.hash;
    say(h.directionalLength, h.pointLength, h.spotLength, h.rectAreaLength, h.hemiLength, h.numDirectionalShadows, h.numPointShadows, h.numSpotShadows, h.numSpotMaps, h.numLightProbes);
    for (const d of t.directional) say(d.direction.x, d.direction.y, d.direction.z, d.color.r, d.color.g, d.color.b);
    for (const d of t.hemi) say(d.direction.x, d.direction.y, d.direction.z, d.skyColor.r, d.groundColor.g);
    for (const d of t.directionalShadow) say(d.shadowIntensity, d.shadowBias, d.shadowNormalBias, d.shadowRadius, d.shadowMapSize.x, d.shadowMapSize.y);
  },
};

const NAMES = ["diffuse", "uvs[0]", "directionalLights[0].direction", "directionalLights[0].color", "directionalLights[1].direction", "directionalLights[1].color", "hemi[0].sky[0]", "hemi[0].sky[1]", "hemi[1].a.b", "m[2][3]", "bones[0]"];
function tree(n: { seq: unknown[] }, depth: number): void {
  for (const u of n.seq as Array<{ id: string | number; seq?: unknown[] }>) {
    say(depth, u.id, typeof u.id === "number" ? "index" : "name", u instanceof StructuredUniform ? "structured" : u instanceof PureArrayUniform ? "array" : "single");
    if (u instanceof StructuredUniform) tree(u, depth + 1);
  }
}

export const LIT_SHADER_OPS: Record<string, Op> = {
  ...Object.fromEntries(Object.entries(sweeps).map(([name, fn]) => [name, ([seed, count]) => {
    const r = drawer(uOf(seed!));
    LOG = "";
    reseed(uOf(seed!));
    for (let i = 0; i < uOf(count!); i += 1) fn(r);
    return [s(hex(LOG))];
  }] as [string, Op])),
  "lit.shader.chunk": ([name]) => [s(hex(CHUNKS[sOf(name!)]!))],
  "lit.shader.prefix": ([name]) => [s(hex(PREFIX_CHUNKS[sOf(name!)]!))],
  "lit.shader.program": ([name]) => {
    const p = LIBRARY[sOf(name!) as keyof typeof LIBRARY];
    return [s(hex(p.vertexShader)), s(hex(p.fragmentShader))];
  },
  "lit.shader.uniforms": ([name]) => { LOG = ""; sayUniforms(sOf(name!)); return [s(hex(LOG))]; },
  "lit.shader.banned": ([name]) => [s([...programBanned(sOf(name!))].map(([k, v]) => `${k}:${v}`).join(" "))],
  "lit.shader.tree": () => {
    const gl = { ACTIVE_UNIFORMS: 1, getProgramParameter: () => NAMES.length, getActiveUniform: (_p: unknown, i: number) => ({ name: NAMES[i]!, type: 0x1406, size: 1 }), getUniformLocation: () => ({}) };
    LOG = "";
    tree(createUniforms(gl as never, {} as never), 0);
    return [s(hex(LOG))];
  },
};
export const LIT_SHADER_NAMES = { chunks: Object.keys(CHUNKS), prefixes: Object.keys(PREFIX_CHUNKS), programs: Object.keys(LIBRARY) };
