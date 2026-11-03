// The shape gallery (gallery.html): every catalog shape at its defaults, then the booleans, lit by keel/lit and turning
// slowly. ?detail=0..6 fixes the level (default: picked from each shape's size on screen); ?wire shows the triangles.
import * as lit from "@keel-engine/lit";
import { SHAPES, boundsOf, createShapeCache, meshOf } from "@keel-engine/shapes";
import type { MeshData, Node } from "@keel-engine/shapes";

const params = new URLSearchParams(location.search);
const fixed = params.has("detail") ? Number(params.get("detail")) : null;

const renderer = lit.createLitRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.outputColorSpace = "srgb";
renderer.toneMapping = "neutral";
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = "pcf-soft";
document.body.append(renderer.domElement);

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

const ball: Node = { shape: "sphere", params: { radius: 0.42 }, at: [0.3, 0.3, 0.3] };
const cube: Node = { shape: "rounded-box", params: { width: 0.8, height: 0.8, depth: 0.8, round: 0.08 } };
const items: { label: string; node: Node }[] = [
  ...SHAPES.map((s) => ({ label: s.label, node: { shape: s.id } as Node })),
  { label: "Cut", node: { op: "cut", parts: [cube, ball] } },
  { label: "Smooth union", node: { op: "smooth", k: 0.25, parts: [cube, ball] } },
  { label: "Intersection", node: { op: "intersect", parts: [cube, { ...ball, params: { radius: 0.55 }, at: [0, 0, 0] }] } },
  { label: "Union, placed", node: { op: "union", parts: [{ shape: "cylinder", params: { radius: 0.08, height: 0.9 } }, { shape: "cone", params: { radius: 0.3, height: 0.4 }, at: [0, 0.6, 0] }, { shape: "torus", params: { radius: 0.3, tube: 0.05 }, at: [0, -0.2, 0], turn: [Math.SQRT1_2, 0, 0, Math.SQRT1_2] }] } },
];

const cols = 6, gap = 1.6, rows = Math.ceil(items.length / cols);
const hues = ["#c8775a", "#d9b25c", "#7fa865", "#5f9fb0", "#8a7cc4", "#c46f9a"];
const cache = createShapeCache();
const toGeometry = (m: MeshData): lit.Geometry => {
  const g = new lit.Geometry();
  g.setAttribute("position", new lit.Attribute(m.positions, 3));
  g.setAttribute("normal", new lit.Attribute(m.normals, 3));
  g.setIndex(new lit.Attribute(m.indices, 1));
  return g;
};
const meshes = items.map(({ node }, i) => {
  const x = (i % cols - (cols - 1) / 2) * gap, z = (Math.floor(i / cols) - (rows - 1) / 2) * gap;
  const data = fixed === null ? cache.meshOnScreen(node, 160) : "op" in node && node.op !== "union" ? meshOf(node, { detail: fixed }) : cache.mesh(node, fixed);
  const mesh = new lit.Mesh(toGeometry(data), new lit.LitMaterial({ color: hues[i % hues.length]!, roughness: 0.55, metalness: 0.05, wireframe: params.has("wire") }));
  // (Each stands on the floor, its own height up; a turning shape's bounds are its widest reach round y.)
  mesh.position.set(x, -boundsOf(node).min[1], z);
  mesh.castShadow = true;
  mesh.receiveShadow = true;
  stage.add(mesh);
  return mesh;
});
const floor = new lit.Mesh(lit.plane(cols * gap + 2, rows * gap + 2), new lit.LitMaterial({ color: "#5b5f66", roughness: 0.9 }));
floor.rotation.x = -Math.PI / 2;
floor.receiveShadow = true;
stage.add(floor);

const labels = document.getElementById("labels")!;
const tags = items.map(({ label }) => {
  const el = document.createElement("span");
  el.textContent = label;
  labels.append(el);
  return el;
});

function resize(): void {
  renderer.setSize(innerWidth, innerHeight);
  camera.aspect = innerWidth / innerHeight;
  // (Back far enough that all six columns fit the frame's width.)
  const back = Math.max(10, (cols * gap + 1) / 2 / Math.tan((camera.fov * Math.PI) / 360) / camera.aspect);
  camera.position.set(0, back * 0.8, back * 0.8);
  camera.lookAt(0, 0.4, 0.4);
  camera.updateProjectionMatrix();
}
addEventListener("resize", resize);
resize();

const v = new lit.Vector3();
function frame(t: number): void {
  meshes.forEach((m, i) => {
    m.rotation.y = t / 2400 + i * 0.4;
    v.set(m.position.x, 0, m.position.z).project(camera);
    tags[i]!.style.transform = `translate(${String((v.x * 0.5 + 0.5) * innerWidth)}px, ${String((-v.y * 0.5 + 0.5) * innerHeight + 6)}px) translate(-50%, 0)`;
  });
  renderer.render(stage, camera);
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
(window as unknown as { __shapes: unknown }).__shapes = { count: items.length, triangles: meshes.reduce((s, m) => s + (m.geometry.index?.count ?? 0) / 3, 0) };
