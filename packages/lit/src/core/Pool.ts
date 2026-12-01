// Automatic object pooling and canonical shared resource/geometry registries for KEEL.
//
// Prevents per-frame GC spikes (scratch objects/arrays/matrices) and deduplicates identical
// geometries, materials, and parametric primitives across recipes and 3D worlds so GPU buffers
// and VAOs are allocated once and shared by reference.

import { Geometry } from "./Geometry.ts";
import { Attribute } from "./Attribute.ts";
import { box, cone, cylinder, plane, ring, sphere, torus } from "../geometry/index.ts";

export interface PoolStats {
  readonly created: number;
  readonly reused: number;
  readonly active: number;
  readonly pooled: number;
  readonly maxSize: number;
}

export interface ObjectPool<T> {
  acquire(): T;
  release(item: T): void;
  /** Acquire an item, pass it to `fn`, and automatically release it in a finally block. */
  withItem<R>(fn: (item: T) => R): R;
  preallocate(count: number): void;
  drain(): void;
  readonly stats: PoolStats;
}

/** Zero-GC reusable pool for temporary math objects, scratch buffers, or recycled scene nodes. */
export function createPool<T>(
  factory: () => T,
  reset?: (item: T) => void,
  maxSize = 256,
): ObjectPool<T> {
  const free: T[] = [];
  let created = 0, reused = 0, active = 0;

  return {
    acquire(): T {
      active++;
      if (free.length > 0) {
        reused++;
        return free.pop()!;
      }
      created++;
      return factory();
    },
    release(item: T): void {
      if (active > 0) active--;
      reset?.(item);
      if (free.length < maxSize) free.push(item);
    },
    withItem<R>(fn: (item: T) => R): R {
      const item = this.acquire();
      try {
        return fn(item);
      } finally {
        this.release(item);
      }
    },
    preallocate(count: number): void {
      const target = Math.min(maxSize, Math.max(0, count));
      while (free.length < target) {
        created++;
        free.push(factory());
      }
    },
    drain(): void {
      free.length = 0;
    },
    get stats(): PoolStats {
      return { created, reused, active, pooled: free.length, maxSize };
    },
  };
}

export interface ResourcePoolStats {
  readonly unique: number;
  readonly totalRefs: number;
  readonly hits: number;
  readonly misses: number;
  readonly disposed: number;
}

export interface SharedResourcePool<V> {
  /** Return the existing shared resource for `key`, or build and register it once. */
  acquire(key: string, build: () => V): V;
  /** Decrement refcount; invokes `dispose` when refcount reaches 0 (unless pinned). */
  release(key: string): boolean;
  get(key: string): V | undefined;
  has(key: string): boolean;
  pin(key: string): void;
  clear(): void;
  readonly stats: ResourcePoolStats;
}

/** Reference-counted canonical sharing pool for geometries, materials, textures, and compiled recipes. */
export function createResourcePool<V>(dispose?: (value: V, key: string) => void): SharedResourcePool<V> {
  const entries = new Map<string, { value: V; refs: number; pinned: boolean }>();
  let hits = 0, misses = 0, disposed = 0;

  return {
    acquire(key: string, build: () => V): V {
      const e = entries.get(key);
      if (e) {
        e.refs++;
        hits++;
        return e.value;
      }
      misses++;
      const value = build();
      entries.set(key, { value, refs: 1, pinned: false });
      return value;
    },
    release(key: string): boolean {
      const e = entries.get(key);
      if (!e) return false;
      e.refs = Math.max(0, e.refs - 1);
      if (e.refs === 0 && !e.pinned) {
        entries.delete(key);
        dispose?.(e.value, key);
        disposed++;
        return true;
      }
      return false;
    },
    get(key: string): V | undefined {
      return entries.get(key)?.value;
    },
    has(key: string): boolean {
      return entries.has(key);
    },
    pin(key: string): void {
      const e = entries.get(key);
      if (e) e.pinned = true;
    },
    clear(): void {
      for (const [k, e] of entries) {
        dispose?.(e.value, k);
        disposed++;
      }
      entries.clear();
    },
    get stats(): ResourcePoolStats {
      let totalRefs = 0;
      for (const e of entries.values()) totalRefs += e.refs;
      return { unique: entries.size, totalRefs, hits, misses, disposed };
    },
  };
}

const q = (v: number): number => Math.round(v * 1e4) / 1e4;

/** Build a 3D line-segment strip/bar geometry along +Y from -0.5 to +0.5 with square cross-section `thickness`. */
function lineBarGeometry(thickness = 1): Geometry {
  return box(thickness, 1, thickness);
}

/** Build a centered rectangle geometry in XY (`width × height`) with optional subdivisions. */
function rectGeometry(w = 1, h = 1, sw = 1, sh = 1): Geometry {
  return plane(w, h, sw, sh);
}

/** Build a reusable open polyline ribbon geometry from normalized unit vertices. */
function unitQuadGeometry(): Geometry {
  const g = new Geometry();
  g.setAttribute("position", new Attribute(new Float32Array([-0.5, -0.5, 0, 0.5, -0.5, 0, -0.5, 0.5, 0, 0.5, 0.5, 0]), 3));
  g.setAttribute("normal", new Attribute(new Float32Array([0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1]), 3));
  g.setAttribute("uv", new Attribute(new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), 2));
  g.setIndex([0, 1, 2, 1, 3, 2]);
  g.computeBoundingSphere();
  return g;
}

export interface SharedGeometryPool {
  readonly resources: SharedResourcePool<Geometry>;
  /** Acquire any custom geometry under a canonical key. */
  getOrCreate(key: string, build: () => Geometry): Geometry;
  /** Create a lightweight Geometry sharing `base`'s vertex & index GPU buffers (safe for per-mesh InstanceAttributes). */
  share(base: Geometry): Geometry;
  box(w?: number, h?: number, d?: number, ws?: number, hs?: number, ds?: number): Geometry;
  rect(w?: number, h?: number, ws?: number, hs?: number): Geometry;
  plane(w?: number, h?: number, ws?: number, hs?: number): Geometry;
  quad(): Geometry;
  line(thickness?: number): Geometry;
  sphere(r?: number, ws?: number, hs?: number): Geometry;
  cylinder(rt?: number, rb?: number, h?: number, rs?: number, hs?: number, open?: boolean): Geometry;
  cone(r?: number, h?: number, rs?: number, hs?: number, open?: boolean): Geometry;
  ring(rIn?: number, rOut?: number, segs?: number): Geometry;
  torus(r?: number, tube?: number, rs?: number, ts?: number): Geometry;
  readonly stats: ResourcePoolStats;
}

/**
 * Create a lightweight Geometry shell that shares `base`'s vertex and index `Attribute`
 * references (zero duplicate CPU arrays and zero duplicate GPU WebGLBuffer uploads).
 * Safe for instanced meshes that attach distinct `InstanceAttribute`s: disposing the shell
 * only frees its own attributes and VAO while keeping `base`'s shared buffers alive.
 */
export function shareBaseGeometry(base: Geometry): Geometry {
  const g = new Geometry();
  g.index = base.index;
  const sharedAttrs = new Set<Attribute>();
  if (base.index) sharedAttrs.add(base.index);
  for (const name of Object.keys(base.attributes)) {
    const attr = base.attributes[name]!;
    g.attributes[name] = attr;
    sharedAttrs.add(attr);
  }
  if (base.boundingBox) g.boundingBox = base.boundingBox.clone();
  if (base.boundingSphere) g.boundingSphere = base.boundingSphere.clone();
  g.groups = base.groups.map((gr) => ({ ...gr }));
  g.drawRange = { ...base.drawRange };
  const baseDispose = g.dispose.bind(g);
  g.dispose = () => {
    if (g.index && sharedAttrs.has(g.index)) g.index = null;
    for (const name of Object.keys(g.attributes)) {
      if (sharedAttrs.has(g.attributes[name]!)) delete g.attributes[name];
    }
    baseDispose();
  };
  return g;
}

/**
 * Shared parametric primitive geometry pool: any recipe, instanced mesh, or scene module
 * requesting common shapes (box, rect, line, sphere, cylinder, cone, ring, torus) shares
 * one GPU Geometry buffer & bounding sphere automatically.
 */
export function createSharedGeometryPool(): SharedGeometryPool {
  const resources = createResourcePool<Geometry>((g) => g.dispose());
  const getOrCreate = (key: string, build: () => Geometry): Geometry =>
    resources.acquire(key, () => {
      const g = build();
      if (!g.boundingSphere) g.computeBoundingSphere();
      return g;
    });

  return {
    resources,
    getOrCreate,
    share: shareBaseGeometry,
    box: (w = 1, h = 1, d = 1, ws = 1, hs = 1, ds = 1) =>
      getOrCreate(`box:${q(w)}:${q(h)}:${q(d)}:${ws}:${hs}:${ds}`, () => box(w, h, d, ws, hs, ds)),
    rect: (w = 1, h = 1, ws = 1, hs = 1) =>
      getOrCreate(`rect:${q(w)}:${q(h)}:${ws}:${hs}`, () => rectGeometry(w, h, ws, hs)),
    plane: (w = 1, h = 1, ws = 1, hs = 1) =>
      getOrCreate(`plane:${q(w)}:${q(h)}:${ws}:${hs}`, () => plane(w, h, ws, hs)),
    quad: () => getOrCreate("quad:unit", unitQuadGeometry),
    line: (thickness = 1) => getOrCreate(`line:${q(thickness)}`, () => lineBarGeometry(thickness)),
    sphere: (r = 1, ws = 16, hs = 12) =>
      getOrCreate(`sphere:${q(r)}:${ws}:${hs}`, () => sphere(r, ws, hs)),
    cylinder: (rt = 1, rb = 1, h = 1, rs = 16, hs = 1, open = false) =>
      getOrCreate(`cyl:${q(rt)}:${q(rb)}:${q(h)}:${rs}:${hs}:${open ? 1 : 0}`, () => cylinder(rt, rb, h, rs, hs, open)),
    cone: (r = 1, h = 1, rs = 16, hs = 1, open = false) =>
      getOrCreate(`cone:${q(r)}:${q(h)}:${rs}:${hs}:${open ? 1 : 0}`, () => cone(r, h, rs, hs, open)),
    ring: (rIn = 0.5, rOut = 1, segs = 24) =>
      getOrCreate(`ring:${q(rIn)}:${q(rOut)}:${segs}`, () => ring(rIn, rOut, segs)),
    torus: (r = 1, tube = 0.25, rs = 12, ts = 24) =>
      getOrCreate(`torus:${q(r)}:${q(tube)}:${rs}:${ts}`, () => torus(r, tube, rs, ts)),
    get stats(): ResourcePoolStats {
      return resources.stats;
    },
  };
}
