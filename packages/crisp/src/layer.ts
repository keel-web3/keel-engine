// The crisp layer on keel/lit: a second draw of the importance surfaces at output resolution, into its own
// colour + depth target, that the piece's composite lays over its stylized frame (CRISP_COMPOSITE_GLSL).
//
// The frame, with a plan from planCrisp():
//
//   crisp.setPlan(plan)                       uniforms and the target's size
//   renderer.setRenderTarget(scene); draw     the scene pass: importance surfaces write CRISP_CODE
//   crisp.render(stage, camera)               the crisp pass: only the crisp camera layer, uCrispPass = 1
//   stylize (crispExempt(alpha) skips them)   the piece's own pass, at the scene's size
//   composite: crispComposite(col, uv)        crisp.bind(material.uniforms, scene, camera) sets its inputs
//
// Marking: markImportance(node, "text") puts a node's meshes on the crisp layer and makes their keel/lit
// materials importance surfaces (crispMaterial); markCrispParts(root) does it for meshes whose vertices
// carry their own class (the `crisp` attribute: lettering merged into a body). A CustomMaterial a piece
// writes itself takes CRISP_GLSL and crispUniformsFor(class) instead.

import { Attribute, Color, CustomMaterial, DepthTexture, Geometry, Mesh, OrthoCamera, RenderTarget, Stage, graphRevision } from "@keel-engine/lit";
import type { LitRenderer, Material, Node, Texture, CompileShader } from "@keel-engine/lit";
import { CRISP_COMPOSITE_GLSL, CRISP_DECODE_GLSL, CRISP_FRAGMENT_GLSL, CRISP_GLSL } from "./glsl.ts";
import { IMPORTANCE_CLASSES, importanceOfPart, importanceRank, isImportance } from "./importance.ts";
import type { Importance, ImportanceTable } from "./importance.ts";
import type { CrispPlan } from "./ladder.ts";

/** The camera layer the crisp pass draws (importance meshes are on it as well as on their own). */
export const CRISP_LAYER = 5;

/** The uniforms every importance surface shares by reference (createCrispUniforms; the layer updates them). */
export interface CrispUniforms {
  readonly uCrispPass: { value: number };
  readonly uCrispPassPx: { value: number };
  readonly uCrispScenePx: { value: number };
  readonly uCrispRules: { value: Float32Array };
}

export function createCrispUniforms(): CrispUniforms {
  const rules = new Float32Array(IMPORTANCE_CLASSES.length * 4);
  return { uCrispPass: { value: 0 }, uCrispPassPx: { value: 1 }, uCrispScenePx: { value: 1 }, uCrispRules: { value: rules } };
}

/** Copy a plan into shared uniforms (the scene pass's values: passPx = scenePx). */
export function applyPlan(u: CrispUniforms, plan: CrispPlan): void {
  u.uCrispPass.value = 0;
  u.uCrispPassPx.value = plan.scenePx;
  u.uCrispScenePx.value = plan.scenePx;
  u.uCrispRules.value.set(plan.ruleData);
}

/**
 * A CustomMaterial's uniforms for an importance surface of class `c` (spread into its `uniforms`): the shared
 * ones by reference, plus its class code and feature size (metres; 0: judged by its route alone).
 */
export function crispUniformsFor(u: CrispUniforms, c: Importance, featureM = 0): Record<string, { value: unknown }> {
  return { ...u, uCrispClass: { value: importanceRank(c) }, uCrispFeature: { value: featureM } };
}

interface ImportanceData { readonly importance: Importance; readonly featureM: number }
const PATCHED = new WeakMap<object, { uCrispClass: { value: number }; uCrispFeature: { value: number } }>();

/**
 * Make a keel/lit material (LitMaterial, ToonMaterial, FlatMaterial...) an importance surface of class `c`: its
 * fragment ends with crispMasked(colour, class, feature px). Idempotent; a second call changes the class and
 * feature. Its program is shared by every patched material (the class is a uniform).
 */
export function crispMaterial<M extends Material>(material: M, u: CrispUniforms, c: Importance, featureM = 0): M {
  const own = PATCHED.get(material);
  if (own) { own.uCrispClass.value = importanceRank(c); own.uCrispFeature.value = featureM; return material; }
  const mine = { uCrispClass: { value: importanceRank(c) }, uCrispFeature: { value: featureM } };
  PATCHED.set(material, mine);
  const before = material.onCompile.bind(material);
  const key = material.customProgramCacheKey.bind(material);
  material.onCompile = (shader: CompileShader, renderer: unknown): void => {
    before(shader, renderer);
    Object.assign(shader.uniforms, u, mine);
    shader.vertexShader = injectVertex(shader.vertexShader);
    shader.fragmentShader = injectFragment(shader.fragmentShader);
  };
  material.customProgramCacheKey = (): string => `${key()}|keel/crisp@1`;
  material.needsUpdate = true;
  return material;
}

const VERT_HEAD = `${CRISP_GLSL}\nvarying vec3 vCrispWorld;\n`;
const FRAG_HEAD = `${CRISP_GLSL}\n${CRISP_FRAGMENT_GLSL}\nuniform float uCrispClass; uniform float uCrispFeature;\nvarying vec3 vCrispWorld;\n`;
function lastBrace(src: string): number {
  const i = src.lastIndexOf("}");
  if (i < 0) throw new Error("keel/crisp: a shader without a main()");
  return i;
}
function afterVersion(src: string, head: string): string {
  // (keep a #version line first; keel/lit's built-ins have none, a piece's GLSL 3 source may)
  const m = /^\s*#version[^\n]*\n/.exec(src);
  return m ? m[0] + head + src.slice(m[0].length) : head + src;
}
function injectVertex(src: string): string {
  const i = lastBrace(src);
  const body = `{ vec4 crispW = vec4(position, 1.0);
#ifdef USE_INSTANCING
  crispW = instanceMatrix * crispW;
#endif
  vCrispWorld = (modelMatrix * crispW).xyz; }\n`;
  return afterVersion(src.slice(0, i) + body + src.slice(i), VERT_HEAD);
}
function injectFragment(src: string): string {
  const i = lastBrace(src);
  return afterVersion(src.slice(0, i) + "  gl_FragColor = crispMasked(gl_FragColor.rgb, uCrispClass, crispMetrePx(vCrispWorld, uCrispFeature));\n" + src.slice(i), FRAG_HEAD);
}

/**
 * Mark a node (and everything under it) as `c`: its meshes join the crisp layer, and their keel/lit materials
 * become importance surfaces (CustomMaterials are left to the piece: give them CRISP_GLSL and crispUniformsFor).
 * `featureM` is the size of what must stay legible (a glyph's cap height, an eye), in metres; 0 judges by the
 * route alone. Recipes call this on the parts their importance table names (importanceOfPart).
 */
export function markImportance(node: Node, c: Importance, u: CrispUniforms, options: { readonly featureM?: number; readonly layer?: number } = {}): void {
  if (!isImportance(c)) throw new RangeError(`unknown importance ${String(c)}`);
  const layer = options.layer ?? CRISP_LAYER, featureM = options.featureM ?? 0;
  node.traverse((o) => {
    o.userData.importance = { importance: c, featureM } satisfies ImportanceData;
    const mesh = o as Partial<Mesh>;
    if (!mesh.isMesh || !mesh.material) return;
    o.layers.enable(layer);
    const ms = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
    for (const m of ms as Material[]) if (!(m as Partial<CustomMaterial>).isShaderMaterial) crispMaterial(m, u, c, featureM);
  });
}

/**
 * A recipe's importance table applied to what it built: every node is a part named by its `name` (the engine's
 * dotted part names, "sign.text", "head.eye.L"), and takes its class by importanceOfPart (longest named prefix;
 * `hints` adds IMPORTANCE_HINTS). Nodes of a class above normal (or background, which is recorded only) are
 * marked; `featureM(node, class)` gives the size that must stay legible. Returns how many nodes each class took.
 */
export function applyImportance(root: Node, table: ImportanceTable, u: CrispUniforms, options: { readonly hints?: boolean; readonly layer?: number; readonly featureM?: (node: Node, c: Importance) => number } = {}): Readonly<Record<Importance, number>> {
  const counts = Object.fromEntries(IMPORTANCE_CLASSES.map((c) => [c, 0])) as Record<Importance, number>;
  const hits: [Node, Importance][] = [];
  root.traverse((o) => {
    if (!o.name) return;
    const c = importanceOfPart(o.name, table, options.hints ? { hints: true } : {});
    if (c === "normal") return;
    hits.push([o, c]);
  });
  // (outermost first, so a named child overrides the part it hangs on)
  for (const [o, c] of hits) {
    counts[c] += 1;
    if (c === "background") { o.userData.importance = { importance: c, featureM: 0 } satisfies ImportanceData; continue; }
    markImportance(o, c, u, { featureM: options.featureM?.(o, c) ?? 0, ...(options.layer === undefined ? {} : { layer: options.layer }) });
  }
  return counts;
}

/** The importance a node was marked with (markImportance), if any. */
export function importanceOf(node: Node): Importance | null {
  const d = node.userData.importance as Partial<ImportanceData> | undefined;
  return d && isImportance(d.importance) ? d.importance : null;
}

const partsSeen = new WeakMap<object, boolean>();
const partsRootRev = new WeakMap<object, number>();
/**
 * Put every mesh under `root` whose geometry has a `crisp` attribute carrying a class above normal on the crisp
 * layer (once per geometry; O(1) when the scene graph has not changed since the last call).
 */
export function markCrispParts(root: Node, layer = CRISP_LAYER): void {
  const rev = graphRevision() * 32 + layer;
  if (partsRootRev.get(root) === rev) return;
  const normal = importanceRank("normal");
  root.traverse((o) => {
    const g = (o as Partial<Mesh>).geometry as Geometry | undefined;
    if (!g) return;
    let has = partsSeen.get(g);
    if (has === undefined) {
      has = false;
      const a = g.getAttribute("crisp") as Attribute | undefined;
      if (a && a.itemSize === 2) { const arr = a.array as ArrayLike<number>; for (let i = 0; i < arr.length; i += 2) if (arr[i]! > normal + 0.5) { has = true; break; } }
      partsSeen.set(g, has);
    }
    if (has) o.layers.enable(layer);
  });
  partsRootRev.set(root, rev);
}

const guardRootRev = new WeakMap<object, number>();
/** Translucent layers that are not veils must leave the scene's code alone: their alpha blends with MAX. */
export function guardCrispAlpha(root: Node): void {
  const rev = graphRevision();
  if (guardRootRev.get(root) === rev) return;
  root.traverse((o) => {
    const mm = (o as Partial<Mesh>).material;
    if (!mm) return;
    for (const m of (Array.isArray(mm) ? mm : [mm]) as Material[]) {
      if (!m.transparent || (m.blending !== "normal" && m.blending !== "add")) continue;
      m.blendSrc = m.premultipliedAlpha ? "one" : "src-alpha";
      m.blendDst = m.blending === "add" ? "one" : "one-minus-src-alpha";
      m.blendEquation = "add";
      m.blendEquationAlpha = "max"; m.blendSrcAlpha = "one"; m.blendDstAlpha = "one";
      m.blending = "custom";
    }
  });
  guardRootRev.set(root, rev);
}

export interface CrispLayerOptions {
  /** The camera layer it draws (default CRISP_LAYER). */
  readonly layer?: number;
  /** Shared uniforms (default: its own; hand them to the materials). */
  readonly uniforms?: CrispUniforms;
  /** Colour target type (default "half": the layer is linear HDR, as the scene's). */
  readonly type?: "half" | "float" | "u8";
}

export interface CameraLike { layers: { mask: number }; near: number; far: number; isOrthographicCamera?: boolean }

export interface CrispLayer {
  readonly uniforms: CrispUniforms;
  readonly layer: number;
  /** The target (null until a plan with a crisp layer). */
  readonly target: RenderTarget | null;
  /** The plan this frame: sets the uniforms and (re)allocates the target when its size or filter changes. */
  setPlan(plan: CrispPlan): void;
  /** Draw the crisp layer (the renderer's current target is restored after). No-op without a target. */
  render(stage: Stage, camera: CameraLike): void;
  /** Set a composite's inputs (CRISP_COMPOSITE_GLSL uniforms) for this frame. */
  bind(uniforms: Record<string, { value: unknown }>, scene: RenderTarget, camera: CameraLike, options?: { readonly veils?: boolean; readonly exposure?: number }): void;
  /** Bytes the crisp target holds (colour + depth), for the piece's budget report. */
  readonly bytes: number;
  dispose(): void;
}

export function createCrispLayer(renderer: Pick<LitRenderer, "setRenderTarget" | "getRenderTarget" | "render" | "clear" | "getClearColor" | "getClearAlpha" | "setClearColor" | "autoClear">, options: CrispLayerOptions = {}): CrispLayer {
  const u = options.uniforms ?? createCrispUniforms();
  const layer = options.layer ?? CRISP_LAYER, type = options.type ?? "half";
  let target: RenderTarget | null = null, key = "", plan: CrispPlan | null = null;
  const _cc = new Color();
  const free = (): void => { if (target) { target.depthTexture?.dispose(); target.dispose(); target = null; key = ""; } };
  return {
    uniforms: u,
    layer,
    get target() { return target; },
    get bytes() { return target ? target.width * target.height * ((type === "u8" ? 4 : type === "half" ? 8 : 16) + 4) : 0; },
    setPlan(p) {
      plan = p;
      applyPlan(u, p);
      if (!p.crisp) { free(); return; }
      const [w, h] = p.crisp, k = `${w}x${h}/${p.crispFilter}`;
      if (k === key) return;
      free();
      key = k;
      target = new RenderTarget(w, h, {
        type, minFilter: p.crispFilter, magFilter: p.crispFilter, depthBuffer: true, generateMipmaps: false, wrapS: "clamp", wrapT: "clamp",
        depthTexture: new DepthTexture(w, h),
      });
    },
    render(stage, camera) {
      if (!target || !plan) return;
      const was = renderer.getRenderTarget(), mask = camera.layers.mask, bg = stage.background;
      const cc = renderer.getClearColor(_cc), ca = renderer.getClearAlpha(), auto = renderer.autoClear;
      const prevWorldAuto = stage.matrixWorldAutoUpdate;
      camera.layers.mask = (1 << layer) >>> 0;
      stage.background = null;
      // The scene pass already updated every world matrix this frame; reuse them without traversing the full graph again.
      stage.matrixWorldAutoUpdate = false;
      u.uCrispPass.value = 1; u.uCrispPassPx.value = plan.crispPx;
      renderer.setRenderTarget(target);
      renderer.setClearColor(0x000000, 0);
      renderer.clear(true, true, false);
      renderer.autoClear = false;
      try { renderer.render(stage, camera, "crisp"); } finally {
        renderer.autoClear = auto;
        stage.matrixWorldAutoUpdate = prevWorldAuto;
        u.uCrispPass.value = 0; u.uCrispPassPx.value = plan.scenePx;
        camera.layers.mask = mask; stage.background = bg;
        renderer.setClearColor(cc, ca);
        renderer.setRenderTarget(was);
      }
    },
    bind(uniforms, scene, camera, o = {}) {
      const set = (name: string, value: unknown): void => { const slot = uniforms[name]; if (slot) slot.value = value; };
      set("tCrispScene", scene.texture);
      set("tCrispSceneDepth", scene.depthTexture);
      set("tCrispLayer", target ? target.texture : null);
      set("tCrispLayerDepth", target ? target.depthTexture : null);
      const lr = uniforms.uCrispLowRes?.value as number[] | undefined;
      if (Array.isArray(lr) && lr.length === 2) { lr[0] = scene.width; lr[1] = scene.height; }
      else set("uCrispLowRes", [scene.width, scene.height]);
      const cm = uniforms.uCrispCamera?.value as number[] | undefined;
      if (Array.isArray(cm) && cm.length === 4) { cm[0] = camera.near; cm[1] = camera.far; cm[2] = camera.isOrthographicCamera ? 1 : 0; cm[3] = target ? 1 : 0; }
      else set("uCrispCamera", [camera.near, camera.far, camera.isOrthographicCamera ? 1 : 0, target ? 1 : 0]);
      set("uCrispVeils", o.veils === false ? 0 : 1);
      set("uCrispExposure", o.exposure ?? 1);
    },
    dispose: free,
  };
}

/** The composite's uniforms (fresh), for a piece that pastes CRISP_COMPOSITE_GLSL into its own final pass. */
export function crispCompositeUniforms(): Record<string, { value: unknown }> {
  return {
    tCrispScene: { value: null }, tCrispSceneDepth: { value: null }, tCrispLayer: { value: null }, tCrispLayerDepth: { value: null },
    uCrispLowRes: { value: [1, 1] }, uCrispCamera: { value: [0.1, 1000, 0, 0] }, uCrispVeils: { value: 1 }, uCrispExposure: { value: 1 },
  };
}

const QUAD_VS = /* glsl */ `
varying vec2 vUv;
void main() { vUv = position.xy * 0.5 + 0.5; gl_Position = vec4(position.xy, 0.0, 1.0); }`;
const COMPOSITE_FS = /* glsl */ `
uniform sampler2D tStyled; uniform vec2 uStyledRes; uniform float uStyledNearest;
varying vec2 vUv;
${CRISP_DECODE_GLSL}
${CRISP_COMPOSITE_GLSL}
void main() {
  vec2 px = (floor(vUv * uStyledRes) + 0.5) / uStyledRes;
  vec3 col = texture2D(tStyled, mix(vUv, px, uStyledNearest)).rgb;
  gl_FragColor = vec4(crispComposite(col, vUv), 1.0);
}`;

export interface CrispComposite {
  readonly material: CustomMaterial;
  /**
   * Lay the crisp layer over `styled` (display colour at the scene's size) into `target` (null: the canvas).
   * `scene` is the scene pass's target (its alpha carries the codes, its depthTexture the depth).
   */
  render(styled: Texture, scene: RenderTarget, camera: CameraLike, target: RenderTarget | null, options?: { readonly nearest?: boolean; readonly veils?: boolean; readonly exposure?: number }): void;
  dispose(): void;
}

/**
 * A ready composite pass for a piece whose final pass is just "show the styled frame": the styled picture,
 * upscaled (nearest by default: whole scene pixels), with the crisp layer laid over it. A piece with its own
 * final pass pastes CRISP_DECODE_GLSL + CRISP_COMPOSITE_GLSL and calls crispComposite instead.
 */
export function createCrispComposite(renderer: Pick<LitRenderer, "setRenderTarget" | "render">, layer: CrispLayer): CrispComposite {
  const material = new CustomMaterial({
    vertexShader: QUAD_VS, fragmentShader: COMPOSITE_FS, depthTest: false, depthWrite: false, toneMapped: false,
    uniforms: { tStyled: { value: null }, uStyledRes: { value: [1, 1] }, uStyledNearest: { value: 1 }, ...crispCompositeUniforms() },
  });
  const g = new Geometry();
  g.setAttribute("position", new Attribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3));
  const mesh = new Mesh(g, material);
  mesh.frustumCulled = false;
  const stage = new Stage(), cam = new OrthoCamera(-1, 1, 1, -1, 0, 1);
  stage.add(mesh);
  return {
    material,
    render(styled, scene, camera, target, o = {}) {
      material.uniforms.tStyled!.value = styled;
      material.uniforms.uStyledRes!.value = [scene.width, scene.height];
      material.uniforms.uStyledNearest!.value = o.nearest === false ? 0 : 1;
      layer.bind(material.uniforms, scene, camera, { ...(o.veils === undefined ? {} : { veils: o.veils }), ...(o.exposure === undefined ? {} : { exposure: o.exposure }) });
      renderer.setRenderTarget(target);
      renderer.render(stage, cam);
    },
    dispose() { g.dispose(); material.dispose(); },
  };
}
