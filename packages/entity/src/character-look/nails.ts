// Nail plate shapes: the free edge's outline past the fingertip. The plate itself (cuticle, arch, thickness, its
// place on the distal phalanx) is the hand's anatomy and stays as built (SKYWAY human.ts nailPlates); a shape only
// sets how far the plate runs past the tip (length) and how its width closes toward the free edge.
// Her's long almond and Him's short squoval are two values of this; their exponents are today's, bit for bit.

export const NAIL_SHAPES = ["square", "squoval", "round", "oval", "almond", "coffin", "stiletto"] as const;
export type NailShape = (typeof NAIL_SHAPES)[number];

export interface NailSpec {
  readonly shape: NailShape;
  /** the free edge past the fingertip (m), fingers; 0.0002 trimmed .. 0.014 extra long */
  readonly length: number;
  /** the thumb's free edge (m) (her 0.0035 against 0.0045 on the fingers) */
  readonly thumb: number;
}

/** The free edge past the fingertip, by name (m, on a mean finger: SKYWAY scales it per finger and keeps it under 10.5 mm). */
export const NAIL_LENGTHS = { trimmed: 0.0003, short: 0.0012, medium: 0.0025, long: 0.0045, "extra-long": 0.007 } as const;
export type NailLength = keyof typeof NAIL_LENGTHS;

/** Shapes need a free edge to read: the shortest length each one is drawn at. */
export const SHAPE_MIN_LENGTH: Readonly<Record<NailShape, number>> = { square: 0.0002, squoval: 0.0002, round: 0.0002, oval: 0.0015, almond: 0.003, coffin: 0.004, stiletto: 0.005 };

/**
 * Where the tip's closing starts (m before the fingertip) and the width factor at u (0 there .. 1 the free edge).
 * fem: the plate's own anatomy (her plates start their close 3 mm before the tip, his 1 mm) for the legacy shapes.
 */
export function nailTip(shape: NailShape, length: number): { back: number; width: (u: number) => number } {
  switch (shape) {
    case "almond": return { back: 0.003, width: (u) => Math.sqrt(Math.max(0, 1 - u ** 2.4)) };
    case "squoval": return { back: 0.001, width: (u) => Math.sqrt(Math.max(0, 1 - u ** 4)) };
    case "square": return { back: 0.0006, width: (u) => Math.sqrt(Math.max(0, 1 - u ** 12)) };
    case "round": return { back: 0.002, width: (u) => Math.sqrt(Math.max(0, 1 - u ** 2)) };
    case "oval": return { back: 0.0025 + length * 0.15, width: (u) => Math.sqrt(Math.max(0, 1 - u ** 2)) };
    case "coffin": return { back: 0.002 + length * 0.25, width: (u) => (1 - 0.52 * u) * Math.sqrt(Math.max(0, 1 - u ** 16)) };
    case "stiletto": return { back: 0.0025 + length * 0.3, width: (u) => Math.max(0, 1 - u) ** 0.85 };
  }
}

/**
 * The free edge's outline on anatomical plates (SKYWAY anatomicalNails): where the close starts (m before the fingertip)
 * and the width factor over u (0 there .. 1 the free edge's end). Unlike nailTip (the as-built plates), the shapes keep
 * their own silhouette down to a 1 mm free edge: a square ends flat with tight corners, a squoval flat with soft corners,
 * a round in one arc from the plate's full width.
 */
export function nailEdge(shape: NailShape, length: number, plateHalf: number): { back: number; width: (u: number) => number } {
  switch (shape) {
    case "square": return { back: 0.0004 + length * 0.25, width: (u) => 1 - 0.1 * u ** 6 };
    case "squoval": return { back: 0.0014 + length * 0.3, width: (u) => Math.sqrt(Math.max(0, 1 - 0.92 * u ** 2.4)) };   // (soft corners that read against square's at 128 px)
    case "round": return { back: plateHalf * 0.8, width: (u) => Math.sqrt(Math.max(0, 1 - u * u)) };
    case "oval": return { back: plateHalf * 0.8 + length * 0.35, width: (u) => Math.sqrt(Math.max(0, 1 - u * u)) };
    case "almond": return { back: plateHalf * 0.55 + length * 0.35, width: (u) => Math.max(0, 1 - u * u) ** 0.7 };
    case "coffin": return { back: 0.002 + length * 0.25, width: (u) => (1 - 0.55 * u) * Math.sqrt(Math.max(0, 1 - 0.85 * u ** 16)) };
    case "stiletto": return { back: 0.0025 + length * 0.3, width: (u) => Math.max(0, 1 - u) ** 0.85 };
  }
}

// (her saved almond: was 7.2 / 5.5 mm on the as-built plates; the owner named oversized nails a defect, and the manager
// replaced it with the anatomical almond at "long" (2026-12-05): SKYWAY builds her saved plates anatomically)
export const HER_NAILS: NailSpec = { shape: "almond", length: 0.0045, thumb: 0.0035 };
export const HIM_NAILS: NailSpec = { shape: "squoval", length: 0.0002, thumb: 0.0002 };
