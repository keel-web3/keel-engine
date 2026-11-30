// keel/crisp's worked example: a seeded night street of shop signs, a parked car with a modelled licence
// plate, and a bust, drawn through a piece-owned stylized post (low-resolution scene, posterize, Bayer
// dither, depth ink) at several rungs of the quality ladder, with and without importance. The recipe names
// its parts; its importance table says which carry meaning:
//
//   sign.text   text    the sign faces: atlas lettering, masked by the scene's code (crispMasked)
//   car.plate   text    modelled lettering, glyph pixels as boxes merged into the car (crispDepth, per vertex)
//   bust.face   face    eyes and mouth: protected in the scene, promoted when the scene's pixels are too coarse
//   far         background
//
// One sign sits behind a glass pane and one in smoke, so the composite's veils show. Presentation only: the
// seed decides the street (deterministic), Math is fine here. tools/crisp-sheet.mjs bundles this, renders
// it in headless Chrome and writes the sheet.

import {
  AmbientLight, Attribute, Color, CustomMaterial, CanvasTexture, DepthTexture, FlatMaterial, Geometry, Group, LitMaterial, Mesh, OrthoCamera,
  PerspectiveCamera, RenderTarget, Stage, SunLight, box, createLitRenderer, plane, sphere,
} from "@keel-engine/lit";
import type { LitRenderer } from "@keel-engine/lit";
import {
  CRISP_DECODE_GLSL, CRISP_FRAGMENT_GLSL, CRISP_GLSL, CRISP_LADDER, CRISP_VERTEX_GLSL, GLASS_VEIL, SMOKE_VEIL, applyImportance, crispAttribute,
  createCrispComposite, createCrispLayer, createCrispUniforms, crispUniformsFor, importanceRank, importanceRules, markCrispParts, planCrisp,
} from "../src/index.ts";
import type { CrispPlan, CrispRung, CrispUniforms, Importance, ImportanceTable } from "../src/index.ts";

// ---- the recipe

/** The street's importance table: what its parts mean (keel/crisp importanceOfPart). */
export const STREET_IMPORTANCE: ImportanceTable = { "sign.text": "text", "car.plate": "text", "bust.face": "face", far: "background" };

const WORDS = ["NOODLES", "OPEN 24H", "HOTEL KEEL", "EXIT 12", "PHARMACY", "RAMEN 8.50", "NO PARKING", "ARCADE", "LAUNDRY", "TICKETS", "BAR", "REPAIRS"];

function rng(seed: number): () => number {
  let s = seed >>> 0 || 1;
  return () => { s = (s + 0x6d2b79f5) >>> 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
}

// a 3 x 5 pixel font for the plate (digits and the few letters it uses)
const FONT: Record<string, string> = {
  "0": "111101101101111", "1": "010110010010111", "2": "111001111100111", "3": "111001111001111", "4": "101101111001001", "5": "111100111001111",
  "6": "111100111101111", "7": "111001010010010", "8": "111101111101111", "9": "111101111001111", K: "101110100110101", E: "111100111100111", L: "100100100100111",
  "-": "000000111000000",
};

/** Box geometry (position, normal, aColor, crisp) for one axis-aligned box. */
function boxInto(out: { p: number[]; n: number[]; c: number[]; k: number[] }, cx: number, cy: number, cz: number, w: number, h: number, d: number, rgb: readonly number[], cls: number, featureM: number): void {
  const g = box(w, h, d), pos = g.getAttribute("position")!.array, nor = g.getAttribute("normal")!.array, idx = g.getIndex()!.array;
  for (let i = 0; i < idx.length; i += 1) {
    const v = idx[i]!;
    out.p.push(pos[v * 3]! + cx, pos[v * 3 + 1]! + cy, pos[v * 3 + 2]! + cz);
    out.n.push(nor[v * 3]!, nor[v * 3 + 1]!, nor[v * 3 + 2]!);
    out.c.push(rgb[0]!, rgb[1]!, rgb[2]!);
    out.k.push(cls, featureM);
  }
}

const TYPE_VS = /* glsl */ `
${CRISP_GLSL}
${CRISP_VERTEX_GLSL}
attribute vec3 aColor;
varying vec3 vColor; varying vec3 vN; varying vec3 vW;
void main() {
  vColor = aColor; vN = normalize(mat3(modelMatrix) * normal);
  vec4 w = modelMatrix * vec4(position, 1.0); vW = w.xyz;
  gl_Position = projectionMatrix * viewMatrix * w;
  crispVertex();
}`;
const TYPE_FS = /* glsl */ `
${CRISP_GLSL}
${CRISP_FRAGMENT_GLSL}
uniform vec3 uSun;
varying vec2 vCrisp; varying vec3 vColor; varying vec3 vN; varying vec3 vW;
void main() {
  vec3 col = vColor * (0.25 + 0.9 * max(dot(normalize(vN), uSun), 0.0));
  gl_FragColor = crispDepth(col, vCrisp.x, crispMetrePx(vW, vCrisp.y), 1.0);
}`;

const SIGN_VS = /* glsl */ `
varying vec2 vUv;
void main() { vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`;
const SIGN_FS = /* glsl */ `
${CRISP_GLSL}
${CRISP_FRAGMENT_GLSL}
uniform sampler2D tAtlas; uniform vec2 uAtlasSize; uniform vec4 uRect; uniform vec3 uInk; uniform vec3 uBack; uniform float uGlyph;
uniform float uCrispClass; uniform float uCrispFeature;
varying vec2 vUv;
void main() {
  float t = crispTexture(tAtlas, uAtlasSize, mix(uRect.xy, uRect.zw, vUv), uRect).r;
  gl_FragColor = crispMasked(mix(uBack, uInk, t), uCrispClass, crispTexelPx(uGlyph));
}`;

const SMOKE_FS = /* glsl */ `
varying vec2 vUv;
void main() { float r = length(vUv - 0.5) * 2.0; gl_FragColor = vec4(vec3(0.55, 0.5, 0.6), 0.55 * smoothstep(1.0, 0.2, r)); }`;

export interface Street { readonly stage: Stage; readonly camera: PerspectiveCamera; readonly counts: Readonly<Record<Importance, number>> }

/** The street for a seed: buildings, signs with seeded words, a car with a plate, a bust. */
export function buildStreet(seed: number, u: CrispUniforms): Street {
  const R = rng(seed), stage = new Stage();
  stage.background = new Color(0.05, 0.04, 0.1);
  const sun = new SunLight(0xbfc8ff, 1.6); sun.position.set(-4, 9, 3); stage.add(sun); stage.add(sun.target);
  stage.add(new AmbientLight(0x6a5a8a, 0.9));
  const camera = new PerspectiveCamera(50, 16 / 9, 0.1, 300);
  camera.position.set(0, 1.7, 0); camera.lookAt(0.4, 1.6, -30);

  const ground = new Mesh(plane(40, 200), new LitMaterial({ color: 0x2a2633, roughness: 0.9 }));
  ground.rotation.x = -Math.PI / 2; ground.position.z = -80; ground.name = "ground"; stage.add(ground);

  // the text atlas: each word white on black, one row a word (cap height GLYPH texels)
  const atlas = document.createElement("canvas"); atlas.width = 1024; atlas.height = 1024;
  const cx = atlas.getContext("2d")!;
  cx.fillStyle = "#000"; cx.fillRect(0, 0, 1024, 1024);
  const ROW = 80, FONT_PX = 64, GLYPH = Math.round(FONT_PX * 0.72);
  cx.font = `bold ${FONT_PX}px Helvetica, Arial, sans-serif`; cx.textBaseline = "middle"; cx.fillStyle = "#fff";
  const rects = WORDS.map((w, i) => {
    const wpx = Math.ceil(cx.measureText(w).width) + 24;
    cx.fillText(w, 12, i * ROW + ROW / 2);
    // (uv space: the texture is flipped, so canvas row y is v = 1 - y / H)
    return { w: wpx, rect: [0, 1 - ((i + 1) * ROW) / 1024, wpx / 1024, 1 - (i * ROW) / 1024] as const };
  });
  const tex = new CanvasTexture(atlas);
  tex.magFilter = "linear"; tex.minFilter = "linear"; tex.generateMipmaps = false; tex.colorSpace = "";

  const far = new Group(); far.name = "far"; stage.add(far);
  const hues = [[1, 0.25, 0.5], [0.2, 0.9, 1], [1, 0.75, 0.2], [0.5, 1, 0.4], [0.9, 0.4, 1]] as const;
  let n = 0;
  for (let i = 0; i < 12; i += 1) {
    const side = i % 2 === 0 ? -1 : 1, z = -6 - i * 4.2 - R() * 2, x = side * (4.5 + R() * 0.6);
    // the building the sign hangs on
    const bh = 6 + R() * 14;
    const b = new Mesh(box(4, bh, 3.6), new LitMaterial({ color: new Color(0.18 + R() * 0.12, 0.16 + R() * 0.08, 0.24 + R() * 0.1), roughness: 0.8 }));
    b.position.set(side * 7, bh / 2, z); b.name = "building"; stage.add(b);
    // the sign: a panel and its face; seeded word, size and colour
    const word = rects[(i * 5 + seed) % rects.length]!, hgt = 0.45 + R() * 0.5, wid = (hgt * word.w) / ROW;
    const ink = hues[Math.floor(R() * hues.length)]!;
    const sign = new Group(); sign.name = "sign"; sign.position.set(x, 2.6 + R() * 1.6, z);
    sign.rotation.y = -side * (0.45 + R() * 0.3);
    const back = new Mesh(box(wid + 0.12, hgt + 0.12, 0.08), new LitMaterial({ color: 0x15121c, roughness: 0.6 })); back.name = "sign.back"; back.position.z = -0.05;
    const face = new Mesh(plane(wid, hgt), new CustomMaterial({
      vertexShader: SIGN_VS, fragmentShader: SIGN_FS,
      uniforms: { ...crispUniformsFor(u, "text"), tAtlas: { value: tex }, uAtlasSize: { value: [1024, 1024] }, uRect: { value: [...word.rect] }, uInk: { value: ink.map((c) => c * 2.2) }, uBack: { value: [0.03, 0.02, 0.05] }, uGlyph: { value: GLYPH } },
    }));
    face.name = "sign.text";
    sign.add(back); sign.add(face); stage.add(sign);
    n += 1;
    if (i === 3) { // behind a shop window
      const glass = new Mesh(plane(wid + 0.6, hgt + 0.6), Object.assign(new FlatMaterial({ color: 0x9fc4ff, transparent: true, opacity: 0.25, depthWrite: false }), GLASS_VEIL));
      glass.position.set(0, 0, 0.25); glass.name = "glass"; sign.add(glass);
    }
    if (i === 6) { // in steam from a vent
      for (let k = 0; k < 4; k += 1) {
        const puff = new Mesh(plane(1.1, 1.1), Object.assign(new CustomMaterial({ vertexShader: SIGN_VS, fragmentShader: SMOKE_FS, transparent: true, depthWrite: false }), SMOKE_VEIL));
        puff.position.set((k - 1.5) * 0.35, (k % 2) * 0.2 - 0.1, 0.3 + k * 0.05); puff.name = "smoke"; sign.add(puff);
      }
    }
  }
  void n;

  // the car: a body, and a plate whose lettering is modelled (glyph pixels as boxes), one merged mesh
  const car = { p: [] as number[], n: [] as number[], c: [] as number[], k: [] as number[] };
  const plain = importanceRank("normal"), text = importanceRank("text");
  boxInto(car, 0, 0.55, 0, 1.8, 0.7, 4.2, [0.55, 0.08, 0.12], plain, 0);
  boxInto(car, 0, 1.15, 0.3, 1.5, 0.5, 2.2, [0.35, 0.05, 0.08], plain, 0);
  boxInto(car, 0, 0.55, 2.11, 0.62, 0.2, 0.02, [0.9, 0.88, 0.8], plain, 0); // the plate
  const label = `${(seed % 90) + 10}-KEEL`, px = 0.024, glyphH = px * 5;
  let gx = -((label.length * 4 - 1) * px) / 2;
  for (const ch of label) {
    const rows = FONT[ch] ?? "000000000000000";
    for (let r = 0; r < 5; r += 1) for (let q = 0; q < 3; q += 1) if (rows[r * 3 + q] === "1") boxInto(car, gx + (q + 0.5) * px, 0.55 + (2 - r) * px, 2.125, px * 0.96, px * 0.96, 0.006, [0.05, 0.05, 0.12], text, glyphH);
    gx += 4 * px;
  }
  const cg = new Geometry();
  cg.setAttribute("position", new Attribute(new Float32Array(car.p), 3));
  cg.setAttribute("normal", new Attribute(new Float32Array(car.n), 3));
  cg.setAttribute("aColor", new Attribute(new Float32Array(car.c), 3));
  cg.setAttribute("crisp", new Attribute(crispAttribute(car.k.filter((_, i) => i % 2 === 0), car.k.filter((_, i) => i % 2 === 1)), 2));
  const carMesh = new Mesh(cg, new CustomMaterial({ vertexShader: TYPE_VS, fragmentShader: TYPE_FS, uniforms: { ...u, uSun: { value: [-0.4, 0.8, 0.45] } } }));
  carMesh.name = "car"; carMesh.position.set(-1.5, 0, -10); carMesh.rotation.y = 0.3; stage.add(carMesh);

  // the bust: a head with eyes and a mouth (the face's parts carry the class; the head is normal)
  const bust = new Group(); bust.name = "bust"; bust.position.set(1.25, 1.45, -5.5);
  const skin = new LitMaterial({ color: 0xd9a27e, roughness: 0.7 });
  const head = new Mesh(sphere(0.32, 24, 16), skin); head.name = "bust.head"; bust.add(head);
  const faceG = new Group(); faceG.name = "bust.face"; bust.add(faceG);
  const eyeM = new LitMaterial({ color: 0x101018, roughness: 0.4 });
  for (const s of [-1, 1]) { const e = new Mesh(sphere(0.045, 12, 8), eyeM); e.position.set(s * 0.11, 0.06, 0.28); e.name = "bust.face.eye"; faceG.add(e); }
  const mouth = new Mesh(box(0.16, 0.03, 0.03), new LitMaterial({ color: 0x6a1a22 })); mouth.position.set(0, -0.12, 0.29); mouth.name = "bust.face.mouth"; faceG.add(mouth);
  bust.rotation.y = -0.25; stage.add(bust);

  markCrispParts(stage);
  const counts = applyImportance(stage, STREET_IMPORTANCE, u, { featureM: (o, c) => (c === "face" ? 0.09 : o.name === "sign.text" ? 0.3 : 0) });
  return { stage, camera, counts };
}

// ---- the piece's own post: posterize, Bayer dither, depth ink; importance pixels exempt

const QUAD_VS = /* glsl */ `
varying vec2 vUv;
void main() { vUv = position.xy * 0.5 + 0.5; gl_Position = vec4(position.xy, 0.0, 1.0); }`;
const STYLIZE_FS = /* glsl */ `
uniform sampler2D tScene; uniform sampler2D tDepth; uniform vec2 uTexel; uniform float uOn; uniform vec2 uCam;
varying vec2 vUv;
${CRISP_DECODE_GLSL}
vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
float lin(float d) { float z = d * 2.0 - 1.0; return (2.0 * uCam.x * uCam.y) / (uCam.y + uCam.x - z * (uCam.y - uCam.x)); }
float bayer4(vec2 p) {
  int x = int(mod(p.x, 4.0)), y = int(mod(p.y, 4.0)); int i = y * 4 + x;
  int v = i==0?0:i==1?8:i==2?2:i==3?10:i==4?12:i==5?4:i==6?14:i==7?6:i==8?3:i==9?11:i==10?1:i==11?9:i==12?15:i==13?7:i==14?13:5;
  return (float(v) + 0.5) / 16.0;
}
void main() {
  vec4 s = texture2D(tScene, vUv);
  vec3 col = pow(aces(s.rgb), vec3(1.0 / 2.2));
  float k = uOn * (1.0 - crispExempt(s.a)); // keel/crisp: importance pixels are not stylized
  vec3 q = floor(col * 4.0 + bayer4(gl_FragCoord.xy)) / 4.0;   // 5 levels a channel through a Bayer screen
  col = mix(col, q, k);
  float z = lin(texture2D(tDepth, vUv).r), m = 0.0;
  for (int i = 0; i < 4; i++) {
    vec2 o = i == 0 ? vec2(1.0, 0.0) : i == 1 ? vec2(-1.0, 0.0) : i == 2 ? vec2(0.0, 1.0) : vec2(0.0, -1.0);
    m = max(m, z - lin(texture2D(tDepth, vUv + o * uTexel).r));
  }
  col = mix(col, vec3(0.03, 0.0, 0.06), k * 0.9 * step(0.08 * z, m)); // ink where a nearer thing's edge is
  gl_FragColor = vec4(col, 1.0);
}`;

export interface Shot { readonly name: string; readonly rung: CrispRung; readonly importance: boolean; readonly stylized: boolean }

export interface Renders { readonly canvas: HTMLCanvasElement; render(shot: Shot): { plan: CrispPlan; crispBytes: number } }

/** A renderer for the street at an output size: each shot draws one frame into `canvas`. */
export function streetRenderer(width: number, height: number, seed: number): Renders {
  const canvas = document.createElement("canvas"); canvas.width = width; canvas.height = height;
  const renderer: LitRenderer = createLitRenderer({ canvas, antialias: false, preserveDrawingBuffer: true });
  renderer.setSize(width, height, false);
  const u = createCrispUniforms();
  const { stage, camera } = buildStreet(seed, u);
  camera.aspect = width / height; camera.updateProjectionMatrix();
  const layer = createCrispLayer(renderer, { uniforms: u });
  const composite = createCrispComposite(renderer, layer);
  const stylize = new CustomMaterial({ vertexShader: QUAD_VS, fragmentShader: STYLIZE_FS, depthTest: false, depthWrite: false, toneMapped: false,
    uniforms: { tScene: { value: null }, tDepth: { value: null }, uTexel: { value: [1, 1] }, uOn: { value: 1 }, uCam: { value: [camera.near, camera.far] } } });
  const quad = new Geometry(); quad.setAttribute("position", new Attribute(new Float32Array([-1, -1, 0, 3, -1, 0, -1, 3, 0]), 3));
  const post = new Stage(), qm = new Mesh(quad, stylize), qc = new OrthoCamera(-1, 1, 1, -1, 0, 1); qm.frustumCulled = false; post.add(qm);
  let scene: RenderTarget | null = null, styled: RenderTarget | null = null, key = "";
  const off = importanceRules({ detail: { route: "stylize" }, face: { route: "stylize" }, text: { route: "stylize" } });
  return {
    canvas,
    render(shot) {
      const rung = shot.importance ? shot.rung : { ...shot.rung, crisp: 0 };
      const plan = planCrisp(width, height, rung, shot.stylized ? { pixel: 2, ...(shot.importance ? {} : { rules: off }) } : { pixel: 1, rules: off });
      layer.setPlan(plan);
      const [sw, sh] = plan.scene;
      if (`${sw}x${sh}` !== key) {
        scene?.depthTexture?.dispose(); scene?.dispose(); styled?.dispose(); key = `${sw}x${sh}`;
        scene = new RenderTarget(sw, sh, { type: "half", minFilter: "nearest", magFilter: "nearest", depthBuffer: true, depthTexture: new DepthTexture(sw, sh), generateMipmaps: false });
        styled = new RenderTarget(sw, sh, { type: "half", minFilter: "nearest", magFilter: "nearest", depthBuffer: false, generateMipmaps: false });
      }
      renderer.setClearColor(new Color(0.05, 0.04, 0.1), 1);
      renderer.setRenderTarget(scene); renderer.clear(); renderer.render(stage, camera);
      layer.render(stage, camera);
      stylize.uniforms.tScene!.value = scene!.texture; stylize.uniforms.tDepth!.value = scene!.depthTexture;
      stylize.uniforms.uTexel!.value = [1 / sw, 1 / sh]; stylize.uniforms.uOn!.value = shot.stylized ? 1 : 0;
      renderer.setRenderTarget(styled); renderer.render(post, qc);
      composite.render(styled!.texture, scene!, camera, null, { nearest: true });
      return { plan, crispBytes: layer.bytes };
    },
  };
}

// ---- the sheet (tools/crisp-sheet.mjs reads window.__crisp)

const RUNGS = [0, 2, 4, 5] as const;
const ZOOM = { x: 0.3, y: 0.3, w: 0.42, h: 0.36, k: 2 } as const; // the region the close-ups show (fractions of the frame)

async function sheet(): Promise<void> {
  const params = new URLSearchParams(location.search);
  const W = Number(params.get("w") ?? 1280), H = Number(params.get("h") ?? 720), seed = Number(params.get("seed") ?? 7);
  const r = streetRenderer(W, H, seed);
  const shots: Shot[] = [{ name: "reference", rung: CRISP_LADDER[0]!, importance: false, stylized: false }];
  for (const i of RUNGS) {
    shots.push({ name: `rung${i}-before`, rung: CRISP_LADDER[i]!, importance: false, stylized: true });
    shots.push({ name: `rung${i}-after`, rung: CRISP_LADDER[i]!, importance: true, stylized: true });
  }
  const frames: Record<string, string> = {}, report: Record<string, unknown> = {};
  const pics = new Map<string, HTMLCanvasElement>();
  for (const s of shots) {
    const t0 = performance.now();
    const out = r.render(s);
    const pic = document.createElement("canvas"); pic.width = W; pic.height = H; pic.getContext("2d")!.drawImage(r.canvas, 0, 0);
    pics.set(s.name, pic); frames[s.name] = pic.toDataURL("image/png");
    report[s.name] = { scene: out.plan.scene, crisp: out.plan.crisp, scenePx: +out.plan.scenePx.toFixed(3), crispBytes: out.crispBytes, layer: Object.fromEntries(Object.entries(out.plan.rules).map(([c, x]) => [c, x.layer ? "crisp" : x.route])), ms: +(performance.now() - t0).toFixed(1) };
  }
  // the contact sheet: a row per rung: before, after, and their close-ups
  const tw = Math.round(W / 2), th = Math.round(H / 2), zw = Math.round(ZOOM.w * W * ZOOM.k / 2), zh = Math.round(ZOOM.h * H * ZOOM.k / 2), pad = 8, lab = 22;
  const cols = [tw, tw, zw, zw], SW = cols.reduce((a, b) => a + b + pad, pad), rowH = Math.max(th, zh) + lab + pad;
  const sh = document.createElement("canvas"); sh.width = SW; sh.height = pad + rowH * (RUNGS.length + 1);
  const g = sh.getContext("2d")!;
  g.fillStyle = "#111"; g.fillRect(0, 0, sh.width, sh.height); g.font = "15px Helvetica, Arial, sans-serif"; g.fillStyle = "#ddd"; g.imageSmoothingEnabled = false;
  const zoom = (c: HTMLCanvasElement, x: number, y: number) => g.drawImage(c, ZOOM.x * W, ZOOM.y * H, ZOOM.w * W, ZOOM.h * H, x, y, zw, zh);
  let y = pad;
  const ref = pics.get("reference")!;
  g.fillText("reference: clean, full resolution, no stylization", pad, y + 15); g.drawImage(ref, pad, y + lab, tw, th);
  g.fillText("reference close-up", pad * 3 + tw * 2, y + 15); zoom(ref, pad * 3 + tw * 2, y + lab);
  g.strokeStyle = "#ff0"; g.strokeRect(pad + ZOOM.x * tw, y + lab + ZOOM.y * th, ZOOM.w * tw, ZOOM.h * th);
  y += rowH;
  for (const i of RUNGS) {
    const b = pics.get(`rung${i}-before`)!, a = pics.get(`rung${i}-after`)!, rg = CRISP_LADDER[i]!;
    const sc = (report[`rung${i}-after`] as { scene: number[] }).scene;
    let x = pad;
    g.fillText(`rung ${i}: scale ${rg.scale}, scene ${sc[0]}x${sc[1]} — stylized, no importance`, x, y + 15); g.drawImage(b, x, y + lab, tw, th); x += tw + pad;
    g.fillText(`with keel/crisp (layer: ${rg.promote}+, exempt: ${rg.protect}+)`, x, y + 15); g.drawImage(a, x, y + lab, tw, th); x += tw + pad;
    g.fillText("close-up, before", x, y + 15); zoom(b, x, y + lab); x += zw + pad;
    g.fillText("close-up, after", x, y + 15); zoom(a, x, y + lab);
    y += rowH;
  }
  frames.sheet = sh.toDataURL("image/png");
  (window as unknown as { __crisp: unknown }).__crisp = { done: true, frames, report, size: [W, H], seed };
}

if (typeof window !== "undefined" && (window as unknown as { __crispAuto?: boolean }).__crispAuto !== false) {
  sheet().catch((e: unknown) => { (window as unknown as { __crisp: unknown }).__crisp = { done: true, error: String((e as Error)?.stack ?? e) }; });
}
