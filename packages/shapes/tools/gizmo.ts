// The picked shape's handles, as an editor draws them: arrows to move it along x, y and z, rings to turn it round its
// three axes, cubes to size it, and dots on its points to pick and move them (one size for all three axes, so distances stay true). Drawn in their own stage
// over the finished frame, at a fixed size on screen; handles are hit and dragged in screen pixels.
import * as lit from "@keel-engine/lit";
import { boundsOf, meshOf, rotate } from "@keel-engine/shapes";
import type { MeshData, Node, Quat, V3 } from "@keel-engine/shapes";

/** Move, turn or size the shape; or pick its points and move those (with the move arrows). */
export type GizmoMode = "move" | "turn" | "size" | "points";
/** A handle: its mode and axis (0 x, 1 y, 2 z; -1 the size cube in the middle). */
export interface Handle { readonly mode: Exclude<GizmoMode, "points">; readonly axis: -1 | 0 | 1 | 2 }

const COLOURS = ["#e8504a", "#7ccf4a", "#4a8ae8"], HOVER = "#ffd166", MIDDLE = "#d8dce4";
const WORLD: readonly V3[] = [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
/** The gizmo's size: this share of its distance from the camera. */
const SCREEN_SHARE = 0.2;

/** The turn taking +y onto a unit vector. */
function fromY(a: V3): Quat {
  const d = a[1];
  if (d < -0.999999) return [1, 0, 0, 0];
  const q: [number, number, number, number] = [a[2], 0, -a[0], 1 + d];
  const n = Math.hypot(...q);
  return [q[0] / n, q[1] / n, q[2] / n, q[3] / n];
}
/** A node stood on y = 0, its bottom lifted by `from`. */
function stand(node: Node, from: number): Node {
  return { ...node, at: [0, from - boundsOf(node).min[1], 0] };
}

export interface Gizmo {
  readonly stage: lit.Stage;
  mode: GizmoMode;
  /** Where it stands and the three axes its rings turn round, or null to hide it. */
  update(centre: V3 | null, rings: readonly [V3, V3, V3]): void;
  /** The handle under a point on screen, in CSS pixels. */
  hit(x: number, y: number): Handle | null;
  hover(h: Handle | null): void;
  /** Dots on the points (world positions), the picked ones and the one under the pointer lit; null hides them. */
  showPoints(points: readonly V3[] | null, picked: ReadonlySet<number>, hovered: number | null): void;
  /** The point under a point on screen: the nearest the camera of those within a few pixels. */
  pointAt(x: number, y: number, points: readonly V3[]): number | null;
  /** Pixels on screen for one metre along an axis from the centre, as a 2D vector. */
  screenAxis(axis: V3): [number, number];
  /** The centre on screen, CSS pixels. */
  screenCentre(): [number, number];
  /** Metres per handle length (the gizmo's world size this frame). */
  readonly size: number;
}

export function createGizmo(camera: lit.PerspectiveCamera, toGeometry: (m: MeshData) => lit.Geometry): Gizmo {
  const stage = new lit.Stage();
  const material = (colour: string): lit.FlatMaterial => new lit.FlatMaterial({ color: colour });
  const meshOfNode = (n: Node): lit.Geometry => toGeometry(meshOf(n, { detail: 3 }));
  const shaft: Node = stand({ shape: "cylinder", params: { radius: 0.014, height: 0.8 } }, 0);
  const arrow = meshOfNode({ op: "union", parts: [shaft, stand({ shape: "cone", params: { radius: 0.06, height: 0.2 } }, 0.8)] });
  const stick = meshOfNode({ op: "union", parts: [shaft, stand({ shape: "box", params: { width: 0.12, height: 0.12, depth: 0.12 } }, 0.8)] });
  const ring = meshOfNode({ shape: "torus", params: { radius: 1, tube: 0.014 } });
  const cube = meshOfNode({ shape: "box", params: { width: 0.16, height: 0.16, depth: 0.16 } });
  const dot = meshOfNode({ shape: "box", params: { width: 1, height: 1, depth: 1 } });
  const dotLooks = { plain: material("#f4f6fa"), picked: material(HOVER), hovered: material("#8fd3ff") };
  const dots = new lit.Group();
  stage.add(dots);

  const groups: Record<Exclude<GizmoMode, "points">, lit.Group> = { move: new lit.Group(), turn: new lit.Group(), size: new lit.Group() };
  const parts = new Map<string, lit.Mesh>();
  const key = (h: Handle): string => `${h.mode}:${String(h.axis)}`;
  const add = (h: Handle, g: lit.Geometry, colour: string): lit.Mesh => {
    const m = new lit.Mesh(g, material(colour));
    m.userData.colour = colour;
    if (h.mode !== "turn" && h.axis >= 0) {
      const q = fromY(WORLD[h.axis]!);
      m.quaternion.set(q[0], q[1], q[2], q[3]);
    }
    groups[h.mode].add(m);
    parts.set(key(h), m);
    return m;
  };
  for (const axis of [0, 1, 2] as const) {
    add({ mode: "move", axis }, arrow, COLOURS[axis]!);
    add({ mode: "turn", axis }, ring, COLOURS[axis]!);
    add({ mode: "size", axis }, stick, COLOURS[axis]!);
  }
  add({ mode: "size", axis: -1 }, cube, MIDDLE);
  stage.add(groups.move, groups.turn, groups.size);

  let centre: V3 | null = null, size = 1, axes: readonly [V3, V3, V3] = [WORLD[0]!, WORLD[1]!, WORLD[2]!], hovered: string | null = null;
  const v = new lit.Vector3();
  const toScreen = (p: readonly number[]): [number, number] => {
    v.set(p[0]!, p[1]!, p[2]!).project(camera);
    return [(v.x * 0.5 + 0.5) * innerWidth, (-v.y * 0.5 + 0.5) * innerHeight];
  };
  const along = (axis: V3, t: number): V3 => [centre![0] + axis[0] * t, centre![1] + axis[1] * t, centre![2] + axis[2] * t];
  /** Pixels from a point to a segment. */
  const toSegment = (p: [number, number], a: [number, number], b: [number, number]): number => {
    const dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy;
    const t = l ? Math.max(0, Math.min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / l)) : 0;
    return Math.hypot(p[0] - a[0] - dx * t, p[1] - a[1] - dy * t);
  };

  const gizmo: Gizmo = {
    stage,
    mode: "move",
    get size() { return size; },
    update(at, rings) {
      centre = at;
      axes = rings;
      // (Picking points moves them with the move arrows.)
      const showing = gizmo.mode === "points" ? "move" : gizmo.mode;
      for (const [m, g] of Object.entries(groups)) g.visible = at !== null && m === showing;
      if (!at) return;
      size = Math.hypot(camera.position.x - at[0], camera.position.y - at[1], camera.position.z - at[2]) * SCREEN_SHARE;
      for (const g of Object.values(groups)) {
        g.position.set(at[0], at[1], at[2]);
        g.scale.setScalar(size);
      }
      rings.forEach((a, i) => {
        const q = fromY(a);
        parts.get(`turn:${String(i)}`)!.quaternion.set(q[0], q[1], q[2], q[3]);
      });
    },
    hit(x, y) {
      if (!centre) return null;
      const p: [number, number] = [x, y], c = toScreen(centre);
      const mode = gizmo.mode === "points" ? "move" : gizmo.mode;
      let best: Handle | null = null, near = 9;
      const consider = (h: Handle, d: number): void => { if (d < near) { near = d; best = h; } };
      if (mode === "size") consider({ mode: "size", axis: -1 }, Math.hypot(x - c[0], y - c[1]) - 6);
      for (const axis of [0, 1, 2] as const) {
        if (mode === "turn") {
          const a = axes[axis]!, u = rotate(fromY(a), [1, 0, 0]), w = rotate(fromY(a), [0, 0, 1]);
          let prev: [number, number] | null = null, d = Infinity;
          for (let i = 0; i <= 48; i += 1) {
            const t = (i / 48) * Math.PI * 2, s = toScreen([0, 1, 2].map((k) => centre![k]! + (u[k]! * Math.cos(t) + w[k]! * Math.sin(t)) * size));
            if (prev) d = Math.min(d, toSegment(p, prev, s));
            prev = s;
          }
          consider({ mode: "turn", axis }, d);
        } else {
          consider({ mode, axis }, toSegment(p, c, toScreen(along(WORLD[axis]!, size))));
        }
      }
      return best;
    },
    hover(h) {
      const k = h ? key(h) : null;
      if (k === hovered) return;
      for (const [name, m] of parts) (m.material as lit.FlatMaterial).color.set(name === k ? HOVER : m.userData.colour as string);
      hovered = k;
    },
    showPoints(points, picked, hovered) {
      dots.visible = points !== null;
      if (!points) return;
      while (dots.children.length < points.length) dots.add(new lit.Mesh(dot, dotLooks.plain));
      dots.children.forEach((d, i) => {
        const m = d as lit.Mesh, p = points[i];
        m.visible = p !== undefined;
        if (!p) return;
        m.position.set(p[0], p[1], p[2]);
        m.scale.setScalar(Math.hypot(camera.position.x - p[0], camera.position.y - p[1], camera.position.z - p[2]) * (picked.has(i) || hovered === i ? 0.016 : 0.011));
        m.material = picked.has(i) ? dotLooks.picked : hovered === i ? dotLooks.hovered : dotLooks.plain;
      });
    },
    pointAt(x, y, points) {
      let best: number | null = null, far = Infinity;
      points.forEach((p, i) => {
        const s = toScreen(p);
        if (Math.hypot(s[0] - x, s[1] - y) > 8 || v.z > 1) return;
        const d = Math.hypot(camera.position.x - p[0], camera.position.y - p[1], camera.position.z - p[2]);
        if (d < far) { far = d; best = i; }
      });
      return best;
    },
    screenAxis(axis) {
      const c = toScreen(centre!), e = toScreen(along(axis, 1));
      return [e[0] - c[0], e[1] - c[1]];
    },
    screenCentre: () => toScreen(centre!),
  };
  return gizmo;
}
