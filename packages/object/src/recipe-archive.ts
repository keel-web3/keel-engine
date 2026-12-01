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
export interface RecipeDesignArchive {
  readonly version: 1;
  readonly templates: readonly Template[];
  readonly strings: readonly string[];
  readonly designs: readonly (readonly [id: string, metadata: RecipeMetadata, parts: readonly (DesignSolid | Placement)[]])[];
}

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

/** Pack compiled designs for storage. Coordinates, dimensions, paint order and metadata
 * keep the precision of the original JSON. The approximate render prototype keys aren't used. */
export function packRecipeDesigns(recipes: Iterable<RecipeDesign>): RecipeDesignArchive {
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
  const designs: RecipeDesignArchive["designs"] = staged.map(({ id, metadata, parts }) => [id, metadata, parts.map(({ solid, entry }) => {
    if (entry.uses === 1) return solid;
    if (entry.index === undefined) {
      entry.index = templates.length;
      templates.push(entry.template);
    }
    return placementOf(entry.index, solid, textIndex);
  })]);
  return { version: 1, templates, strings, designs };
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
