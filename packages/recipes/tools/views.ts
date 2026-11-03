// The views page (views.html): draws what look.mjs hands it, a recipe already built into meshes, copies and
// cameras, and gives back each frame as a PNG and all of them as one labelled sheet. It knows nothing of recipe
// kinds. A soft floor under the thing and a sun over its front-left shoulder, so shape and contact both read; any
// of voxel-dither's pixel styles instead of plain colour.
import * as lit from "@keel-engine/lit";
import { DITHER_STYLES, createVoxelDither } from "keel-modules/voxel-dither";

interface MeshIn { positions: number[]; normals: number[]; indices: number[] }
interface PlacedIn { mesh: string; matrix: number[]; colour: string }
interface CameraIn { position: number[]; target: number[]; up: number[]; fov: number; near: number; far: number }
interface FrameIn { label: string; placed: PlacedIn[]; camera: CameraIn }
export interface RenderIn {
  meshes: Record<string, MeshIn>;
  frames: FrameIn[];
  /** Pixels per side of each frame. */
  size: number;
  /** "realism" or one of voxel-dither's styles. */
  look: string;
  /** The floor's height (the thing's lowest point), or null for none. */
  floor: number | null;
  /** How wide the floor reaches, metres. */
  reach: number;
}

const renderer = lit.createLitRenderer({ antialias: true, preserveDrawingBuffer: true });
renderer.outputColorSpace = "srgb";
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = "pcf-soft";
const canvas = renderer.domElement as HTMLCanvasElement;
document.body.append(canvas);

function geometry(m: MeshIn): lit.Geometry {
  const g = new lit.Geometry();
  g.setAttribute("position", new lit.Attribute(Float32Array.from(m.positions), 3));
  g.setAttribute("normal", new lit.Attribute(Float32Array.from(m.normals), 3));
  g.setIndex(new lit.Attribute(Uint32Array.from(m.indices), 1));
  return g;
}

async function render(input: RenderIn): Promise<string[]> {
  renderer.setPixelRatio(1);
  renderer.setSize(input.size, input.size);
  const r = Math.max(0.25, input.reach);
  const stage = new lit.Stage();
  // (The floor runs out past the frame and matches the sky behind it, so no horizon line cuts the picture.)
  stage.background = new lit.Color("#2b3038");
  stage.fog = new lit.Fog("#2b3038", r * 4, r * 14);
  const sky = new lit.SkyLight("#e3ebff", "#5a5046", 1.7), sun = new lit.SunLight("#fff1dc", 2.9);
  sun.castShadow = true;
  sun.shadow.mapSize.set(2048, 2048);
  Object.assign(sun.shadow.camera, { left: -r, right: r, top: r, bottom: -r, near: 0.01, far: r * 8 });
  stage.add(sky, sun, sun.target);
  if (input.floor !== null) {
    const floor = new lit.Mesh(geometry({ positions: [-1, 0, -1, 1, 0, -1, 1, 0, 1, -1, 0, 1].map((v, i) => (i % 3 === 1 ? input.floor! - 0.001 : v * r * 20)), normals: [0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0], indices: [0, 2, 1, 0, 3, 2] }), new lit.LitMaterial({ color: "#2f343c", roughness: 0.95 }));
    floor.receiveShadow = true;
    stage.add(floor);
  }
  const geometries = new Map(Object.entries(input.meshes).map(([id, m]) => [id, geometry(m)]));
  const materials = new Map<string, lit.LitMaterial>();
  const material = (colour: string): lit.LitMaterial => {
    let m = materials.get(colour);
    if (!m) { m = new lit.LitMaterial({ color: colour, roughness: 0.6, metalness: 0.04 }); materials.set(colour, m); }
    return m;
  };
  const camera = new lit.PerspectiveCamera(30, 1, 0.01, 100);
  let dither: ReturnType<typeof createVoxelDither> | null = null;
  if (input.look !== "realism") {
    if (!(input.look in DITHER_STYLES)) throw new RangeError(`Unknown look "${input.look}"; the looks are realism, ${Object.keys(DITHER_STYLES).join(", ")}`);
    renderer.toneMapping = "none";
    dither = createVoxelDither(lit as never, renderer as never, { style: input.look });
    dither.setSize(input.size, input.size, 1);
  } else renderer.toneMapping = "neutral";

  const out: string[] = [];
  let drawn: lit.Mesh[] = [];
  for (const frame of input.frames) {
    for (const m of drawn) stage.remove(m);
    drawn = frame.placed.map((p) => {
      const mesh = new lit.Mesh(geometries.get(p.mesh)!, material(p.colour));
      mesh.matrixAutoUpdate = false;
      mesh.matrix.fromArray(p.matrix);
      mesh.castShadow = true;
      mesh.receiveShadow = true;
      stage.add(mesh);
      return mesh;
    });
    if (dither) dither.shade(stage as never);
    const c = frame.camera;
    camera.fov = c.fov;
    // (Near and far take in the floor, from under the camera to its fogged edge, not just the thing.)
    const away = Math.hypot(c.position[0]! - c.target[0]!, c.position[1]! - c.target[1]!, c.position[2]! - c.target[2]!);
    camera.near = Math.min(c.near, away * 0.05);
    camera.far = Math.max(c.far, away + r * 20);
    camera.position.set(c.position[0]!, c.position[1]!, c.position[2]!);
    camera.up.set(c.up[0]!, c.up[1]!, c.up[2]!);
    camera.lookAt(c.target[0]!, c.target[1]!, c.target[2]!);
    camera.updateProjectionMatrix();
    // (The sun stands over the thing's front-left shoulder, whichever side the camera is on.)
    sun.target.position.set(c.target[0]!, c.target[1]!, c.target[2]!);
    sun.position.set(c.target[0]! + r * 1.2, c.target[1]! + r * 3, c.target[2]! + r * 2);
    if (dither) dither.render(stage as never, camera as never);
    else renderer.render(stage, camera);
    out.push(canvas.toDataURL("image/png"));
  }
  dither?.dispose();
  for (const g of geometries.values()) g.dispose();
  return out;
}

/** The frames on one sheet, `columns` across, each with its label under it. */
async function sheet(images: string[], labels: string[], columns: number, title: string): Promise<string> {
  const loaded = await Promise.all(images.map((src) => new Promise<HTMLImageElement>((done) => { const i = new Image(); i.onload = () => done(i); i.src = src; })));
  const w = loaded[0]?.width ?? 1, h = loaded[0]?.height ?? 1, label = 22, head = 30, cols = Math.min(columns, loaded.length), rows = Math.ceil(loaded.length / cols);
  const canvas = document.createElement("canvas");
  canvas.width = cols * w;
  canvas.height = head + rows * (h + label);
  const g = canvas.getContext("2d")!;
  g.fillStyle = "#16181d";
  g.fillRect(0, 0, canvas.width, canvas.height);
  g.fillStyle = "#e8eaee";
  g.font = "bold 16px system-ui, sans-serif";
  g.fillText(title, 10, 21);
  g.font = "13px system-ui, sans-serif";
  loaded.forEach((img, i) => {
    const x = (i % cols) * w, y = head + Math.floor(i / cols) * (h + label);
    g.drawImage(img, x, y);
    g.fillStyle = "#c9ced8";
    g.fillText(labels[i] ?? "", x + 8, y + h + 15);
  });
  return canvas.toDataURL("image/png");
}

(window as unknown as { __views: unknown }).__views = { render, sheet, ready: true };
