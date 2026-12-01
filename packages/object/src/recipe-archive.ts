import type { Vec3Like } from "@keel-engine/core";
import type { Design, DesignSolid } from "./design.ts";
import type { CompiledRecipe } from "./recipe-kit.ts";

type RecipeDesign = Pick<CompiledRecipe, "id" | "design">;
type TemplateOf<S> = S extends DesignSolid ? Omit<S, "a" | "b" | "c" | "name" | "group"> : never;
type Template = TemplateOf<DesignSolid>;
type Labels = readonly [name: number, group?: number];
type Center = readonly [template: number, center: Vec3Like, labels?: Labels];
type Endpoints = readonly [template: number, start: Vec3Like, end: Vec3Like, labels?: Labels];
type Placement = Center | Endpoints;
type RecipeMetadata = Omit<Design, "solids">;

/** JSON-compatible recipe designs with shared solid templates and ordered placements. */
export interface RecipeDesignArchiveV1 {
  readonly version: 1;
  readonly templates: readonly Template[];
  readonly strings: readonly string[];
  readonly designs: readonly (readonly [id: string, metadata: RecipeMetadata, parts: readonly (DesignSolid | Placement)[]])[];
}

type GeometryOf<S> = S extends Template ? Omit<S, "role" | "collide" | "styles" | "yaw"> : never;
type Geometry = GeometryOf<Template>;
type Finish = Pick<DesignSolid, "role" | "name" | "group" | "collide" | "styles">;
type ShapePlacement = readonly [shape: number, finish: number, start: Vec3Like, endOrYaw?: Vec3Like | number];

/** Independent geometry and finish tables, with references to ordered solid lists. */
export interface RecipeDesignArchiveV2 {
  readonly version: 2;
  readonly templates: readonly Geometry[];
  readonly finishes: readonly Finish[];
  readonly layouts: readonly (readonly ShapePlacement[])[];
  readonly designs: readonly (readonly [id: string, metadata: RecipeMetadata, layout: number])[];
}

export type RecipeDesignArchive = RecipeDesignArchiveV1 | RecipeDesignArchiveV2;

function templateOf(solid: DesignSolid): Template {
  if (solid.kind === "capsule") {
    const { a, b, name, group, ...template } = solid;
    return template;
  }
  const { c, name, group, ...template } = solid;
  return template;
}

function placementOf(template: number, solid: DesignSolid, textIndex: (text: string) => number): Placement {
  const name = solid.name === undefined ? -1 : textIndex(solid.name);
  const labels: Labels | undefined = solid.group !== undefined ? [name, textIndex(solid.group)] : name >= 0 ? [name] : undefined;
  if (solid.kind === "capsule") return labels ? [template, solid.a, solid.b, labels] : [template, solid.a, solid.b];
  return labels ? [template, solid.c, labels] : [template, solid.c];
}

function packSolidTemplates(recipes: readonly RecipeDesign[]): RecipeDesignArchiveV1 {
  const shared = new Map<string, { template: Template; uses: number; index?: number }>();
  const staged = Array.from(recipes, ({ id, design }) => {
    const { solids, ...metadata } = design;
    const parts = solids.map((solid) => {
      const template = templateOf(solid);
      const key = JSON.stringify(template);
      let entry = shared.get(key);
      if (!entry) shared.set(key, entry = { template, uses: 0 });
      entry.uses++;
      return { solid, entry };
    });
    return { id, metadata, parts };
  });
  const templates: Template[] = [];
  const strings: string[] = [];
  const textIndices = new Map<string, number>();
  const textIndex = (text: string): number => {
    const index = textIndices.get(text);
    if (index !== undefined) return index;
    textIndices.set(text, strings.length);
    return strings.push(text) - 1;
  };
  const designs: RecipeDesignArchiveV1["designs"] = staged.map(({ id, metadata, parts }) => [id, metadata, parts.map(({ solid, entry }) => {
    if (entry.uses === 1) return solid;
    if (entry.index === undefined) {
      entry.index = templates.length;
      templates.push(entry.template);
    }
    return placementOf(entry.index, solid, textIndex);
  })]);
  return { version: 1, templates, strings, designs };
}

function intern<T>(values: T[]) {
  const indices = new Map<string, number>();
  return (value: T, key = JSON.stringify(value)): number => {
    const existing = indices.get(key);
    if (existing !== undefined) return existing;
    const index = values.push(value) - 1;
    indices.set(key, index);
    return index;
  };
}

function packSharedLayouts(recipes: readonly RecipeDesign[]): RecipeDesignArchiveV2 {
  const templates: Geometry[] = [], finishes: Finish[] = [], layouts: ShapePlacement[][] = [];
  const internGeometry = intern(templates), finishIndex = intern(finishes), layoutIndex = intern(layouts);
  const geometryIndex = (geometry: Geometry) => internGeometry(
    geometry, JSON.stringify(Object.entries(geometry).sort(([a], [b]) => a < b ? -1 : a > b ? 1 : 0)),
  );
  const designs: RecipeDesignArchiveV2["designs"] = recipes.map(({ id, design: { solids, ...metadata } }) => {
    const placements = solids.map((solid): ShapePlacement => {
      const { role, name, group, collide, styles, a, b, c, yaw, ...geometry } = solid as DesignSolid & {
        readonly a?: Vec3Like; readonly b?: Vec3Like; readonly c?: Vec3Like; readonly yaw?: number;
      };
      const finish = finishIndex({
        role,
        ...(name === undefined ? {} : { name }),
        ...(group === undefined ? {} : { group }),
        ...(collide === undefined ? {} : { collide }),
        ...(styles === undefined ? {} : { styles }),
      });
      const shape = geometryIndex(geometry);
      if (solid.kind === "capsule") return [shape, finish, solid.a, solid.b];
      return yaw === undefined ? [shape, finish, solid.c] : [shape, finish, solid.c, yaw];
    });
    return [id, metadata, layoutIndex(placements)];
  });
  return { version: 2, templates, finishes, layouts, designs };
}

/** Choose the smallest build representation. A build can supply its delivery compressor's
 * byte cost. Exact coordinates, paint order, metadata and authored recipes are preserved. */
export function packRecipeDesigns(
  recipes: Iterable<RecipeDesign>,
  byteCost: (serialized: string) => number = (serialized) => new TextEncoder().encode(serialized).length,
): RecipeDesignArchive {
  const designs = Array.from(recipes);
  const templates = packSolidTemplates(designs);
  const layouts = packSharedLayouts(designs);
  return byteCost(JSON.stringify(layouts)) < byteCost(JSON.stringify(templates)) ? layouts : templates;
}

function unpackSharedLayouts(archive: RecipeDesignArchiveV2): RecipeDesign[] {
  return archive.designs.map(([id, metadata, layout]) => {
    const placements = archive.layouts[layout];
    if (!placements) throw new Error(`Missing solid layout ${layout} in recipe ${id}`);
    const solids = placements.map(([shape, style, start, endOrYaw]): DesignSolid => {
      const geometry = archive.templates[shape], finish = archive.finishes[style];
      if (!geometry || !finish) throw new Error(`Missing shape or finish in recipe ${id}`);
      if (geometry.kind === "capsule") {
        if (endOrYaw === undefined || typeof endOrYaw === "number") throw new Error(`Missing capsule endpoint in recipe ${id}`);
        return { ...geometry, ...finish, a: start, b: endOrYaw };
      }
      if (endOrYaw !== undefined && typeof endOrYaw !== "number") throw new Error(`Invalid yaw in recipe ${id}`);
      return { ...geometry, ...finish, c: start, ...(endOrYaw === undefined ? {} : { yaw: endOrYaw }) };
    });
    return { id, design: { ...metadata, solids } };
  });
}

const isPlacement = (part: DesignSolid | Placement): part is Placement => Array.isArray(part);
function labelsOf(labels: Labels | undefined, strings: readonly string[]): Pick<DesignSolid, "name" | "group"> {
  if (!labels) return {};
  const [name, group] = labels;
  const read = (index: number): string => {
    const text = strings[index];
    if (typeof text !== "string") throw new Error(`Missing recipe label ${index}`);
    return text;
  };
  return { ...(name !== -1 ? { name: read(name) } : {}), ...(group !== undefined ? { group: read(group) } : {}) };
}

/** Rebuild standard KEEL designs, leaving shared template geometry in its original precision. */
export function unpackRecipeDesigns(archive: RecipeDesignArchive): RecipeDesign[] {
  if (archive.version === 2) return unpackSharedLayouts(archive);
  if (archive.version !== 1) throw new Error("Unsupported recipe design archive version");
  return archive.designs.map(([id, metadata, parts]) => ({
    id,
    design: { ...metadata, solids: parts.map((part): DesignSolid => {
      if (!isPlacement(part)) return part;
      const template = archive.templates[part[0]];
      if (!template) throw new Error(`Missing solid template ${part[0]} in recipe ${id}`);
      if (template.kind === "capsule") {
        const [, a, b, labels] = part as Endpoints;
        return { ...template, a, b, ...labelsOf(labels, archive.strings) };
      }
      const [, c, labels] = part as Center;
      return { ...template, c, ...labelsOf(labels, archive.strings) };
    }) },
  }));
}
