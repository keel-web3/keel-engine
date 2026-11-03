// The shape gallery (gallery.html): every catalog shape at its defaults and the booleans, drawn by keel/lit in full
// colour or through voxel-dither's pixel looks, at a target's limits. Click a shape to pick it: drag to move it (shift
// turns it, alt lifts it), the wheel zooms, and the panel edits its own parameters, turn and size. Its handles move
// it along an axis, turn it round one, or size it (W, E, R); low-poly, its points can be picked and moved (V).
// URL: ?look=realism|<style> &px=auto|1..8 &target=native|16-bit|8-bit|game-boy &spin=0 &wire &detail=0..6
import * as lit from "@keel-engine/lit";
import { SHAPES, boundsOf, detailFor, facetPoints, meshOf, quatOf, rotate, sdfOf, shape } from "@keel-engine/shapes";
import type { MeshData, Node, Quat, ShapeNode, V3 } from "@keel-engine/shapes";
import { createGizmo } from "./gizmo.ts";
import type { GizmoMode, Handle } from "./gizmo.ts";
import { DITHER_STYLES, STYLE_IDS, createVoxelDither } from "keel-modules/voxel-dither";
import type { VoxelDither } from "keel-modules/voxel-dither";

const url = new URLSearchParams(location.search);
const fixed = url.has("detail") ? Number(url.get("detail")) : null;
const state = {
  look: url.get("look") ?? "realism",
  px: url.get("px") ?? "auto",
  target: url.get("target") ?? "native",
  spin: url.get("spin") !== "0",
  wire: url.has("wire"),
};

// ---------------------------------------------------------------- stage

const renderer = lit.createLitRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.outputColorSpace = "srgb";
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = "pcf-soft";
// (A page, so the canvas is the DOM's, not an offscreen one.)
const canvas = renderer.domElement as HTMLCanvasElement;
document.body.append(canvas);

const stage = new lit.Stage();
stage.background = new lit.Color("#20242b");
const camera = new lit.PerspectiveCamera(32, 1, 0.1, 100);
const sky = new lit.SkyLight("#dfe8ff", "#4a4036", 1.2);
const sun = new lit.SunLight("#fff1dc", 2.6);
sun.position.set(4, 8, 6);
sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
Object.assign(sun.shadow.camera, { left: -8, right: 8, top: 8, bottom: -8 });
stage.add(sky, sun);

const toGeometry = (m: MeshData): lit.Geometry => {
  const g = new lit.Geometry();
  g.setAttribute("position", new lit.Attribute(m.positions, 3));
  g.setAttribute("normal", new lit.Attribute(m.normals, 3));
  g.setIndex(new lit.Attribute(m.indices, 1));
  return g;
};

// ---------------------------------------------------------------- items

interface Item {
  readonly label: string;
  /** The shape or boolean, unplaced; a shape's own parameters live in `params`. */
  readonly base: Node;
  params: Record<string, number>;
  x: number;
  z: number;
  lift: number;
  /** Turned round y, then (in that turned frame) tilted round x and rolled round z: y * x * z. */
  yaw: number;
  tilt: number;
  roll: number;
  scale: number;
  /** Where it stands in the gallery; letting go of it puts it back there. */
  readonly home: { readonly x: number; readonly z: number; readonly lift: number; readonly yaw: number; readonly tilt: number; readonly roll: number; readonly scale: number };
  /** Low-poly (see facets.ts): its sides, flat faces, and the points moved so far. */
  facets: { sides: number; flat: boolean; readonly moves: Map<number, V3> } | null;
  readonly mesh: lit.Mesh;
}

const ball: Node = { shape: "sphere", params: { radius: 0.42 }, at: [0.3, 0.3, 0.3] };
const cube: Node = { shape: "rounded-box", params: { width: 0.8, height: 0.8, depth: 0.8, round: 0.08 } };
const entries: { label: string; node: Node }[] = [
  ...SHAPES.map((s) => ({ label: s.label, node: { shape: s.id } as Node })),
  { label: "Cut", node: { op: "cut", parts: [cube, ball] } },
  { label: "Smooth union", node: { op: "smooth", k: 0.25, parts: [cube, ball] } },
  { label: "Intersection", node: { op: "intersect", parts: [cube, { ...ball, params: { radius: 0.55 }, at: [0, 0, 0] }] } },
  { label: "Union, placed", node: { op: "union", parts: [{ shape: "cylinder", params: { radius: 0.08, height: 0.9 } }, { shape: "cone", params: { radius: 0.3, height: 0.4 }, at: [0, 0.6, 0] }, { shape: "torus", params: { radius: 0.3, tube: 0.05 }, at: [0, -0.2, 0], turn: [Math.SQRT1_2, 0, 0, Math.SQRT1_2] }] } },
];
const cols = 6, gap = 1.6, rows = Math.ceil(entries.length / cols);
const hues = ["#c8775a", "#d9b25c", "#7fa865", "#5f9fb0", "#8a7cc4", "#c46f9a"];

function own(item: Item): Node {
  if (!("shape" in item.base)) return item.base;
  const f = item.facets;
  return { ...item.base, params: item.params, ...(f ? { facets: { sides: f.sides, flat: f.flat, moves: [...f.moves].map(([point, by]) => ({ point, by })) } } : {}) };
}
const mul = (a: Quat, b: Quat): Quat => [
  a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
  a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
  a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
  a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
];
/** The turn before the yaw: tilt round x after roll round z. */
const turnOf = (it: Item): Quat => mul([Math.sin(it.tilt / 2), 0, 0, Math.cos(it.tilt / 2)], [0, 0, Math.sin(it.roll / 2), Math.cos(it.roll / 2)]);
/** The axes the item's three angles turn round, in the world: tilt's x and roll's z ride on the turns before them. */
function ringsOf(it: Item): [V3, V3, V3] {
  const y: Quat = [0, Math.sin(it.yaw / 2), 0, Math.cos(it.yaw / 2)];
  return [rotate(y, [1, 0, 0]), [0, 1, 0], rotate(mul(y, [Math.sin(it.tilt / 2), 0, 0, Math.cos(it.tilt / 2)]), [0, 0, 1])];
}
/** The item placed where it stands: on the floor (plus its lift) however it is turned and sized. */
function placed(item: Item): Node {
  const at = { op: "union" as const, parts: [own(item)], yaw: item.yaw, turn: turnOf(item), scale: item.scale };
  const low = boundsOf(at).min[1];
  return { ...at, at: [item.x, item.lift - low, item.z] };
}
function rebuild(item: Item): void {
  const node = own(item), b = boundsOf(node), size = Math.max(...b.max.map((v, i) => v - b.min[i]!));
  const detail = fixed ?? detailFor(size * item.scale, 160);
  item.mesh.geometry.dispose();
  item.mesh.geometry = toGeometry(meshOf(node, { detail }));
}
function pose(item: Item): void {
  const p = placed(item) as { at: readonly number[] };
  item.mesh.position.set(p.at[0]!, p.at[1]!, p.at[2]!);
  const q = quatOf({ yaw: item.yaw, turn: turnOf(item) });
  item.mesh.quaternion.set(q[0], q[1], q[2], q[3]);
  item.mesh.scale.setScalar(item.scale);
}

const items: Item[] = entries.map(({ label, node }, i) => {
  const mesh = new lit.Mesh(new lit.Geometry(), new lit.LitMaterial({ color: hues[i % hues.length]!, roughness: 0.55, metalness: 0.05, wireframe: state.wire }));
  mesh.castShadow = true;
  mesh.receiveShadow = true;
  stage.add(mesh);
  const home = { x: (i % cols - (cols - 1) / 2) * gap, z: (Math.floor(i / cols) - (rows - 1) / 2) * gap, lift: 0, yaw: i * 0.4, tilt: 0, roll: 0, scale: 1 };
  const item: Item = { label, base: node, params: "shape" in node ? { ...shapeParamsOf(node) } : {}, mesh, ...home, home, facets: null };
  rebuild(item);
  pose(item);
  return item;
});
function shapeParamsOf(node: ShapeNode): Record<string, number> {
  return Object.fromEntries(shape(node.shape).params.map((p) => [p.key, node.params?.[p.key] ?? p.default]));
}

const floor = new lit.Mesh(lit.plane(cols * gap + 2, rows * gap + 2), new lit.LitMaterial({ color: "#5b5f66", roughness: 0.9 }));
floor.rotation.x = -Math.PI / 2;
floor.receiveShadow = true;
stage.add(floor);
// (The pick marker is a catalog torus, flat on the floor.)
const marker = new lit.Mesh(toGeometry(meshOf({ shape: "torus", params: { radius: 0.62, tube: 0.025 } }, { detail: 4 })), new lit.LitMaterial({ color: "#ffd166", emissive: new lit.Color("#ffd166"), emissiveIntensity: 0.6 }));
marker.visible = false;
stage.add(marker);
const gizmo = createGizmo(camera, toGeometry);

// ---------------------------------------------------------------- looks

const GAME_BOY = ["#0f380f", "#306230", "#8bac0f", "#9bbc0f"];
const BAYER: Record<string, number> = { bayer2: 2, bayer4: 4, bayer8: 8 };
const TARGETS: Record<string, { label: string; screen: number; levels: number; colours: number }> = {
  native: { label: "Native", screen: 0, levels: 0, colours: 0 },
  "16-bit": { label: "16-bit (256 colours)", screen: 4, levels: 6, colours: 256 },
  "8-bit": { label: "8-bit (16 colours)", screen: 2, levels: 2, colours: 16 },
  "game-boy": { label: "Game Boy (4 greens)", screen: 2, levels: 2, colours: 4 },
};
let dither: VoxelDither | null = null;
const originals = new Map<lit.Mesh, unknown>();

/** voxel-dither's settings for a style at a target: the target narrows the look, never widens it. */
function ditherInput(style: string): Record<string, unknown> {
  const preset = (DITHER_STYLES as Record<string, { screen?: string; palette?: readonly string[] }>)[style] ?? {};
  const t = TARGETS[state.target] ?? TARGETS.native!;
  const out: Record<string, unknown> = { style };
  if (state.px !== "auto") out.pixel = Number(state.px);
  if (t.screen) {
    const size = BAYER[preset.screen ?? ""];
    if (size === undefined || size > t.screen) out.screen = `bayer${String(t.screen)}`;
    out.limit = { levels: t.levels, colours: t.colours };
  }
  if (state.target === "game-boy" && (!preset.palette || preset.palette.length > 4)) out.palette = GAME_BOY;
  return out;
}

function applyLook(): void {
  dither?.dispose();
  dither = null;
  stage.traverse((n) => {
    const m = n as lit.Mesh;
    if (originals.has(m)) m.material = originals.get(m) as lit.Mesh["material"];
  });
  if (state.look === "realism") {
    renderer.toneMapping = "neutral";
    return;
  }
  renderer.toneMapping = "none";
  stage.traverse((n) => {
    const m = n as lit.Mesh;
    if (m.isMesh && !originals.has(m)) originals.set(m, m.material);
  });
  dither = createVoxelDither(lit as never, renderer as never, ditherInput(state.look));
  dither.setSize(innerWidth, innerHeight, renderer.getPixelRatio());
  dither.shade(stage as never);
}

// ---------------------------------------------------------------- controls

const bar = document.getElementById("bar")!;
function select(label: string, options: readonly (readonly [string, string])[], value: string, on: (v: string) => void): HTMLSelectElement {
  const wrap = document.createElement("label"), el = document.createElement("select");
  wrap.append(label, el);
  for (const [v, text] of options) el.append(new Option(text, v, false, v === value));
  el.addEventListener("change", () => on(el.value));
  bar.append(wrap);
  return el;
}
function toggle(label: string, value: boolean, on: (v: boolean) => void): void {
  const wrap = document.createElement("label"), el = document.createElement("input");
  el.type = "checkbox";
  el.checked = value;
  el.addEventListener("change", () => on(el.checked));
  wrap.append(el, label);
  bar.append(wrap);
}
const remember = (): void => {
  const q = new URLSearchParams({ look: state.look, px: state.px, target: state.target, ...(state.spin ? {} : { spin: "0" }) });
  if (fixed !== null) q.set("detail", String(fixed));
  if (state.wire) q.set("wire", "");
  history.replaceState(null, "", `?${q.toString()}`);
};
select("Look", [["realism", "Realism"], ...STYLE_IDS.map((id) => [id, (DITHER_STYLES as Record<string, { label: string }>)[id]!.label] as const)], state.look, (v) => { state.look = v; applyLook(); remember(); });
select("Pixel", [["auto", "Auto"], ...[1, 2, 3, 4, 6, 8].map((n) => [String(n), `${String(n)} px`] as const)], state.px, (v) => { state.px = v; applyLook(); remember(); });
select("Target", Object.entries(TARGETS).map(([k, t]) => [k, t.label] as const), state.target, (v) => { state.target = v; applyLook(); remember(); });
toggle("Spin", state.spin, (v) => { state.spin = v; remember(); });
toggle("Wire", state.wire, (v) => {
  state.wire = v;
  for (const it of items) (originals.get(it.mesh) as lit.LitMaterial | undefined ?? it.mesh.material as lit.LitMaterial).wireframe = v;
  remember();
});
// (The handles: W moves, E turns, R sizes, as editors have it.)
const modes = document.createElement("span");
modes.className = "modes";
const modeButtons = (["move", "turn", "size", "points"] as const).map((m, i) => {
  const b = document.createElement("button");
  b.textContent = `${["Move", "Turn", "Size", "Points"][i]!} (${"WERV"[i]!})`;
  b.addEventListener("click", () => setMode(m));
  modes.append(b);
  return b;
});
bar.append(modes);
function setMode(m: GizmoMode): void {
  gizmo.mode = m;
  modeButtons.forEach((b, i) => b.classList.toggle("on", ["move", "turn", "size", "points"][i] === m));
  // (Points belong to a low-poly mesh, so asking for them makes the picked shape low-poly.)
  if (m === "points" && picked && "shape" in picked.base && !picked.facets) {
    picked.facets = { sides: 8, flat: true, moves: new Map() };
    rebuild(picked);
    pose(picked);
    showPanel();
  }
}
setMode("move");

// ---------------------------------------------------------------- the panel for the picked shape

const panel = document.getElementById("panel")!;
let picked: Item | null = null;
/** The camera's distance over its usual framing. */
let zoom = 1;
let drag: { item: Item; from: [number, number]; at: [number, number]; x: number; y: number } | null = null;
/** A handle being dragged: where the pointer went down, the item as it was, and the handle's line on screen then. */
/** The picked shape's chosen points, and the one under the pointer. */
const chosen = new Set<number>();
let hoverPoint: number | null = null;
let held: { handle: Handle; x: number; y: number; start: Item["home"]; dir: [number, number]; angle: number; turned: number; facing: number; moves: Map<number, V3> } | null = null;
const fmt = (v: number): string => (Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2));
function slider(label: string, value: number, min: number, max: number, step: number, on: (v: number) => void): HTMLInputElement {
  const row = document.createElement("label"), el = document.createElement("input"), out = document.createElement("output");
  el.type = "range";
  Object.assign(el, { min: String(min), max: String(max), step: String(step), value: String(value) });
  out.textContent = fmt(value);
  el.addEventListener("input", () => { out.textContent = fmt(Number(el.value)); on(Number(el.value)); });
  row.append(label, el, out);
  panel.append(row);
  return el;
}
function check(label: string, value: boolean, on: (v: boolean) => void): void {
  const row = document.createElement("label"), el = document.createElement("input");
  row.className = "check";
  el.type = "checkbox";
  el.checked = value;
  el.addEventListener("change", () => on(el.checked));
  row.append(el, label);
  panel.append(row);
}
/** The low-poly controls: on or off, sides, flat faces, and the moved points (new sides number the points anew). */
function lowPoly(it: Item): void {
  const changed = (): void => { rebuild(it); pose(it); place(); showPanel(); };
  check("Low poly", it.facets !== null, (v) => {
    it.facets = v ? { sides: 8, flat: true, moves: new Map() } : null;
    chosen.clear();
    if (!v && gizmo.mode === "points") setMode("move");
    changed();
  });
  const f = it.facets;
  if (!f) return;
  slider("Sides", f.sides, 3, 32, 1, (v) => {
    if (v === f.sides) return;
    f.sides = v;
    f.moves.clear();
    chosen.clear();
    rebuild(it); pose(it); place();
  });
  check("Flat faces", f.flat, (v) => { f.flat = v; changed(); });
  const info = document.createElement("p"), tris = (it.mesh.geometry.getIndex()?.count ?? 0) / 3;
  info.className = "info";
  info.textContent = `${String(tris)} triangles, ${String(f.moves.size)} points moved${chosen.size ? `, ${String(chosen.size)} picked` : ""}`;
  panel.append(info);
  if (f.moves.size) {
    const b = document.createElement("button");
    b.textContent = "Put the points back";
    b.addEventListener("click", () => { f.moves.clear(); changed(); });
    panel.append(b);
  }
}
function showPanel(): void {
  panel.replaceChildren();
  panel.hidden = !picked;
  const it = picked;
  if (!it) return;
  const title = document.createElement("h2");
  title.textContent = it.label;
  panel.append(title);
  if ("shape" in it.base) {
    for (const p of shape(it.base.shape).params) {
      // (Sliders span a useful range round the default, inside the parameter's own.)
      const max = p.unit === "m" ? Math.min(p.max, Math.max(p.default * 4, 1)) : p.max;
      slider(p.label, it.params[p.key]!, p.min, max, p.step ?? (max - p.min) / 200, (v) => { it.params[p.key] = v; rebuild(it); pose(it); place(); });
    }
    panel.append(document.createElement("hr"));
    lowPoly(it);
  }
  const t = (key: "x" | "z" | "lift" | "scale", label: string, min: number, max: number): void => { slider(label, it[key], min, max, 0.01, (v) => { it[key] = v; pose(it); place(); }); };
  t("x", "Across", -6, 6);
  t("z", "Back to front", -4, 4);
  t("lift", "Lift", 0, 3);
  t("scale", "Size", 0.2, 3);
  slider("Turn", (it.yaw * 180) / Math.PI, -180, 180, 1, (v) => { it.yaw = (v * Math.PI) / 180; pose(it); place(); });
  slider("Tilt", (it.tilt * 180) / Math.PI, -180, 180, 1, (v) => { it.tilt = (v * Math.PI) / 180; pose(it); place(); });
  slider("Roll", (it.roll * 180) / Math.PI, -180, 180, 1, (v) => { it.roll = (v * Math.PI) / 180; pose(it); place(); });
}
function place(): void {
  if (picked && !drag && !held) frameView();
  marker.visible = picked !== null;
  if (!picked) return;
  const b = boundsOf(placed(picked));
  marker.position.set(picked.x, 0.03, picked.z);
  marker.scale.setScalar(Math.max(0.4, Math.hypot(b.max[0] - b.min[0], b.max[2] - b.min[2]) / 2 / 0.62));
}
/**
 * Picking a shape clears the stage for it: the others go, and the camera closes in on it. Letting go puts it back where
 * it stood (its parameters stay as edited) and the camera back on the whole gallery.
 */
function pick(item: Item | null): void {
  if (picked && picked !== item) {
    Object.assign(picked, picked.home);
    pose(picked);
  }
  if (picked !== item) chosen.clear();
  picked = item;
  zoom = 1;
  // (A shape that can't be low-poly, a boolean, has no points to pick.)
  if (gizmo.mode === "points" && item && !("shape" in item.base)) setMode("move");
  else if (gizmo.mode === "points") setMode("points");
  for (const it of items) it.mesh.visible = !picked || it === picked;
  showPanel();
  place();
  frameView();
}

// ---------------------------------------------------------------- picking: march the click's ray through each shape's distance

const v = new lit.Vector3();
function rayAt(e: PointerEvent | WheelEvent): { o: number[]; d: number[] } {
  v.set((e.clientX / innerWidth) * 2 - 1, -(e.clientY / innerHeight) * 2 + 1, 0.5).unproject(camera);
  const o = [camera.position.x, camera.position.y, camera.position.z], d = [v.x - o[0]!, v.y - o[1]!, v.z - o[2]!];
  const l = Math.hypot(d[0]!, d[1]!, d[2]!);
  return { o, d: d.map((c) => c / l) };
}
function hitOf(ray: { o: number[]; d: number[] }): Item | null {
  let best: Item | null = null, nearest = Infinity;
  for (const it of items) {
    if (!it.mesh.visible) continue;
    const f = sdfOf(placed(it));
    let t = 0;
    for (let s = 0; s < 160 && t < 60; s += 1) {
      const d = f(ray.o[0]! + ray.d[0]! * t, ray.o[1]! + ray.d[1]! * t, ray.o[2]! + ray.d[2]! * t);
      if (d < 1e-3) {
        if (t < nearest) { nearest = t; best = it; }
        break;
      }
      // (Some distances are estimates: step a little short of them.)
      t += Math.max(d * 0.8, 1e-3);
    }
  }
  return best;
}
const floorAt = (ray: { o: number[]; d: number[] }): [number, number] | null => {
  if (ray.d[1]! >= -1e-6) return null;
  const t = -ray.o[1]! / ray.d[1]!;
  return [ray.o[0]! + ray.d[0]! * t, ray.o[2]! + ray.d[2]! * t];
};

const centreOf = (it: Item): V3 => {
  const b = boundsOf(placed(it));
  return [0, 1, 2].map((i) => (b.min[i]! + b.max[i]!) / 2) as unknown as V3;
};
const WORLD_AXES: readonly V3[] = [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
/** The item's turn and size, to take its own frame to the world's and back. */
const frameOf = (it: Item): { q: Quat; s: number; at: readonly number[] } => ({ q: quatOf({ yaw: it.yaw, turn: turnOf(it) }), s: it.scale, at: (placed(it) as { at: readonly number[] }).at });
let pointsHeld: { key: string; points: V3[] } | null = null;
/** A low-poly item's points where they stand in the world (made again only when the item changes). */
function worldPoints(it: Item): V3[] | null {
  if (!it.facets) return null;
  const node = own(it) as ShapeNode, f = frameOf(it), key = JSON.stringify([node, f]);
  if (pointsHeld?.key !== key) {
    pointsHeld = { key, points: facetPoints(node).map((p) => {
      const w = rotate(f.q, [p[0] * f.s, p[1] * f.s, p[2] * f.s]);
      return [w[0] + f.at[0]!, w[1] + f.at[1]!, w[2] + f.at[2]!];
    }) };
  }
  return pointsHeld.points;
}
/** Where the move arrows stand: on the chosen points (when picking points), or the shape's middle. */
function handleCentre(it: Item): V3 | null {
  if (gizmo.mode !== "points") return centreOf(it);
  const pts = worldPoints(it);
  if (!pts || !chosen.size) return null;
  const sum = [0, 0, 0];
  for (const i of chosen) for (let k = 0; k < 3; k += 1) sum[k]! += pts[i]![k]! / chosen.size;
  return sum as unknown as V3;
}
canvas.addEventListener("pointerdown", (e) => {
  const handle = picked && handleCentre(picked) ? gizmo.hit(e.clientX, e.clientY) : null;
  if (picked && !handle && gizmo.mode === "points") {
    const pts = worldPoints(picked), at = pts ? gizmo.pointAt(e.clientX, e.clientY, pts) : null;
    if (at !== null) {
      // (Shift adds a point to the ones chosen, or takes it away.)
      if (!e.shiftKey) chosen.clear();
      if (chosen.has(at)) chosen.delete(at);
      else chosen.add(at);
      showPanel();
      return;
    }
  }
  if (picked && handle) {
    const it = picked, c = gizmo.screenCentre(), rings = ringsOf(it);
    const axis = handle.axis < 0 ? null : handle.mode === "turn" ? rings[handle.axis as 0 | 1 | 2] : WORLD_AXES[handle.axis]!;
    const centre = centreOf(it), cam = [camera.position.x - centre[0], camera.position.y - centre[1], camera.position.z - centre[2]];
    held = {
      handle, x: e.clientX, y: e.clientY,
      start: { x: it.x, z: it.z, lift: it.lift, yaw: it.yaw, tilt: it.tilt, roll: it.roll, scale: it.scale },
      dir: axis ? gizmo.screenAxis(axis) : [Math.SQRT1_2, -Math.SQRT1_2],
      angle: Math.atan2(e.clientY - c[1], e.clientX - c[0]), turned: 0,
      facing: axis && axis[0] * cam[0]! + axis[1] * cam[1]! + axis[2] * cam[2]! < 0 ? -1 : 1,
      moves: new Map(it.facets?.moves ?? []),
    };
    canvas.setPointerCapture(e.pointerId);
    return;
  }
  const ray = rayAt(e), hit = hitOf(ray);
  pick(hit);
  const f = floorAt(ray);
  if (hit && f) {
    drag = { item: hit, from: f, at: [hit.x, hit.z], x: e.clientX, y: e.clientY };
    canvas.setPointerCapture(e.pointerId);
  }
});
/** A handle dragged: along its arrow, round its ring, or bigger outward. */
function dragHandle(e: PointerEvent): void {
  const h = held!, it = picked!, dx = e.clientX - h.x, dy = e.clientY - h.y;
  Object.assign(it, h.start);
  if (gizmo.mode === "points" && it.facets) {
    // (The chosen points go along the world axis: the move, in the shape's own frame, added to each one's.)
    const [u, v] = h.dir, t = (dx * u + dy * v) / Math.max(1e-6, u * u + v * v), f = frameOf(it);
    const local = rotate(f.q, WORLD_AXES[h.handle.axis]!.map((c) => (c * t) / f.s), true);
    it.facets.moves.clear();
    for (const [k, by] of h.moves) it.facets.moves.set(k, by);
    for (const i of chosen) {
      const by = h.moves.get(i) ?? [0, 0, 0];
      it.facets.moves.set(i, [by[0] + local[0], by[1] + local[1], by[2] + local[2]]);
    }
    rebuild(it);
  } else if (h.handle.mode === "move") {
    // (Metres along the axis: the pointer's travel along the arrow's line on screen, over that line's pixels per metre.)
    const [u, v] = h.dir, t = (dx * u + dy * v) / Math.max(1e-6, u * u + v * v);
    if (h.handle.axis === 0) it.x = h.start.x + t;
    else if (h.handle.axis === 1) it.lift = Math.max(0, h.start.lift + t);
    else it.z = h.start.z + t;
  } else if (h.handle.mode === "turn") {
    // (The angle the pointer swept round the centre; on screen y runs down, so a turn toward the viewer reads clockwise.)
    const c = gizmo.screenCentre(), a = Math.atan2(e.clientY - c[1], e.clientX - c[0]);
    let step = a - h.angle;
    step -= Math.round(step / (2 * Math.PI)) * 2 * Math.PI;
    h.angle = a;
    h.turned += step;
    const by = -h.turned * h.facing;
    if (h.handle.axis === 0) it.tilt = h.start.tilt + by;
    else if (h.handle.axis === 1) it.yaw = h.start.yaw + by;
    else it.roll = h.start.roll + by;
  } else {
    const n = Math.hypot(...h.dir) || 1;
    it.scale = Math.min(3, Math.max(0.2, h.start.scale * Math.exp((dx * h.dir[0] + dy * h.dir[1]) / n / 150)));
  }
  pose(it);
  place();
}
canvas.addEventListener("pointermove", (e) => {
  if (held) return dragHandle(e);
  if (!drag) {
    const h = picked && handleCentre(picked) ? gizmo.hit(e.clientX, e.clientY) : null, pts = picked && gizmo.mode === "points" ? worldPoints(picked) : null;
    gizmo.hover(h);
    hoverPoint = !h && pts ? gizmo.pointAt(e.clientX, e.clientY, pts) : null;
    return;
  }
  const it = drag.item;
  if (e.shiftKey) it.yaw += (e.movementX * Math.PI) / 360;
  else if (e.altKey) it.lift = Math.max(0, it.lift - e.movementY * 0.01);
  else {
    const f = floorAt(rayAt(e));
    if (f) {
      it.x = drag.at[0] + f[0] - drag.from[0];
      it.z = drag.at[1] + f[1] - drag.from[1];
    }
  }
  pose(it);
  place();
});
canvas.addEventListener("pointerup", () => {
  if (drag || held) showPanel();
  drag = null;
  held = null;
  frameView();
});
// (The wheel, or a pinch, zooms; picking or letting go starts from the usual framing again.)
canvas.addEventListener("wheel", (e) => {
  e.preventDefault();
  zoom = Math.min(4, Math.max(0.2, zoom * Math.exp(e.deltaY * (e.ctrlKey ? 0.01 : 0.0015))));
  frameView();
}, { passive: false });
addEventListener("keydown", (e) => {
  if (e.target instanceof HTMLInputElement || e.target instanceof HTMLSelectElement) return;
  if (e.key === "Escape") pick(null);
  const m = ({ w: "move", e: "turn", r: "size", v: "points" } as const)[e.key.toLowerCase() as "w" | "e" | "r" | "v"];
  if (m) setMode(m);
});

// ---------------------------------------------------------------- frame

const labels = document.getElementById("labels")!;
const tags = items.map(({ label }) => {
  const el = document.createElement("span");
  el.textContent = label;
  labels.append(el);
  return el;
});

/** The whole gallery, or close on the picked shape, centred. */
function frameView(): void {
  camera.aspect = innerWidth / innerHeight;
  const half = Math.tan((camera.fov * Math.PI) / 360);
  if (!picked) {
    // (Back far enough that all six columns fit the frame's width.)
    const back = Math.max(10, (cols * gap + 1) / 2 / half / camera.aspect);
    camera.position.set(0, back * 0.8 * zoom, back * 0.8 * zoom);
    camera.lookAt(0, 0.4, 0.4);
  } else {
    const b = boundsOf(placed(picked)), c = b.min.map((v, i) => (v + b.max[i]!) / 2);
    const r = Math.max(0.3, Math.hypot(...b.max.map((v, i) => v - b.min[i]!)) / 2);
    const back = ((r * 1.6) / half / Math.min(1, camera.aspect)) * zoom;
    camera.position.set(c[0]!, c[1]! + back * 0.45, c[2]! + back * 0.9);
    camera.lookAt(c[0]!, c[1]!, c[2]!);
  }
  camera.updateProjectionMatrix();
}
function resize(): void {
  renderer.setSize(innerWidth, innerHeight);
  dither?.setSize(innerWidth, innerHeight, renderer.getPixelRatio());
  frameView();
}
addEventListener("resize", resize);
resize();
applyLook();

let last = performance.now();
function frame(now: number): void {
  const dt = Math.min(0.1, (now - last) / 1000);
  last = now;
  items.forEach((it, i) => {
    if (state.spin && it !== picked) {
      it.yaw += dt * 0.4;
      pose(it);
    }
    v.set(it.x, 0, it.z).project(camera);
    tags[i]!.style.transform = `translate(${String((v.x * 0.5 + 0.5) * innerWidth)}px, ${String((-v.y * 0.5 + 0.5) * innerHeight + 6)}px) translate(-50%, 0)`;
    tags[i]!.classList.toggle("on", it === picked);
    tags[i]!.hidden = picked !== null && it !== picked;
  });
  if (dither) dither.render(stage, camera as never);
  else renderer.render(stage, camera);
  // (The handles go over the finished frame, whatever the look, so they are never pixelated or hidden.)
  gizmo.update(picked && picked.mesh.visible ? handleCentre(picked) : null, picked ? ringsOf(picked) : [WORLD_AXES[0]!, WORLD_AXES[1]!, WORLD_AXES[2]!]);
  gizmo.showPoints(picked && gizmo.mode === "points" ? worldPoints(picked) : null, chosen, hoverPoint);
  if (picked) {
    renderer.autoClear = false;
    renderer.clearDepth();
    renderer.render(gizmo.stage, camera);
    renderer.autoClear = true;
  }
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
(window as unknown as { __shapes: unknown }).__shapes = {
  get count() { return items.length; },
  get picked() { return picked?.label ?? null; },
  pick: (label: string) => pick(items.find((i) => i.label === label) ?? null),
  /** An item as it stands: its node, its points in the world and its mesh's box (for checks). */
  item(label: string) {
    const it = items.find((i) => i.label === label);
    if (!it) return null;
    const pos = it.mesh.geometry.getAttribute("position")!.array as Float32Array, min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < pos.length; i += 1) { min[i % 3] = Math.min(min[i % 3]!, pos[i]!); max[i % 3] = Math.max(max[i % 3]!, pos[i]!); }
    return { node: own(it), points: worldPoints(it), chosen: [...chosen], mesh: { min, max }, position: it.mesh.position.toArray() };
  },
  state,
};
