/** Shared recipe for small flexible objects in metre/kilogram/second units. */
export const FLEXIBLE_LINE_MATERIALS = {
  metal: { massPerM: .018, axialRigidityN: 340, bendRadiusM: .008, velocityDragPerS: 5.6, contactFrictionScale: 1 },
  fibre: { massPerM: .006, axialRigidityN: 35, bendRadiusM: .005, velocityDragPerS: 8, contactFrictionScale: 1.2 },
  elastic: { massPerM: .014, axialRigidityN: 1.15, bendRadiusM: .003, velocityDragPerS: 9, contactFrictionScale: 1.35 },
} as const;
export type FlexibleLineMaterialId = keyof typeof FLEXIBLE_LINE_MATERIALS;

export interface FlexibleLineMaterial {
  readonly massPerM: number;
  /** Force per unit strain. Segment compliance is rest length divided by rigidity. */
  readonly axialRigidityN: number;
  /** Minimum bend radius in metres. Zero permits a fully folded line. */
  readonly bendRadiusM: number;
  readonly velocityDragPerS: number;
  readonly contactFrictionScale: number;
}

export interface FlexibleLineRecipe extends Partial<FlexibleLineMaterial> {
  readonly material: FlexibleLineMaterialId;
  /** Authoring limit for the inspector, independently of the physical solve. */
  readonly reviewTensionN?: number;
}
export type LineVector = readonly [number, number, number];
export interface FlexibleLineWorld {
  readonly gravity: LineVector;
  /** Additional damping from the scene's medium, in inverse seconds. */
  readonly mediumDragPerS?: number;
}
export const EARTH_LINE_WORLD: FlexibleLineWorld = { gravity: [0,-9.81,0] };

export function resolveFlexibleLine(recipe: FlexibleLineRecipe): FlexibleLineMaterial {
  const preset = Object.hasOwn(FLEXIBLE_LINE_MATERIALS, recipe.material) ? FLEXIBLE_LINE_MATERIALS[recipe.material] : undefined;
  if (!preset) throw new RangeError("Unknown flexible-line material");
  const material = {
    massPerM: recipe.massPerM ?? preset.massPerM,
    axialRigidityN: recipe.axialRigidityN ?? preset.axialRigidityN,
    bendRadiusM: recipe.bendRadiusM ?? preset.bendRadiusM,
    velocityDragPerS: recipe.velocityDragPerS ?? preset.velocityDragPerS,
    contactFrictionScale: recipe.contactFrictionScale ?? preset.contactFrictionScale,
  };
  if (!Object.values(material).every(Number.isFinite) || material.massPerM <= 0 || material.axialRigidityN <= 0
      || material.bendRadiusM < 0 || material.velocityDragPerS < 0 || material.contactFrictionScale < 0
      || (recipe.reviewTensionN !== undefined && (!Number.isFinite(recipe.reviewTensionN) || recipe.reviewTensionN < 0))) {
    throw new RangeError("Invalid flexible-line material values");
  }
  return material;
}

export function lineVelocityRetention(material: FlexibleLineMaterial, world: FlexibleLineWorld, seconds: number): number {
  const medium = world.mediumDragPerS ?? 0;
  if (!Number.isFinite(medium) || medium < 0 || !world.gravity.every(Number.isFinite)) throw new RangeError("Invalid flexible-line world");
  if (!Number.isFinite(seconds) || seconds < 0) throw new RangeError("Invalid flexible-line step");
  return Math.exp(-(material.velocityDragPerS + medium) * seconds);
}

/** XPBD tensile multiplier. Slack applies no compression force. */
export function lineTensileCorrection(extensionM: number, inverseMassSum: number, alpha: number, previous: number) {
  return Math.max(0, previous + (extensionM - alpha * previous) / (inverseMassSum + alpha)) - previous;
}

/** Minimum two-segment chord when an articulated line bends round its limit. */
export function lineBendChord(segmentLength: number, bendRadius: number): number {
  if (bendRadius <= segmentLength / 2) return 0;
  const half = segmentLength / (2 * bendRadius);
  return 2 * segmentLength * Math.sqrt(1 - half * half);
}

export interface LineSupportSample {
  /** Sample index from a rendered or subdivided centreline. */
  readonly index: number;
  /** Signed clearance from the outside of the strand to the drawn surface. */
  readonly clearanceM: number;
  /** Scene-local support name, such as "back binding" or "left shoulder". */
  readonly surface: string;
  /** Free drape has a penetration limit, while a supported span has both limits. */
  readonly maxGapM?: number;
}

export function reviewLineSupport(samples: readonly LineSupportSample[], penetrationAllowanceM: number) {
  if (!Number.isFinite(penetrationAllowanceM) || penetrationAllowanceM < 0) {
    throw new RangeError("Invalid line penetration allowance");
  }
  const issues: (LineSupportSample & { reason: "penetration" | "floating" | "invalid" })[] = [];
  for (const sample of samples) {
    const {clearanceM, maxGapM} = sample;
    if (!Number.isFinite(clearanceM) || (maxGapM !== undefined && (!Number.isFinite(maxGapM) || maxGapM < 0))) {
      issues.push({...sample,reason:"invalid"});
    } else if (clearanceM < -penetrationAllowanceM) {
      issues.push({...sample,reason:"penetration"});
    } else if (maxGapM !== undefined && clearanceM > maxGapM) {
      issues.push({...sample,reason:"floating"});
    }
  }
  return { status: issues.length ? "red" as const : samples.length ? "pass" as const : "unmeasured" as const,
    measured: samples.length, issues };
}
