// The post-generation pass on a KEEL lit scene graph (@keel-engine/lit): what a game calls after a character, car
// or set has been generated from its seed. Each call is cached per scene key; nothing is baked offline.
//
//   cullCoveredLayers(root, stacks, key)  covered triangles of inner layers removed (index rewrite on a private geometry)
//   createStaticMerger().merge(root, key) exact merges (same parent, material, local matrix, layout), verified every
//                                         frame: any change to a source (visibility, material, matrix, layers) undoes
//                                         its group, so a merge never shows a stale part
//   viewFloors(camera, px)                the view's sub-pixel floor (lit ViewCull.minScreenPx)
import { Attribute, Geometry, Mesh, Node, Matrix4 } from "@keel-engine/lit";
import type { Camera } from "@keel-engine/lit";
import { coveredTriangles, compactIndex, type ClassifyOptions } from "./occlusion.ts";
import { bestKernel } from "./occlusion-wasm.ts";
import { planMerges, mergeArrays, type FlatGeometry, type MergePart } from "./merge.ts";
import { createSceneCache } from "./cache.ts";
import { createViewTiers, type CameraClass, type ObjectRole, type TierPolicy, type TierState } from "./tiers.ts";

type AnyMesh = Mesh & { geometry: Geometry; material: any; isInstances?: boolean; isSkinnedMesh?: boolean; raycast: (...a: any[]) => void };

const isMesh = (o: Node): o is AnyMesh => (o as any).isMesh === true;
const partName = (m: AnyMesh): string | undefined => (m.geometry as any)?.partName;

/** A layer stack: the inner part and the parts over it, by name (geometry.partName, or the mesh name). */
export interface LayerStack { readonly inner: string; readonly outers: readonly string[] }

export interface LayerReport { part: string; triangles: number; culled: number; ms: number; kernel: string; cached: boolean }

const maskCache = createSceneCache<Map<string, Uint8Array>>(16);

function localPositions(m: AnyMesh, toCommon: Matrix4): Float32Array {
  const a = m.geometry.getAttribute("position")!, src = a.array as ArrayLike<number>, n = a.count, e = toCommon.elements;
  const out = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    const x = src[i * a.itemSize]!, y = src[i * a.itemSize + 1]!, z = src[i * a.itemSize + 2]!;
    out[i * 3] = e[0]! * x + e[4]! * y + e[8]! * z + e[12]!;
    out[i * 3 + 1] = e[1]! * x + e[5]! * y + e[9]! * z + e[13]!;
    out[i * 3 + 2] = e[2]! * x + e[6]! * y + e[10]! * z + e[14]!;
  }
  return out;
}
function indexOf(g: Geometry): ArrayLike<number> {
  const ix = g.getIndex();
  if (ix) return ix.array as ArrayLike<number>;
  const n = g.getAttribute("position")!.count, s = new Uint32Array(n);
  for (let i = 0; i < n; i++) s[i] = i;
  return s;
}

/**
 * Remove the covered triangles of each stack's inner part, for every group of sibling parts under `root` that holds
 * the stack. The inner mesh gets a private geometry (attributes shared, a new index), so other users of the original
 * geometry are untouched. `key`: the outfit/seed/pose-set key the masks are cached by.
 */
export function cullCoveredLayers(root: Node, stacks: readonly LayerStack[], key: string, opts: ClassifyOptions = {}): LayerReport[] {
  root.updateWorldMatrix(true, true);
  const byParent = new Map<Node, Map<string, AnyMesh>>();
  root.traverse((o) => {
    if (!isMesh(o) || o.isInstances || !o.parent) return;
    const n = partName(o) ?? o.name;
    if (!n) return;
    let m = byParent.get(o.parent); if (!m) byParent.set(o.parent, (m = new Map()));
    if (!m.has(n)) m.set(n, o);
  });
  const out: LayerReport[] = [];
  const masks = maskCache.get(key, () => new Map());
  let gi = 0;
  for (const parts of byParent.values()) {
    const g = gi++;
    for (const st of stacks) {
      const inner = parts.get(st.inner);
      const outers = st.outers.map((n) => parts.get(n)).filter((m): m is AnyMesh => !!m && m.visible);
      if (!inner || !outers.length || (inner.userData as any).keelCulled) continue;
      const mk = `${g}:${st.inner}<${st.outers.join("+")}`;
      const cached = masks.has(mk);
      const inv = new Matrix4().copy(inner.matrixWorld).invert();
      const rel = (m: AnyMesh) => new Matrix4().multiplyMatrices(inv, m.matrixWorld);
      const t0 = performance.now();
      let keep = masks.get(mk);
      let kernel = "cache";
      const idx = indexOf(inner.geometry);
      if (!keep) {
        const side = inner.material?.side;
        const r = coveredTriangles({ pos: localPositions(inner, new Matrix4()), index: idx },
          outers.map((m) => ({ pos: localPositions(m, rel(m)), index: indexOf(m.geometry) })),
          { oneSided: side === undefined || side === "front" || side === 0, ...opts, kernel: bestKernel() });
        keep = r.keep; kernel = r.kernel;
        masks.set(mk, keep);
      }
      const nT = keep.length;
      let culled = 0;
      for (let t = 0; t < nT; t++) culled += keep[t] ? 0 : 1;
      if (culled > 0) {
        const src = inner.geometry, g2 = new Geometry();
        for (const [n, a] of Object.entries((src as any).attributes as Record<string, Attribute>)) g2.setAttribute(n, a);
        g2.setIndex(new Attribute(compactIndex(idx, keep), 1));
        g2.boundingSphere = src.boundingSphere; g2.boundingBox = src.boundingBox;
        (g2 as any).partName = (src as any).partName;
        g2.userData = { ...src.userData, keelCoveredFrom: src };
        inner.geometry = g2;
      }
      (inner.userData as any).keelCulled = { culled, of: nT };
      out.push({ part: st.inner, triangles: nT, culled, ms: performance.now() - t0, kernel, cached });
    }
  }
  return out;
}

/** Undo cullCoveredLayers on a subtree (the outfit changed: cull again with the new key). */
export function restoreCoveredLayers(root: Node): void {
  root.traverse((o) => {
    if (!isMesh(o)) return;
    const from = (o.geometry?.userData as any)?.keelCoveredFrom;
    if (from) o.geometry = from;
    delete (o.userData as any).keelCulled;
  });
}

interface WatchedNode { node: Node; mx: Float32Array }
interface Group { merged: AnyMesh; sources: { m: AnyMesh; mat: unknown; mask: number; parent: Node }[]; watched: WatchedNode[] }

const defaultHook = Node.prototype.onBeforeRender;

/** Mark a subtree as dynamic so createStaticMerger never merges it or its descendants. */
export function markDynamic(node: Node): void {
  (node.userData as any).keelDynamic = true;
}

export interface StaticMergeOptions {
  /** Also bake static child/mesh transforms relative to `root` even when the material is not tagged `keelBakeTransforms`. */
  bakeTransforms?: boolean;
}

/** Exact static merges (plus transform-baked static merges where opted in or shading is world-space) with per-frame verification. */
export function createStaticMerger() {
  const groups: Group[] = [];
  const reasons: Record<string, number> = {};
  let undone = 0;
  const layout = (g: Geometry) => Object.entries((g as any).attributes as Record<string, Attribute>).map(([n, a]) => `${n}${a.itemSize}${a.normalized ? "n" : ""}`).sort().join(",") + (g.getIndex() ? ":i" : ":n");
  const ok = (m: AnyMesh, underDynamic: boolean) => !underDynamic && !m.isInstances && !m.isSkinnedMesh && !m.name && !(m.userData as any).keelMerged
    && !(m.userData as any).keelDynamic && m.visible && m.layers.mask !== 0
    && m.onBeforeRender === defaultHook && (m as any).onAfterRender === (Node.prototype as any).onAfterRender
    && !Array.isArray(m.material) && m.geometry.groups.length === 0 && Object.keys(m.geometry.morphAttributes).length === 0
    && m.geometry.drawRange.start === 0 && m.geometry.drawRange.count === Infinity && !!m.geometry.getAttribute("position")
    && !(m as any).morphTargetInfluences
    // (float attributes only: a normalized byte colour copied into the merged float array would read 255, not 1)
    && Object.values((m.geometry as any).attributes as Record<string, Attribute>).every((a) => a.array instanceof Float32Array && a.array.length === a.count * a.itemSize);
  const undo = (g: Group) => {
    g.merged.parent?.remove(g.merged);
    for (const s of g.sources) if (s.m.layers.mask === 0) s.m.layers.mask = s.mask;
    g.merged.geometry.dispose();
    undone++;
  };
  return {
    /** Merge what can be merged under root (call once per generated car/set; idempotent). */
    merge(root: Node, opts: StaticMergeOptions = {}): { before: number; after: number; groups: number } {
      root.updateWorldMatrix(true, true);
      const invRoot = new Matrix4().copy(root.matrixWorld).invert();
      const entries: { m: AnyMesh; dynamic: boolean; ancestors: Node[] }[] = [];
      const walk = (o: Node, dyn: boolean, chain: Node[]) => {
        const d = dyn || !!(o.userData as any)?.keelDynamic;
        if (isMesh(o)) entries.push({ m: o, dynamic: d, ancestors: chain });
        const nextChain = o === root ? chain : [...chain, o];
        for (const c of (o as any).children as Node[] ?? []) walk(c, d, nextChain);
      };
      walk(root, false, []);
      const meshes = entries.map((e) => e.m);
      const ids = new Map<unknown, number>();
      const idOf = (x: unknown) => { let v = ids.get(x); if (v === undefined) ids.set(x, (v = ids.size)); return v; };
      const bakedFlag = new Array<boolean>(meshes.length).fill(false);
      const parts: MergePart[] = entries.map(({ m, dynamic, ancestors }, id) => {
        const can = ok(m, dynamic);
        const wantBake = can && (!!opts.bakeTransforms || !!(m.material?.userData as any)?.keelBakeTransforms)
          && ancestors.every((a) => !a.name && !(a.userData as any)?.keelDynamic && a.visible);
        if (wantBake) {
          bakedFlag[id] = true;
          return {
            id, mergeable: true,
            key: ["bake", idOf(root), idOf(m.material), layout(m.geometry),
              m.renderOrder, m.castShadow ? 1 : 0, (m as any).receiveShadow ? 1 : 0, m.frustumCulled ? 1 : 0, m.layers.mask, m.matrixAutoUpdate ? 1 : 0].join("|"),
          };
        }
        return {
          id, mergeable: can,
          key: ["exact", idOf(m.parent), idOf(m.material), Array.from(m.matrix.elements, (v) => v.toFixed(6)).join(","), layout(m.geometry),
            m.renderOrder, m.castShadow ? 1 : 0, (m as any).receiveShadow ? 1 : 0, m.frustumCulled ? 1 : 0, m.layers.mask, m.matrixAutoUpdate ? 1 : 0].join("|"),
        };
      });
      const plan = planMerges(parts);
      for (const ids0 of plan) {
        const isBaked = bakedFlag[ids0[0]!]!;
        const srcEntries = ids0.map((i) => entries[i]!);
        const src = srcEntries.map((e) => e.m);
        const flat: FlatGeometry[] = src.map((m) => ({
          attributes: Object.fromEntries(Object.entries((m.geometry as any).attributes as Record<string, Attribute>).map(([n, a]) => [n, { array: a.array as ArrayLike<number>, itemSize: a.itemSize, normalized: a.normalized }])),
          index: m.geometry.getIndex()?.array as ArrayLike<number> | null ?? null,
          vertexCount: m.geometry.getAttribute("position")!.count,
        }));
        const rels = isBaked ? src.map((m) => new Matrix4().multiplyMatrices(invRoot, m.matrixWorld).elements) : undefined;
        const r = mergeArrays(flat, rels);
        const g = new Geometry();
        for (const [n, a] of Object.entries(r.attributes)) g.setAttribute(n, new Attribute(a.array, a.itemSize, a.normalized));
        g.setIndex(new Attribute(r.index, 1));
        g.computeBoundingSphere(); g.computeBoundingBox();
        const first = src[0]!;
        const merged = new Mesh(g, first.material) as AnyMesh;
        if (isBaked) {
          merged.matrixAutoUpdate = false;
          merged.matrix.identity();
        } else {
          merged.matrixAutoUpdate = first.matrixAutoUpdate;
          merged.position.copy(first.position); merged.quaternion.copy(first.quaternion); merged.scale.copy(first.scale);
          merged.matrix.copy(first.matrix);
        }
        merged.renderOrder = first.renderOrder; merged.castShadow = first.castShadow; (merged as any).receiveShadow = (first as any).receiveShadow;
        merged.frustumCulled = first.frustumCulled; merged.layers.mask = first.layers.mask;
        (merged.userData as any).keelMerged = { parts: src.length };
        const seenWatch = new Set<Node>();
        const watched: WatchedNode[] = [];
        for (const e of srcEntries) {
          if (!seenWatch.has(e.m)) { seenWatch.add(e.m); watched.push({ node: e.m, mx: Float32Array.from(e.m.matrix.elements) }); }
          if (isBaked) for (const a of e.ancestors) if (!seenWatch.has(a)) { seenWatch.add(a); watched.push({ node: a, mx: Float32Array.from(a.matrix.elements) }); }
        }
        const sources = src.map((m) => ({ m, mat: m.material, mask: m.layers.mask, parent: m.parent! }));
        // picking still lands on the original parts: the merged draw delegates its raycast to them
        merged.raycast = (rc: any, hits: any[]) => { for (const s of sources) { const k = s.m.layers.mask; s.m.layers.mask = s.mask; try { s.m.raycast(rc, hits); } finally { s.m.layers.mask = k; } } };
        (isBaked ? root : first.parent!).add(merged);
        for (const s of sources) s.m.layers.mask = 0;   // (out of every view; still in the graph, still raycast through the merge)
        groups.push({ merged, sources, watched });
      }
      return { before: meshes.length, after: meshes.length - plan.reduce((s, l) => s + l.length - 1, 0), groups: plan.length };
    },
    /** Per frame, before rendering: undo any group whose sources changed. */
    verify(): void {
      for (let i = groups.length - 1; i >= 0; i--) {
        const g = groups[i]!;
        let bad: string | null = g.merged.parent ? null : "detached";
        for (const s of g.sources) {
          if (bad) break;
          const m = s.m;
          bad = !m.visible ? "visible" : m.material !== s.mat ? "material" : m.parent !== s.parent ? "parent" : null;
          if (bad) break;
          // (a layer change on a source is its new intended mask, e.g. a shadow system enabling its caster layer: the
          // merged draw takes it, the source stays out of every view)
          if (m.layers.mask !== 0) { s.mask = m.layers.mask; m.layers.mask = 0; }
        }
        if (!bad) {
          for (const w of g.watched) {
            const e = w.node.matrix.elements;
            for (let k = 0; k < 16; k++) if (e[k] !== w.mx[k]) { bad = "matrix"; break; }
            if (bad) break;
          }
        }
        if (!bad) { const k = g.sources[0]!.mask; if (g.sources.some((x) => x.mask !== k)) bad = "layers"; else if (g.merged.layers.mask !== k) g.merged.layers.mask = k; }
        if (bad) { reasons[bad] = (reasons[bad] ?? 0) + 1; undo(g); groups.splice(i, 1); }
      }
    },
    /** Undo every merge under root (it is being disposed or regenerated). */
    release(root?: Node): void {
      for (let i = groups.length - 1; i >= 0; i--) {
        const g = groups[i]!;
        let inside = !root;
        if (root) g.merged.traverseAncestors((a) => { if (a === root) inside = true; });
        if (inside) { undo(groups[i]!); groups.splice(i, 1); }
      }
    },
    get stats() { return { groups: groups.length, sources: groups.reduce((s, g) => s + g.sources.length, 0), undone, reasons: { ...reasons } }; },
  };
}
export type StaticMerger = ReturnType<typeof createStaticMerger>;

/** Set a view's sub-pixel floor (lit ViewCull.minScreenPx), keeping the view's other cull settings. */
export function viewFloor(camera: Camera, px: number): void {
  const u = camera.userData as any;
  u.viewCull = { ...(u.viewCull ?? {}), minScreenPx: px };
}

export interface ShadowBudgetOptions {
  /** Minimum world-space bounding sphere radius (m) to cast a shadow; skips tiny eye/jewellery/interior pieces. Default 0.06 */
  minRadius?: number;
  /** Maximum casters kept (largest first); default Infinity */
  maxCasters?: number;
  /** Skip meshes with castShadow === false when true (for Three-style lights); SKYWAY uses layer-only casting. Default false */
  requireCastShadow?: boolean;
  /** Optional predicate to exclude specific meshes. */
  exclude?: (m: Mesh) => boolean;
}

/** Enable `shadowLayer` only on meshes meeting the shadow-caster budget (world radius & maxCasters). */
export function applyShadowBudget(root: Node, shadowLayer: number, opts: ShadowBudgetOptions = {}): { total: number; casters: number } {
  root.updateWorldMatrix(true, true);
  const minR = opts.minRadius ?? 0.06, maxC = opts.maxCasters ?? Infinity, reqCast = !!opts.requireCastShadow;
  const cand: { m: AnyMesh; r: number }[] = [];
  let total = 0;
  root.traverse((o) => {
    if (!isMesh(o) || !o.visible || o.layers.mask === 0) return;
    total++;
    o.layers.disable(shadowLayer);
    if ((reqCast && !o.castShadow) || (o.userData as any)?.keelNoShadow || opts.exclude?.(o)) return;
    if (!o.geometry.boundingSphere) o.geometry.computeBoundingSphere();
    const rLocal = o.geometry.boundingSphere?.radius ?? 0;
    const e = o.matrixWorld.elements;
    const sx = Math.hypot(e[0]!, e[1]!, e[2]!), sy = Math.hypot(e[4]!, e[5]!, e[6]!), sz = Math.hypot(e[8]!, e[9]!, e[10]!);
    const r = rLocal * Math.max(sx, sy, sz);
    if (r >= minR) cand.push({ m: o, r });
  });
  cand.sort((a, b) => b.r - a.r);
  const n = Math.min(cand.length, maxC);
  for (let i = 0; i < n; i++) cand[i]!.m.layers.enable(shadowLayer);
  return { total, casters: n };
}

export interface TierNodes { hero?: Node; mid?: Node; far?: Node }

/** Manage live hero/mid/far LOD subtrees from `@keel-engine/optimize` ViewTiers (hysteresis + dwell + fade). */
export function createTierSwitcher(policy: TierPolicy = {}) {
  const tiers = createViewTiers(policy);
  return {
    update(key: string, nodes: TierNodes, px: number, dt: number, camera: CameraClass = "free", role: ObjectRole = "character"): TierState {
      const s = tiers.update(key, px, dt, camera, role);
      const want = s.fading ? s.fading.to : s.tier;
      const showHero = s.tier === "hero" || (!!s.fading && want === "hero");
      const showMid = s.tier === "mid" || (!!s.fading && want === "mid");
      const showFar = s.tier === "far" || (!!s.fading && want === "far");
      if (nodes.hero) nodes.hero.visible = showHero && (nodes.hero !== nodes.mid || showMid);
      if (nodes.mid && nodes.mid !== nodes.hero) nodes.mid.visible = showMid || (!nodes.hero && showHero) || (!nodes.far && showFar);
      if (nodes.far && nodes.far !== nodes.mid) nodes.far.visible = showFar || (!nodes.mid && !nodes.hero);
      return s;
    },
    forget(key: string) { tiers.forget(key); },
    reset() { tiers.reset(); },
  };
}

/** Combine multiple sibling static meshes with the same material/layout (or culled garment stack) into one Mesh. */
export function fuseMeshes(meshes: readonly Mesh[], material: any, root?: Node): Mesh | null {
  if (meshes.length === 0) return null;
  if (root) root.updateWorldMatrix(true, true);
  const invRoot = root ? new Matrix4().copy(root.matrixWorld).invert() : null;
  const flat: FlatGeometry[] = [];
  const rels: Float32Array[] = [];
  for (const m of meshes) {
    const g = m.geometry;
    flat.push({
      attributes: Object.fromEntries(Object.entries((g as any).attributes as Record<string, Attribute>).map(([n, a]) => [n, { array: a.array as ArrayLike<number>, itemSize: a.itemSize, normalized: a.normalized }])),
      index: g.getIndex()?.array as ArrayLike<number> | null ?? null,
      vertexCount: g.getAttribute("position")!.count,
    });
    if (invRoot) rels.push(Float32Array.from(new Matrix4().multiplyMatrices(invRoot, m.matrixWorld).elements));
  }
  const merged = mergeArrays(flat, invRoot ? rels : undefined);
  const g = new Geometry();
  for (const [n, a] of Object.entries(merged.attributes)) g.setAttribute(n, new Attribute(a.array, a.itemSize, a.normalized));
  g.setIndex(new Attribute(merged.index, 1));
  g.computeBoundingSphere(); g.computeBoundingBox();
  return new Mesh(g, material);
}
