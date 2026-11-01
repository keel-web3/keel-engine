// Every shader bake links, by name, and what the Pixels rules say of each: read by native/tools/bake-shaders.ts (which writes
// native/keel/src/bake/shaders.inc) and held by native/keel/test/vectors/bake_shaders_ops.cpp. The sources the mesh and bloom passes
// keep private are taken from the link calls of the real passes, run against a GL that draws nothing.

import { createHash } from "node:crypto";
import { CAPSULE_GFS, CAPSULE_VS } from "../../packages/bake/src/capsule-shaders.ts";
import { SPRITE_DEPTH_GLSL } from "../../packages/bake/src/depth.ts";
import { createBloomPass } from "../../packages/bake/src/bloom.ts";
import { createMeshPass } from "../../packages/bake/src/draw-mesh.ts";
import { MESH_GFS, MESH_SHADOW_FS, MESH_VS } from "../../packages/bake/src/mesh.ts";
import { instancedMeshFragment, instancedMeshVertex } from "../../packages/bake/src/mesh-instances.ts";
import { LAYER_FS } from "../../packages/bake/src/paint-shader.ts";
import { BILLBOARD_FS, BILLBOARD_VS, FS, FX_FS, FX_VS, LAYER_VS, SWAY_FS, VS } from "../../packages/bake/src/sprite-shaders.ts";
import { SWAY_VS } from "../../packages/bake/src/sway.ts";
import { VOLUME_FS, VOLUME_VS } from "../../packages/bake/src/volumes.ts";
import { s, sOf, type Op } from "./tokens.ts";

function passSources(): Map<string, [string, string]> {
  const seen = new Map<string, [string, string]>();
  const link = (v: string, f: string, what: string) => { seen.set(what, [v, f]); return {} as WebGLProgram; };
  const gl = new Proxy({} as Record<string, unknown>, { get: (_, k: string) => (k[0]! >= "A" && k[0]! <= "Z" ? 1 : k === "getParameter" ? () => null : () => ({})) }) as unknown as WebGL2RenderingContext;
  createMeshPass({ gl, link, looks: () => null, size: () => [64, 64], pages: () => [null, null] }).setMesh("a", { positions: new Float32Array(3), normals: new Float32Array(3), attrs: new Float32Array(4), bodies: new Float32Array(3), indices: new Uint32Array(0) });
  const bloom = createBloomPass(gl, link), rows = [new Float64Array(128).fill(1)];
  for (const [cache, separable] of [[false, false], [true, false], [true, true]] as const) bloom.draw({}, {}, rows, 128, 128, 3, [0, 0, 128, 128], cache, separable);
  return seen;
}
const passes = passSources();
const stage = (what: string, i: 0 | 1): string => { const p = passes.get(what); if (!p) throw new Error(`no ${what}`); return p[i]; };

/** Every source, by the name its TS gives it. */
export const BAKE_SHADERS: Record<string, string> = {
  VS, FS, LAYER_VS, LAYER_FS, BILLBOARD_VS, BILLBOARD_FS, SWAY_VS, SWAY_FS, FX_VS, FX_FS, VOLUME_VS, VOLUME_FS, MESH_VS, MESH_GFS, MESH_SHADOW_FS, CAPSULE_VS, CAPSULE_GFS, SPRITE_DEPTH_GLSL,
  MESH_FS: stage("Mesh paint", 1), FULLSCREEN_VS: stage("Mesh paint", 0), BLOOM_VS: stage("Bloom direct", 0), BLOOM_FS: stage("Bloom direct", 1), CACHED_FS: stage("Bloom cached", 1), EMISSION_FS: stage("Bloom emission", 1),
  REDUCE_FS: stage("Bloom occupancy reduction", 1), MASK_FS: stage("Bloom tile mask", 1), HORIZONTAL_FS: stage("Bloom horizontal", 1), VERTICAL_FS: stage("Bloom vertical", 1),
};

const hex = (t: string): string => createHash("sha256").update(t, "utf8").digest("hex");
/** Level 1's built-ins, a source's own comments left out. */
const BANNED = ["sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "pow", "exp", "exp2", "log", "log2", "dFdx", "dFdy", "fwidth", "noise1", "noise2", "noise3", "noise4"];
const INEXACT = ["sqrt", "inversesqrt", "length", "distance", "normalize"];
const scan = (source: string, list: readonly string[]): string => {
  const code = source.replace(/\/\*[\s\S]*?\*\//g, " ").replace(/\/\/[^\n]*/g, " ");
  const parts: string[] = [];
  for (const name of list) { const n = [...code.matchAll(new RegExp(`(?<![A-Za-z0-9_.])${name}\\s*\\(`, "g"))].length; if (n) parts.push(`${name}:${n}`); }
  return parts.join(",");
};

export const BAKE_SHADERS_OPS: Record<string, Op> = {
  "shaders.names": () => [s(Object.keys(BAKE_SHADERS).sort().join(","))],
  "shaders.one": ([name]) => { const t = BAKE_SHADERS[sOf(name!)]!; return [s(hex(t)), s(scan(t, BANNED)), s(scan(t, INEXACT))]; },
  "shaders.instanced": () => [s(hex(instancedMeshVertex(MESH_VS))), s(hex(instancedMeshFragment(MESH_GFS))), s(hex(instancedMeshVertex(CAPSULE_VS))), s(hex(instancedMeshFragment(CAPSULE_GFS)))],
};
