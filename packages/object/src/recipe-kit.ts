// Composable Recipe System: reusable familiar shapes + sub-recipes + custom parts + part removal/overrides
// + automatic prototype/instance compilation + searchable agent/builder discovery library.
//
// Bridges @keel-engine/object's Design contract so every recipe naturally separates:
//   - `uses`:   familiar sub-recipes from a RecipeLibrary (placed, role-remapped, attached to sockets,
//               with optional part removals or replacements inside the reused object);
//   - `shapes`: easy reusable primitives (`shapes.line`, `shapes.rect`, `shapes.frame`, `shapes.ring`,
//               `shapes.polyline`, `shapes.grid`, `shapes.attach`) compiled into shared prototypes;
//   - `custom`: bespoke solids, sockets, colliders, rails, and sway unique to this recipe.
//
// `compileRecipe()` flattens composition, applies removals/replacements, deduplicates identical
// canonical shapes into shared `prototypes` + lightweight `instances`, and returns a standard
// KEEL `Design` ready for every renderer/style/physics baker.

import { dcos, dsin } from "@keel-engine/core";
import type { Vec3, Vec3Like } from "@keel-engine/core";
import type { Bounds, FrontSpec } from "@keel-engine/scene";
import { designBounds, hashText, solid, solidBounds } from "./design.ts";
import type { BallSolid, BoxSolid, CapsuleSolid, ConeSolid, CylinderSolid, Design, DesignSolid, SwaySpec, WedgeSolid } from "./design.ts";
import type { ColliderSpec, RestMode, SocketSpec } from "./object.ts";
import { packRecipeDesigns } from "./recipe-archive.ts";
import type { RecipeDesignArchive } from "./recipe-archive.ts";

type Extra = Omit<BoxSolid, "kind" | "role" | "c" | "h" | "yaw">;

export type AttachFace = "top" | "bottom" | "front" | "back" | "left" | "right" | "center";

const v3 = (p: Vec3Like): Vec3 => [p[0], p[1], p[2]];
const round4 = (n: number): number => Math.round(n * 1e4) / 1e4;

function transformPoint(p: Vec3Like, pos: Vec3Like, yaw: number, scale: number): Vec3 {
  const x = p[0] * scale, y = p[1] * scale, z = p[2] * scale;
  if (yaw === 0) return [pos[0] + x, pos[1] + y, pos[2] + z];
  const c = dcos(yaw), s = dsin(yaw);
  return [pos[0] + x * c + z * s, pos[1] + y, pos[2] - x * s + z * c];
}

/** Transform a single DesignSolid by position, yaw, scale, optional role remap, and optional group prefix. */
export function transformSolid(
  s: DesignSolid,
  opts: {
    readonly pos?: Vec3Like | undefined;
    readonly yaw?: number | undefined;
    readonly scale?: number | undefined;
    readonly roles?: Readonly<Record<string, string>> | undefined;
    readonly groupPrefix?: string | undefined;
  } = {},
): DesignSolid {
  const pos = opts.pos ?? [0, 0, 0];
  const yaw = opts.yaw ?? 0;
  const sc = opts.scale ?? 1;
  const role = opts.roles?.[s.role] ?? s.role;
  const group = opts.groupPrefix ? (s.group ? `${opts.groupPrefix}.${s.group}` : opts.groupPrefix) : s.group;
  const base = {
    role,
    ...(s.name !== undefined ? { name: s.name } : {}),
    ...(group !== undefined ? { group } : {}),
    ...(s.collide !== undefined ? { collide: s.collide } : {}),
    ...(s.styles !== undefined ? { styles: s.styles } : {}),
  };

  switch (s.kind) {
    case "box":
      return { ...base, kind: "box", c: transformPoint(s.c, pos, yaw, sc), h: [s.h[0] * sc, s.h[1] * sc, s.h[2] * sc], yaw: (s.yaw ?? 0) + yaw };
    case "wedge":
      return { ...base, kind: "wedge", c: transformPoint(s.c, pos, yaw, sc), h: [s.h[0] * sc, s.h[1] * sc, s.h[2] * sc], yaw: (s.yaw ?? 0) + yaw, ...(s.lo !== undefined ? { lo: s.lo } : {}) };
    case "capsule":
      return { ...base, kind: "capsule", a: transformPoint(s.a, pos, yaw, sc), b: transformPoint(s.b, pos, yaw, sc), r: s.r * sc };
    case "ball":
      return { ...base, kind: "ball", c: transformPoint(s.c, pos, yaw, sc), r: [s.r[0] * sc, s.r[1] * sc, s.r[2] * sc] };
    case "cone":
      return {
        ...base,
        kind: "cone",
        c: transformPoint(s.c, pos, yaw, sc),
        r: s.r * sc,
        h: s.h * sc,
        ...(s.top !== undefined ? { top: s.top * sc } : {}),
        ...(s.sides !== undefined ? { sides: s.sides } : {}),
        ...(s.steps !== undefined ? { steps: s.steps } : {}),
      };
    case "cylinder":
      return {
        ...base,
        kind: "cylinder",
        c: transformPoint(s.c, pos, yaw, sc),
        r: s.r * sc,
        h: s.h * sc,
        ...(s.sides !== undefined ? { sides: s.sides } : {}),
      };
  }
}

/** Bounds of a list of solids in local space. */
export function solidsBounds(solids: readonly DesignSolid[]): Bounds {
  if (solids.length === 0) return [0, 0, 0, 0, 0, 0];
  let x0 = Infinity, y0 = Infinity, z0 = Infinity, x1 = -Infinity, y1 = -Infinity, z1 = -Infinity;
  for (const s of solids) {
    const b = solidBounds(s);
    if (b[0] < x0) x0 = b[0]; if (b[1] < y0) y0 = b[1]; if (b[2] < z0) z0 = b[2];
    if (b[3] > x1) x1 = b[3]; if (b[4] > y1) y1 = b[4]; if (b[5] > z1) z1 = b[5];
  }
  return [x0, y0, z0, x1, y1, z1];
}

// ---------------------------------------------------------------- reusable easy shape builders

/**
 * Easy high-level reusable shape helpers built directly on KEEL's DesignSolid primitives:
 * lines, rectangles, hollow frames, rings, polylines, grids, and face/socket attachment.
 */
export const shapes = {
  ...solid,

  /** A 3D line segment / strut / trim / rail from `a` to `b` with thickness radius `r`. */
  line(role: string, a: Vec3Like, b: Vec3Like, r = 0.02, extra: Extra = {}): CapsuleSolid {
    return solid.capsule(role, a, b, r, extra);
  },

  /** A flat rectangle / panel / sign / plate centered at `center` (`width` along X, `height` along Y, `depth` along Z). */
  rect(role: string, center: Vec3Like, width: number, height: number, depth = 0.04, yaw = 0, extra: Extra = {}): BoxSolid {
    return solid.box(role, center, [width * 0.5, height * 0.5, depth * 0.5], yaw, extra);
  },

  /** A hollow rectangular frame (window, door trim, monitor bezel, neon border) made of 4 reusable bars. */
  frame(role: string, center: Vec3Like, width: number, height: number, border = 0.06, depth = 0.06, yaw = 0, extra: Extra = {}): BoxSolid[] {
    const hw = width * 0.5, hh = height * 0.5, b2 = border * 0.5, hd = depth * 0.5;
    const innerH = Math.max(0.001, height - border * 2);
    const local: BoxSolid[] = [
      solid.box(role, [0, hh - b2, 0], [hw, b2, hd], 0, { ...extra, name: extra.name ? `${extra.name}.top` : undefined }),
      solid.box(role, [0, -hh + b2, 0], [hw, b2, hd], 0, { ...extra, name: extra.name ? `${extra.name}.bottom` : undefined }),
      solid.box(role, [-hw + b2, 0, 0], [b2, innerH * 0.5, hd], 0, { ...extra, name: extra.name ? `${extra.name}.left` : undefined }),
      solid.box(role, [hw - b2, 0, 0], [b2, innerH * 0.5, hd], 0, { ...extra, name: extra.name ? `${extra.name}.right` : undefined }),
    ];
    return local.map((part) => transformSolid(part, { pos: center, yaw }) as BoxSolid);
  },

  /** A connected polyline / pipe / neon outline of `pts` with radius `r`. */
  polyline(role: string, pts: readonly Vec3Like[], r = 0.02, extra: Extra = {}): CapsuleSolid[] {
    const out: CapsuleSolid[] = [];
    for (let i = 0; i + 1 < pts.length; i++) {
      out.push(solid.capsule(role, pts[i]!, pts[i + 1]!, r, extra));
    }
    return out;
  },

  /** A circular ring / halo / collar in the XZ plane made of `segments` reusable line segments. */
  ring(role: string, center: Vec3Like, radius: number, thickness = 0.03, segments = 12, extra: Extra = {}): CapsuleSolid[] {
    const n = Math.max(3, Math.round(segments));
    const out: CapsuleSolid[] = [];
    const step = (Math.PI * 2) / n;
    for (let i = 0; i < n; i++) {
      const a0 = i * step, a1 = (i + 1) * step;
      const p0: Vec3 = [center[0] + Math.cos(a0) * radius, center[1], center[2] + Math.sin(a0) * radius];
      const p1: Vec3 = [center[0] + Math.cos(a1) * radius, center[1], center[2] + Math.sin(a1) * radius];
      out.push(solid.capsule(role, p0, p1, thickness, extra));
    }
    return out;
  },

  /** Repeat a shape builder across a regular 2D grid (cols × rows in X/Z). */
  grid<T extends DesignSolid | readonly DesignSolid[]>(
    origin: Vec3Like,
    cols: number,
    rows: number,
    dx: number,
    dz: number,
    make: (pos: Vec3, col: number, row: number) => T,
  ): DesignSolid[] {
    const out: DesignSolid[] = [];
    const ox = origin[0] - ((cols - 1) * dx) * 0.5;
    const oz = origin[2] - ((rows - 1) * dz) * 0.5;
    for (let r = 0; r < rows; r++) {
      for (let c = 0; c < cols; c++) {
        const res = make([ox + c * dx, origin[1], oz + r * dz], c, r);
        if (Array.isArray(res)) out.push(...res);
        else out.push(res as DesignSolid);
      }
    }
    return out;
  },

  /**
   * Attach one or more solids onto a target solid's bounding-box face (or explicit Bounds)
   * with optional `gap`, keeping reusable shapes cleanly docked onto custom geometry.
   */
  attach(
    parts: DesignSolid | readonly DesignSolid[],
    target: DesignSolid | readonly DesignSolid[] | Bounds,
    face: AttachFace = "top",
    gap = 0,
  ): DesignSolid[] {
    const list = Array.isArray(parts) ? parts : [parts];
    if (list.length === 0) return [];
    const isBounds = (t: DesignSolid | readonly DesignSolid[] | Bounds): t is Bounds =>
      Array.isArray(t) && typeof t[0] === "number";
    const tb: Bounds = isBounds(target)
      ? target
      : solidsBounds(Array.isArray(target) ? (target as readonly DesignSolid[]) : [target as DesignSolid]);
    const pb = solidsBounds(list);
    const tcx = (tb[0] + tb[3]) * 0.5, tcy = (tb[1] + tb[4]) * 0.5, tcz = (tb[2] + tb[5]) * 0.5;
    const pcx = (pb[0] + pb[3]) * 0.5, pcy = (pb[1] + pb[4]) * 0.5, pcz = (pb[2] + pb[5]) * 0.5;
    let dx = tcx - pcx, dy = tcy - pcy, dz = tcz - pcz;
    if (face === "top") dy = tb[4] + gap - pb[1];
    else if (face === "bottom") dy = tb[1] - gap - pb[4];
    else if (face === "front") dz = tb[5] + gap - pb[2];
    else if (face === "back") dz = tb[2] - gap - pb[5];
    else if (face === "right") dx = tb[3] + gap - pb[0];
    else if (face === "left") dx = tb[0] - gap - pb[3];
    return list.map((s) => transformSolid(s, { pos: [dx, dy, dz] }));
  },
};

// ---------------------------------------------------------------- part removal, overrides & composition

export interface PartFilter {
  /** Remove solids whose `name` matches any listed name. */
  readonly names?: readonly string[] | undefined;
  /** Remove solids whose `group` matches (or starts with `<group>.`). */
  readonly groups?: readonly string[] | undefined;
  /** Remove solids whose look `role` matches any listed role. */
  readonly roles?: readonly string[] | undefined;
  /** Custom predicate returning true for parts to remove. */
  readonly where?: ((solid: DesignSolid, index: number) => boolean) | undefined;
}

function matchesFilter(s: DesignSolid, index: number, f: PartFilter): boolean {
  if (f.names && s.name !== undefined && f.names.includes(s.name)) return true;
  if (f.groups && s.group !== undefined && f.groups.some((g) => s.group === g || s.group!.startsWith(`${g}.`))) return true;
  if (f.roles && f.roles.includes(s.role)) return true;
  if (f.where && f.where(s, index)) return true;
  return false;
}

/** Strip matching parts out of any list of solids (returns kept solids + count removed). */
export function stripSolids(solids: readonly DesignSolid[], filter: PartFilter): { readonly kept: DesignSolid[]; readonly removed: number } {
  const kept: DesignSolid[] = [];
  let removed = 0;
  for (let i = 0; i < solids.length; i++) {
    const s = solids[i]!;
    if (matchesFilter(s, i, filter)) removed++;
    else kept.push(s);
  }
  return { kept, removed };
}

export interface SubRecipeUse {
  /** Recipe id in a RecipeLibrary, or an inline ComposableRecipe. */
  readonly recipe: string | ComposableRecipe;
  readonly pos?: Vec3Like | undefined;
  readonly yaw?: number | undefined;
  readonly scale?: number | undefined;
  /** Optional socket name on the parent recipe's sockets or prior solids to snap onto. */
  readonly attachTo?: string | undefined;
  /** Optional look-role remap (e.g. `{ wood: "chrome", glass: "neon" }`). */
  readonly roles?: Readonly<Record<string, string>> | undefined;
  /** Group namespace for all solids pulled from this familiar object (enables easy targeted removal). */
  readonly asGroup?: string | undefined;
  /** Strip unwanted sub-parts inside this reused object before attaching it. */
  readonly remove?: PartFilter | undefined;
}

export interface ComposableRecipe {
  readonly id: string;
  readonly title?: string | undefined;
  readonly tags?: readonly string[] | undefined;
  /** Familiar reusable sub-recipes composed into this object. */
  readonly uses?: readonly SubRecipeUse[] | undefined;
  /** Reusable standard shapes (lines, rects, frames, rings, boxes, cylinders, etc.). */
  readonly shapes?: readonly DesignSolid[] | undefined;
  /** Custom bespoke parts unique to this recipe. */
  readonly custom?: readonly DesignSolid[] | undefined;
  /** Parts to remove after composition (from any reused sub-recipe or shape). */
  readonly remove?: PartFilter | undefined;
  /** Named parts to swap in-place (`partName -> replacement solid(s)`). */
  readonly replace?: Readonly<Record<string, DesignSolid | readonly DesignSolid[]>> | undefined;
  readonly sockets?: Readonly<Record<string, SocketSpec>> | undefined;
  readonly colliders?: readonly ColliderSpec[] | undefined;
  readonly rails?: readonly (readonly Vec3Like[])[] | undefined;
  readonly front?: FrontSpec;
  readonly show?: FrontSpec;
  readonly rest?: RestMode | undefined;
  readonly sway?: SwaySpec | null | undefined;
  readonly meta?: Readonly<Record<string, unknown>> | undefined;
}

/** Canonical shape key (ignoring world translation & yaw) so identical shapes share one prototype. */
export function canonicalShapeKey(s: DesignSolid): { readonly key: string; readonly proto: DesignSolid; readonly pos: Vec3; readonly yaw: number } {
  switch (s.kind) {
    case "box": {
      const h: Vec3 = [round4(s.h[0]), round4(s.h[1]), round4(s.h[2])];
      return {
        key: `box:${s.role}:${h[0]}:${h[1]}:${h[2]}`,
        proto: { kind: "box", role: s.role, c: [0, 0, 0], h, yaw: 0 },
        pos: v3(s.c),
        yaw: s.yaw ?? 0,
      };
    }
    case "wedge": {
      const h: Vec3 = [round4(s.h[0]), round4(s.h[1]), round4(s.h[2])];
      const lo = round4(s.lo ?? 0);
      return {
        key: `wedge:${s.role}:${h[0]}:${h[1]}:${h[2]}:${lo}`,
        proto: { kind: "wedge", role: s.role, c: [0, 0, 0], h, yaw: 0, lo },
        pos: v3(s.c),
        yaw: s.yaw ?? 0,
      };
    }
    case "ball": {
      const r: Vec3 = [round4(s.r[0]), round4(s.r[1]), round4(s.r[2])];
      return {
        key: `ball:${s.role}:${r[0]}:${r[1]}:${r[2]}`,
        proto: { kind: "ball", role: s.role, c: [0, 0, 0], r },
        pos: v3(s.c),
        yaw: 0,
      };
    }
    case "cylinder": {
      const r = round4(s.r), h = round4(s.h), sides = s.sides ?? 8;
      return {
        key: `cyl:${s.role}:${r}:${h}:${sides}`,
        proto: { kind: "cylinder", role: s.role, c: [0, 0, 0], r, h, sides },
        pos: v3(s.c),
        yaw: 0,
      };
    }
    case "cone": {
      const r = round4(s.r), h = round4(s.h), top = round4(s.top ?? 0), sides = s.sides ?? "star";
      return {
        key: `cone:${s.role}:${r}:${h}:${top}:${sides}`,
        proto: { kind: "cone", role: s.role, c: [0, 0, 0], r, h, top, sides },
        pos: v3(s.c),
        yaw: 0,
      };
    }
    case "capsule": {
      const dx = s.b[0] - s.a[0], dy = s.b[1] - s.a[1], dz = s.b[2] - s.a[2];
      const len = round4(Math.hypot(dx, dy, dz));
      const r = round4(s.r);
      const mid: Vec3 = [(s.a[0] + s.b[0]) * 0.5, (s.a[1] + s.b[1]) * 0.5, (s.a[2] + s.b[2]) * 0.5];
      const yaw = Math.atan2(dx, dz);
      // Key by length, vertical delta, and radius so horizontal/vertical struts & frame edges pool cleanly
      return {
        key: `cap:${s.role}:${len}:${round4(Math.abs(dy))}:${r}`,
        proto: { kind: "capsule", role: s.role, a: [0, -dy * 0.5, -Math.hypot(dx, dz) * 0.5], b: [0, dy * 0.5, Math.hypot(dx, dz) * 0.5], r },
        pos: mid,
        yaw,
      };
    }
  }
}

export interface CompiledPrototype {
  readonly key: string;
  readonly proto: DesignSolid;
  readonly count: number;
}

export interface CompiledInstance {
  readonly prototypeKey: string;
  readonly pos: Vec3;
  readonly yaw: number;
  readonly name?: string | undefined;
  readonly group?: string | undefined;
}

export interface CompiledRecipe {
  readonly id: string;
  /** Standard KEEL Design ready for defineStyledObject, bakeForRenderer, bakeForPhysics, or voxelStyle. */
  readonly design: Design;
  /** Deduplicated shared shape prototypes (instanced wherever count >= 2). */
  readonly prototypes: readonly CompiledPrototype[];
  /** Lightweight instance placements referencing `prototypes`. */
  readonly instances: readonly CompiledInstance[];
  /** Solids that only appeared once (unique custom pieces). */
  readonly uniqueSolids: readonly DesignSolid[];
  readonly bounds: Bounds;
  readonly signature: string;
  readonly stats: {
    readonly totalSolids: number;
    readonly uniquePrototypes: number;
    readonly sharedInstances: number;
    readonly removedParts: number;
    readonly reusedSubRecipes: number;
  };
}

export function defineComposableRecipe(spec: ComposableRecipe): ComposableRecipe {
  return spec;
}

/**
 * Compile a ComposableRecipe into a flattened KEEL `Design` plus deduplicated shared prototypes
 * and instances, applying all sub-recipe compositions, role remaps, socket attachments, removals,
 * and part replacements.
 */
export function compileRecipe(recipe: ComposableRecipe, library?: Pick<RecipeLibrary, "get">): CompiledRecipe {
  const visiting = new Set<string>();

  const flatten = (rec: ComposableRecipe): {
    solids: DesignSolid[];
    sockets: Record<string, SocketSpec>;
    colliders: ColliderSpec[];
    rails: (readonly Vec3Like[])[];
    removed: number;
    reused: number;
  } => {
    if (visiting.has(rec.id)) throw new Error(`recipe cycle detected at "${rec.id}"`);
    visiting.add(rec.id);

    const solids: DesignSolid[] = [];
    const sockets: Record<string, SocketSpec> = { ...(rec.sockets ?? {}) };
    const colliders: ColliderSpec[] = [...(rec.colliders ?? [])];
    const rails: (readonly Vec3Like[])[] = [...(rec.rails ?? [])];
    let removed = 0;
    let reused = 0;

    // 1. Pull in familiar sub-recipes first
    for (const u of rec.uses ?? []) {
      const sub = typeof u.recipe === "string" ? library?.get(u.recipe) : u.recipe;
      if (!sub) throw new Error(`recipe "${rec.id}": unknown sub-recipe "${String(u.recipe)}"`);
      reused++;
      const flat = flatten(sub);
      reused += flat.reused;
      removed += flat.removed;

      let subSolids = flat.solids;
      if (u.remove) {
        const res = stripSolids(subSolids, u.remove);
        subSolids = res.kept;
        removed += res.removed;
      }

      let pos: Vec3Like = u.pos ?? [0, 0, 0];
      if (u.attachTo && sockets[u.attachTo]) {
        const sp = sockets[u.attachTo]!.pos;
        pos = [sp[0] + pos[0], sp[1] + pos[1], sp[2] + pos[2]];
      }
      const yaw = u.yaw ?? 0;
      const scale = u.scale ?? 1;

      for (const s of subSolids) {
        solids.push(transformSolid(s, { pos, yaw, scale, roles: u.roles, groupPrefix: u.asGroup }));
      }
      // Forward sub-recipe sockets prefixed by asGroup (if set) when not shadowed
      for (const [sn, sv] of Object.entries(flat.sockets)) {
        const key = u.asGroup ? `${u.asGroup}.${sn}` : sn;
        if (!(key in sockets)) {
          sockets[key] = { ...sv, pos: transformPoint(sv.pos, pos, yaw, scale) };
        }
      }
    }

    // 2. Reusable standard shapes & bespoke custom parts
    if (rec.shapes) solids.push(...rec.shapes);
    if (rec.custom) solids.push(...rec.custom);

    // 3. Apply recipe-level removals
    let working = solids;
    if (rec.remove) {
      const res = stripSolids(working, rec.remove);
      working = res.kept;
      removed += res.removed;
    }

    // 4. Apply named part replacements
    if (rec.replace) {
      const next: DesignSolid[] = [];
      for (const s of working) {
        if (s.name !== undefined && Object.hasOwn(rec.replace, s.name)) {
          const rep = rec.replace[s.name]!;
          if (Array.isArray(rep)) next.push(...rep);
          else next.push(rep as DesignSolid);
        } else {
          next.push(s);
        }
      }
      working = next;
    }

    visiting.delete(rec.id);
    return { solids: working, sockets, colliders, rails, removed, reused };
  };

  const flat = flatten(recipe);
  const design: Design = {
    solids: flat.solids,
    ...(Object.keys(flat.sockets).length > 0 ? { sockets: flat.sockets } : {}),
    ...(flat.colliders.length > 0 ? { colliders: flat.colliders } : {}),
    ...(flat.rails.length > 0 ? { rails: flat.rails } : {}),
    ...(recipe.tags ? { tags: recipe.tags } : {}),
    ...(recipe.front !== undefined ? { front: recipe.front } : {}),
    ...(recipe.show !== undefined ? { show: recipe.show } : {}),
    ...(recipe.rest !== undefined ? { rest: recipe.rest } : {}),
    ...(recipe.sway !== undefined ? { sway: recipe.sway } : {}),
    ...(recipe.meta !== undefined ? { meta: recipe.meta } : {}),
  };

  // Deduplicate canonical shapes into prototypes + instances
  const protoMap = new Map<string, { proto: DesignSolid; count: number }>();
  const instances: CompiledInstance[] = [];
  for (const s of flat.solids) {
    const c = canonicalShapeKey(s);
    const prev = protoMap.get(c.key);
    if (prev) prev.count++;
    else protoMap.set(c.key, { proto: c.proto, count: 1 });
    instances.push({
      prototypeKey: c.key,
      pos: c.pos,
      yaw: c.yaw,
      ...(s.name !== undefined ? { name: s.name } : {}),
      ...(s.group !== undefined ? { group: s.group } : {}),
    });
  }

  const prototypes: CompiledPrototype[] = [];
  let sharedInstances = 0;
  for (const [key, entry] of protoMap) {
    prototypes.push({ key, proto: entry.proto, count: entry.count });
    if (entry.count >= 2) sharedInstances += entry.count;
  }
  const uniqueSolids = flat.solids.filter((s) => protoMap.get(canonicalShapeKey(s).key)!.count === 1);
  const bounds = designBounds(design.solids);
  const signature = hashText(prototypes.map((p) => `${p.key}*${p.count}`).sort().join("|"));

  return {
    id: recipe.id,
    design,
    prototypes,
    instances,
    uniqueSolids,
    bounds,
    signature,
    stats: {
      totalSolids: flat.solids.length,
      uniquePrototypes: prototypes.length,
      sharedInstances,
      removedParts: flat.removed,
      reusedSubRecipes: flat.reused,
    },
  };
}

// ---------------------------------------------------------------- agent & builder discovery library

export interface RecipeIndexEntry {
  readonly id: string;
  readonly title: string;
  readonly tags: readonly string[];
  readonly roles: readonly string[];
  readonly sockets: readonly string[];
  readonly partNames: readonly string[];
  readonly groups: readonly string[];
  readonly bounds: Bounds;
  readonly size: Vec3;
  readonly prototypeKeys: readonly string[];
  readonly totalSolids: number;
  readonly signature: string;
}

export interface RecipeSearchQuery {
  /** Free-text match against id, title, tags, part names, or groups. */
  readonly query?: string | undefined;
  readonly tags?: readonly string[] | undefined;
  readonly hasSocket?: string | undefined;
  readonly hasRole?: string | undefined;
  readonly hasPart?: string | undefined;
  readonly maxSize?: Vec3Like | undefined;
  /** Find familiar recipes sharing canonical shape prototypes with this recipe/design. */
  readonly similarTo?: ComposableRecipe | CompiledRecipe | undefined;
}

export interface CommonPartReport {
  readonly key: string;
  readonly proto: DesignSolid;
  readonly totalUses: number;
  readonly recipes: readonly string[];
}

export interface RecipeLibrary {
  register(recipe: ComposableRecipe): CompiledRecipe;
  get(id: string): ComposableRecipe | undefined;
  compile(id: string): CompiledRecipe;
  /** Search registered recipes by text, tags, sockets, roles, part names, size, or shape similarity. */
  find(query?: RecipeSearchQuery): readonly RecipeIndexEntry[];
  /** Mine recurring canonical shapes across recipes so agents/builders can pool and reuse them. */
  extractCommonParts(minUses?: number): readonly CommonPartReport[];
  /** Compact structured manifest for agents building or testing recipes. */
  manifest(): readonly RecipeIndexEntry[];
  /** Save compiled standard designs using the smallest measured archive. */
  archiveDesigns(byteCost?: (serialized: string) => number): RecipeDesignArchive;
}

export function createRecipeLibrary(): RecipeLibrary {
  const recipes = new Map<string, ComposableRecipe>();
  const compiled = new Map<string, CompiledRecipe>();
  const indexed = new Map<string, RecipeIndexEntry>();

  const buildEntry = (rec: ComposableRecipe, comp: CompiledRecipe): RecipeIndexEntry => {
    const roles = new Set<string>();
    const partNames = new Set<string>();
    const groups = new Set<string>();
    for (const s of comp.design.solids) {
      roles.add(s.role);
      if (s.name) partNames.add(s.name);
      if (s.group) groups.add(s.group);
    }
    const b = comp.bounds;
    return {
      id: rec.id,
      title: rec.title ?? rec.id,
      tags: rec.tags ? [...rec.tags] : [],
      roles: [...roles].sort(),
      sockets: Object.keys(comp.design.sockets ?? {}).sort(),
      partNames: [...partNames].sort(),
      groups: [...groups].sort(),
      bounds: b,
      size: [round4(b[3] - b[0]), round4(b[4] - b[1]), round4(b[5] - b[2])],
      prototypeKeys: comp.prototypes.map((p) => p.key).sort(),
      totalSolids: comp.stats.totalSolids,
      signature: comp.signature,
    };
  };

  const lib: RecipeLibrary = {
    register(recipe: ComposableRecipe): CompiledRecipe {
      recipes.set(recipe.id, recipe);
      const comp = compileRecipe(recipe, lib);
      compiled.set(recipe.id, comp);
      indexed.set(recipe.id, buildEntry(recipe, comp));
      return comp;
    },
    get(id: string): ComposableRecipe | undefined {
      return recipes.get(id);
    },
    compile(id: string): CompiledRecipe {
      const hit = compiled.get(id);
      if (hit) return hit;
      const rec = recipes.get(id);
      if (!rec) throw new Error(`RecipeLibrary: unknown recipe "${id}"`);
      const comp = compileRecipe(rec, lib);
      compiled.set(id, comp);
      indexed.set(id, buildEntry(rec, comp));
      return comp;
    },
    find(q: RecipeSearchQuery = {}): readonly RecipeIndexEntry[] {
      const needle = q.query?.trim().toLowerCase();
      const simKeys = q.similarTo
        ? new Set(("prototypes" in q.similarTo ? q.similarTo : compileRecipe(q.similarTo, lib)).prototypes.map((p) => p.key))
        : null;
      const scored: { entry: RecipeIndexEntry; score: number }[] = [];
      for (const e of indexed.values()) {
        if (q.tags && !q.tags.every((t) => e.tags.includes(t))) continue;
        if (q.hasSocket && !e.sockets.includes(q.hasSocket)) continue;
        if (q.hasRole && !e.roles.includes(q.hasRole)) continue;
        if (q.hasPart && !e.partNames.includes(q.hasPart)) continue;
        if (q.maxSize && (e.size[0] > q.maxSize[0] || e.size[1] > q.maxSize[1] || e.size[2] > q.maxSize[2])) continue;
        if (needle) {
          const hay = [e.id, e.title, ...e.tags, ...e.partNames, ...e.groups, ...e.roles, ...e.sockets].join(" ").toLowerCase();
          if (!hay.includes(needle)) continue;
        }
        let score = 0;
        if (simKeys) {
          let overlap = 0;
          for (const k of e.prototypeKeys) if (simKeys.has(k)) overlap++;
          if (overlap === 0) continue;
          score = overlap / Math.max(1, Math.min(simKeys.size, e.prototypeKeys.length));
        }
        scored.push({ entry: e, score });
      }
      scored.sort((a, b) => b.score - a.score || a.entry.id.localeCompare(b.entry.id));
      return scored.map((x) => x.entry);
    },
    extractCommonParts(minUses = 2): readonly CommonPartReport[] {
      const map = new Map<string, { proto: DesignSolid; totalUses: number; recipes: Set<string> }>();
      for (const [id, comp] of compiled) {
        for (const p of comp.prototypes) {
          let row = map.get(p.key);
          if (!row) map.set(p.key, row = { proto: p.proto, totalUses: 0, recipes: new Set() });
          row.totalUses += p.count;
          row.recipes.add(id);
        }
      }
      const out: CommonPartReport[] = [];
      for (const [key, r] of map) {
        if (r.totalUses >= minUses) out.push({ key, proto: r.proto, totalUses: r.totalUses, recipes: [...r.recipes].sort() });
      }
      out.sort((a, b) => b.totalUses - a.totalUses || a.key.localeCompare(b.key));
      return out;
    },
    manifest(): readonly RecipeIndexEntry[] {
      return [...indexed.values()].sort((a, b) => a.id.localeCompare(b.id));
    },
    archiveDesigns(byteCost?: (serialized: string) => number): RecipeDesignArchive {
      return packRecipeDesigns(compiled.values(), byteCost);
    },
  };

  return lib;
}
