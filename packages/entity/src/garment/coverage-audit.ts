import { facingShellOffset, shellFromMesh } from "../contact-layers.ts";

type Point = [number, number, number];
export type CoverageIssue = "missing-fabric" | "body-outside-fabric" | "insufficient-clearance";

export interface CoverageRecipe {
  readonly id: string;
  /** Meters to exclude around a deliberate opening or binding. */
  readonly edgeInset: number;
  readonly minClearance: number;
  readonly search: number;
}

export interface CoverageAuditInput {
  /** Triangle lists in the same posed coordinate space, xyz per corner. */
  readonly body: ArrayLike<number>;
  readonly fabric: ArrayLike<number>;
  /** Signed pattern distance per body corner, positive inside required coverage. */
  readonly patternDistance: ArrayLike<number>;
}

const STENCIL = [[1 / 3, 1 / 3, 1 / 3], [.72, .14, .14], [.14, .72, .14], [.14, .14, .72]] as const;

/** Keep a fabric vertex outside its paired body sample, preserving tangential drape. */
export function fitGarmentNormalClearance(
  body: readonly [number, number, number], offset: readonly [number, number, number],
  normal: readonly [number, number, number], clearance: number,
): Point {
  const [nx, ny, nz] = normal;
  const [dx, dy, dz] = offset;
  const lift = Math.max(0, clearance - (dx * nx + dy * ny + dz * nz));
  return [body[0] + dx + nx * lift, body[1] + dy + ny * lift, body[2] + dz + nz * lift];
}

/** Check declared solid cloth against its rendered carrier. No colors, light,
 * camera, or skin palette enter the measurement. Supply a new posed mesh for
 * each animation sample and the mesh with its intentional openings cut out. */
export function auditGarmentCoverage(recipe: CoverageRecipe, input: CoverageAuditInput) {
  const { body, fabric, patternDistance } = input;
  if (body.length % 9 || fabric.length % 9 || patternDistance.length * 3 !== body.length ||
    !(recipe.edgeInset >= 0 && recipe.minClearance >= 0 && recipe.search > recipe.minClearance && Number.isFinite(recipe.search))) {
    throw new RangeError("Invalid garment coverage mesh or recipe");
  }
  const shell = fabric.length ? shellFromMesh(fabric, {
    thickness: recipe.search, cell: recipe.search, reach: recipe.search, openRims: "face-sign",
  }) : undefined;
  const counts: Record<CoverageIssue, number> = { "missing-fabric": 0, "body-outside-fabric": 0, "insufficient-clearance": 0 };
  const witnesses: { issue: CoverageIssue; point: Point; clearance: number | null; patternDistance: number }[] = [];
  let tested = 0, edgeSkipped = 0, open = 0, min = Infinity;
  for (let o = 0; o < body.length; o += 9) {
    const k = o / 3;
    if (Math.max(patternDistance[k]!, patternDistance[k + 1]!, patternDistance[k + 2]!) <= 0) {
      open += STENCIL.length;
      continue;
    }
    const ux = body[o + 3]! - body[o]!, uy = body[o + 4]! - body[o + 1]!, uz = body[o + 5]! - body[o + 2]!;
    const vx = body[o + 6]! - body[o]!, vy = body[o + 7]! - body[o + 1]!, vz = body[o + 8]! - body[o + 2]!;
    const normal: Point = [uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx];
    const length = Math.hypot(...normal);
    if (length <= 1e-12) continue;
    normal[0] /= length; normal[1] /= length; normal[2] /= length;
    for (const [a, b, c] of STENCIL) {
      const cut = patternDistance[k]! * a + patternDistance[k + 1]! * b + patternDistance[k + 2]! * c;
      if (cut <= 0) { open++; continue; }
      if (cut <= recipe.edgeInset) { edgeSkipped++; continue; }
      const point: Point = [0, 0, 0];
      for (let axis = 0; axis < 3; axis++) point[axis] = body[o + axis]! * a + body[o + 3 + axis]! * b + body[o + 6 + axis]! * c;
      tested++;
      const d = shell && facingShellOffset(shell, point, normal, recipe.search);
      if (d !== undefined) min = Math.min(min, d);
      const issue: CoverageIssue | undefined = d === undefined ? "missing-fabric" : d < 0 ? "body-outside-fabric" :
        d < recipe.minClearance ? "insufficient-clearance" : undefined;
      if (!issue) continue;
      counts[issue]++;
      if (witnesses.length < 24) witnesses.push({ issue, point, clearance: d ?? null, patternDistance: cut });
    }
  }
  return { recipe: recipe.id, tested, open, edgeSkipped, counts, witnesses, minClearance: Number.isFinite(min) ? min : null,
    status: tested === 0 ? "no-coverage-samples" : Object.values(counts).some(Boolean) ? "fail" : "pass" } as const;
}
