/** Measurements of one joint chain. Joint stops and lengths belong to the
 * rig. A recipe supplies a search seed and which surfaces the links use. */
export interface GripDigit {
  readonly lengths: readonly number[];
  readonly angles: readonly number[];
  readonly limits: readonly (readonly [number, number])[];
}

export interface DigitSearch {
  readonly steps: readonly number[];
  readonly passes: number;
}

/** Deterministic bounded coordinate search. The host evaluates skinned pads,
 * knuckles and wrap clearance with its real chain and passes their cost here.
 * Prepare the grasp once and resample the held transform during animation.
 */
export function fitGripDigit(digit: GripDigit, search: DigitSearch, cost: (angles: readonly number[], lengths: readonly number[]) => number) {
  const { lengths, limits } = digit;
  if (lengths.length !== limits.length || lengths.length !== digit.angles.length || !lengths.length ||
      lengths.some(length => !Number.isFinite(length) || length <= 0) ||
      digit.angles.some(angle => !Number.isFinite(angle)) ||
      limits.some(([lo, hi]) => !Number.isFinite(lo) || !Number.isFinite(hi) || lo > hi) ||
      !Number.isInteger(search.passes) || search.passes < 1 ||
      search.steps.some(step => !Number.isFinite(step) || step <= 0)) {
    throw new RangeError("Invalid grip digit dimensions, limits or search");
  }
  const angles = digit.angles.map((angle, i) => Math.max(limits[i]![0], Math.min(limits[i]![1], angle)));
  let score = cost(angles, lengths);
  for (const step of search.steps) {
    for (let pass = 0; pass < search.passes; pass++) {
      let improved = false;
      for (let joint = 0; joint < angles.length; joint++) {
        const [lo, hi] = limits[joint]!;
        for (const direction of [1, -1]) {
          const candidate = angles.slice();
          candidate[joint] = Math.max(lo, Math.min(hi, candidate[joint]! + direction * step));
          if (candidate[joint] === angles[joint]) continue;
          const next = cost(candidate, lengths);
          if (next < score) {
            score = next;
            angles[joint] = candidate[joint]!;
            improved = true;
          }
        }
      }
      if (!improved) break;
    }
  }
  return { angles, score };
}

/** A recipe can independently layer rest, approach and operating movements
 * on each digit. A held support can mask an idle or an operating channel. */
export function layerGripDigits(
  hold: readonly (readonly number[])[], motion: readonly (readonly number[])[],
  weights: readonly number[],
): number[][] {
  return hold.map((digit, i) => {
    const weight = Math.max(0, Math.min(1, weights[i] ?? 0));
    return digit.map((angle, joint) => angle + ((motion[i]?.[joint] ?? angle) - angle) * weight);
  });
}
